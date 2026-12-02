#include "menu.hpp"
#include "skirmish_save.hpp"
#include "audio.hpp"
#include "mobile.hpp"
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
const char* diffLabel(int d) { return d==0 ? "Easy" : d==2 ? "Hard" : "Normal"; }
// Draws text scaled cleanly to fit within maxW (and vertically centered inside boxH when boxH > 0), preventing any overlap.
void fitText(Canvas& cv,float x,float y,float maxW,float boxH,const std::string& s,float maxFs,Rgba col,bool center=false) {
    if (s.empty() || maxW<4.f) return;
    float fs=boxH>0 ? std::min(maxFs,boxH*0.64f) : maxFs;
    float minFs=std::max(8.f,maxFs*0.42f);
    while (fs>minFs && cv.measure(s,fs)>maxW) fs*=0.92f;
    fs*=std::min(1.f,maxW/std::max(1.f,cv.measure(s,fs)));
    float tw=cv.measure(s,fs);
    float tx=center ? x+(maxW-tw)*0.5f : x;
    float ty=boxH>0 ? y+(boxH-fs*1.15f)*0.5f : y;
    cv.text(tx,ty,s,fs,col);
}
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
    loadGraphics();
    try {
        levels_=std::make_unique<Archive>(os.open("Levels/Levels_Multi.H2O"));
        for (auto& m : levels_->list()) {
            auto c=canonical(m.path);
            if (c.ends_with(".bre") || c.ends_with(".sam")) maps_.push_back(m.path);
        }
        std::sort(maps_.begin(),maps_.end(),[](auto& a,auto& b){ return lower(mapTitle(a))<lower(mapTitle(b)); });
    } catch (const std::exception& e) { logWarn("menu_maps reason=%s",e.what()); }
    try {
        singleLevels_=std::make_unique<Archive>(os.open("Levels/Levels_Single.H2O"));
        auto chapters=parseMissionScripts(missionAsset("missions/chapters.mission"));
        Rules rules(os.open("Battle Realms.xlsx"));
        resolveChapterText(chapters,rules,[&](const std::string& path){return os.open(path);});
        *missions_=std::move(chapters);
    } catch (const std::exception& e) { missionStatus_=e.what(); logWarn("chapter_definitions %s",e.what()); }
    try {
        auto ops=parseMissionScripts(missionAsset("missions/operations.mission"));
        missions_->insert(missions_->end(),ops.begin(),ops.end());
    }
    catch (const std::exception& e) { missionStatus_=e.what(); logWarn("mission_definitions %s",e.what()); }
    try {
        for (auto& n : os.list("AIProfiles")) if (n.ends_with(".ini")) profiles_.push_back(n.substr(0,n.size()-4));
        std::sort(profiles_.begin(),profiles_.end());
    } catch (const std::exception& e) { logWarn("menu_profiles reason=%s",e.what()); }
    if (profiles_.empty()) profiles_={"kenji","shinja"};
    logInfo("menu_ready maps=%zu profiles=%zu art=%d",maps_.size(),profiles_.size(),int(bool(skin_)));
}
Menu::~Menu() { discovery_.stop(); }
void Menu::loadGraphics() {
    skin_.reset(); chrome_={}; crests_={}; previews_.clear(); canvas_.reset();
    constexpr int cellW=40, cellH=56;
    canvas_=std::make_unique<Canvas>(cellW,cellH,os_.glyphs(cellW,cellH),os_.advances(cellH));
    try {
        skin_=std::make_unique<Skin>(os_.open("Interface/Interface.H2O"),*canvas_,0);
        chrome_.load(*skin_);
        chrome_.loadEmblem(*skin_);
        logInfo("menu_emblem yin_triangles=%zu yang_triangles=%zu ring_triangles=%zu cursor_frames=%zu",
                chrome_.menuYin.indices.size()/3,chrome_.menuYang.indices.size()/3,chrome_.menuRing.indices.size()/3,chrome_.menuCursor.frames.size());
        try {
            EffectLibrary effects(os_.open("Effects/Effects.H2O"),os_.open("Textures/Textures.H2O"));
            chrome_.loadAmbient(*skin_,effects);
            for (const auto& warning:effects.warnings) logWarn("menu_effect %s",warning.c_str());
        } catch (const std::exception& e) { logWarn("menu_effect %s",e.what()); }
        logInfo("menu_sequences glow=%zu spark=%zu flame=%zu",chrome_.ambientGlow.frames.size(),chrome_.ambientSpark.frames.size(),chrome_.ambientFlame.frames.size());
        for (int i=0;i<4;++i) crests_[size_t(i)]=skin_->get(std::string("Console_Chat_")+clanNames[i]);
        for (auto& w:skin_->warnings) logWarn("menu_art_warning %s",w.c_str());
    } catch (const std::exception& e) { logWarn("menu_art fallback=flat reason=%s",e.what()); skin_.reset(); }
}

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
    float topSafe=safeT(), botSafe=H-safeB();
    float logoH=std::min(H*0.26f,U*3.1f);
    float L=safeL(), R=safeR();
    float sw=R-L, cx=(L+R)*.5f;
    chrome_.logo(cv,L+sw*.16f,topSafe+H*.02f,sw*.68f,logoH);
    const char* items[]={"Campaign","Skirmish","LAN Multiplayer","Options","Resume skirmish","Quit"};
    const char* ids[]={"title.campaign","title.skirmish","title.lan","title.options","title.resume","title.quit"};
    float startY=topSafe+logoH+H*.05f;
    float footFs=std::min(U*.25f,H*.028f);
    float availH=std::max(1.f,H-botSafe-footFs*2.2f-startY);
    float bw=std::min(sw*.38f,U*7.4f), bh=std::min(U*.96f,availH/7.f), gap=bh*.18f;
    float totalH=6*bh+5*gap;
    float x=cx-bw/2, y=startY+(availH-totalH)*0.4f;
    // Leave the central title, buttons and footer unchanged. The side
    // margin is wide enough for an independent, noninteractive emblem.
    float side=x-L;
    emblemBounds_={L+side*.5f,y+totalH*.5f,std::min(side*.37f,totalH*.40f)};
    chrome_.emblem(cv,emblemBounds_[0],emblemBounds_[1],emblemBounds_[2]);
    for (int i=0;i<6;++i) {
        hits_.push_back({ids[i],x,y,bw,bh});
        chrome_.plate(cv,x,y,bw,bh,items[i],std::min(U*.44f,bh*.46f),pressed_==ids[i],true,i==0 || i==1);
        y+=bh+gap;
    }
    std::string foot="Battle Realms: Zen Edition  -  Native ARM64 Port";
    fitText(cv,L+sw*.08f,H-botSafe-footFs*1.6f,sw*.84f,footFs*1.4f,foot,footFs,{.88f,.8f,.64f,.85f},true);
}

void Menu::drawSetup(const MenuChoice& c) {
    ensureSlots(c);
    auto& cv=*canvas_;
    float W=float(w_), H=float(h_), U=u();
    chrome_.background(cv,W,H,clock_);
    float L=safeL(), R=safeR(), T=safeT(), B=safeB();
    float headH=U*.86f;
    chrome_.logo(cv,L,T,U*3.6f,headH);
    fitText(cv,L+U*3.85f,T,R-(L+U*3.85f),headH,"Skirmish (2-8 Players)",U*.48f,gold);
    float top=T+headH+U*.18f, barH=std::min(U*.96f,(B-T)*.13f), bottom=B-barH-U*.18f;
    float gap=U*.32f, colW=(R-L-2*gap);
    float listW=colW*.28f, prevW=colW*.26f, optW=colW-listW-prevW;
    float x0=L, x1=x0+listW+gap, x2=x1+prevW+gap, ph=bottom-top;
    // --- Map list
    chrome_.panel(cv,x0,top,listW,ph,density_);
    float pad=U*.24f, hdrH=U*.42f, rowH=U*.72f, lx=x0+pad, ly=top+pad+hdrH, lw=listW-2*pad, lh=ph-2*pad-hdrH;
    fitText(cv,lx,top+pad*.4f,lw,hdrH,"Map",U*.36f,gold);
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
        if (ry>=ly && ry+rowH<=ly+lh) {
            fitText(cv,lx+U*.1f,ry,lw-U*.2f,rowH,mapTitle(maps_[i]),U*.32f,sel ? gold : parchment);
        }
    }
    if (content>lh) {
        float th=std::max(U*.6f,lh*lh/content), ty=ly+(lh-th)*scroll_/std::max(1.f,content-lh);
        cv.rect(x0+listW-pad*.45f,ty,U*.08f,th,{.95f,.8f,.45f,.75f});
    }
    // --- Preview + match rules (cleanly budgeted so preview & 3 selectors NEVER collide!)
    chrome_.panel(cv,x1,top,prevW,ph,density_);
    float mx=x1+pad, mw=prevW-2*pad;
    fitText(cv,mx,top+pad*.4f,mw,hdrH,"Battlefield",U*.36f,gold);
    float innerTop=top+pad+hdrH, innerH=ph-2*pad-hdrH;
    float ps=std::min(mw*.88f,innerH*.42f), px=x1+(prevW-ps)/2, py=innerTop;
    if (auto s=preview(c.map)) cv.image(s.tex,px,py,ps,ps,s.uv);
    else cv.rect(px,py,ps,ps,{0,0,0,.6f});
    cv.frame(px-2,py-2,ps+4,ps+4,2*density_,{.85f,.68f,.34f,1});
    float nameY=py+ps+U*.08f, nameH=std::min(U*.4f,innerH*.10f);
    fitText(cv,mx,nameY,mw,nameH,mapTitle(c.map),U*.32f,parchment,true);
    int maxP=players_.count(c.map) ? std::clamp(players_[c.map],2,8) : 2;
    float subY=nameY+nameH, subH=std::min(U*.32f,innerH*.08f);
    fitText(cv,mx,subY,mw,subH,std::to_string(maxP)+" start positions",U*.24f,dim,true);
    float my=subY+subH+U*.08f;
    float remH=std::max(U*1.2f,(top+ph-pad)-my);
    float mh=std::min(U*.60f,(remH-2*U*.06f)/3.f);
    auto miniSel=[&](const std::string& cap,const std::string& val,const std::string& id) {
        float as=std::min(mh,mw*.18f);
        float capW=mw*.38f;
        fitText(cv,mx,my,capW-4,mh,cap,U*.26f,parchment);
        float ax=mx+capW, vw=std::max(10.f,mw-capW-2*as);
        hits_.push_back({id+".prev",ax,my,as,mh}); chrome_.arrow(cv,ax,my,as,false);
        cv.rect(ax+as,my+mh*.08f,vw,mh*.84f,{0,0,0,.45f});
        fitText(cv,ax+as+2,my,vw-4,mh,val,U*.26f,gold,true);
        hits_.push_back({id+".next",ax+as+vw,my,as,mh}); chrome_.arrow(cv,ax+as+vw,my,as,true);
        my+=mh+U*.06f;
    };
    miniSel("Players",std::to_string(playerCount_)+"/"+std::to_string(maxP),"pcount");
    miniSel("Town",townLabel(c.town),"town");
    miniSel("Fog",c.fogOfWar ? "On" : "Off","fog");

    // --- Players & Clans + AI Difficulty (cleanly budgeted inside optW x ph)
    chrome_.panel(cv,x2,top,optW,ph,density_);
    float ox=x2+pad, ow=optW-2*pad, oy=top+pad*.55f;
    float availRight=ph-pad*1.1f;
    float rowUnit=availRight/8.6f;
    auto label=[&](const std::string& t) {
        float lh2=rowUnit*0.52f;
        fitText(cv,ox,oy,ow,lh2,t,U*.32f,gold);
        oy+=lh2+rowUnit*0.06f;
    };
    auto cards=[&](const std::string& prefix,int chosen) {
        float cw=(ow-3*U*.12f)/4, ch=rowUnit*1.45f;
        for (int i=0;i<4;++i) {
            float cx=ox+float(i)*(cw+U*.12f);
            bool sel=clanIndex(chosen)==i;
            std::string id=prefix+std::to_string(i);
            hits_.push_back({id,cx,oy,cw,ch});
            cv.rect(cx,oy,cw,ch,sel ? Rgba{.42f,.24f,.07f,.92f} : Rgba{.05f,.045f,.04f,.78f});
            cv.frame(cx,oy,cw,ch,(sel ? 2.5f : 1.2f)*density_,sel ? Rgba{1,.84f,.4f,1} : Rgba{.7f,.56f,.3f,.8f});
            float cs=std::min(ch*.55f,cw*.72f);
            if (crests_[size_t(i)]) cv.image(crests_[size_t(i)].tex,cx+(cw-cs)/2,oy+ch*.07f,cs,cs,crests_[size_t(i)].uv,sel ? Rgba{1,1,1,1} : Rgba{.75f,.75f,.75f,.9f});
            fitText(cv,cx+2,oy+ch*.64f,cw-4,ch*.34f,clanNames[i],U*.26f,sel ? gold : parchment,true);
        }
        oy+=ch+rowUnit*.18f;
    };
    if (playerCount_==2) {
        label("Your clan (Team 1)"); cards("clan.",c.clan);
        label("Opponent clan (Team 2)"); cards("enemy.",c.enemy);
    } else {
        label("Players (tap Clan or Team)");
        float listH=rowUnit*3.65f;
        float rh=std::min(U*.62f,listH/float(playerCount_));
        for (int i=0;i<playerCount_;++i) {
            const auto& sl=skirmishSlots_[size_t(i)];
            cv.rect(ox,oy,ow,rh-2,i==0 ? Rgba{.28f,.18f,.06f,.72f} : Rgba{0,0,0,.35f});
            std::string nm=i==0 ? "P1 (You)" : ("P"+std::to_string(i+1)+" (AI)");
            fitText(cv,ox+U*.1f,oy,ow*.34f,rh-2,nm,U*.28f,i==0 ? gold : parchment);
            float clx=ox+ow*.36f, clw=ow*.34f;
            hits_.push_back({"slotclan."+std::to_string(i),clx,oy,clw,rh-2});
            cv.frame(clx,oy+1,clw,rh-4,1.2f*density_,{.75f,.6f,.32f,.85f});
            fitText(cv,clx+2,oy,clw-4,rh-2,clanNames[clanIndex(sl.clan)],U*.26f,gold,true);
            float tx=ox+ow*.73f, tw2=ow*.27f;
            hits_.push_back({"slotteam."+std::to_string(i),tx,oy,tw2,rh-2});
            cv.frame(tx,oy+1,tw2,rh-4,1.2f*density_,{.55f,.75f,.9f,.8f});
            fitText(cv,tx+2,oy,tw2-4,rh-2,"Team "+std::to_string(sl.team+1),U*.26f,parchment,true);
            oy+=rh;
        }
        oy+=rowUnit*.14f;
    }
    auto selector=[&](const std::string& caption,const std::string& value,const std::string& id) {
        float rh=rowUnit*.88f, cap=ow*.36f, as=std::min(rh,ow*.12f);
        fitText(cv,ox,oy,cap-4,rh,caption,U*.30f,parchment);
        float ax=ox+cap, vw=std::max(10.f,ow-cap-2*as);
        hits_.push_back({id+".prev",ax,oy,as,rh}); chrome_.arrow(cv,ax,oy,as,false);
        cv.rect(ax+as,oy+rh*.1f,vw,rh*.8f,{0,0,0,.45f});
        fitText(cv,ax+as+3,oy,vw-6,rh,value,U*.30f,gold,true);
        hits_.push_back({id+".next",ax+as+vw,oy,as,rh}); chrome_.arrow(cv,ax+as+vw,oy,as,true);
        oy+=rh+rowUnit*.12f;
    };
    selector("AI Difficulty",diffLabel(c.difficulty),"diff");
    std::string prof=c.profile;
    if (!prof.empty()) prof[0]=char(std::toupper(unsigned(prof[0])));
    selector("AI Profile",prof,"profile");
    selector("HUD Scale",std::to_string(c.hud)+"%","hud");
    float cs=std::min(rowUnit*.78f,U*.62f);
    auto check=[&](const std::string& t,bool on,const std::string& id,float cx,float cwidth) {
        hits_.push_back({id,cx,oy,cwidth,cs});
        chrome_.check(cv,cx,oy,cs,on);
        fitText(cv,cx+cs+U*.1f,oy,cwidth-cs-U*.14f,cs,t,U*.28f,parchment);
    };
    check("Left-handed",c.left,"left",ox,ow*.48f);
    check("Twist rotates",c.twist,"twist",ox+ow*.5f,ow*.5f);
    // --- Bottom bar (clamped summary text between Back and Begin Battle!)
    float bw=std::min(U*4.8f,W*.22f), startW=bw*1.18f;
    hits_.push_back({"setup.back",L,B-barH,bw,barH});
    chrome_.plate(cv,L,B-barH,bw,barH,"Back",U*.42f,pressed_=="setup.back");
    hits_.push_back({"setup.start",R-startW,B-barH,startW,barH});
    chrome_.plate(cv,R-startW,B-barH,startW,barH,"Begin Battle",U*.44f,pressed_=="setup.start",true,true);
    std::string vs=playerCount_==2
        ? (std::string(clanNames[clanIndex(c.clan)])+" vs "+clanNames[clanIndex(c.enemy)]+"  ("+diffLabel(c.difficulty)+")")
        : (std::to_string(playerCount_)+"P Battle  -  "+mapTitle(c.map)+" ("+diffLabel(c.difficulty)+")");
    float midL=L+bw+U*.2f, midW=std::max(10.f,(R-startW-U*.2f)-midL);
    fitText(cv,midL,B-barH,midW,barH,vs,U*.34f,parchment,true);
}

const MissionScript* Menu::chosenMission(const std::string& id) const {
    for (auto& m:*missions_) if (m.id==id) return &m;
    return missions_->empty() ? nullptr : &missions_->front();
}
bool Menu::startCampaign(MenuChoice& c,const std::string& id,bool resume) {
    const auto* m=chosenMission(id);
    if (!m || m->id!=id) return false;
    c.mode=MenuChoice::Mode::Campaign;
    c.missionId=m->id;
    c.missionScript=*m; c.resumeMission=resume; c.missions=missions_;
    c.map=m->mapFile;
    c.clan=m->playerClan; c.enemy=m->enemyClan; c.profile="shinja";
    c.slots.clear();
    c.slots.push_back({m->playerClan,false,0,0,"Player"});
    c.slots.push_back({m->enemyClan,false,1,4,"Hostile patrol"});
    c.localPlayer=0;
    c.lan.reset();
    return true;
}

std::span<const MissionScript> Menu::shelf(const std::string& section) const {
    auto first=std::find_if(missions_->begin(),missions_->end(),[&](const auto& m){return m.section==section;});
    auto last=std::find_if(first,missions_->end(),[&](const auto& m){return m.section!=section;});
    return {first,last};
}

void Menu::drawCampaign(const MenuChoice& c) {
    auto& cv=*canvas_;
    float W=float(w_), H=float(h_), U=u();
    chrome_.background(cv,W,H,clock_);
    float L=safeL(), R=safeR(), T=safeT(), B=safeB();
    float headH=U*.86f;
    chrome_.logo(cv,L,T,U*3.6f,headH);
    static constexpr std::array<const char*,5> tabs={"Tutorials","Dragon","Serpent","Wolf","Operations"};
    const MissionScript* chosen=chosenMission(c.missionId);
    float tabsX=L+U*3.85f, tabW=(R-tabsX)/tabs.size();
    for (size_t i=0;i<tabs.size();++i) {
        auto id=std::string("camp.tab.")+tabs[i];
        hits_.push_back({id,tabsX+i*tabW,T,tabW,headH});
        chrome_.plate(cv,tabsX+i*tabW,T,tabW-2,headH,tabs[i],U*.32f,pressed_==id,true,chosen && chosen->section==tabs[i]);
    }
    float top=T+headH+U*.20f, barH=std::min(U*.96f,(B-T)*.13f), bottom=B-barH-U*.16f, ph=bottom-top;
    float listW=(R-L)*.40f, gap=U*.22f, detX=L+listW+gap, detW=R-detX;
    if (!chosen) {
        fitText(cv,L+U*.3f,top,R-L-U*.6f,U*1.0f,missionStatus_.empty()?"No mission definitions":missionStatus_,U*.32f,parchment);
        hits_.push_back({"setup.back",L,B-barH,U*4.8f,barH});
        chrome_.plate(cv,L,B-barH,U*4.8f,barH,"Back",U*.42f,pressed_=="setup.back"); return;
    }
    // Chapter list
    auto missions=shelf(chosen->section);
    chrome_.panel(cv,L,top,listW,ph,density_);
    float pad=U*.24f, rowH=U*.72f, lx=L+pad, ly=top+pad, lw=listW-2*pad, lh=ph-2*pad;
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
            std::string label=missions[i].title+(completedMissions_.contains(missions[i].id)?"  [Complete]":!unlocked(missions[i])?"  [Locked]":savedMissions_.contains(missions[i].id)?"  [Saved]":"");
            fitText(cv,lx+U*.1f,ry,lw-U*.2f,rowH,label,U*.30f,!unlocked(missions[i]) ? dim : sel ? gold : parchment);
        }
    }
    // Mission preview + story briefing
    chrome_.panel(cv,detX,top,detW,ph,density_);
    float px=detX+pad, py=top+pad, pw=detW-2*pad;
    float ps=std::min(pw*.38f,ph*.46f);
    if (auto s=preview(chosen->mapFile,!chosen->heroType.empty())) cv.image(s.tex,px,py,ps,ps,s.uv);
    else cv.rect(px,py,ps,ps,{0,0,0,.6f});
    cv.frame(px-2,py-2,ps+4,ps+4,2*density_,{.85f,.68f,.34f,1});
    float tx=px+ps+U*.24f, tw=detX+detW-pad-tx;
    fitText(cv,tx,py,tw,U*.45f,chosen->title,U*.36f,gold);
    std::string meta=std::string("Clan: ")+clanNames[clanIndex(chosen->playerClan)]+" vs "+clanNames[clanIndex(chosen->enemyClan)];
    fitText(cv,tx,py+U*.46f,tw,U*.36f,meta,U*.26f,parchment);
    auto drawWrapped=[&](const std::string& text,float x,float y,float maxW,float maxY,float fs,Rgba col) -> float {
        std::string line, word;
        auto flush=[&]{ if (!line.empty() && y+fs<=maxY) { cv.text(x,y,line,fs,col); y+=fs*1.28f; line.clear(); } else line.clear(); };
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
    float objTop=top+ph-pad-U*1.15f;
    drawWrapped(chosen->briefing,tx,py+U*.90f,tw,objTop-U*.08f,U*.26f,parchment);
    float oy=std::max(py+ps+U*.15f,objTop);
    fitText(cv,px,oy,pw,U*.34f,"Objective:",U*.30f,gold);
    std::string objective;
    for (auto& o:chosen->objectives) if (o.category==ObjectiveClass::Primary) { if (!objective.empty()) objective+="; "; objective+=o.text; }
    drawWrapped(objective,px,oy+U*.36f,pw,top+ph-pad*.6f,U*.26f,{.88f,1,.78f,1});
    // Bottom bar
    float bw=std::min(U*4.8f,W*.22f);
    hits_.push_back({"setup.back",L,B-barH,bw,barH});
    chrome_.plate(cv,L,B-barH,bw,barH,"Back",U*.42f,pressed_=="setup.back");
    if (unlocked(*chosen)) {
        hits_.push_back({"camp.start",R-bw*1.25f,B-barH,bw*1.25f,barH});
        if (savedMissions_.contains(chosen->id)) {
            hits_.push_back({"camp.resume",R-bw*2.4f-U*.14f,B-barH,bw*1.15f,barH});
            chrome_.plate(cv,R-bw*2.4f-U*.14f,B-barH,bw*1.15f,barH,"Resume saved",U*.36f,pressed_=="camp.resume");
        }
    }
    chrome_.plate(cv,R-bw*1.25f,B-barH,bw*1.25f,barH,unlocked(*chosen)?"Begin Mission":"Locked",U*.42f,pressed_=="camp.start",unlocked(*chosen),true);
    if (!missionStatus_.empty()) {
        float left=L+bw+U*.15f, right=R-bw*(savedMissions_.contains(chosen->id)?2.4f:1.25f)-U*.23f;
        if (right>left) fitText(cv,left,B-barH,right-left,barH,missionStatus_,U*.25f,{1,.55f,.38f,1});
    }
}

void Menu::drawLan(const MenuChoice& c) {
    auto& cv=*canvas_;
    float W=float(w_), H=float(h_), U=u();
    chrome_.background(cv,W,H,clock_);
    float L=safeL(), R=safeR(), T=safeT(), B=safeB();
    float headH=U*.86f;
    chrome_.logo(cv,L,T,U*3.6f,headH);
    fitText(cv,L+U*3.85f,T,R-(L+U*3.85f),headH,"LAN Multiplayer (Wi-Fi / Hotspot)",U*.44f,gold);
    float top=T+headH+U*.18f, barH=std::min(U*.96f,(B-T)*.13f), bottom=B-barH-U*.18f, ph=bottom-top;
    float leftW=(R-L)*.52f, gap=U*.24f, rightX=L+leftW+gap, rightW=R-rightX;
    // Left panel: Auto-discovered LAN games on local Wi-Fi
    chrome_.panel(cv,L,top,leftW,ph,density_);
    float pad=U*.26f, lw=leftW-2*pad;
    fitText(cv,L+pad,top+pad*.5f,lw,U*.42f,"Local Games Found (UDP Discovery)",U*.32f,gold);
    fitText(cv,L+pad,top+pad*.5f+U*.44f,lw,U*.34f,"Your IP: "+net::LanSession::localIpAddress(),U*.26f,dim);
    const auto& games=discovery_.games();
    float gy=top+pad+U*.86f;
    if (games.empty()) {
        fitText(cv,L+pad,gy+U*.2f,lw,U*.42f,"Listening for LAN hosts on Wi-Fi...",U*.29f,parchment);
        fitText(cv,L+pad,gy+U*.68f,lw,U*.38f,"Tap 'Host LAN Game' on one phone, then join here.",U*.25f,dim);
    } else {
        float rh=std::min(U*.86f,(top+ph-pad-gy)/float(std::min<size_t>(6,games.size()))-U*.1f);
        for (size_t i=0;i<games.size() && i<6;++i) {
            const auto& g=games[i];
            std::string id="lan.join."+std::to_string(i);
            hits_.push_back({id,L+pad,gy,lw,rh});
            chrome_.plate(cv,L+pad,gy,lw,rh,
                          g.hostName+" - "+mapTitle(g.mapFile)+" ("+std::to_string(g.players)+"/"+std::to_string(g.maxPlayers)+")",
                          U*.28f,pressed_==id,true,true);
            gy+=rh+U*.1f;
        }
    }
    // Right panel: Host button + Direct IP keypad (budgeted cleanly inside ph)
    chrome_.panel(cv,rightX,top,rightW,ph,density_);
    float rx=rightX+pad, rw=rightW-2*pad, ry=top+pad*.6f;
    float hostH=std::min(U*.88f,ph*.16f);
    hits_.push_back({"lan.host",rx,ry,rw,hostH});
    chrome_.plate(cv,rx,ry,rw,hostH,"Host LAN Game",U*.38f,pressed_=="lan.host",true,true);
    ry+=hostH+U*.16f;
    fitText(cv,rx,ry,rw,U*.34f,"Or Join by Direct IP:",U*.28f,gold);
    ry+=U*.36f;
    float ipH=std::min(U*.62f,ph*.11f);
    cv.rect(rx,ry,rw,ipH,{0,0,0,.6f}); cv.frame(rx,ry,rw,ipH,1.5f*density_,gold);
    fitText(cv,rx+U*.15f,ry,rw-U*.3f,ipH,directIp_,U*.34f,parchment);
    ry+=ipH+U*.12f;
    float joinH=std::min(U*.76f,ph*.14f);
    float keysAvail=std::max(U*1.4f,(top+ph-pad*.7f)-joinH-U*.12f-ry);
    const char* keys[]={"1","2","3","4","5","6","7","8","9",".","0","<"};
    float kw=(rw-3*U*.08f)/4, kh=std::min(U*.66f,(keysAvail-2*U*.06f)/3.f);
    for (int i=0;i<12;++i) {
        float kx=rx+float(i%4)*(kw+U*.08f), ky=ry+float(i/4)*(kh+U*.06f);
        std::string kid=std::string("lan.key.")+keys[i];
        hits_.push_back({kid,kx,ky,kw,kh});
        chrome_.plate(cv,kx,ky,kw,kh,keys[i],std::min(U*.32f,kh*.55f),pressed_==kid);
    }
    float jy=ry+3*kh+2*U*.06f+U*.12f;
    hits_.push_back({"lan.direct",rx,jy,rw,joinH});
    chrome_.plate(cv,rx,jy,rw,joinH,"Join IP",U*.36f,pressed_=="lan.direct");
    float bw=std::min(U*4.8f,W*.22f);
    if (!lanStatus_.empty()) fitText(cv,L+bw+U*.25f,B-barH,R-(L+bw+U*.25f),barH,lanStatus_,U*.28f,{1,.75f,.5f,1});
    hits_.push_back({"setup.back",L,B-barH,bw,barH});
    chrome_.plate(cv,L,B-barH,bw,barH,"Back",U*.42f,pressed_=="setup.back");
}

void Menu::drawLanLobby(const MenuChoice& c) {
    auto& cv=*canvas_;
    float W=float(w_), H=float(h_), U=u();
    chrome_.background(cv,W,H,clock_);
    float L=safeL(), R=safeR(), T=safeT(), B=safeB();
    float headH=U*.86f;
    chrome_.logo(cv,L,T,U*3.6f,headH);
    bool isHost=lan_ && lan_->role()==net::LanSession::Role::Host;
    fitText(cv,L+U*3.85f,T,R-(L+U*3.85f),headH,isHost ? "LAN Lobby (Host)" : "LAN Lobby (Joined)",U*.46f,gold);
    float top=T+headH+U*.18f, barH=std::min(U*.96f,(B-T)*.13f), bottom=B-barH-U*.18f, ph=bottom-top;
    chrome_.panel(cv,L,top,R-L,ph,density_);
    float pad=U*.28f, ox=L+pad, oy=top+pad*.55f, ow=R-L-2*pad;
    if (lan_) {
        const auto& lob=lan_->lobby();
        fitText(cv,ox,oy,ow,U*.42f,lan_->status()+"  |  Map: "+mapTitle(lob.mapFile),U*.30f,parchment);
        oy+=U*.52f;
        float rh=std::min(U*.72f,(top+ph-pad-oy)/float(std::max<size_t>(2,lob.slots.size())));
        for (size_t i=0;i<lob.slots.size();++i) {
            const auto& sl=lob.slots[i];
            cv.rect(ox,oy,ow,rh-3,int(i)==lan_->localSlot() ? Rgba{.32f,.22f,.08f,.8f} : Rgba{0,0,0,.38f});
            std::string who="Slot "+std::to_string(i+1)+": ";
            if (sl.kind==net::LobbySlot::Kind::Human) who+=sl.name.empty() ? "Human" : sl.name;
            else if (sl.kind==net::LobbySlot::Kind::AI) who+="AI ("+sl.profile+")";
            else if (sl.kind==net::LobbySlot::Kind::Open) who+="Open (Waiting...)";
            else who+="Closed";
            if (isHost && i>0) hits_.push_back({"lobby.kind."+std::to_string(i),ox,oy,ow*.42f,rh-3});
            fitText(cv,ox+U*.12f,oy,ow*.40f,rh-3,who,U*.28f,sl.kind==net::LobbySlot::Kind::Human ? gold : parchment);
            bool canEdit=isHost || int(i)==lan_->localSlot();
            float clx=ox+ow*.45f, clw=ow*.26f;
            if (canEdit && sl.kind!=net::LobbySlot::Kind::Closed) hits_.push_back({"lobby.clan."+std::to_string(i),clx,oy,clw,rh-3});
            cv.frame(clx,oy+2,clw,rh-7,1.2f*density_,{.78f,.62f,.32f,.85f});
            fitText(cv,clx+2,oy,clw-4,rh-3,clanNames[clanIndex(sl.clan)],U*.28f,gold,true);
            float tx=ox+ow*.74f, tw2=ow*.24f;
            if (canEdit && sl.kind!=net::LobbySlot::Kind::Closed) hits_.push_back({"lobby.team."+std::to_string(i),tx,oy,tw2,rh-3});
            cv.frame(tx,oy+2,tw2,rh-7,1.2f*density_,{.55f,.78f,.95f,.85f});
            fitText(cv,tx+2,oy,tw2-4,rh-3,"Team "+std::to_string(sl.team+1),U*.28f,parchment,true);
            oy+=rh;
        }
    }
    float bw=std::min(U*4.8f,W*.22f);
    hits_.push_back({"lobby.leave",L,B-barH,bw,barH});
    chrome_.plate(cv,L,B-barH,bw,barH,"Leave Lobby",U*.40f,pressed_=="lobby.leave");
    if (isHost) {
        hits_.push_back({"lobby.start",R-bw*1.2f,B-barH,bw*1.2f,barH});
        chrome_.plate(cv,R-bw*1.2f,B-barH,bw*1.2f,barH,"Begin Battle",U*.42f,pressed_=="lobby.start",true,true);
    }
}

void Menu::drawOptions(const MenuChoice& c) {
    auto& cv=*canvas_;
    float W=float(w_), H=float(h_), U=u();
    chrome_.background(cv,W,H,clock_);
    float L=safeL(), R=safeR(), T=safeT(), B=safeB();
    float headH=U*.86f, barH=std::min(U*.96f,(B-T)*.13f);
    chrome_.logo(cv,L,T,U*3.6f,headH);
    fitText(cv,L+U*3.85f,T,R-(L+U*3.85f),headH,"Options",U*.48f,gold);
    float py=T+headH+U*.22f;
    float pw=std::min(R-L,U*13.f), ph=std::min(B-barH-U*.22f-py,U*7.8f), px=(L+R-pw)/2;
    chrome_.panel(cv,px,py,pw,ph,density_);
    float pad=U*.34f, ox=px+pad, ow=pw-2*pad, oy=py+pad;
    float rowH=std::min(U*.78f,(ph-2*pad)/8.f), gap=rowH*0.18f;
    auto selector=[&](const std::string& cap,const std::string& val,const std::string& id) {
        float as=std::min(rowH,ow*.10f);
        fitText(cv,ox,oy,ow*.42f,rowH,cap,U*.34f,parchment);
        float ax=ox+ow*.44f, vw=std::max(10.f,ow*.56f-2*as);
        hits_.push_back({id+".prev",ax,oy,as,rowH}); chrome_.arrow(cv,ax,oy,as,false);
        cv.rect(ax+as,oy+rowH*.1f,vw,rowH*.8f,{0,0,0,.45f});
        fitText(cv,ax+as+3,oy,vw-6,rowH,val,U*.34f,gold,true);
        hits_.push_back({id+".next",ax+as+vw,oy,as,rowH}); chrome_.arrow(cv,ax+as+vw,oy,as,true);
        oy+=rowH+gap;
    };
    selector("AI Difficulty",diffLabel(c.difficulty),"diff");
    selector("HUD Scale",std::to_string(c.hud)+"%","hud");
    selector("Game Speed",std::to_string(c.speed)+"x","speed");
    float cs=rowH*.88f;
    auto check=[&](const std::string& t,bool on,const std::string& id) {
        hits_.push_back({id,ox,oy,ow,cs});
        chrome_.check(cv,ox,oy,cs,on);
        fitText(cv,ox+cs+U*.18f,oy,ow-cs-U*.22f,cs,t,U*.32f,parchment);
        oy+=cs+gap;
    };
    check("Left-handed HUD layout (minimap right, commands left)",c.left,"left");
    check("Two-finger twist rotates camera",c.twist,"twist");
    check("Invert Pan (push camera)",c.invertPan,"invertPan");
    check("Fog of War enabled",c.fogOfWar,"fog.next");
    float bw=std::min(U*4.8f,W*.22f);
    hits_.push_back({"setup.back",L,B-barH,bw,barH});
    chrome_.plate(cv,L,B-barH,bw,barH,"Back",U*.42f,pressed_=="setup.back");
}

bool Menu::tap(const std::string& id,MenuChoice& c,bool& start,bool& quit) {
    logInfo("menu_tap id=%s",id.c_str());
    c.skirmishResume.reset();
    if (id=="title.resume") {
        try {
            auto saved=decodeMissionSave(readMissionFile(privateStorage("skirmish.save")));
            auto cfg=skirmishConfig(saved);
            c.mode=MenuChoice::Mode::Skirmish; c.map=cfg.map; c.profile=cfg.profile;
            c.slots=cfg.setup.slots; c.clan=c.slots[0].clan; c.enemy=c.slots[1].clan;
            c.localPlayer=cfg.localPlayer; c.difficulty=cfg.difficulty; c.speed=cfg.speed;
            c.town=cfg.setup.town; c.army=cfg.setup.army; c.fogOfWar=cfg.setup.fogOfWar;
            c.skirmishResume=std::move(saved); c.lan.reset(); c.resumeMission=false; start=true;
        } catch (const std::exception& e) {
            logWarn("skirmish_resume_failed %s",e.what()); screen_=Screen::Setup; c.mode=MenuChoice::Mode::Skirmish;
        }
        return true;
    }
    if (id=="title.skirmish") { screen_=Screen::Setup; c.mode=MenuChoice::Mode::Skirmish; return true; }
    if (id.starts_with("camp.tab.")) {
        auto list=shelf(id.substr(9)); if (list.empty()) return false;
        c.missionId=list.front().id; scroll_=0; signature_.clear(); return true;
    }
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
    if (id=="camp.start" || id=="camp.resume") {
        const auto* m=chosenMission(c.missionId);
        if (!m || !unlocked(*m) || (id=="camp.resume" && !savedMissions_.contains(m->id))) return false;
        start=startCampaign(c,m->id,id=="camp.resume");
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
    if (id=="diff.prev") { c.difficulty=(c.difficulty+2)%3; return true; }
    if (id=="diff.next") { c.difficulty=(c.difficulty+1)%3; return true; }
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
    if (id=="invertPan") { c.invertPan=!c.invertPan; os_.saveSettings(c.hud,c.left,c.twist,c.invertPan); return true; }
    return false;
}

void Menu::logLayout(int hud) {
    std::string sig=std::to_string(int(screen_))+":"+std::to_string(hud);
    for (auto& h : hits_) sig+=h.id+":"+std::to_string(int(h.x))+","+std::to_string(int(h.y))+","+std::to_string(int(h.w))+","+std::to_string(int(h.h))+";";
    if (sig==signature_) return;
    signature_=sig;
    const char* names[]={"title","setup","campaign","lan","lobby","options"};
    logInfo("menu_layout screen=%s hits=%zu viewport=%dx%d insets=%d,%d,%d,%d hud=%d",names[int(screen_)],hits_.size(),w_,h_,insets_[0],insets_[1],insets_[2],insets_[3],hud);
    for (auto& h : hits_) logInfo("menu_hit id=%s x=%.0f y=%.0f w=%.0f h=%.0f",h.id.c_str(),h.x,h.y,h.w,h.h);
    if (screen_==Screen::Title)
        logInfo("menu_emblem_bounds cx=%.0f cy=%.0f radius=%.0f",emblemBounds_[0],emblemBounds_[1],emblemBounds_[2]);
}

bool Menu::run(MenuChoice& c,bool atSetup) {
    signature_.clear(); // A new menu visit must emit fresh hit-test geometry, even if unchanged.
    screen_=atSetup ? (c.mode==MenuChoice::Mode::Campaign ? Screen::Campaign : Screen::Setup) : Screen::Title;
    try {
        completedMissions_=readMissionProgress(missionStorage()); savedMissions_.clear();
        for (const auto& m:*missions_) {
            try {
                auto data=readMissionFile(missionStorage(m.id)); if (data.empty()) continue;
                auto s=decodeMissionSave(data);
                if (s.missionId==m.id && s.fingerprint==m.fingerprint) savedMissions_.insert(m.id);
            } catch (const std::exception& e) { logWarn("mission_save_ignored id=%s reason=%s",m.id.c_str(),e.what()); }
        }
    } catch (const std::exception& e) { missionStatus_=e.what(); logWarn("mission_progress reason=%s",e.what()); }
    if (std::find(maps_.begin(),maps_.end(),c.map)==maps_.end() && !maps_.empty()) c.map=maps_.front();
    if (auto it=std::find(maps_.begin(),maps_.end(),c.map); it!=maps_.end()) scroll_=std::max(0.f,float(it-maps_.begin()-2)*u()*.72f);
    os_.text("showStatus","");
    std::unique_ptr<Rules> audioRules;
    std::unique_ptr<Audio> menuAudio;
    int transitionCue=-1;
    try {
        audioRules=std::make_unique<Rules>(os_.open("Battle Realms.xlsx"));
        menuAudio=std::make_unique<Audio>(*audioRules,[&](const std::string& path){return os_.open(path);});
        try { menuAudio->setVolumes(MobileSettings::decode(readMissionFile(privateStorage("mobile-settings.txt"))).volume); }
        catch (const std::exception&) { /* default volume on first visit */ }
        for (const auto& [id,row]:audioRules->soundEvents)
            if (row.contains("Name") && canonical(row.text("Name"))=="menu_screen_spins_on") transitionCue=id;
    } catch (const std::exception& e) { logWarn("menu_audio_unavailable %s",e.what()); }
    auto cue=[&](const char* name) {
        if (!menuAudio || !menuAudio->ready()) return;
        int before=menuAudio->played();
        if (std::string_view(name)=="transition") menuAudio->effectEvent(transitionCue,.55f);
        else menuAudio->clanEffect(c.clan,std::string_view(name)=="press"?"SFXButtonPressed":"SFXButtonReleased");
        if (menuAudio->played()>before) logInfo("menu_audio cue=%s played=%d decoded=%d",name,menuAudio->played(),menuAudio->decoded());
    };
    MenuMotion motion;
    float pointerX=0,pointerY=0;
    std::string highlight;
    auto measuredScreen=screen_;
    float frameTime=0;
    int frames=0;
    cue("transition");
    auto previous=std::chrono::steady_clock::now();
    struct Touch { float x,y; bool moved; std::string hit; };
    std::map<SDL_FingerID,Touch> touches;
    bool active=true, reset=false;
    while (true) {
        bool start=false, quit=false;
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type==SDL_QUIT) return false;
            if (e.type==SDL_RENDER_DEVICE_RESET) { reset=true; continue; }
            if (e.type==SDL_APP_WILLENTERBACKGROUND || e.type==SDL_APP_DIDENTERBACKGROUND) {
                active=false; touches.clear(); pressed_.clear(); highlight.clear(); dragging_=false;
                motion.pointerOpacity=0;
                frameTime=0; frames=0;
                if (menuAudio) menuAudio->pause(true);
                continue;
            }
            if (e.type==SDL_APP_DIDENTERFOREGROUND) {
                active=true; previous=std::chrono::steady_clock::now(); insets_=os_.insets(); signature_.clear();
                SDL_GL_GetDrawableSize(window_,&w_,&h_);
                if (menuAudio) menuAudio->pause(false);
            }
            if (!active) continue;
            if (e.type==SDL_WINDOWEVENT && e.window.event==SDL_WINDOWEVENT_SIZE_CHANGED) { SDL_GL_GetDrawableSize(window_,&w_,&h_); insets_=os_.insets(); }
            if (e.type==SDL_KEYDOWN && (e.key.keysym.sym==SDLK_AC_BACK || e.key.keysym.sym==SDLK_ESCAPE)) {
                if (screen_==Screen::LanLobby) { if (lan_) lan_->close(); lan_.reset(); screen_=Screen::Lan; }
                else if (screen_!=Screen::Title) { discovery_.stop(); screen_=Screen::Title; }
                else return false;
                hits_.clear(); touches.clear(); pressed_.clear(); highlight.clear();
            }
            float px=0, py=0;
            bool down=false, up=false, moving=false;
            SDL_FingerID fid=0;
            if (e.type==SDL_FINGERDOWN || e.type==SDL_FINGERUP || e.type==SDL_FINGERMOTION) {
                px=e.tfinger.x*float(w_); py=e.tfinger.y*float(h_); fid=e.tfinger.fingerId;
                down=e.type==SDL_FINGERDOWN; up=e.type==SDL_FINGERUP; moving=e.type==SDL_FINGERMOTION;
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
                if (!pressed_.empty()) { highlight=pressed_; cue("press"); }
                pointerX=px; pointerY=py; motion.point();
                if (isList) { dragging_=true; dragStart_=py; scrollStart_=scroll_; }
            } else if (moving) {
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
                        int row=int((py-h.y+scroll_)/(u()*.72f));
                        if (row>=0 && row<int(maps_.size())) { c.map=maps_[size_t(row)]; cue("release"); logInfo("menu_tap id=map value=%s",c.map.c_str()); }
                    }
                } else if (t.hit=="camp.list") {
                    for (auto& h : hits_) if (h.id=="camp.list" && h.contains(px,py)) {
                        int row=int((py-h.y+scroll_)/(u()*.72f));
                        auto selected=chosenMission(c.missionId); if (!selected) continue;
                        auto list=shelf(selected->section);
                        if (row>=0 && row<int(list.size())) { c.missionId=list[size_t(row)].id; cue("release"); }
                    }
                } else if (!t.hit.empty()) {
                    bool inside=false;
                    for (auto& h : hits_) if (h.id==t.hit && h.contains(px,py)) inside=true;
                    if (inside) {
                        auto old=screen_;
                        if (tap(t.hit,c,start,quit)) cue("release");
                        if (screen_!=old) { hits_.clear(); touches.clear(); highlight.clear(); }
                    }
                }
            }
        }
        // Poll LAN discovery & active LAN lobby
        auto now=std::chrono::steady_clock::now();
        float elapsed=std::max(0.f,std::chrono::duration<float>(now-previous).count());
        float dt=std::min(.1f,elapsed);
        previous=now;
        if (active) clock_+=dt;
        if (screen_!=measuredScreen) {
            measuredScreen=screen_; motion.enter(); cue("transition");
            frameTime=0; frames=0;
        }
        motion.advance(dt,active,!pressed_.empty());
        if (active && menuAudio) menuAudio->pump();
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
        if (!active || w_<=0 || h_<=0 || !SDL_GL_GetCurrentContext()) { SDL_Delay(30); continue; }
        if (reset || !canvas_->valid()) {
            if (reset) canvas_->contextLost();
            loadGraphics(); signature_.clear(); reset=false;
            logInfo("%s","menu_gles_resources_recovered");
        }
        chrome_.motion=motion;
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
        if (!highlight.empty() && motion.pressAmount>.01f) {
            for (const auto& h:hits_) if (h.id==highlight && h.w>4 && h.h>4)
                canvas_->frame(h.x+2,h.y+2,h.w-4,h.h-4,2.f*density_,{1,.76f,.32f,.7f*motion.pressAmount});
        } else if (pressed_.empty()) highlight.clear();
        if (motion.pointerOpacity>0) {
            float size=u()*.46f;
            // The cursor is transient and decorative: paint only the outer
            // corner of a hit target, never the button label or notch.
            float x=pointerX+size*.3f, y=pointerY+size*.3f;
            for (const auto& h:hits_) if (h.contains(pointerX,pointerY)) {
                x=h.x+h.w-size; y=h.y+h.h-size; break;
            }
            chrome_.pointer(*canvas_,std::clamp(x,safeL(),std::max(safeL(),safeR()-size)),
                            std::clamp(y,safeT(),std::max(safeT(),safeB()-size)),size);
        }
        if (motion.veil()>0) canvas_->rect(0,0,float(w_),float(h_),{0,0,0,motion.veil()});
        canvas_->end();
        SDL_GL_SwapWindow(window_);
        logLayout(c.hud);
        frameTime+=elapsed; ++frames;
        if (frameTime>=2.f) {
            const char* names[]={"title","setup","campaign","lan","lobby","options"};
            logInfo("menu_motion screen=%s fps=%.1f frames=%d time=%.2f glow_frame=%zu flame_frame=%zu emblem_angle=%.4f",
                    names[int(screen_)],frames/frameTime,frames,motion.time,
                    sequenceFrameIndex(chrome_.ambientGlow.frames.size(),chrome_.ambientGlow.interval,clock_),
                    sequenceFrameIndex(chrome_.ambientFlame.frames.size(),chrome_.ambientFlame.interval,clock_),motion.emblemAngle);
            frameTime=0; frames=0;
        }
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
