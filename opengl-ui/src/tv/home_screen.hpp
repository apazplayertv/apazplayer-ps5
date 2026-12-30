// ApazPlayer - Windows cinema experience, drawn natively for the PS5.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "tv/shared.hpp"
#include <utility>
namespace ptv
{
class HomeScreen
{
  public:
    explicit HomeScreen(Shared &shared): shared_(shared) {}
    void enter(bool saved = false) { saved_mode_=saved; friend_picker_open_=false; update(); }
    void update();
    void handle(const InputFrame &, ui::Feedback &);
    void handle_saved(const InputFrame &, ui::Feedback &);
    bool at_top() const { return row_ < 0 && !details_open_; }
    bool saved_at_top() const { return saved_focus_ < 0 && !details_open_; }
    bool back() { if(friend_picker_open_){friend_picker_open_=false;return true;} if(!details_open_)return false; details_open_=false; friend_picker_open_=false; return true; }
    void draw(ui::Canvas &) const;
    void draw_saved(ui::Canvas &) const;
    std::vector<std::string> image_urls() const;
    struct FriendPeer
    {
        std::string account_id, display_name, friend_code;
    };
    struct FriendRecommendation
    {
        std::string id, title, media_type, from_name, note, poster_url, status;
        std::string year;
    };
    void set_friends(std::vector<FriendPeer> friends);
    void set_friend_recommendations(std::vector<FriendRecommendation> recs);
    std::string take_search_requested(){return std::exchange(search_requested_,{});}
    bool take_sources_requested(){return std::exchange(sources_requested_,false);}
    bool take_license_requested(){return std::exchange(license_requested_,false);}
    bool take_library_requested(){return std::exchange(library_requested_,false);}
    int requested_library_kind() const{return library_kind_;}
  private:
    struct Shelf { std::string title; std::vector<Model::HomeItem> items; int kind=-1; };
    const Model::HomeItem *selected() const;
    bool is_saved(const Model::HomeItem &) const;
    void activate(const Model::HomeItem &, ui::Feedback &);
    void details(ui::Canvas &) const;
    void refresh_saved_grid();
    Shared &shared_;
    std::vector<Shelf> shelves_;
    std::vector<Model::HomeItem> featured_, saved_grid_;
    std::array<std::vector<Model::HomeItem>,3> saved_;
    std::vector<int> focus_, top_;
    int row_=-1, hero_=0, hero_action_=0, saved_filter_=0, saved_focus_=-1, detail_action_=0;
    unsigned revision_=~0u, cinema_revision_=~0u;
    std::uint64_t day_=~std::uint64_t(0);
    std::int64_t source_=-1;
    bool sources_requested_=false,license_requested_=false,library_requested_=false,saved_mode_=false,details_open_=false,friends_dirty_=false,friend_picker_open_=false;
    int library_kind_=0, friend_picker_focus_=0;
    std::vector<FriendPeer> friends_;
    std::vector<FriendRecommendation> friend_recs_;
    std::string search_requested_;
    Model::HomeItem detail_item_;
    std::string requested_details_;
    float last_interaction_=0, carousel_at_=0;
};
}
