// ApazPlayer PS5 - Home discoveries and genre navigation over the native catalogues.
// Copyright (C) 2026 ApazPlayer contributors.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "tv/model.hpp"
#include "tv/platform.hpp"
#include "iptv_json.h"
#include "iptv_user_state.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <queue>
#include <unordered_map>
#include <unordered_set>
namespace ptv
{
void Model::enable_cinema(bool enabled)
{
    if (!enabled)
    {
        cinema_ = false;
        if (!searching_ && !vod_overview_) { search_movies_.stop(); search_shows_.stop(); }
        return;
    }
    if (refreshing() || !vod_.available()) return;
    const auto source = source_id(active_source_);
    if (cinema_ && cinema_source_ == source && cinema_saved_source_ == selected_source_id_ &&
        search_movies_.available() && search_shows_.available()) return;
    cinema_ = true; cinema_source_ = source; cinema_saved_source_ = selected_source_id_;
    search_movies_.configure_like(vod_); search_shows_.configure_like(vod_);
    search_movies_.select(VodKind::movies); search_shows_.select(VodKind::series);
}
std::array<std::vector<Model::HomeItem>, 3> Model::cinema_items() const
{
    std::array<std::vector<HomeItem>, 3> rows;
    const auto source = source_id(active_source_);
    const auto day = platform::unix_time() / 86400;
    const auto sample = [&](const iptv::Catalog &catalog, int kind, const VodLibrary *library)
    {
        std::priority_queue<std::pair<std::uint32_t, unsigned>> choices;
        for (unsigned at = 0; at < catalog.size(); ++at)
        {
            const auto item = catalog[at];
            if (kind == 2)
            {
                if (item.media_kind != iptv::MediaKind::live || !channel_visible(at)) continue;
            }
            else if (!search_vod_allowed(item) || (!hidden_channels_.empty() && hidden_channels_.contains(std::string(item.id)))) continue;
            if (category_hidden(item.group_title)) continue;
            std::uint32_t score = 2166136261u ^ std::uint32_t(day) ^ std::uint32_t(source);
            for (unsigned char c : item.id) score = (score ^ c) * 16777619u;
            score ^= score >> 16; score *= 0x85ebca6bu; score ^= score >> 13;
            choices.emplace(score, at);
            if (choices.size() > 24) choices.pop();
        }
        std::vector<std::pair<std::uint32_t,unsigned>> ordered;
        while (!choices.empty()) { ordered.push_back(choices.top()); choices.pop(); }
        std::sort(ordered.begin(), ordered.end());
        for (const auto &[score, at] : ordered)
        {
            (void)score;
            const auto item = catalog[at];
            HomeItem card{std::string(item.id), std::string(item.name), std::string(item.group_title), std::string(item.tvg_logo)};
            card.on_demand = kind != 2; card.cinema_kind = kind; card.source = source;
            if (library)
            {
                const auto &meta = library->details(item.id);
                card.plot = meta.plot; card.year = meta.year; card.rating = meta.rating; card.genre = meta.genre;
                if (!meta.poster.empty()) card.logo = meta.poster;
            }
            rows[kind].push_back(std::move(card));
        }
    };
    if (search_movies_.loaded() && search_movies_.catalog().source_id==source) sample(search_movies_.catalog(), 0, &search_movies_);
    if (search_shows_.loaded() && search_shows_.catalog().source_id==source) sample(search_shows_.catalog(), 1, &search_shows_);
    // Live TV on Home: show the user's recently watched channels first (like Continue Watching for Live TV),
    // then most-watched and favorites — never random unknown channels.
    std::unordered_set<unsigned> added_live;
    const auto push_live = [&](std::size_t at)
    {
        if (rows[2].size() >= 24 || at == iptv::Catalog::npos || at >= catalog_.size()) return;
        const unsigned idx = static_cast<unsigned>(at);
        if (!added_live.insert(idx).second) return;
        const auto item = catalog_[idx];
        if (item.media_kind != iptv::MediaKind::live || !channel_visible(idx)) return;
        if (category_hidden(item.group_title)) return;
        HomeItem card{std::string(item.id), std::string(item.name), std::string(item.group_title), std::string(item.tvg_logo)};
        card.on_demand = false; card.cinema_kind = 2; card.source = source;
        rows[2].push_back(std::move(card));
    };
    const auto last = library_.last_channel();
    if (last.first == selected_source_id_ && !last.second.empty())
        push_live(catalog_.Find(last.second));
    for (const auto &id : user_.recent_channel_ids)
        push_live(catalog_.Find(id));
    std::vector<unsigned> watched;
    for (unsigned at = 0; at < catalog_.size() && at < channel_history_.size(); ++at)
        if (channel_history_[at].watches > 0 && !added_live.contains(at))
            watched.push_back(at);
    std::sort(watched.begin(), watched.end(),
              [&](unsigned a, unsigned b)
              {
                  return channel_history_[a].watches == channel_history_[b].watches
                             ? a < b
                             : channel_history_[a].watches > channel_history_[b].watches;
              });
    for (unsigned at : watched) push_live(at);
    for (const auto &id : favorite_order_)
        push_live(catalog_.Find(id));
    for (unsigned at : index_.order)
        if (rows[2].size() < 24 && is_favorite(channel(at)))
            push_live(at);
    return rows;
}
namespace
{
std::string recent_upper_ascii(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s)
        out.push_back(static_cast<char>(c >= 'a' && c <= 'z' ? c - ('a' - 'A') : c));
    return out;
}

bool recent_is_prefix_token(std::string_view head_up)
{
    if (head_up.empty() || head_up.size() > 24)
        return false;
    static constexpr std::string_view kKnown[] = {
        "FR", "VF", "VFF", "VFQ", "VO", "VOST", "VOSTFR", "MULTI", "DUAL", "SUB", "SUBS",
        "EN", "ENG", "US", "UK", "ES", "ESP", "IT", "ITA", "DE", "GER", "PT", "BR", "AR",
        "TR", "TUR", "NL", "RU", "PL", "RO", "IN", "HI", "JP", "KR", "CN",
        "4K", "UHD", "FHD", "HD", "SD", "HQ", "CAM", "HDR", "DV", "HEVC", "H265", "H264",
        "NF", "NETFLIX", "D+", "DISNEY", "AMZ", "PRIME", "ATVP", "APPLE", "MAX", "HBO",
        "CANAL", "C+", "TOP", "NEW", "BLURAY", "BDRIP", "WEBRIP", "WEB", "IMAX", "DOLBY",
    };
    for (const auto tok : kKnown)
        if (head_up == tok)
            return true;
    // Handle combined tags like "4K-NF", "4K-D+", "4K-FR-HDR", "4K-TOP"
    std::size_t pos = 0;
    bool any = false;
    while (pos < head_up.size())
    {
        std::size_t next = head_up.find_first_of("-_ /|", pos);
        if (next == std::string_view::npos)
            next = head_up.size();
        const auto part = head_up.substr(pos, next - pos);
        if (!part.empty())
        {
            bool matched = false;
            for (const auto tok : kKnown)
                if (part == tok)
                {
                    matched = true;
                    break;
                }
            if (!matched)
                return false;
            any = true;
        }
        pos = next + 1;
    }
    return any;
}

std::string recent_movie_dedup_key(std::string_view raw)
{
    std::string_view s = raw;
    for (int step = 0; step < 2; ++step)
    {
        while (!s.empty() && s.front() == ' ')
            s.remove_prefix(1);
        std::size_t sep = std::string_view::npos;
        std::size_t sep_len = 0;
        const std::size_t p1 = s.find(" - ");
        const std::size_t p2 = s.find(" | ");
        const std::size_t p3 = s.find(" : ");
        if (p1 != std::string_view::npos && p1 <= 24) { sep = p1; sep_len = 3; }
        if (p2 != std::string_view::npos && p2 <= 24 && (sep == std::string_view::npos || p2 < sep)) { sep = p2; sep_len = 3; }
        if (p3 != std::string_view::npos && p3 <= 24 && (sep == std::string_view::npos || p3 < sep)) { sep = p3; sep_len = 3; }
        if (sep == std::string_view::npos)
            break;
        if (!recent_is_prefix_token(recent_upper_ascii(s.substr(0, sep))))
            break;
        s.remove_prefix(sep + sep_len);
    }
    while (!s.empty() && s.back() == ' ')
        s.remove_suffix(1);
    while (!s.empty() && s.back() == ']')
    {
        const auto open = s.rfind('[');
        if (open == std::string_view::npos || open == 0)
            break;
        if (!recent_is_prefix_token(recent_upper_ascii(s.substr(open + 1, s.size() - open - 2))))
            break;
        s = s.substr(0, open);
        while (!s.empty() && s.back() == ' ')
            s.remove_suffix(1);
    }
    std::string key;
    key.reserve(s.size());
    bool last_space = true;
    for (unsigned char c : s)
    {
        if (std::isalnum(c))
        {
            key.push_back(static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c));
            last_space = false;
        }
        else if (!last_space)
        {
            key.push_back(' ');
            last_space = true;
        }
    }
    while (!key.empty() && key.back() == ' ')
        key.pop_back();
    return key;
}

int recent_movie_quality_rank(std::string_view name, std::string_view group)
{
    const std::string up = recent_upper_ascii(name) + " " + recent_upper_ascii(group);
    if (up.find("4K") != std::string::npos || up.find("UHD") != std::string::npos || up.find("2160") != std::string::npos)
        return 4;
    if (up.find("FHD") != std::string::npos || up.find("1080") != std::string::npos)
        return 3;
    if (up.find("HD") != std::string::npos || up.find("720") != std::string::npos)
        return 2;
    if (up.find("SD") != std::string::npos)
        return 1;
    return 0;
}
} // namespace

std::vector<Model::HomeItem> Model::cinema_recent_movies() const
{
    std::vector<HomeItem> out;
    const auto source = source_id(active_source_);
    if (!search_movies_.loaded() || search_movies_.catalog().source_id != source)
        return out;
    const auto &catalog = search_movies_.catalog();
    std::vector<std::pair<std::uint32_t, unsigned>> added_items;
    for (unsigned at = 0; at < catalog.size(); ++at)
    {
        const auto ts = search_movies_.added(at);
        if (ts == 0)
            continue;
        const auto item = catalog[at];
        if (!search_vod_allowed(item) || (!hidden_channels_.empty() && hidden_channels_.contains(std::string(item.id))))
            continue;
        if (category_hidden(item.group_title))
            continue;
        added_items.emplace_back(ts, at);
    }
    const auto scan = std::min<std::size_t>(160, added_items.size());
    std::partial_sort(added_items.begin(), added_items.begin() + scan, added_items.end(),
                      [](const auto &a, const auto &b)
                      { return a.first == b.first ? a.second < b.second : a.first > b.first; });
    std::unordered_map<std::string, std::size_t> key_to_idx;
    std::vector<int> ranks;
    out.reserve(12);
    ranks.reserve(12);
    for (std::size_t i = 0; i < scan; ++i)
    {
        const auto item = catalog[added_items[i].second];
        const std::string key = recent_movie_dedup_key(item.name);
        const int rank = recent_movie_quality_rank(item.name, item.group_title);
        if (!key.empty())
        {
            if (const auto found = key_to_idx.find(key); found != key_to_idx.end())
            {
                const std::size_t pos = found->second;
                const bool new_has_logo = !item.tvg_logo.empty();
                const bool old_has_logo = !out[pos].logo.empty();
                if ((rank > ranks[pos]) || (rank == ranks[pos] && new_has_logo && !old_has_logo))
                {
                    HomeItem card{std::string(item.id), std::string(item.name), std::string(item.group_title),
                                  std::string(item.tvg_logo)};
                    card.on_demand = true;
                    card.cinema_kind = 0;
                    card.source = source;
                    const auto &meta = search_movies_.details(item.id);
                    card.plot = meta.plot;
                    card.year = meta.year;
                    card.rating = meta.rating;
                    card.genre = meta.genre;
                    if (!meta.poster.empty())
                        card.logo = meta.poster;
                    out[pos] = std::move(card);
                    ranks[pos] = rank;
                }
                continue;
            }
        }
        if (out.size() >= 12)
            continue;
        HomeItem card{std::string(item.id), std::string(item.name), std::string(item.group_title),
                      std::string(item.tvg_logo)};
        card.on_demand = true;
        card.cinema_kind = 0;
        card.source = source;
        const auto &meta = search_movies_.details(item.id);
        card.plot = meta.plot;
        card.year = meta.year;
        card.rating = meta.rating;
        card.genre = meta.genre;
        if (!meta.poster.empty())
            card.logo = meta.poster;
        if (!key.empty())
            key_to_idx.emplace(key, out.size());
        out.push_back(std::move(card));
        ranks.push_back(rank);
    }
    return out;
}
std::vector<Model::HomeItem> Model::cinema_recent_live() const
{
    std::vector<HomeItem> out;
    const auto source = source_id(active_source_);
    std::unordered_set<unsigned> added_live;
    const auto push_live = [&](std::size_t at)
    {
        if (out.size() >= 12 || at == iptv::Catalog::npos || at >= catalog_.size())
            return;
        const unsigned idx = static_cast<unsigned>(at);
        if (!added_live.insert(idx).second)
            return;
        const auto item = catalog_[idx];
        if (item.media_kind != iptv::MediaKind::live || !channel_visible(idx))
            return;
        if (category_hidden(item.group_title))
            return;
        HomeItem card{std::string(item.id), std::string(item.name), std::string(item.group_title),
                      std::string(item.tvg_logo)};
        card.on_demand = false;
        card.cinema_kind = 2;
        card.source = source;
        out.push_back(std::move(card));
    };
    const auto last = library_.last_channel();
    if (last.first == selected_source_id_ && !last.second.empty())
        push_live(catalog_.Find(last.second));
    for (const auto &id : user_.recent_channel_ids)
        push_live(catalog_.Find(id));
    std::vector<unsigned> watched;
    for (unsigned at = 0; at < catalog_.size() && at < channel_history_.size(); ++at)
        if (channel_history_[at].watches > 0 && !added_live.contains(at))
            watched.push_back(at);
    std::sort(watched.begin(), watched.end(),
              [&](unsigned a, unsigned b)
              {
                  return channel_history_[a].watches == channel_history_[b].watches
                             ? a < b
                             : channel_history_[a].watches > channel_history_[b].watches;
              });
    for (unsigned at : watched)
        push_live(at);
    return out;
}
void Model::request_cinema_details(const HomeItem &item)
{
    if(item.cinema_kind!=0||item.source!=source_id(active_source_))return;
    const auto at=search_movies_.catalog().Find(item.id);
    if(at!=iptv::Catalog::npos&&!search_movies_.details_loading(item.id))search_movies_.request_details(at);
}
Model::HomeItem Model::describe_cinema(HomeItem item) const
{
    if(item.cinema_kind<0||item.cinema_kind>1||item.source!=source_id(active_source_))return item;
    const auto &library=item.cinema_kind==0?search_movies_:search_shows_;
    const auto &meta=library.details(item.id);
    item.plot=meta.plot;item.year=meta.year;item.rating=meta.rating;item.genre=meta.genre;item.cast=meta.cast;
    if(!meta.poster.empty())item.logo=meta.poster;
    return item;
}
bool Model::play_cinema(const HomeItem &item)
{
    if (item.cinema_kind < 0) return play_home(item.id, item.on_demand);
    if (item.source != source_id(active_source_) || hidden_channels_.contains(item.id)) return false;
    if (item.cinema_kind == 2) return play_home(item.id, false);
    SearchResult result;
    result.kind = item.cinema_kind == 0 ? SearchResult::Kind::movie : SearchResult::Kind::show;
    result.id = item.id; result.source_id = item.source;
    return activate_search_vod(result);
}
std::vector<Model::CinemaCategory> Model::cinema_categories(bool include_hidden) const
{
    std::map<std::tuple<int,bool,std::string>, unsigned> counts;
    int kind = 0;
    for (const auto *library : {&search_movies_, &search_shows_})
    {
        if (library->loaded() && library->catalog().source_id==source_id(active_source_)) for (unsigned at = 0; at < library->catalog().size(); ++at)
        {
            const auto item = library->catalog()[at];
            if (!content_allowed(item) || hidden_channels_.contains(std::string(item.id))) continue;
            if (!include_hidden && category_hidden(item.group_title)) continue;
            if (!item.group_title.empty()) ++counts[{kind,false,std::string(item.group_title)}];
            for (const auto &genre : vod_genres(library->details(item.id).genre))
                ++counts[{kind,true,genre}];
        }
        ++kind;
    }
    for (unsigned at = 0; at < catalog_.size(); ++at)
    {
        const auto item = catalog_[at];
        if (item.media_kind != iptv::MediaKind::live || !content_allowed(item) || hidden_channels_.contains(std::string(item.id)) || item.group_title.empty())
            continue;
        if (!include_hidden && category_hidden(item.group_title))
            continue;
        ++counts[{2,false,std::string(item.group_title)}];
    }
    std::vector<CinemaCategory> result;
    result.reserve(counts.size());
    for (const auto &[key,count] : counts)
        result.push_back({std::get<2>(key),std::get<0>(key),count,std::get<1>(key)});
    std::stable_sort(result.begin(), result.end(),
                     [this](const CinemaCategory &a, const CinemaCategory &b)
                     {
                         const bool ap = !a.genre && category_pinned(a.name);
                         const bool bp = !b.genre && category_pinned(b.name);
                         return ap && !bp;
                     });
    return result;
}
bool Model::choose_cinema_category(const CinemaCategory &category)
{
    if(category.kind<0 || category.kind>2)return false;
    if (category.kind == 2)
    {
        if (category_hidden(category.name)) return false;
        clear_filters(); set_group(Group::all); set_provider_category(category.name); return true;
    }
    view.vod_kind = category.kind; view.vod_series.clear(); view.vod_query.clear();
    view.vod_focus = 0; view.vod_all = true; view.vod_category = category.genre ? "" : category.name;
    view.vod_genre = category.genre ? category.name : ""; view.vod_year.clear();
    vod_.select(static_cast<VodKind>(category.kind)); return true;
}
std::array<std::vector<Model::HomeItem>,3> Model::cinema_saved_items() const
{
    std::array<std::vector<HomeItem>,3> rows;
    const auto source=source_id(active_source_);
    for(const auto &saved:library_.media_favorites(source))
    {
        if(saved.kind<0||saved.kind>1)continue;
        const auto &lib=saved.kind==0?search_movies_:search_shows_;
        if(lib.catalog().source_id!=source)continue;
        const auto at=lib.catalog().Find(saved.id);
        if(at==iptv::Catalog::npos) continue;
        const auto item=lib.catalog()[at];
        if(!search_vod_allowed(item)||hidden_channels_.contains(saved.id))continue;
        HomeItem card{saved.id,std::string(item.name),std::string(item.group_title),std::string(item.tvg_logo)};
        card.cinema_kind=saved.kind;card.source=source;card.on_demand=true;
        const auto &meta=lib.details(item.id);card.plot=meta.plot;card.year=meta.year;card.rating=meta.rating;card.genre=meta.genre;card.cast=meta.cast;
        if(!meta.poster.empty())card.logo=meta.poster;
        rows[saved.kind].push_back(std::move(card));
    }
    rows[2]=home_items()[1];
    for(auto &item:rows[2]){item.cinema_kind=2;item.source=source;}
    return rows;
}
bool Model::is_vod_favorite(unsigned index) const
{
    if(index>=vod_.catalog().size() || (view.vod_kind!=0 && view.vod_kind!=1))return false;
    const auto row=vod_.catalog()[index];
    const auto saved=library_.media_favorites(source_id(active_source_));
    return std::any_of(saved.begin(),saved.end(),[&](const auto &v){return v.id==row.id&&v.kind==view.vod_kind;});
}
bool Model::toggle_vod_favorite(unsigned index)
{
    if(index>=vod_.catalog().size() || (view.vod_kind!=0 && view.vod_kind!=1))return false;
    const auto row=vod_.catalog()[index];
    if(!search_vod_allowed(row)||hidden_channels_.contains(std::string(row.id)))return false;
    const auto source=source_id(active_source_);const auto saved=library_.media_favorites(source);
    const bool has=std::any_of(saved.begin(),saved.end(),[&](const auto &v){return v.id==row.id&&v.kind==view.vod_kind;});
    if(!library_.save_media_favorite(source,{view.vod_kind,std::string(row.id),std::string(row.name),std::string(row.group_title),std::string(row.tvg_logo)},!has))return false;
    ++revision_;return true;
}
bool Model::toggle_cinema_favorite(const HomeItem &item)
{
    if(item.source!=source_id(active_source_))return false;
    if(item.cinema_kind==2)
    {
        const auto at=catalog_.Find(item.id);
        return at!=iptv::Catalog::npos && channel_visible(at) && toggle_favorite(at)!=Starred::failed;
    }
    if(item.cinema_kind<0 || item.cinema_kind>1)return false;
    const auto &lib=item.cinema_kind==0?search_movies_:search_shows_;
    const auto at=lib.catalog().Find(item.id);
    if(at==iptv::Catalog::npos || !search_vod_allowed(lib.catalog()[at]) || hidden_channels_.contains(item.id))return false;
    const auto saved=library_.media_favorites(item.source);
    const bool has=std::any_of(saved.begin(),saved.end(),[&](const auto &v){return v.id==item.id&&v.kind==item.cinema_kind;});
    if(!library_.save_media_favorite(item.source,{item.cinema_kind,item.id,item.title,item.detail,item.logo},!has))return false;
    ++revision_;return true;
}

namespace
{
// Minimal dependency-free SHA-256 (RFC 6234) for canonical cross-platform IDs.
std::string sync_sha256_hex(std::string_view input)
{
    static constexpr std::uint32_t K[64] = {
        0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
        0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
        0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
        0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
        0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
        0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
        0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
        0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
    };
    auto rotr = [](std::uint32_t x, std::uint32_t n) { return (x >> n) | (x << (32 - n)); };
    std::vector<std::uint8_t> msg(input.begin(), input.end());
    const std::uint64_t bit_len = static_cast<std::uint64_t>(msg.size()) * 8u;
    msg.push_back(0x80u);
    while ((msg.size() % 64u) != 56u) msg.push_back(0x00u);
    for (int i = 7; i >= 0; --i) msg.push_back(static_cast<std::uint8_t>((bit_len >> (i * 8)) & 0xffu));

    std::uint32_t h[8] = {
        0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
        0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u
    };
    for (std::size_t off = 0; off < msg.size(); off += 64u)
    {
        std::uint32_t w[64]{};
        for (int i = 0; i < 16; ++i)
            w[i] = (std::uint32_t(msg[off + i*4]) << 24) | (std::uint32_t(msg[off + i*4 + 1]) << 16) |
                   (std::uint32_t(msg[off + i*4 + 2]) << 8) | std::uint32_t(msg[off + i*4 + 3]);
        for (int i = 16; i < 64; ++i)
        {
            const std::uint32_t s0 = rotr(w[i-15], 7) ^ rotr(w[i-15], 18) ^ (w[i-15] >> 3);
            const std::uint32_t s1 = rotr(w[i-2], 17) ^ rotr(w[i-2], 19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        std::uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
        for (int i = 0; i < 64; ++i)
        {
            const std::uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const std::uint32_t ch = (e & f) ^ ((~e) & g);
            const std::uint32_t t1 = hh + S1 + ch + K[i] + w[i];
            const std::uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t t2 = S0 + maj;
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(64);
    for (std::uint32_t v : h)
        for (int s = 28; s >= 0; s -= 4)
            out.push_back(kHex[(v >> s) & 0xfu]);
    return out;
}

std::string sync_trim(std::string_view s)
{
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n'))
        s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
        s.remove_suffix(1);
    return std::string(s);
}

std::string sync_extract_vod_provider_id(std::string_view id)
{
    if (!id.starts_with("vod:"))
    {
        if (!id.empty() && std::all_of(id.begin(), id.end(), [](unsigned char c) { return c >= '0' && c <= '9'; }))
            return std::string(id);
        return {};
    }
    const auto p1 = id.find(':', 4);
    if (p1 == std::string_view::npos)
        return {};
    const auto p2 = id.find(':', p1 + 1);
    if (p2 == std::string_view::npos || p2 + 1 >= id.size())
        return {};
    return std::string(id.substr(p2 + 1));
}

std::string sync_extract_stream_id(std::string_view url)
{
    auto tail = url;
    if (const auto q = tail.find_first_of("?#"); q != std::string_view::npos)
        tail = tail.substr(0, q);
    const auto slash = tail.rfind('/');
    if (slash == std::string_view::npos || slash + 1 >= tail.size())
        return {};
    auto seg = tail.substr(slash + 1);
    if (const auto dot = seg.rfind('.'); dot != std::string_view::npos)
        seg = seg.substr(0, dot);
    if (seg.empty())
        return {};
    for (char c : seg)
        if (c < '0' || c > '9')
            return {};
    return std::string(seg);
}

std::string sync_hash_vod(const std::string &canon_src, std::string_view kind, std::string_view provider_id)
{
    std::string in = canon_src;
    in.push_back('\0');
    in += kind;
    in.push_back('\0');
    in += provider_id;
    return sync_sha256_hex(in).substr(0, 24);
}

std::string sync_hash_channel(const std::string &canon_src, std::string_view provider_id)
{
    std::string in = canon_src;
    in.push_back('\0');
    in += provider_id;
    return sync_sha256_hex(in).substr(0, 24);
}

double sync_to_double(const std::string &s)
{
    if (s.empty())
        return 0.0;
    return std::strtod(s.c_str(), nullptr);
}
} // namespace

int Model::apply_cloud_library_sync(const std::string &json)
{
    if (json.empty() || !is_set_up(active_source_))
        return 0;

    std::string canon_src;
    if (active_source_ == iptv::SourceKind::Xtream)
    {
        std::string server = sync_trim(xtream_.server_url);
        for (char &c : server)
            c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
        if (!server.empty() && server.back() != '/')
            server.push_back('/');
        canon_src = sync_sha256_hex("apaz-src:xtream|" + server + "|" + sync_trim(xtream_.username) + "|" + xtream_.password).substr(0, 32);
    }
    else if (active_source_ == iptv::SourceKind::Custom)
    {
        const std::string clean = sync_trim(custom_url_);
        if (!clean.empty())
            canon_src = sync_sha256_hex("apaz-src:m3u|" + clean).substr(0, 32);
    }
    if (canon_src.size() != 32)
        return 0;

    const auto fp = source_id(active_source_);

    // Build reverse lookup maps: canonical 24-hex id -> catalog index
    std::unordered_map<std::string, unsigned> movie_map, show_map, live_map;
    if (search_movies_.loaded() && search_movies_.catalog().source_id == fp)
    {
        const auto &cat = search_movies_.catalog();
        movie_map.reserve(cat.size());
        for (unsigned i = 0; i < cat.size(); ++i)
        {
            const std::string pid = sync_extract_vod_provider_id(cat[i].id);
            if (!pid.empty())
                movie_map.emplace(sync_hash_vod(canon_src, "movies", pid), i);
        }
    }
    if (search_shows_.loaded() && search_shows_.catalog().source_id == fp)
    {
        const auto &cat = search_shows_.catalog();
        show_map.reserve(cat.size());
        for (unsigned i = 0; i < cat.size(); ++i)
        {
            const std::string pid = sync_extract_vod_provider_id(cat[i].id);
            if (!pid.empty())
                show_map.emplace(sync_hash_vod(canon_src, "series", pid), i);
        }
    }
    live_map.reserve(catalog_.size());
    for (unsigned i = 0; i < catalog_.size(); ++i)
    {
        if (catalog_[i].media_kind != iptv::MediaKind::live)
            continue;
        std::string pid = sync_extract_stream_id(catalog_[i].url);
        if (pid.empty())
            pid = std::string(catalog_[i].url);
        if (!pid.empty())
            live_map.emplace(sync_hash_channel(canon_src, pid), i);
    }

    // Existing favorites set to avoid redundant SQLite writes
    std::unordered_set<std::string> existing_favs;
    for (const auto &fav : library_.media_favorites(fp))
        existing_favs.insert(std::to_string(fav.kind) + ":" + fav.id);

    std::unordered_set<std::string> existing_live_favs(user_.favorite_ids.begin(),
                                                       user_.favorite_ids.end());
    std::unordered_set<std::string> existing_live_recent(user_.recent_channel_ids.begin(),
                                                         user_.recent_channel_ids.end());

    // Track changes
    const bool is_principal = (active_profile_id_.empty() || active_profile_id_ == "principal");
    std::vector<HomeItem> next_resumes;
    std::unordered_map<std::string, std::int64_t> next_resume_ts;
    int applied = 0;
    bool user_changed = false;
    bool synced_ok = false;

    const auto clear_vod_progress = [&](const std::string &kind, const std::string &item_id,
                                        const std::string &entry_name) -> bool {
        bool cleared = false;
        const bool is_movie = (kind == "movies");
        const auto &map = is_movie ? movie_map : show_map;
        const auto it = map.find(item_id);
        if (!is_principal)
        {
            const std::string target_id = (it != map.end())
                                              ? std::string((is_movie ? search_movies_ : search_shows_).catalog()[it->second].id)
                                              : std::string();
            const auto before = next_resumes.size();
            std::erase_if(next_resumes, [&](const HomeItem &r) {
                return (!target_id.empty() && r.id == target_id) ||
                       (!entry_name.empty() && r.title == entry_name);
            });
            if (next_resumes.size() != before)
            {
                ++applied;
                return true;
            }
            return false;
        }
        if (it != map.end())
        {
            const auto &lib = is_movie ? search_movies_ : search_shows_;
            const auto row = lib.catalog()[it->second];
            if (library_.save_playback_progress(row.id, 0, 0))
            {
                ++applied;
                cleared = true;
            }
        }
        // Fallback for series episodes (whose watch_history id is the episode id, not the series id)
        // or items matched by exact title in the local resume_items table.
        if (!entry_name.empty())
        {
            for (const auto &res : library_.unfinished_vod(selected_source_id_, fp))
            {
                if (res.channel.name == entry_name)
                {
                    if (library_.save_playback_progress(res.channel.id, 0, 0))
                    {
                        ++applied;
                        cleared = true;
                    }
                }
            }
        }
        return cleared;
    };

    const auto apply_vod_progress = [&](const std::string &kind, const std::string &item_id,
                                        double pos_sec, double dur_sec, std::int64_t updated_ms,
                                        const std::string &entry_name = {}) -> bool {
        if (pos_sec <= 0.0)
            return false;
        const bool is_movie = (kind == "movies");
        const auto &map = is_movie ? movie_map : show_map;
        const auto it = map.find(item_id);
        if (it == map.end())
            return false;
        const auto &lib = is_movie ? search_movies_ : search_shows_;
        const auto row = lib.catalog()[it->second];
        const auto pos_us = static_cast<std::uint64_t>(pos_sec * 1000000.0);
        const auto dur_us = static_cast<std::uint64_t>(std::max(0.0, dur_sec) * 1000000.0);
        const auto now_s = static_cast<std::int64_t>(updated_ms > 1000000000000LL ? updated_ms / 1000LL : updated_ms);
        const auto ts = now_s > 0 ? now_s : static_cast<std::int64_t>(platform::unix_time());
        if (!is_principal)
        {
            const std::string rid(row.id);
            const std::string rname = (!is_movie && !entry_name.empty()) ? entry_name : std::string(row.name);
            for (auto &existing : next_resumes)
            {
                if (existing.id == rid)
                {
                    if (ts > next_resume_ts[rid])
                        next_resume_ts[rid] = ts;
                    if (existing.position_us != pos_us || (dur_us > 0 && existing.duration_us != dur_us))
                    {
                        existing.position_us = pos_us;
                        if (dur_us > 0)
                            existing.duration_us = dur_us;
                        ++applied;
                        return true;
                    }
                    return false;
                }
            }
            next_resume_ts[rid] = ts;
            HomeItem hitem{rid, rname, std::string(row.group_title),
                           std::string(row.tvg_logo), true, pos_us, dur_us};
            hitem.cinema_kind = is_movie ? 0 : 1;
            next_resumes.push_back(std::move(hitem));
            ++applied;
            return true;
        }
        if (is_movie)
        {
            (void)library_.remember_vod(selected_source_id_, fp, row, "", ts);
            if (library_.save_playback_progress(row.id, pos_us, dur_us))
            {
                ++applied;
                return true;
            }
            return false;
        }
        // Series synced from Windows/Android carry the series id (+ optional episode label).
        // Avoid duplicating an existing local episode row for the same series.
        const std::string series_key(row.id);
        std::string existing_ep_id;
        std::uint64_t existing_pos_us = 0, existing_dur_us = 0;
        for (const auto &res : library_.unfinished_vod(selected_source_id_, fp))
        {
            const bool same_series = (!res.series.empty() && res.series == series_key) ||
                                     (res.channel.id == series_key) ||
                                     (!entry_name.empty() && res.channel.name == entry_name);
            if (same_series && res.channel.id != series_key)
            {
                existing_ep_id = res.channel.id;
                existing_pos_us = res.position_us;
                existing_dur_us = res.duration_us;
                break;
            }
        }
        if (!existing_ep_id.empty())
        {
            // Clean up any stale cloud placeholder row (channel == series_key).
            (void)library_.save_playback_progress(series_key, 0, 0);
            if (existing_pos_us != pos_us || (dur_us > 0 && existing_dur_us != dur_us))
            {
                if (library_.save_playback_progress(existing_ep_id, pos_us, dur_us))
                {
                    ++applied;
                    return true;
                }
            }
            return false;
        }
        auto snapshot = row.Copy();
        if (!entry_name.empty())
            snapshot.name = entry_name;
        if (library_.remember_vod(selected_source_id_, fp, snapshot, series_key, ts) &&
            library_.save_playback_progress(snapshot.id, pos_us, dur_us))
        {
            ++applied;
            return true;
        }
        return false;
    };

    using iptv::json::JsonReader;
    using iptv::json::ReadArray;
    using iptv::json::ReadObject;
    JsonReader reader(json);
    if (reader.Peek() != '{')
        return 0;

    (void)ReadObject(&reader, [&](const std::string &top_key, JsonReader *val) {
        if (top_key == "synced")
        {
            std::string b;
            if (val->StringOrScalar(&b, 16) && b == "true")
                synced_ok = true;
            return true;
        }
        if (top_key == "my_list" && val->Peek() == '[')
        {
            if (!is_principal)
                return val->SkipValue();
            return ReadArray(val, [&](JsonReader *entry) {
                if (entry->Peek() != '{')
                    return entry->SkipValue();
                std::string src, kind, id, deleted_s;
                (void)ReadObject(entry, [&](const std::string &k, JsonReader *v) {
                    if (k == "source") return v->StringOrScalar(&src, 64);
                    if (k == "kind") return v->StringOrScalar(&kind, 32);
                    if (k == "id") return v->StringOrScalar(&id, 64);
                    if (k == "deleted") return v->StringOrScalar(&deleted_s, 16);
                    return v->SkipValue();
                });
                if (src != canon_src || (kind != "movies" && kind != "series") || id.empty())
                    return true;
                const int mkind = kind == "movies" ? 0 : 1;
                const auto &map = mkind == 0 ? movie_map : show_map;
                const auto it = map.find(id);
                if (it == map.end())
                    return true;
                const auto &lib = mkind == 0 ? search_movies_ : search_shows_;
                const auto row = lib.catalog()[it->second];
                const std::string fkey = std::to_string(mkind) + ":" + std::string(row.id);
                if (deleted_s == "true")
                {
                    if (existing_favs.contains(fkey))
                    {
                        if (library_.save_media_favorite(fp, {mkind, std::string(row.id), std::string(row.name),
                                                              std::string(row.group_title), std::string(row.tvg_logo)}, false))
                        {
                            existing_favs.erase(fkey);
                            ++applied;
                        }
                    }
                    return true;
                }
                if (existing_favs.contains(fkey))
                    return true;
                if (library_.save_media_favorite(fp, {mkind, std::string(row.id), std::string(row.name),
                                                      std::string(row.group_title), std::string(row.tvg_logo)}, true))
                {
                    existing_favs.insert(fkey);
                    ++applied;
                }
                return true;
            });
        }
        if (top_key == "live_favorites" && val->Peek() == '[')
        {
            if (!is_principal)
                return val->SkipValue();
            return ReadArray(val, [&](JsonReader *entry) {
                if (entry->Peek() != '{')
                    return entry->SkipValue();
                std::string src, id, deleted_s;
                (void)ReadObject(entry, [&](const std::string &k, JsonReader *v) {
                    if (k == "source") return v->StringOrScalar(&src, 64);
                    if (k == "id") return v->StringOrScalar(&id, 64);
                    if (k == "deleted") return v->StringOrScalar(&deleted_s, 16);
                    return v->SkipValue();
                });
                if (src != canon_src || id.empty())
                    return true;
                const auto it = live_map.find(id);
                if (it == live_map.end())
                    return true;
                const std::string cid(catalog_[it->second].id);
                if (deleted_s == "true")
                {
                    if (existing_live_favs.contains(cid))
                    {
                        std::erase(user_.favorite_ids, cid);
                        existing_live_favs.erase(cid);
                        user_changed = true;
                        ++applied;
                    }
                    return true;
                }
                if (!existing_live_favs.contains(cid))
                {
                    user_.favorite_ids.push_back(cid);
                    existing_live_favs.insert(cid);
                    user_changed = true;
                    ++applied;
                }
                return true;
            });
        }
        if (top_key == "watch_history" && val->Peek() == '[')
        {
            return ReadArray(val, [&](JsonReader *entry) {
                if (entry->Peek() != '{')
                    return entry->SkipValue();
                std::string src, kind, id, name_s, title_s, pos_s, dur_s, at_s, completed_s, deleted_s;
                (void)ReadObject(entry, [&](const std::string &k, JsonReader *v) {
                    if (k == "source") return v->StringOrScalar(&src, 64);
                    if (k == "kind") return v->StringOrScalar(&kind, 32);
                    if (k == "id") return v->StringOrScalar(&id, 64);
                    if (k == "name") return v->StringOrScalar(&name_s, 256);
                    if (k == "title") return v->StringOrScalar(&title_s, 256);
                    if (k == "position") return v->StringOrScalar(&pos_s, 32);
                    if (k == "duration") return v->StringOrScalar(&dur_s, 32);
                    if (k == "at") return v->StringOrScalar(&at_s, 32);
                    if (k == "completed") return v->StringOrScalar(&completed_s, 16);
                    if (k == "deleted") return v->StringOrScalar(&deleted_s, 16);
                    return v->SkipValue();
                });
                if (src != canon_src || id.empty())
                    return true;
                if (kind == "channels")
                {
                    if (!is_principal)
                        return true;
                    const auto it = live_map.find(id);
                    if (it != live_map.end())
                    {
                        const std::string cid(catalog_[it->second].id);
                        if (!existing_live_recent.contains(cid))
                        {
                            user_.recent_channel_ids.push_back(cid);
                            existing_live_recent.insert(cid);
                            user_changed = true;
                            ++applied;
                        }
                    }
                    return true;
                }
                if (kind == "movies" || kind == "series")
                {
                    if (deleted_s == "true" || completed_s == "true")
                    {
                        (void)clear_vod_progress(kind, id, !name_s.empty() ? name_s : title_s);
                    }
                    else
                    {
                        const double pos_sec = sync_to_double(pos_s);
                        const double dur_sec = sync_to_double(dur_s);
                        const std::int64_t at_ms = static_cast<std::int64_t>(sync_to_double(at_s));
                        (void)apply_vod_progress(kind, id, pos_sec, dur_sec, at_ms,
                                                 !title_s.empty() ? title_s : name_s);
                    }
                }
                return true;
            });
        }
        if (top_key == "resume_positions" && val->Peek() == '{')
        {
            return ReadObject(val, [&](const std::string &rkey, JsonReader *rv) {
                if (rv->Peek() != '{')
                    return rv->SkipValue();
                std::string pos_s, dur_s, upd_s;
                (void)ReadObject(rv, [&](const std::string &k, JsonReader *v) {
                    if (k == "position") return v->StringOrScalar(&pos_s, 32);
                    if (k == "duration") return v->StringOrScalar(&dur_s, 32);
                    if (k == "updated_at") return v->StringOrScalar(&upd_s, 32);
                    return v->SkipValue();
                });
                // Key format: apaz-position:<canon_src>:<kind>:<item_id>:<ep>
                const std::string prefix = "apaz-position:" + canon_src + ":";
                if (!rkey.starts_with(prefix))
                    return true;
                const auto rest = std::string_view(rkey).substr(prefix.size());
                const auto c1 = rest.find(':');
                if (c1 == std::string_view::npos)
                    return true;
                const auto kind = std::string(rest.substr(0, c1));
                const auto rest2 = rest.substr(c1 + 1);
                const auto c2 = rest2.find(':');
                const auto item_id = std::string(c2 == std::string_view::npos ? rest2 : rest2.substr(0, c2));
                if ((kind == "movies" || kind == "series") && !item_id.empty())
                {
                    (void)apply_vod_progress(kind, item_id, sync_to_double(pos_s), sync_to_double(dur_s),
                                             static_cast<std::int64_t>(sync_to_double(upd_s)));
                }
                return true;
            });
        }
        return val->SkipValue();
    });

    if (!synced_ok)
        return 0;

    if (!is_principal)
    {
        std::stable_sort(next_resumes.begin(), next_resumes.end(),
                         [&](const HomeItem &a, const HomeItem &b) {
                             return next_resume_ts[a.id] > next_resume_ts[b.id];
                         });
        bool changed = (next_resumes.size() != profile_resumes_.size());
        if (!changed)
        {
            for (std::size_t i = 0; i < next_resumes.size(); ++i)
            {
                if (next_resumes[i].id != profile_resumes_[i].id ||
                    next_resumes[i].position_us != profile_resumes_[i].position_us)
                {
                    changed = true;
                    break;
                }
            }
        }
        profile_resumes_ = std::move(next_resumes);
        if (changed)
            ++revision_;
        return applied;
    }

    if (user_changed && is_principal)
    {
        (void)iptv::SaveUserState(path("iptv-favorites-v1.bin"), path("iptv-history-v1.bin"), user_);
    }
    if (applied > 0)
    {
        ++revision_;
    }
    return applied;
}

void Model::switch_profile_cache(const std::string &profile_id)
{
    active_profile_id_ = profile_id.empty() ? "principal" : profile_id;
    profile_resumes_.clear();
    const bool is_principal = (active_profile_id_ == "principal");
    if (!is_principal)
    {
        // Secondary profiles never display Principal's local lists/history,
        // and never erase Principal's saved SQLite/binary files on disk.
        user_.favorite_ids.clear();
        user_.recent_channel_ids.clear();
        favorite_order_.clear();
        for (auto &h : channel_history_)
            h = {};
    }
#ifdef APAZ_PS5_NATIVE
    const std::string cache_path =
        is_principal ? "/data/apazplayer/library_sync_cache.json"
                     : ("/data/apazplayer/library_sync_cache_v2_" + active_profile_id_ + ".json");
    if (FILE *fp = std::fopen(cache_path.c_str(), "rb"))
    {
        std::string buf;
        char chunk[4096];
        size_t n = 0;
        while ((n = std::fread(chunk, 1, sizeof(chunk), fp)) > 0 && buf.size() < 524288)
            buf.append(chunk, n);
        std::fclose(fp);
        if (!buf.empty())
            (void)apply_cloud_library_sync(buf);
    }
#endif
    ++revision_;
}

std::string Model::build_profile_sync_snapshot() const
{
    if (profile_resumes_.empty() || !is_set_up(active_source_))
        return {};

    std::string canon_src;
    if (active_source_ == iptv::SourceKind::Xtream)
    {
        std::string server = sync_trim(xtream_.server_url);
        for (char &c : server)
            c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
        if (!server.empty() && server.back() != '/')
            server.push_back('/');
        canon_src = sync_sha256_hex("apaz-src:xtream|" + server + "|" + sync_trim(xtream_.username) + "|" + xtream_.password).substr(0, 32);
    }
    else if (active_source_ == iptv::SourceKind::Custom)
    {
        const std::string clean = sync_trim(custom_url_);
        if (!clean.empty())
            canon_src = sync_sha256_hex("apaz-src:m3u|" + clean).substr(0, 32);
    }
    if (canon_src.size() != 32)
        return {};

    const auto escape = [](std::string_view in) {
        std::string out;
        out.reserve(in.size() + 8);
        for (unsigned char c : in)
        {
            if (c == '\\') out += "\\\\";
            else if (c == '"') out += "\\\"";
            else if (c == '\n') out += "\\n";
            else if (c == '\r') out += "\\r";
            else if (c == '\t') out += "\\t";
            else if (c >= 0x20) out.push_back(static_cast<char>(c));
        }
        return out;
    };

    const std::int64_t now_ms = static_cast<std::int64_t>(platform::unix_time()) * 1000LL;
    std::string hist = "[";
    std::string pos = "{";
    bool first = true;
    int count = 0;

    for (const auto &r : profile_resumes_)
    {
        if (r.position_us == 0 || r.id.empty())
            continue;
        const std::string pid = sync_extract_vod_provider_id(r.id);
        if (pid.empty())
            continue;
        const std::string media_kind = (r.cinema_kind == 1) ? "series" : "movies";
        const std::string item_id = sync_hash_vod(canon_src, media_kind, pid);
        if (item_id.size() != 24)
            continue;
        const double pos_sec = static_cast<double>(r.position_us) / 1000000.0;
        const double dur_sec = static_cast<double>(r.duration_us) / 1000000.0;
        const std::int64_t entry_ms = now_ms - static_cast<std::int64_t>(count) * 1000LL;
        if (!first)
        {
            hist.push_back(',');
            pos.push_back(',');
        }
        first = false;
        hist += "{\"source\":\"" + canon_src + "\",\"kind\":\"" + media_kind +
                "\",\"id\":\"" + item_id + "\",\"name\":\"" + escape(r.title) +
                "\",\"title\":\"" + escape(r.title) + "\",\"position\":" + std::to_string(pos_sec) +
                ",\"duration\":" + std::to_string(dur_sec) + ",\"completed\":false,\"at\":" +
                std::to_string(entry_ms);
        if (!r.logo.empty())
            hist += ",\"posterUrl\":\"" + escape(r.logo) + "\"";
        hist.push_back('}');

        pos += "\"apaz-position:" + canon_src + ":" + media_kind + ":" + item_id + ":\":{\"position\":" +
               std::to_string(pos_sec);
        if (dur_sec > 0.0)
            pos += ",\"duration\":" + std::to_string(dur_sec);
        pos += ",\"updated_at\":" + std::to_string(entry_ms) + "}";
        ++count;
        if (count >= 40)
            break;
    }

    if (count == 0)
        return {};
    hist.push_back(']');
    pos.push_back('}');
    return "{\"watch_history\":" + hist + ",\"resume_positions\":" + pos + "}";
}

std::string Model::canonical_resume_key(std::string_view id, int cinema_kind) const
{
    if (id.empty() || !is_set_up(active_source_))
        return {};
    std::string canon_src;
    if (active_source_ == iptv::SourceKind::Xtream)
    {
        std::string server = sync_trim(xtream_.server_url);
        for (char &c : server)
            c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
        if (!server.empty() && server.back() != '/')
            server.push_back('/');
        canon_src = sync_sha256_hex("apaz-src:xtream|" + server + "|" + sync_trim(xtream_.username) + "|" + xtream_.password).substr(0, 32);
    }
    else if (active_source_ == iptv::SourceKind::Custom)
    {
        const std::string clean = sync_trim(custom_url_);
        if (!clean.empty())
            canon_src = sync_sha256_hex("apaz-src:m3u|" + clean).substr(0, 32);
    }
    if (canon_src.size() != 32)
        return {};
    const std::string pid = sync_extract_vod_provider_id(id);
    if (pid.empty())
        return {};
    const std::string media_kind = (cinema_kind == 1) ? "series" : "movies";
    const std::string item_id = sync_hash_vod(canon_src, media_kind, pid);
    if (item_id.size() != 24)
        return {};
    return canon_src + ":" + media_kind + ":" + item_id;
}

}
