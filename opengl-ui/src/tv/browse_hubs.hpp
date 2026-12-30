// ApazPlayer - Native catalogue and source pages matching the desktop application.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "tv/shared.hpp"
#include <utility>
#include <vector>
namespace ptv
{
class LiveHub
{
 public:
    struct Row
    {
        unsigned index = 0;
        unsigned variants = 1;
    };
    explicit LiveHub(Shared &shared) : shared_(shared) {}
    ~LiveHub();
    void enter();
    void update();
    void handle(const InputFrame &, ui::Feedback &);
    void draw(ui::Canvas &) const;
    bool at_top() const { return zone_ == Zone::toolbar; }
    bool back()
    {
        if (zone_ == Zone::channels)
        {
            zone_ = Zone::categories;
            return true;
        }
        return false;
    }
    std::vector<std::string> image_urls() const;
    std::string selected_id() const;
    bool take_sources() { return std::exchange(source_requested_, false); }
    bool take_guide() { return std::exchange(guide_requested_, false); }
    void selecting(bool on) { selecting_ = on; }
    std::string take_selection() { return std::exchange(selection_, {}); }
    bool dedup_enabled() const { return dedup_; }
    unsigned hidden_duplicates() const { return hidden_duplicates_; }
    std::size_t row_count() const { return rows_.size(); }

 private:
    enum class Zone
    {
        toolbar,
        categories,
        channels
    };
    static void searched(const char *, void *);
    void apply_category(int index);
    void sync_category_focus();
    Shared &shared_;
    std::vector<Row> rows_;
    unsigned revision_ = ~0u;
    unsigned hidden_duplicates_ = 0;
    Zone zone_ = Zone::toolbar;
    int filter_ = 0;          // 0 = category/all, 1 = favorites, 2 = recent
    int sort_ = 0;            // 0 = provider order, 1 = A-Z, 2 = favorites first
    int focus_ = 0;           // channel index in rows_
    int tool_ = 0;            // 0 = search, 1 = sort, 2 = dedup
    int category_focus_ = 2;  // 0 = favorites, 1 = recent, 2 = all categories, 3.. = provider categories
    int cat_hold_dir_ = 0;
    float cat_hold_start_ = 0.0f;
    bool dedup_ = true;
    bool auto_selected_ = false;
    bool prompt_ = false;
    bool source_requested_ = false;
    bool guide_requested_ = false;
    bool selecting_ = false;
    std::string selection_;
};
class SourcesHub
{
 public:
    explicit SourcesHub(Shared &shared) : shared_(shared) {}
    void handle(const InputFrame &, ui::Feedback &);
    void draw(ui::Canvas &) const;
    bool at_top() const { return focus_ < 2 && !actions_ && !confirm_remove_; }
    bool back()
    {
        if (actions_ || confirm_remove_)
        {
            actions_ = confirm_remove_ = false;
            return true;
        }
        return false;
    }
    bool take_open_license() { return std::exchange(open_license_, false); }

 private:
    Shared &shared_;
    int focus_ = 0, action_ = 0;
    bool actions_ = false, confirm_remove_ = false, open_license_ = false;
};
} // namespace ptv
