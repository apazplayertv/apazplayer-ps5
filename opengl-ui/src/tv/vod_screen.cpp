// ProsperoTV - A virtual list: only the visible movies or episodes are drawn.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
#include "tv/i18n.hpp"
#include "tv/vod_screen.hpp"
#include "tv/category_path.hpp"
#include "tv/draw.hpp"
#include <chrono>
#include <algorithm>
#include <cctype>
#include <map>
#include <unordered_map>
#include <set>
#include <cstdlib>
#include <iterator>

namespace ptv
{
namespace
{
constexpr int kRows = 7;
constexpr float kLetterX = 1274.0f;
constexpr float kLetterTop = 294.0f;
constexpr float kLetterPitch = 22.0f;
// The first is the default: newest additions (with 8K demoted on PS5), or a show's episodes in order.
constexpr const char *kSorts[] = {"Recently added", "Ordre du fournisseur", "Title A-Z",
                                  "Title Z-A", "Newest year", "Highest rating"};
constexpr int kSortCount = static_cast<int>(std::size(kSorts));

bool is_8k_label(std::string_view text)
{
    for (std::size_t i = 0; i + 1 < text.size(); ++i)
    {
        const unsigned char c0 = static_cast<unsigned char>(text[i]);
        const unsigned char c1 = static_cast<unsigned char>(text[i + 1]);
        if (c0 == '8' && (c1 == 'k' || c1 == 'K'))
        {
            const bool left_ok = (i == 0) || !std::isalnum(static_cast<unsigned char>(text[i - 1]));
            const bool right_ok =
                (i + 2 >= text.size()) || !std::isalnum(static_cast<unsigned char>(text[i + 2]));
            if (left_ok && right_ok)
                return true;
        }
    }
    return text.find("4320") != std::string_view::npos ||
           text.find("7680") != std::string_view::npos;
}

// Language filter choices for Categories modal (index 0 = show all).
struct CatLangChoice
{
    const char *label;
    const char *code;
};
constexpr CatLangChoice kCatLangChoices[] = {
    {"Toutes", ""},     {"Français", "FR"}, {"Deutsch", "DE"},    {"English", "EN"},
    {"Español", "ES"},  {"Português", "PT"},{"Italiano", "IT"},   {"Nederlands", "NL"},
    {"العربية", "AR"},  {"Türkçe", "TR"},   {"Polski", "PL"},     {"Русский", "RU"},
};
constexpr int kCatLangCount = static_cast<int>(std::size(kCatLangChoices));

std::string upper_ascii(std::string_view in)
{
    std::string out;
    out.reserve(in.size());
    for (unsigned char c : in)
        out.push_back(static_cast<char>(std::toupper(c)));
    return out;
}

// Extracts a leading 2- or 3-letter country/language prefix if present (e.g. "FR - ENFANTS" -> "FR").
std::string category_lang_prefix(std::string_view raw)
{
    while (!raw.empty() && (raw.front() == ' ' || raw.front() == '\t' || raw.front() == '[' || raw.front() == '('))
        raw.remove_prefix(1);
    std::size_t len = 0;
    while (len < raw.size() && len < 4 && std::isalpha(static_cast<unsigned char>(raw[len])))
        ++len;
    if (len < 2 || len > 3 || len >= raw.size())
        return {};
    const unsigned char sep = static_cast<unsigned char>(raw[len]);
    if (sep != ' ' && sep != '-' && sep != '|' && sep != ':' && sep != '/' && sep != ']' && sep != ')')
        return {};
    const std::string code = upper_ascii(raw.substr(0, len));
    static constexpr const char *kKnown[] = {
        "FR", "VF", "VFF", "ENG", "EN", "US", "UK", "GB", "CA", "AU",
        "DE", "GER", "AT", "CH", "ES", "SPA", "LA", "LAT", "MX",
        "PT", "BR", "POR", "IT", "ITA", "NL", "NLD", "BE",
        "AR", "ARA", "TR", "TUR", "PL", "POL", "RU", "RUS",
        "GR", "RO", "AL", "BG", "HR", "RS", "SRB", "MK", "BIH", "SLO",
        "SE", "NO", "DK", "FI", "CZ", "SK", "HU", "UA",
        "JP", "JPN", "KR", "KOR", "CN", "IN", "IND", "HI", "IL", "HE", "FA", "IR", "PK", "AF",
        "TH", "VN", "ID", "MY", "PH", "AF", "EU", "EX",
    };
    for (const char *k : kKnown)
        if (code == k)
            return code;
    return {};
}

bool category_matches_lang(std::string_view prefix, std::string_view target)
{
    if (prefix.empty() || target.empty())
        return true;
    if (target == "FR")
        return prefix == "FR" || prefix == "VF" || prefix == "VFF" || prefix == "BE" || prefix == "CA" || prefix == "CH";
    if (target == "DE")
        return prefix == "DE" || prefix == "GER" || prefix == "AT" || prefix == "CH";
    if (target == "EN")
        return prefix == "EN" || prefix == "ENG" || prefix == "US" || prefix == "UK" || prefix == "GB" || prefix == "AU" || prefix == "CA";
    if (target == "ES")
        return prefix == "ES" || prefix == "SPA" || prefix == "LA" || prefix == "LAT" || prefix == "MX";
    if (target == "PT")
        return prefix == "PT" || prefix == "POR" || prefix == "BR";
    if (target == "IT")
        return prefix == "IT" || prefix == "ITA";
    if (target == "NL")
        return prefix == "NL" || prefix == "NLD" || prefix == "BE";
    if (target == "AR")
        return prefix == "AR" || prefix == "ARA";
    if (target == "TR")
        return prefix == "TR" || prefix == "TUR";
    if (target == "PL")
        return prefix == "PL" || prefix == "POL";
    if (target == "RU")
        return prefix == "RU" || prefix == "RUS";
    return prefix == target;
}

bool is_movie_prefix_token(std::string_view up)
{
    static constexpr const char *kTokens[] = {
        "FR", "DE", "EN", "US", "UK", "GB", "ES", "PT", "BR", "IT", "NL", "BE", "AR", "TR", "PL", "RU", "GR",
        "VF", "VFF", "VOSTFR", "VO", "MULTI", "TRUEFRENCH", "SUBS", "SUB",
        "4K", "8K", "UHD", "FHD", "HD", "SD", "HDR", "HDR10", "DV", "HEVC", "H265", "H264",
        "NF", "NETFLIX", "AMZN", "D+", "DISNEY", "HMAX", "HBO", "ATVP", "APPLE", "BLU", "BLURAY", "REMUX", "IMAX",
        "2160P", "1080P", "720P", "3840P", "4320P",
    };
    std::size_t pos = 0;
    while (pos < up.size())
    {
        while (pos < up.size() && (up[pos] == ' ' || up[pos] == '-' || up[pos] == '_' || up[pos] == '|' || up[pos] == '[' || up[pos] == ']' || up[pos] == '(' || up[pos] == ')'))
            ++pos;
        if (pos >= up.size())
            break;
        std::size_t end = pos;
        while (end < up.size() && up[end] != ' ' && up[end] != '-' && up[end] != '_' && up[end] != '|' && up[end] != '[' && up[end] != ']' && up[end] != '(' && up[end] != ')')
            ++end;
        const std::string_view tok = up.substr(pos, end - pos);
        bool ok = false;
        for (const char *k : kTokens)
            if (tok == k) { ok = true; break; }
        if (!ok)
            return false;
        pos = end;
    }
    return true;
}

// Higher score = better default version to display on the grid.
int movie_quality_rank(std::string_view name, std::string_view group)
{
    const std::string up = upper_ascii(name) + " " + upper_ascii(group);
    if (is_8k_label(up))
        return 10; // keep 8K demoted on PS5
    const bool has_4k = up.find("4K") != std::string::npos || up.find("UHD") != std::string::npos ||
                        up.find("2160") != std::string::npos || up.find("3840") != std::string::npos;
    const bool has_dv = up.find("DV") != std::string::npos || up.find("DOLBY VISION") != std::string::npos;
    const bool has_hdr = up.find("HDR") != std::string::npos;
    const bool has_fhd = up.find("FHD") != std::string::npos || up.find("1080") != std::string::npos;
    const bool has_hd = up.find("HD") != std::string::npos || up.find("720") != std::string::npos;
    if (has_4k && has_dv) return 100;
    if (has_4k && has_hdr) return 90;
    if (has_4k) return 80;
    if (has_fhd) return 60;
    if (has_hd) return 40;
    return 20;
}

std::string movie_variant_label(std::string_view name, std::string_view group)
{
    const std::string up = upper_ascii(name) + " " + upper_ascii(group);
    std::string quality;
    if (is_8k_label(up)) quality = "8K";
    else if (up.find("4K") != std::string::npos || up.find("UHD") != std::string::npos ||
             up.find("2160") != std::string::npos || up.find("3840") != std::string::npos)
    {
        quality = "4K";
        if (up.find("DV") != std::string::npos || up.find("DOLBY VISION") != std::string::npos)
            quality += " DV";
        else if (up.find("HDR") != std::string::npos)
            quality += " HDR";
    }
    else if (up.find("FHD") != std::string::npos || up.find("1080") != std::string::npos)
        quality = "FHD";
    else if (up.find("HD") != std::string::npos || up.find("720") != std::string::npos)
        quality = "HD";
    else
        quality = "SD";

    const std::string prefix = category_lang_prefix(name);
    const std::string cat_prefix = category_lang_prefix(group);
    const std::string &lang = !prefix.empty() ? prefix : cat_prefix;
    if (!lang.empty())
        quality += " · " + lang;
    return quality;
}

// Conservative normalized key: strips IPTV quality/language prefix before " - "/" | " and trailing [tag],
// while keeping release year (2022) intact so remakes are never merged.
std::string movie_dedup_key(std::string_view raw)
{
    std::string_view s = raw;
    // Strip up to 2 leading IPTV prefix segments (e.g. "FR - 4K-DV - Title (2022)")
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
        const std::string head_up = upper_ascii(s.substr(0, sep));
        if (!is_movie_prefix_token(head_up))
            break;
        s.remove_prefix(sep + sep_len);
    }
    while (!s.empty() && s.back() == ' ')
        s.remove_suffix(1);
    // Strip trailing bracketed quality tags like "[4K]", "[MULTI]"
    while (!s.empty() && s.back() == ']')
    {
        const auto open = s.rfind('[');
        if (open == std::string_view::npos || open == 0)
            break;
        const std::string tag_up = upper_ascii(s.substr(open + 1, s.size() - open - 2));
        if (!is_movie_prefix_token(tag_up))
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
            key.push_back(static_cast<char>(std::tolower(c)));
            last_space = false;
        }
        else if (!last_space && (c == ' ' || c == '-' || c == '_' || c == '.' || c == ':'))
        {
            key.push_back(' ');
            last_space = true;
        }
    }
    while (!key.empty() && key.back() == ' ')
        key.pop_back();
    return key.size() >= 3 ? key : std::string();
}
} // namespace
int VodScreen::columns() const
{
    return shared_.model.view.vod_kind < 0                                      ? 2
           : shared_.model.view.vod_kind == static_cast<int>(VodKind::episodes) ? 1
                                                                                : 6;
}
int VodScreen::page_size() const
{
    return columns() == 1 ? kRows : columns() * 2;
}
bool VodScreen::show_sidebar() const
{
    const auto kind = shared_.model.view.vod_kind;
    return kind == static_cast<int>(VodKind::movies) ||
           kind == static_cast<int>(VodKind::series);
}
void VodScreen::ensure_sidebar_visible()
{
    constexpr int kSidebarVisible = 11;
    const int n = static_cast<int>(category_choices_.size());
    sidebar_focus_ = std::clamp(sidebar_focus_, 0, std::max(0, n - 1));
    if (sidebar_focus_ < sidebar_top_)
        sidebar_top_ = sidebar_focus_;
    if (sidebar_focus_ >= sidebar_top_ + kSidebarVisible)
        sidebar_top_ = sidebar_focus_ - kSidebarVisible + 1;
    sidebar_top_ = std::clamp(sidebar_top_, 0, std::max(0, n - kSidebarVisible));
}
void VodScreen::sync_sidebar()
{
    const auto &model = shared_.model;
    const auto &vod = model.vod();
    if (sidebar_revision_ == vod.revision() && sidebar_model_revision_ == model.revision())
        return;
    const std::string keep_name =
        sidebar_focus_ >= 0 && sidebar_focus_ < static_cast<int>(category_choices_.size())
            ? category_choices_[sidebar_focus_].name
            : model.view.vod_category;
    rebuild_category_choices();
    sidebar_revision_ = vod.revision();
    sidebar_model_revision_ = model.revision();
    sidebar_focus_ = 0;
    for (int i = 0; i < static_cast<int>(category_choices_.size()); ++i)
    {
        if (category_choices_[i].name == keep_name)
        {
            sidebar_focus_ = i;
            break;
        }
    }
    ensure_sidebar_visible();
}
bool VodScreen::has_letters() const
{
    const auto kind = shared_.model.view.vod_kind;
    return (kind == static_cast<int>(VodKind::movies) ||
            kind == static_cast<int>(VodKind::series)) &&
           !rows_.empty() &&
           std::any_of(letter_starts_.begin(), letter_starts_.end(),
                       [](int start) { return start >= 0; });
}
int VodScreen::current_letter() const
{
    const auto *row = focused();
    if (row && !row->key.empty() && letter_starts_[letter_of_key(row->key)] >= 0)
        return letter_of_key(row->key);
    for (int letter = 0; letter < kLetterCount; ++letter)
        if (letter_starts_[letter] >= 0)
            return letter;
    return 0;
}
void VodScreen::enter_letters()
{
    auto &view = shared_.model.view;
    const auto row = *focused();
    // A letter must lead to a continuous group, even after provider/newest-first browsing.
    if (view.vod_sort != 2)
    {
        view.vod_sort = 2;
        sync();
        const auto kept = std::find_if(rows_.begin(), rows_.end(),
                                       [&](const Row &candidate)
                                       {
                                           return candidate.kind == row.kind &&
                                                  candidate.item == row.item &&
                                                  candidate.category == row.category;
                                       });
        if (kept != rows_.end())
            view.vod_focus = static_cast<int>(kept - rows_.begin());
    }
    if (focused()->key.empty() ||
        (focused()->kind == Kind::category && shared_.model.category_hidden(focused()->category)))
        view.vod_focus = letter_starts_[current_letter()];
    top_ = view.vod_focus / columns() * columns();
    page_dir_ = 0;
    letters_focused_ = true;
}
void VodScreen::enter_kind(VodKind kind)
{
    root_kind_=kind;
    auto &view=shared_.model.view;
    const bool episodes=kind==VodKind::series && view.vod_kind==int(VodKind::episodes);
    if(!episodes && view.vod_kind!=int(kind))
    {
        view.vod_kind=int(kind);view.vod_category.clear();view.vod_genre.clear();view.vod_year.clear();
        view.vod_query.clear();view.vod_focus=0;view.vod_series.clear();
    }
    view.vod_all=true;
    toolbar_focused_=view.vod_kind!=int(VodKind::episodes);
    enter();
}
void VodScreen::enter()
{
    letters_focused_ = false;
    sidebar_focused_ = false;
    const auto &view = shared_.model.view;
    if (view.vod_kind >= 0)
        shared_.model.vod().select(static_cast<VodKind>(view.vod_kind), view.vod_series);
    sync();
    if (show_sidebar())
    {
        sync_sidebar();
        // Land directly on the category sidebar (aligned with the active category)
        for (int i = 0; i < static_cast<int>(category_choices_.size()); ++i)
        {
            if (category_choices_[i].name == view.vod_category)
            {
                sidebar_focus_ = i;
                break;
            }
        }
        ensure_sidebar_visible();
        sidebar_focused_ = !category_choices_.empty();
        if (sidebar_focused_)
            toolbar_focused_ = false;
    }
}
bool VodScreen::shows_a_title(const Row &row)
{
    return row.kind == Kind::item || row.kind == Kind::resume;
}
const VodScreen::Row *VodScreen::focused() const
{
    const int focus = shared_.model.view.vod_focus;
    return focus >= 0 && static_cast<std::size_t>(focus) < rows_.size() ? &rows_[focus] : nullptr;
}
void VodScreen::sync()
{
    auto &model = shared_.model;
    auto &view = model.view;
    const auto &vod = model.vod();
    model.set_vod_overview(view.vod_kind < 0);
    rows_.clear();
    movie_variants_.clear();
    if (view.vod_kind < 0)
        rows_ = {{Kind::movies, tr("Movies"), {}, 0, model.vod_count(VodKind::movies)},
                 {Kind::shows, tr("TV shows"), {}, 0, model.vod_count(VodKind::series)}};
    else
    {
        const auto &catalog = vod.catalog();
        const bool need_meta_filter = !view.vod_genre.empty() || !view.vod_year.empty();
        std::unordered_map<std::string, std::string> categories;
        std::vector<Row> items;
        items.reserve(std::min<std::size_t>(catalog.size(), 200000u));
        for (unsigned i = 0; i < catalog.size(); ++i)
        {
            const auto item = catalog[i];
            if (!model.vod_allowed(i))
                continue;
            if (view.vod_query.empty() && !view.vod_category.empty() &&
                !category_belongs(item.group_title, view.vod_category))
                continue;
            if (need_meta_filter)
            {
                const auto &details = vod.details(item.id);
                if (!view.vod_year.empty() && details.year != view.vod_year)
                    continue;
                if (!view.vod_genre.empty())
                {
                    const auto genres = vod_genres(details.genre);
                    if (std::find(genres.begin(), genres.end(), view.vod_genre) == genres.end())
                        continue;
                }
            }
            const bool searching = !view.vod_query.empty() || need_meta_filter;
            if (!searching && !view.vod_all)
            {
                auto child = category_trim(item.group_title);
                while (!child.empty() && category_parent(child) != view.vod_category)
                    child = category_parent(child);
                if (!child.empty() && child != view.vod_category)
                {
                    categories.emplace(std::string(child), std::string(category_leaf(child)));
                    continue;
                }
            }
            if (!model.category_hidden(item.group_title) &&
                (view.vod_query.empty() || contains_nocase(item.name, view.vod_query)))
                items.push_back({Kind::item, std::string(item.name), {}, i});
        }
        const bool plain = !view.vod_all && view.vod_query.empty() && view.vod_genre.empty() &&
                           view.vod_year.empty();
        // Where the show was left, above its seasons.
        const auto resume = plain && view.vod_category.empty() &&
                                    view.vod_kind == static_cast<int>(VodKind::episodes)
                                ? model.series_resume()
                                : std::nullopt;
        if (resume)
        {
            auto label =
                std::string(tr("Continue")) + " · " + std::string(catalog[resume->index].name);
            if (resume->position_us)
                label += " (" + std::to_string(resume->position_us / 60000000) +
                         tr(" min watched") + ")";
            rows_.push_back({Kind::resume, std::move(label), {}, resume->index});
        }
        if (plain && !catalog.empty())
            rows_.push_back({Kind::all, tr("Browse all"), {}, 0});
        std::vector<std::pair<std::string, std::string>> ordered(categories.begin(),
                                                                 categories.end());
        if (view.vod_kind == static_cast<int>(VodKind::episodes))
            std::sort(ordered.begin(), ordered.end(),
                      [](const auto &left, const auto &right)
                      {
                          return left.first.size() != right.first.size()
                                     ? left.first.size() < right.first.size()
                                     : left.first < right.first;
                      });
        for (const auto &[path, name] : ordered)
            rows_.push_back({Kind::category, name, path, 0});
        // Group duplicate movie quality variants (e.g. 4K-DV / FHD / HD) under one poster card.
        if (view.vod_kind == static_cast<int>(VodKind::movies) && items.size() > 1)
        {
            std::unordered_map<std::string, std::size_t> by_key;
            by_key.reserve(items.size());
            std::vector<Row> deduped;
            deduped.reserve(items.size());
            std::vector<int> best_rank;
            best_rank.reserve(items.size());
            std::unordered_map<std::size_t, std::vector<unsigned>> variant_lists;
            for (const auto &row : items)
            {
                const auto ch = catalog[row.item];
                const std::string key = movie_dedup_key(ch.name);
                if (key.empty())
                {
                    deduped.push_back(row);
                    best_rank.push_back(0);
                    continue;
                }
                const int rank = movie_quality_rank(ch.name, ch.group_title);
                const auto it = by_key.find(key);
                if (it == by_key.end())
                {
                    const std::size_t pos = deduped.size();
                    by_key.emplace(key, pos);
                    deduped.push_back(row);
                    best_rank.push_back(rank);
                }
                else
                {
                    const std::size_t pos = it->second;
                    auto &list = variant_lists[pos];
                    if (list.empty())
                        list.push_back(deduped[pos].item);
                    list.push_back(row.item);
                    if (rank > best_rank[pos])
                    {
                        deduped[pos].item = row.item;
                        deduped[pos].text = row.text;
                        best_rank[pos] = rank;
                    }
                }
            }
            for (auto &[pos, list] : variant_lists)
            {
                std::sort(list.begin(), list.end(),
                          [&](unsigned a, unsigned b)
                          {
                              return movie_quality_rank(catalog[a].name, catalog[a].group_title) >
                                     movie_quality_rank(catalog[b].name, catalog[b].group_title);
                          });
                movie_variants_.emplace(deduped[pos].item, std::move(list));
            }
            items.swap(deduped);
        }
        const bool episodes = view.vod_kind == static_cast<int>(VodKind::episodes);
        const bool demote_8k =
            !episodes && !is_8k_label(view.vod_category) && !is_8k_label(view.vod_query);
        // Precompute sort keys once per item so std::stable_sort avoids millions of
        // hash-map lookups, is_8k scans, and strtof parses on large (100k+) catalogs.
        struct SortMeta
        {
            unsigned pos = 0;
            std::uint32_t added = 0;
            float rating = 0.0f;
            std::string_view year{};
            bool is_8k = false;
        };
        if (items.size() > 1)
        {
            std::vector<SortMeta> meta(items.size());
            const bool need_8k = demote_8k && (view.vod_sort == 0 || view.vod_sort == 1);
            const bool need_added = view.vod_sort == 0 && !episodes;
            const bool need_year = view.vod_sort == 4;
            const bool need_rating = view.vod_sort == 5;
            for (unsigned idx = 0; idx < items.size(); ++idx)
            {
                const auto ch = catalog[items[idx].item];
                SortMeta m;
                m.pos = idx;
                if (need_8k)
                    m.is_8k = is_8k_label(ch.name) || is_8k_label(ch.group_title);
                if (need_added)
                    m.added = vod.added(items[idx].item);
                if (need_year || need_rating)
                {
                    const auto &d = vod.details(ch.id);
                    if (need_year)
                        m.year = d.year;
                    if (need_rating && !d.rating.empty())
                        m.rating = std::strtof(d.rating.c_str(), nullptr);
                }
                meta[idx] = m;
            }
            std::stable_sort(meta.begin(), meta.end(),
                             [&](const SortMeta &left, const SortMeta &right)
                             {
                                 if (need_8k && left.is_8k != right.is_8k)
                                     return !left.is_8k;
                                 // Sort 1 is Provider order: keep exact catalog order (after 8K demotion).
                                 if (view.vod_sort == 1 && !episodes)
                                     return false;
                                 // Sort 0 is Recently added: newest first, ties keep provider order,
                                 // undated (0) follow by title.
                                 if (need_added)
                                 {
                                     if (left.added != right.added)
                                         return left.added > right.added;
                                     if (left.added)
                                         return false;
                                 }
                                 if (view.vod_sort == 3)
                                     return items[left.pos].text > items[right.pos].text;
                                 if (need_year && left.year != right.year)
                                     return left.year > right.year;
                                 if (need_rating && left.rating != right.rating)
                                     return left.rating > right.rating;
                                 if (episodes && view.vod_sort != 2)
                                     return catalog[items[left.pos].item].source_line <
                                            catalog[items[right.pos].item].source_line;
                                 return items[left.pos].text < items[right.pos].text;
                             });
            std::vector<Row> sorted;
            sorted.reserve(items.size());
            for (const auto &m : meta)
                sorted.push_back(std::move(items[m.pos]));
            items.swap(sorted);
        }
        rows_.reserve(rows_.size() + items.size());
        rows_.insert(rows_.end(), std::make_move_iterator(items.begin()),
                     std::make_move_iterator(items.end()));
    }
    letter_starts_.fill(-1);
    if ((view.vod_kind == static_cast<int>(VodKind::movies) ||
         view.vod_kind == static_cast<int>(VodKind::series)) &&
        view.vod_sort == 2)
    {
        for (auto &row : rows_)
            if (row.kind == Kind::item || row.kind == Kind::category)
            {
                iptv::ChannelView named{};
                named.name = row.text;
                row.key = sort_key(named);
            }
        std::stable_sort(rows_.begin(), rows_.end(),
                         [](const Row &left, const Row &right)
                         {
                             if (left.key.empty() || right.key.empty())
                                 return left.key.empty() && !right.key.empty();
                             return left.key < right.key;
                         });
        for (int i = 0; i < static_cast<int>(rows_.size()); ++i)
            if (!rows_[i].key.empty() &&
                (rows_[i].kind != Kind::category || !model.category_hidden(rows_[i].category)))
            {
                auto &start = letter_starts_[letter_of_key(rows_[i].key)];
                if (start < 0)
                    start = i;
            }
    }
    if (!has_letters())
        letters_focused_ = false;
    if (details_open_)
    {
        const auto found = std::find_if(
            rows_.begin(), rows_.end(), [&](const Row &row)
            { return row.kind == Kind::item && vod.catalog()[row.item].id == detail_item_id_; });
        if (found == rows_.end())
            details_open_ = false;
        else
            view.vod_focus = static_cast<int>(found - rows_.begin());
    }
    view.vod_focus = std::clamp(view.vod_focus, 0, std::max(0, static_cast<int>(rows_.size()) - 1));
    top_ = std::max(0, (view.vod_focus / columns() - (columns() == 1 ? kRows - 1 : 1)) * columns());
    revision_ = vod.revision();
    model_revision_ = model.revision();
    counts_revision_ = model.search_revision();
}
void VodScreen::update()
{
    shared_.model.set_vod_overview(shared_.model.view.vod_kind < 0);
    if (revision_ != shared_.model.vod().revision() ||
        model_revision_ != shared_.model.revision() ||
        counts_revision_ != shared_.model.search_revision())
        sync();
    if (show_sidebar())
        sync_sidebar();
}
void VodScreen::refresh()
{
    if (shared_.model.active_source() == iptv::SourceKind::Custom)
    {
        shared_.model.refresh();
        return;
    }
    const auto &view = shared_.model.view;
    if (view.vod_kind < 0)
    {
        shared_.model.set_vod_overview(true, true);
        sync();
        return;
    }
    if (view.vod_kind >= 0)
    {
        shared_.model.vod().invalidate_cache(true);
        shared_.model.vod().select(static_cast<VodKind>(view.vod_kind), view.vod_series, true);
    }
}
bool VodScreen::back()
{
    auto &view = shared_.model.view;
    if (details_open_)
    {
        details_open_ = false;
        return true;
    }
    if (filters_open_)
    {
        filters_open_ = false;
        return true;
    }
    if (categories_open_)
    {
        if (cat_lang_open_)
        {
            cat_lang_open_ = false;
            return true;
        }
        categories_open_ = false;
        return true;
    }
    if (letters_focused_)
    {
        letters_focused_ = false;
        return true;
    }
    if (sidebar_focused_)
    {
        sidebar_focused_ = false;
        return true;
    }
    if (!view.vod_query.empty())
        view.vod_query.clear();
    else if (view.vod_all && !view.vod_category.empty())
        view.vod_category.clear();
    else if (!view.vod_category.empty())
        view.vod_category = category_parent(view.vod_category);
    else if (view.vod_kind == static_cast<int>(VodKind::episodes))
    {
        view.vod_kind = static_cast<int>(VodKind::series);
        view.vod_series.clear();
        view.vod_series_name.clear();
        view.vod_series_cover.clear();
        shared_.model.vod().select(VodKind::series);
    }
    else if (view.vod_kind >= 0)
    {
        return false;
    }
    else
        return false;
    view.vod_focus = 0;
    sync();
    return true;
}
void VodScreen::open_details(unsigned item_index)
{
    details_open_ = true;
    detail_item_id_ = shared_.model.vod().catalog()[item_index].id;
    detail_scroll_ = 0;
    detail_action_ = 0;
    detail_variant_ = 0;
    shared_.model.vod().request_details(item_index);
}
void VodScreen::handle(const InputFrame &input, ui::Feedback &feedback)
{
    auto &model = shared_.model;
    auto &view = model.view;
    if (categories_open_)
    {
        handle_categories(input, feedback);
        return;
    }
    if (filters_open_)
    {
        handle_filters(input);
        return;
    }
    if (details_open_)
    {
        const bool can_fav = view.vod_kind == int(VodKind::movies);
        const auto *f_row = focused();
        const auto vit = (f_row && f_row->kind == Kind::item)
                             ? movie_variants_.find(f_row->item)
                             : movie_variants_.end();
        const int vcount = (vit != movie_variants_.end()) ? static_cast<int>(vit->second.size()) : 1;
        if (vcount > 1 && (input.is_pressed(Action::jump_next) || input.is_pressed(Action::jump_prev)))
        {
            const int step = input.is_pressed(Action::jump_next) ? 1 : -1;
            detail_variant_ = (detail_variant_ + step + vcount) % vcount;
            feedback.play(audio::Cue::focus);
            return;
        }
        if (can_fav && (input.nav == Direction::left || input.nav == Direction::right))
        {
            detail_action_ = std::clamp(detail_action_ + (input.nav == Direction::left ? -1 : 1), 0, 1);
            feedback.play(audio::Cue::focus);
            return;
        }
        if (input.nav == Direction::down)
            detail_scroll_ = std::min(2400.0f, detail_scroll_ + 80);
        if (input.nav == Direction::up)
            detail_scroll_ = std::max(0.0f, detail_scroll_ - 80);
        if (can_fav && input.is_pressed(Action::west) && focused() && focused()->kind == Kind::item)
        {
            const bool added = !model.is_vod_favorite(focused()->item);
            const bool ok = model.toggle_vod_favorite(focused()->item);
            if (ok)
                shared_.toasts.push(ui::StatusKind::info,
                                    added ? tr("Ajouté à Ma liste.") : tr("Retiré de Ma liste."));
            feedback.play(ok ? audio::Cue::select : audio::Cue::error);
            return;
        }
        if (input.is_pressed(Action::confirm) && focused() && focused()->kind == Kind::item)
        {
            if (can_fav && detail_action_ == 1)
            {
                const bool added = !model.is_vod_favorite(focused()->item);
                const bool ok = model.toggle_vod_favorite(focused()->item);
                if (ok)
                    shared_.toasts.push(ui::StatusKind::info,
                                        added ? tr("Ajouté à Ma liste.") : tr("Retiré de Ma liste."));
                feedback.play(ok ? audio::Cue::select : audio::Cue::error);
                return;
            }
            unsigned play_idx = focused()->item;
            if (vit != movie_variants_.end() && detail_variant_ >= 0 && detail_variant_ < vcount)
                play_idx = vit->second[detail_variant_];
            details_open_ = false;
            if (model.play_vod(play_idx))
                feedback.play(audio::Cue::select);
            return;
        }
        return;
    }
    if(columns()>1 && !letters_focused_)
    {
        if(toolbar_focused_)
        {
            if(input.nav==Direction::left)toolbar_focus_=std::max(0,toolbar_focus_-1);
            if(input.nav==Direction::right)toolbar_focus_=std::min(2,toolbar_focus_+1);
            if(input.nav==Direction::down)
            {
                toolbar_focused_=false;
                if(show_sidebar() && (toolbar_focus_==0 || rows_.empty()))
                    sidebar_focused_=true;
                return;
            }
            if(input.is_pressed(Action::confirm))
            {
                if(toolbar_focus_==0)model.ask_vod_query();
                else if(toolbar_focus_==1)
                {
                    open_categories();
                }
                else {filters_open_=true;filter_focus_=0;}
            }
            return;
        }
        if(sidebar_focused_ && show_sidebar())
        {
            handle_sidebar(input, feedback);
            return;
        }
        if(input.nav==Direction::up && view.vod_focus<columns())
        {toolbar_focused_=true;return;}
    }
    if (input.is_pressed(Action::r3) && view.vod_kind >= 0)
    {
        letters_focused_ = false;
        filters_open_ = true;
        filter_focus_ = 0;
        return;
    }
    if (letters_focused_)
    {
        if (input.nav == Direction::left || input.is_pressed(Action::confirm))
        {
            letters_focused_ = false;
            feedback.play(audio::Cue::focus);
        }
        else if (input.nav == Direction::up || input.nav == Direction::down)
        {
            const int step = input.nav == Direction::down ? 1 : -1;
            int letter = current_letter() + step;
            while (letter >= 0 && letter < kLetterCount && letter_starts_[letter] < 0)
                letter += step;
            if (letter >= 0 && letter < kLetterCount)
            {
                view.vod_focus = letter_starts_[letter];
                top_ = view.vod_focus / columns() * columns();
                feedback.play(audio::Cue::focus);
            }
            else if (!input.nav_repeat)
                feedback.play(audio::Cue::error);
        }
        return;
    }
    if (input.is_pressed(Action::west) && focused() && focused()->kind == Kind::item && view.vod_kind!=int(VodKind::episodes))
    {
        const bool added = !model.is_vod_favorite(focused()->item);
        const bool ok=model.toggle_vod_favorite(focused()->item);
        if (ok)
            shared_.toasts.push(ui::StatusKind::info,
                                added ? tr("Ajouté à Ma liste.") : tr("Retiré de Ma liste."));
        feedback.play(ok?audio::Cue::select:audio::Cue::error);return;
    }
    if (input.is_pressed(Action::touch) && focused() && focused()->kind == Kind::item)
    {
        open_details(focused()->item);
        return;
    }
    if (input.is_pressed(Action::touch) && view.vod_all && columns() > 1)
    {
        view.vod_all = false;
        view.vod_query.clear();
        view.vod_genre.clear();
        view.vod_year.clear();
        view.vod_category.clear();
        view.vod_focus = 0;
        sync();
        return;
    }
    if (input.is_pressed(Action::touch) && focused() && focused()->kind == Kind::category &&
        view.vod_kind != static_cast<int>(VodKind::episodes))
    {
        const auto category = focused()->category;
        if (!model.parental().enabled())
            model.announce(Level::warning, tr("Set a parent PIN in Settings first"), "", 3);
        else if (!model.set_category_rule(category, (model.category_rule(category, false) + 1) % 3))
            feedback.play(audio::Cue::error);
        sync();
        return;
    }
    if (input.is_pressed(Action::west) && focused() && focused()->kind == Kind::category &&
        view.vod_kind != static_cast<int>(VodKind::episodes))
    {
        const auto category = focused()->category;
        if (!model.hide_category(category, !model.category_hidden(category)))
            feedback.play(audio::Cue::error);
        sync();
        return;
    }
    if (input.is_pressed(Action::north) && view.vod_kind >= 0)
    {
        model.ask_vod_query();
        return;
    }
    const auto old = view.vod_focus;
    if (input.nav == Direction::up)
        view.vod_focus -= columns();
    if (input.nav == Direction::down)
        view.vod_focus += columns();
    if (input.nav == Direction::left)
    {
        if (view.vod_focus % columns() > 0)
            --view.vod_focus;
        else if (show_sidebar())
        {
            sidebar_focused_ = true;
            sync_sidebar();
            // Align focus with the currently active category when entering sidebar
            for (int i = 0; i < static_cast<int>(category_choices_.size()); ++i)
            {
                if (category_choices_[i].name == view.vod_category)
                {
                    sidebar_focus_ = i;
                    break;
                }
            }
            ensure_sidebar_visible();
            feedback.play(audio::Cue::focus);
            return;
        }
    }
    if (input.nav == Direction::right && view.vod_focus % columns() + 1 < columns())
        ++view.vod_focus;
    // L2 and R2 turn a page; held, they keep turning: after 0.4 s every
    // 0.12 s, after 1.6 s every 0.07 s, then two, four and eight pages a turn
    // (a provider's "all movies" is tens of thousands of rows).
    {
        const double now =
            std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch())
                .count();
        const int pressed = input.is_pressed(Action::jump_next)   ? 1
                            : input.is_pressed(Action::jump_prev) ? -1
                                                                  : 0;
        const int held = input.is_held(Action::jump_next)   ? 1
                         : input.is_held(Action::jump_prev) ? -1
                                                            : 0;
        int pages = 0;
        if (pressed != 0)
        {
            page_dir_ = pressed;
            page_started_ = now;
            page_due_ = 0.40;
            pages = pressed;
        }
        else if (held == 0 || held != page_dir_)
            page_dir_ = 0;
        else if (now - page_started_ >= page_due_)
        {
            const double hold = now - page_started_;
            page_due_ += hold >= 1.6 ? 0.07 : 0.12;
            pages = held * (hold >= 7.0 ? 8 : hold >= 5.0 ? 4 : hold >= 3.0 ? 2 : 1);
        }
        if (pages != 0 && !rows_.empty())
        {
            const int ps = page_size();
            const int max_page = (static_cast<int>(rows_.size()) - 1) / ps;
            const int cur_page = view.vod_focus / ps;
            const int next_page = std::clamp(cur_page + pages, 0, max_page);
            view.vod_focus = next_page * ps;
            top_ = view.vod_focus;
        }
    }
    view.vod_focus = std::clamp(view.vod_focus, 0, std::max(0, static_cast<int>(rows_.size()) - 1));
    if (old != view.vod_focus)
        feedback.play(audio::Cue::focus);
    if (view.vod_focus < top_)
        top_ = view.vod_focus / columns() * columns();
    if (view.vod_focus >= top_ + page_size())
        top_ = (view.vod_focus / columns() - (columns() == 1 ? kRows - 1 : 1)) * columns();
    if (!input.is_pressed(Action::confirm) || !focused() || !model.vod().available())
        return;
    letters_focused_ = false;
    const auto row = *focused();
    if (row.count == 0)
        return;
    if (row.kind == Kind::movies || row.kind == Kind::shows)
    {
        view.vod_genre.clear();
        view.vod_year.clear();
        view.vod_sort = 0;
        view.vod_kind =
            static_cast<int>(row.kind == Kind::movies ? VodKind::movies : VodKind::series);
        view.vod_all = true;
        model.vod().select(static_cast<VodKind>(view.vod_kind));
    }
    else if (row.kind == Kind::resume)
    {
        if (model.play_series_resume())
            feedback.play(audio::Cue::select);
        return;
    }
    else if (row.kind == Kind::category)
        view.vod_category = row.category;
    else if (row.kind == Kind::all)
        view.vod_all = true;
    else if (view.vod_kind == static_cast<int>(VodKind::series))
    {
        if (!model.vod_allowed(row.item))
            return;
        const auto show = model.vod().catalog()[row.item];
        view.vod_genre.clear();
        view.vod_year.clear();
        view.vod_sort = 0;
        view.vod_series = show.tvg_id;
        view.vod_series_name = show.name;
        view.vod_series_cover = show.tvg_logo;
        view.vod_series_group = show.group_title;
        view.vod_series_adult = show.adult;
        view.vod_kind = static_cast<int>(VodKind::episodes);
        view.vod_category.clear();
        view.vod_query.clear();
        view.vod_all = false;
        model.vod().select(VodKind::episodes, view.vod_series);
    }
    else
    {
        open_details(row.item);
        feedback.play(audio::Cue::select);
        return;
    }
    feedback.play(audio::Cue::select);
    view.vod_focus = 0;
    sync();
}
std::vector<std::string> VodScreen::image_urls() const
{
    std::vector<std::string> urls;
    const auto add = [&](const Row &row)
    {
        if (!shows_a_title(row))
            return;
        const auto item = shared_.model.vod().catalog()[row.item];
        const auto &details = shared_.model.vod().details(item.id);
        auto image = details.poster.empty() ? std::string(item.tvg_logo) : details.poster;
        if (image.empty())
            image = shared_.model.view.vod_series_cover;
        if (!image.empty() && std::find(urls.begin(), urls.end(), image) == urls.end())
            urls.push_back(std::move(image));
    };
    if (const auto *row = focused())
        add(*row);
    const int first=shared_.model.view.vod_focus/columns()*columns();
    for (int i = first; i < int(rows_.size()) && i < first + page_size(); ++i)
        add(rows_[i]);
    return urls;
}
void VodScreen::draw(ui::Canvas &canvas) const
{
    const auto &model = shared_.model;
    const auto &view = model.view;
    const auto &fonts = canvas.fonts;
    auto &draw = canvas.list;
    const auto &theme = shared_.theme;
    const auto white = theme.text;
    const auto muted = theme.text_muted;
    const auto accent = tone::accent;
    const auto panel = theme.surface;
    const auto lit = kWhite.with_alpha(0.16f);
    const bool compact_catalog =
        view.vod_kind == int(VodKind::movies) || view.vod_kind == int(VodKind::series);
    const auto *source = model.saved_source(model.selected_source_id());
    if (compact_catalog)
    {
        ui::text(draw, fonts.semibold, tr("VOTRE CATALOGUE"), kMargin, 174, 18, accent,
                 gfx::Align::left, 3);
    }
    else
    {
        const std::string heading = view.vod_kind < 0 ? tr("On demand") : view.vod_series_name;
        const auto &face = title_face(fonts, heading);
        ui::text(draw, fonts.semibold, tr("VOTRE CATALOGUE"), kMargin, 163, 17, accent,
                 gfx::Align::left, 3);
        ui::text(draw, face, face.font->fit(readable(face, heading), 46, 1180), kMargin, 219, 46,
                 white);
        if (view.vod_kind < 0)
        {
            const std::string source_name =
                source ? source->name : tr("Ajoutez une source pour retrouver votre catalogue.");
            const auto &source_face = face_for(fonts, fonts.regular, source_name);
            ui::text(draw, source_face, readable(source_face, source_name), kMargin, 259, 22,
                     muted);
        }
    }
    if (columns() > 1 && !rows_.empty() && view.vod_kind >= 0)
    {
        const int ps = page_size();
        const int cur_page = view.vod_focus / ps + 1;
        const int total_pages = (static_cast<int>(rows_.size()) + ps - 1) / ps;
        const std::string page_label =
            std::string(tr("Page")) + " " + std::to_string(cur_page) + " / " +
            std::to_string(total_pages) + "  ·  " + group_digits(rows_.size());
        ui::text(draw, fonts.semibold, page_label, 1824.0f, compact_catalog ? 174.0f : 259.0f,
                 20.0f, muted, gfx::Align::right);
    }
    if(view.vod_kind!=int(VodKind::episodes))
    {
        const float bar_y = compact_catalog ? 198.0f : 290.0f;
        const float bar_h = compact_catalog ? 60.0f : 63.0f;
        const Rect boxes[]={{96,bar_y,762,bar_h},{880,bar_y,524,bar_h},{1426,bar_y,398,bar_h}};
        const std::string labels[]={view.vod_query.empty()?tr("Rechercher un titre…"):view.vod_query,
            (view.vod_query.empty() && !view.vod_category.empty())?view.vod_category:tr("Toutes les catégories"),
            std::string(tr(kSorts[std::clamp(view.vod_sort,0,kSortCount-1)]))};
        for(int i=0;i<3;++i)
        {
            const bool focused = toolbar_focused_ && toolbar_focus_ == i;
            draw.bordered_rect(boxes[i],9,focused?tone::panel_lit:tone::panel,focused?2:1,focused?tone::accent:theme.outline);
            const auto &font=face_for(fonts,focused?fonts.semibold:fonts.regular,labels[i]);
            ui::text(draw,font,font.font->fit(readable(font,labels[i]),22,boxes[i].w-40),boxes[i].x+20,boxes[i].y+(compact_catalog?38.0f:40.0f),22,focused?white:muted);
        }
    }
    const auto poster = [&](const Row &row, Rect box, bool selected)
    {
        const auto colors = art_colors(row.text);
        draw.bordered_rect(box, 12, panel, selected ? 3.5f : 1.0f,
                           selected ? theme.focus : theme.outline);
        ImageTexture image;
        if (shows_a_title(row))
        {
            const auto item = model.vod().catalog()[row.item];
            const auto &detail = model.vod().details(item.id);
            const auto url =
                detail.poster.empty() ? item.tvg_logo : std::string_view(detail.poster);
            image =
                shared_.images.find(url.empty() ? std::string_view(view.vod_series_cover) : url);
        }
        if (image.id && image.width > 0 && image.height > 0)
        {
            const Rect inner = box.inset(3.0f);
            Rect uv{0, 0, 1, 1};
            const float ratio = float(image.width) / float(image.height);
            const float target = inner.w / inner.h;
            if (ratio > target)
            {
                uv.w = target / ratio;
                uv.x = (1.0f - uv.w) * 0.5f;
            }
            else
            {
                uv.h = ratio / target;
                uv.y = (1.0f - uv.h) * 0.5f;
            }
            draw.image(image.id, inner, uv, kWhite, 9.0f);
        }
        else
        {
            draw.rounded_rect({box.x + 8, box.y + 8, box.w - 16, box.h - 16}, 8,
                              colors.bottom.with_alpha(0.45f));
            draw.rounded_rect({box.x + 23, box.y + 26, box.w - 46, box.h - 52}, 5,
                              tone::panel_lit.with_alpha(0.8f));
            iptv::Channel named;
            named.name = row.text;
            const auto initials = monogram(named);
            const auto &font = face_for(fonts, fonts.display, initials);
            ui::text(draw, font, readable(font, initials), box.cx(), box.cy() + 16, 52, accent,
                     gfx::Align::center);
            ui::text(draw, fonts.regular,
                     shows_a_title(row) ? tr("Artwork unavailable") : tr("Collection"), box.cx(),
                     box.y + box.h - 34, 16, muted, gfx::Align::center);
        }
        if (row.kind == Kind::item &&
            (view.vod_kind == int(VodKind::movies) || view.vod_kind == int(VodKind::series)) &&
            model.is_vod_favorite(row.item))
        {
            const Rect badge{box.x + box.w - 46.0f, box.y + 10.0f, 36.0f, 36.0f};
            draw.bordered_rect(badge, 18.0f, tone::night.with_alpha(0.84f), 1.5f, tone::accent);
            ui::text(draw, fonts.semibold, "★", badge.cx(), badge.cy() + 7.5f, 20.0f, tone::accent,
                     gfx::Align::center);
        }
        if (row.kind == Kind::item && view.vod_kind == int(VodKind::movies))
        {
            const auto vit = movie_variants_.find(row.item);
            if (vit != movie_variants_.end() && vit->second.size() > 1)
            {
                const std::string vtag = "×" + std::to_string(vit->second.size());
                const Rect vbadge{box.x + 10.0f, box.y + 10.0f, 52.0f, 30.0f};
                draw.bordered_rect(vbadge, 15.0f, tone::night.with_alpha(0.86f), 1.2f,
                                   tone::accent.with_alpha(0.75f));
                ui::text(draw, fonts.semibold, vtag, vbadge.cx(), vbadge.cy() + 6.5f, 16.0f,
                         kWhite, gfx::Align::center);
            }
        }
    };
    if (view.vod_kind < 0)
    {
        ui::text(draw, fonts.regular, tr("Choose what to watch."), kMargin, 300, 25, muted);
        for (int i = 0; i < int(rows_.size()); ++i)
        {
            const auto &row = rows_[i];
            const bool selected = view.vod_focus == i;
            const Rect box{kMargin + i * 880.0f, 352, 848, 450};
            draw.bordered_rect(box, 24, selected ? lit : panel, selected ? 3 : 1,
                               selected ? theme.focus : theme.outline);
            for (int n = 2; n >= 0; --n)
                draw.bordered_rect({box.x + 518 + n * 37.0f, box.y + 65 + n * 24.0f, 142, 208}, 8,
                                   n == 0 ? tone::wine : tone::panel_lit, 1,
                                   tone::accent.with_alpha(0.6f));
            const auto &font = face_for(fonts, fonts.semibold, row.text);
            ui::text(draw, font, readable(font, row.text), box.x + 40, box.y + 116, 48, white);
            const auto count = row.count ? group_digits(*row.count) + " " +
                                               (*row.count == 1 ? tr("title") : tr("titles"))
                               : model.search_loading() ? std::string(tr("Loading…"))
                                                        : std::string("—");
            ui::text(draw, fonts.regular, count, box.x + 42, box.y + 166, 24, muted);
            ui::text(draw, fonts.semibold, tr("Browse library"), box.x + 42, box.y + 376, 25,
                     selected ? accent : muted);
        }
    }
    else if (columns() > 1)
    {
        const bool sidebar = show_sidebar();
        if (sidebar)
            draw_sidebar(canvas);
        const float clip_top = compact_catalog ? 274.0f : 366.0f;
        const float grid_top = sidebar ? 284.0f : (compact_catalog ? 290.0f : 385.0f);
        const float grid_x = sidebar ? 468.0f : kMargin;
        const float clip_x = sidebar ? 458.0f : kMargin;
        const float clip_w = sidebar ? 1378.0f : 1728.0f;
        const float col_pitch = sidebar ? 229.0f : 292.0f;
        const float row_pitch = sidebar ? 344.0f : 448.0f;
        const float poster_w = sidebar ? 210.0f : 268.0f;
        const float poster_h = sidebar ? 276.0f : 350.0f;
        const float title_dy = sidebar ? 299.0f : 383.0f;
        const float title_size = sidebar ? 18.0f : 22.0f;
        const float title_lh = sidebar ? 22.0f : 27.0f;
        draw.push_clip({clip_x, clip_top, clip_w, 981.0f - clip_top});
        const int first=std::max(0,view.vod_focus/columns())*columns();
        for(int i=first;i<int(rows_.size())&&i<first+page_size();++i)
        {
            const auto &row=rows_[i];const int slot=i-first;
            const float x=grid_x+(slot%columns())*col_pitch,y=grid_top+(slot/columns())*row_pitch;
            poster(row,{x,y,poster_w,poster_h},i==view.vod_focus&&!toolbar_focused_&&!sidebar_focused_);
            const auto &font=face_for(fonts,fonts.semibold,row.text);
            ui::paragraph(draw,font,readable(font,row.text),x,y+title_dy,title_size,poster_w,title_lh,white,2);
        }
        draw.pop_clip();
    }
    else
    {
        for (int i = top_; i < int(rows_.size()) && i < top_ + kRows; ++i)
        {
            const auto &row = rows_[i];
            const float y = 288 + (i - top_) * 85.0f;
            const bool selected = i == view.vod_focus;
            draw.bordered_rect({kMargin, y, 1110, 75}, 12, selected ? lit : panel,
                               selected ? 2 : 0, theme.focus);
            const auto &font = face_for(fonts, fonts.semibold, row.text);
            ui::text(draw, font, font.font->fit(readable(font, row.text), 25, 1040), kMargin + 24,
                     y + 46, 25, selected ? white : muted);
        }
        if (const auto *row = focused(); row && shows_a_title(*row))
            poster(*row, {1350, 300, 350, 470}, true);
    }
    if (rows_.empty())
        ui::text(draw, fonts.regular,
                 !source ? tr("Ajoutez une source pour retrouver votre catalogue.")
                 : (model.vod().busy() || model.vod().requested()) ? tr("Loading…")
                                                                   : tr("No matching titles"),
                 show_sidebar() ? 468.0f : kMargin, compact_catalog ? 320.0f : 370.0f, 30, muted);
    const auto status = model.vod().status();
    if(rows_.empty())ui::text(draw, fonts.regular, fonts.regular.font->fit(status, 19, 1050),
             show_sidebar() ? 468.0f : kMargin, 951, 19, muted);

    if (details_open_)
        draw_details(canvas);
    if (filters_open_)
        draw_filters(canvas);
    if (categories_open_)
        draw_categories(canvas);
}
void VodScreen::draw_letters(ui::Canvas &canvas) const
{
    auto &draw = canvas.list;
    const auto accent = tone::accent;
    const auto muted = shared_.theme.text_muted;
    ui::text(draw, canvas.fonts.semibold, "A–Z", kLetterX, 268, 14, muted, gfx::Align::center);
    const int selected = current_letter();
    for (int letter = 0; letter < kLetterCount; ++letter)
    {
        const float y = kLetterTop + letter * kLetterPitch;
        const bool available = letter_starts_[letter] >= 0;
        const bool active = available && letter == selected;
        if (active)
            draw.rounded_rect({kLetterX - 15, y - 10, 30, 21}, 7,
                              letters_focused_ ? accent : kWhite.with_alpha(0.16f));
        const char label[]{letter_char(letter), '\0'};
        ui::text(draw, canvas.fonts.semibold, label, kLetterX, baseline_for(y, 17), 17,
                 active && letters_focused_ ? tone::ink
                 : active                   ? accent
                                            : muted.with_alpha(available ? 0.9f : 0.25f),
                 gfx::Align::center);
    }
}
int VodScreen::hints(ui::Hint *out, int capacity) const
{
    if (sidebar_focused_ && show_sidebar())
    {
        const ui::Hint hints[] = {{ui::Button::cross, tr("Choisir")},
                                  {ui::Button::dpad, tr("Catégories")},
                                  {ui::Button::touchpad, tr("Épingler")},
                                  {ui::Button::square, tr("Masquer")},
                                  {ui::Button::triangle, tr("Search")},
                                  {ui::Button::circle, tr("Retour")}};
        const int count = std::min(capacity, static_cast<int>(std::size(hints)));
        std::copy_n(hints, count, out);
        return count;
    }
    if (letters_focused_)
    {
        const ui::Hint hints[] = {{ui::Button::dpad, tr("Choose letter")},
                                  {ui::Button::cross, tr("Back to titles")},
                                  {ui::Button::circle, tr("Back")}};
        const int count = std::min(capacity, static_cast<int>(std::size(hints)));
        std::copy_n(hints, count, out);
        return count;
    }
    ui::Hint hints[7];
    int count = 0;
    if (!focused() || focused()->count != 0)
        hints[count++] = {ui::Button::cross,
                          shared_.model.view.vod_kind == static_cast<int>(VodKind::series)
                              ? tr("Ouvrir")
                              : tr("Fiche / Lire")};
    if (shared_.model.view.vod_kind >= 0)
    {
        if (focused() && focused()->kind == Kind::item)
        {
            if (shared_.model.view.vod_kind != static_cast<int>(VodKind::episodes))
                hints[count++] = {ui::Button::square, tr("Favori")};
        }
        else if (shared_.model.view.vod_all && columns() > 1)
            hints[count++] = {ui::Button::touchpad, tr("Categories")};
        if (focused() && focused()->kind == Kind::category && columns() > 1)
        {
            hints[count++] = {ui::Button::square, tr("Show / Hide")};
            hints[count++] = {ui::Button::touchpad, tr("Normal / PIN / Kids")};
        }
        hints[count++] = {ui::Button::right_stick, tr("Filter / Sort")};
        hints[count++] = {ui::Button::triangle, tr("Search")};
    }
    hints[count++] = {ui::Button::circle, tr("Back")};
    if (count < 6)
        hints[count++] = {ui::Button::options, tr("Update")};
    const int copied = std::min(capacity, count);
    std::copy_n(hints, copied, out);
    return copied;
}
unsigned VodScreen::result_count() const
{
    return static_cast<unsigned>(std::count_if(rows_.begin(), rows_.end(), [](const Row &row)
                                               { return row.kind == Kind::item; }));
}
std::vector<std::string> VodScreen::result_titles() const
{
    std::vector<std::string> titles;
    for (const auto &row : rows_)
        if (row.kind == Kind::item)
            titles.push_back(row.text);
    return titles;
}
void VodScreen::handle_filters(const InputFrame &input)
{
    auto &view = shared_.model.view;
    if (input.is_pressed(Action::confirm) || input.is_pressed(Action::r3))
    {
        filters_open_ = false;
        return;
    }
    if (input.nav == Direction::up)
        filter_focus_ = std::max(0, filter_focus_ - 1);
    if (input.nav == Direction::down)
        filter_focus_ = std::min(2, filter_focus_ + 1);
    if (input.is_pressed(Action::west))
    {
        view.vod_genre.clear();
        view.vod_year.clear();
        view.vod_sort = 0;
        view.vod_focus = 0;
        sync();
        return;
    }
    const int direction = input.nav == Direction::right ? 1 : input.nav == Direction::left ? -1 : 0;
    if (!direction)
        return;
    if (filter_focus_ == 2)
        view.vod_sort = (view.vod_sort + direction + kSortCount) % kSortCount;
    else
    {
        std::set<std::string> facets;
        const auto &vod = shared_.model.vod();
        for (unsigned i = 0; i < vod.catalog().size(); ++i)
        {
            if (!shared_.model.vod_allowed(i))
                continue;
            const auto &details = vod.details(vod.catalog()[i].id);
            if (filter_focus_ == 0)
            {
                for (auto &genre : vod_genres(details.genre))
                    if (facets.size() < 256)
                        facets.insert(std::move(genre));
            }
            else if (!details.year.empty())
                facets.insert(details.year);
        }
        std::vector<std::string> choices{std::string()};
        choices.insert(choices.end(), facets.begin(), facets.end());
        auto &value = filter_focus_ == 0 ? view.vod_genre : view.vod_year;
        const auto found = std::find(choices.begin(), choices.end(), value);
        int at = found == choices.end() ? 0 : static_cast<int>(found - choices.begin());
        at = (at + direction + static_cast<int>(choices.size())) % static_cast<int>(choices.size());
        value = choices[at];
    }
    view.vod_focus = 0;
    sync();
}
void VodScreen::draw_filters(ui::Canvas &canvas) const
{
    auto &list = canvas.list;
    const auto &view = shared_.model.view;
    list.rounded_rect({220, 190, 1480, 650}, 24, Color::rgb(0x11121c));
    ui::text(list, canvas.fonts.semibold, tr("Filter and sort"), 280, 265, 38, kWhite);
    const int sort = std::clamp(view.vod_sort, 0, kSortCount - 1);
    const bool episodes = view.vod_kind == static_cast<int>(VodKind::episodes);
    const std::string values[] = {
        std::string(tr("Genre")) + ": " + (view.vod_genre.empty() ? tr("All") : view.vod_genre),
        std::string(tr("Year")) + ": " + (view.vod_year.empty() ? tr("All") : view.vod_year),
        std::string(tr("Sort")) + ": " +
            tr(sort == 0 && episodes ? "Episode order" : kSorts[sort])};
    for (int i = 0; i < 3; ++i)
    {
        const float y = 310 + i * 105.0f;
        list.bordered_rect({270, y, 1380, 86}, 12, kWhite.with_alpha(0.05f),
                           filter_focus_ == i ? 2 : 0, tone::accent);
        const auto &face = face_for(canvas.fonts, canvas.fonts.regular, values[i]);
        ui::text(list, face, face.font->fit(readable(face, values[i]), 28, 1280), 300, y + 54, 28,
                 kWhite);
    }
    const ui::Hint hints[] = {{ui::Button::dpad, tr("Change")},
                              {ui::Button::square, tr("Reset")},
                              {ui::Button::cross, tr("Close")}};
    ui::HintLayout layout;
    layout.size = 32.0f;
    layout.text_size = 24.0f;
    layout.item_gap = 34.0f;
    layout.cy = 702.0f;
    draw_hint_row(list, canvas.fonts, hints, 3, 280, 1360, layout);
    ui::text(list, canvas.fonts.regular,
             tr("Filters use loaded metadata. Open a title to fetch missing details."), 280, 770,
             22, shared_.theme.text_muted);
}
void VodScreen::draw_details(ui::Canvas &canvas) const
{
    const auto *row = focused();
    if (!row || row->kind != Kind::item)
        return;
    const auto &model = shared_.model;
    const auto &view = model.view;
    const auto &fonts = canvas.fonts;
    const auto item = model.vod().catalog()[row->item];
    const auto &details = model.vod().details(item.id);
    const bool can_fav = view.vod_kind == int(VodKind::movies);
    const bool is_fav = can_fav && model.is_vod_favorite(row->item);
    auto &list = canvas.list;
    list.rounded_rect({0, 0, 1920, 1080}, 0, tone::night.with_alpha(0.84f));
    list.bordered_rect({90, 120, 1740, 815}, 24, Color::rgb(0x11121c), 1.5f,
                       shared_.theme.outline);
    const auto &title = face_for(fonts, fonts.semibold, item.name);
    ui::text(list, title, title.font->fit(readable(title, item.name), 38, 1610), 140, 186, 38,
             kWhite);
    std::string summary;
    const auto add_meta = [&](const std::string &part)
    {
        if (part.empty())
            return;
        if (!summary.empty())
            summary += "   ·   ";
        summary += part;
    };
    add_meta(details.year);
    add_meta(details.genre);
    if (!details.rating.empty())
        add_meta(std::string("★ ") + details.rating + " / 10");
    if (!summary.empty())
    {
        const auto &summary_face = face_for(fonts, fonts.regular, summary);
        ui::text(list, summary_face, summary_face.font->fit(readable(summary_face, summary), 24, 1560),
                 140, 232, 24, tone::accent);
    }
    const auto urls = image_urls();
    const auto image = urls.empty() ? ImageTexture{} : shared_.images.find(urls.front());
    const Rect cover{140, 270, 320, 480};
    if (image.id && image.width > 0 && image.height > 0)
    {
        const float scale = std::min(cover.w / image.width, cover.h / image.height);
        const float w = image.width * scale, h = image.height * scale;
        list.image(image.id, {cover.cx() - w / 2, cover.cy() - h / 2, w, h}, {0, 0, 1, 1}, kWhite,
                   10.0f);
    }
    else
    {
        const auto colors = art_colors(item.name);
        list.bordered_rect(cover, 12, tone::panel, 1.0f, shared_.theme.outline);
        list.rounded_rect({cover.x + 12, cover.y + 12, cover.w - 24, cover.h - 24}, 8,
                          colors.bottom.with_alpha(0.45f));
        iptv::Channel named;
        named.name = item.name;
        const auto initials = monogram(named);
        const auto &mface = face_for(fonts, fonts.display, initials);
        ui::text(list, mface, readable(mface, initials), cover.cx(), cover.cy() + 18, 64,
                 tone::accent, gfx::Align::center);
        ui::text(list, fonts.regular, tr("Artwork unavailable"), cover.cx(), cover.y + cover.h - 36,
                 18, shared_.theme.text_muted, gfx::Align::center);
    }
    list.push_clip({510, 270, 1240, 490});
    float y = 302 - detail_scroll_;
    const std::string plot = !details.plot.empty() ? details.plot
                             : model.vod().details_loading(item.id)
                                 ? tr("Loading title details...")
                                 : tr("No synopsis supplied by the provider.");
    const auto &plot_face = face_for(fonts, fonts.regular, plot);
    y = ui::paragraph(list, plot_face, readable(plot_face, plot), 510, y, 27, 1210, 39, kWhite,
                      200) +
        35;
    if (!details.cast.empty())
    {
        const std::string cast = std::string(tr("Cast")) + ": " + details.cast;
        const auto &cast_face = face_for(fonts, fonts.regular, cast);
        ui::paragraph(list, cast_face, readable(cast_face, cast), 510, y, 24, 1210, 36,
                      shared_.theme.text_muted, 100);
    }
    list.pop_clip();
    const auto vit = movie_variants_.find(row->item);
    if (vit != movie_variants_.end() && vit->second.size() > 1)
    {
        const int vcount = static_cast<int>(vit->second.size());
        const int vidx = std::clamp(detail_variant_, 0, vcount - 1);
        const auto vch = model.vod().catalog()[vit->second[vidx]];
        const std::string vlabel = movie_variant_label(vch.name, vch.group_title);
        const Rect vbar{510, 734, 720, 48};
        list.bordered_rect(vbar, 10, kWhite.with_alpha(0.06f), 1.2f, tone::accent.with_alpha(0.55f));
        const std::string text = std::string(tr("Version")) + " :  ‹  " + vlabel + "  ›   (" +
                                 std::to_string(vidx + 1) + " / " + std::to_string(vcount) +
                                 ")   ·   L2 / R2";
        ui::text(list, fonts.semibold, fonts.semibold.font->fit(text, 20, vbar.w - 32),
                 vbar.x + 18, vbar.y + 31, 20, kWhite);
    }
    const Rect play_btn{510, 800, 230, 56};
    const bool play_active = detail_action_ == 0 || !can_fav;
    list.rounded_rect(play_btn, 10, play_active ? tone::accent : tone::panel_lit);
    if (play_active)
        list.bordered_rect(play_btn.inset(-4), 13, kClear, 2, kWhite);
    ui::text(list, fonts.semibold, tr("▶  Lire"), play_btn.cx(), play_btn.y + 36, 23,
             play_active ? tone::ink : kWhite, gfx::Align::center);
    if (can_fav)
    {
        const Rect fav_btn{play_btn.x + play_btn.w + 20, 800, 280, 56};
        const bool fav_active = detail_action_ == 1;
        list.rounded_rect(fav_btn, 10, fav_active ? tone::accent : tone::panel_lit);
        if (fav_active)
            list.bordered_rect(fav_btn.inset(-4), 13, kClear, 2, kWhite);
        ui::text(list, fonts.semibold, is_fav ? tr("✓  Dans ma liste") : tr("+  Ma liste"),
                 fav_btn.cx(), fav_btn.y + 36, 22, fav_active ? tone::ink : kWhite,
                 gfx::Align::center);
    }
    const ui::Hint hints[] = {{ui::Button::dpad, tr("Défiler")},
                              {ui::Button::circle, tr("Retour")}};
    ui::HintLayout layout;
    layout.size = 30.0f;
    layout.text_size = 21.0f;
    layout.item_gap = 28.0f;
    layout.cy = 828.0f;
    draw_hint_row(list, fonts, hints, 2, 1380, 410, layout);
    ui::text(list, fonts.regular,
             fonts.regular.font->fit(model.vod().status(), 20, 1570), 140, 905, 20,
             shared_.theme.text_muted);
}
void VodScreen::handle_sidebar(const InputFrame &input, ui::Feedback &feedback)
{
    constexpr int kSidebarVisible = 11;
    auto &model = shared_.model;
    auto &view = model.view;
    sync_sidebar();
    const int n = static_cast<int>(category_choices_.size());
    if (input.nav == Direction::right)
    {
        if (sidebar_focus_ >= 0 && sidebar_focus_ < n)
        {
            const auto &chosen = category_choices_[sidebar_focus_];
            if (view.vod_category != chosen.name)
            {
                if (!chosen.name.empty() && chosen.hidden)
                    model.hide_category(chosen.name, false);
                view.vod_category = chosen.name;
                view.vod_all = true;
                view.vod_focus = 0;
                top_ = 0;
                sync();
            }
        }
        if (!rows_.empty())
            sidebar_focused_ = false;
        feedback.play(audio::Cue::focus);
        return;
    }
    if (input.is_pressed(Action::north))
    {
        model.ask_vod_query();
        return;
    }
    if (input.is_pressed(Action::r3))
    {
        open_categories();
        return;
    }
    if (input.is_pressed(Action::touch) && sidebar_focus_ > 0 && sidebar_focus_ < n)
    {
        const auto name = category_choices_[sidebar_focus_].name;
        const bool next = !model.category_pinned(name);
        if (model.pin_category(name, next))
        {
            sidebar_revision_ = ~0u;
            sync_sidebar();
            for (int i = 0; i < static_cast<int>(category_choices_.size()); ++i)
            {
                if (category_choices_[i].name == name)
                {
                    sidebar_focus_ = i;
                    break;
                }
            }
            ensure_sidebar_visible();
            feedback.play(audio::Cue::select);
        }
        else
            feedback.play(audio::Cue::error);
        return;
    }
    if (input.is_pressed(Action::west) && sidebar_focus_ > 0 && sidebar_focus_ < n)
    {
        const auto name = category_choices_[sidebar_focus_].name;
        const bool next = !model.category_hidden(name);
        if (model.hide_category(name, next))
        {
            if (next && view.vod_category == name)
                view.vod_category.clear();
            sidebar_revision_ = ~0u;
            sync_sidebar();
            sync();
            feedback.play(audio::Cue::select);
        }
        else
            feedback.play(audio::Cue::error);
        return;
    }
    const int old = sidebar_focus_;
    if (input.nav == Direction::up || input.nav == Direction::down)
    {
        const int dir = (input.nav == Direction::down) ? 1 : -1;
        if (!input.nav_repeat || dir != sidebar_hold_dir_)
        {
            sidebar_hold_dir_ = dir;
            sidebar_hold_start_ = shared_.clock;
        }
        const float held = input.nav_repeat ? std::max(0.0f, shared_.clock - sidebar_hold_start_) : 0.0f;
        const int step = held >= 2.5f ? 8 : held >= 1.5f ? 4 : held >= 0.6f ? 2 : 1;
        if (dir < 0 && old == 0 && !input.nav_repeat)
        {
            sidebar_focused_ = false;
            toolbar_focused_ = true;
            toolbar_focus_ = 0;
            feedback.play(audio::Cue::focus);
            return;
        }
        sidebar_focus_ = std::clamp(sidebar_focus_ + dir * step, 0, std::max(0, n - 1));
    }
    if (input.is_pressed(Action::jump_prev))
        sidebar_focus_ -= kSidebarVisible;
    if (input.is_pressed(Action::jump_next))
        sidebar_focus_ += kSidebarVisible;
    ensure_sidebar_visible();
    if (old != sidebar_focus_)
        feedback.play(audio::Cue::focus);
    if (input.is_pressed(Action::confirm) && sidebar_focus_ >= 0 && sidebar_focus_ < n)
    {
        const auto &chosen = category_choices_[sidebar_focus_];
        if (!chosen.name.empty() && chosen.hidden)
            model.hide_category(chosen.name, false);
        view.vod_category = chosen.name;
        view.vod_all = true;
        view.vod_focus = 0;
        top_ = 0;
        sync();
        feedback.play(audio::Cue::select);
    }
}
void VodScreen::draw_sidebar(ui::Canvas &canvas) const
{
    constexpr int kSidebarVisible = 11;
    auto &draw = canvas.list;
    const auto &fonts = canvas.fonts;
    const auto &theme = shared_.theme;
    const auto &view = shared_.model.view;

    const Rect cat_panel{kMargin, 274.0f, 348.0f, 700.0f};
    draw.bordered_rect(cat_panel, 18.0f, Color::rgb(0x0b121c, 0.88f),
                       sidebar_focused_ ? 2.0f : 1.0f,
                       sidebar_focused_ ? tone::accent : theme.outline.with_alpha(0.6f));
    ui::text(draw, fonts.semibold, tr("Catégories"), cat_panel.x + 18.0f, cat_panel.y + 33.0f,
             18.0f, sidebar_focused_ ? tone::accent : theme.text_muted);

    const int n = static_cast<int>(category_choices_.size());
    const int first = std::clamp(sidebar_top_, 0, std::max(0, n - kSidebarVisible));
    const float list_top = cat_panel.y + 50.0f;
    const float row_h = 50.0f;
    const float row_pitch = 58.0f;

    draw.push_clip({cat_panel.x + 6.0f, list_top - 4.0f, cat_panel.w - 12.0f,
                    cat_panel.h - 56.0f});
    for (int i = first; i < n && i < first + kSidebarVisible; ++i)
    {
        const auto &c = category_choices_[i];
        const int slot = i - first;
        const Rect row{cat_panel.x + 10.0f, list_top + slot * row_pitch, cat_panel.w - 24.0f,
                       row_h};
        const bool selected = (c.name == view.vod_category);
        const bool focused = sidebar_focused_ && (i == sidebar_focus_);
        if (focused)
            draw.bordered_rect(row, 11.0f, tone::accent.with_alpha(0.22f), 2.0f, tone::accent);
        else if (selected)
            draw.bordered_rect(row, 11.0f, tone::accent.with_alpha(0.12f), 1.0f,
                               tone::accent.with_alpha(0.50f));
        else if (c.pinned)
            draw.rounded_rect(row, 11.0f, kWhite.with_alpha(0.04f));

        const std::string count_str = group_digits(c.count);
        const float count_w = std::max(38.0f, fonts.semibold.measure(count_str, 14.0f) + 16.0f);
        const Rect badge{row.x + row.w - count_w - 8.0f, row.y + 12.0f, count_w, 26.0f};
        draw.rounded_rect(badge, 13.0f,
                          selected || focused ? tone::accent.with_alpha(0.22f)
                                              : tone::night.with_alpha(0.65f));
        ui::text(draw, fonts.semibold, count_str, badge.cx(), badge.y + 18.0f, 14.0f,
                 selected || focused ? tone::accent : theme.text_muted, gfx::Align::center);

        std::string label =
            c.name.empty() ? std::string(tr("Toutes")) : (c.pinned ? "★  " + c.name : c.name);
        const auto &face =
            face_for(fonts, selected || focused || c.pinned ? fonts.semibold : fonts.regular, label);
        const float max_w = row.w - count_w - 30.0f;
        ui::text(draw, face, face.font->fit(readable(face, label), 17.0f, max_w), row.x + 12.0f,
                 row.y + 31.0f, 17.0f,
                 focused ? kWhite : (selected || c.pinned ? tone::accent : theme.text));
    }
    draw.pop_clip();

    // Subtle scroll thumb when there are more categories than visible slots
    if (n > kSidebarVisible)
    {
        const float track_y = list_top;
        const float track_h = kSidebarVisible * row_pitch - 8.0f;
        const float thumb_h =
            std::max(36.0f, track_h * static_cast<float>(kSidebarVisible) / static_cast<float>(n));
        const float progress =
            static_cast<float>(first) / static_cast<float>(std::max(1, n - kSidebarVisible));
        const float thumb_y = track_y + progress * (track_h - thumb_h);
        draw.rounded_rect({cat_panel.x + cat_panel.w - 8.0f, track_y, 3.0f, track_h}, 1.5f,
                          kWhite.with_alpha(0.08f));
        draw.rounded_rect({cat_panel.x + cat_panel.w - 8.0f, thumb_y, 3.0f, thumb_h}, 1.5f,
                          sidebar_focused_ ? tone::accent : kWhite.with_alpha(0.28f));
    }
}
void VodScreen::rebuild_category_choices()
{
    const auto &model = shared_.model;
    const auto &catalog = model.vod().catalog();
    std::unordered_map<std::string, unsigned> counts;
    unsigned total = 0;
    for (unsigned i = 0; i < catalog.size(); ++i)
    {
        if (!model.vod_allowed(i))
            continue;
        const auto item = catalog[i];
        const bool hidden = model.category_hidden(item.group_title);
        if (!hidden)
            ++total;
        if (hidden && !categories_show_hidden_)
            continue;
        const auto name = std::string(category_trim(item.group_title));
        if (!name.empty())
            ++counts[name];
    }
    category_choices_.clear();
    category_choices_.push_back({std::string(), total, false, false});
    std::vector<CategoryChoice> pinned, normal;
    for (const auto &[name, count] : counts)
    {
        CategoryChoice c{name, count, model.category_pinned(name), model.category_hidden(name)};
        if (c.pinned)
            pinned.push_back(std::move(c));
        else
            normal.push_back(std::move(c));
    }
    const auto by_name = [](const CategoryChoice &a, const CategoryChoice &b) { return a.name < b.name; };
    std::sort(pinned.begin(), pinned.end(), by_name);
    std::sort(normal.begin(), normal.end(), by_name);
    category_choices_.insert(category_choices_.end(), std::make_move_iterator(pinned.begin()),
                             std::make_move_iterator(pinned.end()));
    category_choices_.insert(category_choices_.end(), std::make_move_iterator(normal.begin()),
                             std::make_move_iterator(normal.end()));
    category_focus_ =
        std::clamp(category_focus_, 0, std::max(0, static_cast<int>(category_choices_.size()) - 1));
    constexpr int kVisible = 8;
    if (category_focus_ < category_top_)
        category_top_ = category_focus_;
    if (category_focus_ >= category_top_ + kVisible)
        category_top_ = category_focus_ - kVisible + 1;
}
void VodScreen::open_categories()
{
    categories_open_ = true;
    rebuild_category_choices();
    const auto &current = shared_.model.view.vod_category;
    category_focus_ = 0;
    for (int i = 0; i < static_cast<int>(category_choices_.size()); ++i)
    {
        if (category_choices_[i].name == current)
        {
            category_focus_ = i;
            break;
        }
    }
    category_top_ = std::max(0, category_focus_ - 3);
}
void VodScreen::apply_category_language_filter(int lang_index, ui::Feedback &feedback)
{
    auto &model = shared_.model;
    auto &view = model.view;
    const auto &catalog = model.vod().catalog();
    const int idx = std::clamp(lang_index, 0, kCatLangCount - 1);
    const std::string_view target = kCatLangChoices[idx].code;
    std::unordered_map<std::string, bool> seen;
    unsigned kept = 0, hidden = 0;
    for (unsigned i = 0; i < catalog.size(); ++i)
    {
        if (!model.vod_allowed(i))
            continue;
        const auto name = std::string(category_trim(catalog[i].group_title));
        if (name.empty() || !seen.emplace(name, true).second)
            continue;
        if (target.empty())
        {
            model.hide_category(name, false);
            ++kept;
            continue;
        }
        const std::string prefix = category_lang_prefix(name);
        const bool keep = category_matches_lang(prefix, target);
        model.hide_category(name, !keep);
        if (keep)
            ++kept;
        else
        {
            if (view.vod_category == name)
                view.vod_category.clear();
            ++hidden;
        }
    }
    categories_show_hidden_ = false;
    rebuild_category_choices();
    sync();
    if (target.empty())
        shared_.toasts.push(ui::StatusKind::info, tr("Toutes les catégories affichées."));
    else
        shared_.toasts.push(ui::StatusKind::info,
                            std::string(kCatLangChoices[idx].label) + " : " +
                                std::to_string(kept) + " / " + std::to_string(kept + hidden));
    feedback.play(audio::Cue::select);
}
void VodScreen::handle_categories(const InputFrame &input, ui::Feedback &feedback)
{
    constexpr int kVisible = 8;
    auto &model = shared_.model;
    auto &view = model.view;
    if (cat_lang_open_)
    {
        const int old = cat_lang_focus_;
        if (input.nav == Direction::up)
            --cat_lang_focus_;
        if (input.nav == Direction::down)
            ++cat_lang_focus_;
        cat_lang_focus_ = std::clamp(cat_lang_focus_, 0, kCatLangCount - 1);
        if (old != cat_lang_focus_)
            feedback.play(audio::Cue::focus);
        if (input.is_pressed(Action::r3))
        {
            cat_lang_open_ = false;
            return;
        }
        if (input.is_pressed(Action::confirm))
        {
            cat_lang_open_ = false;
            apply_category_language_filter(cat_lang_focus_, feedback);
        }
        return;
    }
    if (input.is_pressed(Action::r3))
    {
        cat_lang_open_ = true;
        feedback.play(audio::Cue::focus);
        return;
    }
    if (category_choices_.empty())
        rebuild_category_choices();
    const int n = static_cast<int>(category_choices_.size());
    if (input.is_pressed(Action::north))
    {
        categories_show_hidden_ = !categories_show_hidden_;
        rebuild_category_choices();
        feedback.play(audio::Cue::select);
        return;
    }
    if (input.is_pressed(Action::touch) && category_focus_ > 0 && category_focus_ < n)
    {
        const auto name = category_choices_[category_focus_].name;
        const bool next = !model.category_pinned(name);
        if (model.pin_category(name, next))
        {
            rebuild_category_choices();
            for (int i = 0; i < static_cast<int>(category_choices_.size()); ++i)
                if (category_choices_[i].name == name)
                {
                    category_focus_ = i;
                    break;
                }
            if (category_focus_ < category_top_)
                category_top_ = category_focus_;
            if (category_focus_ >= category_top_ + kVisible)
                category_top_ = category_focus_ - kVisible + 1;
            feedback.play(audio::Cue::select);
        }
        else
            feedback.play(audio::Cue::error);
        return;
    }
    if (input.is_pressed(Action::west) && category_focus_ > 0 && category_focus_ < n)
    {
        const auto name = category_choices_[category_focus_].name;
        const bool next = !model.category_hidden(name);
        if (model.hide_category(name, next))
        {
            if (next && view.vod_category == name)
                view.vod_category.clear();
            rebuild_category_choices();
            sync();
            feedback.play(audio::Cue::select);
        }
        else
            feedback.play(audio::Cue::error);
        return;
    }
    const int old = category_focus_;
    if (input.nav == Direction::up)
        --category_focus_;
    if (input.nav == Direction::down)
        ++category_focus_;
    if (input.is_pressed(Action::jump_prev))
        category_focus_ -= kVisible;
    if (input.is_pressed(Action::jump_next))
        category_focus_ += kVisible;
    category_focus_ = std::clamp(category_focus_, 0, std::max(0, n - 1));
    if (category_focus_ < category_top_)
        category_top_ = category_focus_;
    if (category_focus_ >= category_top_ + kVisible)
        category_top_ = category_focus_ - kVisible + 1;
    if (old != category_focus_)
        feedback.play(audio::Cue::focus);
    if (input.is_pressed(Action::confirm) && category_focus_ >= 0 && category_focus_ < n)
    {
        const auto &chosen = category_choices_[category_focus_];
        if (!chosen.name.empty() && chosen.hidden)
            model.hide_category(chosen.name, false);
        view.vod_category = chosen.name;
        view.vod_all = true;
        view.vod_focus = 0;
        top_ = 0;
        categories_open_ = false;
        toolbar_focused_ = false;
        sidebar_focus_ = category_focus_;
        ensure_sidebar_visible();
        sync();
        feedback.play(audio::Cue::select);
    }
}
void VodScreen::draw_categories(ui::Canvas &canvas) const
{
    constexpr int kVisible = 8;
    auto &list = canvas.list;
    const auto &fonts = canvas.fonts;
    const auto &theme = shared_.theme;
    const auto &view = shared_.model.view;
    list.rounded_rect({0, 0, 1920, 1080}, 0, tone::night.with_alpha(0.78f));
    list.bordered_rect({240, 110, 1440, 860}, 24, Color::rgb(0x11121c), 1.5f, theme.outline);
    ui::text(list, fonts.semibold, tr("Catégories"), 290, 175, 38, kWhite);
    const std::string sub =
        categories_show_hidden_
            ? std::string(tr("Catégories masquées affichées"))
            : std::string(tr("Choisissez une catégorie, épinglez vos favorites ou masquez celles inutiles."));
    ui::text(list, fonts.regular, sub, 290, 214, 20, theme.text_muted);
    const int n = static_cast<int>(category_choices_.size());
    for (int i = category_top_; i < n && i < category_top_ + kVisible; ++i)
    {
        const auto &c = category_choices_[i];
        const float y = 246.0f + (i - category_top_) * 76.0f;
        const bool focused = (i == category_focus_);
        const bool active = (c.name == view.vod_category);
        const Rect row{280, y, 1360, 66};
        list.bordered_rect(row, 12,
                           focused ? tone::accent.with_alpha(0.18f) : kWhite.with_alpha(0.04f),
                           focused ? 2.5f : 1.0f,
                           focused ? tone::accent : (c.pinned ? tone::accent.with_alpha(0.45f) : theme.outline.with_alpha(0.4f)));
        std::string label = c.name.empty() ? std::string(tr("Toutes les catégories")) : c.name;
        if (active)
            label = "✓  " + label;
        const auto &face = face_for(fonts, active || focused ? fonts.semibold : fonts.regular, label);
        ui::text(list, face, face.font->fit(readable(face, label), 24, 980), 308, y + 42, 24,
                 c.hidden ? theme.text_muted : (active ? tone::accent : kWhite));
        std::string right = group_digits(c.count);
        if (c.pinned)
            right = std::string(tr("Épinglée")) + "  ·  " + right;
        else if (c.hidden)
            right = std::string(tr("Masquée")) + "  ·  " + right;
        ui::text(list, fonts.semibold, right, 1612, y + 42, 20,
                 c.pinned ? tone::accent : theme.text_muted, gfx::Align::right);
    }
    const ui::Hint hints[] = {{ui::Button::cross, tr("Choisir")},
                              {ui::Button::right_stick, tr("Langue")},
                              {ui::Button::touchpad, tr("Épingler")},
                              {ui::Button::square, tr("Masquer / Réafficher")},
                              {ui::Button::triangle, categories_show_hidden_ ? tr("Masquer les cachées") : tr("Voir masquées")},
                              {ui::Button::circle, tr("Fermer")}};
    ui::HintLayout layout;
    layout.size = 26.0f;
    layout.text_size = 18.0f;
    layout.item_gap = 20.0f;
    layout.cy = 914.0f;
    draw_hint_row(list, fonts, hints, 6, 290, 1340, layout);
    if (cat_lang_open_)
    {
        list.rounded_rect({0, 0, 1920, 1080}, 0, tone::night.with_alpha(0.62f));
        list.bordered_rect({620, 120, 680, 840}, 22, Color::rgb(0x11121c), 2.0f, tone::accent);
        ui::text(list, fonts.semibold, tr("Filtrer par langue"), 668, 184, 34, kWhite);
        ui::text(list, fonts.regular, tr("Masque automatiquement les catégories d’autres langues."),
                 668, 220, 18, theme.text_muted);
        for (int i = 0; i < kCatLangCount; ++i)
        {
            const float ry = 250.0f + i * 54.0f;
            const bool sel = (i == cat_lang_focus_);
            list.bordered_rect({660, ry, 600, 46}, 10,
                               sel ? tone::accent.with_alpha(0.22f) : kWhite.with_alpha(0.04f),
                               sel ? 2.0f : 1.0f, sel ? tone::accent : theme.outline.with_alpha(0.35f));
            const std::string lbl = i == 0 ? std::string(tr("Toutes les catégories"))
                                           : std::string(kCatLangChoices[i].label) + "  (" +
                                                 kCatLangChoices[i].code + ")";
            const auto &lface = face_for(fonts, sel ? fonts.semibold : fonts.regular, lbl);
            ui::text(list, lface, readable(lface, lbl), 684, ry + 31, 21,
                     sel ? tone::accent : kWhite);
        }
    }
}
} // namespace ptv
