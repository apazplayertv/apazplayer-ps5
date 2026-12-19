// ApazPlayer - Native catalogue and source pages matching the desktop application.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "tv/shared.hpp"
#include <utility>
namespace ptv
{
class LiveHub
{
 public:
    explicit LiveHub(Shared &shared):shared_(shared){}
    ~LiveHub();
    void enter();void update();void handle(const InputFrame &,ui::Feedback &);void draw(ui::Canvas &)const;
    bool at_top()const{return focus_==-2&&!category_open_;}
    bool back(){if(category_open_){category_open_=false;return true;}return false;}
    std::vector<std::string> image_urls()const;
    std::string selected_id()const;
    bool take_sources(){return std::exchange(source_requested_,false);}
    bool take_guide(){return std::exchange(guide_requested_,false);}
    void selecting(bool on){selecting_=on;}
    std::string take_selection(){return std::exchange(selection_,{});}
 private:
    static void searched(const char *,void *);
    Shared &shared_;std::vector<unsigned> rows_;
    unsigned revision_=~0u;int filter_=0,sort_=0,focus_=-2,tool_=0,category_focus_=0;
    bool category_open_=false,prompt_=false,source_requested_=false,guide_requested_=false,selecting_=false;
    std::string selection_;
};
class SourcesHub
{
 public:
    explicit SourcesHub(Shared &shared):shared_(shared){}
    void handle(const InputFrame &,ui::Feedback &);void draw(ui::Canvas &)const;
    bool at_top()const{return focus_<2&&!actions_&&!confirm_remove_;}
    bool back(){if(actions_||confirm_remove_){actions_=confirm_remove_=false;return true;}return false;}
    bool take_open_license(){return std::exchange(open_license_,false);}
 private:
    Shared &shared_;int focus_=0,action_=0;bool actions_=false,confirm_remove_=false,open_license_=false;
};
}
