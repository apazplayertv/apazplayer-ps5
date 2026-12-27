// ProsperoTV - Dusk: the app's design language as kit tokens.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tv/theme.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace ptv
{

bool load_menu_font(std::string data, gfx::Font &font, bool larger)
{
    if (larger && data.size() >= sizeof(gfx::font_format::Header))
    {
        gfx::font_format::Header header;
        std::memcpy(&header, data.data(), sizeof(header));
        if (!std::isfinite(header.pixel_size) || header.pixel_size <= 0)
            return false;
        header.pixel_size /= 1.25f;
        std::memcpy(data.data(), &header, sizeof(header));
    }
    return font.load(data);
}

const ThemeSkin &theme_skin(int theme)
{
    static const ThemeSkin kSkins[8] = {
        // 0: Vice Sunset (calm cinematic Miami dusk sunset gradient — no scrolling grid)
        {"Vice Sunset", gfx::BackdropMode::gradient,
         Color::rgb(0xff5fa2), Color::rgb(0x00e5ff),
         Color::rgb(0x120526), Color::rgb(0x3f1047),
         Color::rgb(0xff5d8f), Color::rgb(0xffa066),
         Color::rgb(0x1f0a30),
         0.50f, 0.78f, 0.60f, 0.0f},
        // 1: Tropical (turquoise lagoon waves + warm golden sunlight)
        {"Tropical", gfx::BackdropMode::waves,
         Color::rgb(0x1de9b6), Color::rgb(0xf5c16c),
         Color::rgb(0x031820), Color::rgb(0x07323b),
         Color::rgb(0x00bcd4), Color::rgb(0xf5c16c),
         Color::rgb(0x06232a),
         0.0f, 0.0f, 0.0f, 0.0f},
        // 2: Zen Forêt (calm misty parallax hills & sage green glow)
        {"Zen Forêt", gfx::BackdropMode::vista,
         Color::rgb(0x6ee7a8), Color::rgb(0x9ae6b4),
         Color::rgb(0x061412), Color::rgb(0x12322b),
         Color::rgb(0x1d4d42), Color::rgb(0x0b211c),
         Color::rgb(0x091d19),
         0.18f, 0.0f, 0.0f, 0.0f},
        // 3: Chill Lo-Fi (cozy amber & soft lavender drifting bokeh)
        {"Chill Lo-Fi", gfx::BackdropMode::bokeh,
         Color::rgb(0xffb86c), Color::rgb(0xb18cff),
         Color::rgb(0x100c1e), Color::rgb(0x1e1535),
         Color::rgb(0xffb86c), Color::rgb(0xb18cff),
         Color::rgb(0x171129),
         0.0f, 0.0f, 0.0f, 0.0f},
        // 4: Aurore (default — slow polar aurora clouds & ice-cyan glow)
        {"Aurore", gfx::BackdropMode::aurora,
         Color::rgb(0x40d9ff), Color::rgb(0x1ee6a8),
         Color::rgb(0x030814), Color::rgb(0x071a30),
         Color::rgb(0x1ee6a8), Color::rgb(0x5c9cff),
         Color::rgb(0x071526),
         0.0f, 0.0f, 0.0f, 0.0f},
        // 5: Noir OLED (pure deep black with crisp ice-blue accent, zero halo)
        {"Noir OLED", gfx::BackdropMode::gradient,
         Color::rgb(0x38bdf8), Color::rgb(0x7dd3fc),
         Color::rgb(0x000000), Color::rgb(0x0a0d12),
         Color::rgb(0x0e1726), Color::rgb(0x05070a),
         Color::rgb(0x0c0f15),
         0.0f, 0.0f, 0.0f, 0.0f},
        // 6: Obsidian Or (dark cinema charcoal with warm champagne gold accent)
        {"Obsidian Or", gfx::BackdropMode::bokeh,
         Color::rgb(0xf5c16c), Color::rgb(0xe8a849),
         Color::rgb(0x09090b), Color::rgb(0x1a150e),
         Color::rgb(0xf5c16c), Color::rgb(0xc88a32),
         Color::rgb(0x141210),
         0.0f, 0.0f, 0.0f, 0.0f},
        // 7: Cinéma Rouge (deep burgundy night with vibrant crimson accent)
        {"Cinéma Rouge", gfx::BackdropMode::gradient,
         Color::rgb(0xff4d6d), Color::rgb(0xff8fa3),
         Color::rgb(0x0d0609), Color::rgb(0x2a0a14),
         Color::rgb(0xff4d6d), Color::rgb(0x9d174d),
         Color::rgb(0x1a0b10),
         0.0f, 0.0f, 0.0f, 0.0f},
    };
    return kSkins[std::clamp(theme, 0, 7)];
}

Color cinema_accent(int theme)
{
    return theme_skin(theme).accent;
}

void apply_appearance(Frame &frame, const Settings &settings)
{
    const ThemeSkin &skin = theme_skin(settings.theme);
    const Color accent = skin.accent;
    const auto recolor = [&](float *c)
    {
        if (settings.high_contrast)
        {
            c[0] = c[1] = c[2] = 1;
            if (c[3] > 0)
                c[3] = 1;
        }
        else if (c[2] > c[0] + 0.1f && c[2] > c[1] * 0.85f)
        {
            // Remap the base cyan/blue accent tones cleanly onto the active skin accent.
            const float lum = std::max(c[0], std::max(c[1], c[2]));
            const float strength = std::clamp((c[2] - c[0]) * 1.6f, 0.0f, 1.0f);
            c[0] = c[0] * (1.0f - strength) + accent.r * lum * strength;
            c[1] = c[1] * (1.0f - strength) + accent.g * lum * strength;
            c[2] = c[2] * (1.0f - strength) + accent.b * lum * strength;
        }
    };
    for (auto *list : {&frame.scene, &frame.overlay})
    {
        // DrawList exposes read-only inspection; this frame is ours and mutable.
        auto &instances = const_cast<std::vector<gfx::Instance> &>(list->instances());
        for (const auto &run : list->runs())
        {
            if (run.mesh)
                continue;
            for (unsigned i = run.first; i < run.first + run.count; ++i)
            {
                auto &item = instances[i];
                if (item.extra[3] == 4096.f)
                    continue; // Theme swatches keep their own colours.
                auto shape = static_cast<gfx::Shape>(static_cast<unsigned>(item.params[3]));
                if (shape == gfx::Shape::image)
                {
                    if (!settings.high_contrast || run.texture != frame.glass_texture)
                        continue;
                    shape = gfx::Shape::rounded_rect;
                    item.params[3] = static_cast<float>(shape);
                    // Image UV coordinates would rotate a rectangle in the batch shader.
                    std::fill(std::begin(item.extra), std::end(item.extra), 0.0f);
                    item.color_top[0] = item.color_top[1] = item.color_top[2] = 0;
                    item.color_bottom[0] = item.color_bottom[1] = item.color_bottom[2] = 0;
                    item.color_top[3] = item.color_bottom[3] = 1;
                }
                if (settings.high_contrast && shape == gfx::Shape::shadow)
                {
                    item.color_top[3] = item.color_bottom[3] = 0;
                    continue;
                }
                recolor(item.color_top);
                recolor(item.color_bottom);
                recolor(item.border_color);
                if (!settings.high_contrast &&
                    (shape == gfx::Shape::rounded_rect || shape == gfx::Shape::chamfer) &&
                    item.rect[2] > 180.0f && item.rect[3] > 48.0f &&
                    item.color_top[3] > 0.2f && item.color_top[3] < 0.92f)
                {
                    // Gently tint dark translucent glass cards so every screen adopts the theme atmosphere.
                    const float max_rgb = std::max(item.color_top[0],
                                                   std::max(item.color_top[1], item.color_top[2]));
                    if (max_rgb < 0.25f)
                    {
                        item.color_top[0] = item.color_top[0] * 0.45f + skin.surface_tint.r * 0.55f;
                        item.color_top[1] = item.color_top[1] * 0.45f + skin.surface_tint.g * 0.55f;
                        item.color_top[2] = item.color_top[2] * 0.45f + skin.surface_tint.b * 0.55f;
                        item.color_bottom[0] = item.color_bottom[0] * 0.45f + skin.surface_tint.r * 0.55f;
                        item.color_bottom[1] = item.color_bottom[1] * 0.45f + skin.surface_tint.g * 0.55f;
                        item.color_bottom[2] = item.color_bottom[2] * 0.45f + skin.surface_tint.b * 0.55f;
                    }
                }
                if (settings.high_contrast &&
                    (shape == gfx::Shape::rounded_rect || shape == gfx::Shape::chamfer) &&
                    item.rect[2] > 6 && item.rect[3] > 6)
                {
                    // Translucent white cards must become black, not hide white labels.
                    item.color_top[0] = item.color_top[1] = item.color_top[2] = 0;
                    item.color_bottom[0] = item.color_bottom[1] = item.color_bottom[2] = 0;
                    if (item.color_top[3] > 0 || item.color_bottom[3] > 0)
                    {
                        item.params[1] = std::max(item.params[1], 1.5f);
                        item.border_color[0] = item.border_color[1] = item.border_color[2] =
                            item.border_color[3] = 1;
                    }
                }
            }
        }
        for (auto &vertex : const_cast<std::vector<gfx::MeshVertex> &>(list->mesh_vertices()))
        {
            float color[] = {vertex.r, vertex.g, vertex.b, vertex.a};
            recolor(color);
            vertex.r = color[0];
            vertex.g = color[1];
            vertex.b = color[2];
            vertex.a = color[3];
        }
    }
    if (settings.high_contrast)
    {
        frame.backdrop.mode = gfx::BackdropMode::gradient;
        for (auto &color : frame.backdrop.colors)
            color = Color::rgb(0);
        frame.glass = false;
    }
    else
    {
        const float t = settings.reduced_motion ? 0.0f : frame.backdrop.time;
        frame.backdrop.mode = skin.mode;
        frame.backdrop.colors[0] = skin.sky0;
        frame.backdrop.colors[1] = skin.sky1;
        frame.backdrop.colors[2] = skin.sky2;
        frame.backdrop.colors[3] = skin.sky3;
        frame.backdrop.params[0] = skin.p0;
        frame.backdrop.params[1] = skin.p1;
        frame.backdrop.params[2] = skin.p2;
        frame.backdrop.params[3] = skin.p3;
        frame.backdrop.time = t;
    }
}

ui::Theme dusk()
{
    // The kit's Acrylic theme is the recipe (glass surfaces, hairlines of
    // light); the palette, the corners and the pace are ProsperoTV's own.
    ui::Theme t = ui::themes()[0];
    t.id = "apaz-cinema";
    t.name = "Apaz Cinema";
    t.family = "Cinema";
    t.summary = "Midnight surfaces, readable posters and a sky-blue accent";

    t.backdrop = dusk_sky(tone::ember, tone::wine, 0.0f, 0.0f);
    t.page = tone::night;
    t.surface = tone::panel.with_alpha(0.5f);
    t.surface_high = Color::rgb(0xffffff, 0.1f);
    t.text = tone::cream;
    t.text_muted = tone::cream.with_alpha(0.62f);
    t.primary = tone::accent;
    t.on_primary = tone::ink;
    t.secondary = Color::rgb(0xffffff, 0.1f);
    t.on_secondary = tone::cream;
    t.accent = tone::accent;
    t.outline = Color::rgb(0xffffff, 0.16f);
    t.focus = tone::cream;
    t.shadow = Color::rgb(0x000000, 0.45f);
    t.light = Color::rgb(0xffffff, 0.22f);
    t.danger = tone::bad;
    t.success = tone::good;
    t.warning = tone::wait;

    t.style = ui::SurfaceStyle::glass;
    t.corner = ui::Corner::round;
    t.radius = 16.0f;
    t.radius_card = 24.0f;
    t.border = 1.5f;
    t.pill_chips = true;
    t.shadow_offset = 12.0f;
    t.shadow_blur = 34.0f;
    t.focus_width = 3.0f;
    t.focus_gap = 5.0f;

    t.heading = ui::FontRole::display;
    t.label = ui::FontRole::semibold;
    t.omega = 18.0f;
    t.damping = 1.0f;
    t.sounds = audio::SoundSet::glass;
    t.dark = true;
    return t;
}

gfx::BackdropSpec dusk_sky(Color lean, Color lean_dark, float amount, float time)
{
    gfx::BackdropSpec sky;
    sky.mode = gfx::BackdropMode::gradient;
    sky.colors[0] = Color::rgb(0x00050d);
    sky.colors[1] = Color::rgb(0x00050d);
    // Very dark surfaces keep the focus on provider artwork, as on Windows.
    sky.colors[2] = gfx::mix(tone::night, gfx::mix(lean, tone::night, 0.96f), amount);
    sky.colors[3] = gfx::mix(tone::night, gfx::mix(lean_dark, tone::night, 0.96f), amount);
    sky.time = time;
    return sky;
}

} // namespace ptv
