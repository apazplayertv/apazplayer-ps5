// ProsperoTV - Updates on the console: the catalog check and the app replacing itself.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Both are the PS5 Native App Boilerplate's self-update kit (update_kit/, see
// its README.md). The check fetches the catalog's signed manifest and the
// app's own entry from prosperostore.net, verifies the Ed25519 signature and the
// hashes, and compares the listed content version with this build's. The
// update downloads the release ZIP from GitHub over HTTPS and streams it to
// the helper (self-updater.elf in the app's folder), which the app sends to
// the console's payload loader: the helper checks and unpacks the release
// beside the app, and once the app has closed it replaces the app's files and
// posts a notification.

#include "tv_update.hpp"

#include "platform/ps5/system.hpp"
#include "tv/platform.hpp"
#include "tv_build_options.h"
#include "tv_paths.h"
#include "tv_storage.hpp"
#include "tv_update_paths.h"
#include "update_kit/console_curl.h"
#include "update_kit/self_update.h"
#include "update_kit/update_check.h"

#include <curl/curl.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <pthread.h>
#include <string>

extern "C" const char *tv_self_update_path(int which)
{
    static const std::string helper = tv::storage::app_file("self-updater.elf");
    static const std::string param = tv::storage::app_file("sce_sys/param.json");
    return which == 0 ? helper.c_str() : which == 1 ? param.c_str()
                                                    : tv_data_file("self-update-sequence");
}

namespace
{

using hui::sys::log;

// libcurl and OpenSSL want more stack than a default thread of the console has.
constexpr std::size_t kStackBytes = 1024u * 1024u;

std::mutex g_lock;
bool g_started = false;
bool g_found = false; // an offer nobody has been told about yet
self_update_check_result g_answer = SELF_UPDATE_UNKNOWN;
self_update_offer g_offer{};
self_update_job g_job{}; // zero until the first begin, as the kit asks
bool g_begun = false;

const char *result_name(self_update_check_result result)
{
    static const char *const names[] = {"available", "up-to-date", "unknown", "untrusted",
                                        "not-installable"};
    return static_cast<unsigned>(result) < 5 ? names[result] : "?";
}

bool read_lines(const std::string &path, std::string *lines, int count)
{
    std::FILE *file = std::fopen(path.c_str(), "rb");
    if (file == nullptr)
        return false;
    char line[700];
    int read = 0;
    while (read < count && std::fgets(line, sizeof(line), file) != nullptr)
    {
        std::size_t length = std::strlen(line);
        while (length != 0 && (line[length - 1] == '\n' || line[length - 1] == '\r' ||
                               line[length - 1] == ' '))
            line[--length] = '\0';
        lines[read++] = line;
    }
    std::fclose(file);
    return read == count;
}

// Test builds: dev/update-offer.txt beside the app replaces the catalog's
// answer (and so skips its signature), so the update can be tried before the
// catalog lists a newer release. Five lines: the new content version, the
// release's name, its ZIP on GitHub, its SHA-256, its size in bytes; any
// further lines are the release notes.
bool test_offer(self_update_offer *out)
{
    std::string lines[5];
    if (TV_DEV_SCRIPTS == 0 || !read_lines(tv::storage::app_file("dev/update-offer.txt"), lines, 5))
        return false;
    self_update_offer filled{};
    if (!update_check_read_param(tv_self_update_path(1), filled.title, filled.installed))
        return false;
    std::snprintf(filled.name, sizeof(filled.name), "ProsperoTV");
    std::snprintf(filled.available, sizeof(filled.available), "%s", lines[0].c_str());
    std::snprintf(filled.version, sizeof(filled.version), "%s", lines[1].c_str());
    std::snprintf(filled.artifact, sizeof(filled.artifact), "%s", lines[2].c_str());
    std::snprintf(filled.sha256, sizeof(filled.sha256), "%s", lines[3].c_str());
    filled.size = std::strtoull(lines[4].c_str(), nullptr, 10);
    if (std::FILE *file = std::fopen(tv::storage::app_file("dev/update-offer.txt").c_str(), "rb"))
    {
        std::string notes;
        char line[700];
        for (int number = 0; std::fgets(line, sizeof(line), file) != nullptr; ++number)
            if (number >= 5)
                notes += line;
        std::fclose(file);
        while (!notes.empty() && (notes.back() == '\n' || notes.back() == '\r'))
            notes.pop_back();
        std::snprintf(filled.notes, sizeof(filled.notes), "%s", notes.c_str());
    }
    // Like the catalog, only a newer version is offered (content versions
    // compare as text).
    if (std::strcmp(filled.available, filled.installed) <= 0)
        return false;
    *out = filled;
    return true;
}

constexpr const char *kApazLatestUrl = "https://apazplayer.com/api/latest";
constexpr std::size_t kMaxLatestBytes = 64u * 1024u;

std::size_t write_latest_cb(char *ptr, std::size_t size, std::size_t nmemb, void *userdata)
{
    auto *out = static_cast<std::string *>(userdata);
    const std::size_t bytes = size * nmemb;
    if (out == nullptr || out->size() + bytes > kMaxLatestBytes)
        return 0;
    out->append(ptr, bytes);
    return bytes;
}

bool parse_semver(const char *text, int *major, int *minor, int *patch)
{
    if (text == nullptr || text[0] == '\0')
        return false;
    if (*text == 'v' || *text == 'V')
        ++text;
    return std::sscanf(text, "%d.%d.%d", major, minor, patch) == 3;
}

bool is_semver_newer(const char *candidate, const char *installed)
{
    int cmaj = 0, cmin = 0, cpat = 0;
    int imaj = 0, imin = 0, ipat = 0;
    if (!parse_semver(candidate, &cmaj, &cmin, &cpat) ||
        !parse_semver(installed, &imaj, &imin, &ipat))
        return false;
    if (cmaj != imaj)
        return cmaj > imaj;
    if (cmin != imin)
        return cmin > imin;
    return cpat > ipat;
}

bool extract_ps5_version(const std::string &json, std::string *out_version)
{
    const std::size_t ps5_pos = json.find("\"ps5\"");
    if (ps5_pos == std::string::npos)
        return false;
    const std::size_t ver_pos = json.find("\"version\"", ps5_pos);
    if (ver_pos == std::string::npos || ver_pos > ps5_pos + 512)
        return false;
    const std::size_t colon = json.find(':', ver_pos + 9);
    if (colon == std::string::npos)
        return false;
    const std::size_t q1 = json.find('"', colon + 1);
    if (q1 == std::string::npos)
        return false;
    const std::size_t q2 = json.find('"', q1 + 1);
    if (q2 == std::string::npos || q2 <= q1 + 1 || q2 - q1 > 32)
        return false;
    *out_version = json.substr(q1 + 1, q2 - q1 - 1);
    return true;
}

void *check(void *)
{
    self_update_offer result{};
    self_update_check_result state = SELF_UPDATE_UNKNOWN;
    if (test_offer(&result))
    {
        log("[TV] update check: dev/update-offer.txt replaces the API answer");
        state = SELF_UPDATE_NOT_INSTALLABLE;
    }
    else
    {
        char title[10] = {};
        char installed[16] = {};
        if (update_check_read_param(tv_self_update_path(1), title, installed))
        {
            std::snprintf(result.title, sizeof(result.title), "%s", title);
            std::snprintf(result.installed, sizeof(result.installed), "%s", installed);

            std::string body;
            CURL *easy = curl_easy_init();
            if (easy != nullptr)
            {
                console_curl_setup(easy);
                curl_easy_setopt(easy, CURLOPT_URL, kApazLatestUrl);
                curl_easy_setopt(easy, CURLOPT_USERAGENT, "ApazPlayer-PS5-UpdateCheck");
                curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, write_latest_cb);
                curl_easy_setopt(easy, CURLOPT_WRITEDATA, &body);
                curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, 5L);
                curl_easy_setopt(easy, CURLOPT_TIMEOUT, 10L);
                curl_easy_setopt(easy, CURLOPT_FOLLOWLOCATION, 1L);
                long http_code = 0;
                const CURLcode rc = curl_easy_perform(easy);
                if (rc == CURLE_OK)
                    curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &http_code);
                curl_easy_cleanup(easy);

                std::string latest_version;
                if (rc == CURLE_OK && http_code == 200 &&
                    extract_ps5_version(body, &latest_version))
                {
                    std::snprintf(result.name, sizeof(result.name), "ApazPlayer");
                    std::snprintf(result.available, sizeof(result.available), "%s",
                                  latest_version.c_str());
                    std::snprintf(result.version, sizeof(result.version), "%s",
                                  latest_version.c_str());
                    state = is_semver_newer(latest_version.c_str(), installed)
                                ? SELF_UPDATE_NOT_INSTALLABLE
                                : SELF_UPDATE_UP_TO_DATE;
                }
            }
        }
    }
    log("[TV] update check: result=%s installed=%s available=%s version=%s",
        result_name(state), result.installed[0] != '\0' ? result.installed : "-",
        result.available[0] != '\0' ? result.available : "-",
        result.version[0] != '\0' ? result.version : "-");
    if (state == SELF_UPDATE_NOT_INSTALLABLE)
    {
        const std::lock_guard guard(g_lock);
        g_answer = state;
        g_offer = result;
        g_found = true;
    }
    return nullptr;
}

ptv::platform::UpdatePhase from_kit(self_update_phase phase)
{
    using ptv::platform::UpdatePhase;
    switch (phase)
    {
    case SELF_UPDATE_STARTING:
        return UpdatePhase::starting;
    case SELF_UPDATE_DOWNLOADING:
        return UpdatePhase::downloading;
    case SELF_UPDATE_UNPACKING:
        return UpdatePhase::unpacking;
    case SELF_UPDATE_READY:
        return UpdatePhase::ready;
    case SELF_UPDATE_APPLYING:
        return UpdatePhase::applying;
    case SELF_UPDATE_CANCELLED:
        return UpdatePhase::cancelled;
    case SELF_UPDATE_FAILED:
        return UpdatePhase::failed;
    default:
        break;
    }
    return UpdatePhase::idle;
}

} // namespace

namespace tv
{

void start_update_check()
{
    // Discreet non-blocking check against apazplayer.com/api/latest (announcement only,
    // never overwrites mounted files in-place).
    constexpr bool automatic_updates = true;
    if (!automatic_updates)
        return;
    {
        const std::lock_guard guard(g_lock);
        if (g_started)
            return;
        g_started = true;
    }
    pthread_attr_t attributes;
    if (pthread_attr_init(&attributes) != 0)
        return;
    pthread_attr_setstacksize(&attributes, kStackBytes);
    pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    pthread_t thread;
    if (pthread_create(&thread, &attributes, check, nullptr) != 0)
        log("[TV] update check: the thread could not start");
    pthread_attr_destroy(&attributes);
}

} // namespace tv

namespace ptv::platform
{

bool update_take(UpdateOffer *out)
{
    const std::lock_guard guard(g_lock);
    if (!g_found)
        return false;
    g_found = false;
    if (out != nullptr)
    {
        out->installable = g_answer == SELF_UPDATE_AVAILABLE;
        out->version = g_offer.version[0] != '\0' ? g_offer.version : g_offer.available;
        out->installed = g_offer.installed;
        out->available = g_offer.available;
        out->size = g_offer.size;
        out->notes = g_offer.notes;
        out->notes_truncated = g_offer.notes_truncated != 0;
    }
    return true;
}

bool update_begin()
{
    const std::lock_guard guard(g_lock);
    if (g_answer != SELF_UPDATE_AVAILABLE)
        return false;
    if (g_begun)
        self_update_finish(&g_job);
    g_begun = self_update_start(&g_job, self_update_console(), &g_offer) == 1;
    log("[TV] update: %s %s", g_begun ? "downloading" : "could not begin", g_offer.available);
    return g_begun;
}

UpdateProgress update_poll()
{
    UpdateProgress progress;
    const std::lock_guard guard(g_lock);
    if (!g_begun)
        return progress;
    self_update_status status{};
    self_update_poll(&g_job, &status);
    progress.phase = from_kit(status.phase);
    progress.done = status.done;
    progress.total = status.total;
    progress.time_left = status.time_left;
    progress.error = status.error;
    return progress;
}

void update_cancel()
{
    const std::lock_guard guard(g_lock);
    if (g_begun)
        self_update_cancel(&g_job);
}

bool update_apply()
{
    const std::lock_guard guard(g_lock);
    if (!g_begun)
        return false;
    const bool going = self_update_apply(&g_job) == 1;
    log("[TV] update: %s", going ? "staged; the helper replaces the files once the app has closed"
                                 : "the helper did not take the go-ahead");
    return going;
}

void update_finish()
{
    const std::lock_guard guard(g_lock);
    if (!g_begun)
        return;
    self_update_finish(&g_job);
    g_begun = false;
}

} // namespace ptv::platform
