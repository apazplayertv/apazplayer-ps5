// ApazPlayer PS5 - 30-day trial & MAC/Device Key activation client.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

namespace tv
{

void start_license_check();
void set_live_state(const char *state, const char *source_type = nullptr);
void set_active_playlist(const char *playlist_id, const char *playlist_name,
                         const char *source_type = nullptr);

} // namespace tv
