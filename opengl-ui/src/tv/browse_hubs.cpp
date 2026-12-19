// ApazPlayer - Native catalogue and source pages matching the desktop application.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "tv/browse_hubs.hpp"
#include "tv/draw.hpp"
#include "tv/i18n.hpp"
#include "iptv_ime.h"
#include <algorithm>
namespace ptv
{
namespace
{
void text(gfx::DrawList &draw,const ui::Fonts &fonts,const std::string &value,float x,float y,float size,float width,Color color,bool bold=false)
{
    const auto &face=face_for(fonts,bold?fonts.semibold:fonts.regular,value);
    ui::text(draw,face,face.font->fit(readable(face,value),size,width),x,y,size,color);
}
}
LiveHub::~LiveHub(){if(prompt_)iptv_ime_cancel();}
void LiveHub::enter()
{
    auto &model=shared_.model;model.set_group(Group::all);update();
    if(focus_==-2&&!model.view.focused_channel.empty())
        for(unsigned i=0;i<rows_.size();++i)if(model.channel(rows_[i]).id==model.view.focused_channel){focus_=int(i);break;}
}
void LiveHub::update()
{
    auto &model=shared_.model;if(revision_==model.revision())return;
    const auto previous=selected_id();revision_=model.revision();rows_.clear();
    for(unsigned i=0;i<model.visible_count();++i)
    {
        const auto at=model.visible(i);const auto item=model.channel(at);
        if(item.media_kind==iptv::MediaKind::live && (filter_==0||model.is_favorite(item)))rows_.push_back(at);
    }
    if(sort_==1)std::stable_sort(rows_.begin(),rows_.end(),[&](auto a,auto b){return sort_key(model.channel(a))<sort_key(model.channel(b));});
    if(sort_==2)std::stable_sort(rows_.begin(),rows_.end(),[&](auto a,auto b){return model.is_favorite(model.channel(a))>model.is_favorite(model.channel(b));});
    if(!previous.empty())for(unsigned i=0;i<rows_.size();++i)if(model.channel(rows_[i]).id==previous){focus_=int(i);break;}
    focus_=std::clamp(focus_,-2,std::max(-2,int(rows_.size())-1));
}
std::string LiveHub::selected_id()const{return focus_>=0&&focus_<int(rows_.size())?std::string(shared_.model.channel(rows_[focus_]).id):std::string();}
void LiveHub::searched(const char *value,void *self)
{
    auto &hub=*static_cast<LiveHub *>(self);hub.prompt_=false;
    if(value){hub.shared_.model.set_query(value);hub.focus_=-1;hub.update();}
}
void LiveHub::handle(const InputFrame &input,ui::Feedback &feedback)
{
    update();auto &model=shared_.model;
    if(input.is_pressed(Action::north))
    {if(!iptv_ime_busy()){prompt_=true;iptv_ime_request_prompt(model.query().c_str(),tr("Rechercher une chaîne"),tr("Nom de la chaîne"),IPTV_IME_BUFFER_CHARACTERS,&LiveHub::searched,this);}return;}
    if(category_open_)
    {
        const auto cats=model.provider_categories();const int count=int(cats.size())+1;
        if(input.nav==Direction::up)category_focus_=std::max(0,category_focus_-1);
        if(input.nav==Direction::down)category_focus_=std::min(count-1,category_focus_+1);
        if(input.is_pressed(Action::confirm))
        {model.set_provider_category(category_focus_==0?"":cats[category_focus_-1].value);category_open_=false;focus_=-1;update();}
        return;
    }
    if(focus_==-2)
    {
        if(input.nav==Direction::left||input.nav==Direction::right){filter_=1-filter_;revision_=~0u;update();}
        if(input.nav==Direction::down||input.is_pressed(Action::confirm))focus_=-1;
        return;
    }
    if(focus_==-1)
    {
        if(input.nav==Direction::up){focus_=-2;return;}
        if(input.nav==Direction::down&&!rows_.empty()){focus_=0;return;}
        if(input.nav==Direction::left)tool_=std::max(0,tool_-1);
        if(input.nav==Direction::right)tool_=std::min(2,tool_+1);
        if(input.is_pressed(Action::confirm))
        {
            if(!model.is_set_up(model.active_source())){source_requested_=true;return;}
            if(tool_==0){if(!iptv_ime_busy()){prompt_=true;iptv_ime_request_prompt(model.query().c_str(),tr("Rechercher une chaîne"),tr("Nom de la chaîne"),IPTV_IME_BUFFER_CHARACTERS,&LiveHub::searched,this);}}
            else if(tool_==1){category_open_=true;category_focus_=0;}
            else{sort_=(sort_+1)%3;revision_=~0u;update();}
        }
        return;
    }
    if(input.nav==Direction::up&&focus_<2){focus_=-1;return;}
    const int move=input.nav==Direction::left?-1:input.nav==Direction::right?1:input.nav==Direction::up?-2:input.nav==Direction::down?2:0;
    focus_=std::clamp(focus_+move,0,std::max(0,int(rows_.size())-1));if(rows_.empty())return;
    model.view.focused_channel=selected_id();
    if(input.is_pressed(Action::confirm))
    {
        if(selecting_)selection_=selected_id();
        else if(!model.play(rows_[focus_]))feedback.play(audio::Cue::error);
    }
    if(input.is_pressed(Action::west)){model.toggle_favorite(rows_[focus_]);update();}
    if(input.is_pressed(Action::touch))guide_requested_=true;
}
std::vector<std::string> LiveHub::image_urls()const
{
    std::vector<std::string> result;const int first=std::max(0,focus_/2-2)*2;
    for(int i=first;i<int(rows_.size())&&i<first+10;++i)
    {const auto image=shared_.model.channel(rows_[i]).tvg_logo;if(!image.empty())result.emplace_back(image);}
    return result;
}
void LiveHub::draw(ui::Canvas &canvas)const
{
    auto &draw=canvas.list;const auto &fonts=canvas.fonts;const auto &theme=shared_.theme;const auto &model=shared_.model;
    ui::text(draw,fonts.semibold,tr("Vos chaînes"),kMargin,212,47,theme.text);
    const auto *source=model.saved_source(model.selected_source_id());
    text(draw,fonts,source&&model.is_set_up(model.active_source())?source->name+" · "+group_digits(model.channel_count())+tr(" chaînes"):tr("Votre télévision, à votre rythme."),kMargin,258,22,1600,theme.text_muted);
    const char *filters[]={tr("Toutes les chaînes"),tr("★  Mes favoris")};float x=kMargin;
    for(int i=0;i<2;++i)
    {
        const float width=fonts.semibold.measure(filters[i],22)+42;const Rect box{x,291,width,47};
        draw.rounded_rect(box,24,i==filter_?tone::accent:tone::panel);
        if(focus_==-2&&i==filter_)draw.bordered_rect(box.inset(-4),27,kClear,2,kWhite);
        ui::text(draw,fonts.semibold,filters[i],x+21,322,22,i==filter_?tone::ink:theme.text);x+=width+14;
    }
    const Rect tools[]={{96,366,762,62},{880,366,524,62},{1426,366,398,62}};
    const std::string labels[]={model.query().empty()?tr("Rechercher une chaîne…"):model.query(),model.provider_category().empty()?tr("Toutes les catégories"):model.provider_category(),sort_==0?tr("Ordre du fournisseur"):sort_==1?tr("Nom A–Z"):tr("Favoris d’abord")};
    for(int i=0;i<3;++i)
    {draw.bordered_rect(tools[i],9,tone::panel,focus_==-1&&tool_==i?2:1,focus_==-1&&tool_==i?tone::accent:theme.outline);text(draw,fonts,labels[i],tools[i].x+20,407,22,tools[i].w-40,theme.text_muted);}
    ui::text(draw,fonts.regular,group_digits(rows_.size())+" "+tr(rows_.size()==1?"résultat":"résultats"),kMargin,470,20,theme.text_muted);
    const int first=std::max(0,focus_/2-2)*2;
    draw.push_clip({kMargin,488,1728,493});
    for(int i=first;i<int(rows_.size())&&i<first+10;++i)
    {
        const auto channel=model.channel(rows_[i]);const int slot=i-first;const Rect box{kMargin+(slot%2)*876.f,493+(slot/2)*98.f,852,84};
        draw.bordered_rect(box,12,focus_==i?tone::panel_lit:tone::panel,focus_==i?2:1,focus_==i?tone::accent:theme.outline);
        const Rect logo{box.x+16,box.y+15,54,54};draw.rounded_rect(logo,9,art_colors(channel.id).bottom);
        const auto image=shared_.images.find(channel.tvg_logo);
        if(image.id){const float scale=std::min(50.f/image.width,50.f/image.height);draw.image(image.id,{logo.cx()-image.width*scale/2,logo.cy()-image.height*scale/2,image.width*scale,image.height*scale},{0,0,1,1},kWhite);}
        else text(draw,fonts,monogram(channel),logo.x+12,logo.y+36,24,40,theme.text,true);
        text(draw,fonts,std::string(channel.name),box.x+88,box.y+34,22,650,theme.text,true);
        text(draw,fonts,std::string(channel.group_title),box.x+88,box.y+65,17,650,theme.text_muted);
        ui::text(draw,fonts.semibold,model.is_favorite(channel)?"★":"☆",box.x+806,box.y+53,29,model.is_favorite(channel)?Color::rgb(0xffd276):theme.text_muted);
    }
    draw.pop_clip();
    if(rows_.empty())
    {
        ui::text(draw,fonts.semibold,filter_?tr("Vos favoris vous attendent ici."):tr("Retrouvez vos chaînes en un instant."),kMargin,585,35,theme.text);
        ui::text(draw,fonts.regular,filter_?tr("Sélectionnez une chaîne, puis appuyez sur Carré pour l’ajouter à vos favoris."):source?tr("Aucune chaîne ne correspond à cette recherche."):tr("Ajoutez une source dans Sources pour commencer."),kMargin,641,23,theme.text_muted);
    }
    if(category_open_)
    {
        draw.rounded_rect({0,140,1920,840},0,tone::night.with_alpha(.94f));
        draw.rounded_rect({390,190,1140,720},18,tone::panel);
        ui::text(draw,fonts.semibold,tr("Choisir une catégorie TV"),430,252,36,theme.text);
        const auto cats=model.provider_categories();const int first_category=std::max(0,category_focus_-8);
        for(int row=first_category;row<int(cats.size())+1&&row<first_category+10;++row)
        {
            const Rect box{420,285+(row-first_category)*59.f,1080,52};
            if(row==category_focus_)draw.rounded_rect(box,8,tone::accent.with_alpha(.18f));
            text(draw,fonts,row==0?tr("Toutes les catégories"):cats[row-1].value,box.x+18,box.y+34,23,1040,row==category_focus_?tone::accent:theme.text);
        }
    }
}
void SourcesHub::handle(const InputFrame &input,ui::Feedback &feedback)
{
    auto &model=shared_.model;std::vector<SavedSource> sources;for(const auto &source:model.saved_sources())if(source.kind>=1&&source.kind<=5&&!source.url.empty())sources.push_back(source);
    const int max_focus=int(sources.size())+2;
    focus_=std::clamp(focus_,0,max_focus);
    if(confirm_remove_)
    {
        if(input.is_pressed(Action::confirm)&&focus_<int(sources.size())){model.remove_source(sources[focus_].id);confirm_remove_=actions_=false;focus_=0;}
        return;
    }
    if(actions_)
    {
        if(input.nav==Direction::up)action_=std::max(0,action_-1);
        if(input.nav==Direction::down)action_=std::min(3,action_+1);
        if(input.is_pressed(Action::confirm)&&focus_<int(sources.size()))
        {
            const auto id=sources[focus_].id;actions_=false;
            if(action_==0)model.use_saved_source(id);
            if(action_==1)model.edit_saved_source(id);
            if(action_==2){model.use_saved_source(id);model.refresh();}
            if(action_==3)confirm_remove_=true;
        }
        return;
    }
    const int move=input.nav==Direction::left?-1:input.nav==Direction::right?1:input.nav==Direction::up?-2:input.nav==Direction::down?2:0;
    focus_=std::clamp(focus_+move,0,max_focus);
    if(input.is_pressed(Action::confirm))
    {
        if(focus_<int(sources.size())){model.use_saved_source(sources[focus_].id);feedback.play(audio::Cue::select);}
        else if(focus_==int(sources.size()))model.add_source(iptv::SourceKind::Custom);
        else if(focus_==int(sources.size())+1)model.add_source(iptv::SourceKind::Xtream);
        else {open_license_=true;feedback.play(audio::Cue::select);}
    }
    if(input.is_pressed(Action::west)&&focus_<int(sources.size())){actions_=true;action_=0;}
}
void SourcesHub::draw(ui::Canvas &canvas)const
{
    auto &draw=canvas.list;const auto &fonts=canvas.fonts;const auto &theme=shared_.theme;const auto &model=shared_.model;
    ui::text(draw,fonts.semibold,tr("Vos sources"),kMargin,212,47,theme.text);
    ui::text(draw,fonts.regular,tr("Vos playlists et comptes IPTV, réunis dans votre espace."),kMargin,260,22,theme.text_muted);
    std::vector<SavedSource> sources;for(const auto &source:model.saved_sources())if(source.kind>=1&&source.kind<=5&&!source.url.empty())sources.push_back(source);const int first=std::max(0,focus_/2-1)*2;
    for(int i=first;i<int(sources.size())+3&&i<first+6;++i)
    {
        const int slot=i-first;const Rect box{kMargin+(slot%2)*876.f,323+(slot/2)*211.f,852,185};const bool selected=i==focus_;
        draw.bordered_rect(box,15,tone::panel,selected?2:1,selected?tone::accent:theme.outline);
        const bool existing=i<int(sources.size());
        const bool is_m3u=i==int(sources.size());
        const bool is_xtream=i==int(sources.size())+1;
        const std::string title=existing?sources[i].name:is_m3u?tr("Ajouter une playlist M3U"):is_xtream?tr("Ajouter un compte Xtream"):tr("QR Code · Smartphone / Licence");
        const std::string kicker=existing?(sources[i].kind==1?"M3U":"XTREAM"):(is_m3u||is_xtream)?tr("+ AJOUTER"):tr("PORTAIL WEB");
        text(draw,fonts,kicker,box.x+28,box.y+40,17,780,tone::accent,true);
        text(draw,fonts,title,box.x+28,box.y+88,30,780,theme.text,true);
        const std::string detail=existing?(sources[i].id==model.selected_source_id()?tr("✓  Source active · Carré pour gérer"):tr("Croix pour activer · Carré pour gérer")):is_m3u?tr("Utilisez l’adresse de votre playlist personnelle."):is_xtream?tr("Adresse du serveur, utilisateur et mot de passe."):tr("Scannez le QR code pour envoyer vos playlists depuis votre téléphone.");
        text(draw,fonts,detail,box.x+28,box.y+142,21,780,theme.text_muted);
    }
    if(actions_||confirm_remove_)
    {
        draw.rounded_rect({0,140,1920,840},0,tone::night.with_alpha(.94f));draw.rounded_rect({500,270,920,500},18,tone::panel);
        ui::text(draw,fonts.semibold,confirm_remove_?tr("Supprimer cette source ?"):tr("Gérer votre source"),540,332,35,theme.text);
        const char *actions[]={tr("Activer cette source"),tr("Modifier les informations"),tr("Actualiser le catalogue"),tr("Supprimer la source")};
        if(confirm_remove_){ui::text(draw,fonts.regular,tr("Croix · Confirmer     Rond · Annuler"),540,461,25,theme.text_muted);return;}
        for(int i=0;i<4;++i){const Rect box{532,366+i*86.f,856,72};if(action_==i)draw.rounded_rect(box,10,tone::accent.with_alpha(.18f));ui::text(draw,fonts.semibold,actions[i],555,box.y+47,26,action_==i?tone::accent:theme.text);}
    }
}
}
