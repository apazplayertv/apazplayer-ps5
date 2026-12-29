// ProsperoTV - The interface: tabs, the screens, and everything that floats.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "tv/browse_screen.hpp"
#include "tv/search_sheet.hpp"
#include "tv/shared.hpp"
#include "tv/sources_screen.hpp"
#include "tv/update_sheet.hpp"
#include "tv/library_sheet.hpp"
#include "tv/guide_sheet.hpp"
#include "tv/vod_screen.hpp"
#include "tv/home_screen.hpp"
#include "tv/categories_screen.hpp"
#include "tv/browse_hubs.hpp"
#include "tv/backup.hpp"
#include "tv/multiview.hpp"
#include "tv/share_sheet.hpp"
#include "ui/components/dialog.hpp"
#include "ui/components/form.hpp"
#include "ui/components/tabs.hpp"

#include <string>
#include <utility>

namespace ptv
{

// The whole menu as one object: the frame loop gives it the controller and
// the elapsed time, it gives back a frame to draw and the sounds to play.
// It is made when the menu opens and thrown away when a channel starts; what
// must outlive that (the catalog, the filters, where the focus was) is in the
// Model it is given.
class App
{
  public:
    // glass_texture is the renderer's blurred copy of the frame (panels frost
    // it); version is shown on the About tab.
    App(Model &model, const ui::Fonts &fonts, std::uint32_t glass_texture, const Settings &settings,
        std::string version);

    void update(const InputFrame &input, float dt, ui::Feedback &feedback);
    void configure_images(ImageCache::Upload upload, ImageCache::Release release)
    {
        shared_.images.configure(std::move(upload), std::move(release));
    }
    void release_images()
    {
        shared_.images.clear();
    }
    void configure_preview(LivePreview::Upload upload, ImageCache::Release release)
    {
        shared_.preview.configure(upload, release, false,
                                  [this] { return shared_.model.viewing_tick(true); });
        multiview_.configure(std::move(upload), std::move(release));
    }
    void stop_preview()
    {
        shared_.preview.clear();
        shared_.model.enable_cinema(false);
        multiview_.stop();
        (void)shared_.model.viewing_tick(false);
    }
    bool screensaver_active() const
    {
        return sleeping_;
    }
    bool accepts_remote_search() const;
    bool remote_search(const char *query);
    void set_volume(int volume);
    void set_audio_normalization(bool enabled);
    void set_audio_surround(bool enabled);
    void set_stats_line(bool always);
    void set_pairing_info(std::string url, std::string code, unsigned seconds, unsigned phones);
    bool pairing_open() const
    {
        return pairing_open_;
    }
    void phone_connected();
    bool take_pair_phone_requested()
    {
        return std::exchange(pair_requested_, false);
    }
    bool take_forget_phones_requested()
    {
        return std::exchange(forget_requested_, false);
    }
    void remote_notice(const char *message);
    void set_profile_name(std::string name);
    StorageRequest take_storage_request()
    {
        return std::exchange(storage_request_, {});
    }
    bool storage_busy() const
    {
        return storage_busy_;
    }
    bool storage_open() const
    {
        return storage_dialog_.is_open() || share_sheet_.is_open();
    }
    // A sandboxed test title can supply its own fixture mount directory.
    void set_usb_root(std::string root)
    {
        usb_root_ = std::move(root);
    }
    void set_remote_hint(std::string hint)
    {
        remote_hint_ = std::move(hint);
    }
    // The opening, once per launch: an old television switches on, the view
    // goes into its screen and the app is there. Any button ends it; with
    // Reduce motion it is not played. Until it ends the controller is not read.
    void play_intro();
    bool intro_playing() const
    {
        return intro_ >= 0.0f;
    }
    // The opening at a moment of its own, in seconds (pictures made on a PC only).
    void set_intro_time(float seconds)
    {
        intro_ = seconds;
    }
    // Records the frame. It changes nothing: it may run more than once.
    void draw(Frame &frame, bool themed = true) const;

    // The screen a channel opens on. The menu gives way to it as t goes from
    // 0 to 1; its last picture, the bar still empty, is what the player keeps
    // on the television until the channel's first picture. preview_fill draws
    // the bar filled that far (pictures made on a PC only).
    void draw_tuning(Frame &frame, const std::string &channel_id, float t,
                     float preview_fill = 0.0f) const;
    struct TuningBar
    {
        Rect rect;   // in the 1920 x 1080 picture
        Color fill;  // what the player fills it with
        float start; // how full it is when the player takes over
    };
    static TuningBar tuning_bar();

    const Settings &settings() const
    {
        return shared_.settings;
    }
    // True once after the player changed a setting: time to save them.
    bool take_settings_changed();
    // True once a newer version is staged: the app must close itself now, so
    // its files can be replaced.
    bool wants_quit() const
    {
        return update_.wants_quit();
    }

    // ---- where the interface is, for tests ----
    int tab() const
    {
        return current_page_;
    }
    std::string settings_row() const
    {
        return form_.row_at(form_.focus()).label;
    }
    bool language_picker_open() const {return language_open_;}
    bool searching() const
    {
        return search_.is_open();
    }
    bool asking() const
    {
        return failure_.is_open();
    }
    bool guide_open() const
    {
        return guide_sheet_.is_open();
    }
    const UpdateSheet &update_sheet() const
    {
        return update_;
    }
    bool on_letters() const
    {
        return browsing() && browse_.on_letters();
    }
    bool tabs_focused() const
    {
        return tabs_focused_;
    }
    bool search_focused() const
    {
        return tabs_focused_ && search_focused_;
    }

  private:
    enum Tab : int
    {
        kHome,
        kLive,
        kVod,
        kFavorites,
        kSources,
        kSettings,
        kAbout,
        kSeries,
        kCategories,
        kTabCount,
    };

    bool browsing() const
    {
        return current_page_ == kLive;
    }
    bool vod_page() const { return current_page_ == kVod || current_page_ == kSeries; }
    void show_tab(int index, bool glide);
    void nav_changed();
    void tab_changed();
    void refresh(ui::Feedback &feedback);
    void open_failure(ui::Feedback &feedback);
    void handle_screen(const InputFrame &input, ui::Feedback &feedback);
    bool screen_at_top() const;
    void focus_tabs(bool focused, ui::Feedback &feedback);
    void handle_tabs(const InputFrame &input, ui::Feedback &feedback);
    void open_search(ui::Feedback &feedback);
    void apply_settings();
    void follow_channel(float dt);

    void draw_header(ui::Canvas &canvas) const;
    void draw_status(ui::Canvas &canvas) const;
    void draw_settings(ui::Canvas &canvas) const;
    void handle_settings_home(const InputFrame &,ui::Feedback &);
    void draw_language_picker(ui::Canvas &) const;
    void draw_pairing(ui::Canvas &canvas) const;
    void draw_license(ui::Canvas &canvas) const;
    void sync_license_qr();
    void sync_trakt_qr();
    void draw_trakt(ui::Canvas &canvas) const;
    void draw_about(ui::Canvas &canvas) const;
    void draw_licenses(ui::Canvas &canvas) const;
    void draw_hints(ui::Canvas &canvas) const;
    void draw_intro(ui::Canvas &canvas) const;
    void step(const InputFrame &input, float dt, ui::Feedback &feedback);
    void open_storage(StorageAction action, ui::Feedback &feedback);
    void storage_question(ui::Feedback &feedback);

    float idle_seconds_ = 0;
    bool sleeping_ = false;
    Shared shared_;
    Multiview multiview_;
    BrowseScreen browse_;
    SourcesScreen sources_;
    VodScreen vod_;
    HomeScreen home_;
    CategoriesScreen categories_;
    LiveHub live_;
    SourcesHub source_hub_;
    SearchSheet search_;
    LibrarySheet library_sheet_;
    GuideSheet guide_sheet_;
    ShareSheet share_sheet_;
    ui::TabBar tabs_;
    ui::Form form_;
    ui::Dialog failure_;
    ui::Dialog storage_dialog_;
    std::string usb_root_ = "/mnt";
    std::vector<std::string> usb_drives_;
    std::size_t usb_choice_ = 0;
    StorageAction storage_action_ = StorageAction::none;
    StorageRequest storage_request_;
    bool storage_busy_ = false;
    UpdateSheet update_;
    // What the app itself announces (a newer version): top right, for longer.
    ui::ToastStack announcements_;

    std::uint32_t glass_texture_ = 0;
    std::string version_;
    std::string update_available_version_;
    std::string remote_hint_;
    std::string pair_url_, pair_code_;
    std::vector<bool> pair_qr_;
    int pair_qr_size_ = 0;
    unsigned pair_seconds_ = 0;
    bool pairing_open_ = false, pair_requested_ = false, forget_requested_ = false;
    platform::LicenseState license_;
    platform::NetworkState network_;
    std::string license_qr_url_;
    std::vector<bool> license_qr_;
    int license_qr_size_ = 0;
    std::string member_qr_url_;
    std::vector<bool> member_qr_;
    int member_qr_size_ = 0;
    bool license_open_ = false;
    float license_poll_timer_ = 0.0f;
    platform::TraktState trakt_;
    std::string trakt_qr_url_;
    std::vector<bool> trakt_qr_;
    int trakt_qr_size_ = 0;
    bool trakt_open_ = false;
    bool settings_changed_ = false;
    bool failure_seen_ = false;
    float page_age_ = 10.0f;      // seconds since the tab changed
    int current_page_ = kHome, shortcut_ = 0;
    bool tabs_focused_ = false;
    bool search_focused_ = false;
    tween::Spring search_focus_;
    bool legal_open_=false;
    bool language_open_=false;
    bool language_first_launch_=false;
    int language_choice_=0;
    struct SyncedFamilyProfile
    {
        std::string id;
        std::string name;
        std::string avatar_url;
        std::uint32_t color = 0x40d9ff;
        bool kids = false;
    };
    bool family_open_=false;
    bool family_mandatory_=false;
    bool family_start_pending_=true;
    bool family_profiles_loaded_=false;
    int family_focus_=0;
    int active_family_=0;
    std::vector<SyncedFamilyProfile> family_profiles_;
    void load_family_profiles_from_json(std::string_view json);
    void ensure_family_profiles_loaded();
    std::vector<std::string> family_avatar_urls() const;
    void draw_family_picker(ui::Canvas &canvas) const;
    void handle_family_picker(const InputFrame &input, ui::Feedback &feedback);
    void apply_family_profile(int index);
    bool settings_advanced_=false;
    int settings_focus_=0,settings_theme_focus_=3;
    int form_top_ = -1; // the settings form's first focusable row
    // The backdrop leans toward the colour of the channel in focus.
    ui::SpringColor lean_;
    ui::SpringColor lean_dark_;
    tween::Spring lean_amount_;
    float drift_ = 0.0f;
    float intro_ = -1.0f; // seconds into the opening; negative: not playing
};

} // namespace ptv
