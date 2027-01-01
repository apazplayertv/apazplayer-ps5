// ApazPlayer - Native catalogue and source pages matching the desktop application.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "tv/browse_hubs.hpp"
#include "tv/draw.hpp"
#include "tv/guide.hpp"
#include "tv/i18n.hpp"
#include "tv/platform.hpp"
#include "iptv_ime.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <string_view>
#include <unordered_map>
namespace ptv
{
namespace
{
void text(gfx::DrawList &draw, const ui::Fonts &fonts, const std::string &value, float x, float y,
          float size, float width, Color color, bool bold = false)
{
    const auto &face = face_for(fonts, bold ? fonts.semibold : fonts.regular, value);
    ui::text(draw, face, face.font->fit(readable(face, value), size, width), x, y, size, color);
}

std::string to_lower_ascii(std::string_view input)
{
    std::string out;
    out.reserve(input.size());
    for (unsigned char c : input)
        out.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a')
                                           : static_cast<char>(c));
    return out;
}

bool is_quality_or_tag_token(std::string_view tok)
{
    static constexpr std::string_view kTags[] = {
        "8k",     "4k",     "uhd",    "fhd",    "fullhd", "hd",     "sd",     "hevc",
        "h265",   "h.265",  "x265",   "raw",    "vip",    "bak",    "backup", "alt",
        "low",    "lq",     "hq",     "50fps",  "60fps",  "2160p",  "1080p",  "720p",
        "multi",  "sub",    "plus",   "ultra",  "hdr",    "dolby",  "stereo", "aac"};
    for (const auto tag : kTags)
        if (tok == tag)
            return true;
    return false;
}

int channel_quality_score(std::string_view name, bool is_favorite)
{
    const std::string low = to_lower_ascii(name);
    int score = is_favorite ? 1000 : 0;
    const auto has = [&](std::string_view needle)
    { return low.find(needle) != std::string::npos; };
    if (has("8k"))
        score += 60;
    else if (has("4k") || has("uhd") || has("2160p"))
        score += 50;
    else if (has("fhd") || has("1080p") || has("fullhd"))
        score += 40;
    else if (has("hd") || has("720p"))
        score += 30;
    else if (has("sd") || has("lq"))
        score += 10;
    else
        score += 20;
    if (has("hevc") || has("h265") || has("h.265") || has("x265"))
        score += 5;
    if (has("raw") || has("vip") || has("50fps") || has("60fps"))
        score += 3;
    if (has("backup") || has("bak") || has("low"))
        score -= 15;
    return score;
}

const char *channel_quality_badge(std::string_view name)
{
    const std::string low = to_lower_ascii(name);
    const auto has = [&](std::string_view needle)
    { return low.find(needle) != std::string::npos; };
    if (has("8k"))
        return "8K";
    if (has("4k") || has("uhd") || has("2160p"))
        return "4K";
    if (has("fhd") || has("1080p") || has("fullhd"))
        return "FHD";
    if (has("hd") || has("720p"))
        return "HD";
    if (has("sd") || has("lq"))
        return "SD";
    return nullptr;
}

bool is_high_quality_badge(const char *badge)
{
    if (!badge)
        return false;
    return std::string_view(badge) == "4K" || std::string_view(badge) == "8K" ||
           std::string_view(badge) == "FHD";
}

unsigned count_recent_live(const Model &model)
{
    unsigned count = 0;
    for (unsigned i = 0; i < model.channel_count(); ++i)
    {
        const auto ch = model.channel(i);
        if (ch.media_kind == iptv::MediaKind::live && model.is_recent(ch))
            ++count;
    }
    return count;
}

// Normalizes a channel name for smart duplicate grouping while keeping distinct channels apart.
std::string dedup_channel_key(std::string_view raw)
{
    std::string low = to_lower_ascii(raw);
    // Strip leading country/region prefix separated by |, :, or ] (e.g. "FR| TF1", "[FR] TF1").
    const std::size_t sep = low.find_first_of("|:]");
    if (sep != std::string::npos && sep <= 6 && sep + 1 < low.size())
        low = low.substr(sep + 1);

    // Tokenize on spaces and common ASCII separators, dropping quality/technical tags.
    std::vector<std::string> tokens;
    std::string cur;
    const auto flush = [&]()
    {
        if (!cur.empty())
        {
            if (!is_quality_or_tag_token(cur))
                tokens.push_back(cur);
            cur.clear();
        }
    };
    for (unsigned char c : low)
    {
        if (c <= ' ' || c == '|' || c == '-' || c == '_' || c == '/' || c == ':' || c == '(' ||
            c == ')' || c == '[' || c == ']' || c == '.')
            flush();
        else
            cur.push_back(static_cast<char>(c));
    }
    flush();

    std::string key;
    for (const auto &tok : tokens)
    {
        if (!key.empty())
            key.push_back(' ');
        key += tok;
    }
    if (key.empty())
        return to_lower_ascii(raw);
    return key;
}

bool category_matches_language(std::string_view cat, std::string_view lang)
{
    const std::string low = to_lower_ascii(cat);
    const auto match_prefix = [&](std::string_view p)
    {
        if (low.size() < p.size())
            return false;
        if (low.compare(0, p.size(), p) != 0)
            return false;
        if (low.size() == p.size())
            return true;
        const unsigned char next = static_cast<unsigned char>(low[p.size()]);
        return next <= ' ' || next == '|' || next == ':' || next == '-' || next == '/' ||
               next == '_' || next == ']';
    };
    if (lang == "fr")
        return match_prefix("fr") || low.find("france") != std::string::npos;
    if (lang == "es")
        return match_prefix("es") || match_prefix("esp") || low.find("spain") != std::string::npos ||
               low.find("espa") != std::string::npos;
    if (lang == "pt")
        return match_prefix("pt") || match_prefix("br") || low.find("portug") != std::string::npos ||
               low.find("brasil") != std::string::npos;
    if (lang == "ar")
        return match_prefix("ar") || low.find("arab") != std::string::npos ||
               low.find("maghreb") != std::string::npos;
    if (lang == "ja")
        return match_prefix("jp") || match_prefix("ja") || low.find("japan") != std::string::npos;
    if (lang == "zh")
        return match_prefix("cn") || match_prefix("zh") || match_prefix("hk") ||
               match_prefix("tw") || low.find("china") != std::string::npos ||
               low.find("chinese") != std::string::npos;
    if (lang == "ru")
        return match_prefix("ru") || match_prefix("rus") || low.find("russia") != std::string::npos;
    if (lang == "de")
        return match_prefix("de") || low.find("germany") != std::string::npos;
    if (lang == "it")
        return match_prefix("it") || low.find("italy") != std::string::npos;
    if (lang == "nl")
        return match_prefix("nl") || low.find("nether") != std::string::npos;
    return match_prefix("uk") || match_prefix("us") || match_prefix("en") ||
           low.find("english") != std::string::npos;
}

std::vector<Facet> ordered_live_categories(const Model &model)
{
    const auto raw = model.provider_categories();
    std::vector<Facet> out(raw.begin(), raw.end());
    std::stable_sort(out.begin(), out.end(),
                     [&](const Facet &a, const Facet &b)
                     { return model.category_pinned(a.value) && !model.category_pinned(b.value); });
    return out;
}
} // namespace

LiveHub::~LiveHub()
{
    if (prompt_)
        iptv_ime_cancel();
}

void LiveHub::sync_category_focus()
{
    const auto cats = ordered_live_categories(shared_.model);
    if (filter_ == 1)
    {
        category_focus_ = 0;
        return;
    }
    if (filter_ == 2)
    {
        category_focus_ = 1;
        return;
    }
    const std::string active = shared_.model.provider_category();
    if (active.empty())
    {
        category_focus_ = 2;
        return;
    }
    for (int i = 0; i < static_cast<int>(cats.size()); ++i)
    {
        if (cats[static_cast<std::size_t>(i)].value == active)
        {
            category_focus_ = i + 3;
            return;
        }
    }
    category_focus_ = 2;
}

void LiveHub::apply_category(int index)
{
    auto &model = shared_.model;
    const auto cats = ordered_live_categories(model);
    const int count = static_cast<int>(cats.size()) + 3;
    category_focus_ = std::clamp(index, 0, std::max(0, count - 1));
    if (category_focus_ == 0)
    {
        filter_ = 1;
        model.set_provider_category("");
    }
    else if (category_focus_ == 1)
    {
        filter_ = 2;
        model.set_provider_category("");
    }
    else if (category_focus_ == 2)
    {
        filter_ = 0;
        model.set_provider_category("");
    }
    else
    {
        filter_ = 0;
        model.set_provider_category(cats[static_cast<std::size_t>(category_focus_ - 3)].value);
    }
    revision_ = ~0u;
    focus_ = 0;
    update();
}

void LiveHub::enter()
{
    auto &model = shared_.model;
    model.set_group(Group::all);
    // On large catalogues (e.g. > 80 channels), auto-pick a category matching the UI language
    // on first visit so the user doesn't face a raw wall of 20,000 channels.
    if (!auto_selected_ && filter_ == 0 && model.provider_category().empty() &&
        model.query().empty() && model.channel_count() > 80)
    {
        auto_selected_ = true;
        const auto cats = model.provider_categories();
        const std::string_view lang = interface_language();
        for (const auto &cat : cats)
        {
            if (cat.count > 0 && category_matches_language(cat.value, lang))
            {
                model.set_provider_category(cat.value);
                break;
            }
        }
    }
    sync_category_focus();
    update();
    if (!model.view.focused_channel.empty())
    {
        for (unsigned i = 0; i < rows_.size(); ++i)
        {
            if (model.channel(rows_[i].index).id == model.view.focused_channel)
            {
                focus_ = static_cast<int>(i);
                zone_ = Zone::channels;
                break;
            }
        }
    }
}

void LiveHub::update()
{
    auto &model = shared_.model;
    if (revision_ == model.revision())
        return;
    const auto previous = selected_id();
    revision_ = model.revision();
    rows_.clear();
    hidden_duplicates_ = 0;

    std::vector<unsigned> raw;
    raw.reserve(model.visible_count());
    for (unsigned i = 0; i < model.visible_count(); ++i)
    {
        const auto at = model.visible(i);
        const auto item = model.channel(at);
        if (item.media_kind != iptv::MediaKind::live)
            continue;
        if (filter_ == 1 && !model.is_favorite(item))
            continue;
        if (filter_ == 2 && !model.is_recent(item))
            continue;
        raw.push_back(at);
    }

    if (dedup_ && filter_ == 0)
    {
        std::unordered_map<std::string, std::size_t> seen;
        seen.reserve(raw.size());
        std::vector<int> best_scores;
        best_scores.reserve(raw.size());
        for (const unsigned idx : raw)
        {
            const auto ch = model.channel(idx);
            const std::string key = dedup_channel_key(ch.name);
            const int score = channel_quality_score(ch.name, model.is_favorite(ch));
            const auto [it, inserted] = seen.emplace(key, rows_.size());
            if (inserted)
            {
                rows_.push_back({idx, 1});
                best_scores.push_back(score);
            }
            else
            {
                const std::size_t slot = it->second;
                rows_[slot].variants++;
                hidden_duplicates_++;
                if (score > best_scores[slot])
                {
                    rows_[slot].index = idx;
                    best_scores[slot] = score;
                }
            }
        }
    }
    else
    {
        rows_.reserve(raw.size());
        for (const unsigned idx : raw)
            rows_.push_back({idx, 1});
    }

    if (sort_ == 1)
        std::stable_sort(rows_.begin(), rows_.end(),
                         [&](const Row &a, const Row &b)
                         { return sort_key(model.channel(a.index)) < sort_key(model.channel(b.index)); });
    if (sort_ == 2)
        std::stable_sort(rows_.begin(), rows_.end(),
                         [&](const Row &a, const Row &b)
                         { return model.is_favorite(model.channel(a.index)) > model.is_favorite(model.channel(b.index)); });

    if (!previous.empty())
    {
        for (unsigned i = 0; i < rows_.size(); ++i)
        {
            if (model.channel(rows_[i].index).id == previous)
            {
                focus_ = static_cast<int>(i);
                break;
            }
        }
    }
    focus_ = std::clamp(focus_, 0, std::max(0, static_cast<int>(rows_.size()) - 1));
    sync_category_focus();
}

std::string LiveHub::selected_id() const
{
    return zone_ == Zone::channels && focus_ >= 0 && focus_ < static_cast<int>(rows_.size())
               ? std::string(shared_.model.channel(rows_[static_cast<std::size_t>(focus_)].index).id)
               : std::string();
}

void LiveHub::searched(const char *value, void *self)
{
    auto &hub = *static_cast<LiveHub *>(self);
    hub.prompt_ = false;
    if (value)
    {
        if (*value != '\0')
        {
            hub.filter_ = 0;
            hub.category_focus_ = 2;
            hub.shared_.model.set_provider_category("");
        }
        hub.shared_.model.set_query(value);
        hub.focus_ = 0;
        hub.revision_ = ~0u;
        hub.update();
        if (!hub.rows_.empty())
            hub.zone_ = Zone::channels;
    }
}

void LiveHub::handle(const InputFrame &input, ui::Feedback &feedback)
{
    update();
    auto &model = shared_.model;
    if (input.is_pressed(Action::north))
    {
        if (!iptv_ime_busy())
        {
            prompt_ = true;
            iptv_ime_request_prompt(model.query().c_str(), tr("Rechercher une chaîne"),
                                    tr("Nom de la chaîne"), IPTV_IME_BUFFER_CHARACTERS,
                                    &LiveHub::searched, this);
        }
        return;
    }

    if (zone_ == Zone::toolbar)
    {
        if (input.nav == Direction::left)
            tool_ = std::max(0, tool_ - 1);
        else if (input.nav == Direction::right)
            tool_ = std::min(2, tool_ + 1);
        else if (input.nav == Direction::down)
        {
            if (tool_ == 0 && model.query().empty() && !model.provider_categories().empty())
                zone_ = Zone::categories;
            else if (!rows_.empty())
            {
                zone_ = Zone::channels;
                model.view.focused_channel = selected_id();
            }
            else
                zone_ = Zone::categories;
        }
        else if (input.is_pressed(Action::confirm))
        {
            if (!model.is_set_up(model.active_source()))
            {
                source_requested_ = true;
                return;
            }
            if (tool_ == 0)
            {
                if (!iptv_ime_busy())
                {
                    prompt_ = true;
                    iptv_ime_request_prompt(model.query().c_str(), tr("Rechercher une chaîne"),
                                            tr("Nom de la chaîne"), IPTV_IME_BUFFER_CHARACTERS,
                                            &LiveHub::searched, this);
                }
            }
            else if (tool_ == 1)
            {
                sort_ = (sort_ + 1) % 3;
                revision_ = ~0u;
                update();
            }
            else
            {
                dedup_ = !dedup_;
                revision_ = ~0u;
                update();
            }
            feedback.play(audio::Cue::select);
        }
        return;
    }

    if (zone_ == Zone::categories)
    {
        const auto cats = ordered_live_categories(model);
        const int count = static_cast<int>(cats.size()) + 3;
        if (input.is_pressed(Action::touch) && category_focus_ >= 3 && category_focus_ < count)
        {
            const auto name = cats[static_cast<std::size_t>(category_focus_ - 3)].value;
            if (model.pin_category(name, !model.category_pinned(name)))
            {
                sync_category_focus();
                feedback.play(audio::Cue::select);
            }
            else
                feedback.play(audio::Cue::error);
            return;
        }
        if (input.is_pressed(Action::west) && category_focus_ >= 3 && category_focus_ < count)
        {
            const auto name = cats[static_cast<std::size_t>(category_focus_ - 3)].value;
            if (model.hide_category(name, true))
            {
                apply_category(2);
                feedback.play(audio::Cue::select);
            }
            else
                feedback.play(audio::Cue::error);
            return;
        }
        if (input.nav == Direction::up || input.nav == Direction::down)
        {
            const int dir = (input.nav == Direction::down) ? 1 : -1;
            if (!input.nav_repeat || dir != cat_hold_dir_)
            {
                cat_hold_dir_ = dir;
                cat_hold_start_ = shared_.clock;
            }
            const float held = input.nav_repeat ? std::max(0.0f, shared_.clock - cat_hold_start_) : 0.0f;
            const int step = held >= 2.5f ? 8 : held >= 1.5f ? 4 : held >= 0.6f ? 2 : 1;
            if (dir < 0)
            {
                if (category_focus_ == 0 && !input.nav_repeat)
                {
                    zone_ = Zone::toolbar;
                    return;
                }
                apply_category(std::max(0, category_focus_ - step));
            }
            else
            {
                apply_category(std::min(count - 1, category_focus_ + step));
            }
            return;
        }
        if (input.is_pressed(Action::jump_prev))
        {
            apply_category(std::max(0, category_focus_ - 8));
            return;
        }
        if (input.is_pressed(Action::jump_next))
        {
            apply_category(std::min(count - 1, category_focus_ + 8));
            return;
        }
        if (input.nav == Direction::right || input.is_pressed(Action::confirm))
        {
            if (!rows_.empty())
            {
                zone_ = Zone::channels;
                focus_ = std::clamp(focus_, 0, static_cast<int>(rows_.size()) - 1);
                model.view.focused_channel = selected_id();
            }
            return;
        }
        return;
    }

    // Zone::channels (Right panel — 4-column compact cinema card grid)
    constexpr int kCols = 4;
    constexpr int kPage = 12;
    if (input.nav == Direction::up && focus_ < kCols)
    {
        zone_ = Zone::toolbar;
        return;
    }
    if (input.nav == Direction::left && (focus_ % kCols) == 0)
    {
        zone_ = Zone::categories;
        return;
    }
    if (input.is_pressed(Action::jump_prev))
    {
        focus_ = std::max(0, focus_ - kPage);
        if (!rows_.empty())
            model.view.focused_channel = selected_id();
        return;
    }
    if (input.is_pressed(Action::jump_next))
    {
        focus_ = std::min(std::max(0, static_cast<int>(rows_.size()) - 1), focus_ + kPage);
        if (!rows_.empty())
            model.view.focused_channel = selected_id();
        return;
    }
    const int move = input.nav == Direction::left    ? -1
                     : input.nav == Direction::right ? 1
                     : input.nav == Direction::up    ? -kCols
                     : input.nav == Direction::down  ? kCols
                                                     : 0;
    focus_ = std::clamp(focus_ + move, 0, std::max(0, static_cast<int>(rows_.size()) - 1));
    if (rows_.empty())
        return;
    model.view.focused_channel = selected_id();
    if (input.is_pressed(Action::confirm))
    {
        if (selecting_)
            selection_ = selected_id();
        else if (!model.play(rows_[static_cast<std::size_t>(focus_)].index))
            feedback.play(audio::Cue::error);
    }
    if (input.is_pressed(Action::west))
    {
        model.toggle_favorite(rows_[static_cast<std::size_t>(focus_)].index);
        revision_ = ~0u;
        update();
    }
    if (input.is_pressed(Action::touch))
        guide_requested_ = true;
}

std::vector<std::string> LiveHub::image_urls() const
{
    std::vector<std::string> result;
    const int first = std::max(0, focus_ / 4 - 1) * 4;
    for (int i = first; i < static_cast<int>(rows_.size()) && i < first + 20; ++i)
    {
        const auto image = shared_.model.channel(rows_[static_cast<std::size_t>(i)].index).tvg_logo;
        if (!image.empty())
            result.emplace_back(image);
    }
    return result;
}

void LiveHub::draw(ui::Canvas &canvas) const
{
    auto &draw = canvas.list;
    const auto &fonts = canvas.fonts;
    const auto &theme = shared_.theme;
    const auto &model = shared_.model;
    const std::string_view active_lang = interface_language();
    const bool is_cjk = active_lang == "ja" || active_lang == "zh";
    const std::int64_t now = static_cast<std::int64_t>(platform::unix_time());
    const auto *source = model.saved_source(model.selected_source_id());

    // Sleek pill toolbar (Search | Sort | Dedup toggle) + subtle result count on the right
    const Rect tools[] = {{96, 152, 468, 52}, {586, 152, 240, 52}, {842, 152, 340, 52}};
    std::string dedup_label = dedup_ ? std::string(tr("Doublons : Masqués"))
                                     : std::string(tr("Doublons : Tous"));
    if (dedup_ && hidden_duplicates_ > 0)
        dedup_label += " (-" + group_digits(hidden_duplicates_) + ")";
    const std::string labels[] = {
        model.query().empty() ? std::string(tr("Rechercher une chaîne…")) : model.query(),
        sort_ == 0   ? std::string(tr("Ordre du fournisseur"))
        : sort_ == 1 ? std::string(tr("Nom A–Z"))
                     : std::string(tr("Favoris d’abord")),
        dedup_label};
    for (int i = 0; i < 3; ++i)
    {
        const bool focused = zone_ == Zone::toolbar && tool_ == i;
        const bool active_dedup = (i == 2 && dedup_);
        draw.bordered_rect(tools[i], 26, focused ? tone::panel_lit : tone::panel.with_alpha(0.9f),
                           focused ? 2.0f : 1.0f,
                           focused ? tone::accent
                                   : (active_dedup ? tone::accent.with_alpha(.42f) : theme.outline));
        text(draw, fonts, labels[i], tools[i].x + 22, tools[i].y + 33, 19, tools[i].w - 44,
             focused || active_dedup ? theme.text : theme.text_muted, focused);
    }
    const std::string count_line =
        group_digits(rows_.size()) + " " + tr(rows_.size() == 1 ? "résultat" : "résultats") +
        "  ·  L2 / R2";
    ui::text(draw, fonts.regular, count_line, 1824.0f, 184.0f, 18.0f, theme.text_muted,
             gfx::Align::right);

    // Left Panel: sleek borderless Categories sidebar (x=96, w=468, y=228..976)
    const Rect cat_panel{96, 228, 468, 748};
    draw.bordered_rect(cat_panel, 18, Color::rgb(0x0b121c, 0.88f),
                       zone_ == Zone::categories ? 2.0f : 1.0f,
                       zone_ == Zone::categories ? tone::accent : theme.outline.with_alpha(0.6f));
    ui::text(draw, fonts.semibold, tr("Catégories"), cat_panel.x + 22, cat_panel.y + 36, 19,
             theme.text_muted);

    const auto cats = ordered_live_categories(model);
    const int cat_total = static_cast<int>(cats.size()) + 3;
    const int visible_cats = 11;
    const int first_cat = std::clamp(category_focus_ - 5, 0, std::max(0, cat_total - visible_cats));
    const unsigned recent_count = count_recent_live(model);
    draw.push_clip({cat_panel.x + 8, cat_panel.y + 48, cat_panel.w - 16, cat_panel.h - 58});
    for (int i = first_cat; i < cat_total && i < first_cat + visible_cats; ++i)
    {
        const int slot = i - first_cat;
        const Rect row{cat_panel.x + 12, cat_panel.y + 54 + slot * 62.f, cat_panel.w - 24, 52};
        const bool selected = (i == category_focus_);
        const bool focused = selected && zone_ == Zone::categories;
        const bool pinned =
            i >= 3 && model.category_pinned(cats[static_cast<std::size_t>(i - 3)].value);
        if (focused)
            draw.bordered_rect(row, 12, tone::accent.with_alpha(.22f), 2, tone::accent);
        else if (selected)
            draw.bordered_rect(row, 12, tone::accent.with_alpha(.12f), 1,
                               tone::accent.with_alpha(.48f));
        else if (pinned)
            draw.rounded_rect(row, 12, kWhite.with_alpha(.04f));

        std::string cat_name;
        unsigned cat_count = 0;
        if (i == 0)
        {
            cat_name = tr("★  Mes favoris");
            cat_count = static_cast<unsigned>(model.home_items()[1].size());
        }
        else if (i == 1)
        {
            cat_name = tr("Récentes");
            cat_count = recent_count;
        }
        else if (i == 2)
        {
            cat_name = tr("Toutes les catégories");
            cat_count = static_cast<unsigned>(model.channel_count());
        }
        else
        {
            cat_name = (pinned ? "★  " : "") + cats[static_cast<std::size_t>(i - 3)].value;
            cat_count = static_cast<unsigned>(cats[static_cast<std::size_t>(i - 3)].count);
        }
        const std::string count_str = group_digits(cat_count);
        const float count_w = std::max(44.f, fonts.semibold.measure(count_str, 15.f) + 20.f);
        const Rect badge{row.x + row.w - count_w - 10.f, row.y + 12.f, count_w, 28.f};
        draw.rounded_rect(badge, 14,
                          selected ? tone::accent.with_alpha(.22f) : tone::night.with_alpha(.65f));
        ui::text(draw, fonts.semibold, count_str, badge.cx(), badge.y + 19.f, 15.f,
                 selected ? tone::accent : theme.text_muted, gfx::Align::center);
        text(draw, fonts, cat_name, row.x + 14, row.y + 34, 19, row.w - count_w - 36,
             selected ? (focused ? kWhite : tone::accent) : (pinned ? tone::accent : theme.text),
             selected || pinned);
    }
    draw.pop_clip();

    // Right Main Area: Hero Preview Banner + 3-column Cinema Card Grid (x=586..1824)
    const float right_x = 586.f;
    const float right_w = 1238.f;

    if (!rows_.empty())
    {
        const int hero_idx = std::clamp(focus_, 0, static_cast<int>(rows_.size()) - 1);
        const Row &hero_row = rows_[static_cast<std::size_t>(hero_idx)];
        const auto hero = model.channel(hero_row.index);
        const auto hero_art = art_colors(hero.id);
        const Rect hero_box{right_x, 228.f, right_w, 168.f};

        draw.bordered_rect(hero_box, 18, tone::panel, 1.0f, theme.outline);
        // Subtle ambient channel tint across the hero banner (no hard seam)
        draw.rounded_rect({hero_box.x + 1, hero_box.y + 1, hero_box.w - 2, hero_box.h - 2}, 17,
                          hero_art.bottom.with_alpha(0.10f));

        // Compact hero channel logo
        const Rect hlogo{hero_box.x + 26.f, hero_box.y + 26.f, 116.f, 116.f};
        draw.rounded_rect(hlogo, 18, hero_art.bottom);
        const auto h_img = shared_.images.find(hero.tvg_logo);
        if (h_img.id)
        {
            const float scale = std::min(96.f / h_img.width, 96.f / h_img.height);
            draw.image(h_img.id,
                       {hlogo.cx() - h_img.width * scale / 2, hlogo.cy() - h_img.height * scale / 2,
                        h_img.width * scale, h_img.height * scale},
                       {0, 0, 1, 1}, kWhite);
        }
        else
        {
            ui::text(draw, fonts.display, monogram(hero), hlogo.cx(), hlogo.cy() + 14.f, 38.f,
                     theme.text, gfx::Align::center);
        }

        // Top badges row: ● EN DIRECT | 4K/FHD/HD | +N flux
        float bx = hero_box.x + 164.f;
        const float by = hero_box.y + 22.f;
        const Rect live_pill{bx, by, 120.f, 26.f};
        draw.rounded_rect(live_pill, 13, Color::rgb(0xef4444, 0.22f));
        draw.circle(live_pill.x + 15.f, live_pill.cy(), 4.0f, Color::rgb(0xef4444));
        ui::text(draw, fonts.semibold, tr("EN DIRECT"), live_pill.x + 26.f, live_pill.y + 18.f,
                 13.f, theme.text);
        bx += live_pill.w + 10.f;

        if (const char *qbadge = channel_quality_badge(hero.name))
        {
            const bool hi = is_high_quality_badge(qbadge);
            const float qw = std::max(44.f, fonts.semibold.measure(qbadge, 13.f) + 20.f);
            const Rect qpill{bx, by, qw, 26.f};
            draw.rounded_rect(qpill, 13, hi ? tone::accent : tone::panel_lit);
            ui::text(draw, fonts.semibold, qbadge, qpill.cx(), qpill.y + 18.f, 13.f,
                     hi ? tone::ink : theme.text, gfx::Align::center);
            bx += qw + 10.f;
        }
        if (hero_row.variants > 1)
        {
            const std::string vtext = "+" + std::to_string(hero_row.variants - 1) + " flux";
            const float vw = std::max(68.f, fonts.semibold.measure(vtext, 13.f) + 20.f);
            const Rect vpill{bx, by, vw, 26.f};
            draw.rounded_rect(vpill, 13, kWhite.with_alpha(0.08f));
            ui::text(draw, fonts.semibold, vtext, vpill.cx(), vpill.y + 18.f, 13.f,
                     theme.text_muted, gfx::Align::center);
        }

        // Channel title
        text(draw, fonts, std::string(hero.name), hero_box.x + 164.f, hero_box.y + 82.f, 31.f,
             hero_box.w - 194.f, theme.text, true);

        // Subtitle: Category · Current EPG programme (with HH:MM–HH:MM if available)
        const Programme *prog = model.guide().now(hero.id, now);
        std::string sub_line(hero.group_title);
        if (prog && !prog->title.empty())
        {
            if (!sub_line.empty())
                sub_line += "  ·  ";
            sub_line += prog->title;
            if (prog->start > 0 && prog->end > prog->start)
                sub_line += "  (" + programme_time(prog->start) + "–" + programme_time(prog->end) + ")";
        }
        text(draw, fonts, sub_line, hero_box.x + 164.f, hero_box.y + 114.f, 18.f,
             hero_box.w - 194.f, theme.text_muted);

        // Optional thin EPG progress bar when current programme timing is known
        if (prog && prog->start > 0 && prog->end > prog->start && now >= prog->start &&
            now <= prog->end)
        {
            const float ratio = std::clamp(
                static_cast<float>(now - prog->start) / static_cast<float>(prog->end - prog->start),
                0.0f, 1.0f);
            const Rect track{hero_box.x + 164.f, hero_box.y + 126.f, 340.f, 4.f};
            draw.rounded_rect(track, 2.f, kWhite.with_alpha(0.12f));
            draw.rounded_rect({track.x, track.y, track.w * ratio, track.h}, 2.f, tone::accent);
        }

        // Clean "Up next" EPG line when available from the guide
        const Programme *next_prog = model.guide().next(hero.id, now);
        if (next_prog && !next_prog->title.empty())
        {
            std::string next_line = next_prog->title;
            if (next_prog->start > 0)
                next_line = programme_time(next_prog->start) + "  ·  " + next_line;
            text(draw, fonts, next_line, hero_box.x + 164.f, hero_box.y + 150.f, 15.f,
                 hero_box.w - 194.f, theme.text_muted.with_alpha(0.85f));
        }
    }

    // Compact 4-column × 3-row Channel Grid (12 visible cards below the hero banner)
    constexpr int kCols = 4;
    constexpr int kVisibleCards = 12;
    constexpr float kCardW = 299.f;
    constexpr float kCardH = 172.f;
    constexpr float kColGap = 14.f;
    constexpr float kRowGap = 14.f;
    constexpr float kGridY = 416.f;
    const int first = std::max(0, focus_ / kCols - 1) * kCols;
    draw.push_clip({right_x - 4.f, kGridY - 4.f, right_w + 8.f, 560.f});
    for (int i = first; i < static_cast<int>(rows_.size()) && i < first + kVisibleCards; ++i)
    {
        const Row &row_item = rows_[static_cast<std::size_t>(i)];
        const auto channel = model.channel(row_item.index);
        const int slot = i - first;
        const int col = slot % kCols;
        const int row_slot = slot / kCols;
        const Rect card{right_x + col * (kCardW + kColGap), kGridY + row_slot * (kCardH + kRowGap),
                        kCardW, kCardH};
        const bool focused = (zone_ == Zone::channels && focus_ == i);
        draw.bordered_rect(card, 14, focused ? tone::panel_lit : tone::panel,
                           focused ? 2.5f : 1.0f, focused ? tone::accent : theme.outline);

        // Compact channel logo artwork box (top-left)
        const Rect logo{card.x + 16.f, card.y + 16.f, 74.f, 68.f};
        draw.rounded_rect(logo, 12, art_colors(channel.id).bottom);
        const auto image = shared_.images.find(channel.tvg_logo);
        if (image.id)
        {
            const float scale = std::min(60.f / image.width, 54.f / image.height);
            draw.image(image.id,
                       {logo.cx() - image.width * scale / 2, logo.cy() - image.height * scale / 2,
                        image.width * scale, image.height * scale},
                       {0, 0, 1, 1}, kWhite);
        }
        else
        {
            ui::text(draw, fonts.display, monogram(channel), logo.cx(), logo.cy() + 9.f, 24.f,
                     theme.text, gfx::Align::center);
        }

        // Favorite star top-right
        const bool fav = model.is_favorite(channel);
        const char *star = is_cjk ? (fav ? "*" : "") : (fav ? "★" : "☆");
        if (*star)
            ui::text(draw, fonts.semibold, star, card.x + card.w - 22.f, card.y + 30.f, 19.f,
                     fav ? Color::rgb(0xffd276) : theme.text_muted.with_alpha(0.65f),
                     gfx::Align::center);

        // Quality pill (4K/FHD/HD/SD) or +N variants aligned right under the star
        const char *qbadge = channel_quality_badge(channel.name);
        if (qbadge)
        {
            const bool hi = is_high_quality_badge(qbadge);
            const float qw = std::max(38.f, fonts.semibold.measure(qbadge, 12.f) + 14.f);
            const Rect qpill{card.x + card.w - qw - 14.f, card.y + 52.f, qw, 22.f};
            draw.rounded_rect(qpill, 6,
                              hi ? tone::accent.with_alpha(0.22f) : kWhite.with_alpha(0.08f));
            ui::text(draw, fonts.semibold, qbadge, qpill.cx(), qpill.y + 15.f, 12.f,
                     hi ? tone::accent : theme.text_muted, gfx::Align::center);
        }
        else if (row_item.variants > 1)
        {
            const std::string badge = "+" + std::to_string(row_item.variants - 1);
            const float vw = std::max(34.f, fonts.semibold.measure(badge, 12.f) + 14.f);
            const Rect vpill{card.x + card.w - vw - 14.f, card.y + 52.f, vw, 22.f};
            draw.rounded_rect(vpill, 6, tone::accent.with_alpha(0.18f));
            ui::text(draw, fonts.semibold, badge, vpill.cx(), vpill.y + 15.f, 12.f, tone::accent,
                     gfx::Align::center);
        }

        // Channel title + EPG subtitle (full card width)
        text(draw, fonts, std::string(channel.name), card.x + 16.f, card.y + 116.f, 17.f,
             card.w - 32.f, theme.text, true);
        const Programme *prog = model.guide().now(channel.id, now);
        std::string card_sub;
        if (prog && !prog->title.empty())
        {
            card_sub = prog->title;
            if (prog->start > 0)
                card_sub += "  —  " + programme_time(prog->start);
        }
        else
        {
            card_sub = std::string(channel.group_title);
        }
        text(draw, fonts, card_sub, card.x + 16.f, card.y + 146.f, 14.f, card.w - 32.f,
             theme.text_muted);
    }
    draw.pop_clip();

    if (rows_.empty())
    {
        ui::text(draw, fonts.semibold,
                 filter_ == 1 ? tr("Vos favoris vous attendent ici.")
                 : filter_ == 2 ? tr("Vos chaînes récentes apparaîtront ici.")
                                : tr("Retrouvez vos chaînes en un instant."),
                 right_x + 20, 520, 32, theme.text);
        ui::text(draw, fonts.regular,
                 filter_ == 1
                     ? tr("Sélectionnez une chaîne, puis appuyez sur Carré pour l’ajouter à vos favoris.")
                 : filter_ == 2 ? tr("Regardez une chaîne TV pour la retrouver rapidement ici.")
                 : source       ? tr("Aucune chaîne ne correspond à cette recherche.")
                                : tr("Ajoutez une source dans Sources pour commencer."),
                 right_x + 20, 570, 21, theme.text_muted);
    }
}

void SourcesHub::handle(const InputFrame &input, ui::Feedback &feedback)
{
    auto &model = shared_.model;
    const bool allow_local = shared_.license_ready && shared_.license_is_paid;
    std::vector<SavedSource> sources;
    for (const auto &source : model.saved_sources())
        if (source.kind >= 1 && source.kind <= 5 && !source.url.empty())
            sources.push_back(source);
    // Trial: [existing sources..., 0: Actualiser (Cloud), 1: Agrandir QR / Licence]
    // Paid:  [existing sources..., 0: Actualiser (Cloud), 1: Ajouter M3U, 2: Ajouter Xtream, 3: QR / Licence]
    const int extra_actions = allow_local ? 4 : 2;
    const int max_focus = std::max(0, int(sources.size()) + extra_actions - 1);
    focus_ = std::clamp(focus_, 0, max_focus);
    if (confirm_remove_)
    {
        if (input.is_pressed(Action::confirm) && focus_ < int(sources.size()))
        {
            model.remove_source(sources[focus_].id);
            confirm_remove_ = actions_ = false;
            focus_ = 0;
        }
        return;
    }
    if (actions_)
    {
        if (input.nav == Direction::up)
            action_ = std::max(0, action_ - 1);
        if (input.nav == Direction::down)
            action_ = std::min(3, action_ + 1);
        if (input.is_pressed(Action::confirm) && focus_ < int(sources.size()))
        {
            const auto id = sources[focus_].id;
            actions_ = false;
            if (action_ == 0)
                model.use_saved_source(id);
            if (action_ == 1)
                model.edit_saved_source(id);
            if (action_ == 2)
            {
                model.use_saved_source(id);
                model.refresh();
            }
            if (action_ == 3)
                confirm_remove_ = true;
        }
        return;
    }
    const int move = input.nav == Direction::left    ? -1
                     : input.nav == Direction::right ? 1
                     : input.nav == Direction::up    ? -2
                     : input.nav == Direction::down  ? 2
                                                     : 0;
    focus_ = std::clamp(focus_ + move, 0, max_focus);
    if (input.is_pressed(Action::confirm))
    {
        if (focus_ < int(sources.size()))
        {
            model.use_saved_source(sources[focus_].id);
            feedback.play(audio::Cue::select);
        }
        else
        {
            const int act = focus_ - int(sources.size());
            if (act == 0)
            {
                platform::license_refresh();
                if (model.is_set_up(model.active_source()) && !model.refreshing())
                    model.refresh();
                model.announce(Level::ready, tr("Synchronisation en cours..."),
                               tr("Recuperation de vos playlists depuis votre Espace Membre."), 3);
                feedback.play(audio::Cue::select);
            }
            else if (allow_local && act == 1)
            {
                model.add_source(iptv::SourceKind::Custom);
            }
            else if (allow_local && act == 2)
            {
                model.add_source(iptv::SourceKind::Xtream);
            }
            else
            {
                open_license_ = true;
                feedback.play(audio::Cue::select);
            }
        }
    }
    // Poll non-blocking playlist diagnostic completion
    const auto diag = platform::playlist_diag_poll();
    static bool last_diag_ready_announced = false;
    if (diag.running)
        last_diag_ready_announced = false;
    else if (diag.ready && !last_diag_ready_announced)
    {
        last_diag_ready_announced = true;
        if (diag.error_code == "ok")
        {
            std::string msg = tr("Serveur accessible");
            if (diag.latency_ms > 0)
                msg += " (" + std::to_string(diag.latency_ms) + " ms)";
            if (diag.live_count >= 0 && diag.vod_count >= 0)
                msg += " · Live cat.: " + std::to_string(diag.live_count) +
                       " · Films cat.: " + std::to_string(diag.vod_count) +
                       " · Séries cat.: " + std::to_string(std::max(0, diag.series_count));
            model.announce(Level::ready, tr("Diagnostic playlist OK"), msg, 6);
        }
        else if (diag.error_code == "local_ip")
            model.announce(Level::error, tr("Adresse IP locale détectée"),
                           tr("Utilisez l'URL publique de votre fournisseur (pas 192.168.x.x)."), 8);
        else if (diag.error_code == "empty_vod")
            model.announce(Level::ready, tr("Aucun film dans cette playlist"),
                           tr("Le serveur est actif mais ne fournit aucune catégorie Films/VOD."), 7);
        else if (diag.error_code == "auth_failed")
            model.announce(Level::error, tr("Identifiants refusés"),
                           tr("Vérifiez votre utilisateur/mot de passe côté fournisseur."), 7);
        else if (diag.error_code == "expired")
            model.announce(Level::error, tr("Compte fournisseur expiré"),
                           tr("Cette playlist est marquée expirée par le serveur."), 7);
        else if (diag.error_code == "invalid_m3u")
            model.announce(Level::error, tr("Format M3U invalide"),
                           tr("La réponse ne contient pas d'en-tête #EXTM3U valide."), 7);
        else
            model.announce(Level::error, tr("Serveur inaccessible"),
                           tr("Timeout ou blocage FAI/DNS. Essayez le DNS 1.1.1.1."), 7);
    }

    if (input.is_pressed(Action::west) && focus_ < int(sources.size()))
    {
        actions_ = true;
        action_ = 0;
    }
    if (input.is_pressed(Action::north) && focus_ < int(sources.size()))
    {
        const auto &src = sources[focus_];
        platform::playlist_diag_start(src.id, src.kind, src.url, src.username, src.password);
        model.announce(Level::ready, tr("Diagnostic en cours..."),
                       tr("Test de la connexion et du catalogue (max 8 s)."), 3);
        feedback.play(audio::Cue::select);
    }
}

void SourcesHub::draw(ui::Canvas &canvas) const
{
    auto &draw = canvas.list;
    const auto &fonts = canvas.fonts;
    const auto &theme = shared_.theme;
    const auto &model = shared_.model;
    const bool allow_local = shared_.license_ready && shared_.license_is_paid;

    ui::text(draw, fonts.regular,
             allow_local
                 ? tr("Vos playlists et comptes IPTV, réunis dans votre espace.")
                 : tr("Scannez le QR Code pour ajouter votre playlist, puis appuyez sur Actualiser."),
             kMargin, 178, 23, theme.text_muted);

    // Top-right mode pill (shown when license is active)
    if (shared_.license_ready && shared_.license_is_paid)
    {
        const std::string mode_pill = tr("LICENCE ACTIVE · PLAYLISTS ILLIMITEES");
        const float pill_w =
            std::clamp(fonts.semibold.measure(mode_pill, 16.0f) + 40.0f, 240.0f, 520.0f);
        const Rect pill_rect{kWidth - kMargin - pill_w, 148.0f, pill_w, 38.0f};
        draw.bordered_rect(pill_rect, 19.0f, tone::accent.with_alpha(0.12f), 1.3f,
                           tone::accent.with_alpha(0.55f));
        ui::text(draw, fonts.semibold, mode_pill, pill_rect.cx(), pill_rect.y + 25.0f, 16.0f,
                 tone::accent, gfx::Align::center);
    }

    std::vector<SavedSource> sources;
    for (const auto &source : model.saved_sources())
        if (source.kind >= 1 && source.kind <= 5 && !source.url.empty())
            sources.push_back(source);

    // In trial mode: draw the live scannable QR hero card at the top of Sources
    float grid_top = 220.0f;
    if (!allow_local)
    {
        const Rect qr_banner{kMargin, 214.0f, kWidth - kMargin * 2.0f, 286.0f};
        draw_glass(canvas, theme, qr_banner, 24.0f);
        draw.bordered_rect(qr_banner, 24.0f, kClear, 1.6f, tone::accent.with_alpha(0.55f));

        // Scannable QR box on the left
        const Rect qr_frame{qr_banner.x + 28.0f, qr_banner.y + 24.0f, 238.0f, 238.0f};
        draw.bordered_rect(qr_frame, 18.0f, tone::accent.with_alpha(0.08f), 1.4f,
                           tone::accent.with_alpha(0.55f));
        if (shared_.member_qr_size > 0 && !shared_.member_qr.empty())
        {
            const float max_px = 216.0f;
            const int qsize = shared_.member_qr_size;
            const float cell = std::floor(max_px / (qsize + 6));
            const float size = cell * (qsize + 6);
            const float qr_x = qr_frame.x + (qr_frame.w - size) * 0.5f;
            const float qr_y = qr_frame.y + (qr_frame.h - size) * 0.5f;
            const float rtl_w = draw.rtl_width();
            const float qr_left = rtl_w > 0.0f ? (rtl_w - (qr_x + size)) : qr_x;
            gfx::ScopedRtl ltr(draw, 0.0f);
            draw.rounded_rect({qr_left, qr_y, size, size}, 12.0f, Color::rgb(0xffffff));
            for (int y = 0; y < qsize; ++y)
                for (int x = 0; x < qsize; ++x)
                    if (shared_.member_qr[static_cast<std::size_t>(y * qsize + x)])
                        draw.rounded_rect({qr_left + (x + 3) * cell, qr_y + (y + 3) * cell, cell, cell},
                                          0.0f, Color::rgb(0x000000));
        }

        // Right side info inside QR banner
        const float tx = qr_banner.x + 300.0f;
        const float tw = qr_banner.w - 336.0f;
        ui::text(draw, fonts.semibold, tr("AJOUT RAPIDE · M3U / XTREAM"), tx,
                 qr_banner.y + 48.0f, 17.0f, tone::accent);
        ui::text(draw, fonts.display, tr("Scannez pour ajouter votre playlist"), tx,
                 qr_banner.y + 96.0f, 34.0f, theme.text);
        ui::paragraph(
            draw, fonts.regular,
            tr("1. Scannez ce QR code avec votre téléphone pour coller votre lien M3U ou Xtream.\n2. Sélectionnez « Actualiser mes playlists » ci-dessous pour charger vos chaînes.\nAucune saisie à la manette nécessaire."),
            tx, qr_banner.y + 138.0f, 21.0f, tw, 31.0f, theme.text_muted, 4);
        if (!shared_.member_code.empty())
        {
            const Rect code_pill{tx, qr_banner.y + 226.0f, 520.0f, 40.0f};
            draw.bordered_rect(code_pill, 12.0f, tone::accent.with_alpha(0.08f), 1.2f,
                               tone::accent.with_alpha(0.45f));
            const std::string code_str = std::string(tr("CODE : ")) + shared_.member_code +
                                         "  ·  panel.apazplayer.com";
            ui::text(draw, fonts.mono, fonts.mono.font->fit(code_str, 18.0f, 492.0f),
                     code_pill.cx(), code_pill.y + 26.0f, 18.0f, tone::accent,
                     gfx::Align::center);
        }
        grid_top = 526.0f;
    }

    const int extra_actions = allow_local ? 4 : 2;
    const int total_tiles = int(sources.size()) + extra_actions;
    const int max_visible = allow_local ? 6 : 4;
    const int first = std::max(0, focus_ / 2 - 1) * 2;
    for (int i = first; i < total_tiles && i < first + max_visible; ++i)
    {
        const int slot = i - first;
        const float card_h = allow_local ? 188.0f : 164.0f;
        const float row_gap = allow_local ? 216.0f : 186.0f;
        const Rect box{kMargin + (slot % 2) * 876.f, grid_top + (slot / 2) * row_gap, 852, card_h};
        const bool selected = i == focus_;
        const bool existing = i < int(sources.size());
        const bool is_active = existing && sources[i].id == model.selected_source_id();
        draw_glass(canvas, theme, box, 20.0f);
        draw.bordered_rect(box, 20.0f,
                           selected ? tone::accent.with_alpha(0.10f) : kClear,
                           selected ? 2.2f : (is_active ? 1.5f : 1.0f),
                           selected    ? tone::accent
                           : is_active ? tone::accent.with_alpha(.55f)
                                       : theme.outline);
        const int act = i - int(sources.size());
        const bool is_sync = !existing && act == 0;
        const bool is_m3u = !existing && allow_local && act == 1;
        const bool is_xtream = !existing && allow_local && act == 2;
        const std::string title = existing    ? sources[i].name
                                  : is_sync   ? tr("Actualiser mes playlists")
                                  : is_m3u    ? tr("Ajouter une playlist M3U")
                                  : is_xtream ? tr("Ajouter un compte Xtream")
                                              : tr("Agrandir le QR Code / Licence");
        const std::string kicker = existing
                                       ? (sources[i].kind == 1 ? "M3U" : "XTREAM")
                                   : is_sync ? tr("ESPACE MEMBRE · CLOUD")
                                   : (is_m3u || is_xtream) ? tr("+ AJOUTER EN LOCAL")
                                                           : tr("PORTAIL WEB");
        text(draw, fonts, kicker, box.x + 28, box.y + 38, 16, 780, tone::accent, true);
        text(draw, fonts, title, box.x + 28, box.y + 84, 28, 780, theme.text, true);
        const std::string detail =
            existing
                ? (is_active ? tr("✓  Active · Carré : gérer · Triangle : tester")
                             : tr("Croix : activer · Carré : gérer · Triangle : tester"))
            : is_sync
                ? tr("Appuyez sur Croix pour charger vos playlists ajoutées sur votre téléphone.")
            : is_m3u ? tr("Utilisez l’adresse de votre playlist personnelle.")
            : is_xtream ? tr("Adresse du serveur, utilisateur et mot de passe.")
                        : tr("Affichez le QR Code en plein écran et votre statut de licence.");
        text(draw, fonts, detail, box.x + 28, box.y + (allow_local ? 138.0f : 126.0f), 20, 780,
             is_active ? tone::accent : theme.text_muted, is_active);
    }
    if (actions_ || confirm_remove_)
    {
        draw.rounded_rect({0, 140, 1920, 840}, 0, tone::night.with_alpha(.94f));
        draw.rounded_rect({500, 270, 920, 500}, 18, tone::panel);
        ui::text(draw, fonts.semibold,
                 confirm_remove_ ? tr("Supprimer cette source ?") : tr("Gérer votre source"), 540,
                 332, 35, theme.text);
        const char *actions[] = {tr("Activer cette source"), tr("Modifier les informations"),
                                 tr("Actualiser le catalogue"), tr("Supprimer la source")};
        if (confirm_remove_)
        {
            ui::text(draw, fonts.regular, tr("Croix · Confirmer     Rond · Annuler"), 540, 461, 25,
                     theme.text_muted);
            return;
        }
        for (int i = 0; i < 4; ++i)
        {
            const Rect box{532, 366 + i * 86.f, 856, 72};
            if (action_ == i)
                draw.rounded_rect(box, 10, tone::accent.with_alpha(.18f));
            ui::text(draw, fonts.semibold, actions[i], 555, box.y + 47, 26,
                     action_ == i ? tone::accent : theme.text);
        }
    }
}
} // namespace ptv
