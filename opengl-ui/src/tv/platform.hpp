// ProsperoTV - What the app's logic asks of the machine it runs on.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The console answers these with its own threads and libcurl
// (ps5/src/tv_platform.cpp, tv_update.cpp); a PC answers them with pthreads
// and stand-ins for the network and the update (host/host_platform.cpp), so
// the same logic runs in tests and in the PC renderer.

#pragma once

#include "iptv_http.h"

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

namespace ptv::platform
{

// A worker thread with a stack of its own. Returns null when it cannot start.
void *thread_start(void *(*entry)(void *), void *argument, std::size_t stack_bytes,
                   const char *name);
// 0 once the thread has ended and was joined.
int thread_join(void *thread);
int thread_detach(void *thread);
void sleep_ms(unsigned milliseconds);
// Seconds since 1970, or 0 when the clock is not set.
std::uint64_t unix_time();
std::uint64_t monotonic_us();
// Bytes in use on the app's own heap, for the diagnostic log; 0 where there is no such heap.
std::size_t heap_live_bytes();
// Copy calendar fields while holding the platform's libc conversion lock.
bool calendar_time(std::uint64_t seconds, bool local, std::tm &result);

// The network, as the catalog worker uses it. Always called from that thread,
// except network_cancel(), which interrupts it from the frame loop.
iptv::http::Status network_init();
void network_shutdown();
void network_cancel();
iptv::http::FetchResult fetch(const char *url, char *buffer, std::size_t capacity,
                              std::size_t max_bytes, const iptv::http::RequestControl *control,
                              const iptv::http::RequestHeaders *headers = nullptr);
// The same download handed to `sink` piece by piece as it arrives and kept
// nowhere: how a channel list of any size is read.
iptv::http::FetchResult fetch_list(const char *url, const iptv::http::ListSink &sink,
                                   std::size_t max_bytes, const iptv::http::RequestControl *control,
                                   const iptv::http::RequestHeaders *headers = nullptr);
// Artwork has an independent connection and cancellation lifetime, so a slow
// logo cannot interrupt a source refresh or programme guide download.
bool fetch_image(const char *url, std::vector<std::uint8_t> *bytes,
                 const iptv::http::RequestControl *control);

// ---- updates ----
// Once per launch the machine asks prosperostore.net whether a newer ProsperoTV is
// listed (the console: ps5/src/tv_update.cpp), and can replace the app with
// it: the release is downloaded and unpacked beside the app, and its files
// take the place of the old ones once the app has closed. Nothing is changed
// before update_apply(), and a cancel or a failure leaves the app as it was.
struct UpdateOffer
{
    bool installable = false; // the app can install it itself
    std::string version;      // the release's name, for the screen
    std::string installed;    // this build's content version
    std::string available;    // the release's content version
    std::uint64_t size = 0;   // the download in bytes; 0 when the catalog does not say
    // What the developer wrote on the release, as the catalog gives it: plain
    // text, lines split by \n, list items starting "- ". Empty when it has none.
    std::string notes;
    bool notes_truncated = false; // the catalog cut them; the rest is on the app's page
};
enum class UpdatePhase : std::uint8_t
{
    idle,
    starting,    // the helper is being started
    downloading, // done/total are bytes of the download
    unpacking,   // done/total are bytes unpacked
    ready,       // staged: update_apply() or update_cancel()
    applying,    // the helper waits for the app to close: close it now
    cancelled,
    failed, // error says why; nothing was changed
};
struct UpdateProgress
{
    UpdatePhase phase = UpdatePhase::idle;
    std::uint64_t done = 0;
    std::uint64_t total = 0; // 0 while it is not known
    std::string time_left;   // "about 20 s left"; empty until it can be said
    std::string error;
};
// A newer release, once, when the answer has come; false while there is
// nothing (yet) to tell.
bool update_take(UpdateOffer *offer);
// The update of the offered release. update_begin: true when it has begun.
// update_apply: true when the files will be replaced once the app closes.
// update_finish: after a cancel or a failure, before beginning again.
bool update_begin();
UpdateProgress update_poll();
void update_cancel();
bool update_apply();
void update_finish();

// ---- ApazPlayer licensing (30-day trial + MAC/Device Key activation) ----
struct LicenseState
{
    bool active = false;
    bool ready = false;
    bool refreshing = false;
    bool usable = true;
    bool offer_claimed = false;
    bool welcome_pending = false;
    int days_remaining = 30;
    std::string status; // "trial", "active_1y", "active_lifetime", "expired", "banned"
    std::string mac_address;
    std::string device_key;
    std::string member_code;
    std::string portal_url;
    std::string qr_url;
    std::string error;
};
struct RemotePlaylist
{
    std::string id;   // optional remote identifier from the portal API
    std::string type; // "xtream" or "m3u"
    std::string name;
    std::string url;      // for m3u
    std::string server;   // for xtream
    std::string username; // for xtream
    std::string password; // for xtream
};
bool license_poll(LicenseState *state);
bool license_take_playlists(std::vector<RemotePlaylist> *out);
bool license_take_library_sync(std::string *out);
bool license_take_friends_sync(std::string *out);
void license_mark_friend_rec(const std::string &rec_id, const std::string &status);
void license_send_friend_rec(const std::string &to_account_id,
                             const std::string &media_type,
                             const std::string &title,
                             const std::string &year,
                             const std::string &poster_url,
                             const std::string &note);
void license_set_active_profile(const std::string &profile_id);
void license_set_profile_snapshot(const std::string &profile_id, const std::string &json);
void license_queue_removed_resume(const std::string &profile_id, const std::string &key);
void license_refresh();
void license_dismiss_welcome();

// ---- Lightweight connection quality indicator ----
enum class NetworkQuality : std::uint8_t
{
    unknown,
    good,
    medium,
    weak,
    offline,
};
struct NetworkState
{
    NetworkQuality quality = NetworkQuality::unknown;
    int latency_ms = -1;
};
NetworkState network_quality_poll();

// ---- Non-blocking playlist diagnostic (zero credentials sent to panel) ----
struct PlaylistDiagResult
{
    bool running = false;
    bool ready = false;
    std::int64_t source_id = -1;
    std::string error_code;  // ok | local_ip | auth_failed | expired | dns_or_timeout | http_4xx | http_5xx | empty_vod | invalid_m3u
    std::string source_type; // xtream | m3u
    int http_status = 0;
    int latency_ms = 0;
    int live_count = -1;
    int vod_count = -1;
    int series_count = -1;
};
void playlist_diag_start(std::int64_t source_id, int kind, const std::string &url,
                         const std::string &username, const std::string &password);
PlaylistDiagResult playlist_diag_poll();

// ---- Trakt.tv Device Auth & Scrobbling ----
enum class TraktStatus : std::uint8_t
{
    disconnected,
    starting,
    awaiting_code,
    connected,
    error,
};
struct TraktState
{
    TraktStatus status = TraktStatus::disconnected;
    std::string username;
    std::string user_code;
    std::string verification_url; // e.g. "https://trakt.tv/activate"
    std::string error;
    int expires_in = 0;
};
TraktState trakt_poll();
void trakt_start_connect();
void trakt_cancel_connect();
void trakt_disconnect();
void trakt_scrobble(const char *action, bool is_episode, const std::string &title, int year,
                    int season, int episode, float progress_pct);

} // namespace ptv::platform
