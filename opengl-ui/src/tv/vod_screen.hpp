// ProsperoTV - Movies, nested provider categories, shows and seasons.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "tv/shared.hpp"
#include "ui/glyphs.hpp"
#include <unordered_map>
namespace ptv
{
class VodScreen
{
  public:
    explicit VodScreen(Shared &shared) : shared_(shared)
    {
    }
    void enter();
    void enter_kind(VodKind kind);
    void update();
    void handle(const InputFrame &, ui::Feedback &);
    bool back();
    void refresh();
    void draw(ui::Canvas &) const;
    std::vector<std::string> image_urls() const;
    int hints(ui::Hint *, int) const;
    bool details_open() const
    {
        return details_open_;
    }
    bool filters_open() const
    {
        return filters_open_;
    }
    bool categories_open() const
    {
        return categories_open_;
    }
    bool at_top() const
    {
        return !details_open_ && !filters_open_ && !categories_open_ && !letters_focused_ &&
               !sidebar_focused_ &&
               (columns()==1 ? shared_.model.view.vod_focus < columns() : toolbar_focused_);
    }
    bool on_letters() const
    {
        return letters_focused_;
    }
    unsigned result_count() const;
    std::vector<std::string> result_titles() const; // in the order they are listed

  private:
    enum class Kind
    {
        movies,
        shows,
        all,
        category,
        item,
        resume // carry on with a show, at the top of its episode list
    };
    struct Row
    {
        Kind kind;
        std::string text, category;
        unsigned item = 0;
        std::optional<unsigned> count = std::nullopt;
        std::string key{};
    };
    void sync();
    int columns() const;
    int page_size() const;
    bool show_sidebar() const;
    void sync_sidebar();
    void ensure_sidebar_visible();
    void handle_sidebar(const InputFrame &, ui::Feedback &);
    void draw_sidebar(ui::Canvas &) const;
    bool has_letters() const;
    int current_letter() const;
    void enter_letters();
    void draw_letters(ui::Canvas &) const;
    void open_details(unsigned item_index);
    void draw_details(ui::Canvas &) const;
    void draw_filters(ui::Canvas &) const;
    void handle_filters(const InputFrame &);
    struct CategoryChoice
    {
        std::string name;
        unsigned count = 0;
        bool pinned = false;
        bool hidden = false;
    };
    void rebuild_category_choices();
    void open_categories();
    void draw_categories(ui::Canvas &) const;
    void handle_categories(const InputFrame &, ui::Feedback &);
    void apply_category_language_filter(int lang_index, ui::Feedback &);
    // A row that stands for one movie or episode, with its artwork beside it.
    static bool shows_a_title(const Row &row);
    const Row *focused() const;
    Shared &shared_;
    std::vector<Row> rows_;
    // Movie quality variants grouped by normalized (title, year), indexed by primary catalog item.
    std::unordered_map<unsigned, std::vector<unsigned>> movie_variants_;
    int detail_variant_ = 0;
    unsigned revision_ = ~0u, model_revision_ = ~0u, counts_revision_ = ~0u;
    int top_ = 0;
    std::array<int, kLetterCount> letter_starts_{};
    bool letters_focused_ = false;
    bool details_open_ = false, filters_open_ = false, categories_open_ = false;
    bool categories_show_hidden_ = false;
    bool cat_lang_open_ = false;
    int cat_lang_focus_ = 0;
    int filter_focus_ = 0;
    int category_focus_ = 0, category_top_ = 0;
    bool sidebar_focused_ = false;
    int sidebar_focus_ = 0, sidebar_top_ = 0;
    int sidebar_hold_dir_ = 0;
    float sidebar_hold_start_ = 0.0f;
    unsigned sidebar_revision_ = ~0u, sidebar_model_revision_ = ~0u;
    std::vector<CategoryChoice> category_choices_;
    float detail_scroll_ = 0;
    int detail_action_ = 0;
    std::string detail_item_id_;
    // A held L2 or R2 keeps turning pages, faster the longer it is held.
    bool toolbar_focused_=false;
    int toolbar_focus_=0;
    VodKind root_kind_ = VodKind::movies;
    int page_dir_ = 0;
    double page_started_ = 0.0, page_due_ = 0.0;
};
} // namespace ptv
