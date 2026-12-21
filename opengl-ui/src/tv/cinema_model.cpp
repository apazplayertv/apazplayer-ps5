// ApazPlayer PS5 - Home discoveries and genre navigation over the native catalogues.
// Copyright (C) 2026 ApazPlayer contributors.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "tv/model.hpp"
#include "tv/platform.hpp"
#include <algorithm>
#include <map>
#include <queue>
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
            else if (!search_vod_allowed(item) || hidden_channels_.contains(std::string(item.id))) continue;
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
    item.plot=meta.plot;item.year=meta.year;item.rating=meta.rating;item.genre=meta.genre;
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
        const auto &meta=lib.details(item.id);card.plot=meta.plot;card.year=meta.year;card.rating=meta.rating;card.genre=meta.genre;
        if(!meta.poster.empty())card.logo=meta.poster;
        rows[saved.kind].push_back(std::move(card));
    }
    rows[2]=home_items()[1];
    for(auto &item:rows[2]){item.cinema_kind=2;item.source=source;}
    return rows;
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

}
