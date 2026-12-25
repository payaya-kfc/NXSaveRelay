#pragma once
// The Borealis frontend renders the existing Manager state; it never accesses
// save contents, Drive credentials or the worker's transfer implementation.
#include <borealis.hpp>
#include <cstddef>
#include <map>
#include <memory>
#include <vector>
#include "list_navigation.hpp"
#include "utf8.hpp"

namespace nxui {
using Color = NVGcolor;
using std::string;
struct Palette {
    Color bg, panel, selected, border, text, muted, accent, disabled, warn, shade, drawer, focusBorder;
    Palette() {
        auto theme=brls::Application::getTheme();
        bool dark=brls::Application::getThemeVariant()==brls::ThemeVariant::DARK;
        // Own palette inspired by Sphaira's navy/teal card grid.
        bg=dark?nvgRGB(16,30,39):nvgRGB(235,243,247);
        panel=dark?nvgRGB(19,39,51):nvgRGB(250,253,255);
        selected=dark?nvgRGB(20,49,65):nvgRGB(221,242,248);
        border=dark?nvgRGB(48,83,100):nvgRGB(180,205,215);
        text=theme["brls/text"];muted=dark?nvgRGB(172,192,205):nvgRGB(85,110,126);
        accent=dark?nvgRGB(82,243,211):nvgRGB(7,116,138);
        disabled=dark?nvgRGB(114,132,141):nvgRGB(143,160,169);
        focusBorder=dark?nvgRGB(99,219,230):nvgRGB(26,151,174);
        warn=dark?nvgRGB(255,195,107):nvgRGB(144,82,7);
        drawer=dark?nvgRGBA(8,22,29,248):nvgRGBA(250,253,255,248);
        shade=theme["brls/backdrop"];
    }
};
// Fixed Horizon-style 1280x720 design grid, scaled by Borealis on dock/handheld.
// Layout elements are native Borealis Boxes, Labels, Images and Buttons.
inline void place(brls::View* v,brls::Box* root,float x,float y,float w,float h) {
    v->setPositionType(brls::PositionType::ABSOLUTE);
    v->setPositionLeft(x);v->setPositionTop(y);v->setWidth(w);v->setHeight(h);
    v->setFocusable(false);root->addView(v);
}
inline brls::Box* box(brls::Box* root,float x,float y,float w,float h,Color color,float radius=0) {
    auto* b=new brls::Box(); b->setBackgroundColor(color);b->setCornerRadius(radius);
    place(b,root,x,y,w,h);return b;
}
inline brls::Label* label(brls::Box* root,float x,float y,float w,float h,const string& text,float size,Color color,bool center=false,bool wrap=false) {
    auto* l=new brls::Label();l->setText(text);l->setFontSize(size);l->setTextColor(color);
    l->setHorizontalAlign(center?brls::HorizontalAlign::CENTER:brls::HorizontalAlign::LEFT);
    l->setVerticalAlign(brls::VerticalAlign::CENTER);l->setSingleLine(!wrap);l->setAutoAnimate(false);
    place(l,root,x,y,w,h);return l;
}
// Yoga may skip Label measurement when both axes are fixed. Measure the
// actual NanoVG system font here, and clip even if a fallback glyph is wider.
inline void gameTitle(brls::Box* root,float x,float y,float w,float h,const string& text,float size,Color color,bool twoLines=false){
    auto* vg=brls::Application::getNVGContext();
    nvgSave(vg);nvgFontFaceId(vg,brls::Application::getDefaultFont());nvgFontSize(vg,size);
    nvgTextAlign(vg,NVG_ALIGN_LEFT|NVG_ALIGN_TOP);
    auto measure=[&](const string& value){
        float bounds[4]{};float advance=nvgTextBounds(vg,0,0,value.c_str(),nullptr,bounds);
        return std::max(advance,bounds[2]-std::min(0.f,bounds[0]));
    };
    const float usable=w-5;
    auto drawLine=[&](const string& value,float top,float height){
        label(root,x,top,w,height,nxtext::fitText(value,usable,measure),size,color)->setClipsToBounds(true);
    };
    if(twoLines&&measure(text)>usable){
        NVGtextRow rows[2]{};int count=nvgTextBreakLines(vg,text.c_str(),nullptr,usable,rows,2);
        if(count==2&&rows[0].start&&rows[0].end&&rows[1].start){
            drawLine(string(rows[0].start,rows[0].end),y,h/2);
            drawLine(string(rows[1].start),y+h/2,h/2);
        }else drawLine(text,y,h);
    }else drawLine(text,y,h);
    nvgRestore(vg);
}
inline void line(brls::Box* root,float x,float y,float w,Color c){box(root,x,y,w,1,c);}
inline void focus(brls::Box* root,float x,float y,float w,float h,const Palette& p){
    auto* b=box(root,x,y,w,h,p.selected,2);b->setBorderColor(p.focusBorder);b->setBorderThickness(4);
}
inline void hint(brls::Box* root,float x,float y,const string& key,const string& text,float width,const Palette& p){
    bool round=key=="A"||key=="B"||key=="X"||key=="Y"||key=="+";
    float kw=key.size()>2?44:25;
    box(root,x,y+7,kw,25,p.text,round?12.5f:4.0f);
    label(root,x,y+7,kw,25,key,15,p.bg,true);
    label(root,x+kw+8,y,width-kw-8,40,text,20,p.text);
}
inline void setting(brls::Box* root,float y,const string& title,const string& description,const string& value,const Palette& p,bool active,bool selected){
    if(selected)focus(root,70,y,1140,76,p);
    else line(root,70,y,1140,p.border);
    label(root,90,y+5,700,34,title,23,selected?p.accent:p.text);
    label(root,90,y+39,700,26,description,17,p.muted);
    label(root,840,y+10,350,56,value,22,active?p.accent:p.disabled,true);
}
inline void option(brls::Box* root,float x,float y,float w,const string& title,const string& value,const Palette& p,bool active,bool selected){
    if(selected)focus(root,x,y,w,60,p);
    else line(root,x,y,w,p.border);
    label(root,x+14,y+3,w-100,54,title,22,active?(selected?p.accent:p.text):p.disabled);
    label(root,x+w-85,y+3,70,54,value,18,active?p.accent:p.disabled,true);
}
inline void modal(brls::Box* root,const Palette& p,const string& title,const string& body,const string& extra,const string& hint){
    box(root,0,0,1280,720,p.shade);
    box(root,0,270,1280,450,p.panel);
    label(root,70,291,1140,55,title,32,p.text);
    line(root,30,354,1220,p.border);
    label(root,75,371,1130,74,body,24,p.text,false,true);
    label(root,75,457,1130,100,extra,21,p.muted,false,true);
    line(root,30,646,1220,p.border);
    label(root,75,654,1130,54,hint,23,p.accent,true);
}
#ifdef __SWITCH__
struct ArtEntry { int texture; uint64_t stamp; };
inline std::map<uint64_t,ArtEntry> artCache;
inline uint64_t artFrame=0;
inline int artwork(uint64_t title) {
    auto it=artCache.find(title);
    if(it!=artCache.end()){it->second.stamp=artFrame;return it->second.texture;}
    // Up to 9 visible cards + one repeating drawer image; evict least recent
    // nonvisible artwork only. Previous frame's GPU commands finish first.
    if(artCache.size()>=16){
        auto victim=artCache.end();
        for(auto i=artCache.begin();i!=artCache.end();++i)
            if(i->second.stamp!=artFrame&&(victim==artCache.end()||i->second.stamp<victim->second.stamp))victim=i;
        if(victim==artCache.end())return 0;
        if(victim->second.texture){
            brls::Application::getPlatform()->getVideoContext()->waitIdle();
            nvgDeleteImage(brls::Application::getNVGContext(),victim->second.texture);
        }
        artCache.erase(victim);
    }
    int tex=0;
    if(title&&R_SUCCEEDED(nsInitialize())){
        std::unique_ptr<NsApplicationControlData> cd(new NsApplicationControlData{});
        u64 actual=0;
        auto rc=nsGetApplicationControlData(NsApplicationControlSource_Storage,title,cd.get(),sizeof(*cd),&actual);
        if(R_SUCCEEDED(rc)&&actual>sizeof(NacpStruct)&&actual<=sizeof(*cd)){
            auto* data=reinterpret_cast<unsigned char*>(cd.get())+sizeof(NacpStruct);
            auto bytes=actual-sizeof(NacpStruct);
            if(bytes>=3&&data[0]==0xff&&data[1]==0xd8)
                tex=nvgCreateImageMem(brls::Application::getNVGContext(),0,data,static_cast<int>(bytes));
        }
        nsExit();
    }
    artCache.emplace(title,ArtEntry{tex,artFrame});return tex;
}
inline void cover(brls::Box* root,float x,float y,float sz,uint64_t title,const Palette& p){
    auto t=artwork(title);
    box(root,x,y,sz,sz,p.selected,5);
    if(!t){label(root,x,y,sz,sz,"SAVE",sz>80?23:14,p.muted,true);return;}
    auto* image=new brls::Image();image->setFreeTexture(false);image->innerSetImage(t);
    image->setCornerRadius(5);place(image,root,x,y,sz,sz);
}
#endif
}
