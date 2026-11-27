// Native Skirmish: live simulation, 3D view, touch-first HUD, mouse/keyboard and audio.
#include "ai.hpp"
#include "audio.hpp"
#include "canvas.hpp"
#include "platform.hpp"
#include "renderer.hpp"
#include <chrono>
#include <map>
#include <numbers>

using namespace br;
using namespace br::sim;

namespace {
using Clock=std::chrono::steady_clock;
constexpr float kPi=std::numbers::pi_v<float>;
constexpr float defaultYaw=kPi/4;

struct Args {
    std::string map{"[ZE] Crescent Island.bre"}, profile{"kenji"};
    int clan{0}, enemy{3}, speed{1}, hud{100};
    bool autoplay{}, left{}, twist{}, audio{true};
};
Args parse(int argc,char** argv) {
    Args a;
    for (int i=1;i<argc;++i) {
        std::string s=argv[i];
        auto eq=s.find('=');
        if (eq==s.npos) { a.map=s; continue; }
        auto k=s.substr(0,eq), v=s.substr(eq+1);
        if (k=="map") a.map=v; else if (k=="profile" && !v.empty() && v!="null") a.profile=v;
        else if (k=="clan") a.clan=std::stoi(v); else if (k=="enemy") a.enemy=std::stoi(v);
        else if (k=="speed") a.speed=std::clamp(std::stoi(v),1,32); else if (k=="hud") a.hud=std::clamp(std::stoi(v),80,130);
        else if (k=="autoplay") a.autoplay=v=="1"; else if (k=="left") a.left=v=="1";
        else if (k=="twist") a.twist=v=="1"; else if (k=="audio") a.audio=v=="1";
    }
    return a;
}

std::string shortName(std::string name) {
    for (const char* p : {"Dragon ","Serpent ","Lotus ","Wolf ","Hero "}) if (name.starts_with(p)) { name=name.substr(std::strlen(p)); break; }
    return name;
}

// Everything loaded once per launch. Restart rebuilds only the World.
struct Match {
    Rules rules;
    Terrain terrain;
    Catalog catalog;
    std::map<std::string,Model> models;
    std::unique_ptr<World> world;
    std::vector<Brain> brains;
    Args args;
    Profile enemyProfile, ownProfile;
    Match(const OpenAsset& open,const Args& a) : rules(open("Battle Realms.xlsx")), terrain(loadTerrain(open,a.map)), args(a) {
        catalog=Catalog::build(rules);
        Archive archive(open("Models/Models.H2O"));
        ModelLibrary library(archive);
        catalog.measure(library,{a.clan,a.enemy},models);
        auto profile=[&](const std::string& name) {
            try { auto f=open("AIProfiles/"+name+".ini"); auto b=readAll(f); return parseProfile({reinterpret_cast<const char*>(b.data()),b.size()}); }
            catch (const std::exception& e) { logWarn("ai_profile name=%s fallback=default reason=%s",name.c_str(),e.what()); return Profile{}; }
        };
        enemyProfile=profile(a.profile);
        ownProfile=profile("kenji");
        restart();
    }
    void restart() {
        MatchSetup setup;
        setup.players={{args.clan,args.autoplay},{args.enemy,true}};
        setup.town=1; setup.army=2;
        setup.seed=uint32_t(Clock::now().time_since_epoch().count()&0x7fffffff)|1;
        world=std::make_unique<World>(catalog,terrain.map,setup);
        brains.clear();
        if (args.autoplay) brains.emplace_back(0,ownProfile);
        brains.emplace_back(1,enemyProfile);
    }
};

enum class Act {
    None, Pause, Resume, Restart, Exit, HudUp, HudDown, LeftHand, Twist, North,
    Group, Zen, Idle, Army, Minimap, AttackMove, ForceMove, Run, Guard, Stand, Passive, Stop,
    Box, Multi, Build, BuildPick, Confirm, CancelMode, Ability, CallPeasant, Summon, Gear, Center, PeasantFilter, Selection
};
struct Button {
    Act act{Act::None}; int value{-1};
    float x{},y{},w{},h{};
    std::string label, badge;
    bool on{}, enabled{true}, round{};
    float ring{-1};
    bool hit(float px,float py) const { return px>=x && px<=x+w && py>=y && py<=y+h; }
};
enum class Mode { Normal, AttackMove, Reticle, Tray, Place };
struct Finger {
    SDL_FingerID id; Vec2 start, pos, last; Clock::time_point down; Uint32 downTick{};
    int button{-1}; bool moved{}, world{}; enum { Tap, Pan, Box, Ghost, MinimapDrag } kind{Tap};
};
struct Corpse { int type; Vec3 pos; float angle; float time; int owner; };

class Game {
public:
    Game(SDL_Window* window,Platform& platform,Match& match)
        : window_(window), os_(platform), m_(match) {
        SDL_GL_GetDrawableSize(window_,&w_,&h_);
        density_=platform.density();
        insets_=platform.insets();
        hudScale_=float(match.args.hud)/100.f; left_=match.args.left; twist_=match.args.twist;
        constexpr int cellW=40, cellH=56;
        canvas_=std::make_unique<Canvas>(cellW,cellH,platform.glyphs(cellW,cellH),platform.advances(cellH));
        renderer_=std::make_unique<Renderer>(m_.terrain.map,m_.terrain.tiles,m_.models);
        renderer_->resize(w_,h_);
        if (match.args.audio) {
            std::vector<std::string> warnings;
            audio_=std::make_unique<Audio>(m_.rules,[&](const std::string& p){ return os_.open(p); },warnings);
            for (auto& w : warnings) logWarn("audio_warning %s",w.c_str());
            warnings_=std::move(warnings);
        }
        for (auto& [type,key] : m_.catalog.modelOf) if (auto it=m_.models.find(key); it!=m_.models.end() && !it->second.vertices.empty()) unitModel_[type]=&it->second;
        for (auto& [type,key] : m_.catalog.buildingModelOf) if (auto it=m_.models.find(key); it!=m_.models.end() && !it->second.vertices.empty()) buildingModel_[type]=&it->second;
        minimapColors();
        reset();
        logInfo("game_args autoplay=%d speed=%d profile=%s hud=%d left=%d twist=%d audio=%d",int(match.args.autoplay),match.args.speed,
                match.args.profile.c_str(),match.args.hud,int(match.args.left),int(match.args.twist),int(match.args.audio));
        logInfo("game_ready map=%s clans=%d,%d viewport=%dx%d density=%.2f insets=%d,%d,%d,%d gl=%s",m_.args.map.c_str(),m_.args.clan,
                m_.args.enemy,w_,h_,density_,insets_[0],insets_[1],insets_[2],insets_[3],renderer_->driver().c_str());
    }
    void run();
private:
    SDL_Window* window_;
    Platform& os_;
    Match& m_;
    int w_{},h_{};
    float density_{1}, hudScale_{1};
    bool left_{}, twist_{};
    std::array<int,4> insets_{};
    std::unique_ptr<Canvas> canvas_;
    std::unique_ptr<Renderer> renderer_;
    std::unique_ptr<Audio> audio_;
    std::vector<std::string> warnings_;
    std::map<int,const Model*> unitModel_, buildingModel_;
    Camera cam_;
    std::vector<int> selection_, boxPeasants_;
    std::array<std::vector<int>,5> groups_;
    std::vector<Button> buttons_;
    std::map<SDL_FingerID,Finger> fingers_;
    Mode mode_{Mode::Normal};
    int ghostType_{-1}; Vec2 ghost_{};
    bool force_{}, box_{}, paused_{}, multiHeld_{};
    int multiFinger_{-1};
    std::string toast_; float toastUntil_{};
    float clock_{}, accumulator_{};
    std::vector<Vec2> prev_;
    std::vector<Corpse> corpses_;
    std::vector<std::pair<Vec3,float>> birds_;
    struct LastTap { Act act{Act::None}; int value{-2}; int entity{-1}; Vec2 at{}; Clock::time_point when{}; } lastTap_;
    size_t idleCursor_{};
    std::vector<std::array<float,3>> minimap_;
    int miniW_{}, miniH_{};
    bool logged_{}, overLogged_{};
    std::string layoutSignature_;
    float combatUntil_{};
    Vec2 mouseDown_{}; bool mouseDrag_{}, mouseLeft_{};
    int commands_{};
    // Mouse box
    std::optional<std::pair<Vec2,Vec2>> marquee_;

    World& w() { return *m_.world; }
    float u() const { return 48.f*density_*hudScale_; }   // minimum 48 dp touch target
    float pad() const { return 8.f*density_*hudScale_; }
    float font() const { return 15.f*density_*hudScale_; }
    int me() const { return 0; }

    void reset() {
        selection_.clear(); boxPeasants_.clear(); for (auto& g : groups_) g.clear();
        mode_=Mode::Normal; force_=false; paused_=false; corpses_.clear(); prev_.clear(); overLogged_=false;
        auto start=w().players()[me()].start;
        cam_.focus={start.x,start.y,m_.terrain.map.floor(start.x,start.y)};
        cam_.half=15; cam_.yaw=defaultYaw;
        if (audio_) audio_->music(m_.args.clan,false);
        renderer_->fog(w().fog(me()),w().fogWidth(),w().fogHeight());
    }
    void toast(const std::string& s) { toast_=s; toastUntil_=clock_+2.5f; }
    void issue(Command c) {
        c.player=me();
        w().issue(c);
        ++commands_;
        logInfo("command type=%d units=%zu target=%d value=%d point=%.1f,%.1f",int(c.type),c.units.size(),c.target,c.value,c.point.x,c.point.y);
    }
    void voice(SoundBank::Voice v) {
        if (!audio_ || selection_.empty()) return;
        if (auto* e=w().get(selection_.front()); e && e->kind==Kind::Unit) audio_->speech(e->type,v);
    }
    Vec2 px(Vec2 normalized) const { return {normalized.x*float(w_),normalized.y*float(h_)}; }
    Vec2 norm(Vec2 p) const { return {p.x/float(w_),p.y/float(h_)}; }
    Vec3 ground(Vec2 p) { Camera c=cam_; c.aspect=float(w_)/float(h_); return c.toGround(norm(p),m_.terrain.map); }
    Vec2 project(Vec3 p) const { Camera c=cam_; c.aspect=float(w_)/float(h_); return px(c.toScreen(p)); }
    Vec2 smooth(const Entity& e) const {
        if (size_t(e.id)<prev_.size()) {
            Vec2 a=prev_[e.id];
            float t=std::clamp(accumulator_/Dt,0.f,1.f);
            if (std::hypot(e.pos.x-a.x,e.pos.y-a.y)<3) return {a.x+(e.pos.x-a.x)*t,a.y+(e.pos.y-a.y)*t};
        }
        return e.pos;
    }
    bool mine(const Entity& e) const { return e.owner==me(); }
    std::vector<int> selectedUnits() {
        std::vector<int> out;
        for (int id : selection_) if (auto* e=w().get(id); e && e->kind==Kind::Unit && mine(*e) && !e->hidden) out.push_back(id);
        return out;
    }
    std::vector<int> selectedPeasants() {
        std::vector<int> out;
        for (int id : selectedUnits()) if (m_.catalog.unit(w().get(id)->type).peasant) out.push_back(id);
        return out;
    }
    Entity* selectedBuilding() {
        if (selection_.size()!=1) return nullptr;
        auto* e=w().get(selection_.front());
        return e && e->kind==Kind::Building ? e : nullptr;
    }
    void select(std::vector<int> ids,bool speak) {
        selection_=std::move(ids);
        if (speak) voice(SoundBank::Voice::Selected);
        logInfo("selection count=%zu",selection_.size());
    }
    void center(const std::vector<int>& ids) {
        Vec2 c{}; int n=0;
        for (int id : ids) if (auto* e=w().get(id)) { c.x+=e->pos.x; c.y+=e->pos.y; ++n; }
        if (!n) return;
        cam_.focus={c.x/n,c.y/n,0}; cam_.clamp(m_.terrain.map);
    }
    void minimapColors();
    void layout();
    void drawWorld();
    void drawHud();
    void drawMinimap(const Button& b);
    int pick(Vec2 p,bool unitsOnly=false);
    void tapWorld(Vec2 p,bool doubleTap);
    void command(Vec2 p,int target,bool force);
    void boxSelect(Vec2 a,Vec2 b,bool add);
    void activate(const Button& b,bool doubleTap,bool longPress);
    void minimapPoint(const Button& b,Vec2 p,Vec2& world) const;
    void handle(const SDL_Event& e);
    void finger(const SDL_Event& e);
    void mouse(const SDL_Event& e);
    void key(const SDL_Event& e);
    void simulate(float dt);
    void events();
    std::vector<int> buildable();
};

void Game::minimapColors() {
    const auto& map=m_.terrain.map;
    miniW_=std::min(map.width-1,56); miniH_=std::min(map.height-1,56);
    minimap_.assign(size_t(miniW_)*miniH_,{0,0,0});
    static const std::array<std::array<float,3>,8> ground{{{.48f,.38f,.25f},{.13f,.32f,.13f},{.30f,.52f,.22f},{.36f,.30f,.22f},
        {.55f,.62f,.25f},{.50f,.50f,.48f},{.88f,.90f,.94f},{.16f,.36f,.58f}}};
    float lo=1e9f, hi=-1e9f;
    for (auto& t : map.tiles) { lo=std::min(lo,t.z); hi=std::max(hi,t.z); }
    for (int y=0;y<miniH_;++y) for (int x=0;x<miniW_;++x) {
        float wx=(x+.5f)*(map.width-1)*Map::tileSize/miniW_, wy=(y+.5f)*(map.height-1)*Map::tileSize/miniH_;
        auto g=w().ground({wx,wy});
        float shade=.75f+.5f*(map.floor(wx,wy)-lo)/std::max(1.f,hi-lo);
        auto c=ground[size_t(g)];
        minimap_[size_t(y)*miniW_+x]={c[0]*shade,c[1]*shade,c[2]*shade};
    }
}

std::vector<int> Game::buildable() {
    std::vector<int> out;
    int clan=w().players()[me()].clan;
    for (auto& [id,b] : m_.catalog.buildings) {
        if (b.clan!=clan || b.symbol.find("BURNING")!=std::string::npos || b.symbol.starts_with("ZZ_") || b.aiPriority<0) continue;
        out.push_back(id);
    }
    return out;
}

// ------------------------------------------------------------ layout
void Game::layout() {
    buttons_.clear();
    const float U=u(), P=pad();
    float L=float(insets_[0])+P, T=float(insets_[1])+P, R=float(w_-insets_[2])-P, B=float(h_-insets_[3])-P;
    auto add=[&](Act a,int v,float x,float y,float bw,float bh,std::string label,bool on=false,bool enabled=true) -> Button& {
        buttons_.push_back({a,v,x,y,bw,bh,std::move(label),{},on,enabled});
        return buttons_.back();
    };
    if (w().over()) {
        float bw=4*U, x=w_*.5f-bw*.5f, y=h_*.5f+U*.2f;
        add(Act::Restart,-1,x,y,bw,U,"Play again");
        add(Act::Exit,-1,x,y+U+P,bw,U,"Back to setup");
        return;
    }
    if (paused_) {
        float bw=4.4f*U, x=w_*.5f-bw*.5f, y=h_*.5f-2.6f*U;
        add(Act::Resume,-1,x,y,bw,U*.9f,"Resume"); y+=U;
        add(Act::Restart,-1,x,y,bw,U*.9f,"Restart"); y+=U;
        add(Act::HudDown,-1,x,y,bw*.48f,U*.9f,"HUD -");
        add(Act::HudUp,-1,x+bw*.52f,y,bw*.48f,U*.9f,"HUD +"); y+=U;
        add(Act::LeftHand,-1,x,y,bw,U*.9f,left_ ? "Left-handed: on" : "Left-handed: off",left_); y+=U;
        add(Act::Twist,-1,x,y,bw,U*.9f,twist_ ? "Twist rotate: on" : "Twist rotate: off",twist_); y+=U;
        add(Act::Exit,-1,x,y,bw,U*.9f,"Quit to setup");
        return;
    }
    // Top: pause and compass (right), control groups (left, under the resource bar)
    add(Act::Pause,-1,R-U,T,U,U,"II");
    if (twist_ || std::abs(cam_.yaw-defaultYaw)>.01f) add(Act::North,-1,R-2*U-P,T,U,U,"N");
    for (int g=0;g<5;++g) {
        int alive=0;
        for (int id : groups_[g]) if (w().get(id)) ++alive;
        auto& b=add(Act::Group,g,L+g*(U+P*.5f),T+U*.75f,U,U*.8f,std::to_string(g+1));
        if (alive) b.badge=std::to_string(alive);
    }
    // Zen Master badges along the left edge
    float zy=T+U*1.75f+P;
    for (auto& e : w().entities()) {
        if (!e.alive || e.hidden || e.owner!=me() || e.kind!=Kind::Unit || !m_.catalog.unit(e.type).hero) continue;
        auto& b=add(Act::Zen,e.id,L,zy,U,U,shortName(m_.catalog.unit(e.type).name).substr(0,2));
        b.round=true; b.ring=e.hp/std::max(1.f,e.maxHp);
        b.on=std::find(selection_.begin(),selection_.end(),e.id)!=selection_.end();
        zy+=U+P*.5f;
    }
    // Bottom thumb zones: minimap with finders on one side, commands on the other
    float mm=3.3f*U;
    float mx=left_ ? R-mm : L, my=B-mm;
    add(Act::Minimap,-1,mx,my,mm,mm,"");
    float fx=left_ ? mx-U-P*.5f : mx+mm+P*.5f;
    int idle=0;
    for (auto& e : w().entities()) if (e.alive && !e.hidden && e.owner==me() && e.kind==Kind::Unit && m_.catalog.unit(e.type).peasant && e.order==Order::Idle) ++idle;
    auto& ib=add(Act::Idle,-1,fx,B-2*U-P*.5f,U,U,"Idle");
    if (idle) ib.badge=std::to_string(idle);
    add(Act::Army,-1,fx,B-U,U,U,"Army");

    // Command cluster: 4 columns from the outer edge inward
    const int cols=4;
    float cw=U, gap=P*.5f, cx0=left_ ? L : R-cols*cw-(cols-1)*gap;
    auto cell=[&](int col,int row) { return std::pair{cx0+col*(cw+gap),B-(row+1)*U-row*gap}; };
    auto units=selectedUnits();
    auto* building=selectedBuilding();
    const auto& cat=m_.catalog;
    if (mode_==Mode::Place) {
        auto [x0,y0]=cell(0,0); auto [x2,y2]=cell(2,0);
        bool ok=w().canPlace(me(),ghostType_,ghost_);
        add(Act::Confirm,-1,x2,y2,2*cw+gap,U,"OK",ok,ok);
        add(Act::CancelMode,-1,x0,y0,2*cw+gap,U,"X");
        return;
    }
    if (mode_==Mode::Reticle || mode_==Mode::AttackMove) {
        auto [x0,y0]=cell(0,0);
        add(Act::CancelMode,-1,x0,y0,4*cw+3*gap,U,"Cancel");
        return;
    }
    if (mode_==Mode::Tray) {
        auto list=buildable();
        float bw=(4*cw+3*gap-gap)/2;
        int rows=int((list.size()+1)/2);
        const auto& pl=w().players()[me()];
        for (size_t i=0;i<list.size();++i) {
            const auto& k=cat.building(list[i]);
            float x=cx0+(i%2)*(bw+gap), y=B-(rows+1-int(i/2))*U*.86f-U*.14f;
            bool ready=w().prerequisitesMet(me(),k.type) && pl.rice>=k.rice && pl.water>=k.water;
            add(Act::BuildPick,k.type,x,y,bw,U*.8f,shortName(k.name)+" "+std::to_string(k.rice)+"/"+std::to_string(k.water),false,ready);
        }
        auto [x0,y0]=cell(0,0);
        add(Act::CancelMode,-1,x0,y0,4*cw+3*gap,U*.86f,"Close");
        return;
    }
    int row=0;
    add(Act::Box,-1,cell(0,0).first,cell(0,0).second,cw,U,"Box",box_);
    add(Act::Multi,-1,cell(1,0).first,cell(1,0).second,cw,U,"+",multiHeld_);
    if (!units.empty()) {
        add(Act::Stop,-1,cell(2,0).first,cell(2,0).second,cw,U,"Stop");
        add(Act::Center,-1,cell(3,0).first,cell(3,0).second,cw,U,"Look");
        row=1;
        bool run=std::all_of(units.begin(),units.end(),[&](int id){ return w().get(id)->run; });
        auto all=[&](Stance s){ return std::all_of(units.begin(),units.end(),[&](int id){ return w().get(id)->stance==s; }); };
        add(Act::AttackMove,-1,cell(0,1).first,cell(0,1).second,cw,U,"A-Mv",mode_==Mode::AttackMove);
        add(Act::ForceMove,-1,cell(1,1).first,cell(1,1).second,cw,U,"Force",force_);
        add(Act::Run,-1,cell(2,1).first,cell(2,1).second,cw,U,"Run",run);
        add(Act::Guard,-1,cell(3,1).first,cell(3,1).second,cw,U,"Guard",all(Stance::Guard));
        add(Act::Stand,-1,cell(0,2).first,cell(0,2).second,cw,U,"Hold",all(Stance::StandGround));
        add(Act::Passive,-1,cell(1,2).first,cell(1,2).second,cw,U,"Pasv",all(Stance::Passive));
        row=2;
        int col=2;
        if (!selectedPeasants().empty()) { add(Act::Build,-1,cell(col,row).first,cell(col,row).second,cw,U,"Build"); ++col; }
        for (int id : units) {
            auto* e=w().get(id);
            if (!w().gearReady(*e) || col>3) continue;
            const auto& a=cat.abilities.at(e->ability);
            bool on=std::any_of(units.begin(),units.end(),[&](int i){ auto* x=w().get(i); return x->ability==e->ability && x->abilityOn; });
            add(Act::Ability,e->ability,cell(col,row).first,cell(col,row).second,cw,U,a.usage==2 ? "Aim" : "Gear",on);
            ++col; break;
        }
    } else if (building && mine(*building) && building->complete) {
        const auto& k=cat.building(building->type);
        int col=2;
        bool trains=std::any_of(k.slots.begin(),k.slots.end(),[](auto& s){ return s.input>=0; });
        if (trains) { add(Act::CallPeasant,-1,cell(col,0).first,cell(col,0).second,2*cw+gap,U,"Call peasant"); }
        row=1; col=0;
        const auto& pl=w().players()[me()];
        if (k.keep) for (auto& s : k.slots) {
            if (s.input>=0 || col>3) continue;
            const auto& hero=cat.unit(s.output);
            bool ok=pl.points>=hero.yinyang && pl.rice>=hero.rice && pl.water>=hero.water;
            auto& b=add(Act::Summon,s.output,cell(col,row).first,cell(col,row).second,cw,U,shortName(hero.name).substr(0,5),false,ok);
            b.badge=std::to_string(hero.yinyang)+"yy";
            if (++col>3) { col=0; ++row; }
        }
        for (auto& [gid,g] : cat.gear) {
            if (g.building!=building->type || row>3) continue;
            bool owned=pl.gear.contains(gid), busy=building->gearResearch==gid;
            std::string label=g.name.substr(g.name.find('_')!=std::string::npos ? g.name.find('_')+1 : 0);
            label=label.substr(label.find("Button_")!=std::string::npos ? label.find("Button_")+7 : 0);
            if (auto dot=label.find('.'); dot!=label.npos) label.resize(dot);
            std::replace(label.begin(),label.end(),'_',' ');
            auto& b=add(Act::Gear,gid,cell(col,row).first,cell(col,row).second,cw,U,label.substr(0,6),owned||busy,!owned && !busy && pl.rice>=g.rice && pl.water>=g.water);
            b.badge=owned ? "ok" : busy ? "..." : std::to_string(g.rice);
            if (++col>3) { col=0; ++row; }
        }
    }
    // Selection summary and the box-select peasant filter, low in the centre.
    if (!selection_.empty()) {
        float sw=std::min(6.f*U,float(w_)*.3f);
        add(Act::Selection,-1,w_*.5f-sw*.5f,B-U*.7f,sw,U*.7f,"");
    }
    if (!boxPeasants_.empty()) {
        float sw=3.f*U;
        add(Act::PeasantFilter,-1,w_*.5f-sw*.5f,B-U*1.55f,sw,U*.75f,"Peasants ("+std::to_string(boxPeasants_.size())+")");
    }
}

// ------------------------------------------------------------ drawing
void Game::drawWorld() {
    Camera c=cam_;
    renderer_->begin(c);
    auto& world=w();
    const auto& cat=m_.catalog;
    float t=clock_;
    for (auto& r : world.rice())
        if (world.explored(me(),r.pos)) renderer_->disc({r.pos.x,r.pos.y,m_.terrain.map.floor(r.pos.x,r.pos.y)},.55f,{.62f,.78f,.22f,.85f},true);
    std::set<int> sel(selection_.begin(),selection_.end());
    for (auto& e : world.entities()) {
        if (!e.alive || e.hidden || !world.sees(me(),e)) continue;
        Vec2 p=smooth(e);
        Vec3 at{p.x,p.y,m_.terrain.map.floor(p.x,p.y)};
        Color team=mine(e) ? Color{.25f,.6f,1.f,.75f} : world.isEnemy(me(),e.owner) ? Color{1.f,.25f,.2f,.75f} : Color{.9f,.9f,.9f,.6f};
        if (e.kind==Kind::Building) {
            const auto& k=cat.building(e.type);
            float r=.5f*std::max(k.hi.x-k.lo.x,k.hi.y-k.lo.y);
            if (auto it=buildingModel_.find(e.type); it!=buildingModel_.end()) {
                DrawModel d{it->second,at,0,t,Anim::Idle};
                if (!e.complete) d.tint={.55f,.42f,.25f,.55f*(1-e.progress)};
                if (e.fire>.05f) d.tint={1.f,.35f,.05f,std::min(.6f,e.fire)};
                renderer_->model(d);
            } else renderer_->disc(at,r*.8f,{.45f,.35f,.22f,.9f},true);  // placeholder for a missing mesh
            renderer_->disc(at,r*1.05f,sel.contains(e.id) ? Color{1,.9f,.3f,.9f} : team,false);
            continue;
        }
        const auto& k=cat.unit(e.type);
        float angle=e.facing-kPi/2;
        float anim=e.anim==Anim::Melee || e.anim==Anim::Missile ? e.animTime : t+float(e.id%7)*.37f;
        if (auto it=unitModel_.find(e.type); it!=unitModel_.end()) renderer_->model({it->second,at,angle,anim,e.anim});
        else renderer_->disc({at.x,at.y,at.z+.8f},k.radius,team,true);
        if (sel.contains(e.id)) renderer_->disc(at,k.radius*1.7f,{1,.9f,.3f,.95f},false);
        else renderer_->disc(at,k.radius*1.35f,{team.r,team.g,team.b,.45f},false);
    }
    for (auto& d : corpses_) if (auto it=unitModel_.find(d.type); it!=unitModel_.end() && world.visible(me(),{d.pos.x,d.pos.y}))
        renderer_->model({it->second,d.pos,d.angle,clock_-d.time,Anim::Death});
    for (auto& s : world.projectiles()) {
        float f=s.flight>0 ? std::clamp((s.time+accumulator_)/s.flight,0.f,1.f) : 1;
        Vec3 p=s.from+(s.to-s.from)*f;
        p.z+=s.weapon.gravity*.08f*s.flight*s.flight*f*(1-f)*10;
        if (world.visible(me(),{p.x,p.y})) renderer_->disc(p,.18f,{1,.75f,.3f,1},true);
    }
    if (mode_==Mode::Place) {
        bool ok=world.canPlace(me(),ghostType_,ghost_);
        Vec3 at{ghost_.x,ghost_.y,m_.terrain.map.floor(ghost_.x,ghost_.y)};
        Color tint=ok ? Color{.2f,1,.3f,.55f} : Color{1,.15f,.1f,.6f};
        if (auto it=buildingModel_.find(ghostType_); it!=buildingModel_.end()) renderer_->model({it->second,at,0,0,Anim::Idle,tint,false});
        const auto& k=cat.building(ghostType_);
        renderer_->disc(at,.5f*std::max(k.hi.x-k.lo.x,k.hi.y-k.lo.y)+.6f,{tint.r,tint.g,tint.b,.9f},false);
    }
    renderer_->water();
}

void Game::drawMinimap(const Button& b) {
    auto& cv=*canvas_;
    const auto& map=m_.terrain.map;
    float cw=b.w/miniW_, ch=b.h/miniH_;
    float W=(map.width-1)*Map::tileSize, H=(map.height-1)*Map::tileSize;
    // World +Y is drawn upward so the minimap reads like the default camera.
    auto at=[&](Vec2 p) { return Vec2{b.x+p.x/W*b.w,b.y+b.h-p.y/H*b.h}; };
    cv.rect(b.x-2,b.y-2,b.w+4,b.h+4,{0,0,0,.7f});
    for (int y=0;y<miniH_;++y) for (int x=0;x<miniW_;++x) {
        Vec2 wp{(x+.5f)*W/miniW_,(y+.5f)*H/miniH_};
        float f=w().visible(me(),wp) ? 1.f : w().explored(me(),wp) ? .55f : .12f;
        auto c=minimap_[size_t(y)*miniW_+x];
        cv.rect(b.x+x*cw,b.y+b.h-(y+1)*ch,cw+.5f,ch+.5f,{c[0]*f,c[1]*f,c[2]*f,1});
    }
    for (auto& e : w().entities()) {
        if (!e.alive || e.hidden || !w().sees(me(),e)) continue;
        auto p=at(e.pos);
        Rgba col=mine(e) ? Rgba{.35f,.7f,1,1} : Rgba{1,.3f,.25f,1};
        float s=e.kind==Kind::Building ? 5.f*density_ : 2.5f*density_;
        cv.rect(p.x-s*.5f,p.y-s*.5f,s,s,col);
    }
    // Camera footprint
    std::array<Vec2,4> corners;
    const Vec2 sc[4]={{0,0},{1,0},{1,1},{0,1}};
    for (int i=0;i<4;++i) { auto g=ground(px(sc[i])); corners[i]=at({g.x,g.y}); }
    for (int i=0;i<4;++i) {
        Vec2 a=corners[i], c=corners[(i+1)%4];
        for (int k=0;k<=16;++k) {
            float f=k/16.f;
            float x=std::clamp(a.x+(c.x-a.x)*f,b.x,b.x+b.w), y=std::clamp(a.y+(c.y-a.y)*f,b.y,b.y+b.h);
            cv.rect(x-1,y-1,2.5f,2.5f,{1,1,1,.9f});
        }
    }
}

void Game::drawHud() {
    auto& cv=*canvas_;
    cv.begin(w_,h_);
    const float U=u(), P=pad(), F=font();
    auto& world=w();
    const auto& cat=m_.catalog;
    // Health and stamina bars for selected, damaged and running units
    std::set<int> sel(selection_.begin(),selection_.end());
    for (auto& e : world.entities()) {
        if (!e.alive || e.hidden || !world.sees(me(),e)) continue;
        bool show=sel.contains(e.id) || e.hp<e.maxHp*.999f || (e.kind==Kind::Unit && e.run);
        if (!show) continue;
        Vec2 p=smooth(e);
        float height=e.kind==Kind::Unit ? 2.4f : 5.f;
        auto s=project({p.x,p.y,m_.terrain.map.floor(p.x,p.y)+height});
        if (s.x<0 || s.y<0 || s.x>w_ || s.y>h_) continue;
        float bw=(e.kind==Kind::Unit ? 26.f : 52.f)*density_, bh=4.f*density_;
        float f=std::clamp(e.hp/std::max(1.f,e.maxHp),0.f,1.f);
        cv.rect(s.x-bw/2-1,s.y-1,bw+2,bh+2,{0,0,0,.7f});
        cv.rect(s.x-bw/2,s.y,bw*f,bh,f>.66f ? Rgba{.3f,.9f,.3f,1} : f>.33f ? Rgba{.95f,.8f,.2f,1} : Rgba{.95f,.25f,.2f,1});
        if (e.kind==Kind::Building && !e.complete) cv.rect(s.x-bw/2,s.y+bh+1,bw*e.progress,bh*.7f,{.9f,.75f,.4f,1});
        if (e.kind==Kind::Unit && mine(e) && (sel.contains(e.id) || e.run)) {
            float st=e.stamina/std::max(1.f,cat.unit(e.type).stamina);
            cv.rect(s.x-bw/2,s.y+bh+1,bw*st,bh*.7f,e.exhausted ? Rgba{.6f,.3f,.3f,1} : Rgba{.35f,.7f,1,1});
        }
    }
    for (auto& b : birds_) {
        auto s=project({b.first.x,b.first.y,b.first.z+3+(clock_-b.second)*2});
        for (int i=0;i<4;++i) cv.rect(s.x+i*5*density_-8*density_,s.y-(i%2)*3*density_,3*density_,2*density_,{.95f,.95f,.9f,.9f});
    }
    if (marquee_) {
        auto [a,b]=*marquee_;
        float x=std::min(a.x,b.x), y=std::min(a.y,b.y), bw=std::abs(a.x-b.x), bh=std::abs(a.y-b.y);
        cv.rect(x,y,bw,bh,{.4f,.8f,1,.18f}); cv.frame(x,y,bw,bh,2*density_,{.5f,.85f,1,.9f});
    }
    // Resource bar
    const auto& pl=world.players()[me()];
    float L=float(insets_[0])+P, T=float(insets_[1])+P;
    char res[160];
    std::snprintf(res,sizeof res,"Rice %d/%d   Water %d/%d   Yin-Yang %d   Pop %d/%d",int(pl.rice),world.riceCap(me()),int(pl.water),
                  world.waterCap(me()),pl.points,world.population(me()),world.cap(me()));
    float rw=cv.measure(res,F)+2*P;
    cv.rect(L,T,rw,U*.62f,{.08f,.1f,.09f,.78f});
    cv.text(L+P,T+U*.06f,res,F,{.96f,.92f,.78f,1});
    if (mode_==Mode::AttackMove || mode_==Mode::Reticle || mode_==Mode::Place) {
        std::string tip=mode_==Mode::AttackMove ? "Tap ground or minimap to attack-move" : mode_==Mode::Reticle ? "Tap a target for the battle gear" :
                        "Drag to place, then OK";
        float tw=cv.measure(tip,F)+2*P;
        cv.rect(w_*.5f-tw*.5f,T,tw,U*.62f,{.3f,.12f,.08f,.8f}); cv.text(w_*.5f-tw*.5f+P,T+U*.06f,tip,F,{1,.9f,.8f,1});
    }
    if (clock_<toastUntil_) {
        float tw=cv.measure(toast_,F)+2*P;
        cv.rect(w_*.5f-tw*.5f,T+U*.75f,tw,U*.62f,{.1f,.1f,.1f,.8f}); cv.text(w_*.5f-tw*.5f+P,T+U*.81f,toast_,F,{1,.85f,.5f,1});
    }
    for (auto& b : buttons_) {
        if (b.act==Act::Minimap) { drawMinimap(b); continue; }
        if (b.act==Act::Selection) {
            std::map<std::string,int> names; float hp=0, max=0;
            for (int id : selection_) if (auto* e=w().get(id)) {
                names[e->kind==Kind::Unit ? shortName(cat.unit(e->type).name) : shortName(cat.building(e->type).name)]++;
                hp+=e->hp; max+=e->maxHp;
            }
            std::string label;
            for (auto& [n,c] : names) { if (!label.empty()) label+=", "; label+=c>1 ? std::to_string(c)+" "+n : n; }
            if (label.size()>40) label=label.substr(0,38)+"..";
            cv.rect(b.x,b.y,b.w,b.h,{.08f,.1f,.09f,.75f});
            if (max>0) cv.rect(b.x,b.y+b.h-3*density_,b.w*hp/max,3*density_,{.3f,.9f,.3f,1});
            cv.text(b.x+P,b.y+(b.h-F*1.15f)*.5f,label,F*.9f,{.95f,.92f,.8f,1});
            continue;
        }
        Rgba fill=b.on ? Rgba{.62f,.45f,.12f,.88f} : Rgba{.1f,.12f,.11f,.78f};
        if (!b.enabled) fill.a*=.55f;
        if (b.round) {
            cv.disc(b.x+b.w/2,b.y+b.h/2,b.w/2,fill);
            if (b.ring>=0) cv.ring(b.x+b.w/2,b.y+b.h/2,b.w/2,4*density_,b.ring,b.ring>.5f ? Rgba{.3f,.9f,.3f,1} : Rgba{.95f,.3f,.2f,1});
        } else {
            cv.rect(b.x,b.y,b.w,b.h,fill);
            cv.frame(b.x,b.y,b.w,b.h,1.5f*density_,{.85f,.72f,.42f,b.enabled ? .8f : .3f});
        }
        float fs=b.label.size()>6 ? F*.8f : F;
        while (fs>F*.5f && cv.measure(b.label,fs)>b.w-4) fs*=.9f;
        float tw=cv.measure(b.label,fs);
        cv.text(b.x+(b.w-tw)*.5f,b.y+(b.h-fs*1.2f)*.5f,b.label,fs,{1,.95f,.85f,b.enabled ? 1.f : .45f});
        if (!b.badge.empty()) {
            float bs=F*.7f, bw2=cv.measure(b.badge,bs)+6*density_;
            cv.rect(b.x+b.w-bw2,b.y,bw2,bs*1.2f,{.75f,.15f,.1f,.95f});
            cv.text(b.x+b.w-bw2+3*density_,b.y,b.badge,bs,{1,1,1,1});
        }
    }
    if (world.over() || paused_) {
        cv.rect(0,0,float(w_),float(h_),{0,0,0,.45f});
        std::string title=paused_ && !world.over() ? "Paused" : world.winner()==me() ? "Victory" : "Defeat";
        float ts=F*2.6f, tw=cv.measure(title,ts);
        float ty=world.over() ? h_*.5f-U*1.8f : h_*.5f-3.6f*U;
        cv.text(w_*.5f-tw*.5f,ty,title,ts,world.over() && world.winner()!=me() ? Rgba{1,.45f,.35f,1} : Rgba{1,.88f,.5f,1});
        if (world.over()) {
            char line[96]; std::snprintf(line,sizeof line,"%.1f minutes   kills %d   losses %d",world.seconds()/60,pl.kills,pl.losses);
            float lw=cv.measure(line,F); cv.text(w_*.5f-lw*.5f,ty+ts*1.3f,line,F,{.95f,.92f,.8f,1});
        }
        // Overlay buttons on top of the dim layer
        for (auto& b : buttons_) {
            cv.rect(b.x,b.y,b.w,b.h,b.on ? Rgba{.62f,.45f,.12f,.95f} : Rgba{.12f,.14f,.13f,.95f});
            cv.frame(b.x,b.y,b.w,b.h,1.5f*density_,{.85f,.72f,.42f,.9f});
            float tw=cv.measure(b.label,F); cv.text(b.x+(b.w-tw)*.5f,b.y+(b.h-F*1.2f)*.5f,b.label,F,{1,.95f,.85f,1});
        }
    }
    cv.end();
}

// ------------------------------------------------------------ picking and commands
int Game::pick(Vec2 p,bool unitsOnly) {
    int best=-1; float bd=1e30f;
    float reach=26.f*density_*hudScale_;
    for (auto& e : w().entities()) {
        if (!e.alive || e.hidden || e.kind!=Kind::Unit || !w().sees(me(),e)) continue;
        Vec2 at=smooth(e);
        auto s=project({at.x,at.y,m_.terrain.map.floor(at.x,at.y)+1.f});
        float r=std::max(reach,m_.catalog.unit(e.type).radius*float(h_)/(2*cam_.half)*1.6f);
        float d=std::hypot(s.x-p.x,s.y-p.y);
        if (d<r && d<bd) { bd=d; best=e.id; }
    }
    if (best>=0 || unitsOnly) return best;
    auto g=ground(p);
    for (auto& e : w().entities()) {
        if (!e.alive || e.kind!=Kind::Building || !w().sees(me(),e)) continue;
        const auto& k=m_.catalog.building(e.type);
        if (g.x>=e.pos.x+k.lo.x-.5f && g.x<=e.pos.x+k.hi.x+.5f && g.y>=e.pos.y+k.lo.y-.5f && g.y<=e.pos.y+k.hi.y+.5f) return e.id;
    }
    return -1;
}

void Game::command(Vec2 p,int target,bool forced) {
    auto units=selectedUnits();
    if (units.empty()) return;
    auto g=ground(p);
    Vec2 at{g.x,g.y};
    auto peasants=selectedPeasants();
    const auto& cat=m_.catalog;
    if (auto* t=w().get(target)) {
        if (w().isEnemy(me(),t->owner)) { issue({Command::Attack,0,units,at,t->id}); voice(SoundBank::Voice::Attack); return; }
        if (t->kind==Kind::Building && mine(*t)) {
            const auto& k=cat.building(t->type);
            if (!peasants.empty() && !t->complete) { issue({Command::Build,0,peasants,t->pos,t->id,t->type}); voice(SoundBank::Voice::Walk); return; }
            if (!peasants.empty() && t->fire>.05f) { issue({Command::Extinguish,0,peasants,t->pos,t->id}); return; }
            if (!peasants.empty() && t->hp<t->maxHp*.98f) { issue({Command::Repair,0,peasants,t->pos,t->id}); voice(SoundBank::Voice::Walk); return; }
            std::vector<int> trainees;
            for (int id : units) if (m_.rules.recipe(t->type,w().get(id)->type)) trainees.push_back(id);
            if (!trainees.empty() && t->complete) { issue({Command::Enter,0,trainees,t->pos,t->id}); voice(SoundBank::Voice::Walk); return; }
            if (!peasants.empty() && k.well) { Command c{Command::Gather,0,peasants,at}; c.value=int(Resource::Water); issue(c); voice(SoundBank::Voice::Walk); return; }
        }
    }
    if (!peasants.empty() && peasants.size()==units.size()) {
        const auto& rice=w().rice();
        for (size_t i=0;i<rice.size();++i) if (std::hypot(rice[i].pos.x-at.x,rice[i].pos.y-at.y)<2.f) {
            Command c{Command::Gather,0,peasants,at,int(i)}; c.value=int(Resource::Rice); issue(c); voice(SoundBank::Voice::Walk); return;
        }
        int cx=int(at.x), cy=int(at.y);
        bool water=false;
        for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx) water|=w().grid().water(cx+dx,cy+dy);
        if (water) { Command c{Command::Gather,0,peasants,at}; c.value=int(Resource::Water); issue(c); voice(SoundBank::Voice::Walk); return; }
    }
    Command c{mode_==Mode::AttackMove ? Command::AttackMove : Command::Move,0,units,at};
    c.force=forced || force_;
    issue(c);
    voice(c.type==Command::AttackMove ? SoundBank::Voice::Attack : SoundBank::Voice::Walk);
}

void Game::tapWorld(Vec2 p,bool doubleTap) {
    auto g=ground(p);
    if (mode_==Mode::Place) { ghost_={g.x,g.y}; return; }
    int target=pick(p);
    auto* t=w().get(target);
    if (mode_==Mode::Reticle) {
        Command c{Command::UseAbility,0,selectedUnits(),{g.x,g.y},target};
        issue(c); mode_=Mode::Normal; return;
    }
    if (mode_==Mode::AttackMove) { command(p,-1,false); mode_=Mode::Normal; return; }
    bool haveUnits=!selectedUnits().empty();
    if (t && mine(*t) && t->kind==Kind::Unit) {
        if (multiHeld_) {
            auto it=std::find(selection_.begin(),selection_.end(),t->id);
            if (it!=selection_.end()) selection_.erase(it); else if (!selectedBuilding()) selection_.push_back(t->id); else selection_={t->id};
            return;
        }
        if (doubleTap) {
            std::vector<int> same;
            for (auto& e : w().entities()) {
                if (!e.alive || e.hidden || !mine(e) || e.kind!=Kind::Unit || e.type!=t->type) continue;
                auto s=project({e.pos.x,e.pos.y,e.z});
                if (s.x>=0 && s.y>=0 && s.x<=w_ && s.y<=h_) same.push_back(e.id);
            }
            select(same,false);
            return;
        }
        boxPeasants_.clear();
        select({t->id},true);
        return;
    }
    if (t && t->kind==Kind::Building && mine(*t) && haveUnits) {
        // Context: build, repair, extinguish, enter to train, draw water.
        auto before=commands_;
        command(p,t->id,false);
        if (commands_!=before) return;
    }
    if (t && (t->kind==Kind::Building || !haveUnits)) {
        if (!(haveUnits && w().isEnemy(me(),t->owner))) { boxPeasants_.clear(); select({t->id},t->kind==Kind::Unit); return; }
    }
    if (haveUnits) { command(p,target,doubleTap); return; }
    if (!selection_.empty()) selection_.clear();
}

void Game::boxSelect(Vec2 a,Vec2 b,bool add) {
    float x0=std::min(a.x,b.x), x1=std::max(a.x,b.x), y0=std::min(a.y,b.y), y1=std::max(a.y,b.y);
    std::vector<int> combat, peasants;
    for (auto& e : w().entities()) {
        if (!e.alive || e.hidden || !mine(e) || e.kind!=Kind::Unit) continue;
        auto s=project({e.pos.x,e.pos.y,e.z+.8f});
        if (s.x<x0 || s.x>x1 || s.y<y0 || s.y>y1) continue;
        (m_.catalog.unit(e.type).peasant ? peasants : combat).push_back(e.id);
    }
    // Combat units take priority; a filter chip switches to the peasants.
    std::vector<int> chosen=combat.empty() ? peasants : combat;
    boxPeasants_=combat.empty() ? std::vector<int>{} : peasants;
    if (add) for (int id : selection_) if (std::find(chosen.begin(),chosen.end(),id)==chosen.end()) chosen.push_back(id);
    if (!chosen.empty() || !add) select(chosen,!chosen.empty());
}

void Game::minimapPoint(const Button& b,Vec2 p,Vec2& out) const {
    const auto& map=m_.terrain.map;
    float fx=std::clamp((p.x-b.x)/b.w,0.f,1.f), fy=std::clamp((p.y-b.y)/b.h,0.f,1.f);
    out={fx*(map.width-1)*Map::tileSize,(1-fy)*(map.height-1)*Map::tileSize};
}

void Game::activate(const Button& b,bool doubleTap,bool longPress) {
    logInfo("hud_tap act=%d value=%d double=%d long=%d",int(b.act),b.value,int(doubleTap),int(longPress));
    if (!b.enabled) {
        if (b.act==Act::BuildPick) toast(w().prerequisitesMet(me(),b.value) ? "Not enough rice or water" : "Requires another building first");
        else if (b.act==Act::Summon) toast("Needs Yin-Yang points, rice and water");
        else if (b.act==Act::Gear) toast("Not enough rice or water");
        return;
    }
    auto units=selectedUnits();
    switch (b.act) {
    case Act::Pause: paused_=true; if (audio_) audio_->pause(true); break;
    case Act::Resume: paused_=false; if (audio_) audio_->pause(false); break;
    case Act::Restart: m_.restart(); reset(); if (audio_) audio_->pause(false); break;
    case Act::Exit: os_.leave(); break;
    case Act::HudUp: case Act::HudDown:
        hudScale_=std::clamp(hudScale_+(b.act==Act::HudUp ? .1f : -.1f),.8f,1.3f);
        os_.saveSettings(int(std::lround(hudScale_*100)),left_,twist_); break;
    case Act::LeftHand: left_=!left_; os_.saveSettings(int(std::lround(hudScale_*100)),left_,twist_); break;
    case Act::Twist: twist_=!twist_; os_.saveSettings(int(std::lround(hudScale_*100)),left_,twist_); break;
    case Act::North: cam_.yaw=defaultYaw; break;
    case Act::Group: {
        auto& g=groups_[b.value];
        if (longPress) { g=selection_; toast("Group "+std::to_string(b.value+1)+" set ("+std::to_string(g.size())+")"); break; }
        std::erase_if(g,[&](int id){ return !w().get(id); });
        select(g,!doubleTap);
        if (doubleTap) center(g);
        break;
    }
    case Act::Zen: select({b.value},!doubleTap); if (doubleTap) center({b.value}); break;
    case Act::Idle: {
        std::vector<int> idle;
        for (auto& e : w().entities()) if (e.alive && !e.hidden && mine(e) && e.kind==Kind::Unit && m_.catalog.unit(e.type).peasant && e.order==Order::Idle) idle.push_back(e.id);
        if (idle.empty()) { toast("No idle peasants"); break; }
        int id=idle[idleCursor_++%idle.size()];
        select({id},true); center({id});
        break;
    }
    case Act::Army: {
        std::vector<int> army;
        for (auto& e : w().entities()) if (e.alive && !e.hidden && mine(e) && e.kind==Kind::Unit && !m_.catalog.unit(e.type).peasant) army.push_back(e.id);
        if (army.empty()) toast("No combat units yet");
        select(army,!army.empty());
        break;
    }
    case Act::AttackMove: mode_=mode_==Mode::AttackMove ? Mode::Normal : Mode::AttackMove; break;
    case Act::ForceMove: force_=!force_; break;
    case Act::Run: {
        bool all=std::all_of(units.begin(),units.end(),[&](int id){ return w().get(id)->run; });
        issue({Command::SetRun,0,units,{},-1,-1,false,!all});
        break;
    }
    case Act::Guard: case Act::Stand: case Act::Passive: {
        Stance s=b.act==Act::Guard ? Stance::Guard : b.act==Act::Stand ? Stance::StandGround : Stance::Passive;
        issue({Command::SetStance,0,units,{},-1,int(b.on ? Stance::Default : s)});
        break;
    }
    case Act::Stop: issue({Command::Stop,0,units}); break;
    case Act::Box: box_=!box_; break;
    case Act::Multi: break;  // held, see finger handling
    case Act::Build: mode_=Mode::Tray; break;
    case Act::BuildPick: {
        mode_=Mode::Place; ghostType_=b.value;
        auto g=ground({w_*.5f,h_*.5f}); ghost_={g.x,g.y};
        break;
    }
    case Act::Confirm: {
        auto peasants=selectedPeasants();
        const auto& k=m_.catalog.building(ghostType_);
        if (!w().canAfford(me(),k.rice,k.water)) { toast("Not enough rice or water"); break; }
        int before=w().count(me(),ghostType_,false);
        issue({Command::Build,0,peasants,ghost_,-1,ghostType_});
        if (w().count(me(),ghostType_,false)>before) {
            mode_=Mode::Normal;
            if (audio_) audio_->clanEffect(w().players()[me()].clan,"SFXBuildingPlaced");
        } else toast("Cannot build here");
        break;
    }
    case Act::CancelMode: mode_=Mode::Normal; break;
    case Act::Ability: {
        const auto& a=m_.catalog.abilities.at(b.value);
        std::vector<int> users;
        for (int id : units) if (w().get(id)->ability==b.value && w().gearReady(*w().get(id))) users.push_back(id);
        if (a.usage==2) { selection_=users; mode_=Mode::Reticle; }
        else issue({Command::ToggleAbility,0,users});
        break;
    }
    case Act::CallPeasant: if (auto* bd=selectedBuilding()) issue({Command::CallPeasant,0,{},bd->pos,bd->id}); break;
    case Act::Summon: if (auto* bd=selectedBuilding()) issue({Command::Summon,0,{},bd->pos,bd->id,b.value}); break;
    case Act::Gear: if (auto* bd=selectedBuilding()) issue({Command::BuyGear,0,{},bd->pos,bd->id,b.value}); break;
    case Act::Center: center(selection_); break;
    case Act::Selection: if (doubleTap) center(selection_); break;
    case Act::PeasantFilter: select(boxPeasants_,true); boxPeasants_.clear(); break;
    default: break;
    }
}

// ------------------------------------------------------------ input
void Game::finger(const SDL_Event& e) {
    const auto& t=e.tfinger;
    Vec2 p=px({t.x,t.y});
    auto now=Clock::now();
    if (e.type==SDL_FINGERDOWN) {
        Finger f{t.fingerId,p,p,p,now,t.timestamp};
        for (int i=int(buttons_.size())-1;i>=0;--i) if (buttons_[i].hit(p.x,p.y)) { f.button=i; break; }
        if (f.button>=0 && buttons_[f.button].act==Act::Multi) { multiHeld_=true; multiFinger_=int(t.fingerId); }
        if (f.button>=0 && buttons_[f.button].act==Act::Minimap) f.kind=Finger::MinimapDrag;
        f.world=f.button<0;
        if (f.world && (paused_ || w().over())) return;
        if (f.world && mode_==Mode::Place) { f.kind=Finger::Ghost; auto g=ground(p); ghost_={g.x,g.y}; }
        fingers_[t.fingerId]=f;
        int worldFingers=0;
        for (auto& [id,x] : fingers_) if (x.world) ++worldFingers;
        if (worldFingers>=2) { for (auto& [id,x] : fingers_) if (x.world) { x.kind=Finger::Pan; x.moved=true; } marquee_.reset(); }
        return;
    }
    auto it=fingers_.find(t.fingerId);
    if (it==fingers_.end()) return;
    auto& f=it->second;
    if (e.type==SDL_FINGERMOTION) {
        Vec2 before=f.pos;
        f.last=f.pos; f.pos=p;
        float slop=10.f*density_;
        if (std::hypot(p.x-f.start.x,p.y-f.start.y)>slop) f.moved=true;
        if (f.kind==Finger::MinimapDrag && f.moved) {
            Vec2 at; minimapPoint(buttons_[f.button],p,at);
            cam_.focus={at.x,at.y,0}; cam_.clamp(m_.terrain.map);
            return;
        }
        if (!f.world) return;
        std::vector<Finger*> world;
        for (auto& [id,x] : fingers_) if (x.world) world.push_back(&x);
        if (world.size()>=2) {
            // Two-finger pan, pinch zoom and optional twist.
            auto* a=world[0]; auto* b=world[1];
            Vec2 pa=a==&f ? before : a->pos, pb=b==&f ? before : b->pos;
            Vec2 na=a->pos, nb=b->pos;
            Vec2 c0{(pa.x+pb.x)/2,(pa.y+pb.y)/2}, c1{(na.x+nb.x)/2,(na.y+nb.y)/2};
            float s0=std::hypot(pa.x-pb.x,pa.y-pb.y), s1=std::hypot(na.x-nb.x,na.y-nb.y);
            cam_.aspect=float(w_)/float(h_);
            cam_.pan(norm(c0),norm(c1),m_.terrain.map);
            if (s0>8 && s1>8) cam_.zoom(s1/s0);
            if (twist_) {
                float a0=std::atan2(pb.y-pa.y,pb.x-pa.x), a1=std::atan2(nb.y-na.y,nb.x-na.x);
                float d=a1-a0; if (d>kPi) d-=2*kPi; if (d<-kPi) d+=2*kPi;
                cam_.yaw+=d;
            }
            return;
        }
        if (f.kind==Finger::Ghost) { auto g=ground(p); ghost_={g.x,g.y}; return; }
        if (f.kind==Finger::Tap && f.moved) {
            // Event timestamps keep the hold rule exact even when input queues behind a slow frame.
            float held=float(t.timestamp-f.downTick)/1000.f;
            f.kind=box_ || held>=.15f ? Finger::Box : Finger::Pan;   // 150 ms hold, or the Box toggle, starts a marquee
        }
        if (f.kind==Finger::Pan) { cam_.aspect=float(w_)/float(h_); cam_.pan(norm(before),norm(p),m_.terrain.map); }
        if (f.kind==Finger::Box) marquee_=std::pair{f.start,p};
        return;
    }
    // FINGERUP
    Finger done=f;
    fingers_.erase(it);
    if (int(done.id)==multiFinger_) { multiHeld_=false; multiFinger_=-1; }
    float held=float(t.timestamp-done.downTick)/1000.f;
    if (done.button>=0) {
        if (size_t(done.button)>=buttons_.size()) return;
        auto b=buttons_[done.button];
        if (b.act==Act::Minimap) {
            if (done.moved) return;
            Vec2 at; minimapPoint(b,p,at);
            if (held>=.5f && !selectedUnits().empty()) {
                Command c{mode_==Mode::AttackMove ? Command::AttackMove : Command::Move,0,selectedUnits(),at};
                c.force=force_; issue(c); mode_=Mode::Normal; voice(SoundBank::Voice::Walk);
            } else if (mode_==Mode::AttackMove && !selectedUnits().empty()) {
                issue({Command::AttackMove,0,selectedUnits(),at}); mode_=Mode::Normal;
            } else { cam_.focus={at.x,at.y,0}; cam_.clamp(m_.terrain.map); }
            return;
        }
        if (!b.hit(p.x,p.y) && done.moved) return;
        bool dbl=lastTap_.act==b.act && lastTap_.value==b.value && std::chrono::duration<float>(now-lastTap_.when).count()<.32f;
        lastTap_={b.act,b.value,-1,p,now};
        activate(b,dbl,held>=.5f);
        return;
    }
    if (!done.world) return;
    if (done.kind==Finger::Box) { boxSelect(done.start,done.pos,multiHeld_); marquee_.reset(); return; }
    if (done.kind!=Finger::Tap || done.moved) { marquee_.reset(); return; }
    if (!fingers_.empty() && std::any_of(fingers_.begin(),fingers_.end(),[](auto& x){ return x.second.world; })) return;
    bool dbl=lastTap_.act==Act::None && std::hypot(lastTap_.at.x-p.x,lastTap_.at.y-p.y)<30*density_ &&
             std::chrono::duration<float>(now-lastTap_.when).count()<.32f;
    lastTap_={Act::None,-2,-1,p,now};
    tapWorld(p,dbl);
}

void Game::mouse(const SDL_Event& e) {
    // Hardware mouse: left select/box, right smart command, wheel zoom, middle drag pan.
    int lw,lh; SDL_GetWindowSize(window_,&lw,&lh);
    auto scale=[&](int x,int y){ return Vec2{float(x)*w_/std::max(1,lw),float(y)*h_/std::max(1,lh)}; };
    const Uint8* keys=SDL_GetKeyboardState(nullptr);
    bool shift=keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
    if (e.type==SDL_MOUSEWHEEL) { if (e.wheel.which!=SDL_TOUCH_MOUSEID) cam_.zoom(e.wheel.y>0 ? 1.12f : 1/1.12f); return; }
    if (e.type==SDL_MOUSEBUTTONDOWN) {
        if (e.button.which==SDL_TOUCH_MOUSEID) return;
        Vec2 p=scale(e.button.x,e.button.y);
        mouseDown_=p; mouseDrag_=false; mouseLeft_=e.button.button==SDL_BUTTON_LEFT;
        return;
    }
    if (e.type==SDL_MOUSEMOTION) {
        if (e.motion.which==SDL_TOUCH_MOUSEID) return;
        Vec2 p=scale(e.motion.x,e.motion.y);
        if (e.motion.state&SDL_BUTTON_MMASK) { cam_.aspect=float(w_)/float(h_); cam_.pan(norm(scale(e.motion.x-e.motion.xrel,e.motion.y-e.motion.yrel)),norm(p),m_.terrain.map); }
        if ((e.motion.state&SDL_BUTTON_LMASK) && std::hypot(p.x-mouseDown_.x,p.y-mouseDown_.y)>6) { mouseDrag_=true; marquee_=std::pair{mouseDown_,p}; }
        return;
    }
    if (e.type==SDL_MOUSEBUTTONUP) {
        if (e.button.which==SDL_TOUCH_MOUSEID) return;
        Vec2 p=scale(e.button.x,e.button.y);
        if (e.button.button==SDL_BUTTON_LEFT) {
            if (mouseDrag_) { boxSelect(mouseDown_,p,shift); marquee_.reset(); mouseDrag_=false; return; }
            for (int i=int(buttons_.size())-1;i>=0;--i) if (buttons_[i].hit(p.x,p.y)) {
                auto b=buttons_[i];
                if (b.act==Act::Minimap) { Vec2 at; minimapPoint(b,p,at); cam_.focus={at.x,at.y,0}; cam_.clamp(m_.terrain.map); }
                else activate(b,false,false);
                return;
            }
            bool keep=multiHeld_; multiHeld_=shift || keep;
            if (mode_!=Mode::Normal) tapWorld(p,false);
            else {
                int t=pick(p);
                auto* x=w().get(t);
                if (x && mine(*x)) tapWorld(p,false);
                else if (x) select({t},false);
                else if (!shift) selection_.clear();
            }
            multiHeld_=keep;
        } else if (e.button.button==SDL_BUTTON_RIGHT) {
            for (auto& b : buttons_) if (b.act==Act::Minimap && b.hit(p.x,p.y)) {
                Vec2 at; minimapPoint(b,p,at); issue({Command::Move,0,selectedUnits(),at}); return;
            }
            if (mode_==Mode::Place || mode_==Mode::Reticle || mode_==Mode::AttackMove) { mode_=Mode::Normal; return; }
            command(p,pick(p),false);
        }
    }
}

void Game::key(const SDL_Event& e) {
    if (e.type!=SDL_KEYDOWN) return;
    auto k=e.key.keysym.sym;
    bool ctrl=e.key.keysym.mod&KMOD_CTRL;
    auto units=selectedUnits();
    auto press=[&](Act a){ for (auto& b : buttons_) if (b.act==a) { activate(b,false,false); return; } };
    if (k==SDLK_AC_BACK || k==SDLK_ESCAPE) {
        if (mode_!=Mode::Normal) mode_=Mode::Normal;
        else if (paused_) { paused_=false; if (audio_) audio_->pause(false); }
        else { paused_=true; if (audio_) audio_->pause(true); }
        return;
    }
    if (k>=SDLK_1 && k<=SDLK_5) {
        int g=int(k-SDLK_1);
        Button b{Act::Group,g};
        activate(b,false,ctrl);
        return;
    }
    switch (k) {
    case SDLK_a: if (!units.empty()) mode_=Mode::AttackMove; break;
    case SDLK_s: press(Act::Stop); break;
    case SDLK_g: press(Act::Guard); break;
    case SDLK_h: press(Act::Stand); break;
    case SDLK_p: press(Act::Passive); break;
    case SDLK_r: press(Act::Run); break;
    case SDLK_f: force_=!force_; break;
    case SDLK_b: if (!selectedPeasants().empty()) mode_=Mode::Tray; break;
    case SDLK_PERIOD: press(Act::Idle); break;
    case SDLK_COMMA: press(Act::Army); break;
    case SDLK_SPACE: center(selection_); break;
    case SDLK_LEFT: case SDLK_RIGHT: case SDLK_UP: case SDLK_DOWN: {
        float dx=k==SDLK_LEFT ? -.06f : k==SDLK_RIGHT ? .06f : 0, dy=k==SDLK_UP ? -.06f : k==SDLK_DOWN ? .06f : 0;
        cam_.aspect=float(w_)/float(h_); cam_.pan({.5f+dx,.5f+dy},{.5f,.5f},m_.terrain.map);
        break;
    }
    case SDLK_EQUALS: case SDLK_PLUS: cam_.zoom(1.12f); break;
    case SDLK_MINUS: cam_.zoom(1/1.12f); break;
    default: break;
    }
}

void Game::handle(const SDL_Event& e) {
    switch (e.type) {
    case SDL_FINGERDOWN: case SDL_FINGERUP: case SDL_FINGERMOTION: finger(e); break;
    case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP: case SDL_MOUSEMOTION: case SDL_MOUSEWHEEL: mouse(e); break;
    case SDL_KEYDOWN: key(e); break;
    default: break;
    }
}

// ------------------------------------------------------------ loop
void Game::events() {
    auto& world=w();
    const auto& cat=m_.catalog;
    for (auto& ev : world.events) {
        switch (ev.type) {
        case Event::Died:
            if (ev.entity>=0 && size_t(ev.entity)<world.entities().size() && world.entities()[ev.entity].kind==Kind::Unit) {
                const auto& d=world.entities()[ev.entity];
                corpses_.push_back({d.type,{d.pos.x,d.pos.y,d.z},d.facing-kPi/2,clock_,d.owner});
                if (audio_ && world.visible(me(),d.pos) && (world.random()%3)==0) audio_->speech(d.type,SoundBank::Voice::Death,.7f);
            }
            break;
        case Event::Hit:
            if (world.visible(me(),ev.pos)) {
                combatUntil_=clock_+12;
                if (audio_) {
                    auto* t=world.get(ev.entity);
                    Vec2 s=norm(project({ev.pos.x,ev.pos.y,0}));
                    float vol=(s.x>-.2f && s.x<1.2f && s.y>-.2f && s.y<1.2f) ? 1.f : .35f;
                    audio_->impact(ev.value,t && t->kind==Kind::Building,vol);
                }
            }
            break;
        case Event::Attack:
            if (world.visible(me(),ev.pos)) {
                combatUntil_=clock_+12;
                if (audio_) { auto w2=cat.rules->weapons.find(ev.value); if (w2!=cat.rules->weapons.end() && w2->second.integer("Class")==1) audio_->impact(ev.value,false,.5f); }
            }
            break;
        case Event::Birds: if (world.explored(me(),ev.pos)) birds_.push_back({{ev.pos.x,ev.pos.y,m_.terrain.map.floor(ev.pos.x,ev.pos.y)},clock_}); break;
        case Event::Built: if (ev.player==me() && audio_) { audio_->clanEffect(world.players()[me()].clan,"SFXBuildingComplete"); toast(shortName(cat.building(ev.value).name)+" complete"); } break;
        case Event::Trained: if (ev.player==me()) toast(shortName(cat.unit(ev.value).name)+" trained"); break;
        case Event::Summon: if (ev.player==me()) toast(shortName(cat.unit(ev.value).name)+" has arrived"); break;
        case Event::Gear: if (ev.player==me() && world.get(ev.entity) && world.get(ev.entity)->kind==Kind::Building) toast("Battle gear ready"); break;
        default: break;
        }
    }
    world.events.clear();
    std::erase_if(corpses_,[&](auto& c){ return clock_-c.time>4; });
    std::erase_if(birds_,[&](auto& b){ return clock_-b.second>2.5f; });
}

void Game::simulate(float dt) {
    if (paused_ || w().over()) return;
    accumulator_+=dt*float(m_.args.speed);
    int steps=0;
    while (accumulator_>=Dt && steps<8*m_.args.speed) {
        auto& ents=w().entities();
        prev_.resize(ents.size());
        for (auto& e : ents) prev_[e.id]=e.pos;
        for (auto& b : m_.brains) b.update(w());
        w().step();
        events();
        accumulator_-=Dt; ++steps;
        if (w().tick()%4==0) renderer_->fog(w().fog(me()),w().fogWidth(),w().fogHeight());
        if (w().tick()%(TickHz*10)==0) {
            const auto& a=w().players()[0]; const auto& b=w().players()[1];
            logInfo("match t=%.0f pop=%d,%d rice=%d,%d water=%d,%d yy=%d,%d kills=%d,%d commands=%d",w().seconds(),w().population(0),w().population(1),
                    int(a.rice),int(b.rice),int(a.water),int(b.water),a.points,b.points,a.kills,b.kills,commands_);
        }
        if (w().over()) break;
    }
    if (accumulator_>Dt*4) accumulator_=0;  // drop backlog after a stall
    if (audio_) audio_->music(m_.args.clan,clock_<combatUntil_);
    std::erase_if(selection_,[&](int id){ auto* e=w().get(id); return !e || e->hidden; });
}

void Game::run() {
    auto previous=Clock::now(), window=previous;
    std::vector<float> frames;
    bool active=true, done=false;
    while (!done) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type==SDL_QUIT) { done=true; break; }
            if (e.type==SDL_APP_WILLENTERBACKGROUND) { active=false; fingers_.clear(); if (audio_) audio_->pause(true); }
            else if (e.type==SDL_APP_DIDENTERFOREGROUND) {
                active=true; previous=Clock::now(); insets_=os_.insets(); if (audio_ && !paused_) audio_->pause(false);
            } else if (e.type==SDL_WINDOWEVENT && e.window.event==SDL_WINDOWEVENT_SIZE_CHANGED) {
                SDL_GL_GetDrawableSize(window_,&w_,&h_); renderer_->resize(w_,h_); insets_=os_.insets();
            } else handle(e);
        }
        if (done) break;
        if (!active) { SDL_Delay(30); continue; }
        auto now=Clock::now();
        float dt=std::min(.1f,std::chrono::duration<float>(now-previous).count());
        previous=now; clock_+=dt;
        simulate(dt);
        cam_.aspect=float(w_)/float(h_);
        layout();
        drawWorld();
        drawHud();
        SDL_GL_SwapWindow(window_);
        if (!logged_) { logged_=true; os_.text("showStatus",""); logInfo("hud_ready buttons=%zu u=%.0f",buttons_.size(),u()); }
        // Re-log the HUD whenever its button set changes so device tests can target real controls.
        std::string signature;
        for (auto& b : buttons_) signature+=std::to_string(int(b.act))+":"+std::to_string(b.value)+":"+std::to_string(int(b.x))+","+std::to_string(int(b.y))+";";
        if (signature!=layoutSignature_) {
            layoutSignature_=signature;
            logInfo("hud_layout buttons=%zu",buttons_.size());
            for (auto& b : buttons_) logInfo("hud_button act=%d value=%d x=%.0f y=%.0f w=%.0f h=%.0f on=%d",int(b.act),b.value,b.x,b.y,b.w,b.h,int(b.on));
        }
        if (w().over() && !overLogged_) {
            overLogged_=true;
            int win=w().winner();
            logInfo("match_over winner=%d clan=%d seconds=%.0f kills=%d,%d sounds_played=%d sounds_decoded=%d audio_device=%d",win,
                    win>=0 ? w().players()[win].clan : -1,w().seconds(),w().players()[0].kills,w().players()[1].kills,
                    audio_ ? audio_->played() : 0,audio_ ? audio_->decoded() : 0,audio_ && audio_->ready() ? 1 : 0);
            if (audio_) audio_->clanSpeech(w().players()[me()].clan,win==me() ? "SpeechFXVictory" : "SpeechFXLoss");
        }
        auto present=Clock::now();
        frames.push_back(std::chrono::duration<float,std::milli>(present-now).count()+dt*0);
        float elapsed=std::chrono::duration<float>(present-window).count();
        if (elapsed>=5) {
            size_t n=frames.size();
            std::vector<float> sorted=frames; std::nth_element(sorted.begin(),sorted.begin()+(n-1)*95/100,sorted.end());
            logInfo("frames=%zu seconds=%.2f fps=%.1f p95_ms=%.1f entities=%zu",n,elapsed,n/elapsed,sorted[(n-1)*95/100],w().entities().size());
            frames.clear(); window=present;
        }
    }
}
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_org_battlerealms_skirmish_LibraryActivity_mapNames(JNIEnv* env,jclass,jint fd) {
    try {
        Archive a(fileFromFd(fd));
        std::vector<std::string> names;
        for (auto& e:a.list()) {
            auto k=canonical(e.path);
            if (k.ends_with(".sam") || k.ends_with(".bre")) names.push_back(e.path);
        }
        auto cls=env->FindClass("java/lang/String");
        auto result=env->NewObjectArray(jsize(names.size()),cls,nullptr);
        for (size_t i=0;i<names.size();++i) {
            auto s=env->NewStringUTF(names[i].c_str());
            env->SetObjectArrayElement(result,jsize(i),s); env->DeleteLocalRef(s);
        }
        return result;
    } catch (const std::exception& e) {
        env->ThrowNew(env->FindClass("java/io/IOException"),e.what());
        return nullptr;
    }
}

extern "C" int SDL_main(int argc,char** argv) {
    Platform platform;
    SDL_Window* window=nullptr;
    SDL_GLContext gl=nullptr;
    try {
        auto args=parse(argc,argv);
        SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS,"0");
        SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS,"0");
        SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON,"1");
        require(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS)==0,SDL_GetError());
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,0);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,24);
        window=SDL_CreateWindow("Battle Realms",0,0,960,540,SDL_WINDOW_OPENGL|SDL_WINDOW_FULLSCREEN_DESKTOP|SDL_WINDOW_ALLOW_HIGHDPI);
        require(window!=nullptr,SDL_GetError());
        gl=SDL_GL_CreateContext(window);
        require(gl!=nullptr,SDL_GetError());
        SDL_GL_SetSwapInterval(1);
        auto t0=Clock::now();
        platform.text("showStatus","Loading "+args.map+"…");
        Match match([&](const std::string& p){ return platform.open(p); },args);
        for (auto& w : match.terrain.warnings) logWarn("asset_warning %s",w.c_str());
        for (auto& w : match.catalog.warnings) logWarn("asset_warning %s",w.c_str());
        logInfo("match_loaded seconds=%.2f models=%zu units=%zu",std::chrono::duration<float>(Clock::now()-t0).count(),match.models.size(),match.world->entities().size());
        Game game(window,platform,match);
        game.run();
    } catch (const std::exception& e) {
        __android_log_print(ANDROID_LOG_ERROR,"BRSkirmish","game_failed reason=%s",e.what());
        platform.text("showProblem",e.what());
        SDL_Event event;
        while (SDL_WaitEvent(&event) && event.type!=SDL_QUIT) {}
    }
    if (gl) SDL_GL_DeleteContext(gl);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
