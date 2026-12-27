// ProsperoTV - Dusk: the app's design language as kit tokens.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "tv/kit.hpp"
#include "tv/settings.hpp"

namespace ptv
{

// The colours the screens name directly. Everything else comes from the theme.
namespace tone
{
inline const Color night = Color::rgb(0x00050d); // ApazPlayer cinema background
inline const Color panel = Color::rgb(0x111922);
inline const Color panel_lit = Color::rgb(0x1c3042);
inline const Color cream = Color::rgb(0xf2f5f6);
inline const Color ink = Color::rgb(0x03131e);
inline const Color accent = Color::rgb(0x40baff);
inline const Color ember = Color::rgb(0x40baff);
inline const Color wine = Color::rgb(0x102c46);
inline const Color good = Color::rgb(0x6fe3ae);
inline const Color bad = Color::rgb(0xff7a7a);
inline const Color wait = Color::rgb(0xf6c35f);
} // namespace tone

struct ThemeSkin
{
    const char *label;
    gfx::BackdropMode mode;
    Color accent;
    Color secondary;
    Color sky0;
    Color sky1;
    Color sky2;
    Color sky3;
    Color surface_tint;
    float p0;
    float p1;
    float p2;
    float p3;
};

// Adapt the app-owned frame without changing channel images or video textures.
const ThemeSkin &theme_skin(int theme);
Color cinema_accent(int theme);
void apply_appearance(Frame &frame, const Settings &settings);
// Change font metrics before loading; measurement, fitting and drawing then agree.
bool load_menu_font(std::string data, gfx::Font &font, bool larger);

// A red sky after sunset, as the kit's frosted-glass recipe.
ui::Theme dusk();

// The sky behind everything. `lean` and `lean_dark` are the colours of the
// channel in focus and `amount` (0..1) how far the clouds take them.
gfx::BackdropSpec dusk_sky(Color lean, Color lean_dark, float amount, float time);

} // namespace ptv
