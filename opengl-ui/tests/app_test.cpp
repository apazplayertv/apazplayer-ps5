// ProsperoTV - Tests of the interface: it is driven like a controller would, without OpenGL.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/save_file.hpp"
#include "host_platform.hpp"
#include "host_preview.hpp"
#include "large_list.hpp"
#include "tv/app.hpp"
#include "tv/i18n.hpp"
#include "tv/draw.hpp"
#include "tv/diag.hpp"
#include "tv/remote_input.hpp"
#include "tv/playback_osd.hpp"
#include "iptv_input.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <thread>

namespace
{

namespace fs = std::filesystem;
using hui::Action;
using hui::Direction;

constexpr float kDt = 1.0f / 60.0f;

// The baked fonts of the kit: text is measured with them, so the tests lay
// out what the console lays out. KIT_FONTS is set by tools/run-tests.sh.
struct FontSet
{
    hui::gfx::Font regular, semibold, display, mono, east_asian, korean;
    hui::ui::Fonts fonts;

    FontSet()
    {
        const char *dir = std::getenv("KIT_FONTS");
        load(dir, "inter-regular.huifont", &regular, &fonts.regular, 0xf0000001u);
        load(dir, "inter-semibold.huifont", &semibold, &fonts.semibold, 0xf0000002u);
        load(dir, "montserrat-medium.huifont", &display, &fonts.display, 0xf0000003u);
        load(dir, "dejavu-sans-mono.huifont", &mono, &fonts.mono, 0xf0000004u);
        load(dir, "noto-sans-east-asian.huifont", &east_asian, &fonts.hand, 0xf0000005u);
        load(dir, "noto-sans-korean.huifont", &korean, &fonts.pixel, 0xf0000006u);
    }

    static void load(const char *dir, const char *name, hui::gfx::Font *font, hui::ui::FontRef *ref,
                     std::uint32_t handle)
    {
        std::string data;
        const std::string path = std::string(dir != nullptr ? dir : ".") + "/" + name;
        if (!hui::save::read_file(path, &data, 64u << 20) || !font->load(data))
        {
            ADD_FAILURE() << "cannot load " << path;
            return;
        }
        ref->font = font;
        ref->texture = handle;
    }
};

const FontSet &font_set()
{
    static const FontSet set;
    return set;
}

// Sixty channels in five kinds, enough for several rows of the grid.
std::string playlist_text()
{
    static constexpr const char *kinds[] = {"General", "News", "Sports", "Kids", "Movies"};
    static constexpr const char *sizes[] = {"", " (720p)", " (1080p)", " (576p)"};
    std::string text = "#EXTM3U\n";
    for (int i = 0; i < 60; ++i)
    {
        char line[320];
        std::snprintf(line, sizeof(line),
                      "#EXTINF:-1 tvg-id=\"c%02d.xx\" tvg-country=\"%s\" tvg-language=\"%s\" "
                      "group-title=\"%s\",Channel %02d%s\n"
                      "https://streams.example.invalid/c%02d/index.m3u8\n",
                      i, i % 2 == 0 ? "US" : "DE", i % 2 == 0 ? "English" : "German", kinds[i % 5],
                      i, sizes[i % 4], i);
        text += line;
    }
    return text;
}

class AppTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        host::reset();
        ptv::set_console_language(1);
        char pattern[] = "/tmp/prosperotv-app-XXXXXX";
        dir_ = mkdtemp(pattern);
        playlist_ = dir_ + "/playlist.m3u";
        std::ofstream(playlist_) << playlist_text();
        host::set_network(true, playlist_);
        host::add_playlist_source(dir_);
        model_ = std::make_unique<ptv::Model>(dir_);
        ASSERT_TRUE(model_->open());
        for (int i = 0; i < 400 && model_->refreshing(); ++i)
        {
            model_->poll();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        ASSERT_TRUE(model_->has_catalog());
        model_->take_notices();
        model_->view.tab = 1; // Most regressions exercise the Live TV screen.
        make_app();
    }

    void TearDown() override
    {
        app_.reset();
        if (model_)
            model_->close();
        model_.reset();
        std::error_code error;
        fs::remove_all(dir_, error);
    }

    void make_app()
    {
        ptv::Settings settings{};
        settings.language_chosen = true;
        settings.language_prompt_version = "test";
        app_ = std::make_unique<ptv::App>(*model_, font_set().fonts, 7u, settings, "test");
        idle(30);
    }

    // One frame: update with an input, then record the frame the way the
    // renderer would be handed it.
    void frame(const hui::InputFrame &input)
    {
        feedback_.clear();
        app_->update(input, kDt, feedback_);
        app_->draw(frame_);
        cues_ += static_cast<int>(feedback_.cues.size());
    }
    void idle(int frames = 20)
    {
        hui::InputFrame input;
        input.connected = true;
        for (int i = 0; i < frames; ++i)
            frame(input);
    }
    void press(Action action, int settle = 20)
    {
        hui::InputFrame input;
        input.connected = true;
        input.pressed = hui::action_bit(action);
        input.held = input.pressed;
        frame(input);
        idle(settle);
    }
    void move(Direction direction, int settle = 12)
    {
        hui::InputFrame input;
        input.connected = true;
        input.nav = direction;
        frame(input);
        idle(settle);
    }
    void settings_row(const std::string &label)
    {
        for (int i = 0; i < 30; ++i)
            move(Direction::up, 0);
        for (int i = 0; i < 30 && app_->settings_row() != label; ++i)
            move(Direction::down, 0);
        ASSERT_EQ(app_->settings_row(), label);
        idle();
    }
    // A button that goes down and stays down for that many frames.
    void hold(Action action, int frames)
    {
        hui::InputFrame input;
        input.connected = true;
        input.pressed = hui::action_bit(action);
        input.held = input.pressed;
        frame(input);
        input.pressed = 0;
        for (int i = 1; i < frames; ++i)
            frame(input);
    }
    // Downloads another playlist and starts the interface again on it.
    void use_playlist(const std::string &text)
    {
        app_.reset();
        std::ofstream(playlist_) << text;
        model_->refresh();
        // A large list takes its time: three minutes at most.
        for (int i = 0; i < 36000 && model_->refreshing(); ++i)
        {
            model_->poll();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        model_->take_notices();
        make_app();
    }
    int position() const
    {
        return model_->position_of(model_->view.focused_channel);
    }

    std::string dir_;
    std::string playlist_;
    std::unique_ptr<ptv::Model> model_;
    std::unique_ptr<ptv::App> app_;
    ptv::Frame frame_;
    hui::ui::Feedback feedback_;
    int cues_ = 0;
};

// ApazPlayer 0.2: controller routes and state for the desktop-style native frontend.
TEST_F(AppTest, SevenSectionsFollowTheDesktopOrder)
{
    const int expected[]={2,7,3,4,5};
    for(const int tab:expected){press(Action::page_next);EXPECT_EQ(app_->tab(),tab);EXPECT_FALSE(frame_.scene.instances().empty());}
}
TEST_F(AppTest, HomeLoadsWithoutRetroIntroAndStartsProviderChannel)
{
    model_->view.tab=0;make_app();app_->play_intro();EXPECT_FALSE(app_->intro_playing());
    press(Action::confirm);ptv::PlayRequest request;ASSERT_TRUE(model_->take_play_request(&request));
    EXPECT_FALSE(request.channel_id.empty());EXPECT_NE(request.urls.at(0).find("streams.example.invalid"),std::string::npos);
}
TEST_F(AppTest, LiveToolbarThenGridQueuesSelectedChannel)
{
    move(Direction::down);move(Direction::right);press(Action::confirm);
    ptv::PlayRequest request;ASSERT_TRUE(model_->take_play_request(&request));
    EXPECT_EQ(request.channel_id,std::string(model_->channel(model_->visible(0)).id));
}
TEST_F(AppTest, LiveFavoritesToggleAndFilterStayPlayable)
{
    move(Direction::down);move(Direction::right);press(Action::west);
    ASSERT_EQ(model_->home_items()[1].size(),1u);
    move(Direction::left);move(Direction::up);move(Direction::right);press(Action::confirm);
    ptv::PlayRequest request;ASSERT_TRUE(model_->take_play_request(&request));
    EXPECT_TRUE(model_->is_favorite(model_->channel(model_->visible(0))));
    press(Action::west);EXPECT_EQ(model_->home_items()[1].size(),0u);
}
TEST_F(AppTest, LiveSelectionSurvivesMenuRecreation)
{
    move(Direction::down);move(Direction::right);move(Direction::right);
    const auto selected=model_->view.focused_channel;ASSERT_FALSE(selected.empty());
    app_.reset();make_app();press(Action::confirm);
    ptv::PlayRequest request;ASSERT_TRUE(model_->take_play_request(&request));EXPECT_EQ(request.channel_id,selected);
}
TEST_F(AppTest, LiveCategoryChooserBackDoesNotLeaveThePage)
{
    move(Direction::down);move(Direction::right);
    press(Action::back);EXPECT_EQ(app_->tab(),1);
    move(Direction::right);press(Action::confirm);ptv::PlayRequest request;EXPECT_TRUE(model_->take_play_request(&request));
}
TEST_F(AppTest, MyListContainsFavoriteLiveChannelAndCanRemoveIt)
{
    model_->toggle_favorite(model_->visible(0));press(Action::page_next);press(Action::page_next);press(Action::page_next);
    ASSERT_EQ(app_->tab(),3);move(Direction::down);press(Action::confirm);
    ptv::PlayRequest request;ASSERT_TRUE(model_->take_play_request(&request));
    press(Action::west);EXPECT_EQ(model_->home_items()[1].size(),0u);
}
TEST_F(AppTest, NineDotsOpensActualProviderCategories)
{
    while(app_->tab()!=5)press(Action::page_next);
    move(Direction::up);move(Direction::right);move(Direction::right);press(Action::confirm);
    ASSERT_EQ(app_->tab(),8);ASSERT_FALSE(model_->cinema_categories().empty());
    move(Direction::down);press(Action::confirm);EXPECT_EQ(app_->tab(),1);
    EXPECT_FALSE(model_->provider_category().empty());
}
TEST_F(AppTest, SearchIconAndBackKeepTheCurrentSection)
{
    while(app_->tab()!=5)press(Action::page_next);
    move(Direction::up);move(Direction::right);press(Action::confirm);EXPECT_TRUE(app_->searching());
    press(Action::back);EXPECT_FALSE(app_->searching());EXPECT_EQ(app_->tab(),5);
}
TEST_F(AppTest, FiveThemeChoicesUseDesktopPaletteAndSave)
{
    while(app_->tab()!=5)press(Action::page_next);
    const int themes[]={1,3,2,4};
    for(int theme:themes){move(Direction::right);press(Action::confirm);EXPECT_EQ(app_->settings().theme,theme);EXPECT_TRUE(app_->take_settings_changed());}
    ptv::save_settings(dir_,app_->settings());EXPECT_EQ(ptv::load_settings(dir_).theme,4);
}
TEST_F(AppTest, ComfortChoicesApplyAndAdvancedSettingsCanBeClosed)
{
    while(app_->tab()!=5)press(Action::page_next);
    move(Direction::down);press(Action::confirm);EXPECT_TRUE(app_->settings().reduced_motion);
    move(Direction::down);press(Action::confirm);EXPECT_FALSE(app_->settings().sounds);
    move(Direction::down);press(Action::confirm);EXPECT_TRUE(app_->settings().larger_text);
    move(Direction::down);press(Action::confirm);EXPECT_TRUE(app_->settings().hide_adult);
    move(Direction::down);move(Direction::down);move(Direction::down);press(Action::confirm);
    EXPECT_FALSE(app_->settings_row().empty());press(Action::back);EXPECT_EQ(app_->tab(),5);
}
TEST_F(AppTest, SettingsSourceShortcutAndAboutReturn)
{
    while(app_->tab()!=5)press(Action::page_next);
    for(int i=0;i<5;++i)move(Direction::down);press(Action::confirm);EXPECT_EQ(app_->tab(),4);
    press(Action::page_next);for(int i=0;i<8;++i)move(Direction::down);press(Action::confirm);
    EXPECT_EQ(app_->tab(),6);press(Action::back);EXPECT_EQ(app_->tab(),5);
}
TEST_F(AppTest, SourceRemovalRequiresExplicitConfirmationAndCanCancel)
{
    while(app_->tab()!=4)press(Action::page_next);
    const auto count=model_->saved_sources().size();press(Action::west);
    for(int i=0;i<3;++i)move(Direction::down);press(Action::confirm);
    EXPECT_EQ(model_->saved_sources().size(),count);press(Action::back);
    EXPECT_EQ(model_->saved_sources().size(),count);
}
TEST_F(AppTest, RemovingSourceLeavesNoSampleChannelsInHome)
{
    const auto sources=model_->saved_sources();
    for(const auto &source:sources)if(source.kind>0&&!source.url.empty())ASSERT_TRUE(model_->remove_source(source.id));
    model_->view.tab=0;make_app();EXPECT_TRUE(model_->cinema_items()[2].empty());
    press(Action::confirm);EXPECT_EQ(app_->tab(),4);
}
TEST_F(AppTest, VolumeAndNativeAudioSettingsRemainIndependent)
{
    app_->set_volume(65);EXPECT_EQ(app_->settings().volume,65);
    app_->set_audio_surround(true);app_->set_audio_normalization(true);app_->set_stats_line(true);
    EXPECT_TRUE(app_->settings().audio_surround);EXPECT_TRUE(app_->settings().audio_normalization);
    EXPECT_TRUE(app_->settings().stats_line);EXPECT_EQ(app_->settings().volume,65);
}
TEST_F(AppTest, DailyTelevisionSelectionIsStableThenRenewsWithoutChangingCatalog)
{
    host::set_unix_time(1800000000);const auto first=model_->cinema_items()[2];
    ASSERT_EQ(first.size(),24u);const auto repeat=model_->cinema_items()[2];
    for(unsigned i=0;i<first.size();++i)EXPECT_EQ(first[i].id,repeat[i].id);
    host::set_unix_time(1800086400);const auto next=model_->cinema_items()[2];
    bool different=false;for(unsigned i=0;i<first.size();++i)different|=first[i].id!=next[i].id;
    EXPECT_TRUE(different);EXPECT_EQ(model_->channel_count(),60u);host::set_unix_time(0);
}

TEST_F(AppTest, LanguagePickerIsModalPersistsChoiceAndExplainsRelaunch)
{
    while(app_->tab()!=5)press(Action::page_next);
    press(Action::north);ASSERT_TRUE(app_->language_picker_open());
    press(Action::page_next);EXPECT_EQ(app_->tab(),5);
    // Opens on index 8 (System language): Up -> 6 (zh), Up -> 4 (ar), Up -> 2 (es), Right -> 3 (pt = 6).
    move(Direction::up);move(Direction::up);move(Direction::up);move(Direction::right);
    press(Action::confirm);EXPECT_FALSE(app_->language_picker_open());EXPECT_EQ(app_->settings().interface_language,6);
    EXPECT_TRUE(app_->take_settings_changed());EXPECT_STREQ(ptv::interface_language(),"pt");
    ASSERT_TRUE(ptv::save_settings(dir_,app_->settings()));auto restored=ptv::load_settings(dir_);
    EXPECT_EQ(restored.interface_language,6);ptv::set_interface_language(restored.interface_language);
    app_=std::make_unique<ptv::App>(*model_,font_set().fonts,7u,restored,"test");idle();
    EXPECT_STREQ(ptv::tr("Paramètres"),"Definições");ptv::set_console_language(1);
}
TEST_F(AppTest, LanguagePickerCanCancelAndIsReachableWithoutTriangle)
{
    while(app_->tab()!=5)press(Action::page_next);
    for(int i=0;i<9;++i)move(Direction::down);press(Action::confirm);ASSERT_TRUE(app_->language_picker_open());
    move(Direction::down);press(Action::back);EXPECT_FALSE(app_->language_picker_open());EXPECT_EQ(app_->settings().interface_language,0);
    EXPECT_FALSE(app_->take_settings_changed());
}
TEST_F(AppTest, ArabicMirrorsPhysicalHeaderNavigationAndAllMenuGlyphsExist)
{
    struct Entry {const char *key;std::array<const char*,10> texts;};
    const Entry entries[]={
#include "tv/translations_cinema.inc"
    };
    for(const auto &entry:entries)
    {
        const std::string_view text=entry.texts[3];std::size_t at=0;
        while(at<text.size())
        {
            const auto cp=hui::gfx::next_codepoint(text,&at);
            if(cp>=0x600&&cp<=0x6ff)EXPECT_TRUE(font_set().regular.has_glyph(cp))<<entry.key<<" codepoint "<<cp;
        }
        const std::string_view ja_text=entry.texts[4];std::size_t ja_at=0;
        while(ja_at<ja_text.size())
        {
            const auto cp=hui::gfx::next_codepoint(ja_text,&ja_at);
            if(cp>0x20)EXPECT_TRUE(font_set().east_asian.has_glyph(cp))<<entry.key<<" ja codepoint "<<cp;
        }
        const std::string_view zh_text=entry.texts[5];std::size_t zh_at=0;
        while(zh_at<zh_text.size())
        {
            const auto cp=hui::gfx::next_codepoint(zh_text,&zh_at);
            if(cp>0x20)EXPECT_TRUE(font_set().east_asian.has_glyph(cp))<<entry.key<<" zh codepoint "<<cp;
        }
        for(const int idx : {6, 7, 8, 9})
        {
            const std::string_view lat_text=entry.texts[idx];std::size_t lat_at=0;
            while(lat_at<lat_text.size())
            {
                const auto cp=hui::gfx::next_codepoint(lat_text,&lat_at);
                if(cp>0x20)EXPECT_TRUE(font_set().regular.has_glyph(cp))<<entry.key<<" idx "<<idx<<" codepoint "<<cp;
            }
        }
    }
    ptv::set_interface_language(8);make_app();press(Action::page_next);ASSERT_EQ(app_->tab(),2);
    move(Direction::up);move(Direction::left);EXPECT_EQ(app_->tab(),7);ptv::set_console_language(1);
}
TEST_F(AppTest, StartupLanguagePickerShowsOnUpdateAndSkipsSameVersion)
{
    ptv::Settings s{};
    s.language_chosen = true;
    s.interface_language = 10; // Japanese
    s.language_prompt_version = "00.009.002";
    auto same_ver = std::make_unique<ptv::App>(*model_, font_set().fonts, 7u, s, "00.009.002");
    EXPECT_FALSE(same_ver->language_picker_open());
    auto updated = std::make_unique<ptv::App>(*model_, font_set().fonts, 7u, s, "00.009.003");
    EXPECT_TRUE(updated->language_picker_open());
    ptv::set_console_language(1);
}
TEST_F(AppTest, AboutKeepsLegalNoticesAccessibleWithoutInheritedAcknowledgements)
{
    while(app_->tab()!=5)press(Action::page_next);
    for(int i=0;i<8;++i)move(Direction::down);press(Action::confirm);ASSERT_EQ(app_->tab(),6);
    press(Action::confirm);press(Action::back);EXPECT_EQ(app_->tab(),6);
    press(Action::back);EXPECT_EQ(app_->tab(),5);
}
} // namespace
