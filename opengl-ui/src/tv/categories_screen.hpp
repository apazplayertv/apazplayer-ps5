// ApazPlayer - Categories hub over provider genres and groups.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "tv/shared.hpp"
#include <utility>
namespace ptv
{
class CategoriesScreen
{
 public:
    explicit CategoriesScreen(Shared &s):shared_(s){}
    ~CategoriesScreen();
    void update();
    void handle(const InputFrame &,ui::Feedback &);
    void draw(ui::Canvas &) const;
    bool at_top() const{return focus_<0;}
    int take_route(){return std::exchange(route_,-1);}
 private:
    void filter();
    static void searched(const char *,void *);
    Shared &shared_;
    std::vector<Model::CinemaCategory> all_,items_;
    std::string query_;
    unsigned revision_=~0u,search_revision_=~0u;
    int type_=0,tab_focus_=0,focus_=-1,route_=-1;
    bool prompt_=false,show_hidden_=false;
};
}
