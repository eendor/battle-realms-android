#include "menu.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace br {
namespace {
constexpr int clanCodes[4]={0,3,2,5};
const char* clanNames[4]={"Dragon","Serpent","Lotus","Wolf"};
constexpr Rgba gold{.98f,.86f,.52f,1}, parchment{.96f,.92f,.8f,1}, dim{.78f,.72f,.6f,1};
int clanIndex(int code) { for (int i=0;i<4;++i) if (clanCodes[i]==code) return i; return 0; }
std::string lower(std::string s) { for (auto& c : s) c=char(std::tolower(unsigned(c))); return s; }
const char* townLabel(int t) { return t==0 ? "Large" : t==1 ? "Medium" : "Small"; }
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
    try { singleLevels_=std::make_unique<Archive>(os.open("Levels/Levels_Single.H2O")); }
    catch (const std::exception&) {}
    try {
        for (auto& n : os.list("AIProfiles")) if (n.ends_with(".ini")) profiles_.push_back(n.substr(0,n.size()-4));
        std::sort(profiles_.begin(),profiles_.end());
    } catch (const std::exception& e) { logWarn("menu_profiles reason=%s",e.what()); }
    if (profiles_.empty()) profiles_={"kenji","shinja"};
    logInfo("menu_ready maps=%zu profiles=%zu art=%d",maps_.size(),profiles_.size(),int(bool(skin_)));
}
Menu::~Menu() { discovery_.stop(); }

Sprite Menu::preview(const std::string& map,bool singlePlayer) {
    std::string key=(singlePlayer ? "sp:" : "mp:")+map;
    if (auto it=previews_.find(key); it!=previews_.end()) return it->second;
    Sprite s;
    auto& arc=singlePlayer ? singleLevels_ : levels_;
    if (arc) {
        try {
            auto parsed=parseMap(arc->read(map));
            players_[map]=std::max(2,int(parsed.starts.size() ? parsed.starts.size() : parsed.maxPlayers));
            std::vector<uint8_t> rgba(128*128*4);
            for (size_t i=0;i<parsed.preview.size();++i) {
                uint16_t v=parsed.preview[i];
                rgba[i*4]=uint8_t(((v>>11)&31)*255/31); rgba[i*4+1]=uint8_t(((v>>5)&63)*255/63);
                rgba[i*4+2]=uint8_t((v&31)*255/31); rgba[i*4+3]=255;
            }
            s={canvas_->upload(128,128,rgba.data()),{0,0,1,1},128,128};
        } catch (const std::exception& e) { logWarn("menu_preview map=%s reason=%s",map.c_str(),e.what()); }
    }
    previews_[key]=s;
    return s;
}

void Menu::ensureSlots(const MenuChoice& c) {
    int maxP=players_.count(c.map) ? std::clamp(players_[c.map],2,8) : 8;
    playerCount_=std::clamp(playerCount_,2,maxP);
    if (skirmishSlots_.empty()) {
        skirmishSlots_.push_back({c.clan,false,0,0,"You"});
        skirmishSlots_.push_back({c.enemy,true,1,4,"Enemy 2"});
    }
    skirmishSlots_[0].clan=c.clan; skirmishSlots_[0].ai=false;
    if (skirmishSlots_.size()>=2) skirmishSlots_[1].clan=c.enemy;
    static constexpr int defaultClans[8]={0,3,2,5,0,3,2,5};
    static constexpr int defaultColors[8]={0,4,2,6,3,1,5,7};
    while (int(skirmishSlots_.size())<playerCount_) {
        int idx=int(skirmishSlots_.size());
        skirmishSlots_.push_back({defaultClans[idx%8],true,idx,defaultColors[idx%8],"AI "+std::to_string(idx+1)});
    }
    skirmishSlots_.resize(size_t(playerCount_));
}

void Menu::drawTitle() {
    auto& cv=*canvas_;
    float W=float(w_), H=float(h_), U=u();
    chrome_.background(cv,W,H,clock_);
    chrome_.logo(cv,W*.18f,H*.04f,W*.64f,H*.30f);
    const char* items[]={"Campaign","Skirmish","LAN Multiplayer","Options","Quit"};
    const char* ids[]={"title.campaign","title.skirmish","title.lan","title.options","title.quit"};
    float bw=std::min(W*.34f,U*7.4f), bh=std::min(U*1.02f,(H*.54f)/5.6f), gap=bh*.22f;
    float x=(W-bw)/2, y=H*.38f;
    for (int i=0;i<5;++i) {
        hits_.push_back({ids[i],x,y,bw,bh});
        chrome_.plate(cv,x,y,bw,bh,items[i],U*.46f,pressed_==ids[i],true,i==0 || i==1);
        y+=bh+gap;
    }
    std::string foot="Battle Realms: Zen Edition  -  Native ARM64 Complete Edition";
    float fs=U*.26f;
    cv.text((W-cv.measure(foot,fs))/2,H-float(insets_[3])-fs*1.9f,foot,fs,{.88f,.8f,.64f,.85f});
}

void Menu::drawSetup(const MenuChoice& c) {
    ensureSlots(c);
    auto& cv=*canvas_;
    float W=float(w_), H=float(h_), U=u();
    chrome_.background(cv,W,H,clock_);
    float L=float(insets_[0])+U*.3f, R=W-float(insets_[2])-U*.3f, T=float(insets_[1])+U*.22f, B=H-float(insets_[3])-U*.22f;
    chrome_.logo(cv,L,T,U*4.0f,U*.95f);
    float hs=U*.52f;
    cv.text(L+U*4.3f+2,T+U*.16f+2,"Skirmish (2-8 Players)",hs,{0,0,0,.8f});
    cv.text(L+U*4.3f,T+U*.16f,"Skirmish (2-8 Players)",hs,gold);
    float top=T+U*1.18f, barH=U*1.05f, bottom=B-barH-U*.22f;
    float gap=U*.26f, colW=(R-L-2*gap);
    float listW=colW*.29f, prevW=colW*.26f, optW=colW-listW-prevW;
    float x0=L, x1=x0+listW+gap, x2=x1+prevW+gap, ph=bottom-top;
    // --- Map list
    chrome_.panel(cv,x0,top,listW,ph,density_);
    float pad=U*.28f, rowH=U*.76f, lx=x0+pad, ly=top+pad+U*.48f, lw=listW-2*pad, lh=ph-2*pad-U*.48f;
    cv.text(lx,top+pad*.55f,"Map",U*.38f,gold);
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
            float fs=U*.34f;
            while (fs>U*.22f && cv.measure(t,fs)>lw-U*.25f) fs*=.92f;
            cv.text(lx+U*.12f,ry+(rowH-fs*1.2f)/2,t,fs,sel ? gold : parchment);
        }
    }
    if (content>lh) {
        float th=std::max(U*.6f,lh*lh/content), ty=ly+(lh-th)*scroll_/std::max(1.f,content-lh);
        cv.rect(x0+listW-pad*.5f,ty,U*.08f,th,{.95f,.8f,.45f,.75f});
    }
    // --- Preview + match rules
    chrome_.panel(cv,x1,top,prevW,ph,density_);
    float ps=std::min(prevW-2*pad,ph*.46f), px=x1+(prevW-ps)/2, py=top+pad+U*.48f;
    cv.text(x1+pad,top+pad*.55f,"Battlefield",U*.38f,gold);
    if (auto s=preview(c.map)) cv.image(s.tex,px,py,ps,ps,s.uv);
    else cv.rect(px,py,ps,ps,{0,0,0,.6f});
    cv.frame(px-2,py-2,ps+4,ps+4,2*density_,{.85f,.68f,.34f,1});
    std::string name=mapTitle(c.map);
    float ns=U*.38f;
    while (ns>U*.24f && cv.measure(name,ns)>prevW-2*pad) ns*=.92f;
    cv.text(x1+(prevW-cv.measure(name,ns))/2,py+ps+U*.12f,name,ns,parchment);
    int maxP=players_.count(c.map) ? std::clamp(players_[c.map],2,8) : 2;
    std::string sub=std::to_string(maxP)+" start positions";
    cv.text(x1+(prevW-cv.measure(sub,U*.28f))/2,py+ps+U*.56f,sub,U*.28f,dim);
    // Compact match settings under preview
    float my=py+ps+U*1.0f, mx=x1+pad, mw=prevW-2*pad, mh=std::min(U*.66f,(top+ph-pad-my)/3.3f);
    auto miniSel=[&](const std::string& cap,const std::string& val,const std::string& id) {
        float as=mh;
        cv.text(mx,my+(mh-U*.28f*1.2f)/2,cap,U*.28f,parchment);
        float ax=mx+mw*.42f, vw=mw*.58f-2*as;
        hits_.push_back({id+".prev",ax,my,as,mh}); chrome_.arrow(cv,ax,my,as,false);
        cv.rect(ax+as,my+mh*.1f,vw,mh*.8f,{0,0,0,.45f});
        float vs=U*.28f;
        cv.text(ax+as+(vw-cv.measure(val,vs))/2,my+(mh-vs*1.2f)/2,val,vs,gold);
        hits_.push_back({id+".next",ax+as+vw,my,as,mh}); chrome_.arrow(cv,ax+as+vw,my,as,true);
        my+=mh+U*.1f;
    };
    miniSel("Players",std::to_string(playerCount_)+"/"+std::to_string(maxP),"pcount");
    miniSel("Town",townLabel(c.town),"town");
    miniSel("Fog",c.fogOfWar ? "On" : "Off","fog");

    // --- Players & Clans (2-8 players with Clan + Team selector)
    chrome_.panel(cv,x2,top,optW,ph,density_);
    float ox=x2+pad, ow=optW-2*pad, oy=top+pad*.55f;
    float unit=std::min(U,(ph-pad*1.2f)/7.6f);
    auto label=[&](const std::string& t) { cv.text(ox,oy,t,unit*.38f,gold); oy+=unit*.5f; };
    auto cards=[&](const std::string& prefix,int chosen) {
        float cw=(ow-3*unit*.14f)/4, ch=unit*1.22f;
        for (int i=0;i<4;++i) {
            float cx=ox+float(i)*(cw+unit*.14f);
            bool sel=clanIndex(chosen)==i;
            std::string id=prefix+std::to_string(i);
            hits_.push_back({id,cx,oy,cw,ch});
            cv.rect(cx,oy,cw,ch,sel ? Rgba{.42f,.24f,.07f,.92f} : Rgba{.05f,.045f,.04f,.78f});
            cv.frame(cx,oy,cw,ch,(sel ? 2.5f : 1.2f)*density_,sel ? Rgba{1,.84f,.4f,1} : Rgba{.7f,.56f,.3f,.8f});
            float cs=ch*.58f;
            if (crests_[size_t(i)]) cv.image(crests_[size_t(i)].tex,cx+(cw-cs)/2,oy+ch*.07f,cs,cs,crests_[size_t(i)].uv,sel ? Rgba{1,1,1,1} : Rgba{.75f,.75f,.75f,.9f});
            float fs=unit*.28f, tw=cv.measure(clanNames[i],fs);
            cv.text(cx+(cw-tw)/2,oy+ch*.7f,clanNames[i],fs,sel ? gold : parchment);
        }
        oy+=ch+unit*.2f;
    };
    if (playerCount_==2) {
        label("Your clan (Team 1)"); cards("clan.",c.clan);
        label("Opponent clan (Team 2)"); cards("enemy.",c.enemy);
    } else {
        label("Players (tap Clan or Team to cycle)");
        float rh=std::min(unit*.68f,(top+ph-oy-unit*2.4f)/float(playerCount_));
        for (int i=0;i<playerCount_;++i) {
            const auto& sl=skirmishSlots_[size_t(i)];
            cv.rect(ox,oy,ow,rh-2,i==0 ? Rgba{.28f,.18f,.06f,.72f} : Rgba{0,0,0,.35f});
            std::string nm=i==0 ? "P1 (You)" : ("P"+std::to_string(i+1)+" (AI)");
            cv.text(ox+unit*.15f,oy+(rh-unit*.3f*1.2f)/2,nm,unit*.3f,i==0 ? gold : parchment);
            float clx=ox+ow*.36f, clw=ow*.34f;
            std::string cid="slotclan."+std::to_string(i);
            hits_.push_back({cid,clx,oy,clw,rh-2});
            cv.frame(clx,oy+1,clw,rh-4,1.2f*density_,{.75f,.6f,.32f,.85f});
            const char* cn=clanNames[clanIndex(sl.clan)];
            cv.text(clx+(clw-cv.measure(cn,unit*.28f))/2,oy+(rh-unit*.28f*1.2f)/2,cn,unit*.28f,gold);
            float tx=ox+ow*.73f, tw2=ow*.27f;
            std::string tid="slotteam."+std::to_string(i);
            hits_.push_back({tid,tx,oy,tw2,rh-2});
            cv.frame(tx,oy+1,tw2,rh-4,1.2f*density_,{.55f,.75f,.9f,.8f});
            std::string tstr="Team "+std::to_string(sl.team+1);
            cv.text(tx+(tw2-cv.measure(tstr,unit*.28f))/2,oy+(rh-unit*.28f*1.2f)/2,tstr,unit*.28f,parchment);
            oy+=rh;
        }
        oy+=unit*.15f;
    }
    auto selector=[&](const std::string& caption,const std::string& value,const std::string& id) {
        float rh=unit*.74f, cap=ow*.38f, as=rh;
        cv.text(ox,oy+(rh-unit*.34f*1.2f)/2,caption,unit*.34f,parchment);
        float ax=ox+cap, vw=ow-cap-2*as;
        hits_.push_back({id+".prev",ax,oy,as,rh}); chrome_.arrow(cv,ax,oy,as,false);
        cv.rect(ax+as,oy+rh*.12f,vw,rh*.76f,{0,0,0,.45f});
        float vs=unit*.34f, tw=cv.measure(value,vs);
        cv.text(ax+as+(vw-tw)/2,oy+(rh-vs*1.2f)/2,value,vs,gold);
        hits_.push_back({id+".next",ax+as+vw,oy,as,rh}); chrome_.arrow(cv,ax+as+vw,oy,as,true);
        oy+=rh+unit*.14f;
    };
    std::string prof=c.profile;
    if (!prof.empty()) prof[0]=char(std::toupper(unsigned(prof[0])));
    selector("AI Profile",prof,"profile");
    selector("HUD scale",std::to_string(c.hud)+"%","hud");
    float cs=unit*.68f;
    auto check=[&](const std::string& t,bool on,const std::string& id,float cx,float cwidth) {
        hits_.push_back({id,cx,oy,cwidth,cs});
        chrome_.check(cv,cx,oy,cs,on);
        cv.text(cx+cs+unit*.12f,oy+(cs-unit*.31f*1.2f)/2,t,unit*.31f,parchment);
    };
    check("Left-handed",c.left,"left",ox,ow*.48f);
    check("Twist rotates",c.twist,"twist",ox+ow*.5f,ow*.5f);
    // --- Bottom bar
    float bw=std::min(U*5.2f,W*.24f);
    hits_.push_back({"setup.back",L,B-barH,bw,barH});
    chrome_.plate(cv,L,B-barH,bw,barH,"Back",U*.46f,pressed_=="setup.back");
    hits_.push_back({"setup.start",R-bw*1.15f,B-barH,bw*1.15f,barH});
    chrome_.plate(cv,R-bw*1.15f,B-barH,bw*1.15f,barH,"Begin Battle",U*.48f,pressed_=="setup.start",true,true);
    std::string vs=playerCount_==2 ? (std::string(clanNames[clanIndex(c.clan)])+"  vs  "+clanNames[clanIndex(c.enemy)])
                                   : (std::to_string(playerCount_)+"-Player Battle on "+mapTitle(c.map));
    float vsz=U*.4f;
    cv.text((W-cv.measure(vs,vsz))/2,B-barH+(barH-vsz*1.2f)/2,vs,vsz,parchment);
}

void Menu::drawCampaign(const MenuChoice& c) {
    auto& cv=*canvas_;
    float W=float(w_), H=float(h_), U=u();
    chrome_.background(cv,W,H,clock_);
    float L=float(insets_[0])+U*.3f, R=W-float(insets_[2])-U*.3f, T=float(insets_[1])+U*.22f, B=H-float(insets_[3])-U*.22f;
    chrome_.logo(cv,L,T,U*4.0f,U*.95f);
    cv.text(L+U*4.3f,T+U*.16f,"Story Campaigns",U*.52f,gold);
    // Campaign tabs across top
    float tabY=T+U*1.1f, tabH=U*.82f, tabGap=U*.18f;
    const char* tabs[]={"Kenji (Dragon)","Kenji (Serpent)","Winter of the Wolf","Tutorials"};
    const char* tids[]={"camp.tab.0","camp.tab.1","camp.tab.2","camp.tab.3"};
    float tabW=(R-L-3*tabGap)/4;
    for (int i=0;i<4;++i) {
        float tx=L+float(i)*(tabW+tabGap);
        hits_.push_back({tids[i],tx,tabY,tabW,tabH});
        chrome_.plate(cv,tx,tabY,tabW,tabH,tabs[i],U*.34f,pressed_==tids[i],true,int(c.campaign)==i);
    }
    float top=tabY+tabH+U*.22f, barH=U*1.05f, bottom=B-barH-U*.22f, ph=bottom-top;
    float listW=(R-L)*.42f, gap=U*.28f, detX=L+listW+gap, detW=R-detX;
    const auto& missions=campaignMissions(c.campaign);
    const MissionDef* chosen=findMission(c.missionId);
    if (!chosen || chosen->campaign!=c.campaign) chosen=&missions.front();
    // Chapter list
    chrome_.panel(cv,L,top,listW,ph,density_);
    float pad=U*.28f, rowH=U*.76f, lx=L+pad, ly=top+pad, lw=listW-2*pad, lh=ph-2*pad;
    float content=rowH*float(missions.size());
    scroll_=std::clamp(scroll_,0.f,std::max(0.f,content-lh));
    hits_.push_back({"camp.list",lx,ly,lw,lh});
    for (size_t i=0;i<missions.size();++i) {
        float ry=ly+float(i)*rowH-scroll_;
        if (ry+rowH<ly || ry>ly+lh) continue;
        bool sel=missions[i].id==chosen->id;
        float vis0=std::max(ry,ly), vis1=std::min(ry+rowH,ly+lh);
        if (sel) cv.rect(lx,vis0,lw,vis1-vis0,{.62f,.42f,.12f,.55f});
        else if (i%2) cv.rect(lx,vis0,lw,vis1-vis0,{0,0,0,.16f});
        if (ry+rowH*.5f>=ly && ry+rowH*.5f<=ly+lh) {
            float fs=U*.32f;
            std::string t=missions[i].title;
            while (fs>U*.22f && cv.measure(t,fs)>lw-U*.2f) fs*=.92f;
            cv.text(lx+U*.12f,ry+(rowH-fs*1.2f)/2,t,fs,sel ? gold : parchment);
        }
    }
    // Mission preview + story briefing
    chrome_.panel(cv,detX,top,detW,ph,density_);
    float px=detX+pad, py=top+pad, pw=detW-2*pad;
    float ps=std::min(pw*.42f,ph*.52f);
    if (auto s=preview(chosen->mapFile,true)) cv.image(s.tex,px,py,ps,ps,s.uv);
    else cv.rect(px,py,ps,ps,{0,0,0,.6f});
    cv.frame(px-2,py-2,ps+4,ps+4,2*density_,{.85f,.68f,.34f,1});
    float tx=px+ps+U*.3f, tw=detX+detW-pad-tx;
    cv.text(tx,py,chosen->title,U*.4f,gold);
    std::string meta=std::string("Clan: ")+clanNames[clanIndex(chosen->playerClan)]+"   vs   "+clanNames[clanIndex(chosen->enemyClan)];
    cv.text(tx,py+U*.55f,meta,U*.3f,parchment);
    // Word-wrap briefing
    auto drawWrapped=[&](const std::string& text,float x,float y,float maxW,float fs,Rgba col) -> float {
        std::string line, word;
        auto flush=[&]{ if (!line.empty()) { cv.text(x,y,line,fs,col); y+=fs*1.32f; line.clear(); } };
        for (size_t i=0;i<=text.size();++i) {
            char ch=i<text.size() ? text[i] : ' ';
            if (ch==' ') {
                if (!word.empty()) {
                    std::string cand=line.empty() ? word : line+" "+word;
                    if (cv.measure(cand,fs)>maxW && !line.empty()) { flush(); line=word; }
                    else line=cand;
                    word.clear();
                }
            } else word.push_back(ch);
        }
        flush();
        return y;
    };
    float by=drawWrapped(chosen->briefing,tx,py+U*1.05f,tw,U*.29f,parchment);
    cv.text(px,std::max(py+ps+U*.22f,by+U*.15f),"Objective:",U*.34f,gold);
    drawWrapped(chosen->objective,px,std::max(py+ps+U*.65f,by+U*.55f),pw,U*.3f,{.88f,1,.78f,1});
    // Bottom bar
    float bw=std::min(U*5.2f,W*.24f);
    hits_.push_back({"setup.back",L,B-barH,bw,barH});
    chrome_.plate(cv,L,B-barH,bw,barH,"Back",U*.46f,pressed_=="setup.back");
    hits_.push_back({"camp.start",R-bw*1.25f,B-barH,bw*1.25f,barH});
    chrome_.plate(cv,R-bw*1.25f,B-barH,bw*1.25f,barH,"Begin Chapter",U*.46f,pressed_=="camp.start",true,true);
}

void Menu::drawLan(const MenuChoice& c) {
    auto& cv=*canvas_;
    float W=float(w_), H=float(h_), U=u();
    chrome_.background(cv,W,H,clock_);
    float L=float(insets_[0])+U*.3f, R=W-float(insets_[2])-U*.3f, T=float(insets_[1])+U*.22f, B=H-float(insets_[3])-U*.22f;
    chrome_.logo(cv,L,T,U*4.0f,U*.95f);
    cv.text(L+U*4.3f,T+U*.16f,"LAN Multiplayer (Wi-Fi / Hotspot)",U*.48f,gold);
    float top=T+U*1.2f, barH=U*1.05f, bottom=B-barH-U*.22f, ph=bottom-top;
    float leftW=(R-L)*.52f, gap=U*.3f, rightX=L+leftW+gap, rightW=R-rightX;
    // Left panel: Auto-discovered LAN games on local Wi-Fi
    chrome_.panel(cv,L,top,leftW,ph,density_);
    float pad=U*.3f;
    cv.text(L+pad,top+pad*.6f,"Local Games Found (UDP Auto-Discovery)",U*.36f,gold);
    cv.text(L+pad,top+pad*.6f+U*.48f,"Your IP: "+net::LanSession::localIpAddress(),U*.28f,dim);
    const auto& games=discovery_.games();
    float gy=top+pad+U*.95f;
    if (games.empty()) {
        cv.text(L+pad,gy+U*.3f,"Listening for Battle Realms LAN hosts on Wi-Fi...",U*.32f,parchment);
        cv.text(L+pad,gy+U*.85f,"Tap 'Host LAN Game' on one phone, then tap it here.",U*.28f,dim);
    } else {
        for (size_t i=0;i<games.size() && i<6;++i) {
            const auto& g=games[i];
            float rh=U*.95f;
            std::string id="lan.join."+std::to_string(i);
            hits_.push_back({id,L+pad,gy,leftW-2*pad,rh});
            chrome_.plate(cv,L+pad,gy,leftW-2*pad,rh,
                          g.hostName+" - "+mapTitle(g.mapFile)+" ("+std::to_string(g.players)+"/"+std::to_string(g.maxPlayers)+")",
                          U*.32f,pressed_==id,true,true);
            gy+=rh+U*.15f;
        }
    }
    // Right panel: Host button + Direct IP keypad
    chrome_.panel(cv,rightX,top,rightW,ph,density_);
    float rx=rightX+pad, rw=rightW-2*pad, ry=top+pad*.7f;
    hits_.push_back({"lan.host",rx,ry,rw,U*1.0f});
    chrome_.plate(cv,rx,ry,rw,U*1.0f,"Host LAN Game",U*.44f,pressed_=="lan.host",true,true);
    ry+=U*1.25f;
    cv.text(rx,ry,"Or Join by Direct IP:",U*.34f,gold);
    ry+=U*.45f;
    cv.rect(rx,ry,rw,U*.72f,{0,0,0,.6f}); cv.frame(rx,ry,rw,U*.72f,1.5f*density_,gold);
    cv.text(rx+U*.2f,ry+U*.16f,directIp_,U*.38f,parchment);
    ry+=U*.85f;
    // Compact touch numeric keypad (0-9, ., <-, Connect)
    const char* keys[]={"1","2","3","4","5","6","7","8","9",".","0","<"};
    float kw=(rw-3*U*.1f)/4, kh=std::min(U*.72f,(top+ph-ry-U*1.15f)/3.3f);
    for (int i=0;i<12;++i) {
        float kx=rx+float(i%4)*(kw+U*.1f), ky=ry+float(i/4)*(kh+U*.08f);
        std::string kid=std::string("lan.key.")+keys[i];
        hits_.push_back({kid,kx,ky,kw,kh});
        chrome_.plate(cv,kx,ky,kw,kh,keys[i],U*.34f,pressed_==kid);
    }
    float jy=ry+3*(kh+U*.08f)+U*.12f;
    hits_.push_back({"lan.direct",rx,jy,rw,U*.85f});
    chrome_.plate(cv,rx,jy,rw,U*.85f,"Join IP",U*.4f,pressed_=="lan.direct");
    if (!lanStatus_.empty()) cv.text(L+U*5.5f,B-barH+U*.25f,lanStatus_,U*.32f,{1,.75f,.5f,1});
    float bw=std::min(U*5.2f,W*.24f);
    hits_.push_back({"setup.back",L,B-barH,bw,barH});
    chrome_.plate(cv,L,B-barH,bw,barH,"Back",U*.46f,pressed_=="setup.back");
}

void Menu::drawLanLobby(const MenuChoice& c) {
    auto& cv=*canvas_;
    float W=float(w_), H=float(h_), U=u();
    chrome_.background(cv,W,H,clock_);
    float L=float(insets_[0])+U*.3f, R=W-float(insets_[2])-U*.3f, T=float(insets_[1])+U*.22f, B=H-float(insets_[3])-U*.22f;
    chrome_.logo(cv,L,T,U*4.0f,U*.95f);
    bool isHost=lan_ && lan_->role()==net::LanSession::Role::Host;
    cv.text(L+U*4.3f,T+U*.16f,isHost ? "LAN Lobby (Host)" : "LAN Lobby (Joined)",U*.5f,gold);
    float top=T+U*1.18f, barH=U*1.05f, bottom=B-barH-U*.22f, ph=bottom-top;
    chrome_.panel(cv,L,top,R-L,ph,density_);
    float pad=U*.32f, ox=L+pad, oy=top+pad*.6f, ow=R-L-2*pad;
    if (lan_) {
        const auto& lob=lan_->lobby();
        cv.text(ox,oy,lan_->status()+"   |   Map: "+mapTitle(lob.mapFile),U*.34f,parchment);
        oy+=U*.6f;
        float rh=std::min(U*.78f,(ph-U*1.4f)/float(std::max<size_t>(2,lob.slots.size())));
        for (size_t i=0;i<lob.slots.size();++i) {
            const auto& sl=lob.slots[i];
            cv.rect(ox,oy,ow,rh-3,int(i)==lan_->localSlot() ? Rgba{.32f,.22f,.08f,.8f} : Rgba{0,0,0,.38f});
            std::string who="Slot "+std::to_string(i+1)+": ";
            if (sl.kind==net::LobbySlot::Kind::Human) who+=sl.name.empty() ? "Human" : sl.name;
            else if (sl.kind==net::LobbySlot::Kind::AI) who+="AI ("+sl.profile+")";
            else if (sl.kind==net::LobbySlot::Kind::Open) who+="Open (Waiting...)";
            else who+="Closed";
            if (isHost && i>0) {
                std::string kid="lobby.kind."+std::to_string(i);
                hits_.push_back({kid,ox,oy,ow*.42f,rh-3});
            }
            cv.text(ox+U*.15f,oy+(rh-U*.32f*1.2f)/2,who,U*.32f,sl.kind==net::LobbySlot::Kind::Human ? gold : parchment);
            bool canEdit=isHost || int(i)==lan_->localSlot();
            float clx=ox+ow*.45f, clw=ow*.26f;
            if (canEdit && sl.kind!=net::LobbySlot::Kind::Closed) hits_.push_back({"lobby.clan."+std::to_string(i),clx,oy,clw,rh-3});
            cv.frame(clx,oy+2,clw,rh-7,1.2f*density_,{.78f,.62f,.32f,.85f});
            const char* cn=clanNames[clanIndex(sl.clan)];
            cv.text(clx+(clw-cv.measure(cn,U*.3f))/2,oy+(rh-U*.3f*1.2f)/2,cn,U*.3f,gold);
            float tx=ox+ow*.74f, tw2=ow*.24f;
            if (canEdit && sl.kind!=net::LobbySlot::Kind::Closed) hits_.push_back({"lobby.team."+std::to_string(i),tx,oy,tw2,rh-3});
            cv.frame(tx,oy+2,tw2,rh-7,1.2f*density_,{.55f,.78f,.95f,.85f});
            std::string ts="Team "+std::to_string(sl.team+1);
            cv.text(tx+(tw2-cv.measure(ts,U*.3f))/2,oy+(rh-U*.3f*1.2f)/2,ts,U*.3f,parchment);
            oy+=rh;
        }
    }
    float bw=std::min(U*5.2f,W*.24f);
    hits_.push_back({"lobby.leave",L,B-barH,bw,barH});
    chrome_.plate(cv,L,B-barH,bw,barH,"Leave Lobby",U*.44f,pressed_=="lobby.leave");
    if (isHost) {
        hits_.push_back({"lobby.start",R-bw*1.2f,B-barH,bw*1.2f,barH});
        chrome_.plate(cv,R-bw*1.2f,B-barH,bw*1.2f,barH,"Begin Battle",U*.46f,pressed_=="lobby.start",true,true);
    }
}

void Menu::drawOptions(const MenuChoice& c) {
    auto& cv=*canvas_;
    float W=float(w_), H=float(h_), U=u();
    chrome_.background(cv,W,H,clock_);
    float L=float(insets_[0])+U*.3f, R=W-float(insets_[2])-U*.3f, T=float(insets_[1])+U*.22f, B=H-float(insets_[3])-U*.22f;
    chrome_.logo(cv,L,T,U*4.0f,U*.95f);
    cv.text(L+U*4.3f,T+U*.16f,"Options",U*.52f,gold);
    float pw=std::min(R-L,U*13.f), ph=std::min(B-T-U*2.5f,U*7.5f), px=(W-pw)/2, py=T+U*1.3f;
    chrome_.panel(cv,px,py,pw,ph,density_);
    float pad=U*.4f, ox=px+pad, ow=pw-2*pad, oy=py+pad;
    auto selector=[&](const std::string& cap,const std::string& val,const std::string& id) {
        float rh=U*.85f, as=rh;
        cv.text(ox,oy+(rh-U*.38f*1.2f)/2,cap,U*.38f,parchment);
        float ax=ox+ow*.45f, vw=ow*.55f-2*as;
        hits_.push_back({id+".prev",ax,oy,as,rh}); chrome_.arrow(cv,ax,oy,as,false);
        cv.rect(ax+as,oy+rh*.12f,vw,rh*.76f,{0,0,0,.45f});
        cv.text(ax+as+(vw-cv.measure(val,U*.38f))/2,oy+(rh-U*.38f*1.2f)/2,val,U*.38f,gold);
        hits_.push_back({id+".next",ax+as+vw,oy,as,rh}); chrome_.arrow(cv,ax+as+vw,oy,as,true);
        oy+=rh+U*.24f;
    };
    selector("HUD Scale",std::to_string(c.hud)+"%","hud");
    selector("Game Speed",std::to_string(c.speed)+"x","speed");
    float cs=U*.76f;
    auto check=[&](const std::string& t,bool on,const std::string& id) {
        hits_.push_back({id,ox,oy,ow,cs});
        chrome_.check(cv,ox,oy,cs,on);
        cv.text(ox+cs+U*.2f,oy+(cs-U*.36f*1.2f)/2,t,U*.36f,parchment);
        oy+=cs+U*.24f;
    };
    check("Left-handed HUD layout (minimap right, commands left)",c.left,"left");
    check("Two-finger twist rotates camera",c.twist,"twist");
    check("Fog of War enabled",c.fogOfWar,"fog.next");
    float bw=std::min(U*5.2f,W*.24f), barH=U*1.05f;
    hits_.push_back({"setup.back",L,B-barH,bw,barH});
    chrome_.plate(cv,L,B-barH,bw,barH,"Back",U*.46f,pressed_=="setup.back");
}

bool Menu::tap(const std::string& id,MenuChoice& c,bool& start,bool& quit) {
    logInfo("menu_tap id=%s",id.c_str());
    if (id=="title.skirmish") { screen_=Screen::Setup; c.mode=MenuChoice::Mode::Skirmish; return true; }
    if (id=="title.campaign") { screen_=Screen::Campaign; c.mode=MenuChoice::Mode::Campaign; scroll_=0; return true; }
    if (id=="title.lan") { screen_=Screen::Lan; discovery_.startListening(); lanStatus_.clear(); return true; }
    if (id=="title.options") { screen_=Screen::Options; return true; }
    if (id=="title.quit") { quit=true; return true; }
    if (id=="setup.back") { discovery_.stop(); screen_=Screen::Title; return true; }
    if (id=="setup.start") {
        ensureSlots(c);
        c.mode=MenuChoice::Mode::Skirmish;
        c.slots=skirmishSlots_;
        c.localPlayer=0;
        c.lan.reset();
        start=true;
        return true;
    }
    if (id=="camp.start") {
        const auto& list=campaignMissions(c.campaign);
        const MissionDef* m=findMission(c.missionId);
        if (!m || m->campaign!=c.campaign) m=&list.front();
        c.mode=MenuChoice::Mode::Campaign;
        c.missionId=m->id;
        c.map=m->mapFile;
        c.clan=m->playerClan; c.enemy=m->enemyClan; c.profile=m->enemyAiProfile;
        c.town=m->startingTown; c.army=m->startingArmy;
        c.slots.clear();
        c.slots.push_back({m->playerClan,false,0,0,"Hero"});
        for (int e=0;e<m->enemyCount;++e) c.slots.push_back({m->enemyClan,true,1,4+e,"Enemy "+std::to_string(e+1)});
        c.localPlayer=0;
        c.lan.reset();
        start=true;
        return true;
    }
    if (id.starts_with("camp.tab.")) {
        c.campaign=CampaignId(std::stoi(id.substr(9)));
        c.missionId=campaignMissions(c.campaign).front().id;
        scroll_=0;
        return true;
    }
    if (id=="lan.host") {
        ensureSlots(c);
        net::LobbyState lob;
        lob.hostName="Host"; lob.mapFile=c.map; lob.town=c.town; lob.army=c.army; lob.fogOfWar=c.fogOfWar;
        int maxP=players_.count(c.map) ? std::clamp(players_[c.map],2,8) : 4;
        for (int i=0;i<maxP;++i) {
            net::LobbySlot sl;
            sl.kind=i==0 ? net::LobbySlot::Kind::Human : (i==1 ? net::LobbySlot::Kind::Open : net::LobbySlot::Kind::Closed);
            sl.clan=clanCodes[i%4]; sl.team=i; sl.color=i;
            sl.name=i==0 ? "Host" : ""; sl.profile=c.profile; sl.ready=(i==0);
            lob.slots.push_back(sl);
        }
        lan_=std::make_shared<net::LanSession>();
        if (lan_->host(lob)) { screen_=Screen::LanLobby; lanStatus_.clear(); }
        else { lanStatus_=lan_->status(); lan_.reset(); }
        return true;
    }
    if (id.starts_with("lan.join.")) {
        size_t idx=size_t(std::stoi(id.substr(9)));
        if (idx<discovery_.games().size()) {
            const auto& g=discovery_.games()[idx];
            lan_=std::make_shared<net::LanSession>();
            if (lan_->join(g.hostIp,"Player",c.clan,g.port)) { screen_=Screen::LanLobby; lanStatus_.clear(); }
            else { lanStatus_=lan_->status(); lan_.reset(); }
        }
        return true;
    }
    if (id.starts_with("lan.key.")) {
        std::string k=id.substr(8);
        if (k=="<") { if (!directIp_.empty()) directIp_.pop_back(); }
        else if (directIp_.size()<15) directIp_+=k;
        return true;
    }
    if (id=="lan.direct") {
        lan_=std::make_shared<net::LanSession>();
        if (lan_->join(directIp_,"Player",c.clan)) { screen_=Screen::LanLobby; lanStatus_.clear(); }
        else { lanStatus_=lan_->status(); lan_.reset(); }
        return true;
    }
    if (id=="lobby.leave") {
        if (lan_) lan_->close();
        lan_.reset();
        screen_=Screen::Lan;
        return true;
    }
    if (id=="lobby.start" && lan_ && lan_->role()==net::LanSession::Role::Host) {
        auto seed=uint32_t(std::chrono::steady_clock::now().time_since_epoch().count()&0x7fffffff)|1;
        lan_->startMatch(seed);
        return true;
    }
    if (id.starts_with("lobby.kind.") && lan_ && lan_->role()==net::LanSession::Role::Host) {
        size_t i=size_t(std::stoi(id.substr(11)));
        auto& sl=lan_->mutableLobby().slots[i];
        if (sl.kind==net::LobbySlot::Kind::Open) sl.kind=net::LobbySlot::Kind::AI;
        else if (sl.kind==net::LobbySlot::Kind::AI) sl.kind=net::LobbySlot::Kind::Closed;
        else if (sl.kind==net::LobbySlot::Kind::Closed) sl.kind=net::LobbySlot::Kind::Open;
        lan_->syncLobby();
        return true;
    }
    if (id.starts_with("lobby.clan.") && lan_) {
        size_t i=size_t(std::stoi(id.substr(11)));
        auto& sl=lan_->mutableLobby().slots[i];
        sl.clan=clanCodes[(clanIndex(sl.clan)+1)%4];
        if (lan_->role()==net::LanSession::Role::Host) lan_->syncLobby();
        else lan_->sendClientPref(sl.clan,sl.team,true);
        return true;
    }
    if (id.starts_with("lobby.team.") && lan_) {
        size_t i=size_t(std::stoi(id.substr(11)));
        auto& sl=lan_->mutableLobby().slots[i];
        sl.team=(sl.team+1)%4;
        if (lan_->role()==net::LanSession::Role::Host) lan_->syncLobby();
        else lan_->sendClientPref(sl.clan,sl.team,true);
        return true;
    }
    if (id.starts_with("clan.")) { c.clan=clanCodes[std::stoi(id.substr(5))]; return true; }
    if (id.starts_with("enemy.")) { c.enemy=clanCodes[std::stoi(id.substr(6))]; return true; }
    if (id=="pcount.prev") { playerCount_=std::max(2,playerCount_-1); return true; }
    if (id=="pcount.next") { int maxP=players_.count(c.map) ? std::clamp(players_[c.map],2,8) : 8; playerCount_=std::min(maxP,playerCount_+1); return true; }
    if (id=="town.prev" || id=="town.next") { c.town=(c.town+(id=="town.next" ? 1 : 2))%3; return true; }
    if (id=="fog.prev" || id=="fog.next") { c.fogOfWar=!c.fogOfWar; return true; }
    if (id=="speed.prev") { c.speed=std::max(1,c.speed-1); return true; }
    if (id=="speed.next") { c.speed=std::min(3,c.speed+1); return true; }
    if (id.starts_with("slotclan.")) {
        size_t i=size_t(std::stoi(id.substr(9)));
        if (i<skirmishSlots_.size()) {
            skirmishSlots_[i].clan=clanCodes[(clanIndex(skirmishSlots_[i].clan)+1)%4];
            if (i==0) c.clan=skirmishSlots_[0].clan;
            if (i==1) c.enemy=skirmishSlots_[1].clan;
        }
        return true;
    }
    if (id.starts_with("slotteam.")) {
        size_t i=size_t(std::stoi(id.substr(9)));
        if (i<skirmishSlots_.size()) skirmishSlots_[i].team=(skirmishSlots_[i].team+1)%4;
        return true;
    }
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
    const char* names[]={"title","setup","campaign","lan","lobby","options"};
    logInfo("menu_layout screen=%s hits=%zu",names[int(screen_)],hits_.size());
    for (auto& h : hits_) logInfo("menu_hit id=%s x=%.0f y=%.0f w=%.0f h=%.0f",h.id.c_str(),h.x,h.y,h.w,h.h);
}

bool Menu::run(MenuChoice& c,bool atSetup) {
    screen_=atSetup ? Screen::Setup : Screen::Title;
    if (std::find(maps_.begin(),maps_.end(),c.map)==maps_.end() && !maps_.empty()) c.map=maps_.front();
    if (auto it=std::find(maps_.begin(),maps_.end(),c.map); it!=maps_.end()) scroll_=std::max(0.f,float(it-maps_.begin()-2)*u()*.76f);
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
                if (screen_==Screen::LanLobby) { if (lan_) lan_->close(); lan_.reset(); screen_=Screen::Lan; }
                else if (screen_!=Screen::Title) { discovery_.stop(); screen_=Screen::Title; }
                else return false;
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
                bool isList=(hit=="list" || hit=="camp.list");
                pressed_=isList ? "" : hit;
                if (isList) { dragging_=true; dragStart_=py; scrollStart_=scroll_; }
            } else if (motion) {
                auto it=touches.find(fid);
                if (it==touches.end()) continue;
                if (std::hypot(px-it->second.x,py-it->second.y)>10*density_) { it->second.moved=true; if (it->second.hit!="list" && it->second.hit!="camp.list") pressed_.clear(); }
                if (dragging_ && (it->second.hit=="list" || it->second.hit=="camp.list")) scroll_=scrollStart_-(py-dragStart_);
            } else if (up) {
                auto it=touches.find(fid);
                if (it==touches.end()) continue;
                Touch t=it->second;
                touches.erase(it);
                pressed_.clear(); dragging_=false;
                if (t.moved) continue;
                if (t.hit=="list") {
                    for (auto& h : hits_) if (h.id=="list" && h.contains(px,py)) {
                        int row=int((py-h.y+scroll_)/(u()*.76f));
                        if (row>=0 && row<int(maps_.size())) { c.map=maps_[size_t(row)]; logInfo("menu_tap id=map value=%s",c.map.c_str()); }
                    }
                } else if (t.hit=="camp.list") {
                    for (auto& h : hits_) if (h.id=="camp.list" && h.contains(px,py)) {
                        int row=int((py-h.y+scroll_)/(u()*.76f));
                        const auto& list=campaignMissions(c.campaign);
                        if (row>=0 && row<int(list.size())) { c.missionId=list[size_t(row)].id; }
                    }
                } else if (!t.hit.empty()) {
                    bool inside=false;
                    for (auto& h : hits_) if (h.id==t.hit && h.contains(px,py)) inside=true;
                    if (inside) tap(t.hit,c,start,quit);
                }
            }
        }
        // Poll LAN discovery & active LAN lobby
        auto now=std::chrono::steady_clock::now();
        float dt=std::min(.1f,std::chrono::duration<float>(now-previous).count());
        clock_+=dt; previous=now;
        uint64_t nowMs=uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count());
        if (screen_==Screen::Lan) discovery_.poll(nowMs);
        if (screen_==Screen::LanLobby && lan_) {
            lan_->poll();
            if (lan_->role()==net::LanSession::Role::Host && clock_-lastBroadcast_>=1.f) {
                lastBroadcast_=clock_;
                discovery_.broadcast(lan_->lobby());
            }
            if (lan_->lobby().started) {
                const auto& lob=lan_->lobby();
                c.mode=MenuChoice::Mode::Lan;
                c.map=lob.mapFile; c.town=lob.town; c.army=lob.army; c.fogOfWar=lob.fogOfWar;
                c.slots.clear();
                int localMapped=0;
                for (size_t i=0;i<lob.slots.size();++i) {
                    const auto& sl=lob.slots[i];
                    if (sl.kind==net::LobbySlot::Kind::Closed || sl.kind==net::LobbySlot::Kind::Open) continue;
                    if (int(i)==lan_->localSlot()) localMapped=int(c.slots.size());
                    c.slots.push_back({sl.clan,sl.kind==net::LobbySlot::Kind::AI,sl.team,sl.color,sl.name});
                }
                if (c.slots.size()<2) { c.slots.push_back({3,true,1,4,"AI"}); }
                c.localPlayer=localMapped;
                c.clan=c.slots[size_t(localMapped)].clan;
                c.lan=lan_;
                start=true;
            }
        }
        if (quit) return false;
        if (start) { discovery_.stop(); logInfo("menu_start mode=%d map=%s players=%zu hud=%d",int(c.mode),c.map.c_str(),c.slots.size(),c.hud); return true; }
        glViewport(0,0,w_,h_);
        glClearColor(0,0,0,1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        hits_.clear();
        canvas_->begin(w_,h_);
        if (screen_==Screen::Title) drawTitle();
        else if (screen_==Screen::Setup) drawSetup(c);
        else if (screen_==Screen::Campaign) drawCampaign(c);
        else if (screen_==Screen::Lan) drawLan(c);
        else if (screen_==Screen::LanLobby) drawLanLobby(c);
        else drawOptions(c);
        canvas_->end();
        SDL_GL_SwapWindow(window_);
        logLayout();
    }
}

void Menu::loading(const std::string& map,const std::string& detail,float progress) {
    auto& cv=*canvas_;
    float W=float(w_), H=float(h_), U=u();
    glViewport(0,0,w_,h_);
    glClearColor(0,0,0,1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    cv.begin(w_,h_);
    chrome_.background(cv,W,H,clock_);
    chrome_.logo(cv,W*.25f,H*.08f,W*.5f,H*.26f);
    float pw=std::min(W*.55f,U*13), ph=U*3.1f, px=(W-pw)/2, py=H*.52f;
    chrome_.panel(cv,px,py,pw,ph,density_);
    std::string t="Preparing "+mapTitle(map);
    float fs=U*.46f;
    cv.text(px+(pw-cv.measure(t,fs))/2,py+U*.4f,t,fs,gold);
    chrome_.loadingBar(cv,px+U*.6f,py+U*1.2f,pw-U*1.2f,U*.72f,progress);
    cv.text(px+(pw-cv.measure(detail,U*.3f))/2,py+U*2.15f,detail,U*.3f,parchment);
    cv.end();
    SDL_GL_SwapWindow(window_);
}
}
