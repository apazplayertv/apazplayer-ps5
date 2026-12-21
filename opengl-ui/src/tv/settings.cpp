// ProsperoTV - The few choices the player makes about the interface itself.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tv/settings.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace ptv
{

namespace
{

constexpr char kName[] = "/prosperotv-interface-v1.txt";

} // namespace

Settings load_settings(const std::string &data_dir)
{
    Settings settings;
    std::FILE *file = std::fopen((data_dir + kName).c_str(), "rb");
    if (file == nullptr)
        return settings;
    char line[128];
    while (std::fgets(line, sizeof(line), file) != nullptr)
    {
        int value = 0;
        if (std::sscanf(line, "picture_mode=%d", &value) == 1)
            settings.picture_mode = value >= 0 && value <= 6 ? value : 0;
        else if (std::sscanf(line, "subtitle_size=%d", &value) == 1)
            settings.subtitle_size = value >= 0 && value <= 2 ? value : 1;
        else if (std::sscanf(line, "subtitle_color=%d", &value) == 1)
            settings.subtitle_color = value >= 0 && value <= 4 ? value : 0;
        else if (std::sscanf(line, "interface_language=%d", &value) == 1)
        {
            settings.interface_language = value >= 0 && value <= 12 ? value : 0;
            if (settings.interface_language != 0)
                settings.language_chosen = true;
        }
        else if (std::sscanf(line, "language_chosen=%d", &value) == 1)
            settings.language_chosen = value != 0;
        else if (std::strncmp(line, "language_prompt_version=", 24) == 0)
        {
            std::string val = line + 24;
            while (!val.empty() && (val.back() == '\n' || val.back() == '\r'))
                val.pop_back();
            settings.language_prompt_version = std::move(val);
        }
        else if (std::sscanf(line, "theme=%d", &value) == 1)
            settings.theme = value >= 0 && value <= 4 ? value : 0;
        else if (std::sscanf(line, "larger_text=%d", &value) == 1)
            settings.larger_text = value != 0;
        else if (std::sscanf(line, "high_contrast=%d", &value) == 1)
            settings.high_contrast = value != 0;
        else if (std::sscanf(line, "screensaver_minutes=%d", &value) == 1)
            settings.screensaver_minutes = value == 0 || value == 1 || value == 10 ? value : 5;
        else if (std::sscanf(line, "reduced_motion=%d", &value) == 1)
            settings.reduced_motion = value != 0;
        else if (std::sscanf(line, "sounds=%d", &value) == 1)
            settings.sounds = value != 0;
        else if (std::sscanf(line, "hide_failed=%d", &value) == 1)
            settings.hide_failed = value != 0;
        else if (std::sscanf(line, "hide_adult=%d", &value) == 1)
            settings.hide_adult = value != 0;
        else if (std::sscanf(line, "resume_last=%d", &value) == 1)
            settings.resume_last = value != 0;
        else if (std::sscanf(line, "live_preview=%d", &value) == 1)
            settings.live_preview = value != 0;
        else if (std::sscanf(line, "volume=%d", &value) == 1)
            settings.volume = std::clamp(value, 0, 100);
        else if (std::sscanf(line, "audio_normalization=%d", &value) == 1)
            settings.audio_normalization = value != 0;
        else if (std::sscanf(line, "audio_surround=%d", &value) == 1)
            settings.audio_surround = value == 1;
        else if (std::sscanf(line, "preferred_audio_language=%d", &value) == 1)
            settings.preferred_audio_language = value >= 0 && value <= 12 ? value : 0;
        else if (std::sscanf(line, "preferred_subtitle_language=%d", &value) == 1)
            settings.preferred_subtitle_language = value >= 0 && value <= 12 ? value : 0;
        else if (std::sscanf(line, "auto_next_episode=%d", &value) == 1)
            settings.auto_next_episode = value != 0;
        else if (std::sscanf(line, "resolution=%d", &value) == 1)
            settings.resolution = value == Settings::kFullHd ? Settings::kFullHd : Settings::kBest;
        else if (std::sscanf(line, "diagnostics=%d", &value) == 1)
            settings.diagnostics = value != 0;
        else if (std::sscanf(line, "stats_line=%d", &value) == 1)
            settings.stats_line = value != 0;
    }
    std::fclose(file);
    return settings;
}

bool save_settings(const std::string &data_dir, const Settings &settings)
{
    const std::string target = data_dir + kName;
    const std::string temporary = target + ".tmp";
    std::FILE *file = std::fopen(temporary.c_str(), "wb");
    if (file == nullptr)
        return false;
    std::fprintf(file, "reduced_motion=%d\nsounds=%d\nresolution=%d\nvolume=%d\ndiagnostics=%d\n",
                 settings.reduced_motion ? 1 : 0, settings.sounds ? 1 : 0, settings.resolution,
                 std::clamp(settings.volume, 0, 100), settings.diagnostics ? 1 : 0);
    std::fprintf(file, "hide_failed=%d\nhide_adult=%d\nresume_last=%d\n",
                 settings.hide_failed ? 1 : 0, settings.hide_adult ? 1 : 0,
                 settings.resume_last ? 1 : 0);
    std::fprintf(file, "live_preview=%d\n", settings.live_preview ? 1 : 0);
    std::fprintf(file, "stats_line=%d\n", settings.stats_line ? 1 : 0);
    std::fprintf(file, "audio_normalization=%d\n", settings.audio_normalization ? 1 : 0);
    std::fprintf(file, "audio_surround=%d\n", settings.audio_surround ? 1 : 0);
    std::fprintf(file, "preferred_audio_language=%d\npreferred_subtitle_language=%d\nauto_next_episode=%d\n",
                 std::clamp(settings.preferred_audio_language, 0, 12),
                 std::clamp(settings.preferred_subtitle_language, 0, 12),
                 settings.auto_next_episode ? 1 : 0);
    std::fprintf(file, "interface_language=%d\nlanguage_chosen=%d\n",
                 std::clamp(settings.interface_language, 0, 12),
                 settings.language_chosen ? 1 : 0);
    if (!settings.language_prompt_version.empty())
        std::fprintf(file, "language_prompt_version=%s\n",
                     settings.language_prompt_version.c_str());
    std::fprintf(file, "theme=%d\nlarger_text=%d\nhigh_contrast=%d\nscreensaver_minutes=%d\n",
                 std::clamp(settings.theme, 0, 4), settings.larger_text ? 1 : 0,
                 settings.high_contrast ? 1 : 0,
                 settings.screensaver_minutes == 0 || settings.screensaver_minutes == 1 ||
                         settings.screensaver_minutes == 10
                     ? settings.screensaver_minutes
                     : 5);
    std::fprintf(file, "picture_mode=%d\nsubtitle_size=%d\nsubtitle_color=%d\n",
                 std::clamp(settings.picture_mode, 0, 6), std::clamp(settings.subtitle_size, 0, 2),
                 std::clamp(settings.subtitle_color, 0, 2));
    const bool written = std::ferror(file) == 0 && std::fflush(file) == 0;
    const bool closed = std::fclose(file) == 0;
    if (!written || !closed)
    {
        std::remove(temporary.c_str());
        return false;
    }
    if (std::rename(temporary.c_str(), target.c_str()) != 0)
    {
        std::remove(temporary.c_str());
        return false;
    }
    return true;
}

namespace
{

std::string lower_ascii(const char *text)
{
    std::string out;
    if (!text)
        return out;
    for (const unsigned char *p = reinterpret_cast<const unsigned char *>(text); *p; ++p)
        out.push_back(static_cast<char>(std::tolower(*p)));
    return out;
}

bool has_word(std::string_view haystack, std::string_view word)
{
    std::size_t pos = 0;
    while ((pos = haystack.find(word, pos)) != std::string_view::npos)
    {
        const bool left = pos == 0 || !std::isalnum(static_cast<unsigned char>(haystack[pos - 1]));
        const std::size_t end = pos + word.size();
        const bool right =
            end == haystack.size() || !std::isalnum(static_cast<unsigned char>(haystack[end]));
        if (left && right)
            return true;
        pos = end;
    }
    return false;
}

} // namespace

std::string preferred_language_code(int preference, bool subtitle, const char *interface_lang)
{
    if (subtitle)
    {
        if (preference <= 0)
            return {};
        if (preference == 1)
            return lower_ascii(interface_lang);
    }
    else
    {
        if (preference == 1)
            return {};
        if (preference <= 0)
            return lower_ascii(interface_lang);
    }
    switch (preference)
    {
    case 2:
        return "fr";
    case 3:
        return "en";
    case 4:
        return "es";
    case 5:
        return "de";
    case 6:
        return "it";
    case 7:
        return "pt";
    case 8:
        return "ar";
    case 9:
        return "ja";
    case 10:
        return "zh";
    case 11:
        return "ru";
    case 12:
        return "nl";
    default:
        return {};
    }
}

bool track_matches_language(const char *language, const char *title, const std::string &target)
{
    if (target.empty())
        return false;
    const std::string lang = lower_ascii(language);
    const std::string label = lower_ascii(title);
    auto lang_is = [&](std::string_view code)
    {
        return lang == code || (lang.size() > code.size() && lang.compare(0, code.size(), code) == 0 &&
                                (lang[code.size()] == '-' || lang[code.size()] == '_'));
    };
    if (target == "fr")
        return lang_is("fr") || lang_is("fre") || lang_is("fra") ||
               label.find("french") != std::string::npos ||
               label.find("francais") != std::string::npos ||
               label.find("fran\xc3\xa7" "ais") != std::string::npos ||
               label.find("truefrench") != std::string::npos || has_word(label, "vf") ||
               has_word(label, "vff") || has_word(label, "vfq") || has_word(label, "fr");
    if (target == "en")
        return lang_is("en") || lang_is("eng") || label.find("english") != std::string::npos ||
               label.find("anglais") != std::string::npos || has_word(label, "en") ||
               has_word(label, "eng");
    if (target == "es")
        return lang_is("es") || lang_is("spa") || lang_is("esp") ||
               label.find("spanish") != std::string::npos ||
               label.find("espanol") != std::string::npos ||
               label.find("espa\xc3\xb1" "ol") != std::string::npos ||
               label.find("castellano") != std::string::npos ||
               label.find("latino") != std::string::npos;
    if (target == "de")
        return lang_is("de") || lang_is("deu") || lang_is("ger") ||
               label.find("german") != std::string::npos ||
               label.find("deutsch") != std::string::npos ||
               label.find("allemand") != std::string::npos;
    if (target == "it")
        return lang_is("it") || lang_is("ita") || label.find("italian") != std::string::npos ||
               label.find("italiano") != std::string::npos ||
               label.find("italien") != std::string::npos;
    if (target == "pt")
        return lang_is("pt") || lang_is("por") || label.find("portug") != std::string::npos;
    if (target == "nl")
        return lang_is("nl") || lang_is("nld") || lang_is("dut") ||
               label.find("dutch") != std::string::npos ||
               label.find("nederlands") != std::string::npos;
    if (target == "ar")
        return lang_is("ar") || lang_is("ara") || label.find("arab") != std::string::npos ||
               label.find("\xd8\xa7\xd9\x84\xd8\xb9\xd8\xb1\xd8\xa8") != std::string::npos;
    if (target == "he")
        return lang_is("he") || lang_is("heb") || lang_is("iw") ||
               label.find("hebrew") != std::string::npos;
    if (target == "ja")
        return lang_is("ja") || lang_is("jpn") || lang_is("jp") ||
               label.find("japan") != std::string::npos ||
               label.find("japon") != std::string::npos ||
               label.find("\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e") != std::string::npos ||
               has_word(label, "jp") || has_word(label, "jpn");
    if (target == "zh")
        return lang_is("zh") || lang_is("zho") || lang_is("chi") || lang_is("cmn") ||
               label.find("chin") != std::string::npos ||
               label.find("mandarin") != std::string::npos ||
               label.find("\xe4\xb8\xad\xe6\x96\x87") != std::string::npos ||
               label.find("\xe5\x9b\xbd\xe8\xaf\xad") != std::string::npos ||
               label.find("\xe6\xb1\x89\xe8\xaf\xad") != std::string::npos ||
               has_word(label, "zh") || has_word(label, "chi") || has_word(label, "chs") ||
               has_word(label, "cht");
    if (target == "ru")
        return lang_is("ru") || lang_is("rus") ||
               label.find("russia") != std::string::npos ||
               label.find("russe") != std::string::npos ||
               label.find("\xd1\x80\xd1\x83\xd1\x81\xd1\x81\xd0\xba") != std::string::npos ||
               has_word(label, "ru") || has_word(label, "rus");
    return lang_is(target);
}

} // namespace ptv
