// ProsperoTV - The interface: tabs, the screens, and everything that floats.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tv/i18n.hpp"
#include "tv/app.hpp"

#include "tv/diag.hpp"
#include "tv/draw.hpp"
#include "iptv_ime.h"
#include "ui/components/overlay.hpp"
#include "qrcodegen.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ptv
{

namespace
{

constexpr Rect kSettingsPanel{kMargin, 250.0f, 1010.0f, 640.0f};
constexpr Rect kGlancePanel{1144.0f, 250.0f, kWidth - kMargin - 1144.0f, 640.0f};
// A film or show count, or a dash while the source has none saved.
std::string title_count(const std::optional<unsigned> &count)
{
    return count ? group_digits(*count) : std::string("—");
}
// The opening: the set stands in the middle; its moments, in seconds.
constexpr Rect kIntroSet{(kWidth - 800.0f) * 0.5f, 250.0f, 800.0f, 520.0f};
constexpr float kIntroArrive = 0.55f; // the set comes out of the dark
constexpr float kIntroLine = 0.90f;   // a line of light across its screen
constexpr float kIntroOpen = 1.30f;   // the line opens into a picture
constexpr float kIntroHold = 2.25f;   // the app's mark on the screen
constexpr float kIntroEnd = 3.20f;    // through the glass, into the app
// The tuning screen: the channel's picture in the middle, its bar below.
constexpr Rect kTuningArt{(kWidth - 640.0f) * 0.5f, 214.0f, 640.0f, 360.0f};
constexpr Rect kTuningBar{(kWidth - 560.0f) * 0.5f, 858.0f, 560.0f, 8.0f};
constexpr float kTuningStart = 0.06f;
// About: the credits at the left, how channels get here at the right.
constexpr Rect kCreditsPanel{kMargin, 250.0f, 846.0f, 690.0f};
constexpr Rect kGuidePanel{kMargin + 870.0f, 250.0f, kWidth - 2.0f * kMargin - 870.0f, 690.0f};

enum FormRow : int
{
    kRowMotion = 1,
    kRowSounds,
    kRowResolution,
    kRowChannels,
    kRowUpdate,
    kRowVolume,
    kRowAudioNormalization,
    kRowPair,
    kRowForgetPhones,
    kRowPhones,
    kRowDiagnostics,
    kRowHideFailed,
    kRowHideAdult,
    kRowResume,
    kRowPreview,
    kRowBackup,
    kRowRestore,
    kRowReport,
    kRowProfile,
    kRowParentPin,
    kRowParentUnlock,
    kRowParentLock,
    kRowKids,
    kRowRemovePin,
    kRowParentState,
    kRowSleep,
    kRowSleepRemaining,
    kRowTheme,
    kRowLargeText,
    kRowContrast,
    kRowScreensaver,
    kRowAllowance,
    kRowBedtime,
    kRowWake,
    kRowViewingRemaining,
    kRowViewingClock,
    kRowShare,
    kRowLanguage,
    kRowAudioOutput,
    kRowPreferredAudio,
    kRowPreferredSubtitle,
    kRowAutoNextEpisode,
    kRowStatsLine,
    kRowMovies,
    kRowShows,
    kRowLicense,
    kRowTrakt,
};

constexpr unsigned kAllowances[] = {0, 15, 30, 60, 90, 120, 180};
std::vector<std::string> clock_choices(bool off)
{
    std::vector<std::string> choices;
    if (off)
        choices.emplace_back(tr("Off"));
    for (unsigned minute = 0; minute < 1440; minute += 30)
    {
        char text[6];
        std::snprintf(text, sizeof(text), "%02u:%02u", minute / 60, minute % 60);
        choices.emplace_back(text);
    }
    return choices;
}

constexpr const char *kTabNames[] = {"Home",    "Live TV",  "On demand", "Favorites",
                                     "Sources", "Settings", "About", "Series", "Categories"};
constexpr int kNavigation[] = {0,1,2,7,3,4,5};
constexpr int kQuickLanguages[]={1,3,2,6,4,5,7,8,10,11,12,13,14,0};
constexpr int kQuickLanguageCount=14;
const char *language_name(int choice)
{
    switch(choice){case 1:return "English";case 2:return "Español";case 3:return "Français";
        case 4:return "Deutsch";case 5:return "Italiano";case 6:return "Português";
        case 7:return "Nederlands";case 8:return "العربية";case 9:return "עברית";
        case 10:return "日本語";case 11:return "中文";case 12:return "Русский";
        case 13:return "Polski";case 14:return "Türkçe";
        default:return tr("System language");}
}

constexpr const char *kActionNames[] = {"Up",       "Down",     "Left", "Right", "Cross", "Circle",
                                        "Triangle", "Square",   "L1",   "R1",    "L2",    "R2",
                                        "Options",  "Touchpad", "L3",   "R3"};
constexpr const char *kDirectionNames[] = {"none", "up", "down", "left", "right"};

ui::StatusKind toast_kind(Level level)
{
    switch (level)
    {
    case Level::warning:
        return ui::StatusKind::warning;
    case Level::error:
        return ui::StatusKind::danger;
    case Level::busy:
        return ui::StatusKind::info;
    case Level::ready:
        break;
    }
    return ui::StatusKind::success;
}

const char *source_label(iptv::SourceKind source)
{
    switch (source)
    {
    case iptv::SourceKind::Custom:
        return tr("Your playlist");
    case iptv::SourceKind::Xtream:
        return tr("Your account");
    case iptv::SourceKind::Portal:
        return tr("Your portal");
    case iptv::SourceKind::HDHomeRun:
        return tr("Your HDHomeRun tuner");
    case iptv::SourceKind::Tvheadend:
        return tr("Your Tvheadend server");
    case iptv::SourceKind::BuiltIn:
        break;
    }
    return tr("No source");
}

} // namespace

App::App(Model &model, const ui::Fonts &fonts, std::uint32_t glass_texture,
         const Settings &settings, std::string version)
    : shared_(model, fonts, settings), multiview_(shared_), browse_(shared_), sources_(shared_),
      vod_(shared_), home_(shared_), categories_(shared_), live_(shared_), source_hub_(shared_), search_(shared_), library_sheet_(shared_),
      guide_sheet_(shared_), share_sheet_(shared_), update_(shared_), glass_texture_(glass_texture),
      version_(std::move(version))
{
    const ui::Theme &theme = shared_.theme;

    shared_.toasts.style.theme = theme;
    shared_.toasts.style.frosted = true;
    // Bottom left, on the line of the hints (which end at the right): the one
    // place no screen keeps anything a notice would hide.
    shared_.toasts.style.anchor = ui::ToastAnchor::bottom_left;
    shared_.toasts.style.width = 470.0f;
    shared_.toasts.style.margin = 0.0f;
    shared_.toasts.style.max_visible = 1;
    shared_.toasts.style.duration = 3.0f;
    shared_.toasts.set_bounds({kMargin, 0.0f, kWidth - 2.0f * kMargin, 1052.0f});

    // Announcements float at the top right, over the status chip, and stay
    // long enough to be read from the sofa.
    announcements_.style.theme = theme;
    announcements_.style.frosted = true;
    announcements_.style.anchor = ui::ToastAnchor::top_right;
    announcements_.style.width = 520.0f;
    announcements_.style.margin = 0.0f;
    announcements_.style.max_visible = 1;
    announcements_.style.duration = 10.0f;
    announcements_.set_bounds({kMargin, 34.0f, kWidth - 2.0f * kMargin, 600.0f});

    set_interface_language(static_cast<unsigned>(settings.interface_language));
    tabs_.style.theme = theme;
    tabs_.style.theme.secondary = Color::rgb(0x12171e, .011f);
    tabs_.style.theme.outline = kClear;
    tabs_.style.theme.light = kClear;
    tabs_.style.kind = ui::TabKind::boxed;
    tabs_.style.text_size = 23.0f;
    tabs_.style.padding = 15.0f;
    tabs_.style.gap = 8.0f;
    tabs_.style.track = false;
    tabs_.style.focus_ring = true;
    tabs_.style.on_page = true;
    tabs_.set_tabs({{tr("Accueil")},{tr("TV en direct")},{tr("Films")},{tr("Séries")},{tr("Ma liste")},{tr("Sources")},{tr("Paramètres")}});
    tabs_.style.text_size = 22;
    tabs_.style.padding = 14;
    tabs_.set_bounds({390, kHeaderY - 28, 1220, 56});
    tabs_.set_focused(false);
    current_page_ = std::clamp(model.view.tab, 0, kTabCount-1);
    int selected=0;
    for(int i=0;i<7;++i)if(kNavigation[i]==current_page_)selected=i;
    tabs_.set_active(selected,true);

    form_.style.theme = theme;
    form_.style.on_page = false;
    form_.style.label_ratio = 0.56f;
    form_.style.control_width = 380.0f;
    form_.style.on_text = tr("On");
    form_.style.off_text = tr("Off");
    form_.add_header(tr("INTERFACE"));
    form_.add_toggle(kRowMotion, tr("Reduce motion"), settings.reduced_motion).description =
        tr("Screens fade instead of sliding, and the sky stands still.");
    form_.add_toggle(kRowSounds, tr("Interface sounds"), settings.sounds);
    form_.add_slider(kRowVolume, tr("Volume"), settings.volume, 0, 100, 5).unit = "%";
    form_
        .add_choice(kRowResolution, tr("Menu sharpness"), {tr("Best for this TV"), "1080p"},
                    settings.resolution)
        .description = tr("Takes effect the next time the menu opens. Video keeps its own size.");
    form_.add_header(tr("AUDIO"));
    form_
        .add_choice(kRowAudioOutput, tr("Audio output"), {tr("Stereo"), tr("5.1 surround")},
                    settings.audio_surround ? 1 : 0)
        .description =
        tr("Use with a surround-capable HDMI receiver. Applies to the next playback.");
    form_
        .add_toggle(kRowAudioNormalization, tr("Normalize channel volume"),
                    settings.audio_normalization)
        .description = tr("Gradually balances channel volume and limits loud peaks.");
    form_
        .add_choice(kRowPreferredAudio, tr("Langue audio préférée"),
                    {tr("Suivre l’interface"), tr("Originale"), "Français", "English", "Español",
                     "Deutsch", "Italiano", "Português", "العربية", "日本語", "中文", "Русский",
                     "Nederlands"},
                    settings.preferred_audio_language)
        .description =
        tr("Sélectionne automatiquement cette piste audio au lancement d’un film ou épisode.");
    form_
        .add_choice(kRowPreferredSubtitle, tr("Sous-titres préférés"),
                    {tr("Désactivés"), tr("Suivre l’interface"), "Français", "English", "Español",
                     "Deutsch", "Italiano", "Português", "العربية", "日本語", "中文", "Русский",
                     "Nederlands"},
                    settings.preferred_subtitle_language)
        .description =
        tr("Active automatiquement ces sous-titres au lancement lorsqu’ils sont disponibles.");
    form_
        .add_toggle(kRowAutoNextEpisode, tr("Épisode suivant automatique"),
                    settings.auto_next_episode)
        .description =
        tr("Enchaîne automatiquement l’épisode suivant à la fin d’un épisode de série.");
    form_.add_header(tr("PHONE REMOTE"));
    form_.add_action(kRowPair, tr("Pair a phone")).chevron = true;
    form_.add_value(kRowPhones, tr("Remembered phones"), "0");
    form_.add_action(kRowForgetPhones, tr("Forget paired phones"));
    form_.add_header(tr("TRAKT.TV"));
    form_.add_action(kRowTrakt, tr("Trakt.tv — Synchro VOD")).chevron = true;
    form_.add_header(tr("CHANNEL LIST"));
    form_.add_value(kRowChannels, tr("Channels"), "");
    form_.add_value(kRowMovies, tr("Movies"), "");
    form_.add_value(kRowShows, tr("TV shows"), "");
    form_.add_action(kRowUpdate, tr("Download it again now"));
    form_.add_action(kRowLicense, tr("Activation & Licence (MAC)"));
    form_.add_toggle(kRowHideFailed, tr("Hide channels that failed"), settings.hide_failed);
    form_.add_toggle(kRowResume, tr("Start on the last channel"), settings.resume_last);
    form_.add_toggle(kRowPreview, tr("Live previews"), settings.live_preview).description =
        tr("Play the focused channel in the large television after a moment.");
    model.set_hide_failed(settings.hide_failed);
    model.set_hide_adult(settings.hide_adult);
    form_
        .add_choice(kRowSleep, tr("Sleep timer"),
                    {tr("Off"), tr("15 minutes"), tr("30 minutes"), tr("60 minutes"),
                     tr("90 minutes"), tr("120 minutes")},
                    static_cast<int>(model.sleep_timer.choice()))
        .description =
        tr("Stops video after this time, including channel changes. Resets when the app closes.");
    form_.add_value(kRowSleepRemaining, tr("Time remaining"), tr("Off"));
    form_.add_header(tr("TROUBLESHOOTING"));
    form_.add_toggle(kRowDiagnostics, tr("Diagnostic log"), settings.diagnostics).description =
        std::string(tr("Records playback and decoder details for a problem report.")) + " " +
        diag::destination();
    form_.add_toggle(kRowStatsLine, tr("Stats line"), settings.stats_line).description =
        tr("Keeps the codec and performance line on screen during playback.");
    form_.add_action(kRowReport, tr("Export failure report to USB")).description =
        tr("Saves the most recent playback failure or crash without account details or stream "
           "addresses.");
    form_.add_header(tr("HOUSEHOLD"));
    form_.add_value(kRowProfile, tr("Console profile"), tr("Current console user"))
        .description = tr(tr(
        "Sources, favorites, history and paired phones belong to the console user who opened the "
        "app."));
    form_.add_header(tr("PARENTAL CONTROLS"));
    form_.add_toggle(kRowHideAdult, tr("Masquer les contenus adultes (+18)"), settings.hide_adult)
        .description = tr("Filtre les catégories et contenus adultes dans toute l'application.");
    form_.add_value(kRowParentState, tr("Protection"), "");
    form_.add_action(kRowParentPin, tr("Set or change parent PIN"));
    form_.add_action(kRowParentUnlock, tr("Unlock parental controls"));
    form_.add_action(kRowParentLock, tr("Lock parental controls now"));
    form_.add_action(kRowKids, tr("Toggle kids-only mode")).description =
        tr("Only Kids categories and categories you approve. Provider labels should be reviewed.");
    form_.add_action(kRowRemovePin, tr("Remove parent PIN"));
    form_
        .add_choice(kRowAllowance, tr("Daily viewing-session allowance"),
                    {tr("Off"), tr("15 minutes"), tr("30 minutes"), tr("60 minutes"),
                     tr("90 minutes"), tr("120 minutes"), tr("180 minutes")},
                    0)
        .description =
        tr("Kids mode: includes pauses, buffering and previews. Multiview counts once.");
    form_.add_choice(kRowBedtime, tr("Bedtime"), clock_choices(true), 0);
    form_.add_choice(kRowWake, tr("Wake and daily reset"), clock_choices(false), 12).description =
        tr("Console local time. Viewing is blocked from bedtime until wake time.");
    form_.add_value(kRowViewingRemaining, tr("Viewing time left"), "");
    form_.add_value(kRowViewingClock, tr("Console clock"), "");
    form_.add_header(tr("BACKUP AND RESTORE"));
    form_.add_action(kRowBackup, tr("Back up to USB"));
    form_.add_action(kRowRestore, tr("Restore from USB"));
    form_.add_action(kRowShare, tr("Share with another console"));
    form_.add_header(tr("APPEARANCE AND ACCESSIBILITY"));
    form_
        .add_choice(kRowLanguage, tr("Interface language"),
                    {tr("System language"), "English", "Español", "Français", "Deutsch", "Italiano",
                     "Português", "Nederlands", "العربية", "עברית", "日本語", "中文", "Русский",
                     "Polski", "Türkçe"},
                    settings.interface_language)
        .description = tr("Restart to apply language");
    form_.add_choice(kRowTheme, tr("Theme"),
                     {tr("Vice Sunset"), tr("Tropical"), tr("Zen Forêt"), tr("Chill Lo-Fi"),
                      tr("Aurore"), tr("Noir OLED"), tr("Obsidian Or"), tr("Cinéma Rouge")},
                     settings.theme);
    form_.add_toggle(kRowLargeText, tr("Larger text"), settings.larger_text).description =
        tr("25% larger text. Takes effect the next time the menu opens.");
    form_.add_toggle(kRowContrast, tr("High contrast"), settings.high_contrast);
    form_
        .add_choice(kRowScreensaver, tr("Screensaver"),
                    {tr("Off"), tr("1 minute"), tr("5 minutes"), tr("10 minutes")},
                    settings.screensaver_minutes == 0    ? 0
                    : settings.screensaver_minutes == 1  ? 1
                    : settings.screensaver_minutes == 10 ? 3
                                                         : 2)
        .description =
        tr("Blacks out idle menus and paused video. Any button wakes without acting.");
    form_.set_bounds(kSettingsPanel.inset(22.0f));
    // The viewer's switch; a debug build or a scripted run keeps its own.
    diag::set_enabled(settings.diagnostics);
    form_.set_focus(0);
    const bool needs_language_prompt = !settings.language_chosen;
    if (needs_language_prompt)
    {
        language_open_ = true;
        language_first_launch_ = true;
        language_choice_ = -1;
        if (settings.language_chosen)
        {
            for (int i = 0; i < kQuickLanguageCount; ++i)
                if (kQuickLanguages[i] == settings.interface_language)
                    language_choice_ = i;
        }
        if (language_choice_ < 0)
        {
            language_choice_ = 0; // Default highlight: English
            const std::string_view active_lang = interface_language();
            if (active_lang == "fr")
                language_choice_ = 1;
            else if (active_lang == "es")
                language_choice_ = 2;
            else if (active_lang == "pt")
                language_choice_ = 3;
            else if (active_lang == "de")
                language_choice_ = 4;
            else if (active_lang == "it")
                language_choice_ = 5;
            else if (active_lang == "nl")
                language_choice_ = 6;
            else if (active_lang == "ar")
                language_choice_ = 7;
            else if (active_lang == "ja")
                language_choice_ = 8;
            else if (active_lang == "zh")
                language_choice_ = 9;
            else if (active_lang == "ru")
                language_choice_ = 10;
            else if (active_lang == "pl")
                language_choice_ = 11;
            else if (active_lang == "tr")
                language_choice_ = 12;
        }
        set_interface_language(static_cast<unsigned>(kQuickLanguages[language_choice_]));
        tabs_.set_tabs({{tr("Accueil")},{tr("TV en direct")},{tr("Films")},{tr("Séries")},{tr("Ma liste")},{tr("Sources")},{tr("Paramètres")}});
    }
    form_top_ = form_.focus();
    form_.focus_row(kRowMotion);

    failure_.style.theme = theme;
    failure_.style.width = 860.0f;
    failure_.style.body_lines = 5;
    failure_.style.scrim_color = tone::night;
    storage_dialog_.style = failure_.style;
    storage_dialog_.style.body_lines = 8;

    lean_.snap(tone::ember);
    lean_dark_.snap(tone::wine);
    tab_changed();
}

bool App::take_settings_changed()
{
    return std::exchange(settings_changed_, false);
}

void App::set_volume(int volume)
{
    shared_.settings.volume = std::clamp(volume, 0, 100);
    form_.set_slider(kRowVolume, static_cast<float>(shared_.settings.volume));
}

void App::set_audio_normalization(bool enabled)
{
    shared_.settings.audio_normalization = enabled;
    form_.set_toggle(kRowAudioNormalization, enabled);
}

void App::set_audio_surround(bool enabled)
{
    shared_.settings.audio_surround = enabled;
    form_.set_choice(kRowAudioOutput, enabled ? 1 : 0);
}

void App::set_stats_line(bool always)
{
    shared_.settings.stats_line = always;
    form_.set_toggle(kRowStatsLine, always);
}

void App::set_profile_name(std::string name)
{
    form_.set_value_text(kRowProfile, name.empty() ? tr("Current console user") : std::move(name));
}

void App::remote_notice(const char *message)
{
    diag::event("notice \"%s\"", message != nullptr ? message : "");
    shared_.toasts.push(ui::StatusKind::info, message);
}

void App::phone_connected()
{
    diag::event("phone connected (pairing screen %s)", pairing_open_ ? "open" : "closed");
    if (std::exchange(pairing_open_, false))
        remote_notice(tr("Phone connected"));
}

void App::open_storage(StorageAction action, ui::Feedback &feedback)
{
    if (action != StorageAction::report && !shared_.model.require_parent())
        return;
    usb_drives_ = usb_drives(usb_root_);
    if (usb_drives_.empty())
    {
        remote_notice(tr("Connect a readable USB drive, then try again."));
        return;
    }
    storage_action_ = action;
    usb_choice_ = 0;
    storage_question(feedback);
}

void App::storage_question(ui::Feedback &feedback)
{
    const bool restore = storage_action_ == StorageAction::restore;
    const bool report = storage_action_ == StorageAction::report;
    ui::DialogContent content;
    content.title = restore  ? tr("Restore from USB?")
                    : report ? tr("Export failure report?")
                             : tr("Back up to USB?");
    content.body = tr("Drive: ") + usb_drives_[usb_choice_] + "\n";
    content.body +=
        restore ? tr("ProsperoTV-backup.sqlite3 will replace this profile's sources, favorites and "
                     "settings.")
        : report
            ? tr("Saves ProsperoTV-failure.txt. Account details and stream addresses are excluded.")
            : tr("Saves ProsperoTV-backup.sqlite3, replacing any previous backup on this drive. It "
                 "contains your provider passwords: keep the drive private.");
    content.buttons = {{tr("Cancel")}};
    if (usb_drives_.size() > 1)
        content.buttons.push_back({tr("Next drive")});
    content.buttons.push_back({restore  ? tr("Restore")
                               : report ? tr("Export")
                                        : tr("Back up"),
                               ui::ButtonKind::primary, restore});
    storage_dialog_.open(std::move(content), feedback);
}

void App::set_pairing_info(std::string url, std::string code, unsigned seconds, unsigned phones)
{
    if (pair_url_ != url)
    {
        pair_url_ = std::move(url);
        pair_qr_.clear();
        pair_qr_size_ = 0;
        uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(8)];
        uint8_t temporary[sizeof(qr)];
        if (!pair_url_.empty() &&
            qrcodegen_encodeText(pair_url_.c_str(), temporary, qr, qrcodegen_Ecc_MEDIUM, 1, 8,
                                 qrcodegen_Mask_AUTO, true))
        {
            pair_qr_size_ = qrcodegen_getSize(qr);
            for (int y = 0; y < pair_qr_size_; ++y)
                for (int x = 0; x < pair_qr_size_; ++x)
                    pair_qr_.push_back(qrcodegen_getModule(qr, x, y));
        }
    }
    pair_code_ = std::move(code);
    pair_seconds_ = seconds;
    form_.set_value_text(kRowPhones, std::to_string(phones));
    form_.set_disabled(kRowForgetPhones, phones == 0);
}

void App::sync_license_qr()
{
    const char *lang = interface_language();
    const std::string lang_str = (lang && *lang) ? std::string(lang) : std::string("en");

    // 1. Portal / License QR code
    std::string target = !license_.qr_url.empty() ? license_.qr_url : license_.portal_url;
    if (target.empty())
        target = "https://panel.apazplayer.com/portal";
    if (!target.empty())
    {
        const std::size_t lp = target.find("lang=");
        if (lp != std::string::npos)
        {
            const std::size_t end = target.find('&', lp);
            target.replace(lp + 5,
                           end == std::string::npos ? std::string::npos : end - (lp + 5),
                           lang_str);
        }
        else
        {
            target += (target.find('?') == std::string::npos ? "?lang=" : "&lang=");
            target += lang_str;
        }
    }
    if (target != license_qr_url_)
    {
        license_qr_url_ = target;
        license_qr_.clear();
        license_qr_size_ = 0;
        if (!target.empty())
        {
            uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(14)];
            uint8_t temp[sizeof(qr)];
            bool encoded = qrcodegen_encodeText(target.c_str(), temp, qr, qrcodegen_Ecc_LOW, 1, 14,
                                                qrcodegen_Mask_AUTO, true);
            if (!encoded && !license_.portal_url.empty() && target != license_.portal_url)
            {
                encoded = qrcodegen_encodeText(license_.portal_url.c_str(), temp, qr,
                                               qrcodegen_Ecc_LOW, 1, 14, qrcodegen_Mask_AUTO, true);
            }
            if (encoded)
            {
                license_qr_size_ = qrcodegen_getSize(qr);
                license_qr_.resize(static_cast<std::size_t>(license_qr_size_ * license_qr_size_));
                for (int y = 0; y < license_qr_size_; ++y)
                    for (int x = 0; x < license_qr_size_; ++x)
                        license_qr_[static_cast<std::size_t>(y * license_qr_size_ + x)] =
                            qrcodegen_getModule(qr, x, y);
            }
        }
    }

    // 2. Member Area / Free 1-Year activation QR code (short /v/<code> URL for fast couch scanning)
    std::string member_target;
    if (!license_.member_code.empty())
    {
        member_target = "https://panel.apazplayer.com/v/" + license_.member_code + "?l=" + lang_str;
    }
    else
    {
        member_target = "https://panel.apazplayer.com/support?lang=" + lang_str;
    }
    if (member_target != member_qr_url_)
    {
        member_qr_url_ = member_target;
        member_qr_.clear();
        member_qr_size_ = 0;
        uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(14)];
        uint8_t temp[sizeof(qr)];
        if (qrcodegen_encodeText(member_target.c_str(), temp, qr, qrcodegen_Ecc_MEDIUM, 1, 14,
                                 qrcodegen_Mask_AUTO, true) ||
            qrcodegen_encodeText(member_target.c_str(), temp, qr, qrcodegen_Ecc_LOW, 1, 14,
                                 qrcodegen_Mask_AUTO, true))
        {
            member_qr_size_ = qrcodegen_getSize(qr);
            member_qr_.resize(static_cast<std::size_t>(member_qr_size_ * member_qr_size_));
            for (int y = 0; y < member_qr_size_; ++y)
                for (int x = 0; x < member_qr_size_; ++x)
                    member_qr_[static_cast<std::size_t>(y * member_qr_size_ + x)] =
                        qrcodegen_getModule(qr, x, y);
        }
    }

    shared_.license_ready = license_.ready;
    shared_.license_is_paid =
        (license_.status == "active_1y" || license_.status == "active_lifetime");
    shared_.member_code = license_.member_code;
    if (member_qr_size_ > 0 && !member_qr_.empty())
    {
        shared_.member_qr = member_qr_;
        shared_.member_qr_size = member_qr_size_;
    }
    else
    {
        shared_.member_qr = license_qr_;
        shared_.member_qr_size = license_qr_size_;
    }
}

void App::draw_license(ui::Canvas &canvas) const
{
    auto &list = canvas.list;
    const auto &fonts = canvas.fonts;
    const auto &theme = shared_.theme;
    list.rounded_rect({0, 0, kWidth, kHeight}, 0, tone::night.with_alpha(0.92f));
    draw_glass(canvas, theme, {160, 120, 1600, 840}, 28);

    const bool blocking = license_.ready && !license_.usable;
    const bool storage_blocked = license_.status == "storage_unavailable";
    const bool long_offer =
        license_.status == "trial" && (license_.offer_claimed || license_.days_remaining > 30);
    const std::string heading =
        storage_blocked
            ? tr("Acces systeme indisponible")
            : (blocking
                   ? tr("Prolongez votre essai depuis votre téléphone")
                   : (license_.status == "active_lifetime"
                          ? tr("ApazPlayer - Licence A vie active")
                          : (license_.status == "active_1y"
                                 ? tr("ApazPlayer - Licence 1 An active")
                                 : tr("Ajoutez votre playlist en 30 secondes"))));
    ui::text(list, fonts.display, heading, 220, 200, 44, theme.text);

    std::string sub;
    if (storage_blocked)
        sub = tr("Impossible d'acceder au stockage persistant (/data/apazplayer). Aucun nouvel identifiant n'a ete cree.");
    else if (blocking)
        sub = tr("Votre periode d'essai est terminee. Scannez ce QR code pour continuer sur votre PS5.");
    else if (license_.status == "trial")
        sub = tr("Scannez ce QR code avec votre téléphone pour coller votre lien M3U ou Xtream.");
    else
        sub = tr("Gérez vos playlists M3U et Xtream depuis votre téléphone.");
    ui::text(list, fonts.regular, sub, 220, 248, 22, theme.text_muted);

    if (storage_blocked)
    {
        const Rect info_card{220, 310, 1480, 380};
        list.bordered_rect(info_card, 24, tone::night.with_alpha(0.60f), 1.5f,
                           Color::rgb(0xfb7185).with_alpha(0.65f));
        const struct StorageStep
        {
            const char *num;
            const char *title;
            const char *desc;
        } steps[3] = {
            {"1", "Verifiez votre jailbreak / acces systeme",
             "Assurez-vous que votre environnement est bien charge apres le demarrage de la PS5."},
            {"2", "Fermez completement ApazPlayer et relancez-la",
             "Votre licence et vos playlists restent conservees dans /data/apazplayer."},
            {"3", "Evitez de desinstaller l'application",
             "Un lancement en mode sandbox ne permet pas de relire votre identifiant existant."},
        };
        float sy = 362.0f;
        for (int i = 0; i < 3; ++i)
        {
            list.bordered_rect({276.0f, sy, 46.0f, 46.0f}, 23.0f,
                               Color::rgb(0x4c1d2c).with_alpha(0.9f), 1.5f,
                               Color::rgb(0xfb7185).with_alpha(0.8f));
            ui::text(list, fonts.semibold, steps[i].num, 292.0f, sy + 31.0f, 22.0f,
                     Color::rgb(0xfb7185));
            ui::text(list, fonts.semibold, tr(steps[i].title), 344.0f, sy + 20.0f, 23.0f,
                     theme.text);
            ui::text(list, fonts.regular, tr(steps[i].desc), 344.0f, sy + 50.0f, 19.0f,
                     theme.text_muted);
            sy += 102.0f;
        }
        if (!license_.error.empty())
            ui::text(list, fonts.regular, tr(license_.error.c_str()), 220, 816, 21,
                     Color::rgb(0xfb7185));
        const ui::Hint hints_storage[] = {{ui::Button::cross, tr("Fermez et relancez l'application")}};
        ui::HintLayout layout;
        layout.size = 34.0f;
        layout.text_size = 24.0f;
        layout.font = &fonts.semibold;
        layout.cy = 894.0f;
        draw_hint_row(list, fonts, hints_storage, 1, 220, 1400, layout);
        return;
    }

    // Top-right pill badge: discreet playlist-first pill
    const std::string top_pill =
        (blocking || license_.status == "trial")
            ? tr("1 SCAN = AJOUT RAPIDE")
            : tr("1 SCAN = TOUT GERER");
    const float top_pill_w = std::clamp(fonts.semibold.measure(top_pill, 17.0f) + 44.0f, 220.0f, 360.0f);
    const Rect top_pill_rect{1700.0f - top_pill_w, 168.0f, top_pill_w, 42.0f};
    list.bordered_rect(top_pill_rect, 21.0f, Color::rgb(0x122d4c).with_alpha(0.85f), 1.5f,
                       tone::accent.with_alpha(0.65f));
    ui::text(list, fonts.semibold, top_pill, top_pill_rect.x + 22.0f, top_pill_rect.y + 27.0f,
             17.0f, tone::accent);

    // Helper to draw an un-mirrored QR code even when RTL (Arabic) is active
    const auto draw_qr_box = [&](const std::vector<bool> &modules, int qsize, float left, float top,
                                 float max_px)
    {
        if (qsize <= 0 || modules.empty())
            return;
        const float cell = std::floor(max_px / (qsize + 6));
        const float size = cell * (qsize + 6);
        const float offset = std::floor((max_px - size) * 0.5f);
        const float rtl_w = list.rtl_width();
        const float qr_left = rtl_w > 0.0f ? (rtl_w - (left + offset + size)) : (left + offset);
        gfx::ScopedRtl ltr(list, 0.0f);
        list.rounded_rect({qr_left, top + offset, size, size}, 16, Color::rgb(0xffffff));
        for (int y = 0; y < qsize; ++y)
            for (int x = 0; x < qsize; ++x)
                if (modules[static_cast<std::size_t>(y * qsize + x)])
                    list.rounded_rect({qr_left + (x + 3) * cell, top + offset + (y + 3) * cell, cell, cell},
                                      0, Color::rgb(0x000000));
    };

    // --- LEFT HERO CARD: Single Unified Member & Activation QR Code ---
    const Rect qr_card{220, 294, 548, 526};
    list.bordered_rect(qr_card, 24, tone::accent.with_alpha(0.08f), 2.0f,
                       tone::accent.with_alpha(0.75f));

    const std::string qr_badge = tr("AJOUTER MA PLAYLIST");
    const float qr_badge_w = std::clamp(fonts.semibold.measure(qr_badge, 17.0f) + 44.0f, 260.0f, 480.0f);
    const float qr_badge_x = qr_card.x + (qr_card.w - qr_badge_w) * 0.5f;
    list.rounded_rect({qr_badge_x, 322, qr_badge_w, 40}, 20, tone::accent);
    ui::text(list, fonts.semibold, qr_badge, qr_badge_x + 22.0f, 348, 17, Color::rgb(0x041322));

    // Prefer short direct URL (/v/<code>) with fallback to license_qr_
    const bool use_member_qr = member_qr_size_ > 0 && !member_qr_.empty();
    draw_qr_box(use_member_qr ? member_qr_ : license_qr_,
                use_member_qr ? member_qr_size_ : license_qr_size_,
                qr_card.x + (qr_card.w - 364.0f) * 0.5f, 384.0f, 364.0f);

    const std::string url_label = !license_.member_code.empty()
                                      ? ("panel.apazplayer.com/v/" + license_.member_code)
                                      : std::string("panel.apazplayer.com");
    const float url_w = fonts.mono.measure(url_label, 19.0f);
    ui::text(list, fonts.mono, url_label, qr_card.x + (qr_card.w - url_w) * 0.5f, 790, 19,
             tone::accent);

    // --- RIGHT TOP CARD: Discreet Pairing Code + MAC / Device Key ---
    const Rect id_card{804, 294, 896, 198};
    list.bordered_rect(id_card, 24, tone::night.with_alpha(0.60f), 1.5f, theme.outline);

    ui::text(list, fonts.semibold, tr("CODE DE CONNEXION"), 844, 338, 16, theme.text_muted);
    ui::text(list, fonts.mono,
             license_.member_code.empty() ? "..." : license_.member_code, 844, 396, 40,
             tone::accent);
    ui::text(list, fonts.regular, tr("Connexion directe en 1 scan"), 844, 452, 18, theme.text_muted);

    // Vertical separator inside ID card
    list.rounded_rect({1242, 326, 2, 134}, 1, theme.outline);

    ui::text(list, fonts.semibold, tr("ADRESSE MAC"), 1278, 342, 15, theme.text_muted);
    ui::text(list, fonts.mono,
             license_.mac_address.empty() ? "..." : license_.mac_address, 1278, 380, 24,
             theme.text_muted);
    ui::text(list, fonts.semibold, tr("DEVICE KEY"), 1278, 442, 15, theme.text_muted);
    ui::text(list, fonts.mono,
             license_.device_key.empty() ? "------" : license_.device_key, 1418, 444, 24,
             theme.text_muted);

    // --- RIGHT BOTTOM CARD: 3 Simple Playlist-First Steps ---
    const Rect steps_card{804, 520, 896, 300};
    list.bordered_rect(steps_card, 24, tone::night.with_alpha(0.55f), 1.5f, theme.outline);

    const struct StepItem {
        const char *num;
        const char *title;
        const char *desc;
    } steps[3] = {
        {"1", "Scannez le QR code avec votre téléphone",
         "Ouvrez la page sécurisée directement depuis l'appareil photo."},
        {"2", "Ajoutez votre playlist M3U ou Xtream",
         "Collez votre lien en quelques secondes, sans rien taper à la manette."},
        {"3", "Actualisez dans Sources pour regarder",
         "Vos chaînes, films et séries s'affichent automatiquement."},
    };

    float sy = 556.0f;
    for (int i = 0; i < 3; ++i)
    {
        list.bordered_rect({840.0f, sy, 46.0f, 46.0f}, 23.0f,
                           Color::rgb(0x18416c).with_alpha(0.9f), 1.5f,
                           tone::accent.with_alpha(0.8f));
        ui::text(list, fonts.semibold, steps[i].num, 856.0f, sy + 31.0f, 22.0f, tone::accent);
        ui::text(list, fonts.semibold, tr(steps[i].title), 908.0f, sy + 20.0f, 22.0f, theme.text);
        ui::text(list, fonts.regular, tr(steps[i].desc), 908.0f, sy + 49.0f, 18.0f, theme.text_muted);
        sy += 86.0f;
    }

    // Status line (refreshing / error) — only show refreshing indicator on initial load or while blocked
    if (license_.refreshing && (!license_.ready || !license_.usable))
        ui::text(list, fonts.semibold, tr("Verification de la licence en cours..."), 220, 836, 21,
                 tone::accent);
    else if (!license_.error.empty())
        ui::text(list, fonts.regular, tr(license_.error.c_str()), 220, 836, 21, Color::rgb(0xfb7185));

    const ui::Hint hints_blocking[] = {{ui::Button::cross, tr("J'ai active - Actualiser")}};
    const ui::Hint hints_usable[] = {
        {ui::Button::cross,
         (license_.status == "trial" && !long_offer) ? tr("Continuer l'essai") : tr("Continuer")},
        {ui::Button::triangle, tr("Synchroniser playlists / Actualiser")}};
    ui::HintLayout layout;
    layout.size = 34.0f;
    layout.text_size = 24.0f;
    layout.font = &fonts.semibold;
    layout.cy = 894.0f;
    if (blocking)
        draw_hint_row(list, fonts, hints_blocking, 1, 220, 1400, layout);
    else
        draw_hint_row(list, fonts, hints_usable, 2, 220, 1400, layout);
}

void App::sync_trakt_qr()
{
    const std::string target =
        trakt_.verification_url.empty() ? std::string("https://trakt.tv/activate")
                                        : trakt_.verification_url;
    if (target == trakt_qr_url_ && trakt_qr_size_ > 0)
        return;
    trakt_qr_url_ = target;
    trakt_qr_.clear();
    trakt_qr_size_ = 0;
    std::uint8_t temporary[qrcodegen_BUFFER_LEN_FOR_VERSION(8)]{};
    std::uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(8)]{};
    if (qrcodegen_encodeText(target.c_str(), temporary, qr, qrcodegen_Ecc_MEDIUM, 1, 8,
                             qrcodegen_Mask_AUTO, true))
    {
        trakt_qr_size_ = qrcodegen_getSize(qr);
        for (int y = 0; y < trakt_qr_size_; ++y)
            for (int x = 0; x < trakt_qr_size_; ++x)
                trakt_qr_.push_back(qrcodegen_getModule(qr, x, y));
    }
}

void App::draw_trakt(ui::Canvas &canvas) const
{
    auto &list = canvas.list;
    const auto &fonts = canvas.fonts;
    const auto &theme = shared_.theme;
    list.rounded_rect({0, 0, kWidth, kHeight}, 0, tone::night.with_alpha(0.88f));
    draw_glass(canvas, theme, {300, 170, 1320, 730}, 28);
    ui::text(list, fonts.display, tr("Trakt.tv"), 380, 255, 54, theme.text);
    ui::text(list, fonts.regular,
             tr("Synchronisez automatiquement votre historique VOD entre vos appareils."), 380, 305,
             25, theme.text_muted);

    if (trakt_.status == platform::TraktStatus::connected)
    {
        const std::string label =
            tr("Connecté : @") + (trakt_.username.empty() ? std::string("Trakt") : trakt_.username);
        ui::text(list, fonts.semibold, label, 380, 440, 42, tone::accent);
        ui::text(list, fonts.regular,
                 tr("Vos films et épisodes regardés sont synchronisés automatiquement avec Trakt."),
                 380, 510, 27, theme.text_muted);
        const ui::Hint actions[] = {{ui::Button::cross, tr("Déconnecter")},
                                    {ui::Button::circle, tr("Fermer")}};
        ui::HintLayout layout;
        layout.size = 36.0f;
        layout.text_size = 26.0f;
        layout.font = &fonts.semibold;
        layout.cy = 795.0f;
        draw_hint_row(list, fonts, actions, 2, 380, 1180, layout);
        return;
    }

    if (trakt_.status == platform::TraktStatus::awaiting_code && !trakt_.user_code.empty())
    {
        if (trakt_qr_size_ > 0)
        {
            const float cell = std::floor(380.0f / (trakt_qr_size_ + 8));
            const float size = cell * (trakt_qr_size_ + 8);
            const float left = 380.0f, top = 355.0f;
            const float rtl_w = list.rtl_width();
            const float qr_left = rtl_w > 0.0f ? (rtl_w - (left + size)) : left;
            gfx::ScopedRtl ltr(list, 0.0f);
            list.rounded_rect({qr_left, top, size, size}, 0, Color::rgb(0xffffff));
            for (int y = 0; y < trakt_qr_size_; ++y)
                for (int x = 0; x < trakt_qr_size_; ++x)
                    if (trakt_qr_[static_cast<size_t>(y * trakt_qr_size_ + x)])
                        list.rounded_rect(
                            {qr_left + (x + 4) * cell, top + (y + 4) * cell, cell, cell}, 0,
                            Color::rgb(0x000000));
        }
        ui::text(list, fonts.semibold, tr("1. Scannez ou ouvrez sur votre téléphone"), 825, 390,
                 30, theme.text);
        ui::text(list, fonts.regular,
                 trakt_.verification_url.empty() ? std::string("https://trakt.tv/activate")
                                                 : trakt_.verification_url,
                 825, 442, 28, theme.text_muted);
        ui::text(list, fonts.semibold, tr("2. Entrez ce code d’activation"), 825, 520, 30,
                 theme.text);
        ui::text(list, fonts.mono, trakt_.user_code, 825, 625, 78, tone::accent);
        ui::text(list, fonts.regular, tr("En attente de validation sur Trakt…"), 825, 690, 26,
                 theme.text_muted);
    }
    else if (trakt_.status == platform::TraktStatus::starting)
    {
        ui::text(list, fonts.semibold, tr("Connexion à Trakt en cours…"), 380, 470, 34, theme.text);
        list.arc(kWidth / 2, 560, 22, 4, shared_.clock * 4, 2.2f, tone::accent);
    }
    else
    {
        const std::string msg = trakt_.status == platform::TraktStatus::error &&
                                        !trakt_.error.empty()
                                    ? trakt_.error
                                    : tr("Aucun compte Trakt connecté.");
        ui::text(list, fonts.semibold, msg, 380, 450, 34,
                 trakt_.status == platform::TraktStatus::error ? tone::accent : theme.text);
        ui::text(list, fonts.regular,
                 tr("Un code court s’affichera à l’écran : aucun mot de passe à taper sur PS5."),
                 380, 515, 26, theme.text_muted);
        const ui::Hint retry[] = {{ui::Button::cross, tr("Connecter Trakt")}};
        ui::HintLayout layout;
        layout.size = 36.0f;
        layout.text_size = 26.0f;
        layout.font = &fonts.semibold;
        layout.cy = 610.0f;
        draw_hint_row(list, fonts, retry, 1, 380, 900, layout);
    }

    const ui::Hint close[] = {{ui::Button::circle, tr("Close")}};
    ui::HintLayout layout;
    layout.size = 34.0f;
    layout.text_size = 24.0f;
    layout.font = &fonts.semibold;
    layout.cy = 815.0f;
    draw_hint_row(list, fonts, close, 1, 1340, 240, layout);
    ui::text(list, fonts.regular,
             "ApazPlayer uses Trakt but is not endorsed or certified by Trakt", 380, 815, 20,
             theme.text_muted);
}

void App::draw_pairing(ui::Canvas &canvas) const
{
    auto &list = canvas.list;
    const auto &fonts = canvas.fonts;
    const auto &theme = shared_.theme;
    list.rounded_rect({0, 0, kWidth, kHeight}, 0, tone::night.with_alpha(0.88f));
    draw_glass(canvas, theme, {300, 170, 1320, 730}, 28);
    ui::text(list, fonts.display, tr("Pair a phone"), 380, 255, 54, theme.text);
    ui::text(list, fonts.regular, tr("Use the same Wi-Fi as your PS5."), 380, 305, 26,
             theme.text_muted);
    if (pair_qr_size_ > 0)
    {
        const float cell = std::floor(380.0f / (pair_qr_size_ + 8));
        const float size = cell * (pair_qr_size_ + 8);
        const float left = 380.0f, top = 350.0f;
        const float rtl_w = list.rtl_width();
        const float qr_left = rtl_w > 0.0f ? (rtl_w - (left + size)) : left;
        gfx::ScopedRtl ltr(list, 0.0f);
        list.rounded_rect({qr_left, top, size, size}, 0, Color::rgb(0xffffff));
        for (int y = 0; y < pair_qr_size_; ++y)
            for (int x = 0; x < pair_qr_size_; ++x)
                if (pair_qr_[static_cast<size_t>(y * pair_qr_size_ + x)])
                    list.rounded_rect({qr_left + (x + 4) * cell, top + (y + 4) * cell, cell, cell},
                                      0, Color::rgb(0x000000));
    }
    ui::text(list, fonts.semibold, tr("1. Scan to open the remote"), 825, 390, 30, theme.text);
    ui::text(list, fonts.regular, pair_url_.empty() ? tr("Remote unavailable") : pair_url_, 825,
             442, 28, theme.text_muted);
    ui::text(list, fonts.semibold, tr("2. Enter this code on your phone"), 825, 515, 30,
             theme.text);
    if (!pair_code_.empty())
    {
        ui::text(list, fonts.mono, pair_code_, 825, 620, 78, tone::accent);
        ui::text(list, fonts.regular,
                 tr("Expires in ") + std::to_string(pair_seconds_) + tr(" seconds"), 825, 680, 26,
                 theme.text_muted);
    }
    else
    {
        ui::text(list, fonts.semibold, tr("Code expired or unavailable"), 825, 602, 28,
                 tone::accent);
        const ui::Hint renew[] = {{ui::Button::cross, tr("New code")}};
        ui::HintLayout layout;
        layout.size = 36.0f;
        layout.text_size = 26.0f;
        layout.cy = 643.0f;
        draw_hint_row(list, fonts, renew, 1, 825, 755, layout);
    }
    ui::text(list, fonts.regular, tr("Your browser reconnects automatically on future visits."),
             380, 800, 26, theme.text_muted);
    const ui::Hint close[] = {{ui::Button::circle, tr("Close")}};
    ui::HintLayout layout;
    layout.size = 34.0f;
    layout.text_size = 24.0f;
    layout.font = &fonts.semibold;
    layout.cy = 842.0f;
    draw_hint_row(list, fonts, close, 1, 1580, 1200, layout, true);
}

void App::show_tab(int index, bool glide)
{
    if(index==current_page_)return;
    current_page_=index;
    for(int i=0;i<7;++i)if(kNavigation[i]==index)tabs_.set_active(i,!glide);
    tab_changed();
}
void App::nav_changed()
{
    current_page_=kNavigation[std::clamp(tabs_.active(),0,6)];
    tab_changed();
}

void App::tab_changed()
{
    if (!vod_page())
        shared_.model.set_vod_overview(false);
    shared_.model.view.tab = current_page_;
    diag::event("tab %s", kTabNames[std::clamp(current_page_, 0, kTabCount - 1)]);
    page_age_ = 0.0f;
    switch (current_page_)
    {
    case kHome:
        home_.enter(false);
        break;
    case kLive:
        live_.enter();
        break;
    case kFavorites:
        home_.enter(true);
        break;
    case kSources:
        sources_.enter();
        if (license_.usable && !license_.refreshing)
            platform::license_refresh();
        break;
    case kVod:
    case kSeries:
        vod_.enter_kind(current_page_ == kSeries ? VodKind::series : VodKind::movies);
        break;
    case kAbout:
        legal_open_=false;
        break;
    case kCategories:
        categories_.update();
        break;
    case kSettings:
        settings_advanced_=false;settings_focus_=0;settings_theme_focus_=shared_.settings.theme;
        form_.enter();
        break;
    default:
        break;
    }
}

bool App::screen_at_top() const
{
    switch (current_page_)
    {
    case kHome:
        return home_.at_top();
    case kLive:
        return live_.at_top();
    case kFavorites:
        return home_.saved_at_top();
    case kVod:
    case kSeries:
        return vod_.at_top();
    case kSources:
        return source_hub_.at_top();
    case kCategories:
        return categories_.at_top();
    case kSettings:
        if (settings_advanced_)
            return form_.focus() <= form_top_;
        if (settings_focus_ != 0)
            return false;
        return settings_theme_focus_ == 4 || settings_theme_focus_ == 5 ||
               settings_theme_focus_ == 6 || settings_theme_focus_ == 7;
    default:
        return true;
    }
}

void App::focus_tabs(bool focused, ui::Feedback &feedback)
{
    tabs_focused_ = focused;
    search_focused_ = false;
    tabs_.set_focused(focused);
    feedback.play(audio::Cue::focus, focused ? 1.03f : 0.97f);
}

void App::open_search(ui::Feedback &feedback)
{
    focus_tabs(false, feedback);
    search_.open(feedback);
}

// The TV remote has no L1, R1 or Triangle: arrows reach the tabs and search.
void App::handle_tabs(const InputFrame &input, ui::Feedback &feedback)
{
    if (search_focused_)
    {
        if (input.is_pressed(Action::confirm))
        {
            if (shortcut_ == 0)
            {
                focus_tabs(false, feedback);
                license_open_ = true;
                platform::license_refresh();
            }
            else if (shortcut_ == 1)
                open_search(feedback);
            else
            {
                focus_tabs(false, feedback);
                show_tab(kCategories, true);
            }
        }
        else if (input.nav == Direction::left && shortcut_ > 0)
        {
            --shortcut_;
            feedback.play(audio::Cue::focus);
        }
        else if (input.nav == Direction::right && shortcut_ < 2)
        {
            ++shortcut_;
            feedback.play(audio::Cue::focus);
        }
        else if (input.nav == Direction::left)
        {
            search_focused_ = false;
            tabs_.set_focused(true);
            feedback.play(audio::Cue::focus);
        }
        else if (input.nav == Direction::down || input.is_pressed(Action::back))
            focus_tabs(false, feedback);
        else if (input.nav == Direction::right && !input.nav_repeat)
            feedback.play(audio::Cue::error, 1.0f, 0.0f, 0.6f);
        return;
    }
    if (input.nav == Direction::right && current_page_ == kSettings)
    {
        if (!input.nav_repeat)
        {
            search_focused_ = true;
            shortcut_ = 0;
            tabs_.set_focused(false);
            feedback.play(audio::Cue::focus);
        }
        return;
    }
    if (input.nav == Direction::left || input.nav == Direction::right)
    {
        shared_.model.cancel_home_play();
        if (tabs_.handle(input, feedback) == ui::Event::changed)
            nav_changed();
        return;
    }
    if (input.nav == Direction::down || input.is_pressed(Action::confirm) ||
        input.is_pressed(Action::back))
        focus_tabs(false, feedback);
}

void App::refresh(ui::Feedback &feedback)
{
    if (vod_page())
    {
        vod_.refresh();
        feedback.play(audio::Cue::select);
        return;
    }
    Model &model = shared_.model;
    if (model.refreshing())
    {
        feedback.play(audio::Cue::error, 1.0f, 0.0f, 0.6f);
        shared_.toasts.push(ui::StatusKind::info, tr("The channel list is already being updated"));
        return;
    }
    feedback.play(audio::Cue::select);
    model.refresh();
    if (model.refreshing())
        shared_.toasts.push(ui::StatusKind::info, tr("Updating the channel list"),
                            tr("You can keep browsing while it downloads."));
}

void App::open_failure(ui::Feedback &feedback)
{
    const PlaybackFailure *failure = shared_.model.failure();
    if (failure == nullptr)
        return;
    iptv::Channel named;
    named.name = failure->channel_name;
    ui::DialogContent content;
    content.icon = ui::StatusKind::danger;
    content.title = tr("Couldn't open ") + shown_name(shared_.fonts, named);
    content.body = tr(failure->reason.c_str());
    diag::event("failure dialog: \"%s\" attempts=%u retry=%d reason=\"%s\"",
                failure->channel_name.c_str(), failure->attempts, failure->can_retry ? 1 : 0,
                failure->reason.c_str());
    if (failure->attempts > 1)
        content.body +=
            "\nAll " + group_digits(failure->attempts) + tr(" of its addresses were tried.");
    if (failure->can_retry)
        content.buttons = {{tr("Try again"), ui::ButtonKind::primary},
                           {tr("Back to the channels")}};
    else
        content.buttons = {{tr("Back to the channels"), ui::ButtonKind::primary}};
    failure_.open(std::move(content), feedback);
}

void App::apply_settings()
{
    Settings next = shared_.settings;
    next.reduced_motion = form_.toggle_value(kRowMotion);
    next.sounds = form_.toggle_value(kRowSounds);
    next.interface_language = form_.choice_index(kRowLanguage);
    next.theme = form_.choice_index(kRowTheme);
    next.larger_text = form_.toggle_value(kRowLargeText);
    next.high_contrast = form_.toggle_value(kRowContrast);
    const int delays[] = {0, 1, 5, 10};
    next.screensaver_minutes = delays[std::clamp(form_.choice_index(kRowScreensaver), 0, 3)];
    next.volume = static_cast<int>(form_.slider_value(kRowVolume));
    next.audio_normalization = form_.toggle_value(kRowAudioNormalization);
    next.audio_surround = form_.choice_index(kRowAudioOutput) == 1;
    next.preferred_audio_language = form_.choice_index(kRowPreferredAudio);
    next.preferred_subtitle_language = form_.choice_index(kRowPreferredSubtitle);
    next.auto_next_episode = form_.toggle_value(kRowAutoNextEpisode);
    next.resolution = form_.choice_index(kRowResolution) == Settings::kFullHd ? Settings::kFullHd
                                                                              : Settings::kBest;
    next.diagnostics = form_.toggle_value(kRowDiagnostics);
    next.stats_line = form_.toggle_value(kRowStatsLine);
    next.hide_failed = form_.toggle_value(kRowHideFailed);
    next.hide_adult = form_.toggle_value(kRowHideAdult);
    next.resume_last = form_.toggle_value(kRowResume);
    next.live_preview = form_.toggle_value(kRowPreview);
    shared_.model.set_hide_failed(next.hide_failed);
    shared_.model.set_hide_adult(next.hide_adult);
    if (next == shared_.settings)
        return;
    // Said before it goes quiet and after it starts, so both ends are in the log.
    if (shared_.settings.diagnostics && !next.diagnostics)
        diag::event("diagnostic log turned off in Settings");
    diag::set_enabled(next.diagnostics);
    if (!shared_.settings.diagnostics && next.diagnostics)
        diag::event("diagnostic log turned on in Settings");
    const bool lang_changed = next.interface_language != shared_.settings.interface_language;
    shared_.settings = next;
    settings_changed_ = true;
    if (lang_changed)
    {
        set_interface_language(static_cast<unsigned>(next.interface_language));
        sync_license_qr();
    }
    diag::event("settings: reduce motion=%d sounds=%d volume=%d menu sharpness=%d diagnostics=%d "
                "normalization=%d surround=%d",
                next.reduced_motion ? 1 : 0, next.sounds ? 1 : 0, next.volume, next.resolution,
                next.diagnostics ? 1 : 0, next.audio_normalization ? 1 : 0,
                next.audio_surround ? 1 : 0);
}

void App::handle_screen(const InputFrame &input, ui::Feedback &feedback)
{
    Model &model = shared_.model;
    if(current_page_==kAbout && input.is_pressed(Action::back) && legal_open_){legal_open_=false;return;}
    if(current_page_==kAbout && (input.is_pressed(Action::confirm)||input.is_pressed(Action::west))){legal_open_=!legal_open_;return;}
    if (current_page_ == kSources &&
        (sources_.choosing_user_agent() || sources_.choosing_timing()))
    {
        sources_.handle(input, feedback);
        return;
    }
    if (multiview_.choosing() && (input.is_pressed(Action::back) || input.is_pressed(Action::l3)))
    {
        multiview_.cancel_choice();
        return;
    }
    if (browsing() && input.is_pressed(Action::l3))
    {
        if (multiview_.pinned())
        {
            multiview_.stop();
            return;
        }
        const auto channel = live_.selected_id();
        model.block_source_check(true);
        shared_.preview.clear();
        multiview_.open(channel);
        return;
    }
    if (browsing() && !multiview_.choosing() && input.is_pressed(Action::r3))
    {
        library_sheet_.open(false,live_.selected_id(),feedback,true);
        return;
    }
    const int turn = input.is_pressed(Action::page_next)   ? 1
                     : input.is_pressed(Action::page_prev) ? -1
                                                           : 0;
    if (turn != 0)
    {
        if (multiview_.choosing())
        {
            show_tab(kLive, true);
            return;
        }
        model.cancel_home_play();
        if (tabs_.step(turn, input, feedback) == ui::Event::changed)
            nav_changed();
        return;
    }
    if (input.is_pressed(Action::menu))
    {
        refresh(feedback);
        return;
    }
    if (multiview_.choosing())
    {
        tabs_focused_ = search_focused_ = false; // choosing keeps to Live TV and Favorites
        tabs_.set_focused(false);
    }
    if (tabs_focused_)
    {
        handle_tabs(input, feedback);
        return;
    }
    // A fresh Up at the top of a screen goes to the tab bar; a held one stops there.
    if (input.nav == Direction::up && !input.nav_repeat && !multiview_.choosing() &&
        screen_at_top())
    {
        focus_tabs(true, feedback);
        return;
    }
    if (input.is_pressed(Action::back))
    {
        if (model.cancel_home_play())
        {
            feedback.play(audio::Cue::back);
            return;
        }
        // Back undoes the nearest thing: a search, then a place in the
        // screen, then the tab.
        if (browsing() && model.filtering())
        {
            model.clear_filters();
            feedback.play(audio::Cue::back);
            shared_.toasts.push(ui::StatusKind::info, tr("Search cleared"));
        }
        else if (browsing() && live_.back())
        {
        }
        else if(current_page_==kSettings && settings_advanced_)
            settings_advanced_=false;
        else if(current_page_==kAbout)
            show_tab(kSettings,true);
        else if (current_page_==kSources && source_hub_.back())
            return;
        else if ((current_page_==kHome||current_page_==kFavorites) && home_.back())
            return;
        else if (vod_page() && vod_.back())
        {
            feedback.play(audio::Cue::back);
        }
        else if (current_page_ == kCategories)
            show_tab(kHome,true);
        else if (current_page_ != kLive)
        {
            feedback.play(audio::Cue::back);
            show_tab(kLive, true);
        }
        else if (!multiview_.choosing())
            focus_tabs(true, feedback);
        return;
    }

    switch (current_page_)
    {
    case kLive:
    {
        live_.selecting(multiview_.choosing());live_.handle(input,feedback);
        if(live_.take_sources())show_tab(kSources,true);
        if(live_.take_guide())guide_sheet_.open(live_.selected_id(),feedback);
        const auto selected=live_.take_selection();
        if(!selected.empty())multiview_.choose(selected);
        break;
    }
    case kHome:
        if (input.is_pressed(Action::north) && shared_.model.is_set_up(shared_.model.active_source()))
            search_.open(feedback);
        else
            home_.handle(input, feedback);
        if (home_.take_sources_requested())
            show_tab(kSources, true);
        if (home_.take_license_requested())
        {
            license_open_ = true;
            platform::license_refresh();
        }
        if (home_.take_library_requested())
            show_tab(home_.requested_library_kind()==1 ? kSeries : kVod, true);
        if (std::string rec_q = home_.take_search_requested(); !rec_q.empty())
            search_.open_with_query(rec_q, feedback);
        break;
    case kFavorites:
        home_.handle_saved(input,feedback);
        if(home_.take_library_requested())show_tab(home_.requested_library_kind()==1?kSeries:kVod,true);
        break;
    case kCategories:
    {
        categories_.handle(input,feedback);
        const int route=categories_.take_route();
        if(route>=0)show_tab(route==2?kLive:route==1?kSeries:kVod,true);
        break;
    }
    case kSources:
        source_hub_.handle(input, feedback);
        if (source_hub_.take_open_license())
        {
            license_open_ = true;
            platform::license_refresh();
        }
        break;
    case kVod:
    case kSeries:
        if (input.is_pressed(Action::north) && !vod_.categories_open() && !vod_.filters_open() &&
            !vod_.details_open())
            search_.open(feedback);
        else
            vod_.handle(input, feedback);
        break;
    case kSettings:
    {
        if(!settings_advanced_){handle_settings_home(input,feedback);break;}
        const ui::Event event = form_.handle(input, feedback);
        if (event == ui::Event::changed && form_.changed_id() == kRowHideAdult &&
            shared_.settings.hide_adult && !form_.toggle_value(kRowHideAdult) &&
            !shared_.model.require_parent())
        {
            form_.set_toggle(kRowHideAdult, true);
            break;
        }
        if (event == ui::Event::changed && form_.changed_id() == kRowAudioOutput &&
            !shared_.model.require_parent())
        {
            form_.set_choice(kRowAudioOutput, shared_.settings.audio_surround ? 1 : 0);
            break;
        }
        if (event == ui::Event::changed && form_.changed_id() == kRowSleep)
            shared_.model.sleep_timer.arm(static_cast<unsigned>(form_.choice_index(kRowSleep)),
                                          platform::monotonic_us());
        else if (event == ui::Event::changed && form_.changed_id() >= kRowAllowance &&
                 form_.changed_id() <= kRowWake)
        {
            shared_.model.set_viewing_limits(kAllowances[form_.choice_index(kRowAllowance)],
                                             form_.choice_index(kRowBedtime) == 0
                                                 ? -1
                                                 : (form_.choice_index(kRowBedtime) - 1) * 30,
                                             form_.choice_index(kRowWake) * 30);
        }
        else if (event == ui::Event::changed)
            apply_settings();
        else if (event == ui::Event::activated && form_.changed_id() == kRowUpdate)
            refresh(feedback);
        else if (event == ui::Event::activated && form_.changed_id() == kRowPair)
        {
            pairing_open_ = pair_requested_ = true;
            diag::event("pairing screen opened");
        }
        else if (event == ui::Event::activated && form_.changed_id() == kRowLicense)
        {
            license_open_ = true;
            platform::license_refresh();
        }
        else if (event == ui::Event::activated && form_.changed_id() == kRowTrakt)
        {
            trakt_open_ = true;
            trakt_ = platform::trakt_poll();
            if (trakt_.status == platform::TraktStatus::disconnected ||
                trakt_.status == platform::TraktStatus::error)
                platform::trakt_start_connect();
            sync_trakt_qr();
        }
        else if (event == ui::Event::activated && form_.changed_id() == kRowForgetPhones)
            forget_requested_ = true;
        else if (event == ui::Event::activated && form_.changed_id() >= kRowParentPin &&
                 form_.changed_id() <= kRowRemovePin)
        {
            const Model::ParentalAction actions[] = {
                Model::ParentalAction::set_pin, Model::ParentalAction::unlock,
                Model::ParentalAction::lock, Model::ParentalAction::kids,
                Model::ParentalAction::remove_pin};
            shared_.model.parental_action(actions[form_.changed_id() - kRowParentPin]);
        }
        else if (event == ui::Event::activated && form_.changed_id() == kRowBackup)
            open_storage(StorageAction::backup, feedback);
        else if (event == ui::Event::activated && form_.changed_id() == kRowRestore)
            open_storage(StorageAction::restore, feedback);
        else if (event == ui::Event::activated && form_.changed_id() == kRowReport)
            open_storage(StorageAction::report, feedback);
        else if (event == ui::Event::activated && form_.changed_id() == kRowShare)
        {
            stop_preview();
            share_sheet_.open(pair_url_);
        }
        break;
    }
    default:
        break; // About is read, not operated
    }
}

void App::follow_channel(float dt)
{
    const auto channel = browsing() ? live_.selected_id() : std::string();
    if (!channel.empty())
    {
        const ArtColors colors = art_colors(channel);
        lean_.target(colors.accent);
        lean_dark_.target(colors.top);
    }
    lean_amount_.target = !channel.empty() ? 0.15f : 0.0f;
    lean_.update(dt, 3.5f);
    lean_dark_.update(dt, 3.5f);
    lean_amount_.update(dt, 3.5f);
    if (!shared_.settings.reduced_motion)
        drift_ += dt;
}

void App::play_intro()
{
    intro_ = -1.0f; // The desktop cinema home is the launch screen.
}

bool App::accepts_remote_search() const
{
    return !shared_.model.pin_prompt() && !storage_busy_ && !storage_open() &&
           (browsing() || current_page_ == kHome) && !update_.is_open() && !failure_.is_open() &&
           !library_sheet_.is_open() && !guide_sheet_.is_open();
}

bool App::remote_search(const char *query)
{
    if (!accepts_remote_search() || query == nullptr)
        return false;
    idle_seconds_ = 0;
    sleeping_ = false;
    iptv_ime_cancel();
    shared_.model.set_query(query);
    if (current_page_ == kHome)
        show_tab(kLive, true);
    search_.dismiss();
    intro_ = -1.0f;
    return true;
}

static bool g_family_picked_this_launch = false;

void App::update(const InputFrame &input, float dt, ui::Feedback &feedback)
{
    const bool activity = input.pressed || input.held || input.nav != Direction::none ||
                          std::abs(input.stick_x) > .1f || std::abs(input.stick_y) > .1f ||
                          std::abs(input.stick2_x) > .1f || std::abs(input.stick2_y) > .1f;
    const bool waking = sleeping_ && activity;
    idle_seconds_ = activity || multiview_.active() ? 0 : idle_seconds_ + std::max(0.0f, dt);
    sleeping_ = shared_.settings.screensaver_minutes > 0 &&
                idle_seconds_ >= shared_.settings.screensaver_minutes * 60;
    if (waking)
    {
        step({}, dt, feedback);
        return;
    }
    if (intro_ < 0.0f)
    {
        step(input, dt, feedback);
        if (family_start_pending_ && !g_family_picked_this_launch && !language_open_ && !license_open_ && !storage_open() &&
            shared_.clock > 0.4f)
        {
            family_start_pending_ = false;
            family_mandatory_ = true;
            family_open_ = true;
        }
        else if (g_family_picked_this_launch && family_start_pending_)
        {
            family_start_pending_ = false;
        }
        return;
    }
    // The opening plays over the app, which keeps loading under it and is
    // not handed the controller. A button goes straight to its last moment.
    intro_ += dt;
    if (input.pressed != 0 && intro_ < kIntroHold)
        intro_ = kIntroHold;
    if (intro_ >= kIntroEnd)
        intro_ = -1.0f;
    InputFrame none;
    step(none, dt, feedback);
}

void App::step(const InputFrame &physical, float dt, ui::Feedback &feedback)
{
    InputFrame input = physical;
    if (interface_rtl())
    {
        if (input.nav == Direction::left)
            input.nav = Direction::right;
        else if (input.nav == Direction::right)
            input.nav = Direction::left;
        const auto swap = [](std::uint32_t bits)
        {
            const auto left = 1u << static_cast<unsigned>(Action::left),
                       right = 1u << static_cast<unsigned>(Action::right);
            return (bits & ~(left | right)) | ((bits & left) ? right : 0) |
                   ((bits & right) ? left : 0);
        };
        input.pressed = swap(input.pressed);
        input.released = swap(input.released);
        input.held = swap(input.held);
        input.stick_x = -input.stick_x;
    }
    if (storage_busy_)
    {
        shared_.clock += dt;
        return;
    }
    Model &model = shared_.model;
    if (!model.pin_prompt() && diag::enabled() &&
        (input.pressed != 0 || (input.nav != Direction::none && !input.nav_repeat)))
    {
        // What the viewer did, and where the interface was when they did it.
        std::string buttons;
        for (unsigned bit = 0; bit < std::size(kActionNames); ++bit)
            if ((input.pressed & (1u << bit)) != 0)
                buttons += std::string(buttons.empty() ? "" : "+") + kActionNames[bit];
        const unsigned direction = static_cast<unsigned>(input.nav);
        diag::event("input %s%s%s on %s%s%s%s%s", buttons.c_str(),
                    !buttons.empty() && input.nav != Direction::none ? " " : "",
                    input.nav != Direction::none && direction < std::size(kDirectionNames)
                        ? kDirectionNames[direction]
                        : "",
                    kTabNames[std::clamp(current_page_, 0, kTabCount - 1)],
                    search_.is_open() ? " (search open)" : "",
                    failure_.is_open() ? " (failure dialog)" : "",
                    update_.stage() != UpdateSheet::Stage::closed ? " (update dialog)" : "",
                    pairing_open_ ? " (pairing screen)" : "");
    }
    const bool reduced = shared_.settings.reduced_motion;
    shared_.clock += dt;
    page_age_ += dt;

    if (search_.is_open() && (input.is_pressed(Action::back) || input.is_pressed(Action::north)))
        iptv_ime_cancel();
    const bool was_pin_prompt = model.pin_prompt();
    model.poll();
    for (Notice &notice : model.take_notices())
    {
        diag::event("notice level=%d \"%s\" | %s", static_cast<int>(notice.level),
                    notice.title.c_str(), notice.body.c_str());
        // A notice with a time of its own is an announcement.
        ui::ToastStack &stack = notice.seconds > 0.0f ? announcements_ : shared_.toasts;
        stack.push(toast_kind(notice.level), std::move(notice.title), std::move(notice.body),
                   notice.seconds);
    }

    network_ = platform::network_quality_poll();
    trakt_ = platform::trakt_poll();
    if (trakt_.status == platform::TraktStatus::connected)
        form_.set_value_text(kRowTrakt, "@" + (trakt_.username.empty() ? std::string("Trakt")
                                                                       : trakt_.username));
    else if (trakt_.status == platform::TraktStatus::awaiting_code ||
             trakt_.status == platform::TraktStatus::starting)
        form_.set_value_text(kRowTrakt, tr("En cours…"));
    else
        form_.set_value_text(kRowTrakt, tr("Non connecté"));
    if (trakt_open_ && trakt_.status == platform::TraktStatus::awaiting_code)
        sync_trakt_qr();

    // A newer version: offered when the app can install it itself, otherwise
    // only said.
    if (platform::license_poll(&license_))
    {
        sync_license_qr();
        static bool launch_qr_shown = false;
        static bool trial_reminder_shown = false;
        if (license_.ready && !license_.usable)
        {
            // Trial expired, banned, or tampered: always block with the QR activation modal.
            license_open_ = true;
            launch_qr_shown = true;
        }
        else if (license_.ready && !launch_qr_shown)
        {
            // Avoid interrupting startup once a source is configured, a 1-year/lifetime license
            // is active, or a 1-month+ offer has already been acknowledged.
            const bool has_source = model.is_set_up(model.active_source());
            const bool long_offer =
                license_.status == "trial" && (license_.offer_claimed || license_.days_remaining > 30);
            const bool should_prompt =
                license_.status == "trial" && !has_source && (license_.welcome_pending || !long_offer);
            if (should_prompt)
                license_open_ = true;
            else if (license_.status == "trial" && has_source && !trial_reminder_shown &&
                     license_.days_remaining >= 0 && license_.days_remaining <= 3)
            {
                trial_reminder_shown = true;
                const std::string detail =
                    std::to_string(license_.days_remaining) + " " +
                    tr("j restants · Paramètres pour activer");
                announcements_.push(ui::StatusKind::info, tr("Essai bientôt terminé"), detail, 7.0f);
            }
            launch_qr_shown = true;
        }
        if (!language_open_)
        {
            const float interval = !license_.usable
                                       ? 10.0f
                                       : (current_page_ == kSources
                                              ? 30.0f
                                              : (license_open_
                                                     ? 60.0f
                                                     : (license_.status == "offline" ? 120.0f : 1800.0f)));
            license_poll_timer_ += dt;
            if (license_poll_timer_ >= interval)
            {
                license_poll_timer_ = 0.0f;
                if (!license_.refreshing)
                    platform::license_refresh();
            }
        }
        else
        {
            license_poll_timer_ = 0.0f;
        }
        std::vector<platform::RemotePlaylist> remote_pls;
        if (license_.usable && !model.refreshing() && platform::license_take_playlists(&remote_pls))
        {
            const int synced = model.sync_remote_playlists(remote_pls);
            if (synced > 0)
            {
                announcements_.push(ui::StatusKind::info, "ApazPlayer Portal",
                                    std::to_string(synced) + " " + tr("playlist(s) synchronisée(s)"),
                                    6.0f);
            }
        }
        std::string library_sync_json;
        if (license_.usable && !model.refreshing() && platform::license_take_library_sync(&library_sync_json))
        {
            load_family_profiles_from_json(library_sync_json);
            (void)model.apply_cloud_library_sync(library_sync_json);
        }
        std::string friends_sync_json;
        if (license_.usable && platform::license_take_friends_sync(&friends_sync_json))
        {
            static std::vector<std::string> shown_friend_recs;
            auto extract_field = [](const std::string &src, std::size_t from, std::size_t limit, const std::string &key) -> std::string {
                const std::string needle = "\"" + key + "\":\"";
                const std::size_t pos = src.find(needle, from);
                if (pos == std::string::npos || pos >= limit) return {};
                const std::size_t val_start = pos + needle.size();
                std::string out;
                for (std::size_t i = val_start; i < limit && i < src.size() && out.size() < 180; ++i)
                {
                    if (src[i] == '\\' && i + 1 < src.size()) { out.push_back(src[++i]); continue; }
                    if (src[i] == '"') break;
                    out.push_back(src[i]);
                }
                return out;
            };
            const std::size_t friends_pos = friends_sync_json.find("\"friends\"");
            if (friends_pos != std::string::npos)
            {
                std::vector<HomeScreen::FriendPeer> parsed_friends;
                std::size_t farr_start = friends_sync_json.find('[', friends_pos);
                std::size_t farr_end = (farr_start != std::string::npos)
                                           ? friends_sync_json.find(']', farr_start)
                                           : std::string::npos;
                if (farr_start != std::string::npos && farr_end != std::string::npos)
                {
                    std::size_t scan = farr_start;
                    for (int count = 0; count < 40; ++count)
                    {
                        const std::size_t obj_start = friends_sync_json.find('{', scan);
                        if (obj_start == std::string::npos || obj_start >= farr_end) break;
                        const std::size_t obj_end = friends_sync_json.find('}', obj_start);
                        if (obj_end == std::string::npos || obj_end > farr_end) break;
                        HomeScreen::FriendPeer f;
                        f.account_id = extract_field(friends_sync_json, obj_start, obj_end, "account_id");
                        f.display_name = extract_field(friends_sync_json, obj_start, obj_end, "display_name");
                        f.friend_code = extract_field(friends_sync_json, obj_start, obj_end, "friend_code");
                        scan = obj_end + 1;
                        if (f.account_id.empty()) continue;
                        if (f.display_name.empty()) f.display_name = "Apaz";
                        parsed_friends.push_back(std::move(f));
                    }
                }
                home_.set_friends(std::move(parsed_friends));
            }
            const std::size_t arr_pos = friends_sync_json.find("\"received_recommendations\"");
            if (arr_pos != std::string::npos)
            {
                std::vector<HomeScreen::FriendRecommendation> parsed_recs;
                std::size_t arr_start = friends_sync_json.find('[', arr_pos);
                std::size_t arr_end = (arr_start != std::string::npos)
                                          ? friends_sync_json.find(']', arr_start)
                                          : std::string::npos;
                if (arr_start != std::string::npos && arr_end != std::string::npos)
                {
                    std::size_t scan = arr_start;
                    for (int count = 0; count < 20; ++count)
                    {
                        const std::size_t obj_start = friends_sync_json.find('{', scan);
                        if (obj_start == std::string::npos || obj_start >= arr_end) break;
                        const std::size_t obj_end = friends_sync_json.find('}', obj_start);
                        if (obj_end == std::string::npos || obj_end > arr_end) break;
                        HomeScreen::FriendRecommendation rec;
                        rec.id = extract_field(friends_sync_json, obj_start, obj_end, "id");
                        rec.title = extract_field(friends_sync_json, obj_start, obj_end, "title");
                        rec.media_type = extract_field(friends_sync_json, obj_start, obj_end, "media_type");
                        rec.from_name = extract_field(friends_sync_json, obj_start, obj_end, "from_name");
                        rec.note = extract_field(friends_sync_json, obj_start, obj_end, "note");
                        rec.poster_url = extract_field(friends_sync_json, obj_start, obj_end, "poster_url");
                        rec.status = extract_field(friends_sync_json, obj_start, obj_end, "status");
                        scan = obj_end + 1;
                        if (rec.id.empty() || rec.title.empty() || rec.status == "dismissed") continue;
                        parsed_recs.push_back(std::move(rec));
                    }
                }
                home_.set_friend_recommendations(parsed_recs);

                for (const auto &rec : parsed_recs)
                {
                    if (rec.status != "new") continue;
                    bool already = false;
                    for (const auto &seen : shown_friend_recs)
                        if (seen == rec.id) { already = true; break; }
                    if (already) continue;
                    shown_friend_recs.push_back(rec.id);
                    if (shown_friend_recs.size() > 64)
                        shown_friend_recs.erase(shown_friend_recs.begin());
                    const std::string header = (rec.from_name.empty() ? std::string("Ami") : rec.from_name) +
                                               " " + tr("te recommande");
                    std::string body = rec.title;
                    if (!rec.note.empty())
                        body += " — « " + rec.note + " »";
                    announcements_.push(ui::StatusKind::info, header, body, 10.0f);
                    break;
                }
            }
        }
    }

    platform::UpdateOffer offer;
    if (platform::update_take(&offer))
    {
        update_available_version_ =
            !offer.version.empty() ? offer.version : offer.available;
        diag::event("update offered: %s (installed %s, available %s, %llu bytes, installable=%d, "
                    "notes %zu bytes)",
                    offer.version.c_str(), offer.installed.c_str(), offer.available.c_str(),
                    static_cast<unsigned long long>(offer.size), offer.installable ? 1 : 0,
                    offer.notes.size());
        if (offer.installable)
        {
            search_.dismiss();
            update_.open(std::move(offer), feedback);
        }
        else
        {
            announcements_.push(ui::StatusKind::info,
                                "ApazPlayer " + update_available_version_ + tr(" is available"),
                                tr("Update via Prospero Store or apazplayer.com"), 10.0f);
        }
    }

    // A channel that would not open is the first thing said when the menu
    // comes back.
    if (model.failure() != nullptr && !failure_seen_)
    {
        failure_seen_ = true;
        search_.dismiss();
        open_failure(feedback);
    }

    // ---- input goes to whatever is on top ----
    if (input.pressed != 0 || input.nav != Direction::none)
        model.resume_last(false);
    if (was_pin_prompt || model.pin_prompt())
    {
        // Native IME owns the input; suppress underlying navigation and diagnostic input logs.
    }
    else if (share_sheet_.is_open())
    {
        share_sheet_.handle(input);
        auto request = share_sheet_.take_request();
        if (request.action != StorageAction::none)
        {
            storage_action_ = request.action;
            storage_request_ = std::move(request);
            storage_busy_ = true;
            stop_preview();
            return;
        }
    }
    else if (storage_dialog_.is_open())
    {
        const auto event = storage_dialog_.handle(input, feedback);
        if (event == ui::Event::activated && storage_dialog_.choice() > 0)
        {
            if (usb_drives_.size() > 1 && storage_dialog_.choice() == 1)
            {
                usb_choice_ = (usb_choice_ + 1) % usb_drives_.size();
                storage_question(feedback);
            }
            else
            {
                if (storage_action_ != StorageAction::report && !model.require_parent())
                    return;
                storage_request_ = {storage_action_, usb_drives_[usb_choice_]};
                storage_busy_ = true;
                stop_preview();
                return;
            }
        }
    }
    else if (family_open_)
    {
        ensure_family_profiles_loaded();
        shared_.images.update(family_avatar_urls());
        handle_family_picker(input, feedback);
        return;
    }
    else if (language_open_)
    {
        const int prev_choice = language_choice_;
        if (input.nav == Direction::left)
        {
            if ((language_choice_ % 2) == 1)
                language_choice_ -= 1;
        }
        else if (input.nav == Direction::right)
        {
            if ((language_choice_ % 2) == 0 && language_choice_ + 1 < kQuickLanguageCount)
                language_choice_ += 1;
        }
        else if (input.nav == Direction::up)
        {
            if (language_choice_ >= 2)
                language_choice_ -= 2;
        }
        else if (input.nav == Direction::down)
        {
            if (language_choice_ + 2 < kQuickLanguageCount)
                language_choice_ += 2;
        }
        if (language_choice_ != prev_choice)
        {
            set_interface_language(static_cast<unsigned>(kQuickLanguages[language_choice_]));
            tabs_.set_tabs({{tr("Accueil")},{tr("TV en direct")},{tr("Films")},{tr("Séries")},{tr("Ma liste")},{tr("Sources")},{tr("Paramètres")}});
        }
        else if (input.is_pressed(Action::confirm) ||
                 (language_first_launch_ && input.is_pressed(Action::back)))
        {
            const int chosen = kQuickLanguages[language_choice_];
            set_interface_language(static_cast<unsigned>(chosen));
            tabs_.set_tabs({{tr("Accueil")},{tr("TV en direct")},{tr("Films")},{tr("Séries")},{tr("Ma liste")},{tr("Sources")},{tr("Paramètres")}});
            form_.set_choice(kRowLanguage, chosen);
            const bool was_first = language_first_launch_;
            shared_.settings.language_chosen = true;
            shared_.settings.language_prompt_version = version_;
            settings_changed_ = true;
            apply_settings();
            sync_license_qr();
            language_open_ = false;
            language_first_launch_ = false;
            feedback.play(audio::Cue::select);
            if (!was_first)
                shared_.toasts.push(ui::StatusKind::info, tr("Langue appliquée."));
        }
        else if (input.is_pressed(Action::back))
        {
            set_interface_language(static_cast<unsigned>(shared_.settings.interface_language));
            tabs_.set_tabs({{tr("Accueil")},{tr("TV en direct")},{tr("Films")},{tr("Séries")},{tr("Ma liste")},{tr("Sources")},{tr("Paramètres")}});
            language_open_ = false;
        }
    }
    else if (license_open_)
    {
        if (license_.usable &&
            (input.is_pressed(Action::confirm) || input.is_pressed(Action::back)))
        {
            license_open_ = false;
            if (license_.welcome_pending)
                platform::license_dismiss_welcome();
            if (!model.is_set_up(model.active_source()))
                platform::license_refresh();
        }
        else if (input.is_pressed(Action::north) ||
                 (!license_.usable && input.is_pressed(Action::confirm)))
        {
            platform::license_refresh();
        }
    }
    else if (trakt_open_)
    {
        if (input.is_pressed(Action::back))
        {
            if (trakt_.status == platform::TraktStatus::starting ||
                trakt_.status == platform::TraktStatus::awaiting_code)
                platform::trakt_cancel_connect();
            trakt_open_ = false;
        }
        else if (input.is_pressed(Action::confirm))
        {
            if (trakt_.status == platform::TraktStatus::connected)
                platform::trakt_disconnect();
            else if (trakt_.status == platform::TraktStatus::disconnected ||
                     trakt_.status == platform::TraktStatus::error)
                platform::trakt_start_connect();
        }
    }
    else if (pairing_open_)
    {
        if (input.is_pressed(Action::back))
            pairing_open_ = false;
        else if (input.is_pressed(Action::confirm) && pair_seconds_ == 0)
        {
            pair_requested_ = true;
        }
    }
    else if (update_.is_open())
    {
        update_.handle(input, feedback);
    }
    else if (failure_.is_open())
    {
        const ui::Event event = failure_.handle(input, feedback);
        if (event == ui::Event::activated || event == ui::Event::cancelled)
        {
            const bool retry = event == ui::Event::activated && failure_.choice() == 0 &&
                               model.failure() != nullptr && model.failure()->can_retry;
            if (retry)
                model.retry_failure();
            else
                model.dismiss_failure();
            failure_seen_ = false;
        }
    }
    else if (multiview_.is_open())
    {
        multiview_.handle(input, feedback);
    }
    else if (search_.is_open())
    {
        search_.handle(input, feedback);
        if (const auto navigation = search_.take_navigation())
        {
            search_.dismiss();
            if (navigation->kind == Model::SearchResult::Kind::show)
                show_tab(kSeries, true);
            else
            {
                model.clear_filters();
                model.set_group(Group::all);
                guide_sheet_.open(navigation->id, feedback, navigation->programme_start);
            }
        }
    }
    else if (library_sheet_.is_open())
    {
        library_sheet_.handle(input, feedback);
    }
    else if (guide_sheet_.is_open())
    {
        guide_sheet_.handle(input, feedback);
    }
    else
    {
        handle_screen(input, feedback);
    }
    browse_.set_selection_mode(multiview_.choosing());
    if (intro_ < 0 && !multiview_.active() && !update_.is_open() && !failure_.is_open() &&
        !library_sheet_.is_open() && !guide_sheet_.is_open() && !search_.is_open() &&
        !pairing_open_ && !trakt_open_ && !storage_open() && !was_pin_prompt && !model.pin_prompt())
        model.resume_last(shared_.settings.resume_last && input.pressed == 0 &&
                          input.nav == Direction::none);

    // ---- everything moves every frame ----
    tabs_.style.reduced_motion = reduced;
    form_.style.reduced_motion = reduced;
    failure_.style.reduced_motion = reduced;
    shared_.toasts.style.reduced_motion = reduced;
    announcements_.style.reduced_motion = reduced;

    const auto &parental = model.parental();
    form_.set_choice(kRowSleep, static_cast<int>(model.sleep_timer.choice()));
    const auto remaining = model.sleep_timer.remaining_minutes(platform::monotonic_us());
    form_.set_value_text(kRowSleepRemaining,
                         remaining ? std::to_string(remaining) + " min" : tr("Off"));
    form_.set_value_text(kRowParentState, !parental.valid()     ? tr("Settings unreadable - locked")
                                          : !parental.enabled() ? tr("No PIN")
                                          : parental.kids_only() ? tr("Kids only")
                                          : parental.unlocked()  ? tr("Unlocked this session")
                                                                 : tr("Adult content locked"));
    for (unsigned i = 0; i < std::size(kAllowances); ++i)
        if (kAllowances[i] == parental.allowance())
            form_.set_choice(kRowAllowance, i);
    form_.set_choice(kRowBedtime, parental.bedtime() < 0 ? 0 : parental.bedtime() / 30 + 1);
    form_.set_choice(kRowWake, parental.wake() / 30);
    for (int row : {kRowAllowance, kRowBedtime, kRowWake})
        form_.set_disabled(row, !parental.enabled() || !parental.unlocked());
    const auto *limit_reason = parental.viewing_reason(platform::unix_time());
    form_.set_value_text(
        kRowViewingRemaining,
        limit_reason ? tr(limit_reason)
        : parental.limits_enabled() && parental.allowance()
            ? std::to_string((parental.remaining_seconds(platform::unix_time()) + 59) / 60) + " min"
            : tr("Off"));
    form_.set_value_text(kRowViewingClock, programme_time(platform::unix_time(), true));
    form_.set_disabled(kRowRemovePin, !parental.enabled() || !parental.unlocked());
    form_.set_disabled(kRowKids, !parental.enabled());
    form_.set_disabled(kRowParentUnlock, !parental.enabled() || parental.unlocked());
    form_.set_disabled(kRowParentLock, !parental.enabled() || !parental.unlocked());
    form_.set_value_text(kRowChannels, model.has_catalog() ? group_digits(model.counts().channels)
                                                           : tr("None yet"));
    form_.set_value_text(kRowMovies, title_count(model.counts().movies));
    form_.set_value_text(kRowShows, title_count(model.counts().shows));
    follow_channel(dt);

    tabs_.update(dt);
    search_focus_.target = search_focused_ ? 1.0f : 0.0f;
    search_focus_.update(dt, 18.0f);
    live_.update();
    // Catalogue browsing does not consume a provider playback connection.
    const bool preview_allowed = false;
    model.block_source_check(preview_allowed || multiview_.active() || share_sheet_.is_open());
    const auto focused = preview_allowed ? browse_.focused() : std::nullopt;
    auto preview_request = focused ? model.preview_request(focused->id) : std::nullopt;
    if (!model.viewing_tick(shared_.preview.running() || multiview_.viewing()))
    {
        preview_request.reset();
        multiview_.stop();
    }
    shared_.preview.update(std::move(preview_request), dt);
    multiview_.update(dt);
    if (vod_page())
        vod_.update();
    if (current_page_ == kHome || current_page_ == kFavorites)
        home_.update();
    shared_.images.update(family_open_ ? family_avatar_urls()
                          : browsing() ? live_.image_urls()
                          : vod_page() ? vod_.image_urls()
                          : (current_page_ == kHome || current_page_ == kFavorites) ? home_.image_urls()
                                       : std::vector<std::string>{});
    if(current_page_==kCategories)categories_.update();
    sources_.update(dt);
    search_.update(dt);
    library_sheet_.update(dt);
    guide_sheet_.update();
    form_.update(dt);
    failure_.update(dt);
    storage_dialog_.style.reduced_motion = reduced;
    storage_dialog_.update(dt);
    update_.update(dt, feedback);
    shared_.toasts.update(dt, feedback);
    announcements_.update(dt, feedback);

    if (!shared_.settings.sounds)
        feedback.cues.clear();
}

void App::draw_status(ui::Canvas &canvas) const
{
    if (license_.ready && license_.status == "trial")
    {
        const std::string badge =
            std::string(tr("Essai")) + " · " + std::to_string(std::max(0, license_.days_remaining)) +
            tr("j");
        const Rect pill{1378.0f, kHeaderY - 17.0f, 152.0f, 34.0f};
        canvas.list.bordered_rect(pill, 17.0f, tone::accent.with_alpha(0.14f), 1.5f,
                                  tone::accent.with_alpha(0.55f));
        ui::text(canvas.list, canvas.fonts.semibold, badge, pill.cx(), kHeaderY + 6.0f, 17.0f,
                 tone::accent, gfx::Align::center);
    }
    ui::text(canvas.list,canvas.fonts.mono,programme_time(platform::unix_time()),1615,kHeaderY+7,19,shared_.theme.text_muted,gfx::Align::right);

    // Compact 3-bar network quality indicator between clock (1615) and QR shortcut (1656).
    gfx::Color off_bar = shared_.theme.text_muted.with_alpha(0.24f);
    gfx::Color lit_bar = shared_.theme.text_muted.with_alpha(0.38f);
    int bars = 0;
    switch (network_.quality)
    {
    case platform::NetworkQuality::good:
        lit_bar = Color::rgb(0x34d399);
        bars = 3;
        break;
    case platform::NetworkQuality::medium:
        lit_bar = Color::rgb(0xfbbf24);
        bars = 2;
        break;
    case platform::NetworkQuality::weak:
        lit_bar = Color::rgb(0xf87171);
        bars = 1;
        break;
    case platform::NetworkQuality::offline:
        off_bar = Color::rgb(0xef4444, 0.35f);
        bars = 0;
        break;
    case platform::NetworkQuality::unknown:
        off_bar = shared_.theme.text_muted.with_alpha(0.22f);
        bars = 0;
        break;
    }
    const float bar_base_y = kHeaderY + 7.0f;
    const float bar_x0 = 1626.5f;
    const float bar_w = 4.0f;
    const float bar_gap = 3.0f;
    const float bar_h[3] = {8.0f, 14.0f, 20.0f};
    for (int i = 0; i < 3; ++i)
    {
        const gfx::Color c = (i < bars) ? lit_bar : off_bar;
        const float h = bar_h[i];
        canvas.list.rounded_rect({bar_x0 + static_cast<float>(i) * (bar_w + bar_gap), bar_base_y - h, bar_w, h},
                                 2.0f, c);
    }
}

void App::draw_header(ui::Canvas &canvas) const
{
    gfx::DrawList &list = canvas.list;
    const ui::Fonts &fonts = canvas.fonts;
    list.gradient_rect({0, 0, kWidth, 146}, 0, tone::night.with_alpha(0.72f),
                       tone::night.with_alpha(0.0f));
    draw_mark(list, kMargin + 22.0f, kHeaderY, 48.0f);
    ui::text(list, fonts.display, "apazplayer", kMargin + 58.0f, baseline_for(kHeaderY, 30.0f),
             shared_.settings.larger_text ? 24.0f : 30.0f, shared_.theme.text);

    tabs_.draw(canvas);
    const Rect qr_btn{1656.0f, kHeaderY - 22.0f, 44.0f, 44.0f};
    const Rect lens{1726.0f, kHeaderY - 22.0f, 44.0f, 44.0f};
    const Rect cats{1796.0f, kHeaderY - 22.0f, 44.0f, 44.0f};
    ui::Painter paint(list, fonts, shared_.theme, canvas.glass);
    paint.focus_ring(shortcut_ == 0 ? qr_btn : (shortcut_ == 1 ? lens : cats), 22, search_focus_.value);

    // Mini QR Code shortcut icon (opens Member Area / QR playlist sync)
    const gfx::Color qr_ink = (search_focused_ && shortcut_ == 0) ? tone::accent : shared_.theme.text_muted;
    const float qx = qr_btn.cx() - 11.0f;
    const float qy = qr_btn.cy() - 11.0f;
    list.bordered_rect({qx, qy, 8.0f, 8.0f}, 1.5f, kClear, 1.8f, qr_ink);
    list.rounded_rect({qx + 3.0f, qy + 3.0f, 2.0f, 2.0f}, 0.5f, qr_ink);
    list.bordered_rect({qx + 14.0f, qy, 8.0f, 8.0f}, 1.5f, kClear, 1.8f, qr_ink);
    list.rounded_rect({qx + 17.0f, qy + 3.0f, 2.0f, 2.0f}, 0.5f, qr_ink);
    list.bordered_rect({qx, qy + 14.0f, 8.0f, 8.0f}, 1.5f, kClear, 1.8f, qr_ink);
    list.rounded_rect({qx + 3.0f, qy + 17.0f, 2.0f, 2.0f}, 0.5f, qr_ink);
    list.rounded_rect({qx + 14.0f, qy + 14.0f, 3.0f, 3.0f}, 0.6f, qr_ink);
    list.rounded_rect({qx + 19.0f, qy + 14.0f, 3.0f, 3.0f}, 0.6f, qr_ink);
    list.rounded_rect({qx + 14.0f, qy + 19.0f, 3.0f, 3.0f}, 0.6f, qr_ink);
    list.rounded_rect({qx + 19.0f, qy + 19.0f, 3.0f, 3.0f}, 0.6f, qr_ink);

    // Search magnifying glass icon
    const gfx::Color search_ink = (search_focused_ && shortcut_ == 1) ? shared_.theme.text : shared_.theme.text_muted;
    list.ring(lens.cx() - 3.0f, lens.cy() - 3.0f, 9.0f, 2.5f, search_ink);
    list.line(lens.cx() + 4.0f, lens.cy() + 4.0f, lens.cx() + 11.0f, lens.cy() + 11.0f, 3.0f, search_ink);

    // Categories 3x3 dots icon
    const gfx::Color cats_ink = (search_focused_ && shortcut_ == 2) ? shared_.theme.text : shared_.theme.text_muted;
    for(int y=0;y<3;++y)for(int x=0;x<3;++x)
        list.circle(cats.cx() - 11.0f + x * 11.0f, kHeaderY - 11.0f + y * 11.0f, 2.0f, cats_ink);
    draw_status(canvas);
}

void App::handle_settings_home(const InputFrame &input,ui::Feedback &feedback)
{
    constexpr int kThemeOrder[8] = {4, 5, 6, 7, 3, 1, 2, 0};
    if (settings_focus_ == 0)
    {
        int at = 0;
        for (int i = 0; i < 8; ++i)
            if (kThemeOrder[i] == settings_theme_focus_)
                at = i;
        if (input.nav == Direction::left && (at % 4) > 0)
        {
            settings_theme_focus_ = kThemeOrder[at - 1];
            return;
        }
        if (input.nav == Direction::right && (at % 4) < 3)
        {
            settings_theme_focus_ = kThemeOrder[at + 1];
            return;
        }
        if (input.nav == Direction::up && at >= 4)
        {
            settings_theme_focus_ = kThemeOrder[at - 4];
            return;
        }
        if (input.nav == Direction::down)
        {
            if (at < 4)
                settings_theme_focus_ = kThemeOrder[at + 4];
            else
                settings_focus_ = 1;
            return;
        }
    }
    else
    {
        if (input.nav == Direction::up) settings_focus_ = std::max(0, settings_focus_ - 1);
        if (input.nav == Direction::down) settings_focus_ = std::min(9, settings_focus_ + 1);
    }
    if (input.is_pressed(Action::r3))
    {
        family_focus_ = active_family_;
        family_mandatory_ = false;
        family_open_ = true;
        return;
    }
    if((input.is_pressed(Action::confirm)&&settings_focus_==9)||input.is_pressed(Action::north))
    {
        language_choice_=0;for(int i=0;i<kQuickLanguageCount;++i)if(kQuickLanguages[i]==shared_.settings.interface_language)language_choice_=i;
        language_open_=true;return;
    }
    if(!input.is_pressed(Action::confirm))return;
    if(settings_focus_==0)form_.set_choice(kRowTheme,settings_theme_focus_);
    if(settings_focus_==1)form_.set_toggle(kRowMotion,!shared_.settings.reduced_motion);
    if(settings_focus_==2)form_.set_toggle(kRowSounds,!shared_.settings.sounds);
    if(settings_focus_==3)form_.set_toggle(kRowLargeText,!shared_.settings.larger_text);
    if(settings_focus_==4)
    {
        if(shared_.settings.hide_adult && !shared_.model.require_parent())
        {
            feedback.play(audio::Cue::error);
            return;
        }
        form_.set_toggle(kRowHideAdult,!shared_.settings.hide_adult);
    }
    if(settings_focus_==5){show_tab(kSources,true);return;}
    if(settings_focus_==6){license_open_=true;platform::license_refresh();return;}
    if(settings_focus_==7){settings_advanced_=true;form_.enter();return;}
    if(settings_focus_==8){show_tab(kAbout,true);return;}
    apply_settings();feedback.play(audio::Cue::select);
}

static std::uint32_t parse_hex_color(std::string_view hex, std::uint32_t fallback)
{
    if (hex.size() == 7 && hex[0] == '#')
    {
        std::uint32_t val = 0;
        for (size_t i = 1; i < 7; ++i)
        {
            char c = hex[i];
            std::uint32_t d = 0;
            if (c >= '0' && c <= '9') d = static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') d = static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') d = static_cast<std::uint32_t>(c - 'A' + 10);
            else return fallback;
            val = (val << 4) | d;
        }
        return val;
    }
    return fallback;
}

static std::string extract_json_str(std::string_view obj, std::string_view key)
{
    std::string needle = "\"" + std::string(key) + "\"";
    size_t pos = obj.find(needle);
    if (pos == std::string_view::npos) return {};
    pos = obj.find(':', pos + needle.size());
    if (pos == std::string_view::npos) return {};
    ++pos;
    while (pos < obj.size() && (obj[pos] == ' ' || obj[pos] == '\t')) ++pos;
    if (pos >= obj.size() || obj[pos] != '"') return {};
    ++pos;
    std::string out;
    while (pos < obj.size() && obj[pos] != '"')
    {
        if (obj[pos] == '\\' && pos + 1 < obj.size())
        {
            ++pos;
            if (obj[pos] == '/' || obj[pos] == '"' || obj[pos] == '\\') out.push_back(obj[pos]);
            else out.push_back(obj[pos]);
        }
        else out.push_back(obj[pos]);
        ++pos;
    }
    return out;
}

void App::load_family_profiles_from_json(std::string_view json)
{
    const size_t key = json.find("\"profiles\"");
    if (key == std::string_view::npos) return;
    const size_t arr_start = json.find('[', key);
    if (arr_start == std::string_view::npos) return;
    const size_t arr_end = json.find(']', arr_start);
    if (arr_end == std::string_view::npos) return;
    std::vector<SyncedFamilyProfile> parsed;
    size_t cur = arr_start + 1;
    static constexpr std::uint32_t kDefaults[5] = {0xffb86c, 0x40d9ff, 0xb18cff, 0x6ee7a8, 0xff7b9c};
    while (cur < arr_end && parsed.size() < 5)
    {
        const size_t obj_start = json.find('{', cur);
        if (obj_start == std::string_view::npos || obj_start >= arr_end) break;
        const size_t obj_end = json.find('}', obj_start);
        if (obj_end == std::string_view::npos || obj_end > arr_end) break;
        std::string_view obj = json.substr(obj_start, obj_end - obj_start + 1);
        SyncedFamilyProfile p;
        p.id = extract_json_str(obj, "id");
        p.name = extract_json_str(obj, "name");
        p.avatar_url = extract_json_str(obj, "avatar_url");
        p.color = parse_hex_color(extract_json_str(obj, "color"), kDefaults[parsed.size()]);
        p.kids = (obj.find("\"kids\":true") != std::string_view::npos ||
                  obj.find("\"kids\": true") != std::string_view::npos);
        if (!p.id.empty())
        {
            if (p.name.empty()) p.name = p.id;
            parsed.push_back(std::move(p));
        }
        cur = obj_end + 1;
    }
    if (!parsed.empty())
    {
        family_profiles_ = std::move(parsed);
        family_profiles_loaded_ = true;
        if (active_family_ >= static_cast<int>(family_profiles_.size())) active_family_ = 0;
        if (family_focus_ >= static_cast<int>(family_profiles_.size())) family_focus_ = 0;
    }
}

static std::string default_avatar_for_profile(const std::string &id, bool kids)
{
    if (id == "principal" || id == "famille" || id == "invite" || id == "enfants")
        return "https://panel.apazplayer.com/avatars/" + id + ".jpg";
    return kids ? "https://panel.apazplayer.com/avatars/enfants.jpg"
                : "https://panel.apazplayer.com/avatars/principal.jpg";
}

void App::ensure_family_profiles_loaded()
{
    if (family_profiles_loaded_) return;
    family_profiles_loaded_ = true;
    family_profiles_ = {
        {"principal", "Principal", "https://panel.apazplayer.com/avatars/principal.jpg", 0xffb86c, false},
        {"famille", "Famille", "https://panel.apazplayer.com/avatars/famille.jpg", 0x40d9ff, false},
        {"invite", "Invité", "https://panel.apazplayer.com/avatars/invite.jpg", 0xb18cff, false},
        {"enfants", "Enfants", "https://panel.apazplayer.com/avatars/enfants.jpg", 0x6ee7a8, true},
    };
#ifdef APAZ_PS5_NATIVE
    if (FILE *fp = std::fopen("/data/apazplayer/library_sync_cache.json", "rb"))
    {
        std::string buf;
        char chunk[4096];
        size_t n = 0;
        while ((n = std::fread(chunk, 1, sizeof(chunk), fp)) > 0 && buf.size() < 262144)
            buf.append(chunk, n);
        std::fclose(fp);
        if (!buf.empty()) load_family_profiles_from_json(buf);
    }
#endif
}

std::vector<std::string> App::family_avatar_urls() const
{
    std::vector<std::string> urls;
    for (const auto &p : family_profiles_)
        urls.push_back(p.avatar_url.empty() ? default_avatar_for_profile(p.id, p.kids) : p.avatar_url);
    return urls;
}

void App::apply_family_profile(int index)
{
    ensure_family_profiles_loaded();
    if (family_profiles_.empty()) return;
    active_family_ = std::clamp(index, 0, static_cast<int>(family_profiles_.size()) - 1);
    const auto &prof = family_profiles_[static_cast<size_t>(active_family_)];
    const bool block_adult = prof.kids || prof.id == "famille";
    shared_.model.set_hide_adult(block_adult ? true : shared_.settings.hide_adult);
    platform::license_set_active_profile(prof.id);
    shared_.model.switch_profile_cache(prof.id);
    shared_.toasts.push(ui::StatusKind::info,
                        std::string(tr("Profil actif : ")) + prof.name);
}

void App::handle_family_picker(const InputFrame &input, ui::Feedback &feedback)
{
    ensure_family_profiles_loaded();
    const int count = std::max(1, static_cast<int>(family_profiles_.size()));
    const int old = family_focus_;
    if (input.nav == Direction::left)
        --family_focus_;
    if (input.nav == Direction::right)
        ++family_focus_;
    family_focus_ = std::clamp(family_focus_, 0, count - 1);
    if (old != family_focus_)
        feedback.play(audio::Cue::focus);
    if (!family_mandatory_ && (input.is_pressed(Action::back) || input.is_pressed(Action::r3)))
    {
        family_open_ = false;
        return;
    }
    if (input.is_pressed(Action::confirm))
    {
        apply_family_profile(family_focus_);
        g_family_picked_this_launch = true;
        family_mandatory_ = false;
        family_open_ = false;
        show_tab(kHome, false);
        feedback.play(audio::Cue::select);
    }
}

void App::draw_family_picker(ui::Canvas &canvas) const
{
    const bool covering_boot =
        family_start_pending_ && !g_family_picked_this_launch && !language_open_ && !license_open_;
    if (!family_open_ && !covering_boot)
        return;
    const_cast<App *>(this)->ensure_family_profiles_loaded();
    auto &draw = canvas.list;
    const auto &fonts = canvas.fonts;
    const auto &theme = shared_.theme;
    // 100% opaque themed backdrop — never exposes adult posters/titles behind "Qui est-ce ?"
    draw.gradient_rect({0, 0, 1920, 1080}, 0,
                       gfx::mix(tone::night, tone::accent, 0.14f),
                       tone::night);
    draw.glow({560, 140, 800, 420}, 200.0f, 260.0f, tone::accent.with_alpha(0.18f));
    draw_mark(draw, kMargin + 22.0f, kHeaderY, 48.0f);
    ui::text(draw, fonts.display, "apazplayer", kMargin + 58.0f, baseline_for(kHeaderY, 30.0f),
             30.0f, theme.text);
    if (!family_open_)
        return;
    const int count = std::min(5, static_cast<int>(family_profiles_.size()));
    const float card_w = count >= 5 ? 200.0f : 220.0f;
    const float gap = count >= 5 ? 40.0f : 52.0f;
    const float start_x = (1920.0f - (count * card_w + (count - 1) * gap)) * 0.5f;
    for (int i = 0; i < count; ++i)
    {
        const auto &prof = family_profiles_[static_cast<size_t>(i)];
        const Color col = Color::rgb(prof.color);
        const float cx = start_x + i * (card_w + gap);
        const bool sel = (i == family_focus_);
        const float pad = sel ? 18.0f : -2.0f;
        const Rect avatar{cx - pad, 390.0f - pad, card_w + pad * 2.0f, card_w + pad * 2.0f};
        if (sel)
            draw.glow(avatar.inset(-16.0f), 28.0f, 32.0f, kWhite.with_alpha(0.22f));
        draw.bordered_rect(avatar, sel ? 24.0f : 20.0f, col.with_alpha(sel ? 0.30f : 0.12f),
                           sel ? 5.0f : 1.5f, sel ? kWhite : kWhite.with_alpha(0.18f));
        const std::string eff_url = prof.avatar_url.empty()
                                        ? default_avatar_for_profile(prof.id, prof.kids)
                                        : prof.avatar_url;
        const ImageTexture img = shared_.images.find(eff_url);
        if (img.id != 0 && img.width > 0 && img.height > 0)
        {
            const Rect inner = avatar.inset(sel ? 6.0f : 4.0f);
            draw.image(img.id, inner, {0, 0, 1, 1}, sel ? kWhite : Color::rgb(0x8899aa));
            if (!sel)
                draw.rounded_rect(inner, 16.0f, Color::rgb(0x050a14, 0.50f));
        }
        else
        {
            std::string initial = prof.name.empty() ? "?" : prof.name.substr(0, 1);
            if (initial[0] >= 'a' && initial[0] <= 'z')
                initial[0] = static_cast<char>(initial[0] - 'a' + 'A');
            ui::text(draw, fonts.display, initial, avatar.cx(), avatar.cy() + 26.0f, sel ? 88.0f : 72.0f,
                     sel ? col : col.with_alpha(0.45f), gfx::Align::center);
        }
        ui::text(draw, fonts.semibold, tr(prof.name.c_str()), avatar.cx(), sel ? 682.0f : 668.0f,
                 sel ? 34.0f : 28.0f, sel ? kWhite : theme.text_muted.with_alpha(0.55f),
                 gfx::Align::center);
    }
    if (member_qr_size_ > 0 && !member_qr_.empty())
    {
        const float qr_px = 86.0f;
        const float pill_w = 340.0f;
        const float pill_h = 108.0f;
        const Rect pill{1920.0f - kMargin - pill_w, 1080.0f - 62.0f - pill_h, pill_w, pill_h};
        draw.bordered_rect(pill, 16.0f, Color::rgb(0x0b1222, 0.58f), 1.0f,
                           kWhite.with_alpha(0.12f));
        const float qleft = pill.x + 11.0f;
        const float qtop = pill.y + 11.0f;
        draw.rounded_rect({qleft, qtop, qr_px, qr_px}, 10.0f, kWhite);
        const float pad = 6.0f;
        const float cell = (qr_px - pad * 2.0f) / static_cast<float>(member_qr_size_);
        for (int y = 0; y < member_qr_size_; ++y)
            for (int x = 0; x < member_qr_size_; ++x)
                if (member_qr_[static_cast<std::size_t>(y * member_qr_size_ + x)])
                    draw.rounded_rect({qleft + pad + x * cell, qtop + pad + y * cell, cell + 0.15f, cell + 0.15f},
                                      0.0f, Color::rgb(0x06101f));
        ui::text(draw, fonts.semibold, tr("Personnaliser les profils"), qleft + qr_px + 16.0f,
                 pill.y + 46.0f, 18.0f, theme.text.with_alpha(0.92f));
        if (!license_.member_code.empty())
            ui::text(draw, fonts.mono, license_.member_code, qleft + qr_px + 16.0f,
                     pill.y + 74.0f, 16.0f, Color::rgb(0x7dede5, 0.85f));
    }
}

void App::draw_language_picker(ui::Canvas &canvas) const
{
    if(!language_open_)return;
    auto &draw=canvas.list;const auto &fonts=canvas.fonts;const auto &theme=shared_.theme;
    const std::string_view active_lang = interface_language();
    const bool is_cjk = active_lang == "ja" || active_lang == "zh";
    const char *check_mark = is_cjk ? "[OK]" : "✓";
    // Same full-screen opaque themed backdrop + official bird logo as the Profile Picker
    draw.gradient_rect({0,0,1920,1080},0,gfx::mix(tone::night,tone::accent,0.14f),tone::night);
    draw.glow({560,120,800,420},200.0f,260.0f,tone::accent.with_alpha(0.18f));
    draw_mark(draw,kMargin+22.0f,kHeaderY,48.0f);
    ui::text(draw,fonts.display,"apazplayer",kMargin+58.0f,baseline_for(kHeaderY,30.0f),30.0f,theme.text);
    ui::text(draw,fonts.semibold,tr("Choisir la langue"),960.0f,210.0f,46.0f,theme.text,gfx::Align::center);
    ui::text(draw,fonts.regular,tr("Appliquée immédiatement"),960.0f,252.0f,22.0f,theme.text_muted,gfx::Align::center);
    for(int i=0;i<kQuickLanguageCount;++i)
    {
        const int col = i % 2;
        const int r = i / 2;
        const Rect row{430.f + col * 542.f, 304.f + r * 78.f, 518.f, 66.f};
        const bool sel = (i==language_choice_);
        const bool active = (shared_.settings.interface_language==kQuickLanguages[i]);
        draw.bordered_rect(row,16.f,sel?tone::accent.with_alpha(.22f):kWhite.with_alpha(.045f),
                           sel?2.5f:1.f,sel?kWhite:kWhite.with_alpha(active?.45f:.10f));
        const std::string name=language_name(kQuickLanguages[i]);const auto &face=face_for(fonts,fonts.semibold,name);
        ui::text(draw,face,readable(face,name),row.x+28.f,row.y+43.f,26,sel?kWhite:theme.text);
        if(active)
            ui::text(draw,fonts.semibold,check_mark,row.x+row.w-(is_cjk ? 72.f : 44.f),row.y+43.f,is_cjk ? 20 : 25,tone::accent);
    }
    ui::text(draw,fonts.regular,
             language_first_launch_ ? tr("Croix · Enregistrer") : tr("Croix · Enregistrer     Rond · Annuler"),
             960.f,900.f,21,theme.text_muted,gfx::Align::center);
}

void App::draw_settings(ui::Canvas &canvas) const
{
    if(!settings_advanced_)
    {
        auto &draw=canvas.list;const auto &fonts=canvas.fonts;const auto &theme=shared_.theme;
        ui::text(draw,fonts.regular,tr("Choisissez une ambiance. Vos préférences sont mémorisées sur cette console."),kMargin,178,23,theme.text_muted);
        // Option 2: discreet update pill aligned top-right above "Votre espace" (x=1824 right edge)
        const bool has_update = !update_available_version_.empty();
        const std::string upd_text =
            has_update
                ? (std::string(tr("Mise à jour v")) + update_available_version_ +
                   " · ProsperoStore / apazplayer.com")
                : (std::string(tr("À jour")) + " · " + version_);
        const float upd_font_sz = 16.5f;
        const auto &upd_face = face_for(fonts, fonts.semibold, upd_text);
        const std::string upd_shown = upd_face.font->fit(readable(upd_face, upd_text), upd_font_sz, 620.0f);
        const float upd_text_w = upd_face.measure(upd_shown, upd_font_sz);
        const float upd_w = std::min(680.0f, upd_text_w + 54.0f);
        const Rect upd_pill{1824.0f - upd_w, 150.0f, upd_w, 38.0f};
        draw.bordered_rect(upd_pill, 19.0f,
                           has_update ? tone::accent.with_alpha(0.14f) : tone::night.with_alpha(0.55f),
                           1.2f,
                           has_update ? tone::accent.with_alpha(0.65f) : theme.outline.with_alpha(0.6f));
        draw.rounded_rect({upd_pill.x + 16.0f, upd_pill.y + 14.0f, 10.0f, 10.0f}, 5.0f,
                          has_update ? tone::accent : Color::rgb(0x4ade80));
        ui::text(draw, upd_face, upd_shown, upd_pill.x + 34.0f, upd_pill.y + 25.0f,
                 upd_font_sz, has_update ? tone::accent : theme.text_muted);
        const Rect qr_card{96,224,472,284},appearance{592,224,594,284},space{1210,224,614,284},comfort{96,538,1090,320},more{1210,538,614,320};
        for(const auto &box:{appearance,space,comfort,more})draw_glass(canvas,theme,box,22.0f);
        draw_glass(canvas,theme,qr_card,22.0f);
        draw.bordered_rect(qr_card,22.0f,kClear,1.6f,tone::accent.with_alpha(0.55f));

        // Embedded live scannable QR Code card (left)
        const bool use_member_qr = member_qr_size_ > 0 && !member_qr_.empty();
        const auto &qr_mods = use_member_qr ? member_qr_ : license_qr_;
        const int qr_sz = use_member_qr ? member_qr_size_ : license_qr_size_;
        const float qr_box_max = 220.0f;
        const float qr_box_x = qr_card.x + 22.0f;
        const float qr_box_y = qr_card.y + 32.0f;
        if (qr_sz > 0 && !qr_mods.empty())
        {
            const float cell = std::floor(qr_box_max / (qr_sz + 6));
            const float size = cell * (qr_sz + 6);
            const float offset = std::floor((qr_box_max - size) * 0.5f);
            const float rtl_w = draw.rtl_width();
            const float ql = rtl_w > 0.0f ? (rtl_w - (qr_box_x + offset + size)) : (qr_box_x + offset);
            gfx::ScopedRtl ltr(draw, 0.0f);
            draw.rounded_rect({ql, qr_box_y + offset, size, size}, 12.0f, Color::rgb(0xffffff));
            for (int y = 0; y < qr_sz; ++y)
                for (int x = 0; x < qr_sz; ++x)
                    if (qr_mods[static_cast<std::size_t>(y * qr_sz + x)])
                        draw.rounded_rect({ql + (x + 3) * cell, qr_box_y + offset + (y + 3) * cell, cell, cell},
                                          0.0f, Color::rgb(0x000000));
        }
        else
        {
            draw.bordered_rect({qr_box_x, qr_box_y, qr_box_max, qr_box_max}, 12.0f,
                               tone::night.with_alpha(0.6f), 1.0f, theme.outline);
            ui::text(draw, fonts.semibold, "QR", qr_box_x + qr_box_max * 0.5f, qr_box_y + qr_box_max * 0.5f + 8.0f,
                     28.0f, theme.text_muted, gfx::Align::center);
        }
        const float qinfo_x = qr_card.x + 260.0f;
        ui::text(draw, fonts.semibold, tr("AJOUTER MA PLAYLIST"), qinfo_x, qr_card.y + 51.0f, 15, theme.text_muted);
        ui::text(draw, fonts.mono, license_.member_code.empty() ? "..." : license_.member_code,
                 qinfo_x, qr_card.y + 87.0f, 24, tone::accent);
        ui::text(draw, fonts.regular, tr("Scanner avec votre téléphone"), qinfo_x, qr_card.y + 121.0f, 14, theme.text_muted);
        ui::text(draw, fonts.mono, "panel.apazplayer.com", qinfo_x, qr_card.y + 161.0f, 15, tone::accent);
        ui::text(draw, fonts.regular, tr("M3U / Xtream en 30 s"), qinfo_x, qr_card.y + 185.0f, 15, theme.text_muted);
        const std::string qr_status =
            license_.status == "active_lifetime"
                ? tr("Actif À vie")
                : (license_.status == "active_1y"
                       ? tr("Actif 1 An")
                       : (license_.status == "trial"
                              ? (std::string((license_.offer_claimed || license_.days_remaining > 30) ? tr("Offert") : tr("Essai")) + " " +
                                 std::to_string(std::max(0, license_.days_remaining)) + tr("j"))
                              : tr("Expiré")));
        draw.bordered_rect({qinfo_x, qr_card.y + 209.0f, 190, 36}, 18, tone::accent.with_alpha(0.14f), 1.2f,
                           tone::accent.with_alpha(0.55f));
        ui::text(draw, fonts.semibold, qr_status, qinfo_x + 95.0f, qr_card.y + 233.0f, 16, tone::accent, gfx::Align::center);

        // Full-app atmospheric theme cards (middle)
        ui::text(draw,fonts.semibold,tr("Thème & ambiance"),appearance.x+26.0f,appearance.y+45.0f,26,theme.text);
        ui::text(draw,fonts.regular,tr("Transforme toute l’application (fond animé & couleurs)."),appearance.x+26.0f,appearance.y+79.0f,17.5f,theme.text_muted);
        const int order[8] = {4, 5, 6, 7, 3, 1, 2, 0};
        const char *names[8] = {tr("Aurore"), tr("Noir OLED"), tr("Obsidian Or"), tr("Cinéma"),
                                tr("Chill"),  tr("Tropical"),  tr("Zen"),         tr("Vice")};
        for (int i = 0; i < 8; ++i)
        {
            const int id = order[i];
            const int col = i % 4;
            const int row_i = i / 4;
            const ThemeSkin &skin = theme_skin(id);
            const Rect box{appearance.x + 24.0f + col * 139.0f,
                           appearance.y + 106.0f + row_i * 80.0f, 129.0f, 66.0f};
            const bool focused = settings_focus_ == 0 && settings_theme_focus_ == id;
            const bool active = shared_.settings.theme == id;
            draw.bordered_rect(box, 10, active ? skin.accent.with_alpha(0.14f) : tone::night,
                               focused ? 2.5f : 1.0f,
                               focused ? skin.accent : (active ? skin.accent.with_alpha(0.55f) : theme.outline));
            auto &instances = const_cast<std::vector<gfx::Instance>&>(draw.instances());
            instances.back().extra[3] = 4096;
            // Compact vertical two-tone swatch on the left
            draw.rounded_rect({box.x + 10.0f, box.y + 13.0f, 16.0f, 22.0f}, 4.0f, skin.sky1);
            instances.back().extra[3] = 4096;
            draw.rounded_rect({box.x + 10.0f, box.y + 39.0f, 16.0f, 14.0f}, 4.0f, skin.accent);
            instances.back().extra[3] = 4096;
            const float label_x = box.x + 34.0f;
            const float label_w = active ? 70.0f : 86.0f;
            ui::text(draw, fonts.semibold,
                     fonts.semibold.font->fit(names[i], 14.5f, label_w),
                     label_x, box.y + 38.0f, 14.5f, theme.text);
            if (active)
                ui::text(draw, fonts.semibold, "✓", box.x + box.w - 12.0f, box.y + 39.0f,
                         15.0f, skin.accent, gfx::Align::right);
        }

        ui::text(draw,fonts.semibold,tr("Votre espace"),1240,space.y+47.0f,28,theme.text);
        if(!license_.member_code.empty())
        {
            const Rect mc_pill{1492,space.y+19.0f,302,38};
            draw.bordered_rect(mc_pill,9,tone::accent.with_alpha(0.12f),1.2f,tone::accent.with_alpha(0.5f));
            ui::text(draw,fonts.mono,std::string(tr("Code : "))+license_.member_code,mc_pill.x+151.f,mc_pill.y+26.f,18,tone::accent,gfx::Align::center);
        }
        const auto *source=shared_.model.saved_source(shared_.model.selected_source_id());
        const std::string name=source&&shared_.model.is_set_up(shared_.model.active_source())?source->name:tr("Aucune source");
        const auto &face=face_for(fonts,fonts.semibold,name);
        ui::text(draw,face,face.font->fit(readable(face,name),25,544),1240,space.y+104.0f,25,tone::accent);
        ui::text(draw,fonts.regular,group_digits(shared_.model.counts().channels)+tr(" chaînes"),1240,space.y+148.0f,22,theme.text_muted);
        ui::text(draw,fonts.regular,tr("Favoris et historique conservés sur cette PS5."),1240,space.y+192.0f,20,theme.text_muted);
        const Rect source_button{1240,space.y+213.0f,554,48};
        draw.bordered_rect(source_button,13.0f,settings_focus_==5?tone::accent:tone::panel_lit.with_alpha(0.85f),settings_focus_==5?0.0f:1.0f,theme.outline);
        ui::text(draw,fonts.semibold,tr("Gérer mes sources"),1261,space.y+244.0f,21,settings_focus_==5?tone::ink:theme.text);
        ui::text(draw,fonts.semibold,"›",source_button.x+source_button.w-24.0f,space.y+244.0f,24,settings_focus_==5?tone::ink:theme.text_muted,gfx::Align::right);
        ui::text(draw,fonts.semibold,tr("Votre confort"),126,comfort.y+43.0f,28,theme.text);
        const char *labels[]={tr("Réduire les animations"),tr("Sons de l’interface"),tr("Agrandir les textes"),tr("Masquer les contenus adultes (+18)")};
        const bool values[]={shared_.settings.reduced_motion,shared_.settings.sounds,shared_.settings.larger_text,shared_.settings.hide_adult};
        for(int i=0;i<4;++i)
        {
            const Rect box{120,comfort.y+65.0f+i*60.f,1042,54};
            const bool focused=settings_focus_==i+1;
            draw.bordered_rect(box,13.0f,focused?tone::accent.with_alpha(0.12f):tone::night.with_alpha(0.35f),focused?2.0f:1.0f,focused?tone::accent:theme.outline.with_alpha(0.55f));
            ui::text(draw,fonts.regular,labels[i],142,box.y+35,22,theme.text);
            // Modern pill toggle switch
            const Rect track{1084,box.y+13.0f,56,28};
            draw.rounded_rect(track,14.0f,values[i]?tone::accent:Color::rgb(0x283548));
            const float knob_x=values[i]?(track.x+track.w-24.0f):(track.x+4.0f);
            draw.rounded_rect({knob_x,track.y+4.0f,20,20},10.0f,values[i]?tone::ink:Color::rgb(0xdbe7f3));
            ui::text(draw,fonts.semibold,values[i]?tr("Activé"):tr("Désactivé"),1068,box.y+35,18,values[i]?tone::accent:theme.text_muted,gfx::Align::right);
        }
        ui::text(draw,fonts.semibold,tr("Lecture et application"),1240,more.y+41.0f,26,theme.text);
        const Rect lic_btn{1240,more.y+61.0f,554,48},advanced{1240,more.y+117.0f,554,48},about{1240,more.y+173.0f,554,48},language{1240,more.y+229.0f,554,48};
        std::string lic_label=tr("Activation & Licence (QR / MAC)");
        if(license_.ready)
        {
            if(license_.status=="active_lifetime")lic_label=std::string(tr("Activation & Licence"))+" · "+tr("Actif À vie");
            else if(license_.status=="active_1y")lic_label=std::string(tr("Activation & Licence"))+" · "+tr("Actif 1 An");
            else if(license_.status=="trial")lic_label=std::string(tr("Activation & Licence"))+" · "+((license_.offer_claimed||license_.days_remaining>30)?tr("Offert"):tr("Essai"))+" "+std::to_string(std::max(0,license_.days_remaining))+tr("j");
            else lic_label=std::string(tr("Activation & Licence"))+" · "+tr("Expiré");
        }
        draw.bordered_rect(lic_btn,13.0f,settings_focus_==6?tone::accent:tone::accent.with_alpha(0.14f),1.5f,tone::accent.with_alpha(0.6f));
        ui::text(draw,fonts.semibold,lic_label,1261,lic_btn.y+32.0f,20,settings_focus_==6?tone::ink:tone::accent);
        ui::text(draw,fonts.semibold,"›",lic_btn.x+lic_btn.w-24.0f,lic_btn.y+32.0f,24,settings_focus_==6?tone::ink:tone::accent,gfx::Align::right);
        draw.bordered_rect(advanced,13.0f,settings_focus_==7?tone::accent:tone::panel_lit.with_alpha(0.85f),settings_focus_==7?0.0f:1.0f,theme.outline);
        draw.bordered_rect(about,13.0f,settings_focus_==8?tone::accent:tone::accent.with_alpha(0.10f),1.2f,tone::accent.with_alpha(0.45f));
        ui::text(draw,fonts.semibold,tr("Paramètres avancés du lecteur"),1261,advanced.y+32.0f,20,settings_focus_==7?tone::ink:theme.text);
        ui::text(draw,fonts.semibold,"›",advanced.x+advanced.w-24.0f,advanced.y+32.0f,24,settings_focus_==7?tone::ink:theme.text_muted,gfx::Align::right);
        ui::text(draw,fonts.semibold,tr("Espace Membre & Support (QR)"),1261,about.y+32.0f,20,settings_focus_==8?tone::ink:tone::accent);
        ui::text(draw,fonts.semibold,"›",about.x+about.w-24.0f,about.y+32.0f,24,settings_focus_==8?tone::ink:tone::accent,gfx::Align::right);
        draw.bordered_rect(language,13.0f,settings_focus_==9?tone::accent:tone::panel_lit.with_alpha(0.85f),settings_focus_==9?2.0f:1.0f,settings_focus_==9?theme.focus:theme.outline);
        const std::string language_label=std::string(tr("Langue de l’interface"))+" · "+language_name(shared_.settings.interface_language);
        const auto &language_face=face_for(fonts,fonts.semibold,language_label);
        ui::text(draw,language_face,language_face.font->fit(readable(language_face,language_label),20,486),1261,language.y+32.0f,20,settings_focus_==9?tone::ink:theme.text);
        ui::text(draw,fonts.semibold,"›",language.x+language.w-24.0f,language.y+32.0f,24,settings_focus_==9?tone::ink:theme.text_muted,gfx::Align::right);
        ui::text(draw,fonts.regular,"PS5 · "+version_+" · "+tr("Mises à jour manuelles"),1240,more.y+307.0f,17,theme.text_muted);
        return;
    }
    gfx::DrawList &list = canvas.list;
    const ui::Fonts &fonts = canvas.fonts;
    const ui::Theme &theme = shared_.theme;
    const bool reduced = shared_.settings.reduced_motion;
    ui::Painter paint(list, fonts, theme, canvas.glass);

    list.push_opacity(tween::stagger(page_age_, 0, 0.06f, 0.45f));
    ui::text(list, fonts.semibold, tr("HOW THE MENUS BEHAVE"), kMargin, 162.0f, 18.0f, tone::accent,
             gfx::Align::left, 4.0f);
    paint.heading(tr("Settings"), kMargin - 3.0f, 224.0f, 60.0f);
    list.pop_opacity();

    list.push_opacity(tween::stagger(page_age_, 1, 0.06f, 0.45f));
    draw_glass(canvas, theme, kSettingsPanel, 26.0f);
    form_.draw(canvas);
    list.pop_opacity();

    // ---- what the app holds right now ----
    const Model &model = shared_.model;
    const float in = tween::stagger(page_age_, 2, 0.06f, 0.45f);
    list.push_opacity(in);
    list.push_transform(1.0f, 0.0f, 0.0f, reduced ? 0.0f : 24.0f * (1.0f - in), 0.0f);
    draw_glass(canvas, theme, kGlancePanel, 26.0f);
    const float x = kGlancePanel.x + 40.0f;
    const float right = kGlancePanel.x + kGlancePanel.w - 40.0f;
    float y = kGlancePanel.y + 56.0f;
    ui::text(list, fonts.semibold, tr("AT A GLANCE"), x, y, 16.0f, tone::accent, gfx::Align::left,
             3.0f);
    y += 22.0f;
    const auto fact = [&](const char *label, const std::string &value)
    {
        y += 58.0f;
        ui::text(list, fonts.regular, label, x, y, 23.0f, theme.text_muted);
        ui::text(list, fonts.semibold, value, right, y, 23.0f, theme.text, gfx::Align::right);
        list.rounded_rect({x, y + 22.0f, right - x, 1.0f}, 0.0f, kWhite.with_alpha(0.1f));
    };
    fact(tr("Source"), source_label(model.active_source()));
    fact(tr("Channels"),
         model.has_catalog() ? group_digits(model.counts().channels) : tr("None yet"));
    fact(tr("Movies"), title_count(model.counts().movies));
    fact(tr("TV shows"), title_count(model.counts().shows));
    fact(tr("Favorites"), group_digits(model.group_size(Group::favorites)));
    fact(tr("Recent channels"), group_digits(model.group_size(Group::recent)));
    ui::paragraph(list, fonts.regular,
                  tr("Who made ApazPlayer, and how channels get here, is on the About tab."), x,
                  y + 76.0f, 21.0f, right - x, 30.0f, theme.text_muted, 3);
    list.pop_transform();
    list.pop_opacity();
}

void App::draw_about(ui::Canvas &canvas) const
{
    if(legal_open_){draw_licenses(canvas);return;}
    auto &draw=canvas.list;const auto &fonts=canvas.fonts;const auto &theme=shared_.theme;
    ui::text(draw,fonts.semibold,tr("À propos d’ApazPlayer"),kMargin,215,46,theme.text);
    draw.bordered_rect({96,282,1728,632},20,tone::panel,1,theme.outline);
    draw_mark(draw,179,373,74);
    ui::text(draw,fonts.display,"ApazPlayer",240,391,53,theme.text);
    ui::text(draw,fonts.mono,tr("Version ")+version_,240,436,22,theme.text_muted);
    ui::text(draw,fonts.semibold,tr("Développé par ApazStudio"),240,468,19,tone::accent);
    ui::paragraph(draw,fonts.regular,tr("Votre lecteur IPTV personnel sur PS5."),144,516,28,1120,40,theme.text,2);
    ui::paragraph(draw,fonts.regular,tr("Retrouvez vos chaînes, films et séries dans une interface conçue pour votre confort."),144,587,25,1120,38,theme.text_muted,3);
    ui::paragraph(draw,fonts.regular,tr("ApazPlayer ne fournit aucun programme. Ajoutez votre propre source dans Sources. Vos favoris et vos réglages restent sur cette console."),144,696,22,1120,33,theme.text_muted,3);

    // Support & Help QR code card (panel.apazplayer.com/support?lang=...)
    static std::string support_qr_url;
    static int support_qr_size = 0;
    static std::vector<bool> support_qr;
    const char *active_lang = interface_language();
    const std::string support_target =
        (active_lang && *active_lang)
            ? std::string("https://panel.apazplayer.com/support?lang=") + active_lang
            : std::string("https://panel.apazplayer.com/support");
    if (support_qr_url != support_target)
    {
        support_qr_url = support_target;
        support_qr_size = 0;
        support_qr.clear();
        uint8_t temp[qrcodegen_BUFFER_LEN_FOR_VERSION(5)];
        uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(5)];
        if (qrcodegen_encodeText(support_target.c_str(), temp, qr,
                                 qrcodegen_Ecc_MEDIUM, 1, 5, qrcodegen_Mask_AUTO, true))
        {
            support_qr_size = qrcodegen_getSize(qr);
            support_qr.resize(static_cast<std::size_t>(support_qr_size * support_qr_size));
            for (int y = 0; y < support_qr_size; ++y)
                for (int x = 0; x < support_qr_size; ++x)
                    support_qr[static_cast<std::size_t>(y * support_qr_size + x)] =
                        qrcodegen_getModule(qr, x, y);
        }
    }
    const Rect support_card{1320, 316, 408, 466};
    draw.bordered_rect(support_card, 16, tone::night, 1.5f, tone::accent.with_alpha(0.55f));
    ui::text(draw, fonts.semibold, tr("Espace Membre & Support"), support_card.x + 204.0f, support_card.y + 42.0f,
             22, tone::accent, gfx::Align::center);
    if (support_qr_size > 0)
    {
        const float cell = std::floor(264.0f / (support_qr_size + 6));
        const float qr_px = cell * (support_qr_size + 6);
        const float qr_left_logical = support_card.x + (support_card.w - qr_px) * 0.5f;
        const float qr_top = support_card.y + 62.0f;
        const float rtl_w = draw.rtl_width();
        const float qr_left = rtl_w > 0.0f ? (rtl_w - (qr_left_logical + qr_px)) : qr_left_logical;
        gfx::ScopedRtl ltr(draw, 0.0f);
        draw.rounded_rect({qr_left, qr_top, qr_px, qr_px}, 10, Color::rgb(0xffffff));
        for (int y = 0; y < support_qr_size; ++y)
            for (int x = 0; x < support_qr_size; ++x)
                if (support_qr[static_cast<std::size_t>(y * support_qr_size + x)])
                    draw.rounded_rect({qr_left + (x + 3) * cell, qr_top + (y + 3) * cell, cell, cell},
                                      0, Color::rgb(0x06101f));
    }
    const Rect code_pill{support_card.x + 44.0f, support_card.y + 344.0f, 320.0f, 66.0f};
    draw.bordered_rect(code_pill, 12, tone::panel_lit, 1.2f, tone::accent.with_alpha(0.45f));
    ui::text(draw, fonts.semibold, tr("CODE MEMBRE"), code_pill.x + 160.0f,
             code_pill.y + 24.0f, 14, theme.text_muted, gfx::Align::center);
    const std::string member_display = license_.member_code.empty() ? "—" : license_.member_code;
    ui::text(draw, fonts.mono, member_display, code_pill.x + 160.0f,
             code_pill.y + 52.0f, 22, tone::accent, gfx::Align::center);
    ui::text(draw, fonts.mono, "apazplayer.com/support", support_card.x + 204.0f,
             support_card.y + 444.0f, 18, theme.text_muted, gfx::Align::center);
    const Rect button{144,804,1584,64};draw.bordered_rect(button,10,tone::panel_lit,2,tone::accent);
    ui::text(draw,fonts.semibold,tr("Licences et composants tiers"),170,846,24,theme.text);
    ui::text(draw,fonts.regular,tr("Croix · Ouvrir"),1695,846,21,tone::accent,gfx::Align::right);
}

void App::draw_licenses(ui::Canvas &canvas) const
{
    gfx::DrawList &list = canvas.list;
    const ui::Fonts &fonts = canvas.fonts;
    const ui::Theme &theme = shared_.theme;
    const bool reduced = shared_.settings.reduced_motion;
    ui::Painter paint(list, fonts, theme, canvas.glass);
    const Color rule_color = kWhite.with_alpha(0.12f);

    list.push_opacity(tween::stagger(page_age_, 0, 0.06f, 0.45f));
    ui::text(list, fonts.semibold, tr("Licences et composants tiers"), kMargin, 162.0f, 18.0f,
             tone::accent, gfx::Align::left, 4.0f);
    paint.heading(tr("Licences et composants tiers"), kMargin - 3.0f, 224.0f, 60.0f);
    list.pop_opacity();

    // A panel is written from the top down: each piece leaves `y` where the
    // next one starts.
    float x = 0.0f;
    float width = 0.0f;
    float y = 0.0f;
    const auto kicker = [&](const char *words)
    {
        ui::text(list, fonts.semibold, words, x, y, 16.0f, tone::accent, gfx::Align::left, 3.0f);
        y += 36.0f;
    };
    const auto words = [&](const char *value, Color color, int lines, float size = 22.0f) {
        y = ui::paragraph(list, fonts.regular, value, x, y, size, width, size + 9.0f, color, lines);
    };
    const auto rule = [&]()
    {
        list.rounded_rect({x, y - 6.0f, width, 1.0f}, 0.0f, rule_color);
        y += 32.0f;
    };

    // ---- who made it, and whose work it stands on ----
    list.push_opacity(tween::stagger(page_age_, 1, 0.06f, 0.45f));
    draw_glass(canvas, theme, kCreditsPanel, 26.0f);
    x = kCreditsPanel.x + 40.0f;
    width = kCreditsPanel.w - 80.0f;
    y = kCreditsPanel.y + 52.0f;
    const float right = x + width;
    ui::text(list, fonts.semibold, tr("PROJECT CREDITS"), x, y, 16.0f, tone::accent,
             gfx::Align::left, 3.0f);
    // Clean full-width identity header: ApazPlayer on the left, ApazStudio on the right.
    const float header_y = y + 58.0f;
    draw_mark(list, x + 30.0f, header_y - 4.0f, 64.0f);
    paint.heading("ApazPlayer", x + 78.0f, header_y + 4.0f, 40.0f);
    ui::text(list, fonts.mono, tr("Version ") + version_, x + 78.0f, header_y + 34.0f, 19.0f,
             theme.text_muted);
    ui::text(list, fonts.semibold, "ApazStudio", right, header_y + 4.0f, 24.0f, tone::accent,
             gfx::Align::right);
    ui::text(list, fonts.mono, "apazplayer.com", right, header_y + 34.0f, 18.0f, theme.text_muted,
             gfx::Align::right);
    y = header_y + 72.0f;
    rule();
    // Primary developer credit
    kicker("APAZSTUDIO");
    y = ui::paragraph(
            list, fonts.regular,
            tr("Développé et maintenu par ApazStudio, studio de développement spécialisé en "
               "logiciel."),
            x, y, 22.0f, width, 31.0f, theme.text, 3) +
        6.0f;
    y = ui::paragraph(
            list, fonts.regular,
            tr("Conception de l’interface PS5, portail QR, 13 langues et optimisations vidéo 4K."),
            x, y, 20.0f, width, 28.0f, theme.text_muted, 3) +
        14.0f;
    rule();
    // Upstream open-source attribution (GPL-3.0)
    kicker(tr("BASE TECHNIQUE & LICENCE"));
    y = ui::paragraph(
            list, fonts.regular,
            tr("Basé sur ProsperoTV de BlackBearReloaded, ThatGuyKalvin et ses contributeurs. "
               "Logiciel libre sous licence GNU GPL, version 3 ou ultérieure."),
            x, y, 20.0f, width, 28.0f, theme.text_muted, 4) +
        14.0f;
    rule();
    // Third-party components
    kicker(tr("COMPOSANTS TIERS"));
    ui::paragraph(list, fonts.regular,
                  tr("FFmpeg · SQLite · OpenGL · HarfBuzz · FriBidi · ElevenLabs (effets "
                     "sonores)."),
                  x, y, 19.0f, width, 27.0f, theme.text_muted, 2);
    list.pop_opacity();

    // ---- how channels get here ----
    const float in = tween::stagger(page_age_, 2, 0.06f, 0.45f);
    list.push_opacity(in);
    list.push_transform(1.0f, 0.0f, 0.0f, reduced ? 0.0f : 24.0f * (1.0f - in), 0.0f);
    draw_glass(canvas, theme, kGuidePanel, 26.0f);
    x = kGuidePanel.x + 40.0f;
    width = kGuidePanel.w - 80.0f;
    y = kGuidePanel.y + 56.0f;
    ui::text(list, fonts.semibold, tr("GETTING STARTED"), x, y, 16.0f, tone::accent,
             gfx::Align::left, 3.0f);
    paint.heading(tr("Sources for your TV"), x - 2.0f, y + 66.0f, 40.0f);
    y += 126.0f;
    const float column = x + 150.0f;
    const auto way = [&](const char *label, const char *value)
    {
        ui::text(list, fonts.semibold, label, x, y, 16.0f, theme.text_muted, gfx::Align::left,
                 2.0f);
        ui::text(list, fonts.regular, fonts.regular.font->fit(value, 22.0f, x + width - column),
                 column, y, 22.0f, theme.text);
        y += 46.0f;
    };
    way(tr("PLAYLIST"), tr("Any M3U playlist, by its web address"));
    way(tr("ACCOUNT"), tr("An Xtream Codes account from your provider"));
    y -= 6.0f;
    words(tr("Choose and set them up on the Sources tab."), theme.text_muted, 1, 21.0f);
    rule();
    kicker(tr("PLAYBACK"));
    words(
        tr("H.264, HEVC and VP9 video, up to 4K, through the console's own decoder. When a channel "
           "lists several addresses they are tried in turn."),
        theme.text, 3);
    rule();
    kicker(tr("GOOD TO KNOW"));
    words(tr("ApazPlayer hosts no streams of its own: every channel plays from the address its "
             "playlist gives, and channels come and go without notice. Your sources, favorites and "
             "recent channels stay on this console."),
          theme.text, 4);
    list.pop_transform();
    list.pop_opacity();
}

App::TuningBar App::tuning_bar()
{
    return {kTuningBar, tone::accent, kTuningStart};
}

void App::draw_tuning(Frame &frame, const std::string &channel_id, float t,
                      float preview_fill) const
{
    draw(frame, false);
    const ui::Theme &theme = shared_.theme;
    const ui::Fonts &fonts = shared_.fonts;
    const std::optional<iptv::ChannelView> channel = shared_.model.find(channel_id);
    ui::Canvas over{frame.overlay, fonts, glass_texture_, shared_.clock};
    gfx::DrawList &list = frame.overlay;
    const float in = tween::clamp01(t);
    const float eased = in * in * (3.0f - 2.0f * in);
    const bool reduced = shared_.settings.reduced_motion;

    list.push_opacity(eased);
    // The menu goes behind frosted glass, then into the dark.
    // A little larger than the screen: its hairline of light stays outside.
    draw_glass(over, theme, {-8.0f, -8.0f, kWidth + 16.0f, kHeight + 16.0f}, 0.0f);
    list.rounded_rect({0.0f, 0.0f, kWidth, kHeight}, 0.0f, tone::night.with_alpha(0.64f));

    // The channel's picture, lit in its own colour, settling into place.
    const Color accent = channel ? art_colors(channel->id).accent : tone::ember;
    const float lift = reduced ? 0.0f : 18.0f * (1.0f - eased);
    const float scale = reduced ? 1.0f : 0.94f + 0.06f * eased;
    const Rect set = tv_body(kTuningArt);
    list.glow(set.inset(-40.0f), theme.radius_card + 40.0f, 240.0f, accent.with_alpha(0.28f));
    list.push_transform(scale, kTuningArt.cx(), kTuningArt.cy(), 0.0f, lift);
    list.shadow({set.x, set.y + 28.0f, set.w, set.h}, theme.radius_card, 60.0f,
                Color::rgb(0x000000, 0.55f));
    if (channel)
        draw_channel_art(list, fonts, kTuningArt, theme.radius_card, *channel,
                         shared_.images.find(channel->tvg_logo));
    list.pop_transform();

    // What is opening.
    const float cx = kWidth * 0.5f;
    ui::text(list, fonts.semibold, tr("TUNING IN"), cx, 662.0f + lift * 0.5f, 18.0f, tone::accent,
             gfx::Align::center, 5.0f);
    if (channel)
    {
        const std::string name = shown_name(fonts, *channel);
        const ui::FontRef &face = title_face(fonts, name);
        const float size = face.measure(name, 60.0f) <= 1300.0f ? 60.0f : 46.0f;
        ui::text(list, face, face.font->fit(name, size, 1300.0f), cx, 740.0f + lift * 0.5f, size,
                 theme.text, gfx::Align::center);
        std::string line = readable(fonts.regular, place_line(*channel));
        const std::string picture = resolution_label(*channel);
        if (!picture.empty())
            line += "  \xC2\xB7  " + picture;
        ui::text(list, fonts.regular, fonts.regular.font->fit(line, 25.0f, 1300.0f), cx,
                 788.0f + lift * 0.5f, 25.0f, theme.text_muted, gfx::Align::center);
    }

    // The bar: its track here; the player fills it (in tone::accent) while the
    // channel opens.
    const float radius = kTuningBar.h * 0.5f;
    list.rounded_rect(kTuningBar, radius, kWhite.with_alpha(0.14f));
    if (preview_fill > 0.0f)
        list.rounded_rect({kTuningBar.x, kTuningBar.y,
                           std::max(kTuningBar.h, kTuningBar.w * tween::clamp01(preview_fill)),
                           kTuningBar.h},
                          radius, tone::accent);
    list.pop_opacity();
    frame.glass = true;
    apply_appearance(frame, shared_.settings);
}

void App::draw_hints(ui::Canvas &canvas) const
{
    if(!settings_advanced_ && (current_page_==kHome || current_page_==kFavorites || current_page_==kCategories || current_page_==kLive || current_page_==kSources || vod_page() || current_page_==kSettings))
    {
        const char *detail=current_page_==kHome?tr("L2 / R2  À l’affiche     Carré  Ma liste     Pavé tactile  Fiche"):
            current_page_==kFavorites?tr("Carré  Retirer de ma liste     Pavé tactile  Fiche"):
            current_page_==kLive?tr("Carré  Favori     Triangle  Rechercher     Pavé tactile  Guide TV"):
            current_page_==kCategories?tr("Triangle  Rechercher une catégorie"):
            current_page_==kSources?tr("Carré  Gérer une source     Options  Actualiser"):
            vod_page()?tr("Carré  Ma liste     Triangle  Rechercher     R3  Trier     Pavé tactile  Fiche"):tr("Préférences enregistrées sur cette console");
        ui::text(canvas.list,canvas.fonts.regular,canvas.fonts.regular.font->fit(detail,18,920),kMargin,1022,18,shared_.theme.text_muted);
        ui::text(canvas.list,canvas.fonts.regular,
                 current_page_==kSettings && !settings_advanced_
                     ? tr("R3  Profils    L1 / R1  Rubriques    Croix  Choisir    Rond  Retour")
                     : tr("L1 / R1  Rubriques    Croix  Choisir    Rond  Retour"),
                 1824,1022,18,shared_.theme.text_muted,gfx::Align::right);
        return;
    }

    ui::Hint hints[9];
    int count = 0;
    if (search_focused_)
        hints[count++] = {ui::Button::cross, tr("Search")};
    else if (tabs_focused_)
    {
        hints[count++] = {ui::Button::dpad, tr("Switch tab")};
        hints[count++] = {ui::Button::cross, tr("Open")};
    }
    else
    {
        switch (current_page_)
        {
        case kHome:
            hints[count++] = {ui::Button::cross, tr("Watch")};
            hints[count++] = {ui::Button::triangle, tr("Search")};
            hints[count++] = {ui::Button::dpad, tr("Choose")};
            break;
        case kLive:
        case kFavorites:
            count = browse_.hints(hints, 5);
            hints[count++] = {ui::Button::touchpad,
                              current_page_ == kFavorites ? tr("Folders") : tr("Categories")};
            hints[count++] = {ui::Button::left_stick,
                              multiview_.pinned()     ? tr("Close picture in picture")
                              : multiview_.choosing() ? tr("Back to multiview")
                                                      : tr("Multiview")};
            break;
        case kSources:
            count = sources_.hints(hints, 7);
            break;
        case kVod:
        case kSeries:
            count = vod_.hints(hints, 7);
            break;
        case kSettings:
            if (form_.uses_horizontal())
                hints[count++] = {ui::Button::dpad, tr("Change")};
            else
                hints[count++] = {ui::Button::cross, tr("Choose")};
            break;
        default:
            break;
        }
    }
    const bool own_hints =
        tabs_focused_ || (current_page_ == kSources &&
                          (sources_.choosing_user_agent() || sources_.choosing_timing()));
    if (!own_hints && current_page_ < kSettings && !vod_page())
        hints[count++] = {ui::Button::options, tr("Update")};
    if (!own_hints && current_page_ != kLive && !vod_page() &&
        !(browsing() && shared_.model.filtering()))
        hints[count++] = {ui::Button::circle, tr("Live TV")};
    ui::HintLayout layout;
    layout.size = 36.0f;
    layout.text_size = 23.0f;
    layout.cy = kHintsY;
    layout.item_gap = 34.0f;
    if (shared_.settings.larger_text && count > 4)
    {
        canvas.list.rounded_rect({0, 962, kWidth, 118}, 0, tone::night);
        const int first_row = (count + 1) / 2;
        layout.cy = 982;
        ui::draw_hints(canvas.list, canvas.fonts, ui::GlyphStyle::dark(), hints, first_row,
                       kWidth - kMargin, true, layout);
        layout.cy = kHintsY;
        ui::draw_hints(canvas.list, canvas.fonts, ui::GlyphStyle::dark(), hints + first_row,
                       count - first_row, kWidth - kMargin, true, layout);
    }
    else
        ui::draw_hints(canvas.list, canvas.fonts, ui::GlyphStyle::dark(), hints, count,
                       kWidth - kMargin, true, layout);
    if (!remote_hint_.empty())
        ui::text(canvas.list, canvas.fonts.regular, remote_hint_, kMargin, 1062.0f, 20.0f,
                 shared_.theme.text_muted);
    // While the diagnostic log is on, every screen says so: it is easy to
    // forget, and whoever looks at a picture of the screen should know too.
    if (diag::enabled())
    {
        const char *kSign = tr("Diagnostic log on");
        const float width = canvas.fonts.semibold.measure(kSign, 20.0f);
        const float right = kWidth - kMargin;
        canvas.list.circle(right - width - 16.0f, 1055.0f, 5.0f, tone::ember);
        ui::text(canvas.list, canvas.fonts.semibold, kSign, right, 1062.0f, 20.0f, tone::accent,
                 gfx::Align::right);
    }
}

void App::draw(Frame &frame, bool themed) const
{
    frame.reset();
    gfx::ScopedRtl scene_direction(frame.scene, interface_rtl() ? kWidth : 0);
    gfx::ScopedRtl overlay_direction(frame.overlay, interface_rtl() ? kWidth : 0);
    frame.glass_texture = glass_texture_;
    if (sleeping_)
    {
        frame.scene.rounded_rect({0, 0, kWidth, kHeight}, 0, Color::rgb(0));
        return;
    }
    frame.backdrop = dusk_sky(lean_.value(), lean_dark_.value(), lean_amount_.value, drift_ * 0.6f);

    // The screens: nothing here frosts anything, so no blurred copy is needed.
    ui::Canvas canvas{frame.scene, shared_.fonts, 0, shared_.clock};
    if (multiview_.is_open())
        multiview_.draw(canvas);
    else
    {
        draw_header(canvas);
        switch (current_page_)
        {
        case kHome:
            home_.draw(canvas);
            break;
        case kLive:
            live_.draw(canvas);
            break;
        case kFavorites:
            home_.draw_saved(canvas);
            break;
        case kSources:
            source_hub_.draw(canvas);
            break;
        case kVod:
        case kSeries:
            vod_.draw(canvas);
            break;
        case kCategories:
            categories_.draw(canvas);
            break;
        case kSettings:
            draw_settings(canvas);
            break;
        default:
            draw_about(canvas);
            break;
        }
        draw_hints(canvas);
    }

    // What floats: glass over the screens.
    ui::Canvas over{frame.overlay, shared_.fonts, glass_texture_, shared_.clock};
    shared_.toasts.draw(over);
    announcements_.draw(over);
    search_.draw(over);
    library_sheet_.draw(over);
    guide_sheet_.draw(over);
    multiview_.draw_picture_in_picture(over);
    failure_.draw(over);
    update_.draw(over);
    storage_dialog_.draw(over);
    share_sheet_.draw(over);
    if (storage_busy_)
    {
        over.list.rounded_rect({0, 0, kWidth, kHeight}, 0, tone::night.with_alpha(0.94f));
        ui::text(over.list, over.fonts.semibold,
                 storage_action_ == StorageAction::share_import
                     ? tr("Importing shared sources and favorites...")
                     : tr("Working with the USB drive..."),
                 kWidth / 2, 490, 40, shared_.theme.text, gfx::Align::center);
        ui::text(over.list, over.fonts.regular,
                 storage_action_ == StorageAction::share_import
                     ? tr("Keep ApazPlayer open until this finishes.")
                     : tr("Keep the drive connected until this finishes."),
                 kWidth / 2, 555, 26, shared_.theme.text_muted, gfx::Align::center);
        over.list.arc(kWidth / 2, 635, 22, 4, shared_.clock * 4, 2.2f, tone::accent);
    }
    if (pairing_open_)
        draw_pairing(over);
    if (trakt_open_)
        draw_trakt(over);
    if (license_open_)
        draw_license(over);
    draw_language_picker(over);
    draw_family_picker(over);
    frame.glass = !frame.overlay.empty();
    if (intro_ >= 0.0f)
        draw_intro(over);
    if (themed)
        apply_appearance(frame, shared_.settings);
}

void App::draw_intro(ui::Canvas &canvas) const
{
    gfx::DrawList &list = canvas.list;
    const float t = intro_;
    const float arrive = tween::cubic_out(tween::inverse_lerp(0.0f, kIntroArrive, t));
    const float line = tween::cubic_out(tween::inverse_lerp(kIntroArrive, kIntroLine, t));
    const float open = tween::cubic_out(tween::inverse_lerp(kIntroLine, kIntroOpen, t));
    const float mark =
        tween::smoothstep(tween::inverse_lerp(kIntroOpen - 0.05f, kIntroOpen + 0.4f, t));
    const float dive = tween::cubic_in_out(tween::inverse_lerp(kIntroHold, kIntroEnd, t));

    // The room is dark until the view is through the glass.
    const float dark = 1.0f - tween::smoothstep(tween::inverse_lerp(0.35f, 0.9f, dive));
    list.rounded_rect({-8.0f, -8.0f, kWidth + 16.0f, kHeight + 16.0f}, 0.0f,
                      Color::rgb(0x070202, dark));

    // Where the screen is before the set is drawn, so the view can aim at it.
    const Rect body = tv_body(kIntroSet);
    const float bezel = body.h * 0.075f;
    const Rect glass{body.x + bezel, body.y + bezel, body.w - 2.0f * bezel - body.w * 0.135f,
                     body.h - 2.0f * bezel};
    // Into the screen: it grows until it is the whole view, and gives way.
    const float full = std::max(kWidth / glass.w, kHeight / glass.h) * 1.12f;
    const float scale = std::pow(full, dive);
    const float settle = 0.96f + 0.04f * arrive;
    list.push_opacity(arrive * (1.0f - tween::smoothstep(tween::inverse_lerp(0.5f, 1.0f, dive))));
    list.push_transform(scale * settle, glass.cx(), glass.cy(), (kWidth * 0.5f - glass.cx()) * dive,
                        (kHeight * 0.5f - glass.cy()) * dive + 14.0f * (1.0f - arrive));

    // The light the picture throws on the room.
    list.glow(body.inset(-30.0f), 60.0f, 260.0f, tone::ember.with_alpha(0.26f * open));
    list.shadow({body.x, body.y + 30.0f, body.w, body.h}, 40.0f, 70.0f, Color::rgb(0x000000, 0.6f));
    const ArtColors wood{Color::rgb(0xb4572a), Color::rgb(0x6e2a14),
                         gfx::mix(tone::ember, Color::rgb(0x3a1410), 1.0f - open)};
    const Rect screen = draw_tv_shell(list, kIntroSet, 44.0f, wood);
    const float corner = screen.h * 0.13f;

    // Off: dark glass. Then a line of light across it, which opens.
    list.rounded_rect(screen, corner, Color::rgb(0x0b0504));
    if (line > 0.0f)
    {
        const float lit_w = screen.w * (open > 0.0f ? 1.0f : 0.06f + 0.94f * line);
        const float lit_h = tween::lerp(5.0f, screen.h, open);
        const Rect lit{screen.cx() - lit_w * 0.5f, screen.cy() - lit_h * 0.5f, lit_w, lit_h};
        list.push_clip(lit);
        list.gradient_rect(screen, corner, Color::rgb(0xc8431f), tone::wine);
        // The picture: the app's mark and name, as a station's card.
        list.push_opacity(mark);
        list.circle(screen.cx(), screen.cy() - 26.0f, 150.0f, kWhite.with_alpha(0.06f));
        draw_mark(list, screen.cx(), screen.cy() - 34.0f, 132.0f);
        ui::text(list, shared_.fonts.display, "ApazPlayer", screen.cx(), screen.cy() + 96.0f, 54.0f,
                 kWhite.with_alpha(0.96f), gfx::Align::center);
        list.pop_opacity();
        // The tube warming up: white first, then the colour comes through.
        list.rounded_rect(screen, corner, kWhite.with_alpha(0.92f * (1.0f - open)));
        list.pop_clip();
        list.glow(lit, std::min(corner, lit.h * 0.5f), 36.0f,
                  kWhite.with_alpha(0.5f * (1.0f - open) * line));
    }
    list.gradient_rect({screen.x, screen.y, screen.w, screen.h * 0.46f}, corner,
                       kWhite.with_alpha(0.10f), kWhite.with_alpha(0.0f));
    list.bordered_rect(screen, corner, kClear, 2.0f, kWhite.with_alpha(0.16f));
    list.pop_transform();
    list.pop_opacity();
}

} // namespace ptv
