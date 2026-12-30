// ApazPlayer - Windows cinema experience, drawn natively for the PS5.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "tv/home_screen.hpp"
#include "tv/draw.hpp"
#include "tv/i18n.hpp"
#include "tv/platform.hpp"
#include <algorithm>
#include <unordered_set>
namespace ptv
{
namespace
{
constexpr int visible=5;
constexpr float card_width=330, card_step=350, shelf_step=316;
void cover(gfx::DrawList &draw,Rect box,ImageTexture image,Color tint=kWhite,float radius=10)
{
    if(!image.id||image.width<=0||image.height<=0){draw.gradient_rect(box,radius,tone::panel_lit,tone::night);return;}
    Rect uv{0,0,1,1};const float ratio=float(image.width)/image.height,target=box.w/box.h;
    if(ratio>target){uv.w=target/ratio;uv.x=(1-uv.w)/2;}
    else{uv.h=ratio/target;uv.y=(1-uv.h)/2;}
    draw.image(image.id,box,uv,tint,radius);
}
void contain_logo(gfx::DrawList &draw,Rect box,ImageTexture image,float radius=10)
{
    draw.gradient_rect(box,radius,tone::panel_lit,tone::night);
    draw.bordered_rect(box,radius,kClear,1,kWhite.with_alpha(.10f));
    if(!image.id||image.width<=0||image.height<=0)return;
    const float pad_x=28.f, pad_y=22.f;
    const float avail_w=std::max(1.f,box.w-pad_x*2), avail_h=std::max(1.f,box.h-pad_y*2);
    const float scale=std::min(avail_w/float(image.width),avail_h/float(image.height));
    const float w=float(image.width)*scale, h=float(image.height)*scale;
    draw.image(image.id,{box.x+(box.w-w)*0.5f,box.y+(box.h-h)*0.5f,w,h},{0,0,1,1},kWhite,6);
}
std::string format_remaining(std::uint64_t remaining_us)
{
    const auto mins=std::max<std::uint64_t>(1,remaining_us/60000000ULL);
    if(mins>=60)
    {
        const auto h=mins/60, m=mins%60;
        return std::to_string(h)+"h"+(m<10?"0":"")+std::to_string(m)+tr(" restantes");
    }
    return std::to_string(mins)+tr(" min restantes");
}
void label(gfx::DrawList &draw,const ui::Fonts &fonts,const ui::FontRef &usual,const std::string &text,float x,float y,float size,float width,Color color)
{
    const auto &face=face_for(fonts,usual,text);
    ui::text(draw,face,face.font->fit(readable(face,text),size,width),x,y,size,color);
}
void tile(ui::Canvas &canvas,const Shared &shared,const Model::HomeItem &item,Rect box,bool focused)
{
    auto &draw=canvas.list;
    const bool is_live=(item.cinema_kind==2)||(!item.on_demand&&item.duration_us==0&&item.cinema_kind<0);
    const auto img=shared.images.find(item.logo);
    if(is_live)contain_logo(draw,box,img);
    else if(img.id&&img.width>0&&img.height>0)cover(draw,box,img);
    else
    {
        const auto colors=art_colors(item.title);
        draw.bordered_rect(box,10,tone::panel_lit,1,shared.theme.outline);
        draw.gradient_rect({box.x+2,box.y+2,box.w-4,box.h-4},8,colors.top.with_alpha(.78f),colors.bottom.with_alpha(.90f));
        iptv::Channel named;named.name=item.title;
        const auto initials=monogram(named);
        const auto &mface=face_for(canvas.fonts,canvas.fonts.display,initials);
        ui::text(draw,mface,readable(mface,initials),box.cx(),box.cy()+16,44,kWhite.with_alpha(.92f),gfx::Align::center);
    }

    if(focused)
    {
        draw.bordered_rect(box.inset(-7),15,kClear,3,tone::accent.with_alpha(.28f));
        draw.bordered_rect(box.inset(-4),12,kClear,3,tone::accent);
    }

    if(is_live)
    {
        // Crisp LIVE pill badge at top-right of TV channel cards.
        const Rect pill{box.x+box.w-102,box.y+10,92,26};
        draw.bordered_rect(pill,13,tone::night.with_alpha(.82f),1,Color::rgb(0xff4d5e,.78f));
        draw.circle(pill.x+14,pill.cy(),4,Color::rgb(0xff4d5e));
        ui::text(draw,canvas.fonts.semibold,tr("DIRECT"),pill.x+24,pill.y+18,13,kWhite);
    }

    if(item.on_demand&&item.duration_us)
    {
        // Soft bottom scrim + circular Play badge at bottom-left + accent progress bar.
        draw.gradient_rect({box.x,box.y+box.h-74,box.w,74},0,tone::night.with_alpha(0),tone::night.with_alpha(.84f));
        const float cx=box.x+28, cy=box.y+box.h-30, r=19;
        if(focused)draw.circle(cx,cy,r+4,tone::accent.with_alpha(.30f));
        draw.circle(cx,cy,r,focused?tone::accent:tone::night.with_alpha(.82f));
        if(!focused)draw.bordered_rect({cx-r,cy-r,r*2,r*2},r,kClear,1.2f,kWhite.with_alpha(.28f));
        const Color ink=focused?tone::ink:kWhite;
        draw.rounded_rect({cx-4.5f,cy-7.f,3.5f,14.f},1.5f,ink);
        draw.rounded_rect({cx-1.2f,cy-4.8f,3.5f,9.6f},1.5f,ink);
        draw.rounded_rect({cx+2.1f,cy-2.4f,3.5f,4.8f},1.5f,ink);

        const float progress=std::clamp(float(double(item.position_us)/item.duration_us),0.f,1.f);
        draw.rounded_rect({box.x,box.y+box.h-4,box.w,4},1,kWhite.with_alpha(.22f));
        draw.rounded_rect({box.x,box.y+box.h-4,box.w*progress,4},1,tone::accent);
    }
    label(draw,canvas.fonts,canvas.fonts.semibold,item.title,box.x,box.y+box.h+33,23,box.w,shared.theme.text);
    std::string detail=item.detail;
    if(item.cinema_kind<0&&item.duration_us>item.position_us)
        detail=format_remaining(item.duration_us-item.position_us);
    label(draw,canvas.fonts,canvas.fonts.regular,detail,box.x,box.y+box.h+63,18,box.w,shared.theme.text_muted);
}
}
void HomeScreen::refresh_saved_grid()
{
    saved_grid_.clear();
    for(int kind=0;kind<3;++kind)if(saved_filter_==0||saved_filter_==kind+1)
        saved_grid_.insert(saved_grid_.end(),saved_[kind].begin(),saved_[kind].end());
    saved_focus_=std::clamp(saved_focus_,-1,std::max(-1,int(saved_grid_.size())-1));
}
void HomeScreen::set_friends(std::vector<FriendPeer> friends)
{
    friends_ = std::move(friends);
    if (friends_.empty()) friend_picker_open_ = false;
    friends_dirty_ = true;
}

void HomeScreen::set_friend_recommendations(std::vector<FriendRecommendation> recs)
{
    friend_recs_ = std::move(recs);
    friends_dirty_ = true;
}

void HomeScreen::update()
{
    auto &model=shared_.model;
    model.enable_cinema(true);
    if(!saved_mode_&&!details_open_&&row_<0&&hero_action_==0&&featured_.size()>1&&
       shared_.clock-carousel_at_>9 && shared_.clock-last_interaction_>9)
    {hero_=(hero_+1)%int(featured_.size());carousel_at_=shared_.clock;}
    if(!featured_.empty()&&requested_details_!=featured_[hero_].id)
    {requested_details_=featured_[hero_].id;model.request_cinema_details(featured_[hero_]);}

    const auto day=platform::unix_time()/86400;
    if(!friends_dirty_&&revision_==model.revision()&&cinema_revision_==model.search_revision()&&day_==day&&source_==model.selected_source_id())return;
    friends_dirty_=false;
    const std::string previous=featured_.empty()?"":featured_[hero_].id;
    const bool source_changed=source_!=model.selected_source_id();
    revision_=model.revision();cinema_revision_=model.search_revision();day_=day;source_=model.selected_source_id();
    auto discoveries=model.cinema_items(); saved_=model.cinema_saved_items();
    auto recent_movies=model.cinema_recent_movies();
    auto recent_live=model.cinema_recent_live();
    featured_.clear();
    // Match Windows hero: up to 3 featured movies (preferring newest additions) + 2 series.
    const auto &hero_movies=recent_movies.empty()?discoveries[0]:recent_movies;
    for(unsigned at=0;at<3&&at<hero_movies.size();++at)featured_.push_back(hero_movies[at]);
    for(unsigned at=0;at<2&&at<discoveries[1].size();++at)featured_.push_back(discoveries[1][at]);
    if(featured_.empty()&&!discoveries[2].empty())featured_.push_back(discoveries[2][0]);
    hero_=0;for(unsigned i=0;i<featured_.size();++i)if(featured_[i].id==previous)hero_=int(i);
    if(previous.empty())carousel_at_=shared_.clock;
    if(details_open_)detail_item_=model.describe_cinema(detail_item_);
    shelves_.clear();auto resumes=model.home_items()[0];
    std::erase_if(resumes,[](const auto &item){return !item.on_demand;});
    if(!resumes.empty())shelves_.push_back({tr("Reprendre la lecture"),std::move(resumes),-1});
    if(!friend_recs_.empty())
    {
        auto norm_title = [](std::string s) {
            std::string out;
            out.reserve(s.size());
            for (unsigned char ch : s) {
                if (ch >= 'A' && ch <= 'Z') out.push_back(char(ch - 'A' + 'a'));
                else if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) out.push_back(char(ch));
                else out.push_back(' ');
            }
            const char *noise[] = {"4k ", "8k ", "uhd ", "fhd ", "hd ", "top ", "nf ", "fr ", "en ", "de ", "es ", "ar ", "vf ", "vostfr ", "amz ", "d+ ", "vip "};
            for (int pass = 0; pass < 3; ++pass) {
                while (!out.empty() && out.front() == ' ') out.erase(out.begin());
                for (const char *n : noise) {
                    const std::size_t len = std::strlen(n);
                    if (out.rfind(n, 0) == 0) { out.erase(0, len); break; }
                }
            }
            std::string compact;
            for (char c : out) {
                if (c == ' ' && (compact.empty() || compact.back() == ' ')) continue;
                compact.push_back(c);
            }
            while (!compact.empty() && compact.back() == ' ') compact.pop_back();
            return compact;
        };
        auto find_local_poster = [&](const std::string &title) -> std::string {
            const std::string q = norm_title(title);
            if (q.size() < 2) return {};
            auto scan_vec = [&](const std::vector<Model::HomeItem> &vec) -> std::string {
                for (const auto &cand : vec)
                {
                    if (cand.logo.empty()) continue;
                    const std::string ct = norm_title(cand.title);
                    if (ct == q || ct.find(q) != std::string::npos || q.find(ct) != std::string::npos)
                        return cand.logo;
                }
                return {};
            };
            if (auto p = scan_vec(recent_movies); !p.empty()) return p;
            if (auto p = scan_vec(resumes); !p.empty()) return p;
            if (auto p = scan_vec(discoveries[0]); !p.empty()) return p;
            if (auto p = scan_vec(discoveries[1]); !p.empty()) return p;
            if (auto p = scan_vec(saved_[0]); !p.empty()) return p;
            if (auto p = scan_vec(saved_[1]); !p.empty()) return p;
            return {};
        };
        std::vector<Model::HomeItem> recs_items;
        recs_items.reserve(friend_recs_.size());
        for(const auto &r:friend_recs_)
        {
            Model::HomeItem it;
            it.id="friend:"+r.id;
            it.title=r.title;
            it.detail=r.from_name.empty()?tr("Recommandé par un ami"):(tr("De ")+r.from_name);
            if(!r.note.empty())it.detail+=" — "+r.note;
            it.logo=r.poster_url.empty()?find_local_poster(r.title):r.poster_url;
            it.year=r.year;
            it.plot=r.note;
            it.on_demand=true;
            it.cinema_kind=6;
            recs_items.push_back(std::move(it));
        }
        shelves_.push_back({tr("Recommandations d’amis"),std::move(recs_items),6});
    }
    if(!recent_movies.empty())shelves_.push_back({tr("Nouveautés"),std::move(recent_movies),0});
    if(!recent_live.empty())shelves_.push_back({tr("Chaînes récemment regardées"),std::move(recent_live),2});
    if(!discoveries[0].empty())shelves_.push_back({tr("Des films pour votre soirée"),std::move(discoveries[0]),0});
    if(!discoveries[1].empty())shelves_.push_back({tr("Votre prochaine série"),std::move(discoveries[1]),1});
    std::vector<Model::HomeItem> my_list;
    for(int kind=0;kind<2;++kind)my_list.insert(my_list.end(),saved_[kind].begin(),saved_[kind].end());
    if(!my_list.empty())shelves_.push_back({tr("Ma liste"),std::move(my_list),5});
    // Live TV shelf: favorites first, then recently/most watched channels (never drop watched channels).
    std::vector<Model::HomeItem> live_shelf;
    std::unordered_set<std::string> live_seen;
    const auto push_live_shelf=[&](const Model::HomeItem &it){
        if(live_shelf.size()>=12||!live_seen.insert(it.id).second)return;
        live_shelf.push_back(it);
    };
    for(const auto &it:saved_[2])push_live_shelf(it);
    for(const auto &it:discoveries[2])push_live_shelf(it);
    if(!live_shelf.empty())shelves_.push_back({tr("Votre télévision, en direct"),std::move(live_shelf),2});
    focus_.resize(shelves_.size());top_.resize(shelves_.size());
    for(unsigned i=0;i<shelves_.size();++i)
    {
        focus_[i]=std::clamp(focus_[i],0,int(shelves_[i].items.size())-1);
        top_[i]=std::clamp(top_[i],std::max(0,focus_[i]-visible+1),focus_[i]);
    }
    row_=source_changed?-1:std::clamp(row_,-1,int(shelves_.size())-1);
    if(source_changed){details_open_=false;friend_picker_open_=false;saved_focus_=-1;}
    refresh_saved_grid();
}
const Model::HomeItem *HomeScreen::selected() const
{
    if(row_<0)return featured_.empty()?nullptr:&featured_[hero_];
    return &shelves_[row_].items[focus_[row_]];
}
bool HomeScreen::is_saved(const Model::HomeItem &item) const
{
    if(item.cinema_kind<0||item.cinema_kind>2)return false;
    return std::any_of(saved_[item.cinema_kind].begin(),saved_[item.cinema_kind].end(),[&](const auto &saved){return saved.id==item.id;});
}
void HomeScreen::activate(const Model::HomeItem &item,ui::Feedback &feedback)
{
    const bool ok=shared_.model.play_cinema(item);
    if(ok&&item.cinema_kind==1){library_requested_=true;library_kind_=1;}
    if(!ok)shared_.toasts.push(ui::StatusKind::warning,tr("Ce contenu n’est plus disponible dans votre source."));
    feedback.play(ok?audio::Cue::select:audio::Cue::error);
}
void HomeScreen::handle(const InputFrame &input,ui::Feedback &feedback)
{
    update();
    if(input.nav!=Direction::none||input.pressed){last_interaction_=shared_.clock;carousel_at_=shared_.clock;}
    if(details_open_)
    {
        if(friend_picker_open_)
        {
            if(input.is_pressed(Action::back)){friend_picker_open_=false;return;}
            if(!friends_.empty() && (input.nav==Direction::up||input.nav==Direction::down))
            {
                friend_picker_focus_=std::clamp(friend_picker_focus_+(input.nav==Direction::up?-1:1),0,int(friends_.size())-1);
                feedback.play(audio::Cue::focus);
                return;
            }
            if(!friends_.empty() && input.is_pressed(Action::confirm))
            {
                const auto &f = friends_[friend_picker_focus_];
                platform::license_send_friend_rec(
                    f.account_id,
                    detail_item_.cinema_kind==1?"series":"movie",
                    detail_item_.title,
                    detail_item_.year,
                    detail_item_.logo,
                    "");
                shared_.toasts.push(ui::StatusKind::info,tr("Recommandation envoyée !"),f.display_name,5.0f);
                feedback.play(audio::Cue::select);
                friend_picker_open_=false;
                return;
            }
            return;
        }
        const bool is_resume = detail_item_.cinema_kind < 0 && detail_item_.on_demand;
        const bool can_fav = detail_item_.cinema_kind >= 0 && detail_item_.cinema_kind <= 2;
        const bool can_rec = !friends_.empty() && (detail_item_.cinema_kind==0 || detail_item_.cinema_kind==1 || (detail_item_.cinema_kind<0 && detail_item_.on_demand));
        const int max_action = is_resume ? (can_rec ? 3 : 2) : ((can_fav ? 1 : 0) + (can_rec ? 1 : 0));
        if(input.is_pressed(Action::back)){details_open_=false;return;}
        if(max_action > 0 && (input.nav==Direction::left||input.nav==Direction::right))
        {
            detail_action_=std::clamp(detail_action_+(input.nav==Direction::left?-1:1),0,max_action);
            feedback.play(audio::Cue::focus);
            return;
        }
        if(can_fav && input.is_pressed(Action::west))
        {
            const bool added=!is_saved(detail_item_);
            const bool ok=shared_.model.toggle_cinema_favorite(detail_item_);
            if(ok)shared_.toasts.push(ui::StatusKind::info,added?tr("Ajouté à Ma liste."):tr("Retiré de Ma liste."));
            feedback.play(ok?audio::Cue::select:audio::Cue::error);
            update();
            return;
        }
        if(input.is_pressed(Action::confirm))
        {
            if(is_resume && detail_action_==1)
            {
                const bool ok=shared_.model.restart_home(detail_item_.id);
                details_open_=false;
                if(!ok)shared_.toasts.push(ui::StatusKind::warning,tr("Ce contenu n’est plus disponible dans votre source."));
                feedback.play(ok?audio::Cue::select:audio::Cue::error);
            }
            else if(is_resume && detail_action_==2)
            {
                shared_.model.remove_home_resume(detail_item_.id);
                details_open_=false;
                shared_.toasts.push(ui::StatusKind::info,tr("Retiré de Reprendre la lecture."));
                feedback.play(audio::Cue::select);
                update();
            }
            else if(can_fav && detail_action_==1)
            {
                const bool added=!is_saved(detail_item_);
                const bool ok=shared_.model.toggle_cinema_favorite(detail_item_);
                if(ok)shared_.toasts.push(ui::StatusKind::info,added?tr("Ajouté à Ma liste."):tr("Retiré de Ma liste."));
                feedback.play(ok?audio::Cue::select:audio::Cue::error);
                update();
            }
            else if(can_rec && ((is_resume && detail_action_==3) || (!is_resume && detail_action_==(can_fav?2:1))))
            {
                friend_picker_focus_=0;
                friend_picker_open_=true;
                feedback.play(audio::Cue::select);
            }
            else
            {
                details_open_=false;
                activate(detail_item_,feedback);
            }
        }
        return;
    }
    if(input.nav==Direction::up)row_=std::max(-1,row_-1);
    else if(input.nav==Direction::down)row_=std::min(int(shelves_.size())-1,row_+1);
    if(row_<0)
    {
        const bool no_source=!shared_.model.is_set_up(shared_.model.active_source());
        if(no_source)
        {
            if(input.nav==Direction::left)hero_action_=0;
            else if(input.nav==Direction::right)hero_action_=1;
            else if(input.is_pressed(Action::north)){license_requested_=true;return;}
        }
        else if(!featured_.empty())
        {
            if(input.is_pressed(Action::jump_next)||input.is_pressed(Action::jump_prev))
                hero_=(hero_+(input.is_pressed(Action::jump_next)?1:int(featured_.size())-1))%int(featured_.size());
            else if(input.nav==Direction::left||input.nav==Direction::right)
            {
                hero_action_+=input.nav==Direction::left?-1:1;
                if(hero_action_<0){hero_=(hero_+int(featured_.size())-1)%int(featured_.size());hero_action_=0;}
                if(hero_action_>2){hero_=(hero_+1)%int(featured_.size());hero_action_=0;}
            }
        }
        if(input.is_pressed(Action::confirm))
        {
            if(no_source)
            {
                if(hero_action_==1)license_requested_=true;
                else sources_requested_=true;
                return;
            }
            if(featured_.empty()){library_requested_=true;library_kind_=0;return;}
            if(hero_action_==0)activate(featured_[hero_],feedback);
            else if(hero_action_==1){shared_.model.toggle_cinema_favorite(featured_[hero_]);update();}
            else{detail_item_=shared_.model.describe_cinema(featured_[hero_]);detail_action_=0;friend_picker_open_=false;details_open_=true;shared_.model.request_cinema_details(detail_item_);}
        }
    }
    else
    {
        int &at=focus_[row_];const int count=int(shelves_[row_].items.size());
        int move=input.nav==Direction::left?-1:input.nav==Direction::right?1:0;
        if(input.is_pressed(Action::jump_next))move=visible;
        if(input.is_pressed(Action::jump_prev))move=-visible;
        at=std::clamp(at+move,0,count-1);top_[row_]=std::clamp(top_[row_],std::max(0,at-visible+1),at);
        if(input.is_pressed(Action::confirm))
        {
            const auto &picked=shelves_[row_].items[at];
            if(picked.cinema_kind==6)
            {
                search_requested_=picked.title;
                if(picked.id.rfind("friend:",0)==0)
                    platform::license_mark_friend_rec(picked.id.substr(7),"seen");
                feedback.play(audio::Cue::select);
            }
            else if(picked.cinema_kind==0 || (picked.cinema_kind<0 && picked.on_demand))
            {
                detail_item_=shared_.model.describe_cinema(picked);
                detail_action_=0;
                friend_picker_open_=false;
                details_open_=true;
                shared_.model.request_cinema_details(detail_item_);
                feedback.play(audio::Cue::select);
            }
            else activate(picked,feedback);
        }
        if(input.is_pressed(Action::west))
        {
            if(shelves_[row_].items[at].cinema_kind==6)
            {
                const auto &picked=shelves_[row_].items[at];
                if(picked.id.rfind("friend:",0)==0)
                {
                    const std::string rec_id=picked.id.substr(7);
                    platform::license_mark_friend_rec(rec_id,"dismissed");
                    std::erase_if(friend_recs_,[&](const auto &r){return r.id==rec_id;});
                    friends_dirty_=true;
                }
                shared_.toasts.push(ui::StatusKind::info,tr("Recommandation masquée."));
                feedback.play(audio::Cue::select);
                update();
            }
            else if(shelves_[row_].kind<0 && shelves_[row_].items[at].on_demand)
            {
                shared_.model.remove_home_resume(shelves_[row_].items[at].id);
                shared_.toasts.push(ui::StatusKind::info,tr("Retiré de Reprendre la lecture."));
                feedback.play(audio::Cue::select);
                update();
            }
            else
            {
                const bool added=!is_saved(shelves_[row_].items[at]);
                const bool ok=shared_.model.toggle_cinema_favorite(shelves_[row_].items[at]);
                if(ok)shared_.toasts.push(ui::StatusKind::info,added?tr("Ajouté à Ma liste."):tr("Retiré de Ma liste."));
                feedback.play(ok?audio::Cue::select:audio::Cue::error);
                update();
            }
        }
        if(input.is_pressed(Action::touch))
        {
            detail_item_=shared_.model.describe_cinema(shelves_[row_].items[at]);
            detail_action_=0;
            friend_picker_open_=false;
            details_open_=true;
            shared_.model.request_cinema_details(detail_item_);
        }
    }
}
void HomeScreen::handle_saved(const InputFrame &input,ui::Feedback &feedback)
{
    update();
    if(details_open_){handle(input,feedback);return;}
    if(saved_focus_<0)
    {
        const int move=input.nav==Direction::left?-1:input.nav==Direction::right?1:0;
        saved_filter_=std::clamp(saved_filter_+move,0,3);refresh_saved_grid();
        if((input.nav==Direction::down||input.is_pressed(Action::confirm))&&!saved_grid_.empty())saved_focus_=0;
        return;
    }
    if(input.nav==Direction::up&&saved_focus_<visible){saved_focus_=-1;return;}
    const int move=input.nav==Direction::left?-1:input.nav==Direction::right?1:input.nav==Direction::up?-visible:input.nav==Direction::down?visible:0;
    saved_focus_=std::clamp(saved_focus_+move,0,std::max(0,int(saved_grid_.size())-1));
    if(saved_grid_.empty())return;
    const auto item=saved_grid_[saved_focus_];
    if(input.is_pressed(Action::confirm))
    {
        if(item.cinema_kind==0)
        {
            detail_item_=shared_.model.describe_cinema(item);
            detail_action_=0;
            friend_picker_open_=false;
            details_open_=true;
            shared_.model.request_cinema_details(detail_item_);
            feedback.play(audio::Cue::select);
        }
        else activate(item,feedback);
    }
    if(input.is_pressed(Action::west))
    {
        const bool added=!is_saved(item);
        const bool ok=shared_.model.toggle_cinema_favorite(item);
        if(ok)shared_.toasts.push(ui::StatusKind::info,added?tr("Ajouté à Ma liste."):tr("Retiré de Ma liste."));
        feedback.play(ok?audio::Cue::select:audio::Cue::error);
        update();
    }
    if(input.is_pressed(Action::touch)){detail_item_=shared_.model.describe_cinema(item);detail_action_=0;friend_picker_open_=false;details_open_=true;shared_.model.request_cinema_details(detail_item_);}
}
std::vector<std::string> HomeScreen::image_urls() const
{
    std::vector<std::string> urls;
    const auto add=[&](const Model::HomeItem &item){if(!item.logo.empty()&&std::find(urls.begin(),urls.end(),item.logo)==urls.end())urls.push_back(item.logo);};
    if(saved_mode_)
    {
        const int first=std::max(0,saved_focus_/visible-1)*visible;
        for(int i=first;i<int(saved_grid_.size())&&i<first+visible*3;++i)add(saved_grid_[i]);
    }
    else
    {
        // Prioritize Continue Watching (first shelf) before hero & lower shelves
        const int first=std::max(0,row_-1);
        for(int i=first;i<int(shelves_.size())&&i<first+3;++i)
            for(int at=top_[i];at<int(shelves_[i].items.size())&&at<top_[i]+visible;++at)add(shelves_[i].items[at]);
        if(!featured_.empty()){add(featured_[hero_]);add(featured_[(hero_+1)%featured_.size()]);}
    }
    if(details_open_)add(detail_item_);
    return urls;
}
void HomeScreen::details(ui::Canvas &canvas) const
{
    if(!details_open_)return;
    auto &draw=canvas.list;const auto &fonts=canvas.fonts;
    draw.rounded_rect({0,140,1920,850},0,tone::night.with_alpha(.94f));
    const Rect modal{280,200,1360,690};draw.bordered_rect(modal,20,tone::panel,1,kWhite.with_alpha(.12f));
    const Rect cover_box{314,234,320,470};
    const auto cover_img=shared_.images.find(detail_item_.logo);
    if(cover_img.id&&cover_img.width>0&&cover_img.height>0)cover(draw,cover_box,cover_img);
    else
    {
        const auto colors=art_colors(detail_item_.title);
        draw.bordered_rect(cover_box,12,tone::panel_lit,1,shared_.theme.outline);
        draw.rounded_rect({cover_box.x+12,cover_box.y+12,cover_box.w-24,cover_box.h-24},8,colors.bottom.with_alpha(.45f));
        iptv::Channel named;named.name=detail_item_.title;
        const auto initials=monogram(named);
        const auto &mface=face_for(fonts,fonts.display,initials);
        ui::text(draw,mface,readable(mface,initials),cover_box.cx(),cover_box.cy()+18,64,tone::accent,gfx::Align::center);
    }
    const auto &face=title_face(fonts,detail_item_.title);
    ui::paragraph(draw,face,readable(face,detail_item_.title),680,300,43,900,54,shared_.theme.text,3);
    std::string meta;
    const auto add_meta=[&](const std::string &part){if(part.empty())return;if(!meta.empty())meta+="   ·   ";meta+=part;};
    add_meta(detail_item_.year);
    add_meta(detail_item_.genre);
    if(!detail_item_.rating.empty())add_meta(std::string("★ ")+detail_item_.rating+" / 10");
    if(!meta.empty())label(draw,fonts,fonts.regular,meta,680,455,22,880,tone::accent);
    const auto text=detail_item_.plot.empty()?tr("Retrouvez ce programme dans votre catalogue. Les informations détaillées dépendent de votre fournisseur."):detail_item_.plot;
    const auto &body=face_for(fonts,fonts.regular,text);
    const float next_y=ui::paragraph(draw,body,readable(body,text),680,506,23,880,36,shared_.theme.text_muted,6);
    if(!detail_item_.cast.empty()&&next_y<740)
    {
        const std::string cast=std::string(tr("Cast"))+": "+detail_item_.cast;
        const auto &cface=face_for(fonts,fonts.regular,cast);
        ui::paragraph(draw,cface,readable(cface,cast),680,next_y+14,20,880,30,shared_.theme.text_muted,2);
    }
    const bool is_resume = detail_item_.cinema_kind < 0 && detail_item_.on_demand;
    const bool can_fav = detail_item_.cinema_kind >= 0 && detail_item_.cinema_kind <= 2;
    const bool can_rec = !friends_.empty() && (detail_item_.cinema_kind==0 || detail_item_.cinema_kind==1 || (detail_item_.cinema_kind<0 && detail_item_.on_demand));
    if(is_resume)
    {
        const char *labels[3] = {tr("▶  Reprendre"), tr("↺  Recommencer"), tr("×  Retirer")};
        const float widths[3] = {205.f, 225.f, 165.f};
        float bx = 680.f;
        for(int i=0;i<3;++i)
        {
            const Rect btn{bx, 798, widths[i], 56};
            const bool active = detail_action_ == i;
            draw.rounded_rect(btn, 10, active ? tone::accent : tone::panel_lit);
            if(active) draw.bordered_rect(btn.inset(-4), 13, kClear, 2, kWhite);
            ui::text(draw, fonts.semibold, labels[i], btn.cx(), btn.y+36, 20,
                     active ? tone::ink : shared_.theme.text, gfx::Align::center);
            bx += widths[i] + 12.f;
        }
        if(can_rec)
        {
            const Rect rec_btn{bx, 798, 225.f, 56};
            const bool rec_active = detail_action_ == 3;
            draw.rounded_rect(rec_btn, 10, rec_active ? tone::accent : tone::panel_lit);
            if(rec_active) draw.bordered_rect(rec_btn.inset(-4), 13, kClear, 2, kWhite);
            ui::text(draw, fonts.semibold, tr("★  Recommander"), rec_btn.cx(), rec_btn.y+36, 20,
                     rec_active ? tone::ink : shared_.theme.text, gfx::Align::center);
        }
        ui::text(draw,fonts.regular,tr("Rond · Fermer"),cover_box.cx(),835,19,shared_.theme.text_muted,gfx::Align::center);
    }
    else
    {
        const Rect play_btn{680,798,235,56};
        const bool play_active = detail_action_==0 || (!can_fav && !can_rec);
        draw.rounded_rect(play_btn,10,play_active?tone::accent:tone::panel_lit);
        if(play_active) draw.bordered_rect(play_btn.inset(-4),13,kClear,2,kWhite);
        ui::text(draw,fonts.semibold,detail_item_.cinema_kind==1?tr("▶  Voir épisodes"):tr("▶  Regarder"),play_btn.cx(),play_btn.y+36,21,play_active?tone::ink:shared_.theme.text,gfx::Align::center);
        float next_x = play_btn.x + play_btn.w + 16;
        if(can_fav)
        {
            const Rect fav_btn{next_x,798,255,56};
            const bool fav_active = detail_action_==1;
            draw.rounded_rect(fav_btn,10,fav_active?tone::accent:tone::panel_lit);
            if(fav_active) draw.bordered_rect(fav_btn.inset(-4),13,kClear,2,kWhite);
            ui::text(draw,fonts.semibold,is_saved(detail_item_)?tr("✓  Dans ma liste"):tr("+  Ma liste"),fav_btn.cx(),fav_btn.y+36,21,fav_active?tone::ink:shared_.theme.text,gfx::Align::center);
            next_x += fav_btn.w + 16;
        }
        if(can_rec)
        {
            const int rec_idx = can_fav ? 2 : 1;
            const Rect rec_btn{next_x,798,250,56};
            const bool rec_active = detail_action_==rec_idx;
            draw.rounded_rect(rec_btn,10,rec_active?tone::accent:tone::panel_lit);
            if(rec_active) draw.bordered_rect(rec_btn.inset(-4),13,kClear,2,kWhite);
            ui::text(draw,fonts.semibold,tr("★  Recommander"),rec_btn.cx(),rec_btn.y+36,21,rec_active?tone::ink:shared_.theme.text,gfx::Align::center);
        }
        ui::text(draw,fonts.regular,tr("Rond · Fermer"),cover_box.cx(),835,19,shared_.theme.text_muted,gfx::Align::center);
    }
    if(friend_picker_open_ && !friends_.empty())
    {
        draw.rounded_rect({0,0,1920,1080},0,tone::night.with_alpha(.72f));
        const int shown = std::min<int>(int(friends_.size()),6);
        const float box_h = 160.f + shown * 72.f;
        const Rect picker{660, (1080.f - box_h)*0.5f, 600, box_h};
        draw.bordered_rect(picker,18,tone::panel,1.5f,tone::accent.with_alpha(.45f));
        ui::text(draw,fonts.semibold,tr("Choisir un ami"),picker.x+32,picker.y+52,28,shared_.theme.text,gfx::Align::left);
        ui::text(draw,fonts.regular,detail_item_.title,picker.x+32,picker.y+84,18,tone::accent,gfx::Align::left);
        const int start = std::clamp(friend_picker_focus_-2,0,std::max(0,int(friends_.size())-shown));
        for(int i=0;i<shown;++i)
        {
            const int idx = start + i;
            const auto &f = friends_[idx];
            const Rect row{picker.x+24, picker.y+108 + i*72.f, picker.w-48, 60};
            const bool sel = idx == friend_picker_focus_;
            draw.rounded_rect(row,12,sel?tone::accent:tone::panel_lit);
            if(sel) draw.bordered_rect(row.inset(-3),14,kClear,2,kWhite);
            ui::text(draw,fonts.semibold,f.display_name,row.x+20,row.y+38,22,sel?tone::ink:shared_.theme.text,gfx::Align::left);
            ui::text(draw,fonts.regular,f.friend_code,row.x+row.w-20,row.y+38,18,sel?tone::ink.with_alpha(.75f):shared_.theme.text_muted,gfx::Align::right);
        }
        ui::text(draw,fonts.regular,tr("Croix · Sélectionner     Rond · Fermer"),picker.cx(),picker.y+box_h-18,17,shared_.theme.text_muted,gfx::Align::center);
    }
}
void HomeScreen::draw(ui::Canvas &canvas) const
{
    auto &draw=canvas.list;const auto &fonts=canvas.fonts;const auto &theme=shared_.theme;
    const bool no_source=!shared_.model.is_set_up(shared_.model.active_source());
    const float scroll=row_>0?row_*shelf_step:0;
    draw.push_clip({48,142,1824,845});
    const Rect hero{kMargin,148-scroll,1728,510};
    const Model::HomeItem *item=featured_.empty()?nullptr:&featured_[hero_];
    draw.rounded_rect(hero,16,tone::panel);
    if(item)
    {
        const auto image=shared_.images.find(item->logo);
        cover(draw,hero,image,kWhite.with_alpha(.28f),16);
        draw.gradient_rect_h(hero,16,tone::night,tone::night.with_alpha(.05f));
        draw.gradient_rect({hero.x,hero.y+hero.h-130,hero.w,130},0,tone::night.with_alpha(0),tone::night);
        if(image.id)
        {
            const float h=480,w=std::min(530.f,h*image.width/image.height);
            draw.image(image.id,{hero.x+hero.w-580+(530-w)/2,hero.y+15,w,h},{0,0,1,1},kWhite,8);
        }
    }
    const float left=hero.x+48;
    ui::text(draw,fonts.semibold,no_source?tr("VOTRE CINÉMA, VOTRE TÉLÉVISION"):tr("À DÉCOUVRIR SUR APAZPLAYER"),left,hero.y+76,17,tone::accent,gfx::Align::left,2);
    const std::string title=item?item->title:no_source?tr("Bienvenue chez vous."):tr("Votre prochain moment est ici.");
    const auto &face=title_face(fonts,title);
    ui::paragraph(draw,face,readable(face,title),left,hero.y+148,57,1000,67,theme.text,2);
    std::string meta=item?(item->cinema_kind==0?tr("Film"):item->cinema_kind==1?tr("Série"):tr("TV en direct")):"";
    if(item&&!item->year.empty())meta+="   "+item->year;
    if(item&&!item->rating.empty())meta+="   ★ "+item->rating;
    label(draw,fonts,fonts.regular,meta,left,hero.y+288,23,960,theme.text);
    const std::string copy=item?(item->plot.empty()?tr("Installez-vous. Retrouvez ce titre et tout votre catalogue dans votre espace."):item->plot):no_source?tr("Ajoutez votre source M3U ou votre compte Xtream pour profiter de vos programmes."):tr("Chargement de votre catalogue. Vos films et vos séries apparaîtront ici dès qu’ils seront prêts.");
    const auto &body=face_for(fonts,fonts.regular,copy);
    ui::paragraph(draw,body,readable(body,copy),left,hero.y+333,22,800,34,theme.text_muted,2);
    const Rect watch{left,hero.y+407,item?250.f:330.f,60};
    draw.rounded_rect(watch,9,tone::accent);
    if(row_<0&&hero_action_==0)draw.bordered_rect(watch.inset(-5),12,kClear,2,kWhite);
    ui::text(draw,fonts.semibold,item?tr("▶  Regarder"):no_source?tr("Ajouter une source"):tr("Explorer les films"),watch.x+22,watch.y+39,24,tone::ink);
    if(no_source)
    {
        const std::string qr_label=tr("QR Code · Smartphone / Licence");
        const float qr_w=std::max(360.f,fonts.semibold.measure(qr_label,23)+52.f);
        const Rect qr_btn{watch.x+watch.w+20.f,hero.y+407,qr_w,60};
        draw.rounded_rect(qr_btn,9,kWhite.with_alpha(.14f));
        if(row_<0&&hero_action_==1)draw.bordered_rect(qr_btn.inset(-5),12,kClear,2,kWhite);
        ui::text(draw,fonts.semibold,qr_label,qr_btn.x+24,qr_btn.y+39,23,theme.text);
    }
    if(item)
    {
        for(int action=1;action<=2;++action)
        {
            const Rect box{left+270+(action-1)*78,hero.y+407,60,60};
            draw.rounded_rect(box,30,kWhite.with_alpha(.14f));
            if(row_<0&&hero_action_==action)draw.bordered_rect(box.inset(-4),34,kClear,2,tone::accent);
            ui::text(draw,fonts.semibold,action==1?(is_saved(*item)?"✓":"+"):"i",box.cx(),box.y+40,32,theme.text,gfx::Align::center);
        }
        if(featured_.size()>1)
        {
            ui::text(draw,fonts.regular,"‹",hero.x-30,hero.cy()+20,58,theme.text);
            ui::text(draw,fonts.regular,"›",hero.x+hero.w+18,hero.cy()+20,58,theme.text);
            for(unsigned i=0;i<featured_.size();++i)draw.rounded_rect({870+i*26.f,hero.y+hero.h-17,i==unsigned(hero_)?22.f:8.f,8},4,i==unsigned(hero_)?tone::accent:kWhite.with_alpha(.35f));
        }
    }
    for(unsigned row=0;row<shelves_.size();++row)
    {
        const float y=718+row*shelf_step-scroll;if(y>1020||y+270<142)continue;
        ui::text(draw,fonts.semibold,shelves_[row].title,kMargin,y,29,theme.text);
        if(shelves_[row].kind<0 && row_==int(row))
            ui::text(draw,fonts.regular,tr("Carré · Retirer   ·   Croix · Options"),1720,y,18,theme.text_muted,gfx::Align::right);
        ui::text(draw,fonts.regular,"‹    ›",1824,y,27,tone::accent,gfx::Align::right);
        for(int at=top_[row];at<int(shelves_[row].items.size())&&at<top_[row]+visible;++at)
            tile(canvas,shared_,shelves_[row].items[at],{kMargin+(at-top_[row])*card_step,y+24,card_width,158},row_==int(row)&&at==focus_[row]);
    }
    draw.pop_clip();details(canvas);
}
void HomeScreen::draw_saved(ui::Canvas &canvas) const
{
    auto &draw=canvas.list;const auto &fonts=canvas.fonts;
    ui::text(draw,fonts.regular,tr("Vos envies et vos chaînes favorites, toujours à portée de main."),kMargin,178,23,shared_.theme.text_muted);
    const char *filters[]={tr("Tout"),tr("Films"),tr("Séries"),tr("TV en direct")};float x=kMargin;
    for(int i=0;i<4;++i)
    {
        const float w=fonts.semibold.measure(filters[i],21)+42;
        const Rect chip{x,208,w,47};draw.rounded_rect(chip,24,i==saved_filter_?tone::accent:tone::panel);
        if(saved_focus_<0&&i==saved_filter_)draw.bordered_rect(chip.inset(-4),27,kClear,2,kWhite);
        ui::text(draw,fonts.semibold,filters[i],x+21,239,21,i==saved_filter_?tone::ink:shared_.theme.text);
        x+=w+14;
    }
    if(saved_grid_.empty())
    {
        ui::text(draw,fonts.semibold,tr("Votre liste n’attend que vous."),kMargin,385,35,shared_.theme.text);
        ui::paragraph(draw,fonts.regular,tr("Ajoutez un film, une série ou une chaîne avec le bouton Carré ou depuis sa fiche pour les retrouver ici."),kMargin,443,24,1100,38,shared_.theme.text_muted,3);
    }
    const int first=std::max(0,saved_focus_/visible-1)*visible;
    for(int i=first;i<int(saved_grid_.size())&&i<first+visible*2;++i)
        tile(canvas,shared_,saved_grid_[i],{kMargin+((i-first)%visible)*card_step,296+((i-first)/visible)*276.f,card_width,170},i==saved_focus_);
    details(canvas);
}
}
