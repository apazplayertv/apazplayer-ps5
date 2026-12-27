// ApazPlayer PS5 - Trakt.tv Device Auth & VOD Scrobbling over libcurl.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tv_trakt.hpp"

#include "tv/platform.hpp"
#include "tv_paths.h"
#include "update_kit/console_curl.h"

#include <curl/curl.h>
#include <pthread.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <unistd.h>

namespace
{

constexpr const char *kPanelTraktConfigUrl = "https://panel.apazplayer.com/api/v1/trakt/config";
constexpr const char *kDefaultTraktClientId = "skwexBu82ktuk0fDM2G0H1CwRaSo2JKln9Zf4Mm_uLY";
constexpr const char *kDefaultTraktApiBase = "https://api.trakt.tv";
constexpr const char *kDefaultActivateUrl = "https://trakt.tv/activate";
constexpr const char *kSessionFileName = "/trakt-session-v1.txt";
constexpr const char *kUserAgent = "ApazPlayer/1.0.50 PS5";
constexpr std::size_t kMaxResponseBytes = 128u * 1024u;

std::mutex g_lock;
std::string g_data_dir = "/data/apazplayer";
ptv::platform::TraktState g_state;
std::string g_client_id = kDefaultTraktClientId;
std::string g_api_base = kDefaultTraktApiBase;
std::string g_activate_url = kDefaultActivateUrl;
std::string g_access_token;
std::string g_refresh_token;
std::int64_t g_expires_at = 0;
bool g_config_loaded = false;
bool g_session_loaded = false;
std::atomic<bool> g_cancel_connect{false};
std::atomic<bool> g_connect_running{false};

std::string json_escape(const std::string &in)
{
    std::string out;
    out.reserve(in.size() + 8);
    for (unsigned char c : in)
    {
        switch (c)
        {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c >= 0x20)
                out.push_back(static_cast<char>(c));
            break;
        }
    }
    return out;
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
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos])))
        ++pos;
    if (pos >= json.size() || json[pos] != '"')
        return {};
    ++pos;
    std::string out;
    while (pos < json.size())
    {
        const char ch = json[pos++];
        if (ch == '"')
            break;
        if (ch == '\\' && pos < json.size())
        {
            const char esc = json[pos++];
            switch (esc)
            {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            default: out.push_back(esc); break;
            }
        }
        else
        {
            out.push_back(ch);
        }
    }
    return out;
}

std::int64_t json_get_int(const std::string &json, const char *key, std::int64_t fallback = 0)
{
    const std::string needle = std::string("\"") + key + "\"";
    std::size_t pos = json.find(needle);
    if (pos == std::string::npos)
        return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos)
        return fallback;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos])))
        ++pos;
    if (pos >= json.size())
        return fallback;
    char *end = nullptr;
    const long long val = std::strtoll(json.c_str() + pos, &end, 10);
    if (end == json.c_str() + pos)
        return fallback;
    return static_cast<std::int64_t>(val);
}

std::string clean_vod_title(const std::string &raw)
{
    std::string out;
    out.reserve(raw.size());
    bool in_bracket = false;
    for (char c : raw)
    {
        if (c == '[' || c == '{')
        {
            in_bracket = true;
            continue;
        }
        if (c == ']' || c == '}')
        {
            in_bracket = false;
            continue;
        }
        if (!in_bracket)
            out.push_back(c);
    }
    // Strip trailing "(2024)" or similar if present
    const std::size_t paren = out.rfind('(');
    if (paren != std::string::npos && paren + 5 < out.size() && out[paren + 5] == ')')
    {
        bool all_digits = true;
        for (int i = 1; i <= 4; ++i)
            all_digits = all_digits && std::isdigit(static_cast<unsigned char>(out[paren + i]));
        if (all_digits)
            out.erase(paren);
    }
    while (!out.empty() && std::isspace(static_cast<unsigned char>(out.back())))
        out.pop_back();
    std::size_t start = 0;
    while (start < out.size() && std::isspace(static_cast<unsigned char>(out[start])))
        ++start;
    if (start > 0)
        out.erase(0, start);
    return out;
}

std::size_t curl_write_cb(char *ptr, std::size_t size, std::size_t nmemb, void *userdata)
{
    const std::size_t total = size * nmemb;
    auto *buf = static_cast<std::string *>(userdata);
    if (buf->size() + total > kMaxResponseBytes)
        return 0;
    buf->append(ptr, total);
    return total;
}

struct HttpResult
{
    long status = 0;
    CURLcode rc = CURLE_FAILED_INIT;
    std::string body;
};

HttpResult http_request(const std::string &url, const std::string &method,
                        const std::string &json_body, const std::string &client_id,
                        const std::string &bearer_token)
{
    HttpResult res;
    CURL *easy = curl_easy_init();
    if (!easy)
        return res;
    console_curl_setup(easy);

    struct curl_slist *headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    headers = curl_slist_append(headers, "Accept: application/json");
    headers = curl_slist_append(headers, "trakt-api-version: 2");
    if (!client_id.empty())
    {
        const std::string cid = "trakt-api-key: " + client_id;
        headers = curl_slist_append(headers, cid.c_str());
    }
    if (!bearer_token.empty())
    {
        const std::string auth = "Authorization: Bearer " + bearer_token;
        headers = curl_slist_append(headers, auth.c_str());
    }

    curl_easy_setopt(easy, CURLOPT_URL, url.c_str());
    curl_easy_setopt(easy, CURLOPT_USERAGENT, kUserAgent);
    curl_easy_setopt(easy, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, curl_write_cb);
    curl_easy_setopt(easy, CURLOPT_WRITEDATA, &res.body);
    curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(easy, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(easy, CURLOPT_FOLLOWLOCATION, 1L);

    if (method == "POST")
    {
        curl_easy_setopt(easy, CURLOPT_POST, 1L);
        curl_easy_setopt(easy, CURLOPT_POSTFIELDS, json_body.c_str());
        curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE, static_cast<long>(json_body.size()));
    }

    res.rc = curl_easy_perform(easy);
    if (res.rc == CURLE_OK)
        curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &res.status);

    curl_slist_free_all(headers);
    curl_easy_cleanup(easy);
    return res;
}

std::string session_path()
{
    const std::lock_guard<std::mutex> guard(g_lock);
    return g_data_dir + kSessionFileName;
}

void save_session_locked()
{
    const std::string target = g_data_dir + kSessionFileName;
    const std::string tmp = target + ".tmp";
    std::FILE *file = std::fopen(tmp.c_str(), "wb");
    if (!file)
        return;
    std::fprintf(file, "access_token=%s\nrefresh_token=%s\nexpires_at=%lld\nusername=%s\n",
                 g_access_token.c_str(), g_refresh_token.c_str(),
                 static_cast<long long>(g_expires_at), g_state.username.c_str());
    const bool ok = std::ferror(file) == 0 && std::fflush(file) == 0;
    const bool closed = std::fclose(file) == 0;
    if (ok && closed)
        std::rename(tmp.c_str(), target.c_str());
    else
        std::remove(tmp.c_str());
}

void load_session_once()
{
    const std::lock_guard<std::mutex> guard(g_lock);
    if (g_session_loaded)
        return;
    g_session_loaded = true;
    const std::string path = g_data_dir + kSessionFileName;
    std::FILE *file = std::fopen(path.c_str(), "rb");
    if (!file)
        return;
    char line[2048];
    while (std::fgets(line, sizeof(line), file) != nullptr)
    {
        std::string s(line);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r'))
            s.pop_back();
        if (s.rfind("access_token=", 0) == 0)
            g_access_token = s.substr(13);
        else if (s.rfind("refresh_token=", 0) == 0)
            g_refresh_token = s.substr(14);
        else if (s.rfind("expires_at=", 0) == 0)
            g_expires_at = std::strtoll(s.c_str() + 11, nullptr, 10);
        else if (s.rfind("username=", 0) == 0)
            g_state.username = s.substr(9);
    }
    std::fclose(file);
    if (!g_access_token.empty())
        g_state.status = ptv::platform::TraktStatus::connected;
}

void ensure_config_loaded()
{
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        if (g_config_loaded)
            return;
    }
    const HttpResult res = http_request(kPanelTraktConfigUrl, "GET", "", "", "");
    const std::lock_guard<std::mutex> guard(g_lock);
    g_config_loaded = true;
    if (res.rc == CURLE_OK && res.status == 200)
    {
        const std::string cid = json_get_string(res.body, "client_id");
        const std::string api = json_get_string(res.body, "api_base");
        const std::string act = json_get_string(res.body, "activate_url");
        if (!cid.empty())
            g_client_id = cid;
        if (!api.empty())
            g_api_base = api;
        if (!act.empty())
            g_activate_url = act;
    }
}

bool refresh_token_if_needed()
{
    std::string client_id, api_base, refresh_token;
    std::int64_t expires_at = 0;
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        if (g_access_token.empty() || g_refresh_token.empty())
            return false;
        const std::int64_t now = static_cast<std::int64_t>(std::time(nullptr));
        if (g_expires_at > 0 && now + 300 < g_expires_at)
            return true;
        client_id = g_client_id;
        api_base = g_api_base;
        refresh_token = g_refresh_token;
        expires_at = g_expires_at;
    }
    (void)expires_at;
    const std::string body = std::string("{\"refresh_token\":\"") + json_escape(refresh_token) +
                             "\",\"client_id\":\"" + json_escape(client_id) +
                             "\",\"redirect_uri\":\"urn:ietf:wg:oauth:2.0:oob\","
                             "\"grant_type\":\"refresh_token\"}";
    const HttpResult res = http_request(api_base + "/oauth/token", "POST", body, client_id, "");
    if (res.rc != CURLE_OK || res.status != 200)
        return false;
    const std::string new_access = json_get_string(res.body, "access_token");
    const std::string new_refresh = json_get_string(res.body, "refresh_token");
    const std::int64_t expires_in = json_get_int(res.body, "expires_in", 7776000);
    if (new_access.empty())
        return false;
    const std::lock_guard<std::mutex> guard(g_lock);
    g_access_token = new_access;
    if (!new_refresh.empty())
        g_refresh_token = new_refresh;
    g_expires_at = static_cast<std::int64_t>(std::time(nullptr)) + expires_in;
    g_state.status = ptv::platform::TraktStatus::connected;
    save_session_locked();
    return true;
}

void *connect_worker(void *)
{
    ensure_config_loaded();
    std::string client_id, api_base, activate_url;
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        client_id = g_client_id;
        api_base = g_api_base;
        activate_url = g_activate_url;
    }

    const std::string code_body =
        std::string("{\"client_id\":\"") + json_escape(client_id) + "\"}";
    const HttpResult code_res =
        http_request(api_base + "/oauth/device/code", "POST", code_body, client_id, "");
    if (code_res.rc != CURLE_OK || code_res.status != 200)
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        g_state.status = ptv::platform::TraktStatus::error;
        g_state.error = "Unable to reach Trakt";
        g_connect_running = false;
        return nullptr;
    }

    const std::string device_code = json_get_string(code_res.body, "device_code");
    const std::string user_code = json_get_string(code_res.body, "user_code");
    const std::string ver_url = json_get_string(code_res.body, "verification_url");
    int expires_in = static_cast<int>(json_get_int(code_res.body, "expires_in", 600));
    int interval = static_cast<int>(std::max<std::int64_t>(5, json_get_int(code_res.body, "interval", 5)));

    if (device_code.empty() || user_code.empty())
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        g_state.status = ptv::platform::TraktStatus::error;
        g_state.error = "Invalid Trakt response";
        g_connect_running = false;
        return nullptr;
    }

    {
        const std::lock_guard<std::mutex> guard(g_lock);
        g_state.status = ptv::platform::TraktStatus::awaiting_code;
        g_state.user_code = user_code;
        g_state.verification_url = ver_url.empty() ? activate_url : ver_url;
        g_state.expires_in = expires_in;
        g_state.error.clear();
    }

    const std::int64_t deadline = static_cast<std::int64_t>(std::time(nullptr)) + expires_in;
    while (!g_cancel_connect && static_cast<std::int64_t>(std::time(nullptr)) < deadline)
    {
        for (int s = 0; s < interval && !g_cancel_connect; ++s)
            sleep(1);
        if (g_cancel_connect)
            break;

        const std::string tok_body = std::string("{\"code\":\"") + json_escape(device_code) +
                                     "\",\"client_id\":\"" + json_escape(client_id) + "\"}";
        const HttpResult tok_res =
            http_request(api_base + "/oauth/device/token", "POST", tok_body, client_id, "");

        if (tok_res.rc == CURLE_OK && tok_res.status == 200)
        {
            const std::string access = json_get_string(tok_res.body, "access_token");
            const std::string refresh = json_get_string(tok_res.body, "refresh_token");
            const std::int64_t tok_exp = json_get_int(tok_res.body, "expires_in", 7776000);
            if (!access.empty())
            {
                std::string username;
                const HttpResult me_res =
                    http_request(api_base + "/users/me", "GET", "", client_id, access);
                if (me_res.rc == CURLE_OK && me_res.status == 200)
                    username = json_get_string(me_res.body, "username");

                const std::lock_guard<std::mutex> guard(g_lock);
                g_access_token = access;
                g_refresh_token = refresh;
                g_expires_at = static_cast<std::int64_t>(std::time(nullptr)) + tok_exp;
                g_state.status = ptv::platform::TraktStatus::connected;
                g_state.username = username.empty() ? "Trakt" : username;
                g_state.user_code.clear();
                g_state.error.clear();
                save_session_locked();
                g_connect_running = false;
                return nullptr;
            }
        }
        else if (tok_res.status == 429)
        {
            interval = std::min(interval + 5, 30);
        }
        else if (tok_res.status == 404 || tok_res.status == 409 || tok_res.status == 410 ||
                 tok_res.status == 418)
        {
            const std::lock_guard<std::mutex> guard(g_lock);
            g_state.status = ptv::platform::TraktStatus::error;
            g_state.error = (tok_res.status == 418) ? "Trakt authorization denied"
                                                    : "Trakt code expired";
            g_state.user_code.clear();
            g_connect_running = false;
            return nullptr;
        }
    }

    const std::lock_guard<std::mutex> guard(g_lock);
    if (g_state.status == ptv::platform::TraktStatus::awaiting_code ||
        g_state.status == ptv::platform::TraktStatus::starting)
    {
        g_state.status = g_cancel_connect ? ptv::platform::TraktStatus::disconnected
                                          : ptv::platform::TraktStatus::error;
        g_state.error = g_cancel_connect ? "" : "Trakt code expired";
        g_state.user_code.clear();
    }
    g_connect_running = false;
    return nullptr;
}

struct ScrobblePayload
{
    std::string action;
    bool is_episode = false;
    std::string title;
    int year = 0;
    int season = 0;
    int episode = 0;
    float progress = 0.0f;
};

void *scrobble_worker(void *arg)
{
    ScrobblePayload *p = static_cast<ScrobblePayload *>(arg);
    ensure_config_loaded();
    if (!refresh_token_if_needed())
    {
        delete p;
        return nullptr;
    }

    std::string client_id, api_base, token;
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        client_id = g_client_id;
        api_base = g_api_base;
        token = g_access_token;
    }

    const std::string clean_title = clean_vod_title(p->title);
    if (clean_title.empty())
    {
        delete p;
        return nullptr;
    }

    char prog_buf[32];
    std::snprintf(prog_buf, sizeof(prog_buf), "%.1f", std::clamp(p->progress, 0.0f, 100.0f));
    std::string body;
    if (p->is_episode && p->season > 0 && p->episode > 0)
    {
        body = std::string("{\"show\":{\"title\":\"") + json_escape(clean_title) + "\"},";
        body += "\"episode\":{\"season\":" + std::to_string(p->season) +
                ",\"number\":" + std::to_string(p->episode) + "},";
        body += "\"progress\":" + std::string(prog_buf) + "}";
    }
    else
    {
        body = std::string("{\"movie\":{\"title\":\"") + json_escape(clean_title) + "\"";
        if (p->year > 1900 && p->year < 2100)
            body += ",\"year\":" + std::to_string(p->year);
        body += "},\"progress\":" + std::string(prog_buf) + "}";
    }

    http_request(api_base + "/scrobble/" + p->action, "POST", body, client_id, token);
    delete p;
    return nullptr;
}

void spawn_detached(void *(*fn)(void *), void *arg)
{
    pthread_t th{};
    pthread_attr_t attr{};
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 512u * 1024u);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_create(&th, &attr, fn, arg);
    pthread_attr_destroy(&attr);
}

} // namespace

namespace tv
{

void trakt_init(const std::string &data_dir)
{
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        if (!data_dir.empty())
            g_data_dir = data_dir;
    }
    load_session_once();
}

} // namespace tv

namespace ptv::platform
{

TraktState trakt_poll()
{
    load_session_once();
    const std::lock_guard<std::mutex> guard(g_lock);
    return g_state;
}

void trakt_start_connect()
{
    load_session_once();
    bool expected = false;
    if (!g_connect_running.compare_exchange_strong(expected, true))
        return;
    g_cancel_connect = false;
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        g_state.status = TraktStatus::starting;
        g_state.user_code.clear();
        g_state.error.clear();
    }
    spawn_detached(connect_worker, nullptr);
}

void trakt_cancel_connect()
{
    g_cancel_connect = true;
}

void trakt_disconnect()
{
    g_cancel_connect = true;
    const std::string path = session_path();
    const std::lock_guard<std::mutex> guard(g_lock);
    g_access_token.clear();
    g_refresh_token.clear();
    g_expires_at = 0;
    g_state = TraktState{};
    std::remove(path.c_str());
}

void trakt_scrobble(const char *action, bool is_episode, const std::string &title, int year,
                    int season, int episode, float progress_pct)
{
    if (!action || title.empty())
        return;
    load_session_once();
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        if (g_state.status != TraktStatus::connected || g_access_token.empty())
            return;
    }
    auto *payload = new ScrobblePayload{
        action, is_episode, title, year, season, episode, progress_pct,
    };
    spawn_detached(scrobble_worker, payload);
}

} // namespace ptv::platform
