// ApazPlayer PS5 - 14-day trial & MAC/Device Key activation over libcurl.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tv_license.hpp"
#include "tv_storage.hpp"

#include "tv/i18n.hpp"
#include "tv/library.hpp"
#include "tv/platform.hpp"
#include "iptv_source_state.h"
#include "iptv_xtream.h"
#include "tv_paths.h"
#include "update_kit/console_curl.h"

#include <curl/curl.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <sqlite3.h>
#include <unistd.h>

#include <algorithm>
#include <set>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace
{

constexpr const char *kPanelHandshakeUrl = "https://panel.apazplayer.com/api/v1/device/handshake";
constexpr const char *kPanelHeartbeatUrl = "https://panel.apazplayer.com/api/v1/device/heartbeat";
constexpr const char *kPanelPlaylistsUrl = "https://panel.apazplayer.com/api/v1/device/playlists";
constexpr const char *kPanelLibraryUrl = "https://panel.apazplayer.com/api/v1/device/library";
constexpr const char *kPanelFriendsUrl = "https://panel.apazplayer.com/api/v1/device/friends";
constexpr const char *kPanelReportStreamUrl =
    "https://panel.apazplayer.com/api/v1/device/report-stream";
constexpr const char *kPanelPlaylistDiagUrl =
    "https://panel.apazplayer.com/api/v1/device/playlist-diag";
constexpr const char *kDefaultPortalUrl = "https://panel.apazplayer.com/portal";
constexpr const char *kAppVersion = "1.0.82";
constexpr const char *kUserAgent = "ApazPlayer/1.0.82 PS5";
constexpr std::size_t kStackBytes = 1024u * 1024u;
constexpr std::size_t kMaxResponseBytes = 512u * 1024u;
// Minimum plausible Unix timestamp (2023-11-14) to detect an unset PS5 RTC clock.
constexpr std::int64_t kMinValidClockUnix = 1700000000LL;
constexpr std::int64_t kClockSkewToleranceSeconds = 300LL;

// Raw 32-byte Ed25519 public key matching LICENSE_ED25519_PUBLIC_KEY_B64 on panel.apazplayer.com.
constexpr unsigned char kPanelEd25519PubKey[32] = {
    0x7c, 0x4d, 0x39, 0xfc, 0x3c, 0x4c, 0x8d, 0x58,
    0xf5, 0xfc, 0xb9, 0x0f, 0x90, 0x71, 0x8a, 0x7e,
    0x84, 0x27, 0x04, 0x6a, 0xbd, 0xc3, 0xc4, 0x74,
    0xc8, 0x57, 0x36, 0x45, 0x8d, 0x35, 0xbc, 0x83,
};

std::mutex g_lock;
ptv::platform::LicenseState g_state;
ptv::platform::NetworkState g_network_state;
std::vector<ptv::platform::RemotePlaylist> g_pending_playlists;
std::string g_pending_library_sync;
std::string g_pending_library_profile;
std::string g_pending_friends_sync;
std::vector<std::pair<std::string, std::string>> g_pending_friend_rec_marks;
struct PendingFriendRecSend
{
    std::string to_account_id, media_type, title, year, poster_url, note;
};
std::vector<PendingFriendRecSend> g_pending_friend_rec_sends;
std::string g_active_profile_id = "principal";
std::string g_pending_profile_snapshot;
std::string g_pending_profile_snapshot_id;
std::vector<std::string> g_pending_removed_keys;
std::string g_pending_removed_profile;
bool g_force_library_sync = false;

int g_net_samples_ms[3] = {0, 0, 0};
int g_net_sample_count = 0;
int g_net_sample_idx = 0;
int g_net_fail_streak = 0;

void record_network_sample(CURL *easy, CURLcode rc, long http_code)
{
    double connect_s = 0.0;
    double total_s = 0.0;
    if (rc == CURLE_OK && easy)
    {
        curl_easy_getinfo(easy, CURLINFO_CONNECT_TIME, &connect_s);
        curl_easy_getinfo(easy, CURLINFO_TOTAL_TIME, &total_s);
    }
    const std::lock_guard<std::mutex> guard(g_lock);
    if (rc == CURLE_OK && http_code > 0)
    {
        g_net_fail_streak = 0;
        const bool has_connect = connect_s > 0.0;
        const double sample_s = has_connect ? connect_s : total_s;
        const int ms = static_cast<int>(sample_s * 1000.0 + 0.5);
        // Normalize total-time samples onto the same scale as connect-time samples.
        const int norm_ms = has_connect ? ms : (ms / 4);
        g_net_samples_ms[g_net_sample_idx] = norm_ms;
        g_net_sample_idx = (g_net_sample_idx + 1) % 3;
        if (g_net_sample_count < 3)
            ++g_net_sample_count;
        int sum = 0;
        for (int i = 0; i < g_net_sample_count; ++i)
            sum += g_net_samples_ms[i];
        const int avg_ms = sum / g_net_sample_count;
        g_network_state.latency_ms = ms;
        g_network_state.quality = (avg_ms <= 150) ? ptv::platform::NetworkQuality::good
                                : (avg_ms <= 450) ? ptv::platform::NetworkQuality::medium
                                                  : ptv::platform::NetworkQuality::weak;
    }
    else
    {
        ++g_net_fail_streak;
        if (g_net_fail_streak >= 2 || g_net_sample_count == 0)
            g_network_state.quality = ptv::platform::NetworkQuality::offline;
    }
}
bool g_playlists_ready = false;
bool g_library_sync_ready = false;
bool g_friends_sync_ready = false;
bool g_started = false;
bool g_worker_busy = false;
bool g_heartbeat_started = false;
bool g_force_heartbeat = false;
std::int64_t g_last_heartbeat_at = 0;
std::int64_t g_last_library_sync_at = 0;
std::int64_t g_last_friends_sync_at = 0;
constexpr std::int64_t kHeartbeatMinIntervalSec = 10;
constexpr std::int64_t kHeartbeatPeriodicSec = 60;
constexpr std::int64_t kLibrarySyncIntervalSec = 20;
constexpr std::int64_t kFriendsSyncIntervalSec = 60;
std::string g_next_reason = "startup";
std::string g_device_token;
std::string g_live_state = "browsing";
std::string g_active_source_type;
std::string g_active_playlist_id;
std::string g_active_playlist_name;

std::string json_escape_small(const std::string &in, std::size_t max_len = 64)
{
    std::string out;
    out.reserve(std::min(in.size(), max_len));
    for (std::size_t i = 0; i < in.size() && out.size() < max_len; ++i)
    {
        const unsigned char c = static_cast<unsigned char>(in[i]);
        if (c == '"' || c == '\\')
        {
            out.push_back('\\');
            out.push_back(static_cast<char>(c));
        }
        else if (c >= 0x20 && c != 0x7f)
        {
            out.push_back(static_cast<char>(c));
        }
        else if (c == '\t' || c == '\r' || c == '\n')
        {
            out.push_back(' ');
        }
    }
    return out;
}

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

bool write_small_file(const std::string &path, const std::string &content)
{
    const std::string tmp = path + ".tmp";
    std::FILE *f = std::fopen(tmp.c_str(), "wb");
    if (!f)
        return false;
    const std::size_t written =
        content.empty() ? 0 : std::fwrite(content.data(), 1, content.size(), f);
    const int close_rc = std::fclose(f);
    if (written != content.size() || close_rc != 0)
    {
        std::remove(tmp.c_str());
        return false;
    }
    if (std::rename(tmp.c_str(), path.c_str()) != 0)
    {
        std::remove(tmp.c_str());
        return false;
    }
    return true;
}

std::string read_existing_fingerprint()
{
    const std::string path = tv_data_file("license_seed.txt");
    auto trim_seed = [](std::string s) {
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' '))
            s.pop_back();
        return s;
    };
    const std::string seed = trim_seed(read_small_file(path));
    if (seed.size() >= 16)
        return seed;

    // Fallback: reuse an existing console identity before ever generating a new one
    // (protects against transient sandbox fallback / profile switches).
    const std::string alt = tv::storage::find_legacy_identity_seed();
    if (alt.size() >= 16)
    {
        (void)write_small_file(path, alt);
        return alt;
    }

    return {};
}

std::string ensure_fingerprint()
{
    std::string seed = read_existing_fingerprint();
    if (seed.size() >= 16)
        return seed;

    const std::string path = tv_data_file("license_seed.txt");

    // Generate a high-entropy console-local hex fingerprint (persisted in app data).
    unsigned char rnd[16] = {};
    if (RAND_bytes(rnd, sizeof(rnd)) != 1)
    {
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
        std::memcpy(rnd, &a, 8);
        std::memcpy(rnd + 8, &b, 8);
    }
    char hex[48];
    static constexpr char kHex[] = "0123456789abcdef";
    std::memcpy(hex, "ps5-", 4);
    for (int i = 0; i < 16; ++i)
    {
        hex[4 + i * 2] = kHex[(rnd[i] >> 4) & 0x0f];
        hex[5 + i * 2] = kHex[rnd[i] & 0x0f];
    }
    hex[36] = '\0';
    seed = hex;
    write_small_file(path, seed);
    return seed;
}

std::string json_get_string(const std::string &json, const char *key)
{
    const std::string needle = std::string("\"") + key + "\"";
    std::size_t search_from = 0;
    while (search_from < json.size())
    {
        std::size_t pos = json.find(needle, search_from);
        if (pos == std::string::npos)
            return {};
        std::size_t after_key = pos + needle.size();
        while (after_key < json.size() && (json[after_key] == ' ' || json[after_key] == '\t'))
            ++after_key;
        if (after_key >= json.size() || json[after_key] != ':')
        {
            search_from = pos + needle.size();
            continue;
        }
        std::size_t val = after_key + 1;
        while (val < json.size() && (json[val] == ' ' || json[val] == '\t' || json[val] == '\r' || json[val] == '\n'))
            ++val;
        if (val >= json.size() || json[val] != '"')
            return {}; // null, number, bool, or object — never bleed into next key
        ++val;
        std::string out;
        while (val < json.size() && json[val] != '"')
        {
            if (json[val] == '\\' && val + 1 < json.size())
            {
                ++val;
                const char esc = json[val];
                if (esc == 'n')
                    out.push_back('\n');
                else if (esc == 'r')
                    out.push_back('\r');
                else if (esc == 't')
                    out.push_back('\t');
                else if (esc == 'u' && val + 4 < json.size())
                {
                    unsigned int cp = 0;
                    bool valid_hex = true;
                    for (int h = 1; h <= 4; ++h)
                    {
                        const char ch = json[val + h];
                        cp <<= 4;
                        if (ch >= '0' && ch <= '9')
                            cp |= static_cast<unsigned int>(ch - '0');
                        else if (ch >= 'a' && ch <= 'f')
                            cp |= static_cast<unsigned int>(ch - 'a' + 10);
                        else if (ch >= 'A' && ch <= 'F')
                            cp |= static_cast<unsigned int>(ch - 'A' + 10);
                        else
                            valid_hex = false;
                    }
                    if (valid_hex)
                    {
                        if (cp < 0x80u)
                            out.push_back(static_cast<char>(cp));
                        else if (cp < 0x800u)
                        {
                            out.push_back(static_cast<char>(0xc0u | (cp >> 6)));
                            out.push_back(static_cast<char>(0x80u | (cp & 0x3fu)));
                        }
                        else
                        {
                            out.push_back(static_cast<char>(0xe0u | (cp >> 12)));
                            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3fu)));
                            out.push_back(static_cast<char>(0x80u | (cp & 0x3fu)));
                        }
                        val += 4;
                    }
                }
                else
                {
                    out.push_back(esc);
                }
            }
            else
            {
                out.push_back(json[val]);
            }
            ++val;
        }
        return out;
    }
    return {};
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
    if (out->size() + total > kMaxResponseBytes)
        return 0;
    out->append(ptr, total);
    return total;
}

// ---- Ed25519 license certificate verification ----------------------------------

int b64_val(unsigned char c)
{
    if (c >= 'A' && c <= 'Z')
        return c - 'A';
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 26;
    if (c >= '0' && c <= '9')
        return c - '0' + 52;
    if (c == '+')
        return 62;
    if (c == '/')
        return 63;
    return -1;
}

bool base64_decode(const std::string &in, std::vector<unsigned char> *out)
{
    out->clear();
    int val = 0;
    int valb = -8;
    for (unsigned char c : in)
    {
        if (c == '=' || c == '\r' || c == '\n' || c == ' ' || c == '\t')
            continue;
        const int d = b64_val(c);
        if (d < 0)
            return false;
        val = (val << 6) + d;
        valb += 6;
        if (valb >= 0)
        {
            out->push_back(static_cast<unsigned char>((val >> valb) & 0xff));
            valb -= 8;
        }
    }
    return true;
}

// Skip JSON whitespace starting at `pos`.
void skip_ws(const std::string &s, std::size_t &pos)
{
    while (pos < s.size() &&
           (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\r' || s[pos] == '\n'))
        ++pos;
}

// Parse a raw JSON string token starting at '"' and return its unescaped text
// plus its exact raw token slice `[start, pos)`.
bool parse_json_string_token(const std::string &s, std::size_t &pos,
                             std::string *raw_out, std::string *decoded_out)
{
    if (pos >= s.size() || s[pos] != '"')
        return false;
    const std::size_t start = pos;
    ++pos;
    std::string decoded;
    while (pos < s.size())
    {
        const char c = s[pos];
        if (c == '"')
        {
            ++pos;
            if (raw_out)
                *raw_out = s.substr(start, pos - start);
            if (decoded_out)
                *decoded_out = std::move(decoded);
            return true;
        }
        if (c == '\\')
        {
            if (pos + 1 >= s.size())
                return false;
            ++pos;
            const char esc = s[pos];
            if (esc == 'n')
                decoded.push_back('\n');
            else if (esc == 'r')
                decoded.push_back('\r');
            else if (esc == 't')
                decoded.push_back('\t');
            else
                decoded.push_back(esc);
            ++pos;
        }
        else
        {
            decoded.push_back(c);
            ++pos;
        }
    }
    return false;
}

// Extract the raw slice of a JSON value starting at `pos` (handles primitives,
// strings, arrays, and nested objects).
bool extract_json_value_raw(const std::string &s, std::size_t &pos, std::string *raw_out)
{
    skip_ws(s, pos);
    if (pos >= s.size())
        return false;
    const std::size_t start = pos;
    const char c = s[pos];
    if (c == '"')
    {
        return parse_json_string_token(s, pos, raw_out, nullptr);
    }
    if (c == '{' || c == '[')
    {
        const char open = c;
        const char close = (c == '{') ? '}' : ']';
        int depth = 1;
        bool in_str = false;
        ++pos;
        while (pos < s.size() && depth > 0)
        {
            const char ch = s[pos];
            if (in_str)
            {
                if (ch == '\\' && pos + 1 < s.size())
                    ++pos;
                else if (ch == '"')
                    in_str = false;
            }
            else
            {
                if (ch == '"')
                    in_str = true;
                else if (ch == open)
                    ++depth;
                else if (ch == close)
                    --depth;
            }
            ++pos;
        }
        if (depth != 0)
            return false;
        if (raw_out)
            *raw_out = s.substr(start, pos - start);
        return true;
    }
    // Primitive (number, true, false, null)
    while (pos < s.size())
    {
        const char ch = s[pos];
        if (ch == ',' || ch == '}' || ch == ']' ||
            ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n')
            break;
        ++pos;
    }
    if (pos == start)
        return false;
    if (raw_out)
        *raw_out = s.substr(start, pos - start);
    return true;
}

// Parse a top-level JSON object into a map of key -> raw value slice.
bool parse_json_object(const std::string &obj, std::map<std::string, std::string> *fields)
{
    fields->clear();
    std::size_t pos = 0;
    skip_ws(obj, pos);
    if (pos >= obj.size() || obj[pos] != '{')
        return false;
    ++pos;
    skip_ws(obj, pos);
    if (pos < obj.size() && obj[pos] == '}')
        return true;
    while (pos < obj.size())
    {
        skip_ws(obj, pos);
        std::string key;
        if (!parse_json_string_token(obj, pos, nullptr, &key))
            return false;
        skip_ws(obj, pos);
        if (pos >= obj.size() || obj[pos] != ':')
            return false;
        ++pos;
        std::string val_raw;
        if (!extract_json_value_raw(obj, pos, &val_raw))
            return false;
        (*fields)[key] = std::move(val_raw);
        skip_ws(obj, pos);
        if (pos < obj.size() && obj[pos] == ',')
        {
            ++pos;
            continue;
        }
        if (pos < obj.size() && obj[pos] == '}')
            return true;
        return false;
    }
    return false;
}

// Build canonical JSON matching server's canonicalJson() (sorted keys, no extra spaces).
bool canonicalize_json_value(const std::string &raw, std::string *out)
{
    std::size_t pos = 0;
    skip_ws(raw, pos);
    if (pos >= raw.size())
        return false;
    if (raw[pos] == '{')
    {
        std::map<std::string, std::string> fields;
        if (!parse_json_object(raw.substr(pos), &fields))
            return false;
        out->push_back('{');
        bool first = true;
        for (const auto &kv : fields)
        {
            if (!first)
                out->push_back(',');
            first = false;
            out->push_back('"');
            out->append(kv.first);
            out->append("\":");
            if (!canonicalize_json_value(kv.second, out))
                return false;
        }
        out->push_back('}');
        return true;
    }
    out->append(raw.substr(pos));
    return true;
}

std::string json_raw_find_value(const std::string &json, const char *key)
{
    const std::string needle = std::string("\"") + key + "\"";
    std::size_t from = 0;
    while (from < json.size())
    {
        const std::size_t pos = json.find(needle, from);
        if (pos == std::string::npos)
            return {};
        std::size_t after = pos + needle.size();
        skip_ws(json, after);
        if (after >= json.size() || json[after] != ':')
        {
            from = pos + needle.size();
            continue;
        }
        ++after;
        std::string raw;
        if (extract_json_value_raw(json, after, &raw))
            return raw;
        return {};
    }
    return {};
}

// Convert ISO-8601 UTC timestamp "YYYY-MM-DDTHH:MM:SS(.sss)Z" to Unix seconds (0 on failure).
std::int64_t parse_iso8601_utc(const std::string &iso)
{
    if (iso.size() < 19)
        return 0;
    int year = 0, month = 0, day = 0, hour = 0, min = 0, sec = 0;
    if (std::sscanf(iso.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d",
                    &year, &month, &day, &hour, &min, &sec) != 6)
        return 0;
    if (year < 1970 || month < 1 || month > 12 || day < 1 || day > 31)
        return 0;
    // Howard Hinnant's days-from-civil algorithm.
    const std::int64_t y = year - (month <= 2 ? 1 : 0);
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const std::int64_t yoe = y - era * 400;
    const std::int64_t mp = month + (month > 2 ? -3 : 9);
    const std::int64_t doy = (153 * mp + 2) / 5 + day - 1;
    const std::int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const std::int64_t days = era * 146097 + doe - 719468;
    return days * 86400LL + hour * 3600LL + min * 60LL + sec;
}

bool verify_ed25519_signature(const std::string &canonical_payload, const std::string &sig_b64)
{
    std::vector<unsigned char> sig;
    if (!base64_decode(sig_b64, &sig) || sig.size() != 64)
        return false;
    EVP_PKEY *pkey = EVP_PKEY_new_raw_public_key(
        EVP_PKEY_ED25519, nullptr, kPanelEd25519PubKey, sizeof(kPanelEd25519PubKey));
    if (!pkey)
        return false;
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    bool verified = false;
    if (ctx)
    {
        if (EVP_DigestVerifyInit(ctx, nullptr, nullptr, nullptr, pkey) == 1)
        {
            verified = EVP_DigestVerify(
                           ctx,
                           sig.data(), sig.size(),
                           reinterpret_cast<const unsigned char *>(canonical_payload.data()),
                           canonical_payload.size()) == 1;
        }
        EVP_MD_CTX_free(ctx);
    }
    EVP_PKEY_free(pkey);
    return verified;
}

struct VerifiedCertInfo
{
    bool valid = false;
    std::string mac_address;
    std::string status;
    bool usable = false;
    int days_remaining = 0;
    std::int64_t server_time = 0;
    std::int64_t grace_until = 0;
};

VerifiedCertInfo verify_certificate_from_response(const std::string &body)
{
    VerifiedCertInfo info;
    const std::string cert_raw = json_raw_find_value(body, "certificate");
    if (cert_raw.empty())
        return info;
    const std::string alg = json_get_string(cert_raw, "alg");
    if (alg != "Ed25519")
        return info;
    const std::string sig_b64 = json_get_string(cert_raw, "signature_b64");
    const std::string payload_raw = json_raw_find_value(cert_raw, "payload");
    if (sig_b64.empty() || payload_raw.empty())
        return info;

    std::string canonical;
    if (!canonicalize_json_value(payload_raw, &canonical))
        return info;
    if (!verify_ed25519_signature(canonical, sig_b64))
        return info;

    info.valid = true;
    info.mac_address = json_get_string(payload_raw, "mac_address");
    info.status = json_get_string(payload_raw, "status");
    info.usable = json_get_bool(payload_raw, "usable", false);
    info.days_remaining = json_get_int(payload_raw, "days_remaining", 0);
    info.server_time = parse_iso8601_utc(json_get_string(payload_raw, "server_time"));
    info.grace_until = parse_iso8601_utc(json_get_string(payload_raw, "grace_until"));
    return info;
}

bool parse_handshake_into(const std::string &body, ptv::platform::LicenseState *out,
                          bool require_signature, VerifiedCertInfo *cert_out = nullptr)
{
    const VerifiedCertInfo cert = verify_certificate_from_response(body);
    if (cert_out)
        *cert_out = cert;
    if (require_signature && !cert.valid)
        return false;

    const std::string mac = cert.valid ? cert.mac_address : json_get_string(body, "mac_address");
    if (mac.empty())
        return false;
    // Prevent mixing a valid cert from one device with metadata from another.
    const std::string top_mac = json_get_string(body, "mac_address");
    if (cert.valid && !top_mac.empty() && top_mac != cert.mac_address)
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
    out->offer_claimed = json_get_bool(body, "offer_claimed", false);
    if (cert.valid)
    {
        out->status = cert.status.empty() ? "trial" : cert.status;
        out->usable = cert.usable;
        out->days_remaining = cert.days_remaining;
    }
    else
    {
        out->status = json_get_string(body, "status");
        if (out->status.empty())
            out->status = "trial";
        out->usable = json_get_bool(body, "usable", true);
        out->days_remaining = json_get_int(body, "days_remaining", 30);
    }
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

std::vector<ptv::platform::RemotePlaylist> parse_remote_playlists(const std::string &body,
                                                                 bool *parsed_ok = nullptr)
{
    if (parsed_ok)
        *parsed_ok = false;
    std::vector<ptv::platform::RemotePlaylist> out;
    std::size_t pos = body.find("\"playlists\"");
    if (pos == std::string::npos)
        return out;
    pos = body.find('[', pos);
    if (pos == std::string::npos)
        return out;
    if (parsed_ok)
        *parsed_ok = true;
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
        pl.id = json_get_string(obj, "id");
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

std::vector<ptv::platform::RemotePlaylist> fetch_remote_playlists(const std::string &token,
                                                                 bool *fetch_ok)
{
    if (fetch_ok)
        *fetch_ok = false;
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
        curl_easy_setopt(easy, CURLOPT_PROTOCOLS_STR, "https");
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
        record_network_sample(easy, rc, http_code);
        curl_slist_free_all(headers);
        curl_easy_cleanup(easy);
    }
    if (http_code >= 200 && http_code < 300)
        return parse_remote_playlists(response, fetch_ok);
    return {};
}

void *handshake_worker(void *)
{
    std::string fp = read_existing_fingerprint();
    if (fp.empty() && !tv::storage::elevated())
    {
        // Never mint a new random device identity inside the volatile /download0 sandbox
        // when filesystem elevation failed (e.g. jailbreak not loaded yet).
        ptv::platform::LicenseState next;
        next.active = true;
        next.ready = true;
        next.refreshing = false;
        next.usable = false;
        next.status = "storage_unavailable";
        next.portal_url = kDefaultPortalUrl;
        next.error = "Acces systeme indisponible. Verifiez votre jailbreak et relancez ApazPlayer.";
        const std::lock_guard<std::mutex> guard(g_lock);
        g_state = next;
        g_worker_busy = false;
        return nullptr;
    }
    if (fp.empty())
        fp = ensure_fingerprint();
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
    const char *raw_lang = ptv::interface_language();
    std::string panel_lang = "en";
    if (raw_lang)
    {
        const std::string l(raw_lang);
        if (l == "fr" || l == "en" || l == "es" || l == "pt" || l == "ar" ||
            l == "ja" || l == "zh" || l == "ru" || l == "de" || l == "it" || l == "nl" ||
            l == "pl" || l == "tr")
            panel_lang = l;
    }
    char counts_buf[256];
    std::snprintf(counts_buf, sizeof(counts_buf),
                  ",\"lang\":\"%s\",\"reason\":\"%s\",\"local_sources_count\":%d,\"local_xtream_count\":%d,\"local_m3u_count\":%d",
                  panel_lang.c_str(), reason.c_str(), local_total, local_xtream, local_m3u);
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
        curl_easy_setopt(easy, CURLOPT_PROTOCOLS_STR, "https");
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
        record_network_sample(easy, rc, http_code);
        curl_slist_free_all(headers);
        curl_easy_cleanup(easy);
    }

    ptv::platform::LicenseState next;
    bool ok = false;
    if (http_code >= 200 && http_code < 300)
    {
        VerifiedCertInfo cert;
        ok = parse_handshake_into(response, &next, /*require_signature=*/true, &cert);
        if (ok)
        {
            // Store only the server-signed response (license_cache_ts.txt is no longer trusted).
            write_small_file(cache_path, response);
        }
    }
    else if (http_code == 402 || http_code == 403)
    {
        // Explicit expired / banned response: wipe local cache and never fall back to it.
        std::remove(cache_path.c_str());
        parse_handshake_into(response, &next, /*require_signature=*/false);
        next.active = true;
        next.ready = true;
        next.refreshing = false;
        next.usable = false;
        if (next.status.empty() || next.status == "trial")
            next.status = (http_code == 403) ? "banned" : "expired";
        if (next.portal_url.empty())
            next.portal_url = kDefaultPortalUrl;
        ok = true;
    }
    if (!ok && !cached.empty())
    {
        VerifiedCertInfo cached_cert;
        ok = parse_handshake_into(cached, &next, /*require_signature=*/true, &cached_cert);
        if (ok)
        {
            const std::int64_t now_ts = static_cast<std::int64_t>(ptv::platform::unix_time());
            if (now_ts >= kMinValidClockUnix)
            {
                if (cached_cert.server_time > 0 &&
                    now_ts < (cached_cert.server_time - kClockSkewToleranceSeconds))
                {
                    next.usable = false;
                    next.error = "Horloge systeme invalide. Connexion requise pour verifier la licence.";
                }
                else if (cached_cert.grace_until > 0 && now_ts > cached_cert.grace_until)
                {
                    next.usable = false;
                    next.error = "Delai hors-ligne depasse. Reconnectez la PS5 a Internet.";
                }
            }
        }
        else
        {
            // Cache file exists on disk but signature failed -> tampered locally.
            next.active = true;
            next.ready = true;
            next.refreshing = false;
            next.usable = false;
            next.status = "tampered";
            next.portal_url = kDefaultPortalUrl;
            next.error = "Fichier de licence modifie ou corrompu. Connexion requise.";
            ok = true;
        }
    }
    if (!ok)
    {
        next.active = true;
        next.ready = true;
        next.refreshing = false;
        next.usable = true; // Ne pas bloquer sans réseau au tout premier démarrage
        next.status = "offline";
        next.portal_url = kDefaultPortalUrl;
        next.error = "Serveur d'activation temporairement injoignable.";
    }

    std::vector<ptv::platform::RemotePlaylist> remote_playlists;
    bool playlists_fetch_ok = false;
    std::string fresh_token;
void sync_library_with_panel(const std::string &token);

    if (http_code >= 200 && http_code < 300 && ok && next.usable)
    {
        fresh_token = json_get_string(response, "device_token");
        remote_playlists = fetch_remote_playlists(fresh_token, &playlists_fetch_ok);
        sync_library_with_panel(fresh_token);
    }

    const std::lock_guard<std::mutex> guard(g_lock);
    if (!fresh_token.empty())
        g_device_token = std::move(fresh_token);
    const bool already_dismissed = g_state.ready && !g_state.welcome_pending;
    if (already_dismissed)
        next.welcome_pending = false;
    g_state = next;
    if (playlists_fetch_ok)
    {
        g_pending_playlists = std::move(remote_playlists);
        g_playlists_ready = true;
    }
    g_worker_busy = false;
    return nullptr;
}

std::string sha256_hex(const std::string &input)
{
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int len = 0;
    if (EVP_Digest(input.data(), input.size(), digest, &len, EVP_sha256(), nullptr) != 1)
        return {};
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (unsigned int i = 0; i < len; ++i)
    {
        out.push_back(kHex[(digest[i] >> 4) & 0x0f]);
        out.push_back(kHex[digest[i] & 0x0f]);
    }
    return out;
}

std::string trim_copy(std::string s)
{
    const auto is_ws = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!s.empty() && is_ws(static_cast<unsigned char>(s.front())))
        s.erase(s.begin());
    while (!s.empty() && is_ws(static_cast<unsigned char>(s.back())))
        s.pop_back();
    return s;
}

std::string canonical_source_id_ps5(int kind, const std::string &url, const std::string &user,
                                    const std::string &pass)
{
    if (kind == 2)
    {
        std::string server = trim_copy(url);
        for (char &c : server)
            c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
        if (!server.empty() && server.back() != '/')
            server.push_back('/');
        return sha256_hex("apaz-src:xtream|" + server + "|" + trim_copy(user) + "|" + pass).substr(0, 32);
    }
    if (kind == 1)
    {
        const std::string clean = trim_copy(url);
        if (!clean.empty())
            return sha256_hex("apaz-src:m3u|" + clean).substr(0, 32);
    }
    return {};
}

bool extract_xtream_provider_id(const std::string &stream_url, std::string &out_kind,
                                std::string &out_provider_id)
{
    if (stream_url.find("/movie/") != std::string::npos)
        out_kind = "movies";
    else if (stream_url.find("/series/") != std::string::npos)
        out_kind = "series";
    else
        return false;

    std::string tail = stream_url;
    const auto q = tail.find_first_of("?#");
    if (q != std::string::npos)
        tail.resize(q);
    const auto slash = tail.rfind('/');
    if (slash == std::string::npos || slash + 1 >= tail.size())
        return false;
    std::string seg = tail.substr(slash + 1);
    const auto dot = seg.rfind('.');
    if (dot != std::string::npos)
        seg.resize(dot);
    if (seg.empty())
        return false;
    for (char c : seg)
        if (c < '0' || c > '9')
            return false;
    out_provider_id = std::move(seg);
    return true;
}

std::string ps5_json_escape(const std::string &s)
{
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s)
    {
        if (c == '\\')
            out += "\\\\";
        else if (c == '"')
            out += "\\\"";
        else if (c == '\b')
            out += "\\b";
        else if (c == '\f')
            out += "\\f";
        else if (c == '\n')
            out += "\\n";
        else if (c == '\r')
            out += "\\r";
        else if (c == '\t')
            out += "\\t";
        else if (c < 0x20)
        {
            char buf[8];
            std::snprintf(buf, sizeof(buf), "\\u%04x", c);
            out += buf;
        }
        else
            out.push_back(static_cast<char>(c));
    }
    return out;
}

bool extract_vod_fav_provider_id(const std::string &id, std::string &out_provider_id)
{
    if (id.compare(0, 4, "vod:") != 0)
        return false;
    const auto p1 = id.find(':', 4);
    if (p1 == std::string::npos)
        return false;
    const auto p2 = id.find(':', p1 + 1);
    if (p2 == std::string::npos || p2 + 1 >= id.size())
        return false;
    out_provider_id = id.substr(p2 + 1);
    return !out_provider_id.empty();
}

std::string build_ps5_library_snapshot()
{
    sqlite3 *db = nullptr;
    if (sqlite3_open_v2(tv_data_file("prosperotv-library.sqlite3"), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK || !db)
    {
        if (db)
            sqlite3_close(db);
        return {};
    }

    const auto col_str = [](sqlite3_stmt *s, int col) -> std::string {
        const unsigned char *txt = sqlite3_column_text(s, col);
        return txt ? reinterpret_cast<const char *>(txt) : "";
    };

    // Map PS5 numeric source fingerprint -> canonical 32-hex ApazPlayer source id
    std::map<std::string, std::string> fp_to_canon;
    {
        sqlite3_stmt *sstmt = nullptr;
        if (sqlite3_prepare_v2(db, "SELECT kind, url, username, password FROM sources;", -1, &sstmt, nullptr) == SQLITE_OK && sstmt)
        {
            while (sqlite3_step(sstmt) == SQLITE_ROW)
            {
                const int skind = sqlite3_column_int(sstmt, 0);
                const std::string surl = col_str(sstmt, 1);
                const std::string suser = col_str(sstmt, 2);
                const std::string spass = col_str(sstmt, 3);
                const std::string canon = canonical_source_id_ps5(skind, surl, suser, spass);
                if (canon.size() != 32)
                    continue;
                std::uint64_t fp = 0;
                if (skind == 2)
                    fp = iptv::XtreamSourceId({surl, suser, spass});
                else if (skind == 1)
                    fp = iptv::CustomSourceId(surl);
                if (fp != 0)
                    fp_to_canon[std::to_string(fp)] = canon;
            }
            sqlite3_finalize(sstmt);
        }
    }

    const char *sql =
        "SELECT s.kind, s.url, s.username, s.password, r.updated, r.name, r.url, p.position, p.duration, "
        "CASE WHEN r.logo <> '' THEN r.logo "
        "WHEN r.series <> '' THEN COALESCE("
        "(SELECT r2.logo FROM resume_items r2 WHERE r2.series = r.series AND r2.logo <> '' ORDER BY r2.updated DESC LIMIT 1), "
        "(SELECT f.logo FROM apaz_media_favorites f WHERE f.id = r.series AND f.logo <> '' LIMIT 1), '') "
        "ELSE '' END AS eff_logo, "
        "r.series "
        "FROM resume_items r "
        "JOIN sources s ON s.id = r.source "
        "JOIN playback_progress p ON p.channel = r.channel "
        "WHERE p.position > 0 AND (p.duration = 0 OR p.position < p.duration) "
        "ORDER BY r.updated DESC LIMIT 50;";

    sqlite3_stmt *stmt = nullptr;
    std::string hist = "[";
    std::string pos = "{";
    std::string my_list = "[";
    std::set<std::string> seen_item_ids;
    bool first_h = true;
    bool first_p = true;
    bool first_m = true;
    int count = 0;
    int fav_count = 0;

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK && stmt)
    {
        while (sqlite3_step(stmt) == SQLITE_ROW)
        {
            const int skind = sqlite3_column_int(stmt, 0);
            const std::string surl = col_str(stmt, 1);
            const std::string suser = col_str(stmt, 2);
            const std::string spass = col_str(stmt, 3);
            const std::int64_t updated_raw = sqlite3_column_int64(stmt, 4);
            const std::string name = col_str(stmt, 5);
            const std::string stream_url = col_str(stmt, 6);
            const double pos_sec = static_cast<double>(sqlite3_column_int64(stmt, 7)) / 1000000.0;
            const double dur_sec = static_cast<double>(sqlite3_column_int64(stmt, 8)) / 1000000.0;
            const std::string logo = col_str(stmt, 9);
            const std::string series_col = col_str(stmt, 10);
            const std::int64_t updated_ms = updated_raw > 1000000000000LL ? updated_raw : updated_raw * 1000LL;

            std::string media_kind;
            std::string provider_id;
            if (!extract_xtream_provider_id(stream_url, media_kind, provider_id))
                continue;
            // For series episodes, prefer parent series ID so all episodes share one Resume card & poster.
            if (media_kind == "series" && !series_col.empty())
            {
                std::string parent_pid;
                if (extract_vod_fav_provider_id(series_col, parent_pid) && !parent_pid.empty())
                    provider_id = parent_pid;
                else if (std::all_of(series_col.begin(), series_col.end(), [](unsigned char c) { return c >= '0' && c <= '9'; }))
                    provider_id = series_col;
            }
            const std::string canon_src = canonical_source_id_ps5(skind, surl, suser, spass);
            if (canon_src.size() != 32)
                continue;
            std::string id_in = canon_src;
            id_in.push_back('\0');
            id_in += media_kind;
            id_in.push_back('\0');
            id_in += provider_id;
            const std::string item_id = sha256_hex(id_in).substr(0, 24);
            if (item_id.size() != 24 || !seen_item_ids.insert(item_id).second)
                continue;

            char num_buf[128];
            std::snprintf(num_buf, sizeof(num_buf), "%.2f", pos_sec);
            const std::string pos_str(num_buf);
            std::snprintf(num_buf, sizeof(num_buf), "%.2f", dur_sec);
            const std::string dur_str(num_buf);

            if (!first_h)
                hist.push_back(',');
            first_h = false;
            hist += "{\"source\":\"" + canon_src + "\",\"kind\":\"" + media_kind +
                    "\",\"id\":\"" + item_id + "\",\"title\":\"" + ps5_json_escape(name) +
                    "\",\"name\":\"" + ps5_json_escape(name) + "\",\"position\":" + pos_str +
                    ",\"duration\":" + dur_str + ",\"completed\":false,\"at\":" +
                    std::to_string(updated_ms);
            if (!logo.empty() && (logo.starts_with("http://") || logo.starts_with("https://")))
                hist += ",\"posterUrl\":\"" + ps5_json_escape(logo) + "\"";
            hist.push_back('}');

            if (!first_p)
                pos.push_back(',');
            first_p = false;
            pos += "\"apaz-position:" + canon_src + ":" + media_kind + ":" + item_id +
                   ":\":{\"position\":" + std::to_string(static_cast<long long>(pos_sec)) +
                   ",\"duration\":" + std::to_string(static_cast<long long>(dur_sec)) +
                   ",\"updated_at\":" + std::to_string(updated_ms) + "}";
            ++count;
        }
        sqlite3_finalize(stmt);
    }

    // Export My List (movies & series favorites) from apaz_media_favorites
    if (!fp_to_canon.empty())
    {
        sqlite3_stmt *mstmt = nullptr;
        const char *msql =
            "SELECT source, kind, id, title, detail, logo FROM apaz_media_favorites ORDER BY rowid DESC LIMIT 100;";
        if (sqlite3_prepare_v2(db, msql, -1, &mstmt, nullptr) == SQLITE_OK && mstmt)
        {
            while (sqlite3_step(mstmt) == SQLITE_ROW)
            {
                const std::string src_fp = col_str(mstmt, 0);
                const auto it = fp_to_canon.find(src_fp);
                if (it == fp_to_canon.end())
                    continue;
                const int mkind = sqlite3_column_int(mstmt, 1);
                if (mkind != 0 && mkind != 1)
                    continue;
                const std::string media_kind = mkind == 0 ? "movies" : "series";
                const std::string raw_id = col_str(mstmt, 2);
                std::string provider_id;
                if (!extract_vod_fav_provider_id(raw_id, provider_id))
                    continue;
                const std::string &canon_src = it->second;
                std::string id_in = canon_src;
                id_in.push_back('\0');
                id_in += media_kind;
                id_in.push_back('\0');
                id_in += provider_id;
                const std::string item_id = sha256_hex(id_in).substr(0, 24);
                if (item_id.size() != 24)
                    continue;

                const std::string title = col_str(mstmt, 3);
                const std::string detail = col_str(mstmt, 4);
                const std::string logo = col_str(mstmt, 5);

                if (!first_m)
                    my_list.push_back(',');
                first_m = false;
                my_list += "{\"source\":\"" + canon_src + "\",\"kind\":\"" + media_kind +
                           "\",\"id\":\"" + item_id + "\",\"name\":\"" + ps5_json_escape(title) +
                           "\",\"title\":\"" + ps5_json_escape(title) + "\",\"category\":\"" +
                           ps5_json_escape(detail) + "\"";
                if (!logo.empty())
                    my_list += ",\"posterUrl\":\"" + ps5_json_escape(logo) + "\"";
                my_list.push_back('}');
                ++fav_count;
            }
            sqlite3_finalize(mstmt);
        }
    }

    sqlite3_close(db);

    if (count == 0 && fav_count == 0)
        return {};
    hist.push_back(']');
    pos.push_back('}');
    my_list.push_back(']');
    std::string out = "{";
    bool need_comma = false;
    if (count > 0)
    {
        out += "\"watch_history\":" + hist + ",\"resume_positions\":" + pos;
        need_comma = true;
    }
    if (fav_count > 0)
    {
        if (need_comma)
            out.push_back(',');
        out += "\"my_list\":" + my_list;
    }
    out.push_back('}');
    return out;
}

std::string sanitize_profile_id(const std::string &raw)
{
    std::string out;
    for (unsigned char c : raw)
    {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')
            out.push_back(static_cast<char>(c));
        else if (c >= 'A' && c <= 'Z')
            out.push_back(static_cast<char>(c - 'A' + 'a'));
    }
    if (out.size() > 32)
        out.resize(32);
    return out.empty() ? "principal" : out;
}

std::string read_active_profile_id()
{
    const std::lock_guard<std::mutex> guard(g_lock);
    return g_active_profile_id.empty() ? "principal" : g_active_profile_id;
}

void sync_library_with_panel(const std::string &token)
{
    if (token.empty())
        return;

    const std::string profile_id = read_active_profile_id();
    const bool is_principal = (profile_id == "principal");
    const std::string cache_name = is_principal ? "library_sync_cache.json"
                                                : ("library_sync_cache_v2_" + profile_id + ".json");
    const std::string cache_path = tv_data_file(cache_name.c_str());
    // For Principal, push local disk favorites/history; for secondary profiles
    // (Famille, Invité, Enfants), push only that profile's in-memory snapshot.
    std::string snapshot;
    std::vector<std::string> removed_keys;
    if (is_principal)
    {
        snapshot = build_ps5_library_snapshot();
    }
    else
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        if (g_pending_profile_snapshot_id == profile_id && !g_pending_profile_snapshot.empty())
        {
            snapshot = std::move(g_pending_profile_snapshot);
            g_pending_profile_snapshot.clear();
            g_pending_profile_snapshot_id.clear();
        }
    }
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        if (g_pending_removed_profile == profile_id && !g_pending_removed_keys.empty())
        {
            removed_keys = std::move(g_pending_removed_keys);
            g_pending_removed_keys.clear();
            g_pending_removed_profile.clear();
        }
    }
    if (!removed_keys.empty())
    {
        std::string rhist = "\"removed_history_keys\":[";
        std::string rpos = "\"removed_resume_keys\":[";
        for (std::size_t i = 0; i < removed_keys.size(); ++i)
        {
            if (i > 0)
            {
                rhist.push_back(',');
                rpos.push_back(',');
            }
            const std::string esc = ps5_json_escape(removed_keys[i]);
            rhist += "\"" + esc + "\"";
            rpos += "\"apaz-position:" + esc + ":\"";
        }
        rhist.push_back(']');
        rpos.push_back(']');
        if (!snapshot.empty() && snapshot.back() == '}')
        {
            snapshot.pop_back();
            if (snapshot.size() > 1)
                snapshot.push_back(',');
            snapshot += rhist + "," + rpos + "}";
        }
        else
        {
            snapshot = "{" + rhist + "," + rpos + "}";
        }
    }
    const bool has_local_push = !snapshot.empty();

    CURL *easy = curl_easy_init();
    if (!easy)
        return;

    console_curl_setup(easy);
    struct curl_slist *headers = nullptr;
    const std::string auth = std::string("Authorization: Bearer ") + token;
    headers = curl_slist_append(headers, "Accept: application/json");
    headers = curl_slist_append(headers, auth.c_str());

    std::string url = std::string(kPanelLibraryUrl) + "?profile=" + profile_id + "&include_profiles=1";
    std::string response;
    curl_easy_setopt(easy, CURLOPT_URL, url.c_str());
    curl_easy_setopt(easy, CURLOPT_PROTOCOLS_STR, "https");
    if (has_local_push)
    {
        headers = curl_slist_append(headers, "Content-Type: application/json");
        curl_easy_setopt(easy, CURLOPT_POST, 1L);
        curl_easy_setopt(easy, CURLOPT_POSTFIELDS, snapshot.c_str());
        curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE, static_cast<long>(snapshot.size()));
    }
    curl_easy_setopt(easy, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(easy, CURLOPT_USERAGENT, kUserAgent);
    curl_easy_setopt(easy, CURLOPT_TIMEOUT, 12L);
    curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, 8L);
    curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, curl_write_cb);
    curl_easy_setopt(easy, CURLOPT_WRITEDATA, &response);

    const CURLcode rc = curl_easy_perform(easy);
    long http_code = 0;
    if (rc == CURLE_OK)
        curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &http_code);
    curl_slist_free_all(headers);
    curl_easy_cleanup(easy);

    if (rc == CURLE_OK && http_code >= 200 && http_code < 300 &&
        !response.empty() && response.size() <= kMaxResponseBytes &&
        response.find("\"synced\":true") != std::string::npos)
    {
        if (read_active_profile_id() != profile_id)
            return;
        write_small_file(cache_path, response);
        const std::lock_guard<std::mutex> guard(g_lock);
        g_pending_library_sync = std::move(response);
        g_pending_library_profile = profile_id;
        g_library_sync_ready = true;
    }
}

void sync_friends_with_panel(const std::string &token)
{
    if (token.empty())
        return;

    std::vector<std::pair<std::string, std::string>> marks;
    std::vector<PendingFriendRecSend> sends;
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        marks.swap(g_pending_friend_rec_marks);
        sends.swap(g_pending_friend_rec_sends);
    }

    for (const auto &s : sends)
    {
        if (s.to_account_id.empty() || s.title.empty())
            continue;
        CURL *easy = curl_easy_init();
        if (!easy)
            continue;
        console_curl_setup(easy);
        struct curl_slist *headers = nullptr;
        const std::string auth = std::string("Authorization: Bearer ") + token;
        headers = curl_slist_append(headers, "Content-Type: application/json");
        headers = curl_slist_append(headers, "Accept: application/json");
        headers = curl_slist_append(headers, auth.c_str());
        std::string body = std::string("{\"to_account_id\":\"") + json_escape_small(s.to_account_id, 64) +
                           "\",\"media_type\":\"" + (s.media_type == "series" ? "series" : "movie") +
                           "\",\"title\":\"" + json_escape_small(s.title, 180) + "\"";
        if (s.year.size() == 4)
            body += ",\"year\":" + s.year;
        std::string safe_poster = s.poster_url;
        if (safe_poster.rfind("http://image.tmdb.org/t/p/", 0) == 0)
            safe_poster.replace(0, 7, "https://");
        if (safe_poster.rfind("https://image.tmdb.org/t/p/", 0) == 0 && safe_poster.size() <= 500)
            body += ",\"poster_url\":\"" + json_escape_small(safe_poster, 500) + "\"";
        if (!s.note.empty())
            body += ",\"note\":\"" + json_escape_small(s.note, 200) + "\"";
        body += "}";
        std::string discard;
        curl_easy_setopt(easy, CURLOPT_URL, kPanelFriendsUrl);
        curl_easy_setopt(easy, CURLOPT_PROTOCOLS_STR, "https");
        curl_easy_setopt(easy, CURLOPT_POST, 1L);
        curl_easy_setopt(easy, CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
        curl_easy_setopt(easy, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(easy, CURLOPT_USERAGENT, kUserAgent);
        curl_easy_setopt(easy, CURLOPT_TIMEOUT, 10L);
        curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, 8L);
        curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, curl_write_cb);
        curl_easy_setopt(easy, CURLOPT_WRITEDATA, &discard);
        (void)curl_easy_perform(easy);
        curl_slist_free_all(headers);
        curl_easy_cleanup(easy);
    }

    for (const auto &entry : marks)
    {
        if (entry.first.empty() || entry.second.empty())
            continue;
        CURL *easy = curl_easy_init();
        if (!easy)
            continue;
        console_curl_setup(easy);
        struct curl_slist *headers = nullptr;
        const std::string auth = std::string("Authorization: Bearer ") + token;
        headers = curl_slist_append(headers, "Content-Type: application/json");
        headers = curl_slist_append(headers, "Accept: application/json");
        headers = curl_slist_append(headers, auth.c_str());
        const std::string body = std::string("{\"id\":\"") + json_escape_small(entry.first, 64) +
                                 "\",\"status\":\"" + json_escape_small(entry.second, 16) + "\"}";
        std::string discard;
        curl_easy_setopt(easy, CURLOPT_URL, kPanelFriendsUrl);
        curl_easy_setopt(easy, CURLOPT_PROTOCOLS_STR, "https");
        curl_easy_setopt(easy, CURLOPT_CUSTOMREQUEST, "PATCH");
        curl_easy_setopt(easy, CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
        curl_easy_setopt(easy, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(easy, CURLOPT_USERAGENT, kUserAgent);
        curl_easy_setopt(easy, CURLOPT_TIMEOUT, 10L);
        curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, 8L);
        curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, curl_write_cb);
        curl_easy_setopt(easy, CURLOPT_WRITEDATA, &discard);
        (void)curl_easy_perform(easy);
        curl_slist_free_all(headers);
        curl_easy_cleanup(easy);
    }

    CURL *easy = curl_easy_init();
    if (!easy)
        return;

    console_curl_setup(easy);
    struct curl_slist *headers = nullptr;
    const std::string auth = std::string("Authorization: Bearer ") + token;
    headers = curl_slist_append(headers, "Accept: application/json");
    headers = curl_slist_append(headers, auth.c_str());
    std::string response;
    curl_easy_setopt(easy, CURLOPT_URL, kPanelFriendsUrl);
    curl_easy_setopt(easy, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(easy, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(easy, CURLOPT_USERAGENT, kUserAgent);
    curl_easy_setopt(easy, CURLOPT_TIMEOUT, 10L);
    curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, 8L);
    curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, curl_write_cb);
    curl_easy_setopt(easy, CURLOPT_WRITEDATA, &response);
    const CURLcode rc = curl_easy_perform(easy);
    long http_code = 0;
    if (rc == CURLE_OK)
        curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &http_code);
    curl_slist_free_all(headers);
    curl_easy_cleanup(easy);

    if (rc == CURLE_OK && http_code >= 200 && http_code < 300 &&
        !response.empty() && response.size() <= 131072u &&
        response.find("\"received_recommendations\"") != std::string::npos)
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        g_pending_friends_sync = std::move(response);
        g_friends_sync_ready = true;
    }
}

void *heartbeat_worker(void *)
{
    // Wait briefly so the initial startup handshake obtains a device_token.
    sleep(8);
    for (;;)
    {
        std::string token;
        std::string state;
        std::string source_type;
        std::string playlist_id;
        std::string playlist_name;
        bool want_hb = false;
        bool want_sync = false;
        const std::int64_t now_sec = static_cast<std::int64_t>(std::time(nullptr));
        const std::string active_profile = read_active_profile_id();
        static std::string last_synced_profile;
        {
            const std::lock_guard<std::mutex> guard(g_lock);
            token = g_device_token;
            state = g_live_state.empty() ? "browsing" : g_live_state;
            source_type = g_active_source_type;
            playlist_id = g_active_playlist_id;
            playlist_name = g_active_playlist_name;
        }
        if (token.empty())
        {
            const std::string cached = read_small_file(tv_data_file("license_cache.json"));
            if (!cached.empty())
                token = json_get_string(cached, "device_token");
        }
        if (!token.empty())
        {
            {
                const std::lock_guard<std::mutex> guard(g_lock);
                const bool hb_elapsed =
                    (g_last_heartbeat_at == 0) ||
                    (now_sec < g_last_heartbeat_at) ||
                    (now_sec - g_last_heartbeat_at >= kHeartbeatPeriodicSec);
                const bool hb_cooldown_ok =
                    (g_last_heartbeat_at == 0) ||
                    (now_sec < g_last_heartbeat_at) ||
                    (now_sec - g_last_heartbeat_at >= kHeartbeatMinIntervalSec);
                if ((g_force_heartbeat || hb_elapsed) && hb_cooldown_ok)
                {
                    want_hb = true;
                    g_force_heartbeat = false;
                    g_last_heartbeat_at = now_sec;
                }
                const bool sync_elapsed =
                    (g_last_library_sync_at == 0) ||
                    (now_sec < g_last_library_sync_at) ||
                    (now_sec - g_last_library_sync_at >= kLibrarySyncIntervalSec);
                if (g_force_library_sync || active_profile != last_synced_profile || sync_elapsed)
                {
                    want_sync = true;
                    g_force_library_sync = false;
                    g_last_library_sync_at = now_sec;
                    last_synced_profile = active_profile;
                }
            }
            if (want_hb)
            {
                std::string body = std::string("{\"state\":\"") + state +
                                   "\",\"platform\":\"ps5\",\"app_version\":\"" + kAppVersion + "\"";
                if (!source_type.empty())
                    body += ",\"source_type\":\"" + source_type + "\"";
                if (!playlist_id.empty())
                    body += ",\"playlist_id\":\"" + json_escape_small(playlist_id) + "\"";
                if (!playlist_name.empty())
                    body += ",\"playlist_name\":\"" + json_escape_small(playlist_name) + "\"";
                body += "}";

                CURL *easy = curl_easy_init();
                if (easy)
                {
                    console_curl_setup(easy);
                    struct curl_slist *headers = nullptr;
                    const std::string auth = std::string("Authorization: Bearer ") + token;
                    headers = curl_slist_append(headers, "Content-Type: application/json");
                    headers = curl_slist_append(headers, "Accept: application/json");
                    headers = curl_slist_append(headers, auth.c_str());
                    std::string discard;
                    curl_easy_setopt(easy, CURLOPT_URL, kPanelHeartbeatUrl);
                    curl_easy_setopt(easy, CURLOPT_PROTOCOLS_STR, "https");
                    curl_easy_setopt(easy, CURLOPT_POST, 1L);
                    curl_easy_setopt(easy, CURLOPT_POSTFIELDS, body.c_str());
                    curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
                    curl_easy_setopt(easy, CURLOPT_HTTPHEADER, headers);
                    curl_easy_setopt(easy, CURLOPT_USERAGENT, kUserAgent);
                    curl_easy_setopt(easy, CURLOPT_TIMEOUT, 10L);
                    curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, 8L);
                    curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, curl_write_cb);
                    curl_easy_setopt(easy, CURLOPT_WRITEDATA, &discard);
                    const CURLcode rc = curl_easy_perform(easy);
                    long hb_code = 0;
                    if (rc == CURLE_OK)
                        curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &hb_code);
                    record_network_sample(easy, rc, hb_code);
                    curl_slist_free_all(headers);
                    curl_easy_cleanup(easy);
                }
            }
            // Sync library immediately on first tick (after 8s), on profile switch, and every 20s thereafter.
            if (want_sync)
                sync_library_with_panel(token);

            bool want_friends = false;
            {
                const std::lock_guard<std::mutex> guard(g_lock);
                const bool friends_elapsed =
                    (g_last_friends_sync_at == 0) ||
                    (now_sec < g_last_friends_sync_at) ||
                    (now_sec - g_last_friends_sync_at >= kFriendsSyncIntervalSec);
                if (friends_elapsed || !g_pending_friend_rec_marks.empty() || !g_pending_friend_rec_sends.empty())
                {
                    want_friends = true;
                    g_last_friends_sync_at = now_sec;
                }
            }
            if (want_friends)
                sync_friends_with_panel(token);
        }
        for (int s = 0; s < 20; ++s)
        {
            sleep(1);
            bool wake = false;
            const std::int64_t poll_sec = static_cast<std::int64_t>(std::time(nullptr));
            {
                const std::lock_guard<std::mutex> guard(g_lock);
                const bool hb_cooldown_ok =
                    (g_last_heartbeat_at == 0) ||
                    (poll_sec < g_last_heartbeat_at) ||
                    (poll_sec - g_last_heartbeat_at >= kHeartbeatMinIntervalSec);
                if (g_force_library_sync || (g_force_heartbeat && hb_cooldown_ok))
                    wake = true;
            }
            if (wake || read_active_profile_id() != active_profile)
                break;
        }
    }
    return nullptr;
}

void spawn_heartbeat_worker()
{
    void *t = ptv::platform::thread_start(heartbeat_worker, nullptr, kStackBytes, "apaz_heartbeat");
    if (t)
        ptv::platform::thread_detach(t);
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
    bool start_hb = false;
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        if (g_started)
            return;
        g_started = true;
        g_worker_busy = true;
        g_next_reason = "startup";
        g_state.active = true;
        g_state.refreshing = true;
        if (!g_heartbeat_started)
        {
            g_heartbeat_started = true;
            start_hb = true;
        }
    }
    spawn_worker();
    if (start_hb)
        spawn_heartbeat_worker();
}

void set_live_state(const char *state, const char *source_type)
{
    const std::lock_guard<std::mutex> guard(g_lock);
    const std::string next_state = (state && state[0] != '\0') ? state : "browsing";
    bool changed = (next_state != g_live_state);
    g_live_state = next_state;
    if (source_type &&
        (std::strcmp(source_type, "xtream") == 0 ||
         std::strcmp(source_type, "m3u") == 0 ||
         std::strcmp(source_type, "portal") == 0))
    {
        if (g_active_source_type != source_type)
            changed = true;
        g_active_source_type = source_type;
    }
    if (changed)
        g_force_heartbeat = true;
}

void set_active_playlist(const char *playlist_id, const char *playlist_name,
                         const char *source_type)
{
    const std::lock_guard<std::mutex> guard(g_lock);
    if (playlist_id && playlist_id[0] != '\0')
        g_active_playlist_id.assign(playlist_id, std::min(std::strlen(playlist_id), std::size_t{64}));
    else
        g_active_playlist_id.clear();

    if (playlist_name && playlist_name[0] != '\0')
        g_active_playlist_name.assign(playlist_name, std::min(std::strlen(playlist_name), std::size_t{64}));
    else
        g_active_playlist_name.clear();

    if (source_type &&
        (std::strcmp(source_type, "xtream") == 0 ||
         std::strcmp(source_type, "m3u") == 0 ||
         std::strcmp(source_type, "portal") == 0))
    {
        g_active_source_type = source_type;
    }
    else
    {
        g_active_source_type.clear();
    }
}

namespace
{
struct ReportStreamPayload
{
    std::string token;
    std::string body;
};

void *report_stream_thread(void *arg)
{
    std::unique_ptr<ReportStreamPayload> payload(static_cast<ReportStreamPayload *>(arg));
    if (!payload || payload->token.empty() || payload->body.empty())
        return nullptr;
    CURL *easy = curl_easy_init();
    if (!easy)
        return nullptr;
    console_curl_setup(easy);
    struct curl_slist *headers = nullptr;
    const std::string auth = std::string("Authorization: Bearer ") + payload->token;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    headers = curl_slist_append(headers, "Accept: application/json");
    headers = curl_slist_append(headers, auth.c_str());
    std::string discard;
    curl_easy_setopt(easy, CURLOPT_URL, kPanelReportStreamUrl);
    curl_easy_setopt(easy, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(easy, CURLOPT_POST, 1L);
    curl_easy_setopt(easy, CURLOPT_POSTFIELDS, payload->body.c_str());
    curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE, static_cast<long>(payload->body.size()));
    curl_easy_setopt(easy, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(easy, CURLOPT_USERAGENT, kUserAgent);
    curl_easy_setopt(easy, CURLOPT_TIMEOUT, 10L);
    curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, 8L);
    curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, curl_write_cb);
    curl_easy_setopt(easy, CURLOPT_WRITEDATA, &discard);
    (void)curl_easy_perform(easy);
    curl_slist_free_all(headers);
    curl_easy_cleanup(easy);
    return nullptr;
}
} // namespace

void report_stream_async(const char *media_kind, const char *title, const char *resolution,
                         bool hdr, int audio_tracks, int subtitle_tracks,
                         const char *audio_summary, const char *subtitle_summary)
{
    std::string token;
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        token = g_device_token;
    }
    if (token.empty())
    {
        const std::string cached = read_small_file(tv_data_file("license_state.json"));
        if (!cached.empty())
            token = json_get_string(cached, "device_token");
    }
    if (token.empty())
        return;

    auto *payload = new ReportStreamPayload();
    payload->token = std::move(token);
    std::string body = std::string("{\"platform\":\"ps5\",\"app_version\":\"") + kAppVersion +
                       "\",\"media_kind\":\"" +
                       json_escape_small(media_kind && media_kind[0] ? media_kind : "unknown", 16) +
                       "\",\"title\":\"" +
                       json_escape_small(title && title[0] ? title : "Unknown", 160) + "\"";
    if (resolution && resolution[0])
        body += std::string(",\"resolution\":\"") + json_escape_small(resolution, 32) + "\"";
    body += std::string(",\"hdr\":") + (hdr ? "true" : "false");
    if (audio_tracks >= 0)
        body += std::string(",\"audio_tracks\":") + std::to_string(audio_tracks);
    if (subtitle_tracks >= 0)
        body += std::string(",\"subtitle_tracks\":") + std::to_string(subtitle_tracks);
    if (audio_summary && audio_summary[0])
        body += std::string(",\"audio_summary\":\"") + json_escape_small(audio_summary, 200) + "\"";
    if (subtitle_summary && subtitle_summary[0])
        body += std::string(",\"subtitle_summary\":\"") +
                json_escape_small(subtitle_summary, 200) + "\"";
    body += "}";
    payload->body = std::move(body);

    pthread_attr_t attr;
    if (pthread_attr_init(&attr) != 0)
    {
        delete payload;
        return;
    }
    pthread_attr_setstacksize(&attr, kStackBytes);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t thread;
    if (pthread_create(&thread, &attr, report_stream_thread, payload) != 0)
        delete payload;
    pthread_attr_destroy(&attr);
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
    if (!g_playlists_ready)
        return false;
    if (out)
        *out = std::move(g_pending_playlists);
    g_pending_playlists.clear();
    g_playlists_ready = false;
    return true;
}

void license_set_active_profile(const std::string &profile_id)
{
    const std::string clean = sanitize_profile_id(profile_id);
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        g_active_profile_id = clean;
        g_pending_library_sync.clear();
        g_pending_library_profile.clear();
        g_library_sync_ready = false;
        g_pending_profile_snapshot.clear();
        g_pending_profile_snapshot_id.clear();
        g_force_library_sync = true;
    }
    write_small_file(tv_data_file("active_profile.txt"), clean);
}

void license_set_profile_snapshot(const std::string &profile_id, const std::string &json)
{
    const std::string clean = sanitize_profile_id(profile_id);
    if (clean == "principal" || json.empty())
        return;
    const std::lock_guard<std::mutex> guard(g_lock);
    g_pending_profile_snapshot_id = clean;
    g_pending_profile_snapshot = json;
    g_force_library_sync = true;
}

void license_queue_removed_resume(const std::string &profile_id, const std::string &key)
{
    if (key.empty())
        return;
    const std::string clean = sanitize_profile_id(profile_id);
    const std::lock_guard<std::mutex> guard(g_lock);
    if (g_pending_removed_profile != clean)
    {
        g_pending_removed_keys.clear();
        g_pending_removed_profile = clean;
    }
    if (std::find(g_pending_removed_keys.begin(), g_pending_removed_keys.end(), key) == g_pending_removed_keys.end() &&
        g_pending_removed_keys.size() < 50)
    {
        g_pending_removed_keys.push_back(key);
    }
    g_force_library_sync = true;
}

bool license_take_library_sync(std::string *out)
{
    const std::lock_guard<std::mutex> guard(g_lock);
    if (!g_library_sync_ready)
        return false;
    const std::string current_profile = g_active_profile_id.empty() ? "principal" : g_active_profile_id;
    if (!g_pending_library_profile.empty() && g_pending_library_profile != current_profile)
    {
        g_pending_library_sync.clear();
        g_pending_library_profile.clear();
        g_library_sync_ready = false;
        return false;
    }
    if (out)
        *out = std::move(g_pending_library_sync);
    g_pending_library_sync.clear();
    g_pending_library_profile.clear();
    g_library_sync_ready = false;
    return true;
}

bool license_take_friends_sync(std::string *out)
{
    const std::lock_guard<std::mutex> guard(g_lock);
    if (!g_friends_sync_ready)
        return false;
    if (out)
        *out = std::move(g_pending_friends_sync);
    g_pending_friends_sync.clear();
    g_friends_sync_ready = false;
    return true;
}

void license_mark_friend_rec(const std::string &rec_id, const std::string &status)
{
    if (rec_id.empty() || status.empty())
        return;
    const std::lock_guard<std::mutex> guard(g_lock);
    if (g_pending_friend_rec_marks.size() < 24)
        g_pending_friend_rec_marks.emplace_back(rec_id, status);
}

void license_send_friend_rec(const std::string &to_account_id,
                             const std::string &media_type,
                             const std::string &title,
                             const std::string &year,
                             const std::string &poster_url,
                             const std::string &note)
{
    if (to_account_id.empty() || title.empty())
        return;
    const std::lock_guard<std::mutex> guard(g_lock);
    if (g_pending_friend_rec_sends.size() < 12)
        g_pending_friend_rec_sends.push_back({to_account_id, media_type, title, year, poster_url, note});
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

NetworkState network_quality_poll()
{
    const std::lock_guard<std::mutex> guard(g_lock);
    return g_network_state;
}

namespace
{
PlaylistDiagResult g_diag_state;

struct PlaylistDiagArgs
{
    std::int64_t source_id = -1;
    int kind = 0;
    std::string url;
    std::string username;
    std::string password;
    std::string token;
};

bool is_local_or_private_host(const std::string &raw_url)
{
    std::string host = raw_url;
    const auto scheme = host.find("://");
    if (scheme != std::string::npos)
        host = host.substr(scheme + 3);
    const auto slash = host.find_first_of("/:?#");
    if (slash != std::string::npos)
        host = host.substr(0, slash);
    const auto colon = host.find(':');
    if (colon != std::string::npos)
        host = host.substr(0, colon);
    for (auto &ch : host)
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (host.empty() || host == "localhost" || host == "127.0.0.1" || host == "0.0.0.0")
        return true;
    if (host.rfind("192.168.", 0) == 0 || host.rfind("10.", 0) == 0 ||
        host.rfind("169.254.", 0) == 0)
        return true;
    if (host.rfind("172.", 0) == 0)
    {
        const auto dot2 = host.find('.', 4);
        if (dot2 != std::string::npos)
        {
            const int octet = std::atoi(host.substr(4, dot2 - 4).c_str());
            if (octet >= 16 && octet <= 31)
                return true;
        }
    }
    return false;
}

std::string diag_http_get(const std::string &target_url, long *http_code, int *latency_ms,
                          std::size_t max_bytes = 256u * 1024u)
{
    *http_code = 0;
    *latency_ms = 0;
    CURL *easy = curl_easy_init();
    if (!easy)
        return {};
    console_curl_setup(easy);
    std::string body;
    auto write_limited = +[](char *ptr, std::size_t size, std::size_t nmemb, void *userdata) -> std::size_t {
        auto *buf = static_cast<std::string *>(userdata);
        const std::size_t n = size * nmemb;
        if (buf->size() < 262144u)
        {
            const std::size_t room = 262144u - buf->size();
            buf->append(ptr, n < room ? n : room);
        }
        return n;
    };
    (void)max_bytes;
    const auto t0 = std::chrono::steady_clock::now();
    curl_easy_setopt(easy, CURLOPT_URL, target_url.c_str());
    curl_easy_setopt(easy, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(easy, CURLOPT_MAXREDIRS, 4L);
    curl_easy_setopt(easy, CURLOPT_USERAGENT, kUserAgent);
    curl_easy_setopt(easy, CURLOPT_TIMEOUT, 8L);
    curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, 6L);
    curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, write_limited);
    curl_easy_setopt(easy, CURLOPT_WRITEDATA, &body);
    const CURLcode rc = curl_easy_perform(easy);
    const auto t1 = std::chrono::steady_clock::now();
    *latency_ms = static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count());
    if (rc == CURLE_OK)
        curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, http_code);
    curl_easy_cleanup(easy);
    return body;
}

int count_json_categories(const std::string &json)
{
    int count = 0;
    std::size_t pos = 0;
    while ((pos = json.find("\"category_id\"", pos)) != std::string::npos)
    {
        ++count;
        pos += 13;
    }
    return count;
}

void report_diag_to_panel(const std::string &token, const PlaylistDiagResult &res)
{
    if (token.empty())
        return;
    CURL *easy = curl_easy_init();
    if (!easy)
        return;
    console_curl_setup(easy);
    std::string payload = std::string("{\"platform\":\"ps5\",\"app_version\":\"") + kAppVersion +
                          "\",\"source_type\":\"" + (res.source_type == "xtream" ? "xtream" : "m3u") +
                          "\",\"error_code\":\"" + json_escape_small(res.error_code, 32) +
                          "\",\"http_status\":" + std::to_string(res.http_status) +
                          ",\"latency_ms\":" + std::to_string(res.latency_ms);
    if (res.live_count >= 0)
        payload += ",\"live_count\":" + std::to_string(res.live_count);
    if (res.vod_count >= 0)
        payload += ",\"vod_count\":" + std::to_string(res.vod_count);
    if (res.series_count >= 0)
        payload += ",\"series_count\":" + std::to_string(res.series_count);
    payload += "}";

    struct curl_slist *headers = nullptr;
    const std::string auth = std::string("Authorization: Bearer ") + token;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    headers = curl_slist_append(headers, "Accept: application/json");
    headers = curl_slist_append(headers, auth.c_str());
    std::string discard;
    curl_easy_setopt(easy, CURLOPT_URL, kPanelPlaylistDiagUrl);
    curl_easy_setopt(easy, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(easy, CURLOPT_POST, 1L);
    curl_easy_setopt(easy, CURLOPT_POSTFIELDS, payload.c_str());
    curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE, static_cast<long>(payload.size()));
    curl_easy_setopt(easy, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(easy, CURLOPT_USERAGENT, kUserAgent);
    curl_easy_setopt(easy, CURLOPT_TIMEOUT, 8L);
    curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, 6L);
    curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, curl_write_cb);
    curl_easy_setopt(easy, CURLOPT_WRITEDATA, &discard);
    (void)curl_easy_perform(easy);
    curl_slist_free_all(headers);
    curl_easy_cleanup(easy);
}

void *playlist_diag_thread(void *arg)
{
    std::unique_ptr<PlaylistDiagArgs> a(static_cast<PlaylistDiagArgs *>(arg));
    PlaylistDiagResult res;
    res.running = false;
    res.ready = true;
    res.source_id = a->source_id;
    res.source_type = (a->kind == 2) ? "xtream" : "m3u";

    if (is_local_or_private_host(a->url))
    {
        res.error_code = "local_ip";
    }
    else if (a->kind == 2)
    {
        std::string base = a->url;
        while (!base.empty() && base.back() == '/')
            base.pop_back();
        const std::string auth_qs =
            "?username=" + a->username + "&password=" + a->password;
        long code = 0;
        int ms = 0;
        const std::string info = diag_http_get(base + "/player_api.php" + auth_qs, &code, &ms);
        res.http_status = static_cast<int>(code);
        res.latency_ms = ms;
        if (code == 0)
            res.error_code = "dns_or_timeout";
        else if (code == 401 || code == 403)
            res.error_code = "auth_failed";
        else if (code >= 500)
            res.error_code = "http_5xx";
        else if (code >= 400)
            res.error_code = "http_4xx";
        else if (info.find("\"auth\":0") != std::string::npos ||
                 info.find("\"auth\": 0") != std::string::npos)
            res.error_code = "auth_failed";
        else if (info.find("\"status\":\"Expired\"") != std::string::npos ||
                 info.find("\"status\": \"Expired\"") != std::string::npos)
            res.error_code = "expired";
        else
        {
            long lc = 0, vc = 0, sc = 0;
            int lm = 0, vm = 0, sm = 0;
            const std::string live_j = diag_http_get(
                base + "/player_api.php" + auth_qs + "&action=get_live_categories", &lc, &lm);
            const std::string vod_j = diag_http_get(
                base + "/player_api.php" + auth_qs + "&action=get_vod_categories", &vc, &vm);
            const std::string ser_j = diag_http_get(
                base + "/player_api.php" + auth_qs + "&action=get_series_categories", &sc, &sm);
            res.live_count = (lc == 200) ? count_json_categories(live_j) : -1;
            res.vod_count = (vc == 200) ? count_json_categories(vod_j) : -1;
            res.series_count = (sc == 200) ? count_json_categories(ser_j) : -1;
            res.error_code = (res.vod_count == 0 && res.live_count >= 0) ? "empty_vod" : "ok";
        }
    }
    else
    {
        long code = 0;
        int ms = 0;
        const std::string body = diag_http_get(a->url, &code, &ms);
        res.http_status = static_cast<int>(code);
        res.latency_ms = ms;
        if (code == 0)
            res.error_code = "dns_or_timeout";
        else if (code == 401 || code == 403)
            res.error_code = "auth_failed";
        else if (code >= 500)
            res.error_code = "http_5xx";
        else if (code >= 400)
            res.error_code = "http_4xx";
        else if (body.find("#EXTM3U") == std::string::npos)
            res.error_code = "invalid_m3u";
        else
        {
            int items = 0;
            std::size_t pos = 0;
            while ((pos = body.find("#EXTINF", pos)) != std::string::npos)
            {
                ++items;
                pos += 7;
            }
            res.live_count = items;
            res.error_code = "ok";
        }
    }

    report_diag_to_panel(a->token, res);
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        g_diag_state = res;
    }
    return nullptr;
}
} // namespace

void playlist_diag_start(std::int64_t source_id, int kind, const std::string &url,
                         const std::string &username, const std::string &password)
{
    std::string token;
    {
        const std::lock_guard<std::mutex> guard(g_lock);
        if (g_diag_state.running)
            return;
        g_diag_state = PlaylistDiagResult{};
        g_diag_state.running = true;
        g_diag_state.source_id = source_id;
        token = g_device_token;
    }
    if (token.empty())
    {
        const std::string cached = read_small_file(tv_data_file("license_state.json"));
        if (!cached.empty())
            token = json_get_string(cached, "device_token");
    }

    auto *args = new PlaylistDiagArgs{source_id, kind, url, username, password, std::move(token)};
    pthread_attr_t attr;
    if (pthread_attr_init(&attr) != 0)
    {
        delete args;
        const std::lock_guard<std::mutex> guard(g_lock);
        g_diag_state.running = false;
        return;
    }
    pthread_attr_setstacksize(&attr, kStackBytes);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t thread;
    if (pthread_create(&thread, &attr, playlist_diag_thread, args) != 0)
    {
        delete args;
        const std::lock_guard<std::mutex> guard(g_lock);
        g_diag_state.running = false;
    }
    pthread_attr_destroy(&attr);
}

PlaylistDiagResult playlist_diag_poll()
{
    const std::lock_guard<std::mutex> guard(g_lock);
    return g_diag_state;
}

} // namespace ptv::platform
