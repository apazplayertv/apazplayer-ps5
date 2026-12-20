// ApazPlayer - Native catalogue and source pages matching the desktop application.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "tv/browse_hubs.hpp"
#include "tv/draw.hpp"
#include "tv/i18n.hpp"
#include "iptv_ime.h"
#include <algorithm>
#include <cctype>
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
    const std::string active = shared_.model.provider_category();
    if (active.empty())
    {
        category_focus_ = 1;
        return;
    }
    for (int i = 0; i < static_cast<int>(cats.size()); ++i)
    {
        if (cats[static_cast<std::size_t>(i)].value == active)
        {
            category_focus_ = i + 2;
            return;
        }
    }
    category_focus_ = 1;
}

void LiveHub::apply_category(int index)
{
    auto &model = shared_.model;
    const auto cats = ordered_live_categories(model);
    const int count = static_cast<int>(cats.size()) + 2;
    category_focus_ = std::clamp(index, 0, std::max(0, count - 1));
    if (category_focus_ == 0)
    {
        filter_ = 1;
        model.set_provider_category("");
    }
    else if (category_focus_ == 1)
    {
        filter_ = 0;
        model.set_provider_category("");
    }
    else
    {
        filter_ = 0;
        model.set_provider_category(cats[static_cast<std::size_t>(category_focus_ - 2)].value);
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
        if (item.media_kind == iptv::MediaKind::live && (filter_ == 0 || model.is_favorite(item)))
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
            if (tool_ == 0 && !model.provider_categories().empty())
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
        const int count = static_cast<int>(cats.size()) + 2;
        if (input.is_pressed(Action::touch) && category_focus_ >= 2 && category_focus_ < count)
        {
            const auto name = cats[static_cast<std::size_t>(category_focus_ - 2)].value;
            if (model.pin_category(name, !model.category_pinned(name)))
            {
                sync_category_focus();
                feedback.play(audio::Cue::select);
            }
            else
                feedback.play(audio::Cue::error);
            return;
        }
        if (input.is_pressed(Action::west) && category_focus_ >= 2 && category_focus_ < count)
        {
            const auto name = cats[static_cast<std::size_t>(category_focus_ - 2)].value;
            if (model.hide_category(name, true))
            {
                apply_category(1);
                feedback.play(audio::Cue::select);
            }
            else
                feedback.play(audio::Cue::error);
            return;
        }
        if (input.nav == Direction::up)
        {
            if (category_focus_ == 0)
            {
                zone_ = Zone::toolbar;
                return;
            }
            apply_category(category_focus_ - 1);
            return;
        }
        if (input.nav == Direction::down)
        {
            apply_category(std::min(count - 1, category_focus_ + 1));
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

    // Zone::channels (Right panel — 2-column grid of channels)
    if (input.nav == Direction::up && focus_ < 2)
    {
        zone_ = Zone::toolbar;
        return;
    }
    if (input.nav == Direction::left && (focus_ % 2) == 0)
    {
        zone_ = Zone::categories;
        return;
    }
    if (input.is_pressed(Action::jump_prev))
    {
        focus_ = std::max(0, focus_ - 10);
        if (!rows_.empty())
            model.view.focused_channel = selected_id();
        return;
    }
    if (input.is_pressed(Action::jump_next))
    {
        focus_ = std::min(std::max(0, static_cast<int>(rows_.size()) - 1), focus_ + 10);
        if (!rows_.empty())
            model.view.focused_channel = selected_id();
        return;
    }
    const int move = input.nav == Direction::left    ? -1
                     : input.nav == Direction::right ? 1
                     : input.nav == Direction::up    ? -2
                     : input.nav == Direction::down  ? 2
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
    const int first = std::max(0, focus_ / 2 - 2) * 2;
    for (int i = first; i < static_cast<int>(rows_.size()) && i < first + 10; ++i)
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

    // Header
    ui::text(draw, fonts.semibold, tr("Vos chaînes"), kMargin, 206, 44, theme.text);
    const auto *source = model.saved_source(model.selected_source_id());
    std::string subtitle = source && model.is_set_up(model.active_source())
                               ? source->name + " · " + group_digits(model.channel_count()) + tr(" chaînes")
                               : std::string(tr("Votre télévision, à votre rythme."));
    if (filter_ == 1)
        subtitle += std::string(" · ") + tr("★  Mes favoris");
    else if (!model.provider_category().empty())
        subtitle += " · " + model.provider_category();
    text(draw, fonts, subtitle, kMargin, 250, 21, 1720, theme.text_muted);

    // Compact Toolbar (Search | Sort | Dedup toggle)
    const Rect tools[] = {{96, 276, 680, 56}, {796, 276, 440, 56}, {1256, 276, 568, 56}};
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
        draw.bordered_rect(tools[i], 10, focused ? tone::panel_lit : tone::panel,
                           focused ? 2 : 1,
                           focused ? tone::accent
                                   : (active_dedup ? tone::accent.with_alpha(.45f) : theme.outline));
        text(draw, fonts, labels[i], tools[i].x + 20, 312, 21, tools[i].w - 40,
             focused || active_dedup ? theme.text : theme.text_muted, focused);
    }

    // Left Panel: Categories (x=96, w=468, y=354..974)
    const Rect cat_panel{96, 354, 468, 620};
    draw.bordered_rect(cat_panel, 14, tone::panel, zone_ == Zone::categories ? 2 : 1,
                       zone_ == Zone::categories ? tone::accent : theme.outline);
    ui::text(draw, fonts.semibold, tr("Catégories"), cat_panel.x + 20, cat_panel.y + 34, 20,
             theme.text_muted);

    const auto cats = ordered_live_categories(model);
    const int cat_total = static_cast<int>(cats.size()) + 2;
    const int visible_cats = 9;
    const int first_cat = std::clamp(category_focus_ - 4, 0, std::max(0, cat_total - visible_cats));
    draw.push_clip({cat_panel.x + 8, cat_panel.y + 46, cat_panel.w - 16, cat_panel.h - 54});
    for (int i = first_cat; i < cat_total && i < first_cat + visible_cats; ++i)
    {
        const int slot = i - first_cat;
        const Rect row{cat_panel.x + 12, cat_panel.y + 52 + slot * 62.f, cat_panel.w - 24, 54};
        const bool selected = (i == category_focus_);
        const bool focused = selected && zone_ == Zone::categories;
        const bool pinned =
            i >= 2 && model.category_pinned(cats[static_cast<std::size_t>(i - 2)].value);
        if (focused)
            draw.bordered_rect(row, 10, tone::accent.with_alpha(.22f), 2, tone::accent);
        else if (selected)
            draw.bordered_rect(row, 10, tone::accent.with_alpha(.12f), 1,
                               tone::accent.with_alpha(.55f));
        else if (pinned)
            draw.rounded_rect(row, 10, kWhite.with_alpha(.04f));

        std::string cat_name;
        unsigned cat_count = 0;
        if (i == 0)
        {
            cat_name = tr("★  Mes favoris");
            cat_count = static_cast<unsigned>(model.home_items()[1].size());
        }
        else if (i == 1)
        {
            cat_name = tr("Toutes les catégories");
            cat_count = static_cast<unsigned>(model.channel_count());
        }
        else
        {
            cat_name = (pinned ? "★  " : "") + cats[static_cast<std::size_t>(i - 2)].value;
            cat_count = static_cast<unsigned>(cats[static_cast<std::size_t>(i - 2)].count);
        }
        const std::string count_str = group_digits(cat_count);
        const float count_w = std::max(44.f, fonts.semibold.measure(count_str, 15.f) + 20.f);
        const Rect badge{row.x + row.w - count_w - 10.f, row.y + 13.f, count_w, 28.f};
        draw.rounded_rect(badge, 14,
                          selected ? tone::accent.with_alpha(.22f) : tone::night.with_alpha(.65f));
        ui::text(draw, fonts.semibold, count_str, badge.cx(), badge.y + 19.f, 15.f,
                 selected ? tone::accent : theme.text_muted, gfx::Align::center);
        text(draw, fonts, cat_name, row.x + 14, row.y + 34, 20, row.w - count_w - 36,
             selected ? (focused ? kWhite : tone::accent) : (pinned ? tone::accent : theme.text),
             selected || pinned);
    }
    draw.pop_clip();

    // Right Panel: Channels (x=586, w=1238, y=354..974)
    const float right_x = 586.f;
    const std::string count_line =
        group_digits(rows_.size()) + " " + tr(rows_.size() == 1 ? "résultat" : "résultats") +
        "   ·   L2 / R2";
    ui::text(draw, fonts.regular, count_line, right_x, 378, 19, theme.text_muted);

    const int first = std::max(0, focus_ / 2 - 2) * 2;
    draw.push_clip({right_x - 4, 392, 1246, 582});
    for (int i = first; i < static_cast<int>(rows_.size()) && i < first + 10; ++i)
    {
        const Row &row_item = rows_[static_cast<std::size_t>(i)];
        const auto channel = model.channel(row_item.index);
        const int slot = i - first;
        const Rect box{right_x + (slot % 2) * 628.f, 398.f + (slot / 2) * 112.f, 608.f, 96.f};
        const bool focused = (zone_ == Zone::channels && focus_ == i);
        draw.bordered_rect(box, 12, focused ? tone::panel_lit : tone::panel, focused ? 2 : 1,
                           focused ? tone::accent : theme.outline);

        const Rect logo{box.x + 14, box.y + 20, 56, 56};
        draw.rounded_rect(logo, 9, art_colors(channel.id).bottom);
        const auto image = shared_.images.find(channel.tvg_logo);
        if (image.id)
        {
            const float scale = std::min(50.f / image.width, 50.f / image.height);
            draw.image(image.id,
                       {logo.cx() - image.width * scale / 2, logo.cy() - image.height * scale / 2,
                        image.width * scale, image.height * scale},
                       {0, 0, 1, 1}, kWhite);
        }
        else
            text(draw, fonts, monogram(channel), logo.x + 12, logo.y + 37, 23, 40, theme.text, true);

        const bool fav = model.is_favorite(channel);
        const float right_reserve = row_item.variants > 1 ? 116.f : 56.f;
        text(draw, fonts, std::string(channel.name), box.x + 84, box.y + 40, 21,
             box.w - 84 - right_reserve, theme.text, true);
        text(draw, fonts, std::string(channel.group_title), box.x + 84, box.y + 72, 16,
             box.w - 84 - right_reserve, theme.text_muted);

        if (row_item.variants > 1)
        {
            const std::string badge = "+" + std::to_string(row_item.variants - 1);
            const Rect pill{box.x + box.w - 104.f, box.y + 33.f, 52.f, 30.f};
            draw.rounded_rect(pill, 8, tone::accent.with_alpha(.18f));
            ui::text(draw, fonts.semibold, badge, pill.x + 10.f, pill.y + 21.f, 16, tone::accent);
        }
        const char *star = is_cjk ? (fav ? "*" : "") : (fav ? "★" : "☆");
        if (*star)
            ui::text(draw, fonts.semibold, star, box.x + box.w - 42.f, box.y + 58.f, 26,
                     fav ? Color::rgb(0xffd276) : theme.text_muted);
    }
    draw.pop_clip();

    if (rows_.empty())
    {
        ui::text(draw, fonts.semibold,
                 filter_ ? tr("Vos favoris vous attendent ici.")
                         : tr("Retrouvez vos chaînes en un instant."),
                 right_x + 20, 560, 32, theme.text);
        ui::text(draw, fonts.regular,
                 filter_ ? tr("Sélectionnez une chaîne, puis appuyez sur Carré pour l’ajouter à vos favoris.")
                 : source ? tr("Aucune chaîne ne correspond à cette recherche.")
                          : tr("Ajoutez une source dans Sources pour commencer."),
                 right_x + 20, 610, 21, theme.text_muted);
    }
}

void SourcesHub::handle(const InputFrame &input, ui::Feedback &feedback)
{
    auto &model = shared_.model;
    std::vector<SavedSource> sources;
    for (const auto &source : model.saved_sources())
        if (source.kind >= 1 && source.kind <= 5 && !source.url.empty())
            sources.push_back(source);
    const int max_focus = int(sources.size()) + 2;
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
        else if (focus_ == int(sources.size()))
            model.add_source(iptv::SourceKind::Custom);
        else if (focus_ == int(sources.size()) + 1)
            model.add_source(iptv::SourceKind::Xtream);
        else
        {
            open_license_ = true;
            feedback.play(audio::Cue::select);
        }
    }
    if (input.is_pressed(Action::west) && focus_ < int(sources.size()))
    {
        actions_ = true;
        action_ = 0;
    }
}

void SourcesHub::draw(ui::Canvas &canvas) const
{
    auto &draw = canvas.list;
    const auto &fonts = canvas.fonts;
    const auto &theme = shared_.theme;
    const auto &model = shared_.model;
    ui::text(draw, fonts.semibold, tr("Vos sources"), kMargin, 212, 47, theme.text);
    ui::text(draw, fonts.regular, tr("Vos playlists et comptes IPTV, réunis dans votre espace."),
             kMargin, 260, 22, theme.text_muted);
    std::vector<SavedSource> sources;
    for (const auto &source : model.saved_sources())
        if (source.kind >= 1 && source.kind <= 5 && !source.url.empty())
            sources.push_back(source);
    const int first = std::max(0, focus_ / 2 - 1) * 2;
    for (int i = first; i < int(sources.size()) + 3 && i < first + 6; ++i)
    {
        const int slot = i - first;
        const Rect box{kMargin + (slot % 2) * 876.f, 323 + (slot / 2) * 211.f, 852, 185};
        const bool selected = i == focus_;
        draw.bordered_rect(box, 15, tone::panel, selected ? 2 : 1,
                           selected ? tone::accent : theme.outline);
        const bool existing = i < int(sources.size());
        const bool is_m3u = i == int(sources.size());
        const bool is_xtream = i == int(sources.size()) + 1;
        const std::string title = existing   ? sources[i].name
                                  : is_m3u   ? tr("Ajouter une playlist M3U")
                                  : is_xtream ? tr("Ajouter un compte Xtream")
                                              : tr("QR Code · Smartphone / Licence");
        const std::string kicker = existing              ? (sources[i].kind == 1 ? "M3U" : "XTREAM")
                                   : (is_m3u || is_xtream) ? tr("+ AJOUTER")
                                                           : tr("PORTAIL WEB");
        text(draw, fonts, kicker, box.x + 28, box.y + 40, 17, 780, tone::accent, true);
        text(draw, fonts, title, box.x + 28, box.y + 88, 30, 780, theme.text, true);
        const std::string detail =
            existing ? (sources[i].id == model.selected_source_id()
                            ? tr("✓  Source active · Carré pour gérer")
                            : tr("Croix pour activer · Carré pour gérer"))
            : is_m3u ? tr("Utilisez l’adresse de votre playlist personnelle.")
            : is_xtream ? tr("Adresse du serveur, utilisateur et mot de passe.")
                        : tr("Scannez le QR code pour envoyer vos playlists depuis votre téléphone.");
        text(draw, fonts, detail, box.x + 28, box.y + 142, 21, 780, theme.text_muted);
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
