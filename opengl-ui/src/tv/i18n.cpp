// ProsperoTV - A shared, immutable menu translation catalogue.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
#include "tv/i18n.hpp"
#include <array>
#include <atomic>
#include <map>
#include <string_view>

namespace ptv
{
namespace
{
std::atomic<unsigned> selected{0};
unsigned console_index = 0;
constexpr bool kRtlReady = true;
constexpr const char *codes[] = {"en", "es", "fr", "de", "it", "pt", "nl", "ar", "he", "ja", "zh", "ru", "pl", "tr"};
} // namespace

void set_console_language(int language)
{
    // SystemService's public language IDs, including regional variants:
    // OpenOrbis/include/orbis/_types/sys_service.h (OrbisSystemParamLanguage).
    unsigned index = 0;
    switch (language)
    {
    case 0:
        index = 9;
        break;
    case 3:
    case 20:
        index = 1;
        break;
    case 2:
    case 22:
        index = 2;
        break;
    case 4:
        index = 3;
        break;
    case 5:
        index = 4;
        break;
    case 7:
    case 17:
        index = 5;
        break;
    case 6:
        index = 6;
        break;
    case 8:
        index = 11; // Russian
        break;
    case 16:
        index = 12; // Polish
        break;
    case 19:
        index = 13; // Turkish
        break;
    case 10:
    case 11:
        index = 10; // Chinese (Traditional & Simplified -> Simplified UI)
        break;
    case 21:
        index = kRtlReady ? 7 : 0;
        break;
    default:
        break;
    }
    console_index = index;
    selected.store(index);
}

void set_interface_language(unsigned choice)
{
    const unsigned index = choice ? choice - 1 : console_index;
    selected.store(index < 14 && (index < 7 || index >= 9 || kRtlReady) ? index : 0);
}
bool interface_rtl()
{
    const unsigned index = selected.load();
    return index == 7 || index == 8;
}

const char *interface_language()
{
    return codes[selected.load()];
}

const char *tr(const char *english)
{
    const unsigned index = selected.load();
    if (!english)
        return "";
    // Cinema screens use their original French labels as stable keys.
    static const std::map<std::string_view, std::array<const char *, 12>, std::less<>> cinema = {
#include "tv/translations_cinema.inc"
    };
    if (const auto found = cinema.find(english); found != cinema.end())
    {
        if (index == 2)
            return found->first.data();
        return found->second[index == 1    ? 1
                             : index == 5  ? 2
                             : index == 7  ? 3
                             : index == 9  ? 4
                             : index == 10 ? 5
                             : index == 11 ? 6
                             : index == 3  ? 7
                             : index == 4  ? 8
                             : index == 6  ? 9
                             : index == 12 ? 10
                             : index == 13 ? 11
                                           : 0];
    }
    if (index == 9)
    {
        static const std::map<std::string_view, const char *, std::less<>> ja_entries = {
#include "tv/translations_ja.inc"
        };
        const auto found = ja_entries.find(english);
        return found == ja_entries.end() ? english : found->second;
    }
    if (index == 10)
    {
        static const std::map<std::string_view, const char *, std::less<>> zh_entries = {
#include "tv/translations_zh.inc"
        };
        const auto found = zh_entries.find(english);
        return found == zh_entries.end() ? english : found->second;
    }
    if (index == 11)
    {
        static const std::map<std::string_view, const char *, std::less<>> ru_entries = {
#include "tv/translations_ru.inc"
        };
        const auto found = ru_entries.find(english);
        return found == ru_entries.end() ? english : found->second;
    }
    if (index == 12)
    {
        static const std::map<std::string_view, const char *, std::less<>> pl_entries = {
#include "tv/translations_pl.inc"
        };
        const auto found = pl_entries.find(english);
        return found == pl_entries.end() ? english : found->second;
    }
    if (index == 13)
    {
        static const std::map<std::string_view, const char *, std::less<>> tr_entries = {
#include "tv/translations_tr.inc"
        };
        const auto found = tr_entries.find(english);
        return found == tr_entries.end() ? english : found->second;
    }
    if (!index)
        return english;
    if (index >= 7)
    {
        static const std::map<std::string_view, std::array<const char *, 2>, std::less<>>
            rtl_entries = {
#include "tv/translations_rtl.inc"
            };
        const auto found = rtl_entries.find(english);
        return found == rtl_entries.end() ? english : found->second[index - 7];
    }
    static const std::map<std::string_view, std::array<const char *, 6>, std::less<>> entries = {
#include "tv/translations.inc"
#include "tv/translations_share.inc"
    };
    const auto found = entries.find(english);
    if (found == entries.end())
        return english;
    const auto text = found->second[index - 1];
    return text && *text ? text : english;
}
} // namespace ptv
