#include "chrome.hpp"
#include <algorithm>
#include <cmath>

namespace br {
namespace {
// Python's read_uva reports (u, v, w, h); Skin::get already converts to (u0, v0, u1, v1).
constexpr Rgba gold{.98f,.86f,.52f,1}, ink{.06f,.05f,.04f,1};
}

void Chrome::load(Skin& k) {
    for (int i=0;i<12;++i) backdrop[size_t(i)]=k.get("Dragon_Piece_"+std::to_string(i+1));
    logoLeft=k.get("BR_Logo_01"); logoRight=k.get("BR_Logo_02");
    dialogLeft=k.get("Dialog_Box_Left"); dialogRight=k.get("Dialog_Box_Right");
    button=k.get("Button"); pressed=k.get("Button_Pressed");
    checkBox=k.get("Check_Box"); checkMark=k.get("Check_Mark");
    arrowNext=k.get("Arrow_Next"); arrowPrev=k.get("Arrow_Previous"); star=k.get("Winner_Star");
    corner={k.get("Corner_Top_Left"),k.get("Corner_Top_Right"),k.get("Corner_Bottom_Left"),k.get("Corner_Bottom_Right")};
}

void Chrome::background(Canvas& cv,float w,float h,float time) const {
    cv.rect(0,0,w,h,{.035f,.03f,.03f,1});
    bool mosaic=std::all_of(backdrop.begin(),backdrop.end(),[](const Sprite& s){ return bool(s); });
    if (mosaic) {
        // 2048 x 1536 painting scaled to cover the screen, drifting very slowly.
        float s=std::max(w/2048.f,h/1536.f)*1.06f, tw=512*s;
        float ox=(w-2048*s)*.5f+std::sin(time*.05f)*w*.012f, oy=(h-1536*s)*.5f;
        for (int i=0;i<12;++i) {
            const auto& t=backdrop[size_t(i)];
            cv.image(t.tex,ox+float(i%4)*tw,oy+float(i/4)*tw,tw+1,tw+1,t.uv,{1,.93f,.86f,1});
        }
    }
    // Warm ember glow from below and a dark vignette at the edges.
    constexpr int strips=64;
    for (int i=0;i<strips;++i) {
        float f=float(i)/strips;
        cv.rect(0,h*(.6f+.4f*f),w,h*.4f/strips+1,{.42f,.11f,.04f,.2f*f*f});
    }
    cv.rect(0,0,w*.06f,h,{0,0,0,.35f}); cv.rect(w*.94f,0,w*.06f,h,{0,0,0,.35f});
    cv.rect(0,0,w,h*.05f,{0,0,0,.3f});
}

void Chrome::logo(Canvas& cv,float x,float y,float w,float h) const {
    if (!logoLeft || !logoRight) {
        float fs=h*.42f, tw=cv.measure("BATTLE REALMS",fs);
        cv.text(x+(w-tw)/2+2,y+(h-fs)/2+2,"BATTLE REALMS",fs,{0,0,0,.8f});
        cv.text(x+(w-tw)/2,y+(h-fs)/2,"BATTLE REALMS",fs,gold);
        return;
    }
    float aw=logoLeft.w+logoRight.w, ah=std::max(logoLeft.h,logoRight.h);
    float s=std::min(w/aw,h/ah), lw=aw*s, lh=ah*s, lx=x+(w-lw)/2, ly=y+(h-lh)/2;
    cv.image(logoLeft.tex,lx,ly,logoLeft.w*s,logoLeft.h*s,logoLeft.uv);
    cv.image(logoRight.tex,lx+logoLeft.w*s,ly,logoRight.w*s,logoRight.h*s,logoRight.uv);
}

void Chrome::panel(Canvas& cv,float x,float y,float w,float h,float density,float alpha) const {
    if (dialogLeft && dialogRight) {
        cv.image(dialogLeft.tex,x,y,w*.5f+1,h,dialogLeft.uv,{1,1,1,alpha});
        cv.image(dialogRight.tex,x+w*.5f,y,w*.5f,h,dialogRight.uv,{1,1,1,alpha});
        cv.rect(x,y,w,h,{0,0,0,.28f*alpha});   // keeps body text legible over the paper grain
    } else cv.rect(x,y,w,h,{.09f,.07f,.06f,.9f*alpha});
    cv.frame(x,y,w,h,std::max(1.5f,1.6f*density),{.8f,.62f,.3f,.9f*alpha});
    float c=std::min(w,h)*.14f;
    if (corner[0]) {
        cv.image(corner[0].tex,x-c*.18f,y-c*.18f,c,c,corner[0].uv,{1,1,1,alpha});
        cv.image(corner[1].tex,x+w-c*.82f,y-c*.18f,c,c,corner[1].uv,{1,1,1,alpha});
        cv.image(corner[2].tex,x-c*.18f,y+h-c*.82f,c,c,corner[2].uv,{1,1,1,alpha});
        cv.image(corner[3].tex,x+w-c*.82f,y+h-c*.82f,c,c,corner[3].uv,{1,1,1,alpha});
    }
}

void Chrome::plate(Canvas& cv,float x,float y,float w,float h,const std::string& label,float font,bool down,bool enabled,bool selected) const {
    const Sprite& s=down ? (pressed ? pressed : button) : button;
    Rgba tint=enabled ? (selected ? Rgba{1,.86f,.55f,1} : Rgba{1,1,1,1}) : Rgba{.5f,.5f,.5f,.8f};
    if (s) cv.image(s.tex,x,y,w,h,s.uv,tint);
    else { cv.rect(x,y,w,h,{.1f,.08f,.06f,.92f}); cv.frame(x,y,w,h,2,{.86f,.7f,.38f,.9f}); }
    float fs=std::min(font,h*.42f);
    while (fs>font*.5f && cv.measure(label,fs)>w*.8f) fs*=.92f;
    float tw=cv.measure(label,fs), ty=y+(h-fs*1.2f)*.5f+(down ? h*.03f : 0);
    cv.text(x+(w-tw)/2+1.5f,ty+1.5f,label,fs,{ink.r,ink.g,ink.b,.85f});
    cv.text(x+(w-tw)/2,ty,label,fs,enabled ? gold : Rgba{.7f,.66f,.58f,1});
}

void Chrome::check(Canvas& cv,float x,float y,float s,bool on) const {
    if (checkBox) cv.image(checkBox.tex,x,y,s,s,checkBox.uv); else cv.frame(x,y,s,s,2,gold);
    if (on) {
        if (checkMark) cv.image(checkMark.tex,x,y,s,s,checkMark.uv);
        else cv.rect(x+s*.25f,y+s*.25f,s*.5f,s*.5f,gold);
    }
}

void Chrome::arrow(Canvas& cv,float x,float y,float s,bool next) const {
    const Sprite& a=next ? arrowNext : arrowPrev;
    if (a) {
        float aw=s, ah=s*a.h/std::max(1.f,a.w);
        cv.image(a.tex,x,y+(s-ah)/2,aw,ah,a.uv);
    } else {
        float m=s*.5f;
        cv.text(x+s*.3f,y+s*.1f,next ? ">" : "<",m*1.4f,gold);
    }
}
}
