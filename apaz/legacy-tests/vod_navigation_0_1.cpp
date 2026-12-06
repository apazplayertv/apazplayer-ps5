// Retired navigation scenarios; fixture remains in active vod_test.cpp.
TEST_F(VodTest, OverviewCountsTitlesAndDisablesOnlyConfirmedEmptyLists)
{
    response("get_series", "[]");
    ptv::Model model(dir);
    ASSERT_TRUE(model.open());
    const hui::ui::Fonts fonts{};
    ptv::Shared shared(model, fonts, {});
    ptv::VodScreen screen(shared);
    hui::ui::Feedback feedback;
    screen.enter();
    EXPECT_FALSE(model.vod_count(ptv::VodKind::movies).has_value());
    EXPECT_FALSE(model.vod_count(ptv::VodKind::series).has_value());
    for (int i = 0; i < 500 && model.search_loading(); ++i)
    {
        model.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    ASSERT_FALSE(model.search_loading());
    screen.update();
    EXPECT_EQ(model.vod_count(ptv::VodKind::movies), 2u);
    EXPECT_EQ(model.vod_count(ptv::VodKind::series), 0u);
    hui::InputFrame input;
    input.nav = hui::Direction::down;
    screen.handle(input, feedback);
    input.nav = hui::Direction::none;
    input.pressed = hui::action_bit(hui::Action::confirm);
    screen.handle(input, feedback);
    EXPECT_EQ(model.view.vod_kind, -1);
    ASSERT_TRUE(model.hide_category("US", true));
    screen.update();
    EXPECT_EQ(model.vod_count(ptv::VodKind::movies), 0u);
    model.view.vod_focus = 0;
    screen.handle(input, feedback);
    EXPECT_EQ(model.view.vod_kind, -1);
    ASSERT_TRUE(model.hide_category("US", false));
    screen.update();
    screen.handle(input, feedback);
    EXPECT_EQ(model.view.vod_kind, static_cast<int>(ptv::VodKind::movies));
    ASSERT_TRUE(settle(model));
    // A refresh from inside Movies must be reflected when returning to the root.
    response("get_vod_streams", "[]");
    screen.refresh();
    ASSERT_TRUE(settle(model));
    ASSERT_TRUE(model.vod().catalog().empty()) << model.vod().status();
    ASSERT_TRUE(screen.back()); // Poster grid back to categories.
    EXPECT_FALSE(model.view.vod_all);
    ASSERT_TRUE(screen.back()); // Categories back to Movies / TV shows.
    ASSERT_EQ(model.view.vod_kind, -1);
    settle_counts(model);
    EXPECT_EQ(model.vod_count(ptv::VodKind::movies), 0u);
    model.use_saved_source(kServer);
    screen.update();
    EXPECT_EQ(model.vod_count(ptv::VodKind::movies), 0u);
    EXPECT_EQ(model.vod_count(ptv::VodKind::series), 0u);
    screen.handle(input, feedback);
    EXPECT_EQ(model.view.vod_kind, -1);
    model.close();
}

TEST_F(VodTest, OverviewFailureIsUnknownAndRefreshCanRecoverFromEmpty)
{
    response("get_vod_streams", "not json");
    response("get_series", "[]");
    ptv::Model model(dir);
    ASSERT_TRUE(model.open());
    const hui::ui::Fonts fonts{};
    ptv::Shared shared(model, fonts, {});
    ptv::VodScreen screen(shared);
    screen.enter();
    const auto wait = [&]
    {
        for (int i = 0; i < 500 && model.search_loading(); ++i)
        {
            model.poll();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        ASSERT_FALSE(model.search_loading());
        screen.update();
    };
    wait();
    EXPECT_FALSE(model.vod_count(ptv::VodKind::movies).has_value());
    EXPECT_EQ(model.vod_count(ptv::VodKind::series), 0u);
    response("get_vod_streams",
             R"([{"stream_id":12,"name":"New film","container_extension":"mp4"}])");
    response("get_series", R"([{"series_id":21,"name":"New show"}])");
    screen.refresh();
    wait();
    EXPECT_EQ(model.vod_count(ptv::VodKind::movies), 1u);
    EXPECT_EQ(model.vod_count(ptv::VodKind::series), 1u);
    // Opening and closing search must not cancel the overview's shared loader.
    model.begin_search();
    model.end_search();
    EXPECT_FALSE(model.searching());
    settle_counts(model);
    EXPECT_EQ(model.vod_count(ptv::VodKind::series), 1u);
    model.close();
}

TEST_F(VodTest, ControllerBrowsesChildrenAndStartsAMovieWithoutChangingLiveHistory)
{
    ptv::Model model(dir);
    ASSERT_TRUE(model.open());
    ASSERT_FALSE(model.refreshing());
    const hui::ui::Fonts fonts{};
    ptv::Shared shared(model, fonts, {});
    ptv::VodScreen screen(shared);
    hui::ui::Feedback feedback;
    const auto press = [&](hui::Action action)
    {
        hui::InputFrame input;
        input.pressed = hui::action_bit(action);
        screen.handle(input, feedback);
    };
    const auto right = [&]
    {
        hui::InputFrame input;
        input.nav = hui::Direction::right;
        screen.handle(input, feedback);
    };
    screen.enter();
    press(hui::Action::confirm);
    ASSERT_TRUE(settle(model));
    ASSERT_TRUE(model.vod().loaded());
    screen.update();
    EXPECT_TRUE(model.view.vod_all);
    press(hui::Action::touch); // Categories are a secondary view beside the poster grid.
    right();
    press(hui::Action::confirm);
    EXPECT_EQ(model.view.vod_category, "US");
    right();
    press(hui::Action::confirm);
    EXPECT_EQ(model.view.vod_category, "US / Movies");
    press(hui::Action::confirm); // Browse all below Movies, including Kids.
    press(hui::Action::confirm); // Alphabetical first movie.
    ptv::PlayRequest request;
    ASSERT_TRUE(model.take_play_request(&request));
    EXPECT_EQ(request.channel_name, "Alpha movie");
    EXPECT_FALSE(request.record_channel_result);
    EXPECT_FALSE(request.reconnect_live);
    EXPECT_FALSE(request.live);
    EXPECT_TRUE(model.find(request.channel_id).has_value());
    EXPECT_EQ(model.group_size(ptv::Group::recent), 0u);
    ASSERT_TRUE(model.hide_category("US", true));
    screen.update();
    press(hui::Action::confirm);
    EXPECT_FALSE(model.take_play_request(&request));
    ASSERT_TRUE(model.hide_category("US", false));
    screen.update();
    ASSERT_TRUE(screen.back());
    EXPECT_FALSE(model.view.vod_all);
    ASSERT_TRUE(screen.back());
    EXPECT_EQ(model.view.vod_category, "US");
    model.close();
}

TEST_F(VodTest, OpensARealSeasonAndOrdersEpisodesNumerically)
{
    ptv::Model model(dir);
    ASSERT_TRUE(model.open());
    model.view.vod_kind = static_cast<int>(ptv::VodKind::series);
    const hui::ui::Fonts fonts{};
    ptv::Shared shared(model, fonts, {});
    ptv::VodScreen screen(shared);
    hui::ui::Feedback feedback;
    const auto confirm = [&]
    {
        hui::InputFrame input;
        input.pressed = hui::action_bit(hui::Action::confirm);
        screen.handle(input, feedback);
    };
    screen.enter();
    ASSERT_TRUE(settle(model));
    screen.update();
    confirm(); // Browse all shows.
    confirm(); // A show.
    EXPECT_EQ(model.view.vod_kind, static_cast<int>(ptv::VodKind::episodes));
    ASSERT_TRUE(settle(model));
    screen.update();
    hui::InputFrame down;
    down.nav = hui::Direction::down;
    screen.handle(down, feedback);
    confirm(); // Season 2 before Season 10.
    EXPECT_EQ(model.view.vod_category, "Season 2");
    confirm(); // All episodes in season 2.
    confirm(); // Episode 2 before Episode 10.
    ptv::PlayRequest request;
    ASSERT_TRUE(model.take_play_request(&request));
    EXPECT_EQ(request.urls.front(),
              "https://provider.invalid/sub/series/user%40home/p%26ss/202.mp4");
    EXPECT_EQ(request.channel_name, "Episode 2 · Earlier");
    model.close();
}

TEST_F(VodTest, ContinueAtTheTopOfAShowOpensTheEpisodeAndTimeWatchedLast)
{
    ptv::Model model(dir);
    ASSERT_TRUE(model.open());
    model.view.vod_kind = static_cast<int>(ptv::VodKind::series);
    const hui::ui::Fonts fonts{};
    ptv::Shared shared(model, fonts, {});
    ptv::VodScreen screen(shared);
    hui::ui::Feedback feedback;
    const auto confirm = [&]
    {
        hui::InputFrame input;
        input.pressed = hui::action_bit(hui::Action::confirm);
        screen.handle(input, feedback);
    };
    screen.enter();
    ASSERT_TRUE(settle(model));
    screen.update();
    confirm(); // Browse all shows.
    confirm(); // A show.
    ASSERT_EQ(model.view.vod_kind, static_cast<int>(ptv::VodKind::episodes));
    ASSERT_TRUE(settle(model));
    screen.update();
    // Nothing watched yet, so the first row is still Browse all.
    confirm();
    ASSERT_TRUE(model.view.vod_all);
    ASSERT_TRUE(screen.back());
    ASSERT_TRUE(model.play_vod(2)); // Season 2, episode 2.
    ptv::PlayRequest request;
    ASSERT_TRUE(model.take_play_request(&request));
    EXPECT_FALSE(model.finish_vod(request, 12000000, 100000000, false));
    screen.update();
    confirm();
    ASSERT_TRUE(model.take_play_request(&request));
    EXPECT_EQ(request.channel_name, "Episode 2 · Earlier");
    EXPECT_EQ(request.start_position_us, 12000000u);
    // Finishing it starts the next episode, which Continue then offers from its start.
    ASSERT_TRUE(model.finish_vod(request, 99000000, 100000000, true));
    ASSERT_TRUE(model.take_play_request(&request));
    EXPECT_EQ(request.channel_name, "Episode 10 · Later");
    screen.update();
    confirm();
    ASSERT_TRUE(model.take_play_request(&request));
    EXPECT_EQ(request.channel_name, "Episode 10 · Later");
    EXPECT_EQ(request.start_position_us, 0u);
    // A locked show keeps its episodes, and Continue, out of reach: the first
    // row is Browse all again.
    ASSERT_TRUE(model.hide_category("Comedy", true));
    screen.update();
    confirm();
    EXPECT_TRUE(model.view.vod_all);
    EXPECT_FALSE(model.take_play_request(&request));
    model.close();
}

TEST_F(VodTest, AlphabetRailWorksForMoviesAndShowsAndSkipsEmptyLetters)
{
    const std::array<std::string, 6> names{"Zulu",  "bravo",       "Éclair",
                                           "alpha", "007 Mission", "日本ドラマ"};
    for (const auto kind : {ptv::VodKind::movies, ptv::VodKind::series})
    {
        SCOPED_TRACE(static_cast<int>(kind));
        std::string records = "[";
        for (unsigned i = 0; i < names.size(); ++i)
        {
            if (i)
                records += ",";
            records +=
                "{\"" + std::string(kind == ptv::VodKind::movies ? "stream_id" : "series_id") +
                "\":" + std::to_string(100 + i) + ",\"name\":\"" + names[i] +
                "\",\"added\":" + std::to_string(1000 - i) + ",\"container_extension\":\"mp4\"}";
        }
        response(kind == ptv::VodKind::movies ? "get_vod_streams" : "get_series", records + "]");
        ptv::Model model(dir);
        ASSERT_TRUE(model.open());
        model.view.vod_kind = static_cast<int>(kind);
        model.view.vod_all = true;
        hui::ui::Fonts fonts;
        ptv::Shared shared(model, fonts, {});
        ptv::VodScreen screen(shared);
        screen.enter();
        ASSERT_TRUE(settle(model));
        screen.update();
        ASSERT_EQ(screen.result_count(), names.size());
        EXPECT_EQ(screen.result_titles().front(), "Zulu");
        hui::ui::Feedback feedback;
        const auto move = [&](hui::Direction direction)
        {
            hui::InputFrame input;
            input.nav = direction;
            screen.handle(input, feedback);
        };
        for (int i = 0; i < 5; ++i)
            move(hui::Direction::right);
        ASSERT_TRUE(screen.on_letters());
        EXPECT_FALSE(screen.at_top());
        EXPECT_EQ(model.view.vod_sort, 1);
        EXPECT_EQ(model.view.vod_focus, 0); // The focused numeric title survives the reorder.
        EXPECT_EQ(screen.result_titles(),
                  (std::vector<std::string>{"007 Mission", "日本ドラマ", "alpha", "bravo", "Éclair",
                                            "Zulu"}));
        move(hui::Direction::up); // '#' is the first group.
        EXPECT_EQ(model.view.vod_focus, 0);
        move(hui::Direction::down);
        EXPECT_EQ(model.view.vod_focus, 2); // A
        move(hui::Direction::down);
        EXPECT_EQ(model.view.vod_focus, 3); // B
        move(hui::Direction::down);
        EXPECT_EQ(model.view.vod_focus, 4); // E, including accented letters
        move(hui::Direction::down);
        EXPECT_EQ(model.view.vod_focus, 5); // Z
        move(hui::Direction::down);
        EXPECT_EQ(model.view.vod_focus, 5);
        hui::InputFrame confirm;
        confirm.pressed = hui::action_bit(hui::Action::confirm);
        screen.handle(confirm, feedback);
        EXPECT_FALSE(screen.on_letters());
        EXPECT_EQ(model.view.vod_kind, static_cast<int>(kind));
        ptv::PlayRequest request;
        EXPECT_FALSE(model.take_play_request(&request));
        model.close();
    }
}

TEST_F(VodTest, AlphabetRailStaysWithinNestedMovieAndShowCategories)
{
    const std::string categories =
        R"([{"category_id":1,"category_name":"Genres"},{"category_id":2,"category_name":"Comedy","parent_id":1},{"category_id":3,"category_name":"Drama","parent_id":1},{"category_id":4,"category_name":"Hidden","parent_id":1},{"category_id":5,"category_name":"Other"}])";
    response("get_vod_categories", categories);
    response("get_series_categories", categories);
    for (const auto kind : {ptv::VodKind::movies, ptv::VodKind::series})
    {
        const std::string id = kind == ptv::VodKind::movies ? "stream_id" : "series_id";
        response(kind == ptv::VodKind::movies ? "get_vod_streams" : "get_series",
                 "[{\"" + id +
                     "\":100,\"name\":\"Alpha\",\"category_id\":2},"
                     "{\"" +
                     id +
                     "\":101,\"name\":\"Beta\",\"category_id\":2},"
                     "{\"" +
                     id +
                     "\":102,\"name\":\"Zulu\",\"category_id\":2},"
                     "{\"" +
                     id +
                     "\":103,\"name\":\"Delta\",\"category_id\":3},"
                     "{\"" +
                     id +
                     "\":104,\"name\":\"Forbidden\",\"category_id\":4},"
                     "{\"" +
                     id + "\":105,\"name\":\"Omega\",\"category_id\":5}]");
        ptv::Model model(dir);
        ASSERT_TRUE(model.open());
        ASSERT_TRUE(model.hide_category("Genres / Hidden", true));
        model.view.vod_kind = static_cast<int>(kind);
        model.view.vod_category = "Genres";
        hui::ui::Fonts fonts;
        ptv::Shared shared(model, fonts, {});
        ptv::VodScreen screen(shared);
        screen.enter();
        ASSERT_TRUE(settle(model));
        screen.update();
        hui::ui::Feedback feedback;
        const auto move = [&](hui::Direction direction)
        {
            hui::InputFrame input;
            input.nav = direction;
            screen.handle(input, feedback);
        };
        const auto confirm = [&]
        {
            hui::InputFrame input;
            input.pressed = hui::action_bit(hui::Action::confirm);
            screen.handle(input, feedback);
        };
        move(hui::Direction::right);
        move(hui::Direction::right);
        move(hui::Direction::right);
        move(hui::Direction::right); // Hidden remains available for restoring the category.
        ASSERT_TRUE(screen.on_letters());
        EXPECT_EQ(model.view.vod_focus, 1); // Comedy; the hidden category is not a letter target.
        move(hui::Direction::down);
        EXPECT_EQ(model.view.vod_focus, 2); // Drama
        move(hui::Direction::down);
        EXPECT_EQ(model.view.vod_focus, 2);
        move(hui::Direction::up);
        EXPECT_EQ(model.view.vod_focus, 1); // Comedy
        confirm();                          // Return to the category without opening it yet.
        EXPECT_EQ(model.view.vod_category, "Genres");
        confirm();
        ASSERT_EQ(model.view.vod_category, "Genres / Comedy");
        EXPECT_EQ(screen.result_titles(), (std::vector<std::string>{"Alpha", "Beta", "Zulu"}));
        for (int i = 0; i < 4; ++i)
            move(hui::Direction::right);
        ASSERT_TRUE(screen.on_letters());
        move(hui::Direction::up);
        EXPECT_EQ(model.view.vod_focus, 2); // Beta; nothing from Drama or Other.
        move(hui::Direction::up);
        EXPECT_EQ(model.view.vod_focus, 1); // Alpha; Browse all is not indexed.
        EXPECT_TRUE(screen.back());
        EXPECT_FALSE(screen.on_letters());
        EXPECT_EQ(model.view.vod_category, "Genres / Comedy");
        model.close();
    }
}

TEST_F(VodTest, AlphabetRailUsesFilteredTitlesAndDoesNotReorderEpisodes)
{
    ptv::Model model(dir);
    ASSERT_TRUE(model.open());
    model.view.vod_kind = static_cast<int>(ptv::VodKind::movies);
    model.view.vod_all = true;
    model.view.vod_query = "Alpha";
    hui::ui::Fonts fonts;
    ptv::Shared shared(model, fonts, {});
    ptv::VodScreen screen(shared);
    screen.enter();
    ASSERT_TRUE(settle(model));
    screen.update();
    ASSERT_EQ(screen.result_count(), 1u);
    hui::ui::Feedback feedback;
    const auto move = [&](hui::Direction direction)
    {
        hui::InputFrame input;
        input.nav = direction;
        screen.handle(input, feedback);
    };
    move(hui::Direction::right);
    ASSERT_TRUE(screen.on_letters());
    move(hui::Direction::down);
    EXPECT_EQ(model.view.vod_focus, 0); // Beta is outside the search.
    ASSERT_TRUE(model.hide_category("US", true));
    screen.update();
    EXPECT_EQ(screen.result_count(), 0u);
    EXPECT_FALSE(screen.on_letters());
    move(hui::Direction::right);
    EXPECT_FALSE(screen.on_letters());
    ASSERT_TRUE(model.hide_category("US", false));
    model.view.vod_kind = static_cast<int>(ptv::VodKind::episodes);
    model.view.vod_series = "20";
    model.view.vod_series_group = "Comedy";
    model.view.vod_query.clear();
    model.view.vod_sort = 0;
    screen.enter();
    ASSERT_TRUE(settle(model));
    screen.update();
    const auto episodes = screen.result_titles();
    ASSERT_EQ(episodes.size(), 3u);
    move(hui::Direction::right);
    EXPECT_FALSE(screen.on_letters());
    EXPECT_EQ(model.view.vod_sort, 0);
    EXPECT_EQ(screen.result_titles(), episodes);
    model.close();
}

