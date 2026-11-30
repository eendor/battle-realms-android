#include "chrome.hpp"
#include <algorithm>
#include <cmath>

namespace br {
namespace {
constexpr Rgba gold{.98f,.86f,.52f,1}, ink{.06f,.05f,.04f,1};
}

void Chrome::load(Skin& k) {
    for (int i=0;i<12;++i) backdrop[size_t(i)]=k.get("Dragon_Piece_"+std::to_string(i+1));
    logoLeft=k.get("BR_Logo_01"); logoRight=k.get("BR_Logo_02");
    dialogLeft=k.get("Dialog_Box_Left"); dialogRight=k.get("Dialog_Box_Right");
    button=k.get("Button"); pressed=k.get("Button_Pressed");
    checkBox=k.get("Check_Box"); checkMark=k.get("Check_Mark");
    arrowNext=k.get("Arrow_Next"); arrowPrev=k.get("Arrow_Previous"); star=k.get("Winner_Star");
    horizLink=k.get("Horizontal_Link"); vertLink=k.get("Vertical_Link");
    loadBackL=k.get("Progress_Bar_Backing_Left"); loadBackR=k.get("Progress_Bar_Backing_Right");
    loadEmpty=k.get("Progress_Bar_Empty"); loadFull=k.get("Progress_Bar_Full"); loadNubb=k.get("Progress_Bar_Nubb");
    corner={k.get("Corner_Top_Left"),k.get("Corner_Top_Right"),k.get("Corner_Bottom_Left"),k.get("Corner_Bottom_Right")};
    // Clan-specific in-game menu styling (<Clan>_Menu.tga)
    clanBtn=k.clan("In_Game_Menu_Button");
    clanBtnDown=k.clan("In_Game_Menu_Button_Pressed");
    clanHLink=k.clan("In_Game_Menu_Horizontal_Link");
    clanVLink=k.clan("In_Game_Menu_Vertical_Link");
    clanCorner={k.clan("In_Game_Menu_Top_Left"),k.clan("In_Game_Menu_Top_Right"),
                k.clan("In_Game_Menu_Bottom_Left"),k.clan("In_Game_Menu_Bottom_Right")};
}
void Chrome::loadAmbient(Skin& k,EffectLibrary& effects) {
    // Original, independently composed ambience using generic atlas cells
    // supplied by the local installation; no assumed legacy menu choreography.
    ambientGlow=k.sequence("Flame_Glow");
    ambientSpark=k.sequence("spark02");
    if (const auto* s=effects.sprite("big flame.UVA")) ambientFlame=k.sequence(*s);
    animateMenu=true;
}
void Chrome::loadEmblem(Skin& k) {
    menuYin=k.plane("Main_menu_yin.lmd");
    menuYang=k.plane("Main_menu_yang.lmd");
    menuRing=k.plane("Main_menu_ring.lmd");
    menuCursor=k.sequence("Cursors/Cursor_Menu.UVA");
}
void Chrome::emblem(Canvas& cv,float cx,float cy,float radius) const {
    if (!menuYin || !menuYang || !menuRing || radius<=0) return;
    float scale=radius/std::max({menuYin.radius,menuYang.radius,menuRing.radius});
    auto render=[&](const PlaneMesh& mesh,float angle) {
        for (size_t i=0;i<mesh.indices.size();i+=3) {
            std::array<float,6> xy{},uv{};
            for (size_t j=0;j<3;++j) {
                const auto& v=mesh.vertices[mesh.indices[i+j]];
                auto p=rotateMenuPoint(v.p.x,-v.p.z,angle);
                xy[j*2]=cx+p[0]*scale; xy[j*2+1]=cy+p[1]*scale;
                uv[j*2]=v.uv.x; uv[j*2+1]=v.uv.y;
            }
            cv.imageTriangle(mesh.tex,xy,uv,{1,1,1,1});
        }
    };
    render(menuRing,0);
    render(menuYin,motion.emblemAngle);
    render(menuYang,motion.emblemAngle);
}
void Chrome::pointer(Canvas& cv,float x,float y,float size) const {
    auto s=menuCursor.sample(motion.time);
    if (!s || motion.pointerOpacity<=0) return;
    float scale=size/std::max(s.w,s.h);
    cv.image(s.tex,x,y,s.w*scale,s.h*scale,s.uv,{1,1,1,motion.pointerOpacity});
}

void Chrome::background(Canvas& cv,float w,float h,float time) const {
    cv.rect(0,0,w,h,{.035f,.03f,.03f,1});
    bool mosaic=std::all_of(backdrop.begin(),backdrop.end(),[](const Sprite& s){ return bool(s); });
    if (mosaic) {
        float s=std::max(w/2048.f,h/1536.f)*1.06f, tw=512*s;
        float ox=(w-2048*s)*.5f+std::sin(time*.05f)*w*.012f, oy=(h-1536*s)*.5f;
        for (int i=0;i<12;++i) {
            const auto& t=backdrop[size_t(i)];
            cv.image(t.tex,ox+float(i%4)*tw,oy+float(i/4)*tw,tw+1,tw+1,t.uv,{1,.93f,.86f,1});
        }
    }
    constexpr int strips=64;
    for (int i=0;i<strips;++i) {
        float f=float(i)/strips;
        cv.rect(0,h*(.6f+.4f*f),w,h*.4f/strips+1,{.42f,.11f,.04f,.2f*f*f});
    }
    if (animateMenu) {
        auto draw=[&](const SpriteSequence& seq,float x,float y,float size,float alpha,uint32_t phase=0) {
            const auto s=seq.sample(time,phase);
            if (!s) return;
            float h=size*s.h/std::max(1.f,s.w);
            cv.image(s.tex,x-size*.5f,y-h*.5f,size,h,s.uv,{1,.72f,.4f,alpha});
        };
        for (int side=0;side<2;++side) {
            float x=w*(side?.89f:.11f), flicker=.75f+.25f*std::sin(time*3.1f+side*2.f);
            draw(ambientGlow,x,h*.80f,h*.46f,.23f*flicker,uint32_t(side*2));
            draw(ambientFlame,x,h*.92f,h*.30f,.26f*flicker,uint32_t(side*7));
            for (int i=0;i<14;++i) {
                float phase=std::fmod(time*.12f+float(i)*.173f+side*.29f,1.f);
                float drift=std::sin(time*.7f+i*2.3f)*h*.042f;
                float alpha=std::sin(phase*3.14159265f)*.54f;
                draw(ambientSpark,x+drift+(float(i%5)-2.f)*h*.024f,
                     h*(.96f-phase*.64f),h*(.014f+.005f*(i%3)),alpha,uint32_t(i));
            }
        }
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

void Chrome::panel(Canvas& cv,float x,float y,float w,float h,float density,float alpha,bool clanStyle) const {
    if (clanStyle) {
        cv.rect(x,y,w,h,{.09f,.075f,.055f,.92f*alpha});
    } else if (dialogLeft && dialogRight) {
        cv.image(dialogLeft.tex,x,y,w*.5f+1,h,dialogLeft.uv,{1,1,1,alpha});
        cv.image(dialogRight.tex,x+w*.5f,y,w*.5f,h,dialogRight.uv,{1,1,1,alpha});
        cv.rect(x,y,w,h,{.07f,.055f,.04f,.22f*alpha});
    } else {
        cv.rect(x,y,w,h,{.09f,.07f,.06f,.92f*alpha});
    }
    const auto& cn=(clanStyle && clanCorner[0]) ? clanCorner : corner;
    const Sprite& hl=(clanStyle && clanHLink) ? clanHLink : horizLink;
    const Sprite& vl=(clanStyle && clanVLink) ? clanVLink : vertLink;
    float edge=std::min(std::max(3.f,3.2f*density),std::min(w,h)*.25f);
    if (hl && vl) {
        cv.image(hl.tex,x,y,w,edge,hl.uv,{1,1,1,alpha});
        cv.image(hl.tex,x,y+h-edge,w,edge,hl.uv,{1,1,1,alpha});
        cv.image(vl.tex,x,y,edge,h,vl.uv,{1,1,1,alpha});
        cv.image(vl.tex,x+w-edge,y,edge,h,vl.uv,{1,1,1,alpha});
    } else {
        cv.frame(x,y,w,h,std::max(1.5f,1.6f*density),{.8f,.62f,.3f,.9f*alpha});
    }
    // Decorations stay inside the border footprint, leaving the content padding clear.
    float c=std::min(edge*1.75f,std::min(w,h)*.5f);
    if (cn[0]) {
        cv.image(cn[0].tex,x,y,c,c,cn[0].uv,{1,1,1,alpha});
        cv.image(cn[1].tex,x+w-c,y,c,c,cn[1].uv,{1,1,1,alpha});
        cv.image(cn[2].tex,x,y+h-c,c,c,cn[2].uv,{1,1,1,alpha});
        cv.image(cn[3].tex,x+w-c,y+h-c,c,c,cn[3].uv,{1,1,1,alpha});
    }
}

void Chrome::plate(Canvas& cv,float x,float y,float w,float h,const std::string& label,float font,bool down,bool enabled,bool selected,bool clanStyle) const {
    const Sprite& baseBtn=(clanStyle && clanBtn) ? clanBtn : button;
    const Sprite& downBtn=(clanStyle && clanBtnDown) ? clanBtnDown : (pressed ? pressed : baseBtn);
    const Sprite& s=down ? (downBtn ? downBtn : baseBtn) : baseBtn;
    Rgba tint=enabled ? (selected ? Rgba{1,.88f,.58f,1} : Rgba{1,1,1,1}) : Rgba{.5f,.5f,.5f,.8f};
    if (s) cv.image(s.tex,x,y,w,h,s.uv,tint);
    else { cv.rect(x,y,w,h,{.1f,.08f,.06f,.92f}); cv.frame(x,y,w,h,2,{.86f,.7f,.38f,.9f}); }
    if (animateMenu && enabled && (selected || down)) {
        float pulse=down ? .45f+.35f*motion.pressAmount : .12f+.16f*motion.glow();
        cv.frame(x+2,y+2,w-4,h-4,std::max(1.f,h*.026f),{1,.73f,.28f,pulse});
    }
    float fs=std::min(font,h*.42f);
    fs*=std::min(1.f,w*.82f/std::max(1.f,cv.measure(label,fs)));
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

void Chrome::loadingBar(Canvas& cv,float x,float y,float w,float h,float progress) const {
    progress=std::clamp(progress,0.f,1.f);
    if (loadBackL && loadBackR) {
        cv.image(loadBackL.tex,x,y,w*.5f+1,h,loadBackL.uv);
        cv.image(loadBackR.tex,x+w*.5f,y,w*.5f,h,loadBackR.uv);
    } else {
        cv.rect(x,y,w,h,{.05f,.04f,.03f,.9f});
        cv.frame(x,y,w,h,2,gold);
    }
    float ix=x+w*.08f, iy=y+h*.34f, iw=w*.84f, ih=h*.32f;
    if (loadEmpty) cv.image(loadEmpty.tex,ix,iy,iw,ih,loadEmpty.uv);
    else cv.rect(ix,iy,iw,ih,{0,0,0,.75f});
    if (loadFull && progress>0.01f) cv.image(loadFull.tex,ix,iy,iw*progress,ih,loadFull.uv);
    else if (progress>0.01f) cv.rect(ix,iy,iw*progress,ih,gold);
    if (loadNubb && progress>0.02f && progress<0.98f) cv.image(loadNubb.tex,ix+iw*progress-ih*.4f,iy-ih*.1f,ih*.8f,ih*1.2f,loadNubb.uv);
}
}
