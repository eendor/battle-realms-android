#include "menu.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace br {
namespace {
// Enum_ClanType codes and names of the four playable clans.
constexpr int clanCodes[4]={0,3,2,5};
const char* clanNames[4]={"Dragon","Serpent","Lotus","Wolf"};
constexpr Rgba gold{.98f,.86f,.52f,1}, parchment{.96f,.92f,.8f,1}, dim{.78f,.72f,.6f,1};
int clanIndex(int code) { for (int i=0;i<4;++i) if (clanCodes[i]==code) return i; return 0; }
std::string lower(std::string s) { for (auto& c : s) c=char(std::tolower(unsigned(c))); return s; }
}

std::string mapTitle(std::string file) {
    if (auto s=file.find_last_of("/\\"); s!=file.npos) file=file.substr(s+1);
    if (auto d=file.rfind('.'); d!=file.npos) file.resize(d);
    if (file.starts_with("[ZE] ")) file=file.substr(5);
    return file;
}

Menu::Menu(SDL_Window* window,Platform& os) : window_(window), os_(os) {
    SDL_GL_GetDrawableSize(window_,&w_,&h_);
    density_=os.density(); insets_=os.insets();
    constexpr int cellW=40, cellH=56;
    canvas_=std::make_unique<Canvas>(cellW,cellH,os.glyphs(cellW,cellH),os.advances(cellH));
    try {
        skin_=std::make_unique<Skin>(os.open("Interface/Interface.H2O"),*canvas_,0);
        chrome_.load(*skin_);
        for (int i=0;i<4;++i) crests_[size_t(i)]=skin_->get(std::string("Console_Chat_")+clanNames[i]);
        for (auto& w : skin_->warnings) logWarn("menu_art_warning %s",w.c_str());
    } catch (const std::exception& e) { logWarn("menu_art fallback=flat reason=%s",e.what()); skin_.reset(); }
    try {
        levels_=std::make_unique<Archive>(os.open("Levels/Levels_Multi.H2O"));
        for (auto& m : levels_->list()) {
            auto c=canonical(m.path);
            if (c.ends_with(".bre") || c.ends_with(".sam")) maps_.push_back(m.path);
        }
        std::sort(maps_.begin(),maps_.end(),[](auto& a,auto& b){ return lower(mapTitle(a))<lower(mapTitle(b)); });
    } catch (const std::exception& e) { logWarn("menu_maps reason=%s",e.what()); }
    try {
        for (auto& n : os.list("AIProfiles")) if (n.ends_with(".ini")) profiles_.push_back(n.substr(0,n.size()-4));
        std::sort(profiles_.begin(),profiles_.end());
    } catch (const std::exception& e) { logWarn("menu_profiles reason=%s",e.what()); }
    if (profiles_.empty()) profiles_={"kenji","shinja"};
    logInfo("menu_ready maps=%zu profiles=%zu art=%d",maps_.size(),profiles_.size(),int(bool(skin_)));
}
Menu::~Menu()=default;

Sprite Menu::preview(const std::string& map) {
    if (auto it=previews_.find(map); it!=previews_.end()) return it->second;
    Sprite s;
    try {
        auto parsed=parseMap(levels_->read(map));
        players_[map]=int(parsed.starts.size());
        // 128 x 128 RGB565 thumbnail stored in every map header.
        std::vector<uint8_t> rgba(128*128*4);
        for (size_t i=0;i<parsed.preview.size();++i) {
            uint16_t v=parsed.preview[i];
            rgba[i*4]=uint8_t(((v>>11)&31)*255/31); rgba[i*4+1]=uint8_t(((v>>5)&63)*255/63);
            rgba[i*4+2]=uint8_t((v&31)*255/31); rgba[i*4+3]=255;
        }
        s={canvas_->upload(128,128,rgba.data()),{0,0,1,1},128,128};
    } catch (const std::exception& e) { logWarn("menu_preview map=%s reason=%s",map.c_str(),e.what()); }
    previews_[map]=s;
    return s;
}

void Menu::drawTitle() {
    auto& cv=*canvas_;
    float W=float(w_), H=float(h_), U=u();
    chrome_.background(cv,W,H,clock_);
    chrome_.logo(cv,W*.18f,H*.06f,W*.64f,H*.34f);
    const char* items[]={"Skirmish","Quit"};
    const char* ids[]={"title.skirmish","title.quit"};
    float bw=std::min(W*.3f,U*7), bh=U*1.15f, x=(W-bw)/2, y=H*.5f;
    for (int i=0;i<2;++i) {
        hits_.push_back({ids[i],x,y,bw,bh});
        chrome_.plate(cv,x,y,bw,bh,items[i],U*.5f,pressed_==ids[i]);
        y+=bh+U*.35f;
    }
    std::string foot="Native ARM64 port  -  Zen Edition data read from your own install";
    float fs=U*.27f;
    cv.text((W-cv.measure(foot,fs))/2,H-float(insets_[3])-fs*2.2f,foot,fs,{.85f,.78f,.62f,.8f});
}

void Menu::drawSetup(const MenuChoice& c) {
    auto& cv=*canvas_;
    float W=float(w_), H=float(h_), U=u();
    chrome_.background(cv,W,H,clock_);
    float L=float(insets_[0])+U*.3f, R=W-float(insets_[2])-U*.3f, T=float(insets_[1])+U*.25f, B=H-float(insets_[3])-U*.25f;
    // Header: small logo and the screen title.
    chrome_.logo(cv,L,T,U*4.2f,U*1.0f);
    float hs=U*.55f;
    cv.text(L+U*4.6f+2,T+U*.18f+2,"Skirmish",hs,{0,0,0,.8f});
    cv.text(L+U*4.6f,T+U*.18f,"Skirmish",hs,gold);
    float top=T+U*1.25f, barH=U*1.1f, bottom=B-barH-U*.25f;
    float gap=U*.3f, colW=(R-L-2*gap);
    float listW=colW*.31f, prevW=colW*.29f, optW=colW-listW-prevW;
    float x0=L, x1=x0+listW+gap, x2=x1+prevW+gap, ph=bottom-top;
    // --- Map list
    chrome_.panel(cv,x0,top,listW,ph,density_);
    float pad=U*.3f, rowH=U*.8f, lx=x0+pad, ly=top+pad+U*.5f, lw=listW-2*pad, lh=ph-2*pad-U*.5f;
    cv.text(lx,top+pad*.6f,"Map",U*.4f,gold);
    float content=rowH*float(maps_.size());
    scroll_=std::clamp(scroll_,0.f,std::max(0.f,content-lh));
    hits_.push_back({"list",lx,ly,lw,lh});
    for (size_t i=0;i<maps_.size();++i) {
        float ry=ly+float(i)*rowH-scroll_;
        if (ry+rowH<ly || ry>ly+lh) continue;
        bool sel=maps_[i]==c.map;
        float vis0=std::max(ry,ly), vis1=std::min(ry+rowH,ly+lh);
        if (sel) cv.rect(lx,vis0,lw,vis1-vis0,{.62f,.42f,.12f,.55f});
        else if (i%2) cv.rect(lx,vis0,lw,vis1-vis0,{0,0,0,.16f});
        if (ry+rowH*.5f>=ly && ry+rowH*.5f<=ly+lh) {
            std::string t=mapTitle(maps_[i]);
            float fs=U*.36f;
            while (fs>U*.24f && cv.measure(t,fs)>lw-U*.3f) fs*=.92f;
            cv.text(lx+U*.15f,ry+(rowH-fs*1.2f)/2,t,fs,sel ? gold : parchment);
        }
    }
    if (content>lh) {   // scroll thumb
        float th=std::max(U*.6f,lh*lh/content), ty=ly+(lh-th)*scroll_/std::max(1.f,content-lh);
        cv.rect(x0+listW-pad*.55f,ty,U*.09f,th,{.95f,.8f,.45f,.7f});
    }
    // --- Preview
    chrome_.panel(cv,x1,top,prevW,ph,density_);
    float ps=std::min(prevW-2*pad,ph-pad*2-U*.55f-U*1.25f), px=x1+(prevW-ps)/2, py=top+pad+U*.55f;
    cv.text(x1+pad,top+pad*.6f,"Battlefield",U*.4f,gold);
    if (auto s=preview(c.map)) cv.image(s.tex,px,py,ps,ps,s.uv);
    else cv.rect(px,py,ps,ps,{0,0,0,.6f});
    cv.frame(px-2,py-2,ps+4,ps+4,2*density_,{.85f,.68f,.34f,1});
    std::string name=mapTitle(c.map);
    float ns=U*.42f;
    while (ns>U*.26f && cv.measure(name,ns)>prevW-2*pad) ns*=.92f;
    cv.text(x1+(prevW-cv.measure(name,ns))/2,py+ps+U*.15f,name,ns,parchment);
    int starts=players_.count(c.map) ? players_[c.map] : 0;
    std::string sub=std::to_string(starts)+" start positions";
    cv.text(x1+(prevW-cv.measure(sub,U*.3f))/2,py+ps+U*.7f,sub,U*.3f,dim);
    // --- Clans and options
    chrome_.panel(cv,x2,top,optW,ph,density_);
    float ox=x2+pad, ow=optW-2*pad, oy=top+pad*.6f;
    float unit=std::min(U,(ph-pad*1.2f)/7.2f);
    auto label=[&](const std::string& t) { cv.text(ox,oy,t,unit*.4f,gold); oy+=unit*.55f; };
    auto cards=[&](const std::string& prefix,int chosen) {
        float cw=(ow-3*unit*.15f)/4, ch=unit*1.35f;
        for (int i=0;i<4;++i) {
            float cx=ox+float(i)*(cw+unit*.15f);
            bool sel=clanIndex(chosen)==i;
            std::string id=prefix+std::to_string(i);
            hits_.push_back({id,cx,oy,cw,ch});
            cv.rect(cx,oy,cw,ch,sel ? Rgba{.42f,.24f,.07f,.92f} : Rgba{.05f,.045f,.04f,.78f});
            cv.frame(cx,oy,cw,ch,(sel ? 2.6f : 1.3f)*density_,sel ? Rgba{1,.84f,.4f,1} : Rgba{.7f,.56f,.3f,.8f});
            float cs=ch*.62f;
            if (crests_[size_t(i)]) cv.image(crests_[size_t(i)].tex,cx+(cw-cs)/2,oy+ch*.07f,cs,cs,crests_[size_t(i)].uv,sel ? Rgba{1,1,1,1} : Rgba{.75f,.75f,.75f,.9f});
            float fs=unit*.3f, tw=cv.measure(clanNames[i],fs);
            cv.text(cx+(cw-tw)/2,oy+ch*.72f,clanNames[i],fs,sel ? gold : parchment);
        }
        oy+=ch+unit*.25f;
    };
    label("Your clan"); cards("clan.",c.clan);
    label("Opponent clan"); cards("enemy.",c.enemy);
    // Arrow selector rows.
    auto selector=[&](const std::string& caption,const std::string& value,const std::string& id) {
        float rh=unit*.8f, cap=ow*.38f, as=rh;
        cv.text(ox,oy+(rh-unit*.36f*1.2f)/2,caption,unit*.36f,parchment);
        float ax=ox+cap, vw=ow-cap-2*as;
        hits_.push_back({id+".prev",ax,oy,as,rh}); chrome_.arrow(cv,ax,oy,as,false);
        cv.rect(ax+as,oy+rh*.12f,vw,rh*.76f,{0,0,0,.45f});
        float vs=unit*.36f, tw=cv.measure(value,vs);
        cv.text(ax+as+(vw-tw)/2,oy+(rh-vs*1.2f)/2,value,vs,gold);
        hits_.push_back({id+".next",ax+as+vw,oy,as,rh}); chrome_.arrow(cv,ax+as+vw,oy,as,true);
        oy+=rh+unit*.18f;
    };
    std::string prof=c.profile;
    if (!prof.empty()) prof[0]=char(std::toupper(unsigned(prof[0])));
    selector("Opponent AI",prof,"profile");
    selector("HUD scale",std::to_string(c.hud)+"%","hud");
    float cs=unit*.72f;
    auto check=[&](const std::string& t,bool on,const std::string& id,float cx,float cwidth) {
        hits_.push_back({id,cx,oy,cwidth,cs});
        chrome_.check(cv,cx,oy,cs,on);
        cv.text(cx+cs+unit*.15f,oy+(cs-unit*.33f*1.2f)/2,t,unit*.33f,parchment);
    };
    check("Left-handed",c.left,"left",ox,ow*.48f);
    check("Twist rotates",c.twist,"twist",ox+ow*.5f,ow*.5f);
    // --- Bottom bar
    float bw=std::min(U*5.2f,W*.24f);
    hits_.push_back({"setup.back",L,B-barH,bw,barH});
    chrome_.plate(cv,L,B-barH,bw,barH,"Back",U*.48f,pressed_=="setup.back");
    hits_.push_back({"setup.start",R-bw*1.15f,B-barH,bw*1.15f,barH});
    chrome_.plate(cv,R-bw*1.15f,B-barH,bw*1.15f,barH,"Begin Battle",U*.5f,pressed_=="setup.start",true,true);
    std::string vs=std::string(clanNames[clanIndex(c.clan)])+"  vs  "+clanNames[clanIndex(c.enemy)];
    float vsz=U*.42f;
    cv.text((W-cv.measure(vs,vsz))/2,B-barH+(barH-vsz*1.2f)/2,vs,vsz,parchment);
}

bool Menu::tap(const std::string& id,MenuChoice& c,bool& start,bool& quit) {
    logInfo("menu_tap id=%s",id.c_str());
    if (id=="title.skirmish") { screen_=Screen::Setup; return true; }
    if (id=="title.quit") { quit=true; return true; }
    if (id=="setup.back") { screen_=Screen::Title; return true; }
    if (id=="setup.start") { start=true; return true; }
    if (id.starts_with("clan.")) { c.clan=clanCodes[std::stoi(id.substr(5))]; return true; }
    if (id.starts_with("enemy.")) { c.enemy=clanCodes[std::stoi(id.substr(6))]; return true; }
    if (id=="profile.prev" || id=="profile.next") {
        auto it=std::find_if(profiles_.begin(),profiles_.end(),[&](auto& p){ return lower(p)==lower(c.profile); });
        int i=it==profiles_.end() ? 0 : int(it-profiles_.begin());
        i=(i+(id=="profile.next" ? 1 : int(profiles_.size())-1))%int(profiles_.size());
        c.profile=lower(profiles_[size_t(i)]);
        return true;
    }
    if (id=="hud.prev") { c.hud=std::max(80,c.hud-10); return true; }
    if (id=="hud.next") { c.hud=std::min(130,c.hud+10); return true; }
    if (id=="left") { c.left=!c.left; return true; }
    if (id=="twist") { c.twist=!c.twist; return true; }
    return false;
}

void Menu::logLayout() {
    std::string sig=std::to_string(int(screen_));
    for (auto& h : hits_) sig+=h.id+std::to_string(int(h.x))+","+std::to_string(int(h.y))+";";
    if (sig==signature_) return;
    signature_=sig;
    logInfo("menu_layout screen=%s hits=%zu",screen_==Screen::Title ? "title" : "setup",hits_.size());
    for (auto& h : hits_) logInfo("menu_hit id=%s x=%.0f y=%.0f w=%.0f h=%.0f",h.id.c_str(),h.x,h.y,h.w,h.h);
}

bool Menu::run(MenuChoice& c,bool atSetup) {
    screen_=atSetup ? Screen::Setup : Screen::Title;
    if (std::find(maps_.begin(),maps_.end(),c.map)==maps_.end() && !maps_.empty()) c.map=maps_.front();
    // Start the list near the chosen map.
    if (auto it=std::find(maps_.begin(),maps_.end(),c.map); it!=maps_.end()) scroll_=std::max(0.f,float(it-maps_.begin()-2)*u()*.8f);
    os_.text("showStatus","");
    auto previous=std::chrono::steady_clock::now();
    struct Touch { float x,y; bool moved; std::string hit; };
    std::map<SDL_FingerID,Touch> touches;
    while (true) {
        bool start=false, quit=false;
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type==SDL_QUIT) return false;
            if (e.type==SDL_WINDOWEVENT && e.window.event==SDL_WINDOWEVENT_SIZE_CHANGED) { SDL_GL_GetDrawableSize(window_,&w_,&h_); insets_=os_.insets(); }
            if (e.type==SDL_KEYDOWN && (e.key.keysym.sym==SDLK_AC_BACK || e.key.keysym.sym==SDLK_ESCAPE)) {
                if (screen_==Screen::Setup) screen_=Screen::Title; else return false;
            }
            float px=0, py=0;
            bool down=false, up=false, motion=false;
            SDL_FingerID fid=0;
            if (e.type==SDL_FINGERDOWN || e.type==SDL_FINGERUP || e.type==SDL_FINGERMOTION) {
                px=e.tfinger.x*float(w_); py=e.tfinger.y*float(h_); fid=e.tfinger.fingerId;
                down=e.type==SDL_FINGERDOWN; up=e.type==SDL_FINGERUP; motion=e.type==SDL_FINGERMOTION;
            } else if ((e.type==SDL_MOUSEBUTTONDOWN || e.type==SDL_MOUSEBUTTONUP) && e.button.which!=SDL_TOUCH_MOUSEID) {
                int lw,lh; SDL_GetWindowSize(window_,&lw,&lh);
                px=float(e.button.x)*float(w_)/float(std::max(1,lw)); py=float(e.button.y)*float(h_)/float(std::max(1,lh));
                down=e.type==SDL_MOUSEBUTTONDOWN; up=!down; fid=-7;
            } else if (e.type==SDL_MOUSEWHEEL && e.wheel.which!=SDL_TOUCH_MOUSEID) { scroll_-=float(e.wheel.y)*u(); continue; }
            else continue;
            if (down) {
                std::string hit;
                for (auto it=hits_.rbegin();it!=hits_.rend();++it) if (it->contains(px,py)) { hit=it->id; break; }
                touches[fid]={px,py,false,hit};
                pressed_=hit=="list" ? "" : hit;
                if (hit=="list") { dragging_=true; dragStart_=py; scrollStart_=scroll_; }
            } else if (motion) {
                auto it=touches.find(fid);
                if (it==touches.end()) continue;
                if (std::hypot(px-it->second.x,py-it->second.y)>10*density_) { it->second.moved=true; if (it->second.hit!="list") pressed_.clear(); }
                if (dragging_ && it->second.hit=="list") scroll_=scrollStart_-(py-dragStart_);
            } else if (up) {
                auto it=touches.find(fid);
                if (it==touches.end()) continue;
                Touch t=it->second;
                touches.erase(it);
                pressed_.clear(); dragging_=false;
                if (t.moved) continue;
                if (t.hit=="list") {
                    // Tap on a map row selects it.
                    for (auto& h : hits_) if (h.id=="list" && h.contains(px,py)) {
                        int row=int((py-h.y+scroll_)/(u()*.8f));
                        if (row>=0 && row<int(maps_.size())) { c.map=maps_[size_t(row)]; logInfo("menu_tap id=map value=%s",c.map.c_str()); }
                    }
                } else if (!t.hit.empty()) {
                    bool inside=false;
                    for (auto& h : hits_) if (h.id==t.hit && h.contains(px,py)) inside=true;
                    if (inside) tap(t.hit,c,start,quit);
                }
            }
        }
        if (quit) return false;
        if (start) { logInfo("menu_start map=%s clan=%d enemy=%d profile=%s hud=%d",c.map.c_str(),c.clan,c.enemy,c.profile.c_str(),c.hud); return true; }
        auto now=std::chrono::steady_clock::now();
        clock_+=std::min(.1f,std::chrono::duration<float>(now-previous).count());
        previous=now;
        glViewport(0,0,w_,h_);
        glClearColor(0,0,0,1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        hits_.clear();
        canvas_->begin(w_,h_);
        if (screen_==Screen::Title) drawTitle(); else drawSetup(c);
        canvas_->end();
        SDL_GL_SwapWindow(window_);
        logLayout();
    }
}

void Menu::loading(const std::string& map,const std::string& detail) {
    auto& cv=*canvas_;
    float W=float(w_), H=float(h_), U=u();
    glViewport(0,0,w_,h_);
    glClearColor(0,0,0,1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    cv.begin(w_,h_);
    chrome_.background(cv,W,H,clock_);
    chrome_.logo(cv,W*.25f,H*.08f,W*.5f,H*.26f);
    float pw=std::min(W*.5f,U*12), ph=U*2.6f, px=(W-pw)/2, py=H*.55f;
    chrome_.panel(cv,px,py,pw,ph,density_);
    std::string t="Preparing "+mapTitle(map);
    float fs=U*.48f;
    cv.text(px+(pw-cv.measure(t,fs))/2,py+U*.45f,t,fs,gold);
    cv.text(px+(pw-cv.measure(detail,U*.32f))/2,py+U*1.35f,detail,U*.32f,parchment);
    cv.end();
    SDL_GL_SwapWindow(window_);
}
}
