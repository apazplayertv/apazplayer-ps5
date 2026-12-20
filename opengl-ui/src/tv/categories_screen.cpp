// ApazPlayer - Categories hub over provider genres and groups.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "tv/categories_screen.hpp"
#include "tv/draw.hpp"
#include "tv/i18n.hpp"
#include "iptv_ime.h"
#include <algorithm>
namespace ptv
{
CategoriesScreen::~CategoriesScreen(){if(prompt_)iptv_ime_cancel();}
void CategoriesScreen::filter()
{
    items_.clear();
    for(const auto &item:all_)if((type_==0||item.kind==type_-1)&&contains_nocase(item.name,query_))items_.push_back(item);
    focus_=std::clamp(focus_,-1,std::max(-1,int(items_.size())-1));
}
void CategoriesScreen::update()
{
    shared_.model.enable_cinema(true);
    if(revision_==shared_.model.revision()&&search_revision_==shared_.model.search_revision())return;
    revision_=shared_.model.revision();search_revision_=shared_.model.search_revision();
    all_=shared_.model.cinema_categories(show_hidden_);filter();
}
void CategoriesScreen::searched(const char *text,void *self)
{
    auto &screen=*static_cast<CategoriesScreen *>(self);screen.prompt_=false;
    if(text)screen.query_=std::string(text).substr(0,1024);
    screen.focus_=-1;screen.filter();
}
void CategoriesScreen::handle(const InputFrame &input,ui::Feedback &feedback)
{
    update();
    if(input.is_pressed(Action::north))
    {
        if(!iptv_ime_busy()){prompt_=true;iptv_ime_request_prompt(query_.c_str(),tr("Trouver un genre ou une catégorie"),tr("Action, comédie, sport…"),IPTV_IME_BUFFER_CHARACTERS,&CategoriesScreen::searched,this);}
        return;
    }
    const bool has_hidden_tab = show_hidden_ || shared_.model.hidden_categories_count() > 0;
    const int max_tab = has_hidden_tab ? 4 : 3;
    tab_focus_ = std::clamp(tab_focus_, 0, max_tab);
    if(focus_<0)
    {
        if(input.is_pressed(Action::west)){query_.clear();filter();return;}
        const int move=input.nav==Direction::left?-1:input.nav==Direction::right?1:0;
        if(move!=0)
        {
            tab_focus_=std::clamp(tab_focus_+move,0,max_tab);
            if(tab_focus_<4 && type_!=tab_focus_){type_=tab_focus_;filter();}
        }
        if(input.is_pressed(Action::confirm)&&tab_focus_==4)
        {
            show_hidden_=!show_hidden_;
            if(!show_hidden_ && shared_.model.hidden_categories_count()==0)tab_focus_=type_;
            all_=shared_.model.cinema_categories(show_hidden_);
            filter();
            feedback.play(audio::Cue::select);
            return;
        }
        if((input.nav==Direction::down||(input.is_pressed(Action::confirm)&&tab_focus_<4))&&!items_.empty())focus_=0;
        return;
    }
    if(input.is_pressed(Action::touch)&&!items_.empty())
    {
        const auto &item=items_[focus_];
        if(!item.genre)
        {
            const bool next=!shared_.model.category_pinned(item.name);
            if(shared_.model.pin_category(item.name,next))
            {
                all_=shared_.model.cinema_categories(show_hidden_);filter();
                feedback.play(audio::Cue::select);
            }
            else feedback.play(audio::Cue::error);
        }
        else feedback.play(audio::Cue::error);
        return;
    }
    if(input.is_pressed(Action::west)&&!items_.empty())
    {
        const auto &item=items_[focus_];
        if(!item.genre)
        {
            const bool next=!shared_.model.category_hidden(item.name);
            if(shared_.model.hide_category(item.name,next))
            {
                all_=shared_.model.cinema_categories(show_hidden_);filter();
                feedback.play(audio::Cue::select);
            }
            else feedback.play(audio::Cue::error);
        }
        else {query_.clear();filter();}
        return;
    }
    if(input.nav==Direction::up&&focus_<6){focus_=-1;return;}
    const int move=input.nav==Direction::left?-1:input.nav==Direction::right?1:input.nav==Direction::up?-6:input.nav==Direction::down?6:0;
    focus_=std::clamp(focus_+move,0,std::max(0,int(items_.size())-1));
    if(input.is_pressed(Action::confirm)&&!items_.empty())
    {
        if(shared_.model.choose_cinema_category(items_[focus_])){route_=items_[focus_].kind;feedback.play(audio::Cue::select);}
        else feedback.play(audio::Cue::error);
    }
}
void CategoriesScreen::draw(ui::Canvas &canvas) const
{
    auto &draw=canvas.list;const auto &fonts=canvas.fonts;const auto &theme=shared_.theme;
    ui::text(draw,fonts.semibold,tr("À chaque envie, son genre."),kMargin,214,47,theme.text);
    ui::text(draw,fonts.regular,tr("Épinglez vos catégories favorites ou masquez celles que vous n'utilisez pas."),kMargin,260,22,theme.text_muted);
    const char *tabs[]={tr("Tout"),tr("Films"),tr("Séries"),tr("TV en direct")};float x=kMargin;
    for(int i=0;i<4;++i)
    {
        const float w=fonts.semibold.measure(tabs[i],20)+40;
        const Rect box{x,301,w,46};draw.rounded_rect(box,23,i==type_?tone::accent:tone::panel);
        if(focus_<0&&i==tab_focus_)draw.bordered_rect(box.inset(-4),26,kClear,2,kWhite);
        ui::text(draw,fonts.semibold,tabs[i],x+20,332,20,i==type_?tone::ink:theme.text);x+=w+14;
    }
    const auto hidden_n = shared_.model.hidden_categories_count();
    if(show_hidden_ || hidden_n > 0)
    {
        const std::string hlabel = show_hidden_
            ? std::string(tr("Masquer les cachées"))
            : std::string(tr("Masquées")) + " (" + std::to_string(hidden_n) + ")";
        const float w=fonts.semibold.measure(hlabel,20)+40;
        const Rect box{x,301,w,46};
        draw.rounded_rect(box,23,show_hidden_?tone::accent:tone::panel);
        if(focus_<0&&tab_focus_==4)draw.bordered_rect(box.inset(-4),26,kClear,2,kWhite);
        ui::text(draw,fonts.semibold,hlabel,x+20,332,20,show_hidden_?tone::ink:theme.text);
    }
    const Rect search{1260,301,564,46};draw.rounded_rect(search,23,tone::panel);
    const std::string query=query_.empty()?tr("Triangle · Trouver un genre ou une catégorie"):query_;
    const auto &query_face=face_for(fonts,fonts.regular,query);
    ui::text(draw,query_face,query_face.font->fit(readable(query_face,query),20,520),1282,332,20,theme.text_muted);
    if(items_.empty())
    {
        const char *empty=shared_.model.search_loading()?tr("Chargement de vos catégories…"):!shared_.model.is_set_up(shared_.model.active_source())?tr("Ajoutez une source pour explorer votre catalogue."):tr("Aucune catégorie ne correspond à votre recherche.");
        ui::text(draw,fonts.regular,empty,kMargin,470,26,theme.text_muted);return;
    }
    const int first=std::max(0,focus_/6-1)*6;
    draw.push_clip({kMargin,385,1728,545});
    for(int i=first;i<int(items_.size())&&i<first+18;++i)
    {
        const auto &item=items_[i];const int slot=i-first;
        const Rect box{kMargin+(slot%6)*292.f,401+(slot/6)*180.f,268,154};
        const bool pinned=!item.genre&&shared_.model.category_pinned(item.name);
        const bool hidden=!item.genre&&shared_.model.category_hidden(item.name);
        const auto colors=art_colors(item.name);
        draw.gradient_rect_h(box,12,gfx::mix(colors.bottom,tone::panel,hidden?.75f:.2f),tone::panel);
        if(pinned)draw.bordered_rect(box,12,kClear,1.5f,tone::accent.with_alpha(.75f));
        if(i==focus_)draw.bordered_rect(box.inset(-4),15,kClear,3,tone::accent);
        const auto &face=face_for(fonts,fonts.semibold,item.name);
        ui::paragraph(draw,face,readable(face,item.name),box.x+20,box.y+52,24,box.w-40,30,hidden?theme.text_muted:theme.text,2);
        std::string meta=std::string(item.kind==0?tr("Films"):item.kind==1?tr("Séries"):"TV")+" · "+group_digits(item.count);
        if(pinned)meta+=" · "+std::string(tr("Épinglée"));
        else if(hidden)meta+=" · "+std::string(tr("Masquée"));
        ui::text(draw,fonts.regular,meta,box.x+20,box.y+128,17,pinned?tone::accent:theme.text_muted);
    }
    draw.pop_clip();
    const ui::Hint hints[]={{ui::Button::cross,tr("Ouvrir")},{ui::Button::touchpad,tr("Épingler")},{ui::Button::square,tr("Masquer / Réafficher")},{ui::Button::triangle,tr("Rechercher")}};
    ui::HintLayout layout;layout.size=26.f;layout.text_size=19.f;layout.item_gap=28.f;layout.cy=966.f;
    draw_hint_row(draw,fonts,hints,4,kMargin,1728.f,layout);
}
}
