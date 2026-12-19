// ApazPlayer PS5 - 14-day trial & MAC/Device Key activation over libcurl.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tv_license.hpp"

#include "tv/library.hpp"
#include "tv/platform.hpp"
#include "tv_paths.h"
#include "update_kit/console_curl.h"

#include <curl/curl.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <vector>

namespace
{

constexpr const char *kPanelHandshakeUrl = "https://panel.apazplayer.com/api/v1/device/handshake";
constexpr const char *kPanelPlaylistsUrl = "https://panel.apazplayer.com/api/v1/device/playlists";
constexpr const char *kDefaultPortalUrl = "https://panel.apazplayer.com/portal";
constexpr const char *kAppVersion = "1.0.13";
constexpr const char *kUserAgent = "ApazPlayer/1.0.13 PS5";
constexpr std::size_t kStackBytes = 1024u * 1024u;

std::mutex g_lock;
ptv::platform::LicenseState g_state;
std::vector<ptv::platform::RemotePlaylist> g_pending_playlists;
bool g_playlists_ready = false;
bool g_started = false;
bool g_worker_busy = false;
std::string g_next_reason = "startup";

std::string read_small_file(const std::string &path)
{
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (!f)
        return {};
    std::string out;
    char buf[1024];
    std::size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0 && out.size() < 65536)
        out.append(buf, n);
    std::fclose(f);
    return out;
}

void write_small_file(const std::string &path, const std::string &content)
{
    const std::string tmp = path + ".tmp";
    std::FILE *f = std::fopen(tmp.c_str(), "wb");
    if (!f)
        return;
    std::fwrite(content.data(), 1, content.size(), f);
    std::fclose(f);
    std::rename(tmp.c_str(), path.c_str());
}

std::string ensure_fingerprint()
{
    const std::string path = tv_data_file("license_seed.txt");
    std::string seed = read_small_file(path);
    while (!seed.empty() && (seed.back() == '\n' || seed.back() == '\r' || seed.back() == ' '))
        seed.pop_back();
    if (seed.size() >= 16)
        return seed;

    // Generate a stable console-local pseudo-random hex fingerprint (persisted in app data).
    std::uint64_t a = ptv::platform::unix_time() ^ (ptv::platform::monotonic_us() << 13);
    std::uint64_t b = reinterpret_cast<std::uintptr_t>(&g_state) ^ 0x9e3779b97f4a7c15ULL;
    auto mix = [](std::uint64_t x) {
        x ^= x >> 30;
        x *= 0xbf58476d1ce4e5b9ULL;
        x ^= x >> 27;
        x *= 0x94d049bb133111ebULL;
        return x ^ (x >> 31);
    };
    a = mix(a);
    b = mix(b ^ a);
    char hex[48];
    std::snprintf(hex, sizeof(hex), "ps5-%016llx%016llx",
                  static_cast<unsigned long long>(a), static_cast<unsigned long long>(b));
    seed = hex;
    write_small_file(path, seed);
    return seed;
}

std::string json_get_string(const std::string &json, const char *key)
{
    const std::string needle = std::string("\"") + key + "\"";
    std::size_t pos = json.find(needle);
    if (pos == std::string::npos)
        return {};
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos)
        return {};
    pos = json.find('"', pos + 1);
    if (pos == std::string::npos)
        return {};
    ++pos;
    std::string out;
    while (pos < json.size() && json[pos] != '"')
    {
        if (json[pos] == '\\' && pos + 1 < json.size())
        {
            ++pos;
            out.push_back(json[pos]);
        }
        else
        {
            out.push_back(json[pos]);
        }
        ++pos;
    }
    return out;
}

bool json_get_bool(const std::string &json, const char *key, bool fallback)
{
    const std::string needle = std::string("\"") + key + "\"";
    std::size_t pos = json.find(needle);
    if (pos == std::string::npos)
        return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos)
        return fallback;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t'))
        ++pos;
    if (json.compare(pos, 4, "true") == 0)
        return true;
    if (json.compare(pos, 5, "false") == 0)
        return false;
    return fallback;
}

int json_get_int(const std::string &json, const char *key, int fallback)
{
    const std::string needle = std::string("\"") + key + "\"";
    std::size_t pos = json.find(needle);
    if (pos == std::string::npos)
        return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos)
        return fallback;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t'))
        ++pos;
    if (pos >= json.size() || (json[pos] != '-' && (json[pos] < '0' || json[pos] > '9')))
        return fallback;
    return std::atoi(json.c_str() + pos);
}

std::size_t curl_write_cb(char *ptr, std::size_t size, std::size_t nmemb, void *userdata)
{
    auto *out = static_cast<std::string *>(userdata);
    const std::size_t total = size * nmemb;
    if (out->size() + total > 65536)
        return 0;
    out->append(ptr, total);
    return total;
}

bool parse_handshake_into(const std::string &body, ptv::platform::LicenseState *out)
{
    const std::string mac = json_get_string(body, "mac_address");
    if (mac.empty())
        return false;
    out->active = true;
    out->ready = true;
    out->refreshing = false;
    out->mac_address = mac;
    out->device_key = json_get_string(body, "device_key");
    out->member_code = json_get_string(body, "member_code");
    out->portal_url = json_get_string(body, "portal_url");
    if (out->portal_url.empty())
        out->portal_url = kDefaultPortalUrl;
    out->qr_url = json_get_string(body, "qr_url");
    out->status = json_get_string(body, "status");
    if (out->status.empty())
        out->status = "trial";
    out->usable = json_get_bool(body, "usable", true);
    out->days_remaining = json_get_int(body, "days_remaining", 30);
    out->error.clear();

    const std::string welcomed = read_small_file(tv_data_file("license_welcomed.txt"));
    out->welcome_pending = (out->status == "trial" && welcomed.find(mac) == std::string::npos);
    return true;
}

bool has_non_empty_file(const std::string &path)
{
    const std::string content = read_small_file(path);
    for (char c : content)
    {
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n')
            return true;
    }
    return false;
}

std::vector<ptv::platform::RemotePlaylist> parse_remote_playlists(const std::string &body)
{
    std::vector<ptv::platform::RemotePlaylist> out;
    std::size_t pos = body.find("\"playlists\"");
    if (pos == std::string::npos)
        return out;
    pos = body.find('[', pos);
    if (pos == std::string::npos)
        return out;
    ++pos;
    while (pos < body.size())
    {
        const std::size_t obj_start = body.find('{', pos);
        const std::size_t arr_end = body.find(']', pos);
        if (obj_start == std::string::npos || (arr_end != std::string::npos && arr_end < obj_start))
            break;
        // Find matching '}' respecting quoted strings
        std::size_t i = obj_start + 1;
        int depth = 1;
        bool in_str = false;
        while (i < body.size() && depth > 0)
        {
            const char c = body[i];
            if (in_str)
            {
                if (c == '\\' && i + 1 < body.size())
                    ++i;
                else if (c == '"')
                    in_str = false;
            }
            else
            {
                if (c == '"')
                    in_str = true;
                else if (c == '{')
                    ++depth;
                else if (c == '}')
                    --depth;
            }
            ++i;
        }
        if (depth != 0)
            break;
        const std::string obj = body.substr(obj_start, i - obj_start);
        ptv::platform::RemotePlaylist pl;
        pl.type = json_get_string(obj, "type");
        pl.name = json_get_string(obj, "name");
        if (pl.type == "xtream")
        {
            pl.server = json_get_string(obj, "server");
            pl.username = json_get_string(obj, "username");
            pl.password = json_get_string(obj, "password");
            if (!pl.server.empty() && !pl.username.empty() && !pl.password.empty())
                out.push_back(std::move(pl));
        }
        else if (pl.type == "m3u")
        {
            pl.url = json_get_string(obj, "url");
            if (!pl.url.empty())
                out.push_back(std::move(pl));
        }
        pos = i;
    }
    return out;
}

std::vector<ptv::platform::RemotePlaylist> fetch_remote_playlists(const std::string &token)
{
    if (token.empty())
        return {};
    std::string response;
    long http_code = 0;
    CURL *easy = curl_easy_init();
    if (easy)
    {
        console_curl_setup(easy);
        struct curl_slist *headers = nullptr;
        const std::string auth = "Authorization: Bearer " + token;
        headers = curl_slist_append(headers, auth.c_str());
        headers = curl_slist_append(headers, "Accept: application/json");
        curl_easy_setopt(easy, CURLOPT_URL, kPanelPlaylistsUrl);
        curl_easy_setopt(easy, CURLOPT_HTTPGET, 1L);
        curl_easy_setopt(easy, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(easy, CURLOPT_USERAGENT, kUserAgent);
        curl_easy_setopt(easy, CURLOPT_TIMEOUT, 15L);
        curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, 10L);
        curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, curl_write_cb);
        curl_easy_setopt(easy, CURLOPT_WRITEDATA, &response);
        const CURLcode rc = curl_easy_perform(easy);
        if (rc == CURLE_OK)
            curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &http_code);
        curl_slist_free_all(headers);
        curl_easy_cleanup(easy);
    }
    if (http_code >= 200 && http_code < 300)
        return parse_remote_playlists(response);
    return {};
}

void *handshake_worker(void *)
{
    const std::string fp = ensure_fingerprint();
    const std::string cache_path = tv_data_file("license_cache.json");
    const std::string cached = read_small_file(cache_path);
    const int legacy_xtream = has_non_empty_file(tv_data_file("prosperotv-xtream-v1.txt")) ? 1 : 0;
    const int legacy_m3u = has_non_empty_file(tv_data_file("iptv-custom-source-v1.txt")) ? 1 : 0;
    int lib_xtream = 0;
    int lib_m3u = 0;
    int lib_other = 0;
    {
        ptv::Library lib;
        if (lib.open(tv_data_file("prosperotv-library.sqlite3")))
        {
            for (const auto &src : lib.sources())
            {
                if (!ptv::valid_source(src) || src.url.empty())
                    continue;
                if (src.kind == 2)
                    ++lib_xtream;
                else if (src.kind == 1)
                    ++lib_m3u;
                else if (src.kind >= 3)
                    ++lib_other;
            }
            lib.close();
        }
    }
    const int local_xtream = (lib_xtream > legacy_xtream) ? lib_xtream : legacy_xtream;
    const int local_m3u = (lib_m3u > legacy_m3u) ? lib_m3u : legacy_m3u;
    const int local_total = local_xtream + local_m3u + lib_other;
    std::string reason = "startup";
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        reason = g_next_reason;
    }
    char counts_buf[192];
    std::snprintf(counts_buf, sizeof(counts_buf),
                  ",\"reason\":\"%s\",\"local_sources_count\":%d,\"local_xtream_count\":%d,\"local_m3u_count\":%d",
                  reason.c_str(), local_total, local_xtream, local_m3u);
    const std::string req_body =
        std::string("{\"app_id\":\"apazplayer\",\"hardware_fingerprint\":\"") + fp +
        "\",\"platform\":\"ps5\",\"app_version\":\"" + kAppVersion + "\"" + counts_buf + "}";

    std::string response;
    long http_code = 0;
    CURL *easy = curl_easy_init();
    if (easy)
    {
        console_curl_setup(easy);
        struct curl_slist *headers = nullptr;
        headers = curl_slist_append(headers, "Content-Type: application/json");
        headers = curl_slist_append(headers, "Accept: application/json");
        curl_easy_setopt(easy, CURLOPT_URL, kPanelHandshakeUrl);
        curl_easy_setopt(easy, CURLOPT_POST, 1L);
        curl_easy_setopt(easy, CURLOPT_POSTFIELDS, req_body.c_str());
        curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE, static_cast<long>(req_body.size()));
        curl_easy_setopt(easy, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(easy, CURLOPT_USERAGENT, kUserAgent);
        curl_easy_setopt(easy, CURLOPT_TIMEOUT, 15L);
        curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, 10L);
        curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, curl_write_cb);
        curl_easy_setopt(easy, CURLOPT_WRITEDATA, &response);
        const CURLcode rc = curl_easy_perform(easy);
        if (rc == CURLE_OK)
            curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &http_code);
        curl_slist_free_all(headers);
        curl_easy_cleanup(easy);
    }

    ptv::platform::LicenseState next;
    bool ok = false;
    if (http_code >= 200 && http_code < 300)
    {
        ok = parse_handshake_into(response, &next);
        if (ok)
            write_small_file(cache_path, response);
    }
    if (!ok && !cached.empty())
    {
        ok = parse_handshake_into(cached, &next);
    }
    if (!ok)
    {
        next.active = true;
        next.ready = true;
        next.refreshing = false;
        next.usable = true; // Ne pas bloquer sans réseau si jamais enregistré auparavant
        next.status = "offline";
        next.portal_url = kDefaultPortalUrl;
        next.error = "Serveur d'activation temporairement injoignable.";
    }

    std::vector<ptv::platform::RemotePlaylist> remote_playlists;
    if (http_code >= 200 && http_code < 300 && ok && next.usable)
    {
        const std::string token = json_get_string(response, "device_token");
        remote_playlists = fetch_remote_playlists(token);
    }

    const std::lock_guard<std::mutex> guard(g_lock);
    g_state = next;
    if (!remote_playlists.empty())
    {
        g_pending_playlists = std::move(remote_playlists);
        g_playlists_ready = true;
    }
    g_worker_busy = false;
    return nullptr;
}

void spawn_worker()
{
    void *t = ptv::platform::thread_start(handshake_worker, nullptr, kStackBytes, "apaz_license");
    if (t)
        ptv::platform::thread_detach(t);
    else
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        g_worker_busy = false;
    }
}

} // namespace

namespace tv
{

void start_license_check()
{
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        if (g_started)
            return;
        g_started = true;
        g_worker_busy = true;
        g_next_reason = "startup";
        g_state.active = true;
        g_state.refreshing = true;
    }
    spawn_worker();
}

} // namespace tv

namespace ptv::platform
{

bool license_poll(LicenseState *state)
{
    const std::lock_guard<std::mutex> guard(g_lock);
    if (!g_state.active)
        return false;
    if (state)
        *state = g_state;
    return true;
}

bool license_take_playlists(std::vector<RemotePlaylist> *out)
{
    const std::lock_guard<std::mutex> guard(g_lock);
    if (!g_playlists_ready || g_pending_playlists.empty())
        return false;
    if (out)
        *out = std::move(g_pending_playlists);
    g_pending_playlists.clear();
    g_playlists_ready = false;
    return true;
}

void license_refresh()
{
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        if (g_worker_busy)
            return;
        g_worker_busy = true;
        g_next_reason = "refresh";
        g_state.refreshing = true;
    }
    spawn_worker();
}

void license_dismiss_welcome()
{
    std::string mac;
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        g_state.welcome_pending = false;
        mac = g_state.mac_address;
    }
    if (!mac.empty())
        write_small_file(tv_data_file("license_welcomed.txt"), mac);
}

} // namespace ptv::platform
