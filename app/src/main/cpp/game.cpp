// Native Skirmish: live simulation, 3D view, touch-first HUD, mouse/keyboard and audio.
#include "ai.hpp"
#include "audio.hpp"
#include "campaign.hpp"
#include "canvas.hpp"
#include "menu.hpp"
#include "net.hpp"
#include "platform.hpp"
#ifdef BR_VERIFY_CONTEXT_LOSS
#include <EGL/egl.h>
#endif
#include "renderer.hpp"
#include "visual_fx.hpp"
#include "event_feedback.hpp"
#include "chrome.hpp"
#include "skin.hpp"
#include "mobile.hpp"
#include "skirmish_save.hpp"
#include <chrono>
#include <map>
#include <numbers>
#include <sstream>

using namespace br;
using namespace br::sim;

namespace {
using Clock=std::chrono::steady_clock;
// Runs one frame stage and prefixes any failure with the stage name, so game_failed says where it broke.
template<class F> void stage(const char* name,F&& f) {
    try { f(); }
    catch (const std::exception& e) { throw std::runtime_error(std::string(name)+": "+e.what()); }
}
constexpr float kPi=std::numbers::pi_v<float>;
constexpr float defaultYaw=Camera::defaultYaw;
constexpr float kMarkerSeconds=1.4f;   // lifetime of an order's ground ripple and arrow

struct Args {
    MenuChoice::Mode mode{MenuChoice::Mode::Skirmish};
    std::string map{"[ZE] Crescent Island.bre"}, profile{"kenji"}, missionId;
    std::optional<MissionScript> missionScript;
    bool resumeMission{};
    std::shared_ptr<const std::vector<MissionScript>> missions;
    std::optional<MissionSave> skirmishResume;
    int clan{0}, enemy{3}, speed{1}, hud{100}, town{1}, army{2}, localPlayer{0}, difficulty{1};
    bool autoplay{}, left{}, twist{}, invertPan{}, audio{true}, menu{}, fogOfWar{true};
    std::vector<sim::PlayerSlot> slots;
    std::shared_ptr<net::LanSession> lan;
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
        else if (k=="twist") a.twist=v=="1"; else if (k=="invertPan") a.invertPan=v=="1"; else if (k=="audio") a.audio=v=="1"; else if (k=="menu") a.menu=v=="1";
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
    std::unique_ptr<MissionRuntime> campaign;
    std::vector<MissionJournalEntry> missionJournal;
    std::vector<Brain> brains;
    Args args;
    Profile enemyProfile, ownProfile;
    SkirmishConfig skirmish;
    Match(const OpenAsset& open,const Args& a)
        : rules(open("Battle Realms.xlsx")),
          terrain(a.mode==MenuChoice::Mode::Campaign && a.missionScript && !a.missionScript->heroType.empty()
                  ? loadCampaignTerrain(open,a.map) : loadTerrain(open,a.map)),
          args(a) {
        catalog=Catalog::build(rules);
        Archive archive(open("Models/Models.H2O"));
        ModelLibrary library(archive);
        std::set<int> clans{a.clan,a.enemy};
        for (const auto& sl : a.slots) clans.insert(sl.clan);
        std::set<int> extraUnits,extraBuildings;
        if (a.missionScript && !a.missionScript->heroType.empty()) {
            const auto& script=*a.missionScript;
            extraUnits.insert(std::stoi(script.heroType));
            for (const auto& p:terrain.map.cast) if (script.cast.contains(p.slot))
                (p.building?extraBuildings:extraUnits).insert(p.type);
            for (const auto& t:script.triggers) for (const auto& act:t.actions) if (act.kind==MissionActionKind::Spawn) {
                auto name=act.select.type; bool unit=act.select.kind==MissionKind::Unit;
                int type=std::isdigit(static_cast<unsigned char>(name.front())) ? std::stoi(name) :
                    unit ? rules.unitCode(name) : rules.buildingCode(name);
                if (type>=0) (unit?extraUnits:extraBuildings).insert(type);
            }
        }
        catalog.measure(library,clans,models,extraUnits,extraBuildings);
        try {
            Archive textures(open("Textures/Textures.H2O"));
            models.emplace("@rice",riceModel(textures,0,catalog.warnings));
        } catch (const std::exception& e) { catalog.warnings.push_back(std::string("rice_model fallback=disc reason=")+e.what()); }
        auto profile=[&](const std::string& name) {
            try { auto f=open("AIProfiles/"+name+".ini"); auto b=readAll(f); return parseProfile({reinterpret_cast<const char*>(b.data()),b.size()}); }
            catch (const std::exception& e) { logWarn("ai_profile name=%s fallback=default reason=%s",name.c_str(),e.what()); return Profile{}; }
        };
        std::set<uint32_t> kinds;
        for (auto& p : terrain.map.props) kinds.insert(p.kind);
        int propKinds=0;
        for (auto k : kinds) {
            const auto& name=terrain.map.objectNames[k];
            auto descriptor=rules.propDescriptor(name);
            if (descriptor.empty()) continue;
            try {
                auto m=library.load(descriptor,name,catalog.warnings);
                if (!m.vertices.empty()) { models.emplace("@prop:"+name,std::move(m)); ++propKinds; }
            } catch (const std::exception& e) { catalog.warnings.push_back("prop_model kind="+name+" fallback=skip reason="+e.what()); }
        }
        logInfo("map_props placed=%zu kinds=%d",terrain.map.props.size(),propKinds);
        enemyProfile=profile(a.profile);
        ownProfile=profile("kenji");
        restart();
        if (campaign && args.resumeMission) {
            const auto saved=decodeMissionSave(readMissionFile(missionStorage(campaign->script().id)));
            replayMission(saved,*world,*campaign); missionJournal=saved.commands;
            logInfo("mission_restored id=%s tick=%llu hash=%llu",campaign->script().id.c_str(),
                    (unsigned long long)world->tick(),(unsigned long long)world->stateHash());
            args.resumeMission=false;
        }
        if (!campaign && args.skirmishResume) {
            const auto& saved=*args.skirmishResume;
            replaySkirmish(saved,skirmish,*world,brains); missionJournal=saved.commands;
            logInfo("skirmish_restored tick=%llu hash=%llu",(unsigned long long)world->tick(),(unsigned long long)world->stateHash());
            args.skirmishResume.reset();
        }
    }
    void restart() {
        MatchSetup setup;
        if (!args.slots.empty()) {
            setup.slots=args.slots;
            if (args.autoplay && !setup.slots.empty()) setup.slots[0].ai=true;
        } else {
            setup.players={{args.clan,args.autoplay},{args.enemy,true}};
        }
        setup.town=args.town; setup.army=args.army; setup.fogOfWar=args.fogOfWar;
        setup.seed=(args.lan && args.lan->active()) ? args.lan->lobby().seed
                   : (uint32_t(Clock::now().time_since_epoch().count()&0x7fffffff)|1);
        if (args.mode==MenuChoice::Mode::Campaign) {
            require(args.missionScript.has_value(),"Missing independent mission definition");
            setup.scripted=true; setup.spawnWildlife=false; setup.fogOfWar=true; setup.seed=args.missionScript->seed;
            setup.slots={{args.missionScript->playerClan,false,0,0,"Player"},{args.missionScript->enemyClan,false,1,4,"Hostile patrol"}};
            if (!args.missionScript->heroType.empty()) setup.slots.push_back({args.missionScript->playerClan,false,0,2,"Allies"});
        }
        if (args.mode==MenuChoice::Mode::Skirmish && args.skirmishResume) {
            skirmish=skirmishConfig(*args.skirmishResume); setup=skirmish.setup;
        } else skirmish={args.map,args.profile,setup,args.difficulty,args.localPlayer,args.speed};
        world=std::make_unique<World>(catalog,terrain.map,setup);
        brains.clear();
        for (size_t i=0;i<world->players().size();++i) {
            if (world->players()[i].ai) {
                auto diff=Difficulty(std::clamp(args.difficulty,0,2));
                brains.emplace_back(int(i), i==0 ? ownProfile : enemyProfile, diff);
            }
        }
        campaign.reset();
        missionJournal.clear();
        if (args.mode==MenuChoice::Mode::Campaign) {
            campaign=std::make_unique<MissionRuntime>(*args.missionScript,*world);
            logInfo("mission_started id=%s seed=%u",campaign->script().id.c_str(),setup.seed);
        }
    }
    void saveMission() {
        require(!world->over() && !(args.lan && args.lan->active()),"No active local game to save");
        if (!campaign) {
            MissionSave s=saveSkirmish(skirmish,*world,missionJournal);
            writeMissionFile(privateStorage("skirmish.save"),encodeMissionSave(s));
            logInfo("skirmish_saved tick=%llu hash=%llu commands=%zu",(unsigned long long)s.tick,(unsigned long long)s.worldHash,s.commands.size());
            return;
        }
        MissionSave s{campaign->script().id,campaign->save(),campaign->script().fingerprint,world->tick(),world->stateHash(),missionJournal};
        writeMissionFile(missionStorage(s.missionId),encodeMissionSave(s));
        logInfo("mission_saved id=%s tick=%llu hash=%llu commands=%zu",s.missionId.c_str(),(unsigned long long)s.tick,(unsigned long long)s.worldHash,s.commands.size());
    }
};

enum class Act {
    None, Pause, Resume, Restart, Exit, HudUp, HudDown, LeftHand, Twist, North,
    Group, Zen, Idle, Army, BoxSelect, Minimap, AttackMove, ForceMove, Run, Guard, Stand, Passive, Stop,
    Stances, Multi, Build, WaterRice, BuildPick, Confirm, CancelMode, Ability, CallPeasant, Summon, Gear, Center, PeasantFilter, Selection,
    Portrait, Dismount, Ungarrison, TowerPower, Upgrade, Demolish, Technique, ChooseDragon, ChooseSerpent, DismissDialogue, Patrol, InvertPan,
    Objectives, SaveMission, Rally, AttackAlert, Settings, Slider, Fps, SettingsBack, TestDialogue, LoadSkirmish, NextChapter
};
enum class Look : uint8_t { Plain, Round, Tile, Pill, Chip };
struct Button {
    Act act{Act::None}; int value{-1};
    float x{},y{},w{},h{};
    std::string label, badge;
    bool on{}, enabled{true}, round{};
    float ring{-1};
    Sprite icon;          // Interface.H2O art; the label is the fallback when it is missing
    Look look{Look::Plain};
    std::string sub;      // caption under the icon (costs)
    bool hit(float px,float py) const { return px>=x && px<=x+w && py>=y && py<=y+h; }
};
// Clan-themed HUD art resolved once from the installed Interface.H2O.
struct Art {
    std::array<Sprite,4> slot;           // rice, water, yin-yang, population readouts from <Clan>_Backing_Left
    Sprite yinyang, crest, panelRight, panelMiddle, roofMiddle, roofLeft;
    Sprite stop, guard, stand, passive, attack, patrol, run, build, water, cancel, look, menu, idle, army, call, stances, multi, highlight;
    Sprite menuButton, portraitFrame, portraitEnemy, portraitHighlight;
    Sprite meterLarge, meterSmall, meterFull, barFull, barCover;
    Sprite arrow, arrowNext, compass, dismount, callHorse, exitTower, demolish, alertFire;
    std::array<Sprite,5> group;
};
enum class Mode { Normal, AttackMove, Reticle, Tray, Place, WaterRice, Patrol, Rally };
struct Finger {
    SDL_FingerID id; Vec2 start, pos, last; Clock::time_point down; Uint32 downTick{};
    int button{-1}; bool moved{}, world{}; enum { Tap, Pan, Box, Ghost, MinimapDrag } kind{Tap};
    Act action{Act::None}; int value{-1};
};
// Ground feedback for an order: expanding rings plus a dropping arrow, as on the PC console.
struct Marker { Vec3 at; float time; bool attack; int target{-1}; };
struct WorldFx { Vec3 at; float time; float life; float radius; Color color; bool shockwave{}; Renderer::AbilityVisual style{Renderer::AbilityVisual::Aura}; int effect{-1}; std::string descriptor; };
struct BloodBurst { Vec3 at; Vec2 direction; float damage,time; uint32_t seed; };
struct BuildingHit { int entity; Vec3 at; Vec2 direction; float damage,time,radius; uint32_t seed; };

class Game {
public:
    Game(SDL_Window* window,Platform& platform,Match& match)
        : window_(window), os_(platform), m_(match) {
        SDL_GL_GetDrawableSize(window_,&w_,&h_);
        density_=platform.density();
        insets_=platform.insets();
        hudScale_=float(match.args.hud)/100.f; left_=match.args.left; twist_=match.args.twist; invertPan_=match.args.invertPan;
        try { settings_=MobileSettings::decode(readMissionFile(privateStorage("mobile-settings.txt"))); }
        catch (const std::exception& e) { logWarn("settings_load_failed %s",e.what()); }
        loadGraphics();
        try {
            effects_=std::make_unique<EffectLibrary>([&](const std::string& path){return platform.open(path);});
            logInfo("%s","world_effects source=external_archives");
        } catch (const std::exception& e) { logWarn("world_effects unavailable reason=%s",e.what()); }
        if (match.args.audio) {
            audio_=std::make_unique<Audio>(m_.rules,[&](const std::string& p){ return os_.open(p); });
            audio_->setVolumes(settings_.volume);
            logAudioWarnings();
        }
        for (auto& [type,key] : m_.catalog.modelOf) if (auto it=m_.models.find(key); it!=m_.models.end() && !it->second.vertices.empty()) unitModel_[type]=&it->second;
        for (const auto& [type,art]:m_.catalog.projectileArt)
            if (auto it=m_.models.find(art.modelKey); it!=m_.models.end() && !it->second.vertices.empty()) projectileModels_[type]=&it->second;
        if (auto it=m_.models.find("@rice"); it!=m_.models.end() && !it->second.vertices.empty()) riceModel_=&it->second;
        if (m_.catalog.horseWildType>=0 && unitModel_.count(m_.catalog.horseWildType)) horseModel_=unitModel_[m_.catalog.horseWildType];
        else if (m_.catalog.horseTrainedType>=0 && unitModel_.count(m_.catalog.horseTrainedType)) horseModel_=unitModel_[m_.catalog.horseTrainedType];
        for (auto& p : m_.terrain.map.props) {
            auto it=m_.models.find("@prop:"+m_.terrain.map.objectNames[p.kind]);
            if (it==m_.models.end()) continue;
            float yaw=2*std::atan2(p.rotation[3],p.rotation[0]);
            props_.push_back({&it->second,p.position,yaw,p.scale});
        }
        // Up to 8 distinct player colours from Data_TeamColors.
        for (size_t i=0;i<8;++i) {
            int colIdx=(i<w().players().size()) ? w().players()[i].colorIndex : int(i);
            auto c=m_.rules.teamColor(colIdx);
            teamColor_[i]={c[0],c[1],c[2],1};
        }
        for (auto& [type,key] : m_.catalog.buildingModelOf) if (auto it=m_.models.find(key); it!=m_.models.end() && !it->second.vertices.empty()) buildingModel_[type]=&it->second;
        minimapColors();
        reset();
        logInfo("game_args autoplay=%d speed=%d profile=%s hud=%d left=%d twist=%d audio=%d",int(match.args.autoplay),match.args.speed,
                match.args.profile.c_str(),match.args.hud,int(match.args.left),int(match.args.twist),int(match.args.audio));
        logInfo("game_ready map=%s clans=%d,%d viewport=%dx%d density=%.2f insets=%d,%d,%d,%d gl=%s",m_.args.map.c_str(),m_.args.clan,
                m_.args.enemy,w_,h_,density_,insets_[0],insets_[1],insets_[2],insets_[3],renderer_->driver().c_str());
    }
    enum class Outcome { Quit, Menu, Advance };
    const std::string& nextChapter() const { return nextChapter_; }
    Outcome run();
private:
    SDL_Window* window_;
    Platform& os_;
    Match& m_;
    int w_{},h_{};
    float density_{1}, hudScale_{1};
    bool left_{}, twist_{}, invertPan_{};
    std::array<int,4> insets_{};
    std::unique_ptr<Canvas> canvas_;
    std::unique_ptr<Skin> skin_;
    Art art_;
    Chrome chrome_;   // menu plates, dialog panel and winner star for the overlays
    int pressedButton_{-1};
    std::map<std::string,Sprite> sprites_;   // portraits and icons by record name
    const Model* riceModel_{};
    const Model* horseModel_{};
    struct Placed { const Model* model; Vec3 pos; float yaw; Vec3 scale; };
    std::vector<Placed> props_;
    std::array<Color,8> teamColor_{};
    Color team(const Entity& e) const { return e.owner>=0 && e.owner<8 ? teamColor_[size_t(e.owner)] : Color{.86f,.82f,.72f,1}; }
    std::vector<Marker> markers_;
    std::vector<WorldFx> fx_;
    std::vector<BloodBurst> bloodBursts_;
    std::vector<BuildingHit> buildingHits_;
    int bloodHits_{}, bloodPools_{};
    std::map<int,int> earlyConstruction_;
    std::optional<DialogueCue> dialogue_;
    std::deque<DialogueCue> dialogueQueue_;
    float dialogueUntil_{0};
    bool objectivesOpen_{true};
    uint32_t lanTurn_{0};
    bool lanWaiting_{false};
    bool stancesOpen_{};
    std::unique_ptr<Renderer> renderer_;
    std::unique_ptr<EffectLibrary> effects_;
    std::set<std::string> loggedFx_;
    size_t effectWarningsLogged_{};
    bool worldSprite(const char* name,Vec3 at,float width,float age,Color color={1,1,1,1},bool ground=false,uint32_t phase=0,bool additive=false,Vec3 direction={}) {
        if (!effects_) return false;
        const auto* s=effects_->sprite(name);
        bool drawn=s && renderer_->sprite(*s,at,width,age,color,ground,phase,additive,direction);
        if (drawn && loggedFx_.insert(name).second) logInfo("world_sprite name=%s frames=%zu",name,s->frames.size());
        return drawn;
    }
    bool effectFrame(int id,const std::string& fallback,Vec3 at,float width,float age,float alpha,bool trail=false,Vec3 direction={}) {
        if (!effects_) return false;
        std::string name=fallback;
        if (auto it=m_.rules.effects.find(id); it!=m_.rules.effects.end() && it->second.contains("FileName") &&
            !it->second.text("FileName").empty()) name=it->second.text("FileName");
        if (name.empty()) return false;
        if (canonical(name).ends_with(".uva")) return worldSprite(name.c_str(),at,width,age,{1,1,1,alpha},false,0,trail,direction);
        const auto* layers=&effects_->effect(name);
        if (layers->empty() && name!=fallback && !fallback.empty()) {
            if (canonical(fallback).ends_with(".uva")) return worldSprite(fallback.c_str(),at,width,age,{1,1,1,alpha},false,0,trail,direction);
            name=fallback;
            layers=&effects_->effect(name);
        }
        EmitterSpec emitter;
        if (auto it=m_.rules.effects.find(id); it!=m_.rules.effects.end()) {
            const auto& row=it->second;
            auto value=[&](const char* key,float fallback){return row.contains(key) ? float(row.number(key)) : fallback;};
            emitter.rate=value("EmitterRate",emitter.rate);
            emitter.lifetime=value("EmitterLifetime",emitter.lifetime);
            emitter.speed=value("EmitterSpeed",emitter.speed);
            emitter.gravity=value("EmitterGravity",emitter.gravity);
            emitter.startScale=value("EmitterStartScale",emitter.startScale);
            emitter.endScale=value("EmitterEndScale",emitter.endScale);
            emitter.startAlpha=value("EmitterStartAlpha",emitter.startAlpha);
            emitter.endAlpha=value("EmitterEndAlpha",emitter.endAlpha);
        }
        bool drawn=false; size_t i=0;
        for (const auto* asset:*layers) {
            if (i>=8) break;
            if (trail) drawn=renderer_->sprite(*asset,at,width,age,{1,1,1,alpha},false,uint32_t(i),true,direction) || drawn;
            else for (auto& particle:sampleEmitter(emitter,age,uint32_t(i+1),3)) {
                Vec3 p=at+particle.offset*width+Vec3{0,0,.25f+float(i)*.13f};
                drawn=renderer_->sprite(*asset,p,width*particle.scale,particle.age,{1,1,1,alpha*particle.alpha},false,particle.phase) || drawn;
            }
            ++i;
        }
        if (drawn && loggedFx_.insert(name).second)
            logInfo("effect_sprite descriptor=%s layers=%zu",name.c_str(),i);
        while (effectWarningsLogged_<effects_->warnings.size()) {
            const auto& warning=effects_->warnings[effectWarningsLogged_++];
            if (effectWarningsLogged_<=25) logWarn("world_effect_warning %s",warning.c_str());
        }
        return drawn || (!layers->empty() && emitter.rate==0);
    }
    std::unique_ptr<Audio> audio_;
    size_t audioWarningsLogged_{};
    std::array<float,size_t(Audio::AbilityCue::Count)> lastAbilityCue_{};
    void logAudioWarnings(const Event* ev=nullptr) {
        if (!audio_) return;
        const auto& warnings=audio_->warnings();
        while (audioWarningsLogged_<warnings.size()) {
            const auto& warning=warnings[audioWarningsLogged_++];
            if (ev) logWarn("audio_warning event=%s entity=%d value=%d player=%d %s",
                            eventName(ev->type),ev->entity,ev->value,ev->player,warning.c_str());
            else logWarn("audio_warning %s",warning.c_str());
        }
    }
    std::map<int,const Model*> unitModel_, buildingModel_, projectileModels_;
    std::set<std::pair<int,bool>> projectileVisualLogged_;
    Camera cam_;
    std::vector<int> selection_, boxPeasants_;
    ControlGroups groups_;
    AttackAlerts alerts_;
    MobileSettings settings_;
    bool settingsOpen_{};
    float fps_{};
    std::vector<Button> buttons_;
    std::map<SDL_FingerID,Finger> fingers_;
    Mode mode_{Mode::Normal};
    int ghostType_{-1}; Vec2 ghost_{};
    bool force_{}, paused_{}, multiHeld_{}, boxMode_{};
    int multiFinger_{-1};
    std::string toast_; float toastUntil_{};
    float clock_{}, accumulator_{};
    float animClock_{};   // animation time: advances with the simulation speed, stops while paused
    std::vector<Vec2> prev_;
    std::vector<std::pair<Vec3,float>> birds_;
    struct LastTap { Act act{Act::None}; int value{-2}; int entity{-1}; Vec2 at{}; Clock::time_point when{}; } lastTap_;
    size_t idleCursor_{};
    std::vector<std::array<float,3>> minimap_;
    int miniW_{}, miniH_{};
    bool logged_{}, overLogged_{}, toMenu_{}, advancing_{};
    std::string nextChapter_;
    std::string layoutSignature_, cameraSignature_, missionObjectiveSignature_;
    std::optional<Vec2> focusedObjective_;
    float objectivePulseUntil_{};
    float cameraMoved_{-1};
    float combatUntil_{};
    Vec2 mouseDown_{}; bool mouseDrag_{}, mouseLeft_{};
    int commands_{};
    // Mouse box
    std::optional<std::pair<Vec2,Vec2>> marquee_;

    World& w() { return *m_.world; }
    const World& w() const { return *m_.world; }
    // Cap HUD unit size relative to viewport height so smaller/high-DPI phones never get an oversized HUD.
    float u() const {
        float base=std::min(42.f*density_,float(h_)*0.090f);
        float sw=float(w_-insets_[0]-insets_[2]), sh=float(h_-insets_[1]-insets_[3]);
        return std::max(1.f,std::min({std::max(26.f*density_,base)*hudScale_,sh*.105f,sw*.052f}));
    }
    float pad() const { return std::max(4.f*density_,u()*0.16f); }
    float font() const { return u()*0.32f; }
    float edge(float fraction) const { return std::clamp(float(h_)*fraction,7.f,18.f); }
    float safeL() const { return insets_[0]+edge(.013f); }
    float safeT() const { return insets_[1]+edge(.011f); }
    float safeR() const { return float(w_-insets_[2])-edge(.013f); }
    float safeB() const { return float(h_-insets_[3])-edge(.015f); }
    int me() const { return std::clamp(m_.args.localPlayer,0,std::max(0,int(w().players().size())-1)); }

    void reset() {
        selection_.clear(); boxPeasants_.clear(); groups_.clear(); alerts_={}; settingsOpen_=false;
        mode_=Mode::Normal; force_=false; paused_=false; boxMode_=false; prev_.clear(); fx_.clear(); overLogged_=false; nextChapter_.clear();
        bloodBursts_.clear(); buildingHits_.clear(); bloodHits_=bloodPools_=0;
        earlyConstruction_.clear();
        dialogue_.reset(); dialogueQueue_.clear(); dialogueUntil_=0; objectivesOpen_=true; lanTurn_=0; lanWaiting_=false;
        missionObjectiveSignature_.clear(); focusedObjective_.reset();
        if (audio_) audio_->stopDialogue();
        auto start=w().players()[me()].start;
        cam_.focus={start.x,start.y,m_.terrain.map.floor(start.x,start.y)};
        float inches=float(h_)/std::max(1.f,density_*160.f);
        cam_.half=std::clamp(4.2f*inches,9.f,15.f); cam_.yaw=defaultYaw;
        if (audio_) audio_->music(w().players()[me()].clan,m_.campaign && m_.campaign->music()=="combat");
        missionCues();
        renderer_->fog(w().fog(me()),w().fogWidth(),w().fogHeight());
    }
    void loadGraphics() {
        // Release stale names before allocating new ones in the recovered context.
        renderer_.reset(); skin_.reset(); sprites_.clear(); art_={}; chrome_={}; canvas_.reset();
        constexpr int cellW=40, cellH=56;
        canvas_=std::make_unique<Canvas>(cellW,cellH,os_.glyphs(cellW,cellH),os_.advances(cellH));
        try {
            skin_=std::make_unique<Skin>(os_.open("Interface/Interface.H2O"),*canvas_,w().players()[me()].clan);
            loadArt();
            for (auto& warning:skin_->warnings) logWarn("hud_art_warning %s",warning.c_str());
            logInfo("hud_art clan=%s textures_ok=%d",skin_->clanName().c_str(),int(bool(art_.slot[0]) && bool(art_.stop)));
        } catch (const std::exception& e) {
            logWarn("hud_art fallback=text reason=%s",e.what()); skin_.reset();
        }
        renderer_=std::make_unique<Renderer>(m_.terrain.map,m_.terrain.tiles,m_.models);
        renderer_->resize(w_,h_);
        try {
            Archive textures(os_.open("Textures/Textures.H2O"));
            renderer_->setBloodDecal(decodeTga(textures.read("Decals/death_blood1.tga")));
            logInfo("%s","blood_decal source=external_texture");
        } catch (const std::exception&) {
            try {
                Archive effects(os_.open("Effects/Effects.H2O"));
                renderer_->setBloodDecal(decodeTga(effects.read("death_blood1b.tga")));
                logInfo("%s","blood_decal source=external_effect");
            } catch (const std::exception&) { logInfo("%s","blood_decal source=procedural"); }
        }
        renderer_->fog(w().fog(me()),w().fogWidth(),w().fogHeight());
    }
    void toast(const std::string& s) { toast_=s; toastUntil_=clock_+2.8f; }
    void persistSettings() {
        try { writeMissionFile(privateStorage("mobile-settings.txt"),settings_.encode()); }
        catch (const std::exception& e) { logWarn("settings_save_failed %s",e.what()); }
    }
    float sliderValue(int i) const {
        return i<4 ? settings_.volume[size_t(i)] : ((i==4 ? settings_.pan : settings_.zoom)-.5f)/1.5f;
    }
    void slide(const Button& b,float x) {
        if (b.value<0 || b.value>5) return;
        float value=std::clamp((x-b.x-b.w*.10f)/(b.w*.80f),0.f,1.f);
        if (b.value<4) settings_.volume[b.value]=value;
        else if (b.value==4) settings_.pan=.5f+1.5f*value;
        else settings_.zoom=.5f+1.5f*value;
        if (audio_) audio_->setVolumes(settings_.volume);
    }
    void issue(Command c) {
        c.player=me();
        if (m_.args.lan && m_.args.lan->active()) {
            m_.args.lan->queueLocalCommand(c);
        } else {
            if (!w().over()) m_.missionJournal.push_back({w().tick(),c});
            if (m_.campaign) m_.campaign->issue(c,w()); else w().issue(c);
        }
        ++commands_;
        logInfo("command type=%d units=%zu target=%d value=%d point=%.1f,%.1f",int(c.type),c.units.size(),c.target,c.value,c.point.x,c.point.y);
    }
    void missionCues() {
        if (!m_.campaign) return;
        std::string signature;
        for (const auto& objective:m_.campaign->objectives()) signature+=objective.id+":"+std::to_string(int(objective.state))+";";
        if (signature!=missionObjectiveSignature_) {
            missionObjectiveSignature_=std::move(signature);
            for (const auto& objective:m_.campaign->objectives()) logInfo("mission_objective id=%s state=%d",objective.id.c_str(),int(objective.state));
        }
        for (auto& cue:m_.campaign->takeCues()) {
            if (cue.kind==MissionActionKind::Dialogue) {
                dialogueQueue_.push_back(std::move(cue.dialogue));
            } else if (cue.kind==MissionActionKind::Focus) {
                auto p=cue.point;
                cam_.focus={p.x,p.y,m_.terrain.map.floor(p.x,p.y)};
                focusedObjective_=p; objectivePulseUntil_=clock_+1.f;
                logInfo("mission_focus x=%.2f y=%.2f",p.x,p.y);
            } else if (cue.kind==MissionActionKind::Music && audio_) {
                audio_->music(w().players()[me()].clan,cue.music=="combat" || (cue.music=="auto" && clock_<combatUntil_));
            }
        }
        if (dialogue_ && clock_>=dialogueUntil_) { dialogue_.reset(); if (audio_) audio_->stopDialogue(); }
        if (!dialogue_ && !dialogueQueue_.empty()) {
            dialogue_=std::move(dialogueQueue_.front()); dialogueQueue_.pop_front();
            dialogueUntil_=clock_+std::clamp(3.f+float(dialogue_->text.size())*.055f,5.f,14.f);
            if (audio_ && !dialogue_->archive.empty()) audio_->dialogue([&](const std::string& p){return os_.open(p);},dialogue_->archive,dialogue_->wavHint);
            logInfo("mission_dialogue speaker=%s",dialogue_->speaker.c_str());
        }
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
        cam_.focus={c.x/n,c.y/n,m_.terrain.map.floor(c.x/n,c.y/n)}; cam_.clamp(m_.terrain.map);
    }
    void setRally(Vec2 at) {
        auto* b=selectedBuilding(); if (!b || !mine(*b)) { mode_=Mode::Normal; return; }
        int resource=int(Resource::None);
        for (const auto& r:w().rice()) if (r.active && (r.owner<0 || r.owner==me()) &&
            std::hypot(r.pos.x-at.x,r.pos.y-at.y)<3.f) { resource=int(Resource::Rice); break; }
        if (resource==int(Resource::None)) {
            int x=Grid::cellOf(at.x), y=Grid::cellOf(at.y);
            if (w().grid().water(x,y)) resource=int(Resource::Water);
            for (const auto& e:w().entities()) if (e.alive && e.owner==me() && e.complete && e.kind==Kind::Building &&
                m_.catalog.building(e.type).well && std::hypot(e.pos.x-at.x,e.pos.y-at.y)<5.f) resource=int(Resource::Water);
        }
        issue({Command::SetRally,0,{},at,b->id,resource}); mode_=Mode::Normal;
        toast("Rally point set");
    }
    void minimapColors();
    bool trainingDestination(const Entity& building) const {
        if (building.kind!=Kind::Building || !building.alive || !building.complete || !mine(building)) return false;
        for (int id : selection_) if (const auto* u=w().get(id);
                u && u->kind==Kind::Unit && mine(*u) && !u->hidden && m_.rules.recipe(building.type,u->type)) return true;
        return false;
    }
    void loadArt();
    Sprite sprite(const std::string& record);
    Sprite unitPortrait(int type);
    void drawButton(const Button& b);
    void drawBar(float x,float y,float w,float h,float f,Rgba fill,bool clanFill=false);
    void drawCard(const Button& b);
    void drawResources(float L,float T);
    void mark(Vec2 p,bool attack,int target);
    void layout();
    void drawWorld();
    void drawHud();
    void drawOverlay();
    void drawMinimap(const Button& b);
    int pick(Vec2 p,bool unitsOnly=false);
    void tapWorld(Vec2 p,bool doubleTap);
    void command(Vec2 p,int target,bool force);
    void boxSelect(Vec2 a,Vec2 b,bool add);
    void activate(const Button& b,bool doubleTap,bool longPress);
    MinimapView minimapView(const Button& b) const;
    void minimapPoint(const Button& b,Vec2 p,Vec2& world) const;
    void focusMinimap(const Button& b,Vec2 p,bool report);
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
        // Match PC <Clan>_Console.lsr: exclude non-buildable Rice Fields, dummy Reserved slots, and Burning states,
        // while INCLUDING all 4 Winter of the Wolf expansion buildings (Royal Academy, Flesh Crucible, Assassins Den, Forest Temple).
        if (b.clan!=clan || b.riceField || b.symbol.find("BURNING")!=std::string::npos ||
            b.symbol.find("RESERVE")!=std::string::npos || b.aiPriority<0) continue;
        out.push_back(id);
    }
    return out;
}

// ------------------------------------------------------------ art
void Game::loadArt() {
    auto& k=*skin_;
    const auto& clan=k.clanName();
    bool silver=(clan=="Lotus" || clan=="Wolf");
    // Trim inward slightly so there are no jagged sliced edges on the 4 readout strips.
    const float rows[4]={329,374,420,465};
    for (int i=0;i<4;++i) art_.slot[i]=k.crop(clan+"_Backing_Left",5,rows[i],236,36);
    art_.yinyang=k.get(clan=="Dragon" || clan=="Wolf" ? "Console_Yang" : "Console_Yin");
    art_.crest=k.get("Console_Chat_"+clan);
    art_.panelRight=k.crop(clan+"_Backing_Right",252,252,260,260);
    art_.panelMiddle=k.get(clan+"_Backing_Middle");
    art_.roofMiddle=k.get(clan+"_Backing_Top_Middle");
    art_.stop=k.get("Console_Button_Stop"); art_.guard=k.get("Console_Button_Guard");
    art_.stand=k.get("Console_Button_Stand_Ground"); art_.passive=k.get("Console_Button_Nonaggressive");
    art_.attack=k.get("Console_Button_Force_Attack"); art_.patrol=k.get("Console_Button_Patrol");
    // Use real boot/stamina icon for Run instead of purple Lotus 'Haste' spell orb.
    art_.run=k.get("Serpent_Button_Hobnailed_Boots");
    if (!art_.run) art_.run=k.get("Grant_Stamina");
    art_.build=k.get(silver ? "Console_Repair_Silver" : "Console_Repair");
    if (!art_.build) art_.build=k.get("Console_Repair");
    art_.water=k.clan("Button_Well");
    if (!art_.water) art_.water=k.get("Dragon_Button_Well");
    art_.cancel=k.clan("Button_Cancel");
    if (!art_.cancel) art_.cancel=k.get("Dragon_Button_Cancel");
    art_.look=k.get("Console_Look_Here"); art_.menu=k.get("Console_Menu");
    art_.idle=k.get(silver ? "Console_Alert_Idle_Peasant_Silver" : "Console_Alert_Idle_Peasant");
    if (!art_.idle) art_.idle=k.get("Console_Alert_Idle_Peasant");
    art_.army=k.get(silver ? "Console_Alert_Fight_Silver" : "Console_Alert_Fight");
    if (!art_.army) art_.army=k.get("Console_Alert_Fight");
    art_.alertFire=k.get(silver ? "Console_Alert_Fire_Silver" : "Console_Alert_Fire");
    art_.call=k.clan("Button_Peasant_Creation_On"); art_.stances=k.get("Console_Fight_Here");
    art_.highlight=k.clan("Button_Highlight");
    if (!art_.highlight) art_.highlight=k.get("Dragon_Button_Highlight");
    art_.menuButton=k.clan("In_Game_Menu_Button");
    art_.portraitFrame=k.get("Console_Portrait_Ally"); art_.portraitEnemy=k.get("Console_Portrait_Enemy");
    art_.portraitHighlight=k.get("Console_Portrait_Highlight");
    // Real Battle Realms meters and glossy progress bar cover (Console_Progress_Bar_Empty is transparent zeros).
    art_.meterLarge=k.get("Console_Meter_Large");
    art_.meterSmall=k.get("Console_Meter_Small");
    art_.meterFull=k.get("Console_Meter_Full");
    art_.barFull=k.get("Console_Progress_Bar_Full_"+clan);
    art_.barCover=k.get("Console_Progress_Bar_Cover");
    art_.arrow=k.get("Console_Arrow_Down"); art_.arrowNext=k.get("Console_Arrow_Next");
    art_.compass=k.get("Console_Look_Here_X");
    art_.dismount=k.get("Dismount_Horse");
    art_.callHorse=k.get("Call_Horse");
    art_.exitTower=k.get("Console_Exit_Watchtower");
    art_.demolish=k.get("Console_Demolish_Building");
    for (int g=0;g<5;++g) art_.group[g]=k.get("Console_Group_"+std::to_string(g+1));
    chrome_.load(k);
}
Sprite Game::sprite(const std::string& record) {
    if (!skin_ || record.empty() || record=="None" || record=="-1") return {};
    auto [it,fresh]=sprites_.try_emplace(record);
    if (fresh) it->second=skin_->get(record);
    return it->second;
}
Sprite Game::unitPortrait(int type) {
    const auto& u=m_.catalog.unit(type);
    if (auto s=sprite(u.portrait)) return s;
    // Heroes and summons without a workbook portrait: try Portrait_<clan letter>_<name>.
    std::string name=shortName(u.name);
    std::replace(name.begin(),name.end(),' ','_');
    for (char c : {'D','S','L','W','U'}) if (auto s=sprite(std::string("Portrait_")+c+"_"+name)) return s;
    return {};
}

// ------------------------------------------------------------ layout
void Game::layout() {
    buttons_.clear();
    const float U=u(), P=pad();
    float L=safeL(), T=safeT(), R=safeR(), B=safeB();
    const float midX=(L+R)*.5f, midY=(T+B)*.5f;
    auto add=[&](Act a,int v,float x,float y,float bw,float bh,std::string label,bool on=false,bool enabled=true) -> Button& {
        Button b; b.act=a; b.value=v; b.x=x; b.y=y; b.w=bw; b.h=bh; b.label=std::move(label); b.on=on; b.enabled=enabled;
        buttons_.push_back(std::move(b));
        return buttons_.back();
    };
    auto iconButton=[&](Act a,int v,float x,float y,float size,Sprite icon,std::string label,bool on=false,bool enabled=true) -> Button& {
        auto& b=add(a,v,x,y,size,size,std::move(label),on,enabled);
        b.icon=icon; b.look=icon ? Look::Round : Look::Plain;
        return b;
    };
    // Overlay screens: plate buttons inside a dialog panel (see drawOverlay); rows fit short phone screens.
    if (w().over()) {
        float bh=std::min(U*1.05f,(B-T)*.11f), bw=std::min(5.6f*U,(R-L)*.45f), x=midX-bw*.5f, y=midY+bh*.95f;
        if (!nextChapter_.empty()) {
            y-=bh*.55f;
            add(Act::NextChapter,-1,x,y,bw,bh,"Next Chapter").look=Look::Pill;
            y+=bh*1.12f;
        }
        add(Act::Restart,-1,x,y,bw,bh,m_.campaign?"Replay":"Play again").look=Look::Pill;
        add(Act::Exit,-1,x,y+bh*1.12f,bw,bh,m_.campaign?"Campaign Menu":"Back to setup").look=Look::Pill;
        return;
    }
    if (paused_) {
        if (settingsOpen_) {
            float bw=std::min(4.2f*U,(R-L)*.41f), bh=std::min(U*1.05f,(B-T)*.12f);
            float gap=U*.20f, y=midY-1.5f*(bh+gap), x=midX-bw-gap*.5f;
            const char* labels[]={"Master","SFX","Music","Dialogue","Pan sensitivity","Zoom sensitivity"};
            for (int i=0;i<6;++i) add(Act::Slider,i,x+(i%2)*(bw+gap),y+(i/2)*(bh+gap),bw,bh,labels[i]);
            y+=3*(bh+gap);
            add(Act::Fps,-1,x,y,bw,bh,settings_.fps?"FPS: on":"FPS: off",settings_.fps).look=Look::Pill;
            add(Act::TestDialogue,-1,x+bw+gap,y,bw,bh,"Test dialogue",false,bool(audio_)).look=Look::Pill;
            add(Act::SettingsBack,-1,midX-bw*.5f,y+bh+gap,bw,bh,"Back").look=Look::Pill;
            return;
        }
        float bh=std::min(U*.92f,(B-T)*.077f), step=bh*1.1f;
        float bw=std::min(6.4f*U,(R-L)*.45f), x=midX-bw*.5f, y=midY-step*3.25f;
        add(Act::Resume,-1,x,y,bw,bh,"Resume").look=Look::Pill; y+=step;
        add(Act::Restart,-1,x,y,bw,bh,"Restart").look=Look::Pill; y+=step;
        add(Act::HudDown,-1,x,y,bw*.48f,bh,"HUD -").look=Look::Pill;
        add(Act::HudUp,-1,x+bw*.52f,y,bw*.48f,bh,"HUD +").look=Look::Pill; y+=step;
        add(Act::LeftHand,-1,x,y,bw*.48f,bh,left_ ? "Left-hand on" : "Left-hand off",left_).look=Look::Pill;
        add(Act::Twist,-1,x+bw*.52f,y,bw*.48f,bh,twist_ ? "Twist on" : "Twist off",twist_).look=Look::Pill; y+=step;
        add(Act::InvertPan,-1,x,y,bw,bh,invertPan_ ? "Invert Pan: on" : "Invert Pan: off",invertPan_).look=Look::Pill; y+=step;
        add(Act::Settings,-1,x,y,bw,bh,"Settings").look=Look::Pill; y+=step;
        if (!(m_.args.lan && m_.args.lan->active())) {
            if (m_.campaign) add(Act::SaveMission,-1,x,y,bw,bh,"Save mission").look=Look::Pill;
            else {
                add(Act::SaveMission,-1,x,y,bw*.48f,bh,"Save").look=Look::Pill;
                add(Act::LoadSkirmish,-1,x+bw*.52f,y,bw*.48f,bh,"Load").look=Look::Pill;
            }
            y+=step;
        }
        add(Act::Exit,-1,x,y,bw,bh,m_.campaign?"Quit to missions":"Quit to setup").look=Look::Pill;
        return;
    }
    const float G=P*.5f;   // gap between thumb-zone controls
    // --- Top-right: menu and compass
    {
        auto& b=add(Act::Pause,-1,R-U*1.3f,T,U*1.3f,U,"II");
        b.icon=art_.menu; b.look=art_.menu ? Look::Tile : Look::Plain;
        if (twist_ || std::abs(cam_.yaw-defaultYaw)>.01f) iconButton(Act::North,-1,R-U*2.3f-G,T,U,art_.compass,"N");
        if (alerts_.active(clock_))
            add(Act::AttackAlert,-1,R-2.6f*U,T+U+G,2.6f*U,U*.62f,"Under attack!",true).look=Look::Chip;
    }
    // --- Top-left: control groups under the resource bar, Zen Master badges below them
    float groupsY=T+U*.62f+G;
    for (int g=0;g<4;++g) {
        auto group=groups_.recall(g,w(),me());
        int alive=int(group.size());
        auto& b=add(Act::Group,g,L+g*U,groupsY,U,U*.8f,std::to_string(g+1));
        b.look=Look::Chip;
        if (alive) b.badge=std::to_string(alive);
        b.on=alive && !selection_.empty() && group==selection_;
    }
    float zy=groupsY+U*.8f+P, zx=L;
    for (auto& e : w().entities()) {
        if (!e.alive || e.hidden || e.owner!=me() || e.kind!=Kind::Unit || !m_.catalog.unit(e.type).hero) continue;
        if (zy+U*1.15f>B-U*3.05f) { zy=groupsY+U*.8f+P; zx+=U*1.15f+G; }
        if (zx+U*1.15f>L+U*5.f) break;
        auto& b=add(Act::Zen,e.id,zx,zy,U*1.15f,U*1.15f,shortName(m_.catalog.unit(e.type).name).substr(0,2));
        b.round=true; b.ring=e.hp/std::max(1.f,e.maxHp); b.icon=unitPortrait(e.type); b.look=Look::Round;
        b.on=std::find(selection_.begin(),selection_.end(),e.id)!=selection_.end();
        zy+=U*1.15f+G;
    }
    // --- Bottom-left: framed minimap with finder & Box-Select toggle badges
    float mm=2.75f*U;
    float mx=left_ ? R-mm : L, my=B-mm;
    add(Act::Minimap,-1,mx,my,mm,mm,"");
    float fsz=(mm-2*G)/3;
    float fx=left_ ? mx-fsz-G : mx+mm+G;
    int idle=0;
    for (auto& e : w().entities()) if (e.alive && !e.hidden && e.owner==me() && e.kind==Kind::Unit && m_.catalog.unit(e.type).peasant && e.order==Order::Idle) ++idle;
    auto& bx=add(Act::BoxSelect,-1,fx,B-3*fsz-2*G,fsz,fsz,"Box",boxMode_);
    bx.look=Look::Plain;
    auto& ib=iconButton(Act::Idle,-1,fx,B-2*fsz-G,fsz,art_.idle,"Idle");
    if (idle) ib.badge=std::to_string(idle);
    iconButton(Act::Army,-1,fx,B-fsz,fsz,art_.army,"Army");
    float leftEdge=left_ ? fx : fx+fsz;   // inner edge of the minimap cluster

    // --- Bottom-right: contextual 3-column icon grid, outer column at the screen edge
    const int cols=3;
    float cs=U*0.96f, cx0=left_ ? L+P : R-P-cols*cs-(cols-1)*G;
    auto cell=[&](int col,int row) {
        float x=left_ ? cx0+float(cols-1-col)*(cs+G) : cx0+float(col)*(cs+G);
        return std::pair{x,B-P-float(row+1)*cs-float(row)*G};
    };
    float gridEdge=left_ ? cx0+cols*cs+(cols-1)*G+P : cx0-P;
    auto units=selectedUnits();
    auto* building=selectedBuilding();
    const auto& cat=m_.catalog;
    const auto& pl=w().players()[me()];
    float commandTop=B;
    auto put=[&](Act a,int v,int col,int row,Sprite icon,std::string label,bool on=false,bool enabled=true) -> Button& {
        auto [x,y]=cell(col,row);
        commandTop=std::min(commandTop,y);
        return iconButton(a,v,x,y,cs,icon,std::move(label),on,enabled);
    };
    if (mode_==Mode::Place) {
        bool ok=w().canPlace(me(),ghostType_,ghost_);
        put(Act::Confirm,-1,2,0,art_.build,"OK",ok,ok);
        put(Act::CancelMode,-1,0,0,art_.cancel,"X");
    } else if (mode_==Mode::Reticle || mode_==Mode::AttackMove || mode_==Mode::WaterRice || mode_==Mode::Patrol || mode_==Mode::Rally) {
        if (mode_==Mode::WaterRice) put(Act::WaterRice,-1,1,0,art_.water,"Auto",true);
        put(Act::CancelMode,-1,0,0,art_.cancel,"Cancel");
    } else if (mode_==Mode::Tray) {
        // Build tray: clan's buildings with crisp names & costs, cleanly above the Close button.
        auto list=buildable();
        int tc=std::max(4,int((list.size()+2)/3));
        int rows=int((list.size()+tc-1)/tc);
        float caption=U*.46f, gap=G*1.4f;
        float twMax=std::abs((left_ ? L : R)-leftEdge)-3*P;
        float ts=std::min({U*1.12f,(B-T-cs-U*2.7f)/std::max(1,rows)-caption-gap,(twMax-(tc-1)*gap)/tc});
        ts=std::max(1.f,ts);
        float step=ts+caption+gap, tw=float(tc)*ts+float(tc-1)*gap, tx=left_ ? L+P : R-P-tw;
        for (size_t i=0;i<list.size();++i) {
            const auto& k=cat.building(list[i]);
            int r=rows-1-int(i/tc), c=int(i%tc);
            float x=tx+float(c)*(ts+gap), y=B-P-cs-gap-float(r+1)*step+gap;
            bool prereq=w().prerequisitesMet(me(),k.type);
            bool ready=prereq && pl.rice>=k.rice && pl.water>=k.water;
            auto& b=iconButton(Act::BuildPick,k.type,x,y,ts,sprite(k.icon),shortName(k.name),false,ready);
            b.h=ts+caption;
            b.sub=prereq ? (std::to_string(k.rice)+"/"+std::to_string(k.water)) : "Locked";
        }
        iconButton(Act::CancelMode,-1,tx+(tw-cs)*.5f,B-P-cs,cs,art_.cancel,"Close");
    } else if (!units.empty()) {
        bool run=std::all_of(units.begin(),units.end(),[&](int id){ return w().get(id)->run; });
        auto all=[&](Stance s){ return std::all_of(units.begin(),units.end(),[&](int id){ return w().get(id)->stance==s; }); };
        put(Act::Stop,-1,0,0,art_.stop,"Stop");
        put(Act::AttackMove,-1,1,0,art_.attack,"Attack",mode_==Mode::AttackMove);
        put(Act::Run,-1,2,0,art_.run,"Run",run);
        put(Act::Center,-1,0,1,art_.look,"Look").look=art_.look ? Look::Tile : Look::Plain;
        bool stance=all(Stance::Guard) || all(Stance::StandGround) || all(Stance::Passive) || force_;
        put(Act::Stances,-1,1,1,art_.stances,"Orders",stancesOpen_ || stance).look=art_.stances ? Look::Tile : Look::Plain;
        int col=2, row=1;
        auto advance=[&]{ if (col==2 && row==1) { col=0; row=2; } else if (++col>=cols) { col=0; ++row; } };
        if (!selectedPeasants().empty()) {
            put(Act::Build,-1,col,row,art_.build,"Build"); advance();
            put(Act::WaterRice,-1,col,row,art_.water,"Water",mode_==Mode::WaterRice); advance();
        }
        bool anyMounted=std::any_of(units.begin(),units.end(),[&](int id){ return w().get(id)->mounted; });
        if (anyMounted) { put(Act::Dismount,-1,col,row,art_.dismount,"Dismount"); advance(); }
        std::set<int> shownAb;
        for (int id : units) {
            auto* e=w().get(id);
            for (int abId : e->gearAbilities) {
                if (row>2 || shownAb.contains(abId) || !w().abilityReady(*e,abId)) continue;
                shownAb.insert(abId);
                const auto& a=cat.abilities.at(abId);
                bool on=std::any_of(units.begin(),units.end(),[&](int i){ auto* x=w().get(i); return x->ability==abId && x->abilityOn; });
                Sprite icon;
                for (auto& [gid,g] : cat.gear) if (g.ability==abId && (icon=sprite(g.name))) break;
                const char* label=a.feral ? "Feral" : a.reactiveArmor>0 ? "Armor" : a.companionHowl ? "Howl" :
                    a.contagionRadius>0 ? "Spread" : a.consumeCorpse ? "Raise" : a.shareDamage>0 ? "Link" :
                    a.stealRice>0 || a.stealWater>0 || a.removeEnemyUpgrade ? "Steal" :
                    a.killSelf ? "Burst" : a.disableAttack ? "Blind" : a.healthPercent>0 || a.cleanse ? "Heal" :
                    a.createUnit>=0 ? "Summon" : a.usage==2 ? "Aim" : "Gear";
                bool ready=on || std::any_of(units.begin(),units.end(),[&](int i){return w().canCastAbility(*w().get(i),abId);});
                auto& button=put(Act::Ability,abId,col,row,icon,label,on,ready);
                if (a.yinyangCost>0) button.sub=std::to_string(int(a.yinyangCost))+" YY";
                else if (a.staminaCost>0) button.sub=std::to_string(int(a.staminaCost))+" SP";
                advance();
            }
        }
        if (stancesOpen_) {
            float ds=cs*.9f, top=commandTop-G;
            const Act acts[]={Act::Guard,Act::Stand,Act::Passive,Act::ForceMove,Act::Patrol,Act::Multi};
            const Sprite icons[]={art_.guard,art_.stand,art_.passive,{},art_.patrol,{}};
            const char* names[]={"Guard","Hold","Passive","Force","Patrol","+ Add"};
            bool states[]={all(Stance::Guard),all(Stance::StandGround),all(Stance::Passive),force_,false,multiHeld_};
            for (int i=0;i<6;++i) {
                int c=i<3 ? i : i-3, r=i<3 ? 0 : 1;
                float x=left_ ? L+P+float(c)*(ds+G) : R-P-float(c+1)*ds-float(c)*G;
                float y=top-float(r+1)*ds-float(r)*G;
                auto& b=iconButton(acts[i],-1,x,y,ds,icons[i],names[i],states[i]);
                if (acts[i]==Act::Multi) b.look=Look::Pill;
            }
        }
    } else if (building && mine(*building) && building->complete) {
        const auto& k=cat.building(building->type);
        int col=0, row=0;
        auto next=[&]{ if (++col>=cols) { col=0; ++row; } };
        if (mine(*building) && building->complete && (k.hut || !k.slots.empty() || k.dockSpawn>=0)) {
            put(Act::Rally,-1,col,row,{},"Rally",building->rallySet); next();
        }
        std::set<int> outputs;
        for (const auto& slot : k.slots) {
            if (slot.input<0 || row>2 || !cat.units.contains(slot.output) || !outputs.insert(slot.output).second) continue;
            const auto& out=cat.unit(slot.output);
            const bool ok=w().trainingCandidate(*building,slot.output)>=0;
            const auto* trainee=w().get(building->training);
            const auto* recipe=trainee ? m_.rules.recipe(building->type,trainee->type) : nullptr;
            const bool active=recipe && recipe->output==slot.output;
            auto& b=put(Act::CallPeasant,slot.output,col,row,unitPortrait(slot.output),shortName(out.name),active,ok);
            b.look=b.icon ? Look::Tile : Look::Plain;
            b.sub="Send "+shortName(cat.unit(slot.input).name);
            next();
        }
        if (k.stables) {
            int ht=cat.horseTrainedType;
            bool ok=ht>=0 && building->storedHorses<4 && pl.rice>=50 && pl.water>=50;
            auto& b=put(Act::Summon,ht,col,row,art_.callHorse,"Horse",false,ok);
            b.sub=std::to_string(building->storedHorses)+"/4";
            next();
        }
        if (k.watchtower) {
            if (!building->garrison.empty()) { put(Act::Ungarrison,-1,col,row,art_.exitTower,"Exit"); next(); }
            bool ready=building->towerCharge>=.5f;
            auto& tp=put(Act::TowerPower,-1,col,row,art_.attack,"Power",ready,ready);
            tp.sub=ready ? "Ready" : std::to_string(int(building->towerCharge*100))+"%";
            next();
        }
        if (k.dockCount>0 && k.dockUnit>=0) {
            if (!building->garrison.empty() && row<=2) { put(Act::Ungarrison,-1,col,row,art_.exitTower,"Exit"); next(); }
            if (k.dockSpawn<0 && cat.abilities.contains(k.dockAbility) && row<=2) {
                const auto& a=cat.abilities.at(k.dockAbility);
                bool ready=w().dockReady(*building);
                auto& sw=put(Act::Ability,k.dockAbility,col,row,art_.attack,"Sweep",ready,ready);
                sw.sub=std::to_string(int(std::max(0.f,a.yinyangCost)))+" YY";
                next();
            }
        }
        if (k.upgradeTo>=0 && cat.buildings.contains(k.upgradeTo)) {
            const auto& uk=cat.building(k.upgradeTo);
            bool ok=pl.rice>=k.upgradeRice && pl.water>=k.upgradeWater;
            auto& b=put(Act::Upgrade,k.upgradeTo,col,row,sprite(uk.icon),shortName(uk.name),false,ok);
            b.sub=std::to_string(k.upgradeRice)+"/"+std::to_string(k.upgradeWater);
            next();
        }
        if (k.keep) for (auto& s : k.slots) {
            if (s.input>=0 || row>2) continue;
            const auto& hero=cat.unit(s.output);
            bool ok=pl.points>=hero.yinyang && pl.rice>=hero.rice && pl.water>=hero.water;
            auto& b=put(Act::Summon,s.output,col,row,unitPortrait(s.output),shortName(hero.name).substr(0,6),false,ok);
            b.look=b.icon ? Look::Tile : Look::Plain;
            b.sub=std::to_string(hero.yinyang)+" yy";
            next();
        }
        for (auto& [gid,g] : cat.gear) {
            if (g.building!=building->type || row>2) continue;
            bool owned=pl.gear.contains(gid), busy=building->gearResearch==gid;
            std::string label=g.name.substr(g.name.find('_')!=std::string::npos ? g.name.find('_')+1 : 0);
            label=label.substr(label.find("Button_")!=std::string::npos ? label.find("Button_")+7 : 0);
            if (auto dot=label.find('.'); dot!=label.npos) label.resize(dot);
            std::replace(label.begin(),label.end(),'_',' ');
            bool worker=!g.eatPeasant || w().sacrificeCandidate(*building)>=0;
            auto& b=put(Act::Gear,gid,col,row,sprite(g.name),label.substr(0,6),owned||busy,!owned && !busy && building->gearResearch<0 && worker && pl.rice>=g.rice && pl.water>=g.water);
            b.sub=owned ? "owned" : busy ? "..." : g.eatPeasant && !worker ? "Worker" :
                std::to_string(g.rice)+"/"+std::to_string(g.water)+(g.eatPeasant ? "+1U" : "");
            next();
        }
        for (int tid : k.techniques) {
            if (row>2 || !cat.techniques.contains(tid)) continue;
            const auto& tk=cat.techniques.at(tid);
            bool owned=pl.techniques.contains(tid), busy=building->techResearch==tid;
            bool ok=!owned && !busy && pl.points>=tk.yinyang;
            auto& b=put(Act::Technique,tid,col,row,sprite(tk.icon),tk.name.substr(0,6),owned||busy,ok);
            b.sub=owned ? "done" : busy ? "..." : (std::to_string(tk.yinyang)+" yy");
            next();
        }
        if (row<=2 && art_.demolish) { put(Act::Demolish,-1,col,row,art_.demolish,"Demolish"); }
    }
    float missionBottom=T+U*1.45f;
    if (m_.campaign) {
        float ow=std::min((R-L)*.46f,U*8.f);
        auto visible=std::count_if(m_.campaign->objectives().begin(),m_.campaign->objectives().end(),[](const auto& o){return o.state!=ObjectiveState::Pending;});
        float oh=U*(.52f+(objectivesOpen_ ? .29f*float(visible):0));
        // Keep objective touches away from the left control groups and bottom command clusters.
        add(Act::Objectives,-1,midX-ow*.5f,missionBottom,ow,oh,"").look=Look::Tile;
        missionBottom+=oh+P;
        if (m_.campaign->alignmentTarget(true,w())>=0 && m_.campaign->alignmentTarget(false,w())>=0) {
            const auto& branches=m_.campaign->script().branches;
            add(Act::ChooseDragon,-1,midX-ow*.5f,missionBottom,ow*.49f,U*.62f,branches[0].label).look=Look::Pill;
            add(Act::ChooseSerpent,-1,midX+ow*.01f,missionBottom,ow*.49f,U*.62f,branches[1].label).look=Look::Pill;
            missionBottom+=U*.62f+P;
        }
    }
    if (dialogue_ && clock_<dialogueUntil_) {
        float dw=std::min((R-L)*.58f,U*11.f), dh=U*1.4f, dx=midX-dw*.5f, dy=missionBottom;
        add(Act::DismissDialogue,-1,dx,dy,dw,dh,"").look=Look::Tile;
    }
    // --- Bottom-centre: the selected-unit card between the two thumb clusters
    if (!selection_.empty() && mode_!=Mode::Tray) {
        float lo=left_ ? gridEdge+P : leftEdge+P, hi=left_ ? leftEdge-P : gridEdge-P;
        float cw=std::min(hi-lo,U*6.8f), ch=U*2.55f;
        if (cw>U*2.8f) {
            float x=lo+(hi-lo-cw)*.5f;
            add(Act::Selection,-1,x,B-ch,cw,ch,"").look=Look::Tile;
            // Several units: one tappable portrait each (tap focuses that unit, double-tap keeps its type).
            if (selection_.size()>1) {
                float inner=ch*.035f, room=ch*.50f;
                int perRow=std::max(1,int((cw*.88f+inner)/(U*.85f+inner)));
                int rows=selection_.size()>size_t(perRow) ? 2 : 1;
                float ps=std::min(U*.9f,(room-inner*(rows-1))/rows);
                perRow=std::max(1,int((cw*.88f+inner)/(ps+inner)));
                int maxShown=perRow*rows;
                float gx=x+cw*.06f, gy=B-ch+ch*.30f;
                for (size_t i=0;i<selection_.size() && i<size_t(maxShown);++i) {
                    auto* e=w().get(selection_[i]);
                    if (!e) continue;
                    float px2=gx+float(int(i)%perRow)*(ps+inner), py2=gy+float(int(i)/perRow)*(ps+inner);
                    auto& b=add(Act::Portrait,e->id,px2,py2,ps,ps,"");
                    b.icon=e->kind==Kind::Unit ? unitPortrait(e->type) : sprite(cat.building(e->type).icon);
                    b.look=Look::Tile; b.ring=e->hp/std::max(1.f,e->maxHp);
                    if (!b.icon) b.label=shortName(e->kind==Kind::Unit ? cat.unit(e->type).name : cat.building(e->type).name).substr(0,3);
                }
            }
        }
    }
    if (!boxPeasants_.empty()) {
        float sw=3.4f*U;
        add(Act::PeasantFilter,-1,midX-sw*.5f,B-U*3.9f,sw,U*.8f,"Peasants ("+std::to_string(boxPeasants_.size())+")").look=Look::Pill;
    }
}

// ------------------------------------------------------------ drawing
void Game::drawWorld() {
    Camera c=cam_;
    renderer_->begin(c,clock_);
    auto& world=w();
    const auto& cat=m_.catalog;
    float t=clock_;
    if (focusedObjective_ && clock_<objectivePulseUntil_ && m_.campaign) {
        const auto point=*focusedObjective_;
        const auto active=m_.campaign->activeObjectiveSites();
        const bool current=std::any_of(active.begin(),active.end(),[&](Vec2 site) {
            return site.x==point.x && site.y==point.y;
        });
        if (current && world.explored(me(),point)) {
            const float remaining=objectivePulseUntil_-clock_;
            renderer_->disc({point.x,point.y,0},1.7f+1.3f*(1.f-remaining),{1.f,.77f,.27f,.52f*remaining},false);
        }
    }
    // Trees, rocks and ruins placed by the map, under the fog of war like the terrain.
    for (auto& p : props_) {
        if (!world.explored(me(),{p.pos.x,p.pos.y})) continue;
        Vec3 at{p.pos.x,p.pos.y,p.pos.z};
        auto s=project(at);
        if (s.x<-w_*.25f || s.x>w_*1.25f || s.y<-h_*.4f || s.y>h_*1.4f) continue;
        DrawModel d{p.model,at,p.yaw,0,Anim::Idle};
        d.scale=p.scale;
        renderer_->model(d);
    }
    // Rice crops: the game's Rice.UVA sprite on crossed alpha-tested quads, turned per plant.
    for (size_t i=0;i<world.rice().size();++i) {
        const auto& r=world.rice()[i];
        if (!r.active || !world.explored(me(),r.pos)) continue;
        Vec3 at{r.pos.x,r.pos.y,m_.terrain.map.floor(r.pos.x,r.pos.y)};
        if (r.wateredUntil>world.seconds()) {
            float pulse=0.7f+0.3f*std::sin(t*4.f+float(i));
            if (!worldSprite("Water_Ripple.uva",at,1.6f,t,{1,1,1,.7f*pulse},true,uint32_t(i)))
                renderer_->disc({at.x,at.y,at.z+0.08f},0.72f,{.22f,.72f,1.f,.32f*pulse},true);
        }
        float growth=std::clamp(r.fullness(),0.f,1.f);
        if (riceModel_ && growth>.01f) {
            DrawModel crop{riceModel_,at,float(i*2654435761u%628)*.01f,0,Anim::Idle};
            crop.scale={.5f+.5f*growth,.5f+.5f*growth,.15f+.85f*growth};
            renderer_->model(crop);
        } else if (!riceModel_ && growth>.01f) renderer_->disc(at,.55f*growth,{.62f,.78f,.22f,.85f},true);
    }
    std::set<int> sel(selection_.begin(),selection_.end());
    for (auto& e : world.entities()) {
        bool ruin=!e.alive && e.kind==Kind::Building && e.buildingStage!=BuildingStage::Removed;
        if (e.hidden || (ruin ? !world.explored(me(),e.pos) : !world.sees(me(),e))) continue;
        Vec2 p=ruin ? e.pos : smooth(e);
        Vec3 at{p.x,p.y,m_.terrain.map.floor(p.x,p.y)};
        Color tc=team(e);
        Color team={tc.r,tc.g,tc.b,.8f};
        if (e.kind==Kind::Building) {
            const auto& k=cat.building(e.type);
            float r=.5f*std::max(k.hi.x-k.lo.x,k.hi.y-k.lo.y);
            float footprintRing=r*1.05f;
            const float integrity=std::clamp(e.hp/std::max(1.f,e.maxHp),0.f,1.f);
            const auto smoke=damageSmoke(integrity,e.complete,e.alive);
            // Damage is visual feedback even when the building has no active fire.
            // Do not mistake an ordinary low-HP construction site for a damaged structure.
            if (smoke!=DamageSmoke::None) {
                const bool heavy=smoke==DamageSmoke::Heavy;
                auto model=buildingModel_.find(e.type);
                float roof=model==buildingModel_.end() ? std::max(1.2f,r) : std::max(1.2f,model->second->height*.78f);
                const int count=heavy ? 10 : 5;
                for (int i=0;i<count;++i) {
                    float phase=std::fmod(t*(heavy ? .64f : .46f)+float(i)/count+float(e.id%31)*.071f,1.f);
                    float a=float(i%3)*2.399963f+float(e.id%17)*.5f;
                    float drift=.11f+.26f*phase;
                    Vec3 p{at.x+std::cos(a)*r*.40f+drift*phase,
                           at.y+std::sin(a)*r*.40f+.16f*phase*phase,
                           at.z+roof+phase*(2.5f+r*.35f)};
                    float size=std::clamp(r*.22f,.3f,.85f)*(.67f+phase*1.15f)*(heavy ? 1.22f : 1.f);
                    float alpha=(heavy ? .67f : .50f)*std::min(1.f,phase*8.f)*(1-phase);
                    if (!worldSprite("smoke.UVA",p,size*2.7f,t,{.42f,.42f,.42f,alpha},false,uint32_t(i))) {
                        renderer_->disc(p,size,{.13f,.12f,.115f,alpha},true);
                        renderer_->disc({p.x-size*.36f,p.y+size*.18f,p.z+.12f},size*.73f,{.20f,.19f,.18f,alpha*.62f},true);
                    }
                }
                if (heavy) for (int i=0;i<8;++i) {
                    float phase=std::fmod(t*1.85f+float(i)*.173f+float(e.id%19)*.059f,1.f);
                    float a=float(i)*2.399963f+float(e.id%13);
                    float spread=r*(.28f+.34f*phase);
                    Vec3 p{at.x+std::cos(a)*spread,at.y+std::sin(a)*spread,
                           at.z+roof+.18f+2.8f*phase*(1-phase)+phase*.75f};
                    renderer_->fragment(p,.11f*(1.f-phase*.6f),.38f,a+t*3.f,
                                        {1.f,.36f+.46f*(1-phase),.06f,.95f*(1-phase)});
                }
            }
            if (trainingDestination(e)) {
                float pulse=.65f+.35f*std::sin(t*4.f);
                renderer_->disc(at,r*(1.14f+.06f*pulse),{1.f,.82f,.28f,.62f*pulse},false);
            }
            if (auto it=buildingModel_.find(e.type); it!=buildingModel_.end()) {
                DrawModel d{it->second,at,0,t,Anim::Idle};
                if (e.buildingStage==BuildingStage::Construction) {
                    d.anim=Anim::BldgConstruct;
                    footprintRing=std::max(footprintRing,d.model->constructionRadius*1.10f);
                    int percent=int(e.progress*100);
                    auto screen=cam_.toScreen(at);
                    if (mine(e) && percent<=5 && screen.x>=0 && screen.x<=1 && screen.y>=0 && screen.y<=1 &&
                            (!earlyConstruction_.contains(e.id) || earlyConstruction_[e.id]!=percent)) {
                        earlyConstruction_[e.id]=percent;
                        logInfo("construction_visual entity=%d progress=%.5f clip=%d ring=%.3f screen=%.1f,%.1f",
                                e.id,e.progress,int(d.model->hasClip(d.anim)),footprintRing,screen.x*w_,screen.y*h_);
                    }
                }
                else if (e.buildingStage==BuildingStage::Destruction) d.anim=Anim::BldgDestroy;
                else if (e.buildingStage==BuildingStage::Ruins) d.anim=Anim::BldgRuins;
                d.team={tc.r,tc.g,tc.b,1.f};
                if (smoke!=DamageSmoke::None) {
                    // Weather the whole structure even when no damage texture is available.
                    d.tint={.23f,.21f,.19f,smoke==DamageSmoke::Heavy ? .30f : .17f};
                }
                if (e.alive) for (auto hit=buildingHits_.rbegin();hit!=buildingHits_.rend();++hit) {
                    if (hit->entity!=e.id) continue;
                    const float shake=buildingHitShake(t-hit->time,hit->damage);
                    d.pos.x+=hit->direction.x*shake;
                    d.pos.y+=hit->direction.y*shake;
                    break;
                }
                if (e.fire>.05f) {
                    d.tint={1.f,.32f,.04f,std::min(.55f,e.fire)};
                    // Flickering flames and rising smoke embers on burning structures.
                    for (int fi=0;fi<4;++fi) {
                        float phase=std::fmod(t*2.4f+float(fi)*0.73f+float(e.id),1.f);
                        float ang=float(fi)*1.57f+t*0.8f;
                        Vec3 fp{at.x+std::cos(ang)*r*.45f,at.y+std::sin(ang)*r*.45f,at.z+1.2f+phase*3.2f};
                        if (!worldSprite("big flame.UVA",fp,1.5f*(1.f-phase*.5f),t,{1,1,1,.9f*(1-phase)},false,uint32_t(fi)))
                            renderer_->disc(fp,0.32f*(1.f-phase*.6f),{1.f,0.45f+0.4f*(1-phase),0.08f,0.85f*(1-phase)},true);
                        Vec3 sp{fp.x+0.3f*phase,fp.y,fp.z+1.2f};
                        if (!worldSprite("smoke.UVA",sp,1.5f*(.5f+phase),t,{.5f,.5f,.5f,.45f*(1-phase)},false,uint32_t(fi)))
                            renderer_->disc(sp,0.45f*(0.5f+phase),{0.18f,0.16f,0.15f,0.45f*(1-phase)},true);
                    }
                }
                float collapse=e.buildingStage==BuildingStage::Destruction ? 1.f-e.stageLeft/k.destroyTime : ruin ? 1.f : 0.f;
                if (e.buildingStage==BuildingStage::Destruction) {
                    float phase=std::clamp(collapse,0.f,1.f);
                    renderer_->shockwave(at,r*(1.1f+phase),phase);
                    for (int i=0;i<14;++i) {
                        float a=float(i)*2.399963f, dist=r*phase*(.4f+.11f*float(i%5));
                        Vec3 p{at.x+std::cos(a)*dist,at.y+std::sin(a)*dist,at.z+.4f+std::sin(phase*kPi)*r*(.4f+.09f*float(i%5))};
                        renderer_->disc(p,.14f+r*.09f,{.32f,.25f,.18f,1-phase},true);
                        renderer_->disc({p.x,p.y,p.z+.7f},.5f+phase*.9f,{.22f,.18f,.15f,.65f*(1-phase)},true);
                    }
                }
                renderer_->structure(d,e.progress,integrity,collapse);
                if (k.well && e.alive && e.complete && d.model->wellSurface)
                    renderer_->wellWater(d.pos,*d.model->wellSurface);
                if (ruin) continue;
                // Render garrisoned units visibly standing ON TOP of the Watchtower lookout platform!
                if (k.watchtower && e.complete && !e.garrison.empty()) {
                    float deckZ=at.z+std::max(3.4f,it->second->height*0.66f);
                    for (size_t gi=0;gi<e.garrison.size();++gi) {
                        const auto* gu=world.get(e.garrison[gi]);
                        if (!gu || !gu->alive) continue;
                        auto uit=unitModel_.find(gu->type);
                        if (uit==unitModel_.end()) continue;
                        float spread=e.garrison.size()>1 ? (gi==0 ? -0.55f : 0.55f) : 0.f;
                        Vec3 upos{at.x+spread,at.y,deckZ};
                        float gangle=gu->facing-kPi/2;
                        float ganim=animClock_+float(gu->id%7)*.37f;
                        if (uit->second->rig && (gu->anim==Anim::Melee || gu->anim==Anim::Missile)) {
                            const auto& clip=uit->second->rig->clip(gu->anim);
                            ganim=gu->animTime*std::max(1.f,clip.duration/.9f);
                        }
                        DrawModel gd{uit->second,upos,gangle,ganim,gu->anim};
                        gd.team={tc.r,tc.g,tc.b,1.f};
                        gd.shadow=false;
                        renderer_->model(gd);
                    }
                }
                // Show stabled warhorses standing visibly inside the Stables paddock!
                if (k.stables && e.complete && e.storedHorses>0 && horseModel_) {
                    int showH=std::min(e.storedHorses,2);
                    for (int hi=0;hi<showH;++hi) {
                        Vec3 hpos{at.x+(hi==0 ? 1.15f : -1.15f),at.y+0.35f,at.z};
                        DrawModel hd{horseModel_,hpos,hi==0 ? 0.6f : -2.2f,animClock_+float(hi),Anim::Idle};
                        hd.team={tc.r,tc.g,tc.b,.2f};
                        renderer_->model(hd);
                    }
                }
                // Selected training/production building: show rally beacon on ground.
                if (sel.contains(e.id) && mine(e) && e.complete && (!k.slots.empty() || k.stables || k.keep)) {
                    Vec3 rp{e.rally.x,e.rally.y,m_.terrain.map.floor(e.rally.x,e.rally.y)+0.08f};
                    float pulse=0.75f+0.25f*std::sin(t*4.5f);
                    renderer_->disc(rp,0.65f*pulse,{1.f,.88f,.25f,.85f},false);
                    renderer_->disc(rp,0.22f,{1.f,.92f,.45f,.9f},true);
                }
            } else if (k.riceField) {
                renderer_->disc(at,r*.85f,{.33f,.25f,.14f,e.complete ? .55f : .3f},true);   // tilled paddy under the crop sprites
            }
            if (sel.contains(e.id)) {
                renderer_->disc(at,footprintRing*1.07f,{.06f,.035f,.01f,.95f},false);
                renderer_->disc(at,footprintRing,{1.f,.78f,.25f,1.f},false);
            }
            continue;
        }
        const auto& k=cat.unit(e.type);
        float angle=e.facing-kPi/2;
        float anim=animClock_+float(e.id%7)*.37f;
        const Model* um=nullptr;
        if (auto it=unitModel_.find(e.type); it!=unitModel_.end()) um=it->second;
        if (um && um->rig) {
            const auto& clip=um->rig->clip(e.anim);
            if (e.anim==Anim::Melee || e.anim==Anim::Missile || e.anim==Anim::MntMelee || e.anim==Anim::MntMissile) {
                anim=clip.duration*std::clamp(e.animTime/.9f,0.f,1.f);
            } else if (e.anim==Anim::Walk || e.anim==Anim::Run || e.anim==Anim::MntWalk || e.anim==Anim::MntRun || e.anim==Anim::RiceWalk || e.anim==Anim::WaterWalk) {
                anim*=std::clamp(k.ground[size_t(world.ground(e.pos))],.4f,1.2f);
                if ((e.anim==Anim::RiceWalk || e.anim==Anim::WaterWalk) && e.run && !e.exhausted) anim*=k.run/std::max(.01f,k.walk);
            }
        }
        // Mounted cavalry: draw the warhorse underneath the rider.
        if (e.mounted && horseModel_) {
            Anim ha=e.anim==Anim::MntRun ? Anim::Run : e.anim==Anim::MntWalk ? Anim::Walk : Anim::Idle;
            DrawModel hd{horseModel_,at,angle,anim,ha};
            hd.team={tc.r,tc.g,tc.b,.12f};
            renderer_->model(hd);
        }
        if (um) {
            Vec3 unitPos=e.mounted ? Vec3{at.x,at.y,at.z+0.85f} : at;
            DrawModel d{um,unitPos,angle,anim,e.anim};
            d.show=Model::workProps(e.anim,e.carryRice,e.carryWater);
            // True PC Battle Realms team color via TEXTURE/MASK_TEXTURES/*.tga (alpha=1 enables mask).
            d.team={tc.r,tc.g,tc.b,e.owner>=0 ? 1.f : 0.f};
            for (const auto& effect : e.effects) {
                if (effect.dotDps>0) d.tint={.54f,.24f,.76f,.27f};
                else if (effect.stunned || effect.disarmed) d.tint={.95f,.73f,.18f,.27f};
                else if (effect.healPerSecond>0) d.tint={.28f,.9f,.46f,.25f};
                else d.tint={.55f,.75f,1.f,.18f};
            }
            if (e.stagger>0) d.tint={1.f,.7f,.22f,.48f};
            renderer_->model(d);
        }
        else renderer_->disc({at.x,at.y,at.z+.8f},k.radius,team,true);
        for (const auto& effect : e.effects) {
            Color c=effect.dotDps>0 ? Color{.65f,.28f,.85f,.85f}
                : effect.stunned || effect.disarmed ? Color{1.f,.75f,.18f,.85f}
                : effect.healPerSecond>0 ? Color{.25f,1.f,.45f,.85f} : Color{.35f,.7f,1.f,.65f};
            int asset=-1;
            if (auto it=cat.abilities.find(effect.ability);it!=cat.abilities.end()) asset=it->second.targetEffect;
            if (!effectFrame(asset,effect.dotDps>0 ? "Poison.lfx" : effect.healPerSecond>0 ? "Healing_Glow.LFX" : "",
                    {at.x,at.y,at.z+.8f},k.radius*2.5f,t,.7f))
                renderer_->abilityAura(at,k.radius*1.8f,effect.feral ? Color{1,.4f,.1f,.9f} :
                    effect.reactiveLeft>0 ? Color{.65f,.85f,1,.9f} : c,.5f+.5f*std::sin(t*4.f+effect.ability));
            if (effect.linkTarget>=0 && effect.shareDamage>0 && e.id<effect.linkTarget) {
                const auto* linked=world.get(effect.linkTarget);
                if (linked && !linked->hidden && world.visible(me(),linked->pos) &&
                    std::hypot(e.pos.x-linked->pos.x,e.pos.y-linked->pos.y)<=effect.linkRange)
                    renderer_->abilityLink(at,{linked->pos.x,linked->pos.y,linked->z},t);
            }
        }
        if (e.raised) renderer_->abilityPulse(at,k.radius*1.4f,{.65f,.4f,1.f,.65f},
            .5f+.5f*std::sin(t*2.f),Renderer::AbilityVisual::Raise);
        if (e.companion && sel.contains(e.id)) if (auto* leader=world.get(e.masterUnit); leader && world.visible(me(),leader->pos))
            renderer_->abilityLink(at,{leader->pos.x,leader->pos.y,leader->z},t);
        if (sel.contains(e.id)) {
            renderer_->disc(at,k.radius*1.85f,{.025f,.05f,.02f,.95f},false);
            renderer_->disc(at,k.radius*1.70f,{.66f,1.f,.40f,1.f},false);
        }
        if (sel.contains(e.id) && mine(e)) {
            auto anchor=[&](Vec2 point,Color c) { renderer_->disc({point.x,point.y,m_.terrain.map.floor(point.x,point.y)+.12f},.6f,c,false); };
            if (e.order==Order::Patrol) { anchor(e.patrolOrigin,{.2f,.8f,1.f,.85f}); anchor(e.orderPoint,{.2f,.8f,1.f,.85f}); }
            else if (e.stance==Stance::Guard) anchor(e.guardPost,{.25f,1.f,.5f,.85f});
        }
    }
    for (const auto& d : world.corpses()) {
        if (d.left<=0 || !world.visible(me(),d.pos)) continue;
        Vec3 pos{d.pos.x,d.pos.y,d.z};
        if (cat.unit(d.type).organic)
            renderer_->bloodPool(d.pos,std::max(.65f,cat.unit(d.type).radius*1.8f),d.facing,
                                 .9f*std::sqrt(d.left/CorpseLifetime));
        if (auto it=unitModel_.find(d.type); it!=unitModel_.end())
            renderer_->corpse({it->second,pos,d.facing-kPi/2,0.f,Anim::Death},CorpseLifetime-d.left,d.left);
        else renderer_->disc(pos,.45f,{.35f,.29f,.24f,.8f},true);
    }
    for (const auto& sweep:world.sweeps()) {
        if (!world.visible(me(),sweep.pos)) continue;
        Vec3 at{sweep.pos.x,sweep.pos.y,m_.terrain.map.floor(sweep.pos.x,sweep.pos.y)+.12f};
        renderer_->abilitySweep(at,{sweep.destination.x-sweep.pos.x,sweep.destination.y-sweep.pos.y},
                                sweep.radius,t);
    }
    // Persistent magic zones (Burning Tar, Caltrops, Mines, Zen Arrow vision, Poison Gas, Watchtower powers)
    for (const auto& z : world.zones()) {
        if (!world.explored(me(),z.pos)) continue;
        Vec3 zp{z.pos.x,z.pos.y,m_.terrain.map.floor(z.pos.x,z.pos.y)+0.12f};
        float pulse=0.75f+0.25f*std::sin(t*5.f);
        Color zc{.55f,.25f,.9f,.55f*pulse};
        const char* fallback=""; const char* spriteName="Ring.UVA";
        switch (z.style) {
        case ZoneStyle::Fire: zc={1,.43f,.12f,.75f}; spriteName="big flame.UVA"; break;
        case ZoneStyle::Frost: zc={.4f,.8f,1,.8f}; spriteName="Barrier_Glow.UVA"; break;
        case ZoneStyle::Poison: zc={.45f,.95f,.2f,.65f}; fallback="Poison.lfx"; spriteName="cloud.UVA"; break;
        case ZoneStyle::Blessing: zc={.6f,1,.6f,.8f}; fallback="Healing_Glow.LFX"; spriteName="sparkels.UVA"; break;
        case ZoneStyle::Reveal: zc={1,.9f,.4f,.8f}; spriteName="Ring02.UVA"; break;
        case ZoneStyle::Shock: zc={.7f,.7f,1,.8f}; spriteName="Barrier_Electric.UVA"; break;
        default: break;
        }
        if (!effectFrame(z.visualEffect,fallback,zp,z.radius*1.8f,t,pulse) &&
            !worldSprite(spriteName,zp,z.radius*1.9f,t,zc,true))
            renderer_->abilityAura(zp,z.radius,zc,pulse);
    }
    for (auto& s : world.projectiles()) {
        float f=s.flight>0 ? std::clamp((s.time+accumulator_)/s.flight,0.f,1.f) : 1;
        Vec3 p=s.posAt(f), direction=s.direction(f);
        if (world.visible(me(),{p.x,p.y})) {
            bool fiery=s.weapon.fire>0 || s.weapon.damageClass==3 || s.weapon.damageClass==2;
            Color head=fiery ? Color{1.f,.48f,.1f,1} : (s.weapon.damageClass==4 ? Color{.65f,.45f,1.f,1} : Color{1.f,.92f,.65f,1});
            auto art=m_.catalog.projectileArt.find(s.weapon.projectile);
            auto mesh=projectileModels_.find(s.weapon.projectile);
            const char* visual="streak";
            if (mesh!=projectileModels_.end() && art!=m_.catalog.projectileArt.end()) {
                DrawModel d{mesh->second,p,0,s.time,Anim::Idle};
                d.shadow=false;
                d.orientation=alignDirection(art->second.axis,direction);
                renderer_->model(d);
                visual="mesh";
            } else {
                bool drawn=false;
                if (art!=m_.catalog.projectileArt.end()) {
                    const auto& a=art->second;
                    if (effects_ && a.artType==1 && !a.material.empty()) {
                        const auto* texture=a.uva.empty() ? nullptr : effects_->sprite(a.uva);
                        if (!texture) texture=effects_->material(a.material);
                        if (texture && renderer_->projectileMaterial(*texture,p,direction,a.scale,s.time,head)) {
                            drawn=true; visual="material";
                        }
                    }
                    if (!drawn) {
                        const int effect=a.artType==0 && a.artId>=0?a.artId:a.inFlightEffect;
                        if (effectFrame(effect,"",p,.6f*a.scale,s.time,.9f,true,direction)) {
                            drawn=true; visual="effect";
                            renderer_->streak(p,direction,.6f,.07f,{head.r,head.g,head.b,.45f});
                        }
                    }
                }
                if (!drawn) renderer_->streak(p,direction,fiery ? .8f : .6f,fiery ? .18f : .10f,head);
            }
            bool beam=art!=m_.catalog.projectileArt.end() && art->second.motionTrailBeam;
            if (beam) {
                const auto points=s.trailPoints(f);
                for (size_t i=1;i<points.size();++i) {
                    const auto a=points[i-1],b=points[i];
                    if (!world.visible(me(),{a.x,a.y}) || !world.visible(me(),{b.x,b.y})) continue;
                    auto d=a-b;
                    float length=std::sqrt(dot(d,d)), fade=1.f-float(i-1)/float(points.size());
                    if (length>1e-4f)
                        renderer_->streak(a,d*(1.f/length),length,.105f*fade,{head.r,head.g,head.b,.8f*fade});
                }
            }
            if (art!=m_.catalog.projectileArt.end() && f>.02f) {
                // Sample behind the head on the same arc. These additive
                // frames cannot replace the projectile or drift above it.
                float back=std::min(.12f,.12f/std::max(.05f,s.flight));
                for (int i=1;i<=2;++i) {
                    float u=f-back*i;
                    if (u<0) break;
                    Vec3 trail=s.posAt(u);
                    if (!world.visible(me(),{trail.x,trail.y})) continue;
                    int effect=art->second.inFlightEffect;
                    if (effect<0 && art->second.artType==0) effect=art->second.artId;
                    effectFrame(effect,"",trail,fiery ? .65f : .35f,std::max(0.f,s.time-(f-u)*s.flight),.6f/i,true,s.direction(u));
                }
            }
            auto screen=project(p);
            if (screen.x>=0 && screen.x<w_ && screen.y>=0 && screen.y<h_ &&
                projectileVisualLogged_.emplace(s.weapon.projectile,direction.z>=0).second)
                logInfo("projectile_visual type=%d mesh=%d yaw=%.3f pitch=%.3f launch=%.2f aim=%.2f screen=%.0f,%.0f world=%.2f,%.2f visual=%s trail=%s flight=%.3f",s.weapon.projectile,
                        int(mesh!=projectileModels_.end()),std::atan2(direction.y,direction.x),
                        std::atan2(direction.z,std::hypot(direction.x,direction.y)),s.from.z,s.to.z,screen.x,screen.y,p.x,p.y,visual,beam?"beam":"asset",s.flight);
        }
    }
    if (mode_==Mode::Place) {
        bool ok=world.canPlace(me(),ghostType_,ghost_);
        Vec3 at{ghost_.x,ghost_.y,m_.terrain.map.floor(ghost_.x,ghost_.y)};
        Color tint=ok ? Color{.2f,1,.3f,.55f} : Color{1,.15f,.1f,.6f};
        const auto& k=cat.building(ghostType_);
        float ring=.5f*std::max(k.hi.x-k.lo.x,k.hi.y-k.lo.y)+.6f;
        if (auto it=buildingModel_.find(ghostType_); it!=buildingModel_.end()) {
            DrawModel d{it->second,at,0,0,Anim::Idle,tint,false};
            d.shadow=false;
            renderer_->model(d);
            ring=std::max(ring,d.model->constructionRadius*1.10f);
        }
        renderer_->disc(at,ring,{tint.r,tint.g,tint.b,.9f},false);
    }
    // Order feedback: two staggered rings expand and fade (green move, red attack); attacked targets pulse.
    for (auto& mk : markers_) {
        float f=(clock_-mk.time)/kMarkerSeconds;
        if (f>=1) continue;
        Color c=mk.attack ? Color{1,.22f,.12f,1} : Color{.45f,1,.35f,1};
        Vec3 at=mk.at;
        if (auto* t=world.get(mk.target)) { Vec2 p=smooth(*t); at={p.x,p.y,m_.terrain.map.floor(p.x,p.y)}; }
        for (int k=0;k<2;++k) {
            float g=std::clamp(f*1.25f-k*.25f,0.f,1.f);
            if (g<=0) continue;
            renderer_->disc(at,.35f+g*1.4f,{c.r,c.g,c.b,(1-g)*.95f},false);
        }
        renderer_->disc(at,.3f*(1-f),{c.r,c.g,c.b,.6f*(1-f)},true);
    }
    // Transient world FX: water splashes (dilig/extinguish), heal sparkles, magic bursts, hit flashes.
    for (const auto& fx : fx_) {
        float f=std::clamp((clock_-fx.time)/std::max(.05f,fx.life),0.f,1.f);
        if (f>=1.f) continue;
        if (effectFrame(fx.effect,fx.descriptor,fx.at,fx.radius*2.f,clock_-fx.time,1.f-f*.8f)) continue;
        if (fx.shockwave) { renderer_->shockwave(fx.at,fx.radius,f); continue; }
        renderer_->abilityPulse(fx.at,fx.radius,fx.color,f,fx.style);
    }
    for (const auto& burst : bloodBursts_) {
        float phase=(clock_-burst.time)/.65f;
        if (phase>=0 && phase<1) {
            Vec3 p{burst.at.x+burst.direction.x*phase,burst.at.y+burst.direction.y*phase,burst.at.z+phase*.35f};
            if (!effectFrame(-1,"Blood_Spurt1.LFX",p,std::clamp(burst.damage*.045f,.6f,2.f),phase*.65f,1.f-phase))
                renderer_->bloodSplatter(burst.at,burst.direction,burst.damage,phase,burst.seed);
        }
    }
    for (const auto& hit : buildingHits_) {
        float phase=(clock_-hit.time)/.60f;
        if (phase<0 || phase>=1 || !world.visible(me(),{hit.at.x,hit.at.y})) continue;
        float power=std::clamp(hit.damage/40.f,.35f,1.8f);
        float facing=std::atan2(-hit.direction.y,-hit.direction.x);
        int count=std::clamp(int(8+hit.damage*.12f),8,16);
        for (int i=0;i<count;++i) {
            uint32_t h=hit.seed*1664525u+1013904223u+uint32_t(i)*2654435761u;
            float a=facing+(float(h&255)/255.f-.5f)*2.5f;
            float speed=(.65f+float((h>>8)&255)/255.f)*(1.f+power);
            float dist=phase*speed;
            Vec3 p{hit.at.x+std::cos(a)*dist,hit.at.y+std::sin(a)*dist,
                   hit.at.z+(.5f+.5f*power)*4.f*phase*(1-phase)-phase*hit.radius*.55f};
            p.z=std::max(p.z,m_.terrain.map.floor(p.x,p.y)+.1f);
            const bool stone=(h&0x10000u)!=0;
            float size=(.10f+float((h>>24)&255)/255.f*.16f)*(.75f+.25f*power)*(1.f-phase*.35f);
            Color c=stone ? Color{.52f,.50f,.46f,1-phase} : Color{.56f,.34f,.19f,1-phase};
            renderer_->fragment(p,size,stone ? .72f : .24f,a+phase*8.f,c);
        }
    }
    renderer_->water();
}

void Game::drawMinimap(const Button& b) {
    auto& cv=*canvas_;
    // The clan's console panel frames the map window, as on the PC console.
    if (art_.panelRight) cv.image(art_.panelRight.tex,b.x,b.y,b.w,b.h,art_.panelRight.uv);
    else cv.rect(b.x-2,b.y-2,b.w+4,b.h+4,{0,0,0,.7f});
    const auto view=minimapView(b);
    float x0=view.x, y0=view.y, mw=view.w, mh=view.h;
    float cw=mw/miniW_, ch=mh/miniH_;
    float W=view.worldW, H=view.worldH;
    auto at=[&](Vec2 p) { return view.pixel(p); };
    cv.rect(x0-1,y0-1,mw+2,mh+2,{0,0,0,.85f});
    for (int y=0;y<miniH_;++y) for (int x=0;x<miniW_;++x) {
        Vec2 wp{(x+.5f)*W/miniW_,(y+.5f)*H/miniH_};
        float f=w().visible(me(),wp) ? 1.f : w().explored(me(),wp) ? .55f : .12f;
        auto c=minimap_[size_t(y)*miniW_+x];
        cv.rect(x0+x*cw,y0+mh-(y+1)*ch,cw+.5f,ch+.5f,{c[0]*f,c[1]*f,c[2]*f,1});
    }
    for (auto& e : w().entities()) {
        if (!e.alive || e.hidden || !w().sees(me(),e)) continue;
        auto p=at(e.pos);
        Color tc=team(e);
        Rgba col{tc.r,tc.g,tc.b,1};
        float s=e.kind==Kind::Building ? 5.f*density_ : 2.5f*density_;
        cv.rect(p.x-s*.5f,p.y-s*.5f,s,s,col);
    }
    if (m_.campaign) for (auto site:m_.campaign->activeObjectiveSites()) {
        auto p=at(site);
        const float phase=.5f+.5f*std::sin(clock_*5.f);
        const float r=(5.f+3.f*phase)*density_;
        p.x=std::clamp(p.x,x0+std::min(r,mw*.5f),x0+mw-std::min(r,mw*.5f));
        p.y=std::clamp(p.y,y0+std::min(r,mh*.5f),y0+mh-std::min(r,mh*.5f));
        cv.ring(p.x,p.y,r,2.f*density_,1,{1,.78f,.24f,.9f-.35f*phase});
        cv.disc(p.x,p.y,2.5f*density_,{1,.91f,.58f,1});
    }
    // Recent orders flash on the map as well.
    for (auto& mk : markers_) {
        float f=(clock_-mk.time)/kMarkerSeconds;
        if (f<1) { auto p=at({mk.at.x,mk.at.y}); cv.ring(p.x,p.y,(3+6*f)*density_,1.5f*density_,1,mk.attack ? Rgba{1,.3f,.2f,1-f} : Rgba{.5f,1,.4f,1-f}); }
    }
    // Project a footprint on the horizontal plane through the camera's ground
    // look-at point. Sampling four different terrain heights can skew its center.
    std::array<Vec2,4> corners;
    const Vec2 sc[4]={{0,0},{1,0},{1,1},{0,1}};
    for (int i=0;i<4;++i) {
        corners[i]=at(cam_.groundAtFocusPlane(sc[i]));
    }
    float lw=std::max(1.5f,1.6f*density_);
    for (int pass=0;pass<2;++pass)
        for (int i=0;i<4;++i)
            cv.line(corners[i].x,corners[i].y,corners[(i+1)%4].x,corners[(i+1)%4].y,pass ? lw : lw*2.2f,
                    pass ? Rgba{1,.95f,.8f,.95f} : Rgba{0,0,0,.45f},{x0,y0,x0+mw,y0+mh});
    // The central dot makes it easy to see exactly where a tap anchored the view.
    const auto center=at({cam_.focus.x,cam_.focus.y});
    cv.disc(center.x,center.y,lw*1.5f,{0,0,0,.8f});
    cv.disc(center.x,center.y,lw*.85f,{1,1,.95f,1});
    if (auto* bd=selectedBuilding(); bd && mine(*bd) && bd->rallySet) {
        auto p=at(bd->rally); cv.disc(p.x,p.y,lw*3,{.2f,1.f,.7f,1});
    }
    if (alerts_.active(clock_)) {
        auto p=at(alerts_.point); float r=lw*(3.f+3.f*(.5f+.5f*std::sin(clock_*7.f)));
        cv.frame(p.x-r,p.y-r,r*2,r*2,lw*1.5f,{1,.2f,.12f,1});
    }
}

// Authentic Battle Realms meters & progress bars:
//  - Unit HP / Stamina (!clanFill): dark recessed trough + tinted Console_Meter_Full + Console_Meter_Large bezel
//  - Building / Training / Research (clanFill): dark recessed trough + Console_Progress_Bar_Full_<Clan> + Console_Progress_Bar_Cover sheen
void Game::drawBar(float x,float y,float bw,float bh,float f,Rgba fill,bool clanFill) {
    auto& cv=*canvas_;
    f=std::clamp(f,0.f,1.f);
    cv.rect(x+1,y+1,bw-2,bh-2,{.04f,.04f,.04f,.85f});
    float ix=x+bh*.18f, iy=y+bh*.18f, iw=(bw-bh*.36f)*f, ih=bh*.64f;
    if (clanFill) {
        if (art_.barFull && iw>1) cv.image(art_.barFull.tex,ix,iy,iw,ih,art_.barFull.uv);
        else if (iw>1) cv.rect(ix,iy,iw,ih,fill);
        if (art_.barCover) cv.image(art_.barCover.tex,x,y,bw,bh,art_.barCover.uv);
        else cv.frame(x,y,bw,bh,1.2f*density_,{.75f,.62f,.35f,.85f});
    } else {
        if (art_.meterFull && iw>1) cv.image(art_.meterFull.tex,ix,iy,iw,ih,art_.meterFull.uv,fill);
        else if (iw>1) cv.rect(ix,iy,iw,ih,fill);
        if (art_.meterLarge) cv.image(art_.meterLarge.tex,x,y,bw,bh,art_.meterLarge.uv);
        else cv.frame(x,y,bw,bh,1.2f*density_,{.75f,.62f,.35f,.85f});
    }
}

void Game::drawResources(float L,float T) {
    auto& cv=*canvas_;
    const auto& world=w();
    const auto& pl=world.players()[me()];
    const float U=u(), F=font();
    float h=U*.62f, x=L;
    if (art_.crest) {
        // Crisp square metallic frame matching Console_Chat_<Clan>'s 32x32 square art.
        cv.rect(x-2,T-2,h+4,h+4,{.07f,.06f,.05f,.92f});
        cv.image(art_.crest.tex,x+2,T+2,h-4,h-4,art_.crest.uv);
        cv.frame(x-2,T-2,h+4,h+4,1.6f*density_,{.85f,.68f,.35f,.95f});
        x+=h+U*.14f;
    }
    char text[4][32];
    std::snprintf(text[0],32,"%d/%d",int(pl.rice),world.riceCap(me()));
    std::snprintf(text[1],32,"%d/%d",int(pl.water),world.waterCap(me()));
    std::snprintf(text[2],32,"%d",pl.points);
    std::snprintf(text[3],32,"%d/%d",world.population(me()),world.cap(me()));
    const char* fallback[4]={"Rice ","Water ","Yin-Yang ","Pop "};
    bool compass=twist_ || std::abs(cam_.yaw-defaultYaw)>.01f;
    float room=safeR()-x-U*(compass ? 2.3f : 1.3f)-pad();
    float slotW=std::min(h*236.f/36.f,(room-3*U*.1f)/4);
    float sh=slotW*36.f/236.f;
    for (int i=0;i<4;++i) {
        float sx=x+i*(slotW+U*.1f);
        float fs=std::min(F,sh*.62f);
        if (art_.slot[i]) {
            cv.rect(sx-1,T-1,slotW+2,sh+2,{.04f,.04f,.04f,.9f});
            cv.image(art_.slot[i].tex,sx,T,slotW,sh,art_.slot[i].uv);
            cv.frame(sx-1,T-1,slotW+2,sh+2,1.2f*density_,{.68f,.56f,.32f,.85f});
            if (i==2 && art_.yinyang) {
                // Center Yin/Yang mark directly over the baked circular socket (~0.72 * sh from left edge).
                float r=sh*.84f, rw=r*34.f/38.f;
                cv.image(art_.yinyang.tex,sx+sh*.72f-rw*.5f,T+(sh-r)*.5f,rw,r,art_.yinyang.uv);
            }
            float tx=sx+slotW*.25f;
            fs*=std::min(1.f,(slotW*.70f)/std::max(1.f,cv.measure(text[i],fs)));
            cv.text(tx+1,T+(sh-fs*1.2f)*.5f+1,text[i],fs,{0,0,0,.85f});
            cv.text(tx,T+(sh-fs*1.2f)*.5f,text[i],fs,{.98f,.93f,.75f,1});
        } else {
            std::string s=std::string(fallback[i])+text[i];
            float fs=F*std::min(1.f,(slotW-U*.2f)/std::max(1.f,cv.measure(s,F)));
            cv.rect(sx,T,slotW,h,{.08f,.1f,.09f,.78f});
            cv.text(sx+U*.1f,T+(h-fs*1.2f)*.5f,s,fs,{.96f,.92f,.78f,1});
        }
    }
}

void Game::drawButton(const Button& b) {
    auto& cv=*canvas_;
    const float F=font();
    if (b.act==Act::Slider) {
        float val=sliderValue(b.value), x=b.x+b.w*.1f, width=b.w*.8f, y=b.y+b.h*.69f;
        cv.rect(b.x,b.y,b.w,b.h,{.09f,.07f,.05f,.9f});
        cv.rect(x,y,width,b.h*.08f,{.35f,.31f,.24f,1});
        cv.rect(x,y,width*val,b.h*.08f,{.95f,.77f,.34f,1});
        cv.disc(x+width*val,y+b.h*.04f,b.h*.13f,{1,.94f,.65f,1});
        std::string label=b.label+" "+std::to_string(int(std::lround((b.value<4?val:.5f+1.5f*val)*100)))+"%";
        cv.text(x,b.y+b.h*.1f,label,std::min(F*.85f,b.h*.34f),{1,.9f,.7f,1}); return;
    }
    if (b.act==Act::Confirm) {
        // A procedural checkmark plus ASCII label remains legible even when an
        // installed icon is missing or transparent. Geometry is the same hit box.
        const float s=std::min(b.w,b.h), cx=b.x+b.w*.5f;
        const Rgba fill=b.enabled ? Rgba{.10f,.38f,.18f,.98f} : Rgba{.27f,.12f,.12f,.95f};
        const Rgba edge=b.enabled ? Rgba{.59f,1.f,.55f,1} : Rgba{.76f,.40f,.38f,1};
        const Rgba ink=b.enabled ? Rgba{.92f,1.f,.89f,1} : Rgba{.88f,.73f,.71f,1};
        const std::array<float,4> clip={b.x,b.y,b.x+b.w,b.y+b.h};
        cv.rect(b.x,b.y,b.w,b.h,fill);
        cv.frame(b.x,b.y,b.w,b.h,std::max(2.f,s*.035f),edge);
        if (b.icon) {
            float side=s*.53f;
            cv.image(b.icon.tex,b.x+s*.09f,b.y+s*.07f,side,side,b.icon.uv,
                     b.enabled ? Rgba{1,1,1,1} : Rgba{.72f,.64f,.64f,.92f});
        }
        const float mark=b.icon ? s*.55f : s, mcx=b.icon ? b.x+s*.73f : cx,
                    my=b.icon ? b.y+s*.17f : b.y;
        const float ax=mcx-mark*.24f, ay=my+mark*.35f, bx=mcx-mark*.07f, by=my+mark*.51f,
                    dx=mcx+mark*.24f, dy=my+mark*.20f;
        cv.line(ax,ay,bx,by,s*.105f,{0,0,0,.78f},clip);
        cv.line(bx,by,dx,dy,s*.105f,{0,0,0,.78f},clip);
        cv.line(ax,ay,bx,by,s*.075f,ink,clip);
        cv.line(bx,by,dx,dy,s*.075f,ink,clip);
        cv.disc(bx,by,s*.0375f,ink);
        const float fs=s*.28f;
        cv.text(cx-cv.measure("OK",fs)*.5f,b.y+s*.63f,"OK",fs,ink);
        return;
    }
    if (b.look==Look::Chip) {
        bool numbered=b.act==Act::Group;
        auto face=mobileChipFace(b.w,b.h,numbered);
        float s=face.y, cx=b.x+b.w/2, cy=b.y+b.h/2;
        bool filled=!b.badge.empty();
        cv.rect(cx-face.x/2,cy-face.y/2,face.x,face.y,b.on ? Rgba{.55f,.36f,.08f,.95f} : Rgba{.07f,.06f,.05f,filled ? .92f : .65f});
        cv.frame(cx-face.x/2,cy-face.y/2,face.x,face.y,std::max(1.f,1.3f*density_),b.on ? Rgba{1,.88f,.45f,1} : Rgba{.82f,.66f,.34f,filled ? .95f : .55f});
        if (numbered && b.value>=0 && b.value<5 && art_.group[size_t(b.value)]) {
            const auto& g=art_.group[size_t(b.value)];
            float gh=s*.82f, gw=gh*g.w/std::max(1.f,g.h);
            cv.image(g.tex,cx-gw/2,cy-gh/2,gw,gh,g.uv,filled ? Rgba{1,1,1,1} : Rgba{.75f,.75f,.75f,.78f});
        } else {
            float fs=s*(numbered ? .72f : .55f), tw=cv.measure(b.label,fs);
            if (!numbered) {
                fs*=std::min(1.f,std::max(1.f,face.x-8*density_)/std::max(1.f,tw));
                tw=cv.measure(b.label,fs);
            }
            cv.text(cx-tw/2,cy-fs*.62f,b.label,fs,(filled||b.on) ? Rgba{1,.94f,.78f,1} : Rgba{.85f,.8f,.68f,.75f});
        }
        if (filled) {
            float bs=s*.42f, bw=std::max(bs*1.1f,cv.measure(b.badge,bs)+4*density_);
            cv.rect(cx+s/2-bw*.6f,cy+s/2-bs*.7f,bw,bs*1.05f,{.62f,.1f,.06f,.95f});
            cv.text(cx+s/2-bw*.6f+(bw-cv.measure(b.badge,bs))/2,cy+s/2-bs*.78f,b.badge,bs,{1,1,1,1});
        }
        return;
    }
    Rgba tint=b.enabled ? Rgba{1,1,1,1} : Rgba{.42f,.42f,.42f,.85f};
    float labelH=b.icon && (b.act==Act::BuildPick || b.act==Act::Upgrade || b.act==Act::Patrol || b.act==Act::CallPeasant) ? F*.85f : 0.f;
    float subH=b.sub.empty() ? 0.f : F*.70f;
    float contentH=std::max(1.f,b.h-labelH-subH);
    float cx=b.x+b.w/2, cy=b.y+contentH/2;
    if (b.icon && b.look!=Look::Pill) {
        if (b.on) cv.disc(cx,cy,std::min(b.w,contentH)*.49f,{1,.78f,.25f,.55f+.2f*std::sin(clock_*5)});
        float iw=b.w, ih=contentH;
        if (b.icon.w>0 && b.icon.h>0) {
            float a=b.icon.w/b.icon.h;
            iw=std::min(b.w,contentH*a); ih=iw/a;
        }
        cv.image(b.icon.tex,cx-iw/2,cy-ih/2,iw,ih,b.icon.uv,tint);
        if (b.on && b.look==Look::Round && art_.highlight) cv.image(art_.highlight.tex,cx-iw/2,cy-ih/2,iw,ih,art_.highlight.uv);
        else if (b.on && b.look==Look::Tile) cv.frame(cx-iw/2,cy-ih/2,iw,ih,2*density_,{1,.85f,.35f,1});
        if (b.ring>=0) {
            Rgba c=b.ring>.6f ? Rgba{.3f,.9f,.3f,1} : b.ring>.3f ? Rgba{.95f,.8f,.2f,1} : Rgba{.95f,.3f,.2f,1};
            if (b.round) cv.ring(cx,cy,b.w/2,4*density_,b.ring,c);
            else { cv.rect(b.x+2,b.y+b.h-5*density_,b.w-4,4*density_,{0,0,0,.8f}); cv.rect(b.x+2,b.y+b.h-5*density_,(b.w-4)*b.ring,4*density_,c); }
        }
        // The caption and cost have their own space inside the same hit rectangle.
        if (labelH>0) {
            float ns=F*.68f;
            ns*=std::min(1.f,(b.w-4*density_)/std::max(1.f,cv.measure(b.label,ns)));
            float ntw=cv.measure(b.label,ns), y=b.y+contentH;
            cv.rect(b.x,y,b.w,labelH,{0,0,0,.78f});
            cv.text(cx-ntw/2,y+(labelH-ns*1.2f)*.5f,b.label,ns,b.enabled ? Rgba{1,.96f,.84f,1} : Rgba{.75f,.7f,.65f,.9f});
        }
    } else {
        bool pill=b.look==Look::Pill;
        Rgba fill=b.on ? Rgba{.62f,.45f,.12f,.92f} : Rgba{.09f,.08f,.07f,.86f};
        if (!b.enabled) fill.a*=.55f;
        if (b.round) cv.disc(cx,cy,b.w/2,fill);
        else if (pill) {
            int index=int(&b-buttons_.data());
            chrome_.plate(cv,b.x,b.y,b.w,b.h,b.label,F*1.08f,index==pressedButton_,b.enabled,b.on,true);
            return;
        } else {
            cv.rect(b.x,b.y,b.w,b.h,fill);
            cv.frame(b.x,b.y,b.w,b.h,1.5f*density_,{.86f,.7f,.38f,b.enabled ? .9f : .35f});
        }
        float fs=b.label.size()>6 ? F*.78f : F;
        fs*=std::min(1.f,(b.w-6)/std::max(1.f,cv.measure(b.label,fs)));
        fs=std::min(fs,contentH*.70f);
        float tw=cv.measure(b.label,fs);
        cv.text(cx-tw/2,cy-fs*.6f,b.label,fs,{1,.95f,.85f,b.enabled ? 1.f : .45f});
        if (b.ring>=0 && b.round) cv.ring(cx,cy,b.w/2,4*density_,b.ring,b.ring>.5f ? Rgba{.3f,.9f,.3f,1} : Rgba{.95f,.3f,.2f,1});
    }
    if (!b.sub.empty()) {
        float fs=F*.57f;
        fs*=std::min(1.f,(b.w-4*density_)/std::max(1.f,cv.measure(b.sub,fs)));
        float tw=cv.measure(b.sub,fs), sy=b.y+b.h-subH;
        cv.rect(b.x,sy,b.w,subH,{0,0,0,.78f});
        cv.text(cx-tw/2,sy+(subH-fs*1.2f)*.5f,b.sub,fs,b.enabled ? Rgba{1,.92f,.6f,1} : Rgba{.95f,.48f,.38f,1});
    }
    if (!b.badge.empty()) {
        float bs=F*.72f, bw2=std::max(bs*1.2f,cv.measure(b.badge,bs)+6*density_);
        cv.disc(b.x+b.w-bw2*.5f,b.y+bs*.55f,bs*.68f,{.72f,.1f,.06f,.97f});
        float tw=cv.measure(b.badge,bs);
        cv.text(b.x+b.w-bw2*.5f-tw/2,b.y,b.badge,bs,{1,1,1,1});
    }
}

// Bottom-centre card: clan console backing, painted portrait, authentic meters & visible Dojo recipes.
void Game::drawCard(const Button& b) {
    auto& cv=*canvas_;
    const auto& cat=m_.catalog;
    const float F=font();
    if (art_.panelMiddle) {
        cv.image(art_.panelMiddle.tex,b.x,b.y,b.w,b.h,art_.panelMiddle.uv);
        if (art_.roofMiddle) {
            float rh=b.w*art_.roofMiddle.h/std::max(1.f,art_.roofMiddle.w);
            cv.image(art_.roofMiddle.tex,b.x,b.y-rh*.85f,b.w,rh,art_.roofMiddle.uv);
        }
    } else { cv.rect(b.x,b.y,b.w,b.h,{.08f,.1f,.09f,.8f}); cv.frame(b.x,b.y,b.w,b.h,1.5f*density_,{.85f,.72f,.42f,.8f}); }
    if (selection_.size()!=1) {
        int n=0; for (int id : selection_) if (w().get(id)) ++n;
        std::string count="Units  "+std::to_string(n);
        float fs=F*.75f, tw=cv.measure(count,fs);
        const float x=b.x+b.w-tw-F*.65f, y=b.y+b.h-fs*1.48f;
        cv.rect(x-F*.2f,y,tw+F*.4f,fs*1.35f,{.03f,.13f,.065f,.94f});
        cv.text(x,y,count,fs,{.80f,1.f,.62f,1});
        return;
    }
    auto* e=w().get(selection_.front());
    if (!e) return;
    bool unit=e->kind==Kind::Unit;
    Sprite portrait=unit ? unitPortrait(e->type) : sprite(cat.building(e->type).icon);
    float ph=std::min(b.h*.64f,b.w*.28f), pw=ph*90.f/80.f, px0=b.x+b.h*.09f, py0=b.y+b.h*.29f;
    bool friendly=(e->owner>=0 && !w().isEnemy(me(),e->owner));
    Sprite frame=friendly ? art_.portraitFrame : art_.portraitEnemy;
    if (portrait) {
        float aw=portrait.w>0 ? portrait.w/portrait.h : 1;
        float iw=std::min(pw*.86f,ph*.86f*aw), ih=iw/aw;
        cv.image(portrait.tex,px0+(pw-iw)/2,py0+(ph-ih)/2,iw,ih,portrait.uv);
    } else cv.rect(px0,py0,pw,ph,{0,0,0,.6f});
    if (frame) cv.image(frame.tex,px0,py0,pw,ph,frame.uv);
    float tx=px0+pw+F*.55f, tw=b.x+b.w-tx-F*.55f;
    std::string name=shortName(unit ? cat.unit(e->type).name : cat.building(e->type).name);
    if (unit && e->mounted) name+=" (Mounted)";
    float fs=F*.92f;
    fs*=std::min(1.f,tw/std::max(1.f,cv.measure(name,fs)));
    auto cardText=[&](float x,float y,const std::string& text,float size,Rgba color) {
        float width=tx+tw-x;
        if (width<=0) return;
        size*=std::min(1.f,width/std::max(1.f,cv.measure(text,size)));
        cv.text(x,y,text,size,color);
    };
    // Start cleanly below the clan Yin/Yang medallion baked into the top-center of panelMiddle.
    float ny=b.y+b.h*.28f;
    const std::string kind=unit ? "UNIT  1" : "BUILDING  1";
    const auto accent=unit ? Rgba{.80f,1.f,.62f,1} : Rgba{1.f,.85f,.52f,1};
    const float badgeFont=F*.55f, badgeWidth=cv.measure(kind,badgeFont)+F*.40f;
    cv.rect(tx-F*.10f,ny-F*.62f,badgeWidth,F*.64f,{.035f,.05f,.04f,.95f});
    cv.text(tx+F*.10f,ny-F*.61f,kind,badgeFont,accent);
    cv.text(tx+1,ny+1,name,fs,{0,0,0,.85f});
    cv.text(tx,ny,name,fs,accent);
    float bh=std::max(8.f*density_,b.h*.115f), by=ny+fs*1.12f;
    float hpF=e->hp/std::max(1.f,e->maxHp);
    drawBar(tx,by,tw,bh,hpF,hpF>.66f ? Rgba{.3f,.88f,.32f,1} : hpF>.33f ? Rgba{.95f,.8f,.2f,1} : Rgba{.92f,.22f,.18f,1},false);
    char line[48];
    std::snprintf(line,sizeof line,"%d / %d",int(e->hp),int(e->maxHp));
    float ls=F*.56f; cv.text(tx+tw-cv.measure(line,ls)-bh*.4f,by+(bh-ls*1.15f)*.5f,line,ls,{1,1,1,.95f});
    by+=bh*1.18f;
    if (unit && mine(*e)) {
        const auto& k=cat.unit(e->type);
        // Real blue stamina meter (exhausted turns amber-red), using Console_Meter_Large!
        drawBar(tx,by,tw,bh,e->stamina/std::max(1.f,k.stamina),e->exhausted ? Rgba{.85f,.32f,.22f,1} : Rgba{.28f,.72f,1.f,1},false);
        by+=bh*1.18f;
        if (e->raised) {
            cardText(tx,by,"Summon "+std::to_string(int(std::ceil(e->summonLeft)))+"s / "+
                     std::to_string(e->summonRiceUpkeep)+" R/s",F*.54f,{.76f,.57f,1,1});
            return;
        }
        if (k.numOwnedWolves>0 || e->companion) {
            std::string state=e->companion ? "Bound companion" :
                "Companions "+std::to_string(w().ownedCompanions(e->id))+"/"+std::to_string(k.numOwnedWolves);
            cardText(tx,by,state,F*.54f,{.78f,1,.74f,1});
            by+=F*.72f;
        }
        if (auto it=std::find_if(e->effects.begin(),e->effects.end(),[](const auto& s){return s.feral || s.reactiveLeft>0 || s.contagionRadius>0;});it!=e->effects.end()) {
            std::string state=it->feral ? "Feral" : it->reactiveLeft>0 ? "Armor" : "Contagion";
            cardText(tx,by,state+" "+std::to_string(int(std::ceil(it->left)))+"s",F*.54f,{1,.82f,.5f,1});
            by+=F*.72f;
        }
        // Show all Battle Gear icons on this unit.
        float gx=tx, gs=std::min(b.y+b.h-by-b.h*.05f,bh*2.2f);
        for (int abId : e->gearAbilities) {
            if (gx+gs>tx+tw || gs<bh*.8f) break;
            Sprite gear;
            for (auto& [gid,g] : cat.gear) if (g.ability==abId && (gear=sprite(g.name))) break;
            if (gear) {
                bool rdy=w().abilityReady(*e,abId);
                cv.image(gear.tex,gx,by,gs,gs,gear.uv,rdy ? Rgba{1,1,1,1} : Rgba{.42f,.42f,.42f,.85f});
                if (e->ability==abId && e->abilityOn && art_.highlight) cv.image(art_.highlight.tex,gx,by,gs,gs,art_.highlight.uv);
                gx+=gs+F*.25f;
            }
        }
    } else if (!unit) {
        if (!e->complete) {
            drawBar(tx,by,tw,bh,e->progress,{.9f,.75f,.4f,1},true);
            by+=bh*1.18f;
            cardText(tx,by,"Constructing "+std::to_string(int(e->progress*100))+"%",F*.6f,{1,.9f,.65f,1});
        } else {
            const auto& k=cat.building(e->type);
            const auto* trainee=e->training>=0 ? w().get(e->training) : nullptr;
            const Training* active=trainee ? m_.rules.recipe(e->type,trainee->type) : nullptr;
            if (active || !e->queue.empty()) {
                cardText(tx,by,std::string(active ? "1/1 training" : "0/1 training")+"  |  "+std::to_string(e->queue.size())+" waiting",
                         F*.53f,{1,.9f,.65f,1});
                by+=F*.72f;
                float avail=std::max(0.f,b.y+b.h-by-b.h*.045f);
                if (active) {
                    float ps=std::min(avail*(e->queue.empty() ? .92f : .56f),b.h*.28f);
                    float total=float(active->seconds/std::max(.01,active->rate));
                    float progress=std::clamp(total>0 ? 1-e->trainLeft/total : 0.f,0.f,1.f);
                    if (Sprite p=unitPortrait(active->output)) cv.image(p.tex,tx,by,ps,ps,p.uv);
                    cv.frame(tx,by,ps,ps,1.5f*density_,{1,.83f,.34f,1});
                    float ax=tx+ps+F*.25f, aw=tx+tw-ax;
                    cardText(ax,by,"Training "+shortName(cat.unit(active->output).name),F*.58f,{1,.95f,.78f,1});
                    drawBar(ax,by+ps*.46f,aw,std::min(bh*.70f,ps*.40f),progress,{.9f,.75f,.4f,1},true);
                    by+=ps+F*.12f;
                }
                if (!e->queue.empty()) {
                    std::vector<std::pair<int,int>> counts;
                    for (int id : e->queue) if (auto* q=w().get(id)) {
                        auto it=std::find_if(counts.begin(),counts.end(),[&](auto& x){return x.first==q->type;});
                        if (it==counts.end()) counts.push_back({q->type,1}); else ++it->second;
                    }
                    float qh=std::max(0.f,b.y+b.h-by-b.h*.03f);
                    float textW=std::min(tw*.25f,cv.measure("Queue "+std::to_string(e->queue.size()),F*.51f)+F*.2f);
                    cardText(tx,by+qh*.18f,"Queue "+std::to_string(e->queue.size()),F*.51f,{1,.9f,.65f,1});
                    float gx=tx+textW, gap=F*.12f;
                    float ps=std::min(qh,(tw-textW-gap*counts.size())/std::max<size_t>(1,counts.size()));
                    if (ps>0) for (auto [type,count] : counts) {
                        if (Sprite p=unitPortrait(type)) cv.image(p.tex,gx,by,ps,ps,p.uv);
                        else cv.rect(gx,by,ps,ps,{.18f,.14f,.11f,1});
                        cv.frame(gx,by,ps,ps,1.3f*density_,{.85f,.73f,.45f,1});
                        if (count>1) {
                            float bs=ps*.44f;
                            cv.rect(gx+ps-bs,by+ps-bs,bs,bs,{.18f,.08f,.06f,.95f});
                            std::string text=std::to_string(count);
                            cv.text(gx+ps-bs+(bs-cv.measure(text,bs*.73f))*.5f,by+ps-bs,text,bs*.73f,{1,1,1,1});
                        }
                        gx+=ps+gap;
                    }
                }
                return;
            } else if (e->techResearch>=0 && cat.techniques.contains(e->techResearch)) {
                const auto& tk=cat.techniques.at(e->techResearch);
                drawBar(tx,by,tw,bh,1.f-e->techLeft/std::max(1.f,tk.seconds),{.9f,.75f,.4f,1},true);
                cardText(tx+bh*.35f,by+(bh-F*.54f*1.15f)*.5f,"Researching "+tk.name,F*.54f,{1,1,1,.98f});
                by+=bh*1.16f;
            } else if (k.dockCount>0 && k.dockUnit>=0) {
                cardText(tx,by,"Docked "+std::to_string(e->garrison.size())+"/"+std::to_string(k.dockCount)+
                         (w().dockReady(*e) ? "  Ready" : "  Charging"),F*.58f,{1,.92f,.7f,1});
                by+=F*.78f;
                if (int(e->garrison.size())>=k.dockCount && k.dockTime>0) {
                    drawBar(tx,by,tw,bh,1.f-e->dockLeft/std::max(.01f,k.dockTime),{.9f,.65f,.25f,1},true);
                    by+=bh*1.18f;
                }
                float ps=std::min(b.y+b.h-by-b.h*.04f,bh*1.8f);
                if (ps>8*density_) if (Sprite portrait=unitPortrait(k.dockUnit)) cv.image(portrait.tex,tx,by,ps,ps,portrait.uv);
            } else if (k.watchtower) {
                cardText(tx,by,"On Tower: "+std::to_string(e->garrison.size())+"/2   Power: "+std::to_string(int(e->towerCharge*100))+"%",F*.58f,{1,.92f,.7f,1});
                by+=F*.78f;
                float gp=std::min(b.y+b.h-by-b.h*.04f,bh*2.0f);
                float gx=tx;
                for (int gid : e->garrison) {
                    if (const auto* gu=w().get(gid); gu && gp>=10.f*density_ && gx+gp<=tx+tw) {
                        if (Sprite p=unitPortrait(gu->type)) { cv.image(p.tex,gx,by,gp,gp,p.uv); gx+=gp+F*.25f; }
                    }
                }
            } else if (k.riceField) {
                int stock=0, capacity=0;
                for (const auto& r:w().rice()) if (r.active && r.field==e->id) { stock+=r.stock; capacity+=r.capacity; }
                cardText(tx,by,"Crop stock: "+std::to_string(stock/1000)+"/"+std::to_string(capacity/1000),F*.56f,{.8f,1,.55f,1});
                by+=F*.76f;
                drawBar(tx,by,tw,bh,float(stock)/std::max(1,capacity),{.65f,.9f,.4f,1},true);
                by+=bh*1.18f;
            } else if (k.stables) {
                cardText(tx,by,"Stabled Horses: "+std::to_string(e->storedHorses)+"/4",F*.6f,{1,.92f,.7f,1});
                by+=F*.85f;
            } else if (k.wolvesDen) {
                cardText(tx,by,e->companionLeft>0 ? "Companion training" : "Ready: nearby leader needed",F*.56f,{.82f,1,.75f,1});
                by+=F*.72f;
                drawBar(tx,by,tw,bh,1.f-e->companionLeft/std::max(.1f,k.companionTime),{.65f,.9f,.4f,1},true);
                by+=bh*1.18f;
            } else if (!e->queue.empty()) {
                cardText(tx,by,std::to_string(e->queue.size())+" waiting for rice/water",F*.58f,{1,.8f,.55f,1});
                by+=F*.8f;
            }
            if (std::any_of(k.slots.begin(),k.slots.end(),[](const auto& slot){return slot.input>=0;})) {
                cardText(tx,by,"0/1 training  |  Tap a unit to send its nearest eligible trainee",F*.55f,{1,.9f,.65f,1});
                by+=F*.72f;
            }
            // Dojo alchemy recipes: ALWAYS fit below active training bar using Console_Arrow_Next!
            float avail=b.y+b.h-by-b.h*.05f;
            float row=std::min(avail,b.h*.27f);
            float ix=tx;
            if (row>=14.f*density_) {
                for (auto& slot : k.slots) {
                    if (slot.input<0 || ix+row*2.5f>tx+tw) continue;
                    Sprite in=unitPortrait(slot.input), out=unitPortrait(slot.output);
                    bool now=active && active->output==slot.output;
                    if (now) cv.rect(ix-2,by-2,row*2.45f+4,row+4,{1,.8f,.3f,.35f+.15f*std::sin(clock_*5)});
                    if (in) cv.image(in.tex,ix,by,row,row,in.uv,{.88f,.88f,.88f,1}); else cv.rect(ix,by,row,row,{0,0,0,.5f});
                    if (art_.arrowNext) cv.image(art_.arrowNext.tex,ix+row*1.02f,by+row*.15f,row*.36f,row*.7f,art_.arrowNext.uv);
                    else cv.text(ix+row*1.05f,by+row*.2f,">",row*.5f,{1,.9f,.6f,1});
                    if (out) cv.image(out.tex,ix+row*1.42f,by,row,row,out.uv); else cv.rect(ix+row*1.42f,by,row,row,{0,0,0,.5f});
                    ix+=row*2.55f+row*.25f;
                }
            }
        }
    }
}

void Game::drawOverlay() {
    auto& cv=*canvas_;
    const float U=u(), F=font();
    auto& world=w();
    cv.rect(0,0,float(w_),float(h_),{0,0,0,.55f});
    float x0=1e9f, y0=1e9f, x1=-1e9f, y1=-1e9f;
    for (auto& b : buttons_) { x0=std::min(x0,b.x); y0=std::min(y0,b.y); x1=std::max(x1,b.x+b.w); y1=std::max(y1,b.y+b.h); }
    if (buttons_.empty()) { x0=w_*.35f; x1=w_*.65f; y0=y1=h_*.5f; }
    bool over=world.over(), won=over && world.isWinner(me());
    float cx=(safeL()+safeR())*.5f;
    float head=std::min(U*(over ? 3.6f : 1.9f),std::max(1.f,y0-safeT()-U*.2f));
    float px=std::max(safeL(),x0-U*.9f), right=std::min(safeR(),x1+U*.9f);
    float py=y0-head-U*.2f, pw=right-px, ph=std::min(safeB(),y1+U*.45f)-py;
    chrome_.panel(cv,px,py,pw,ph,density_,1.f,true);
    std::string title=!over ? (settingsOpen_?"Settings":"Paused") : won ? "Victory" : "Defeat";
    float ts=std::min(F*2.4f,head*.38f), tw=cv.measure(title,ts);
    float ty=py+U*.35f;
    if (over && won && chrome_.star) {
        float ss=head*.42f;
        cv.image(chrome_.star.tex,cx-ss/2,ty,ss,ss,chrome_.star.uv);
        ty+=ss*.95f;
    } else if (art_.crest) {
        float cs=over ? head*.36f : ts*1.1f;
        if (over) { cv.image(art_.crest.tex,cx-cs/2,ty,cs,cs,art_.crest.uv,{.8f,.5f,.45f,1}); ty+=cs*.95f; }
        else cv.image(art_.crest.tex,px+U*.45f,ty,cs,cs,art_.crest.uv);
    }
    cv.text(cx-tw*.5f+2,ty+2,title,ts,{0,0,0,.85f});
    cv.text(cx-tw*.5f,ty,title,ts,over && !won ? Rgba{1,.45f,.35f,1} : Rgba{1,.88f,.5f,1});
    if (!over && clock_<toastUntil_) {
        float fs=F*.85f;
        cv.text(cx-cv.measure(toast_,fs)*.5f,std::min(ty+ts*1.25f,y0-fs*1.2f),toast_,fs,{1,.9f,.65f,1});
    }
    if (over) {
        const auto& pl=world.players()[me()];
        char line[128];
        std::snprintf(line,sizeof line,"%.1f minutes    kills %d    losses %d    Yin-Yang %d",world.seconds()/60,pl.kills,pl.losses,pl.points);
        if (m_.campaign) {
            int done[3]{}, total[3]{};
            for (const auto& objective:m_.campaign->objectives()) {
                int category=int(objective.category);
                ++total[category];
                if (objective.state==ObjectiveState::Complete) ++done[category];
            }
            std::snprintf(line,sizeof line,"Primary %d/%d    Secondary %d/%d    Bonus %d/%d",done[0],total[0],done[1],total[1],done[2],total[2]);
        }
        float fs=F*.95f;
        fs*=std::min(1.f,(pw-2*U*.4f)/std::max(1.f,cv.measure(line,fs)));
        float lw=cv.measure(line,fs);
        cv.text(cx-lw*.5f,ty+ts*1.25f,line,fs,{.96f,.92f,.8f,1});
    }
    for (auto& b : buttons_) drawButton(b);
}

void Game::drawHud() {
    auto& cv=*canvas_;
    cv.begin(w_,h_);
    const float U=u(), P=pad(), F=font();
    auto& world=w();
    const auto& cat=m_.catalog;
    if (auto* bd=selectedBuilding(); bd && mine(*bd) && bd->rallySet && !paused_) {
        auto p=bd->rally; float z=m_.terrain.map.floor(p.x,p.y);
        auto foot=project({p.x,p.y,z}), top=project({p.x,p.y,z+2.f});
        if (top.x>=safeL() && top.x<=safeR() && top.y>=safeT() && top.y<=safeB()) {
            std::array<float,4> clip={safeL(),safeT(),safeR(),safeB()};
            cv.line(foot.x,foot.y,top.x,top.y,2*density_,{.2f,1,.7f,1},clip);
            cv.rect(top.x,top.y,U*.28f,U*.15f,{.2f,1,.7f,1});
        }
    }
    // Health and stamina bars for selected, damaged and running units
    std::set<int> sel(selection_.begin(),selection_.end());
    for (auto& e : world.entities()) {
        if (!e.alive || e.hidden || !world.sees(me(),e)) continue;
        if (trainingDestination(e)) {
            auto a=project({e.pos.x,e.pos.y,e.z+5.9f});
            if (a.x>=safeL() && a.x<=safeR() && a.y>safeT()+U && a.y<safeB()-U) {
                float pulse=.5f+.5f*std::sin(clock_*4.f), d=U*.14f;
                a.y-=U*(.18f+.14f*pulse);
                const std::array<float,4> clip={safeL(),safeT(),safeR(),safeB()};
                cv.line(a.x-d,a.y-d,a.x,a.y,d*.28f,{1,.88f,.38f,.92f},clip);
                cv.line(a.x,a.y,a.x+d,a.y-d,d*.28f,{1,.88f,.38f,.92f},clip);
            }
        }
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
    // Order arrows drop onto the ground point and bounce once, like the PC move cursor.
    for (auto& mk : markers_) {
        float f=(clock_-mk.time)/kMarkerSeconds;
        if (f>=1 || !art_.arrow) continue;
        Vec3 at=mk.at;
        if (auto* t=world.get(mk.target)) { Vec2 p=smooth(*t); at={p.x,p.y,m_.terrain.map.floor(p.x,p.y)+2.2f}; }
        auto s=project(at);
        float drop=f<.35f ? (1-f/.35f)*U*.9f : std::abs(std::sin((f-.35f)*9.f))*U*.18f*(1-f);
        float aw=U*.55f, ah=aw*24.f/28.f;
        Rgba tint=mk.attack ? Rgba{1,.45f,.35f,1-f*f} : Rgba{.75f,1,.6f,1-f*f};
        cv.image(art_.arrow.tex,s.x-aw/2,s.y-ah-drop,aw,ah,art_.arrow.uv,tint);
    }
    if (marquee_) {
        auto [a,b]=*marquee_;
        float x=std::min(a.x,b.x), y=std::min(a.y,b.y), bw=std::abs(a.x-b.x), bh=std::abs(a.y-b.y);
        cv.rect(x,y,bw,bh,{.95f,.85f,.45f,.14f}); cv.frame(x,y,bw,bh,2*density_,{1,.88f,.5f,.95f});
    }
    float L=safeL(), T=safeT();
    drawResources(L,T);
    if (settings_.fps) cv.text(w_*.52f,T+U*.7f,"FPS "+std::to_string(int(fps_+.5f)),F*.8f,{1,1,1,.9f});
    if (mode_==Mode::AttackMove || mode_==Mode::Reticle || mode_==Mode::Place || mode_==Mode::Tray || mode_==Mode::WaterRice || mode_==Mode::Patrol || mode_==Mode::Rally) {
        std::string tip=mode_==Mode::AttackMove ? "Tap ground or minimap to attack-move" : mode_==Mode::Reticle ? (selectedBuilding() ? "Tap a sweep destination" : "Tap a target for the ability") :
                        mode_==Mode::WaterRice ? "Tap rice crops or fire to water (tap Auto for nearest)" :
                        mode_==Mode::Patrol ? "Tap ground or minimap for the patrol waypoint" :
                        mode_==Mode::Rally ? "Tap ground, rice or water for rally point" :
                        mode_==Mode::Tray ? "Choose a building" : "Drag to place, then confirm";
        float tw=cv.measure(tip,F)+2*P;
        float ty=T+U*1.75f;
        cv.rect(w_*.5f-tw*.5f,ty,tw,U*.62f,{.25f,.08f,.05f,.82f}); cv.frame(w_*.5f-tw*.5f,ty,tw,U*.62f,1.5f*density_,{.86f,.7f,.38f,.9f});
        cv.text(w_*.5f-tw*.5f+P,ty+U*.06f,tip,F,{1,.9f,.8f,1});
    }
    if (clock_<toastUntil_) {
        float tw=cv.measure(toast_,F)+2*P, ty=T+U*2.5f;
        cv.rect(w_*.5f-tw*.5f,ty,tw,U*.62f,{.08f,.07f,.06f,.82f}); cv.frame(w_*.5f-tw*.5f,ty,tw,U*.62f,1.5f*density_,{.86f,.7f,.38f,.8f});
        cv.text(w_*.5f-tw*.5f+P,ty+U*.06f,toast_,F,{1,.85f,.5f,1});
    }
    if (mode_==Mode::Tray && !paused_ && !world.over()) {
        float x0=1e9f, y0=1e9f, x1=-1e9f, y1=-1e9f;
        for (auto& b : buttons_) if (b.act==Act::BuildPick || b.act==Act::CancelMode) { x0=std::min(x0,b.x); y0=std::min(y0,b.y); x1=std::max(x1,b.x+b.w); y1=std::max(y1,b.y+b.h); }
        if (x1>x0) {
            float m=P, head=F*1.4f;
            chrome_.panel(cv,x0-m,y0-m-head,x1-x0+2*m,y1-y0+2*m+head,density_,.96f,true);
            cv.text(x0,y0-m-head*.85f,"Build Structure",F,{1,.88f,.5f,1});
        }
    } else if (!paused_ && !world.over()) {
        // Anchor bottom-right command cluster inside a clan-themed console panel instead of floating buttons!
        float x0=1e9f, y0=1e9f, x1=-1e9f, y1=-1e9f;
        for (auto& b : buttons_) {
            if (b.act==Act::Stop || b.act==Act::AttackMove || b.act==Act::Run || b.act==Act::Center ||
                b.act==Act::Stances || b.act==Act::Build || b.act==Act::WaterRice || b.act==Act::Ability || b.act==Act::Dismount ||
                b.act==Act::CallPeasant || b.act==Act::Summon || b.act==Act::Gear || b.act==Act::Technique ||
                b.act==Act::Upgrade || b.act==Act::Ungarrison || b.act==Act::TowerPower || b.act==Act::Demolish ||
                b.act==Act::Guard || b.act==Act::Stand || b.act==Act::Passive || b.act==Act::ForceMove || b.act==Act::Patrol || b.act==Act::Multi) {
                x0=std::min(x0,b.x); y0=std::min(y0,b.y); x1=std::max(x1,b.x+b.w); y1=std::max(y1,b.y+b.h);
            }
        }
        if (x1>x0) {
            float m=P;
            chrome_.panel(cv,x0-m,y0-m,x1-x0+2*m,y1-y0+2*m,density_,.90f,true);
        }
    }
    if (lanWaiting_ && !paused_ && !world.over()) {
        std::string msg="Waiting for LAN players...";
        float mw=cv.measure(msg,F)+2*P;
        cv.rect(w_*.5f-mw*.5f,T+U*1.5f,mw,U*.6f,{.15f,.1f,.04f,.88f});
        cv.text(w_*.5f-mw*.5f+P,T+U*1.58f,msg,F,{1,.88f,.45f,1});
    }
    for (auto& b : buttons_) {
        if (b.act==Act::Minimap) { drawMinimap(b); continue; }
        if (b.act==Act::Selection) { drawCard(b); continue; }
        if (b.act==Act::Objectives && m_.campaign) {
            chrome_.panel(cv,b.x,b.y,b.w,b.h,density_,.92f,true);
            auto& objectives=m_.campaign->objectives();
            int done=int(std::count_if(objectives.begin(),objectives.end(),[](const auto& o){return o.state==ObjectiveState::Complete;}));
            std::string title="Objectives "+std::to_string(done)+"/"+std::to_string(objectives.size())+(objectivesOpen_?"   [-]":"   [+]");
            cv.text(b.x+P,b.y+U*.10f,title,F*.85f,{1,.88f,.55f,1});
            if (objectivesOpen_) {
                float y=b.y+U*.49f;
                for (const auto& o:objectives) {
                    if (o.state==ObjectiveState::Pending) continue;
                    std::string line=(o.category==ObjectiveClass::Primary?"Primary":o.category==ObjectiveClass::Secondary?"Secondary":"Bonus");
                    line+=(o.state==ObjectiveState::Complete?" [Done] ":o.state==ObjectiveState::Failed?" [Failed] ":" [Active] "); line+=o.text;
                    float fs=F*.70f; fs*=std::min(1.f,(b.w-2*P)/std::max(1.f,cv.measure(line,fs)));
                    cv.text(b.x+P,y,line,fs,o.state==ObjectiveState::Complete?Rgba{.58f,.95f,.58f,1}:o.state==ObjectiveState::Failed?Rgba{1,.48f,.38f,1}:Rgba{.94f,.92f,.83f,1});
                    y+=U*.29f;
                }
            }
            continue;
        }
        if (b.act==Act::DismissDialogue && dialogue_) {
            chrome_.panel(cv,b.x,b.y,b.w,b.h,density_,.94f,true);
            Sprite dp=sprite(dialogue_->portrait);
            float ps=b.h*.78f, px0=b.x+P, py0=b.y+(b.h-ps)*.5f;
            if (dp) cv.image(dp.tex,px0,py0,ps,ps,dp.uv);
            float tx=px0+(dp ? ps+P : 0), tw=b.x+b.w-P-tx;
            cv.text(tx,b.y+P*.7f,dialogue_->speaker,F*.88f,{1,.88f,.48f,1});
            cv.text(b.x+b.w-P-cv.measure("Tap to skip",F*.72f),b.y+P*.7f,"Tap to skip",F*.72f,{.82f,.81f,.72f,1});
            float fs=F*.75f, yy=b.y+U*.48f; std::string line;
            std::istringstream words(dialogue_->text); std::string word;
            while (words>>word) {
                std::string next=line.empty()?word:line+" "+word;
                if (!line.empty() && cv.measure(next,fs)>tw) { cv.text(tx,yy,line,fs,{.96f,.94f,.86f,1}); yy+=fs*1.2f; line=word; }
                else line=std::move(next);
                if (yy+fs>b.y+b.h-P) break;
            }
            if (!line.empty() && yy+fs<=b.y+b.h-P) cv.text(tx,yy,line,fs,{.96f,.94f,.86f,1});
            continue;
        }
        if (world.over() || paused_) continue;
        drawButton(b);
    }
    if (world.over() || paused_) drawOverlay();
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

void Game::mark(Vec2 p,bool attack,int target) {
    auto g=ground(p);
    markers_.push_back({g,clock_,attack,target});
    if (markers_.size()>8) markers_.erase(markers_.begin());
}

void Game::command(Vec2 p,int target,bool forced) {
    auto units=selectedUnits();
    if (units.empty()) return;
    auto g=ground(p);
    Vec2 at{g.x,g.y};
    auto peasants=selectedPeasants();
    const auto& cat=m_.catalog;
    if (auto* t=w().get(target)) {
        if (w().isEnemy(me(),t->owner)) { issue({Command::Attack,0,units,at,t->id}); mark(p,true,t->id); voice(SoundBank::Voice::Attack); return; }
        // Wild horse -> peasant tames it; trained horse -> mountable warrior mounts it!
        if (t->kind==Kind::Unit && t->owner<0 && t->type==cat.horseWildType && !peasants.empty()) {
            issue({Command::TameHorse,0,peasants,t->pos,t->id}); mark(p,false,t->id); voice(SoundBank::Voice::Walk); return;
        }
        if (t->kind==Kind::Unit && mine(*t) && t->type==cat.horseTrainedType) {
            issue({Command::MountHorse,0,units,t->pos,t->id}); mark(p,false,t->id); voice(SoundBank::Voice::Walk); return;
        }
        if (t->kind==Kind::Building && mine(*t)) {
            const auto& k=cat.building(t->type);
            if (!peasants.empty() && !t->complete) { issue({Command::Build,0,peasants,t->pos,t->id,t->type}); mark(p,false,t->id); voice(SoundBank::Voice::Walk); return; }
            if (!peasants.empty() && t->fire>.05f) { issue({Command::Extinguish,0,peasants,t->pos,t->id}); mark(p,false,t->id); return; }
            if (!peasants.empty() && t->hp<t->maxHp*.98f) { issue({Command::Repair,0,peasants,t->pos,t->id}); mark(p,false,t->id); voice(SoundBank::Voice::Walk); return; }
            if (k.watchtower && t->complete) { issue({Command::Garrison,0,units,t->pos,t->id}); mark(p,false,t->id); voice(SoundBank::Voice::Walk); return; }
            if (k.stables && t->complete && t->storedHorses>0) {
                std::vector<int> riders;
                for (int id : units) if (cat.unit(w().get(id)->type).mountType>=0 && !w().get(id)->mounted) riders.push_back(id);
                if (!riders.empty()) { issue({Command::MountHorse,0,riders,t->pos,t->id}); mark(p,false,t->id); voice(SoundBank::Voice::Walk); return; }
            }
            std::vector<int> trainees;
            for (int id : units) if (m_.rules.recipe(t->type,w().get(id)->type) || (k.dockUnit>=0 && w().get(id)->type==k.dockUnit)) trainees.push_back(id);
            if (!trainees.empty() && t->complete) { issue({Command::Enter,0,trainees,t->pos,t->id}); mark(p,false,t->id); voice(SoundBank::Voice::Walk); return; }
            if (!peasants.empty() && k.well) { Command c{Command::Gather,0,peasants,at}; c.value=int(Resource::Water); issue(c); mark(p,false,-1); voice(SoundBank::Voice::Walk); return; }
        }
    }
    if (!peasants.empty() && peasants.size()==units.size()) {
        const auto& rice=w().rice();
        bool carryingWater=std::any_of(peasants.begin(),peasants.end(),[&](int id){ auto* e=w().get(id); return e && e->carryWater>0; });
        for (size_t i=0;i<rice.size();++i) if (rice[i].active && (rice[i].owner<0 || rice[i].owner==me()) && std::hypot(rice[i].pos.x-at.x,rice[i].pos.y-at.y)<2.2f) {
            if (carryingWater) {
                issue({Command::WaterRice,0,peasants,rice[i].pos,int(i)}); mark(p,false,-1); voice(SoundBank::Voice::Walk); return;
            }
            Command c{Command::Gather,0,peasants,at,int(i)}; c.value=int(Resource::Rice); issue(c); mark(p,false,-1); voice(SoundBank::Voice::Walk); return;
        }
        int cx=int(at.x), cy=int(at.y);
        bool water=false;
        for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx) water|=w().grid().water(cx+dx,cy+dy);
        if (water) { Command c{Command::Gather,0,peasants,at}; c.value=int(Resource::Water); issue(c); mark(p,false,-1); voice(SoundBank::Voice::Walk); return; }
    }
    Command c{mode_==Mode::AttackMove ? Command::AttackMove : Command::Move,0,units,at};
    c.force=forced || force_;
    issue(c);
    mark(p,c.type==Command::AttackMove,-1);
    voice(c.type==Command::AttackMove ? SoundBank::Voice::Attack : SoundBank::Voice::Walk);
}

void Game::tapWorld(Vec2 p,bool doubleTap) {
    auto g=ground(p);
    if (mode_==Mode::Rally) { setRally({g.x,g.y}); return; }
    if (mode_==Mode::Place) { ghost_={g.x,g.y}; return; }
    if (mode_==Mode::Patrol) {
        issue({Command::Patrol,0,selectedUnits(),{g.x,g.y}}); mark(p,false,-1);
        voice(SoundBank::Voice::Walk); mode_=Mode::Normal; return;
    }
    int target=pick(p);
    auto* t=w().get(target);
    if (mode_==Mode::Reticle) {
        auto* bd=selectedBuilding();
        Command c{Command::UseAbility,0,selectedUnits(),{g.x,g.y},bd ? bd->id : target};
        if (bd) c.value=m_.catalog.building(bd->type).dockAbility;
        issue(c); mode_=Mode::Normal; return;
    }
    if (mode_==Mode::WaterRice) {
        auto peasants=selectedPeasants();
        if (!peasants.empty()) {
            if (t && t->kind==Kind::Building && mine(*t) && t->fire>.01f) {
                issue({Command::Extinguish,0,peasants,t->pos,t->id});
                toast("Extinguishing fire");
            } else {
                int node=-1; float best=4.f;
                const auto& rice=w().rice();
                for (size_t i=0;i<rice.size();++i) {
                    if (!rice[i].active || (rice[i].owner>=0 && rice[i].owner!=me())) continue;
                    float d=std::hypot(rice[i].pos.x-g.x,rice[i].pos.y-g.y);
                    if (d<best) { best=d; node=int(i); }
                }
                issue({Command::WaterRice,0,peasants,{g.x,g.y},node});
                toast("Watering crops: faster regrowth, +50% harvest");
            }
            mark(p,false,target); voice(SoundBank::Voice::Walk);
        }
        mode_=Mode::Normal; return;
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
            auto same=visibleSameType(w(),me(),t->type,[&](const Entity& e) {
                auto s=project({e.pos.x,e.pos.y,e.z});
                return s.x>=0 && s.y>=0 && s.x<=w_ && s.y<=h_;
            });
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

MinimapView Game::minimapView(const Button& b) const {
    const auto& map=m_.terrain.map;
    const float inset=art_.panelRight ? b.w*.055f : 0.f;
    return {b.x+inset,b.y+inset,b.w-2*inset,b.h-2*inset,
            (map.width-1)*Map::tileSize,(map.height-1)*Map::tileSize};
}
void Game::minimapPoint(const Button& b,Vec2 p,Vec2& out) const {
    out=minimapView(b).world(p);
}
void Game::focusMinimap(const Button& b,Vec2 p,bool report) {
    const auto view=minimapView(b);
    auto target=view.world(p);
    if (report && m_.campaign) {
        float best=10.f*density_;
        for (auto site:m_.campaign->activeObjectiveSites()) {
            const auto pixel=view.pixel(site);
            const float distance=std::hypot(p.x-pixel.x,p.y-pixel.y);
            if (distance<best) { best=distance; target=site; focusedObjective_=site; }
        }
        if (best<10.f*density_) objectivePulseUntil_=clock_+1.f;
    }
    cam_.focus={target.x,target.y,m_.terrain.map.floor(target.x,target.y)};
    cam_.clamp(m_.terrain.map);
    if (report) {
        const auto center=cam_.focus; // the ground look-at, even if a foreground hill occludes it
        const auto marker=view.pixel({cam_.focus.x,cam_.focus.y});
        auto r=cam_.right(), f=cam_.forward();
        auto tl=view.pixel(cam_.groundAtFocusPlane({0,0})), tr=view.pixel(cam_.groundAtFocusPlane({1,0}));
        auto bl=view.pixel(cam_.groundAtFocusPlane({0,1}));
        logInfo("minimap_focus tap=%.2f,%.2f rect=%.2f,%.2f,%.2f,%.2f extent=%.2f,%.2f ground=%.3f,%.3f marker=%.2f,%.2f right=%.4f,%.4f forward=%.4f,%.4f corners=%.2f,%.2f,%.2f,%.2f,%.2f,%.2f",
                p.x,p.y,view.x,view.y,view.w,view.h,view.worldW,view.worldH,center.x,center.y,marker.x,marker.y,
                r.x,r.y,f.x,f.y,tl.x,tl.y,tr.x,tr.y,bl.x,bl.y);
    }
}

void Game::activate(const Button& b,bool doubleTap,bool longPress) {
    logInfo("hud_tap act=%d value=%d double=%d long=%d",int(b.act),b.value,int(doubleTap),int(longPress));
    if (!b.enabled) {
        if (b.act==Act::BuildPick) {
            if (w().prerequisitesMet(me(),b.value)) toast("Not enough rice or water");
            else {
                std::string need="Requires ";
                for (int pre : m_.catalog.building(b.value).prerequisites)
                    if (!w().hasComplete(me(),pre)) { need+=shortName(m_.catalog.building(pre).name); break; }
                toast(need);
            }
        }
        else if (b.act==Act::Summon) toast("Needs Yin-Yang points, rice and water");
        else if (b.act==Act::Gear) {
            auto it=m_.catalog.gear.find(b.value);
            auto* bd=selectedBuilding();
            if (it!=m_.catalog.gear.end() && it->second.eatPeasant && bd && w().sacrificeCandidate(*bd)<0)
                toast("Needs one nearby idle worker");
            else if (bd && bd->gearResearch>=0) toast("Research already in progress");
            else toast("Not enough rice or water");
        }
        else if (b.act==Act::Ability) toast(selectedBuilding() ? "Needs docked units, charge and resources" : "Needs stamina, charge or resources");
        else if (b.act==Act::Technique) toast("Needs more Yin-Yang points");
        else if (b.act==Act::Upgrade) toast("Needs 150 Rice and 150 Water");
        else if (b.act==Act::CallPeasant && m_.catalog.units.contains(b.value)) {
            const auto& out=m_.catalog.unit(b.value);
            if (!w().canAfford(me(),out.rice,out.water)) toast("Needs "+std::to_string(out.rice)+" Rice / "+std::to_string(out.water)+" Water");
            else if (auto* bd=selectedBuilding()) {
                for (const auto& slot : m_.catalog.building(bd->type).slots) if (slot.input>=0 && slot.output==b.value) {
                    toast("Needs an idle "+shortName(m_.catalog.unit(slot.input).name)); break;
                }
            }
            logInfo("training_unavailable output=%d reason=%s",b.value,toast_.c_str());
        }
        return;
    }
    auto units=selectedUnits();
    switch (b.act) {
    case Act::Pause: paused_=true; if (audio_) audio_->pause(true); break;
    case Act::Resume: settingsOpen_=false; paused_=false; if (audio_) audio_->pause(false); break;
    case Act::Settings: settingsOpen_=true; if (audio_) audio_->pause(false); break;
    case Act::SettingsBack: settingsOpen_=false; persistSettings(); if (audio_) audio_->pause(true); break;
    case Act::Fps: settings_.fps=!settings_.fps; persistSettings(); break;
    case Act::TestDialogue:
        if (audio_) audio_->dialogue([&](const std::string& p){return os_.open(p);},"Sound/Dialogue/Dragon_Dialogue.H2O","");
        break;
    case Act::Rally: mode_=Mode::Rally; break;
    case Act::AttackAlert: {
        auto p=alerts_.point; cam_.focus={p.x,p.y,m_.terrain.map.floor(p.x,p.y)}; cam_.clamp(m_.terrain.map); alerts_.dismiss(); break;
    }
    case Act::Restart: m_.restart(); reset(); if (audio_) audio_->pause(false); break;
    case Act::NextChapter: advancing_=!nextChapter_.empty(); toMenu_=advancing_; break;
    case Act::Exit: toMenu_=true; break;
    case Act::HudUp: case Act::HudDown:
        hudScale_=std::clamp(hudScale_+(b.act==Act::HudUp ? .1f : -.1f),.8f,1.3f);
        os_.saveSettings(int(std::lround(hudScale_*100)),left_,twist_,invertPan_); break;
    case Act::LeftHand: left_=!left_; os_.saveSettings(int(std::lround(hudScale_*100)),left_,twist_,invertPan_); break;
    case Act::Twist: twist_=!twist_; os_.saveSettings(int(std::lround(hudScale_*100)),left_,twist_,invertPan_); break;
    case Act::InvertPan: invertPan_=!invertPan_; m_.args.invertPan=invertPan_; os_.saveSettings(int(std::lround(hudScale_*100)),left_,twist_,invertPan_); break;
    case Act::North: cam_.yaw=defaultYaw; break;
    case Act::Group: {
        if (longPress) { groups_.assign(b.value,w(),me(),selection_); toast("Group "+std::to_string(b.value+1)+" set ("+std::to_string(groups_.recall(b.value,w(),me()).size())+")"); break; }
        auto g=groups_.recall(b.value,w(),me());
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
    case Act::BoxSelect:
        boxMode_=!boxMode_;
        toast(boxMode_ ? "Box-select ON: drag to select units" : "Pan mode ON: 1-finger drag pans camera");
        break;
    case Act::WaterRice: {
        auto peasants=selectedPeasants();
        if (peasants.empty()) break;
        if (mode_==Mode::WaterRice) {
            // Second tap (or Auto): extinguish nearest burning building if any, else auto-water nearest rice!
            int fireBld=-1;
            for (auto& e : w().entities()) if (e.alive && e.kind==Kind::Building && mine(e) && e.fire>.02f) { fireBld=e.id; break; }
            if (fireBld>=0) {
                issue({Command::Extinguish,0,peasants,w().get(fireBld)->pos,fireBld});
                toast("Extinguishing fire");
            } else {
                issue({Command::WaterRice,0,peasants,{0,0},-1});
                toast("Watering rice crops (+50% yield)");
            }
            voice(SoundBank::Voice::Walk);
            mode_=Mode::Normal;
        } else {
            mode_=Mode::WaterRice;
        }
        break;
    }
    case Act::AttackMove: mode_=mode_==Mode::AttackMove ? Mode::Normal : Mode::AttackMove; break;
    case Act::Patrol: mode_=Mode::Patrol; break;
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
    case Act::Stances: stancesOpen_=!stancesOpen_; break;
    case Act::Portrait: {
        // Tap a portrait to focus that unit; double-tap keeps every selected unit of its type.
        auto* e=w().get(b.value);
        if (!e) break;
        if (doubleTap) {
            std::vector<int> same;
            for (int id : selection_) if (auto* x=w().get(id); x && x->kind==e->kind && x->type==e->type) same.push_back(id);
            select(same,true);
        } else select({b.value},true);
        break;
    }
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
        if (auto* bd=selectedBuilding(); bd && w().dockReady(*bd)) { mode_=Mode::Reticle; break; }
        std::vector<int> users;
        for (int id : units) if (w().canCastAbility(*w().get(id),b.value) ||
            (w().get(id)->ability==b.value && w().get(id)->abilityOn)) users.push_back(id);
        issue({Command::SelectAbility,0,users,{},-1,b.value});
        if (a.usage==2) { selection_=users; mode_=Mode::Reticle; }
        else issue({Command::ToggleAbility,0,users});
        break;
    }
    case Act::Dismount: issue({Command::Dismount,0,units}); break;
    case Act::Ungarrison: if (auto* bd=selectedBuilding()) issue({Command::Ungarrison,0,{},bd->pos,bd->id}); break;
    case Act::TowerPower: if (auto* bd=selectedBuilding()) { issue({Command::TowerPower,0,{},bd->pos,bd->id}); toast("Watchtower power unleashed!"); } break;
    case Act::Upgrade: if (auto* bd=selectedBuilding()) { issue({Command::UpgradeBuilding,0,{},bd->pos,bd->id,b.value}); toast("Upgraded building!"); } break;
    case Act::Demolish: if (auto* bd=selectedBuilding()) { issue({Command::Demolish,0,{},bd->pos,bd->id}); selection_.clear(); } break;
    case Act::Technique: if (auto* bd=selectedBuilding()) { issue({Command::BuyTechnique,0,{},bd->pos,bd->id,b.value}); toast("Researching technique"); } break;
    case Act::Objectives: objectivesOpen_=!objectivesOpen_; logInfo("mission_objectives_open value=%d",int(objectivesOpen_)); break;
    case Act::ChooseDragon: case Act::ChooseSerpent:
        if (m_.campaign) {
            int target=m_.campaign->alignmentTarget(b.act==Act::ChooseDragon,w());
            if (target>=0) issue({Command::Attack,me(),m_.campaign->group("hero"),{},target});
        }
        break;
    case Act::DismissDialogue: dialogue_.reset(); if (audio_) audio_->stopDialogue(); logInfo("%s","mission_dialogue_skipped"); missionCues(); break;
    case Act::SaveMission:
        try { m_.saveMission(); toast(m_.campaign?"Mission saved":"Skirmish saved"); }
        catch (const std::exception& e) { toast("Save failed"); logWarn("mission_save_failed %s",e.what()); }
        break;
    case Act::LoadSkirmish:
        try {
            const auto saved=decodeMissionSave(readMissionFile(privateStorage("skirmish.save")));
            const auto cfg=skirmishConfig(saved);
            require(cfg.map==m_.skirmish.map && cfg.profile==m_.skirmish.profile &&
                    cfg.encode()==m_.skirmish.encode(),"Use Resume skirmish from title for a different match");
            auto replacement=std::make_unique<World>(m_.catalog,m_.terrain.map,cfg.setup);
            std::vector<Brain> brains;
            for (const auto& p:replacement->players()) if (p.ai)
                brains.emplace_back(p.id,p.id==0?m_.ownProfile:m_.enemyProfile,Difficulty(cfg.difficulty));
            replaySkirmish(saved,cfg,*replacement,brains);
            m_.world=std::move(replacement); m_.brains=std::move(brains); m_.missionJournal=saved.commands;
            accumulator_=0; reset(); if (audio_) audio_->pause(false);
            logInfo("skirmish_restored tick=%llu hash=%llu",(unsigned long long)w().tick(),(unsigned long long)w().stateHash());
        } catch (const std::exception& e) { toast("Load failed: open saved game from title"); logWarn("skirmish_resume_failed %s",e.what()); }
        break;
    case Act::CallPeasant: if (auto* bd=selectedBuilding()) issue({Command::CallPeasant,0,{},bd->pos,bd->id,b.value}); break;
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
        if (f.button>=0) { f.action=buttons_[f.button].act; f.value=buttons_[f.button].value; }
        if (f.button>=0 && buttons_[f.button].act==Act::Multi) { multiHeld_=true; multiFinger_=int(t.fingerId); }
        if (f.button>=0 && buttons_[f.button].act==Act::Slider) slide(buttons_[f.button],p.x);
        pressedButton_=f.button;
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
        if (f.action==Act::Slider) {
            for (const auto& b:buttons_) if (b.act==f.action && b.value==f.value) { slide(b,p.x); break; }
            return;
        }
        if (f.kind==Finger::MinimapDrag && f.moved) {
            for (const auto& b : buttons_) if (b.act==Act::Minimap) { focusMinimap(b,p,false); break; }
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
            Vec3 anchor=cam_.toGround(norm(c0),m_.terrain.map);
            float pan=(invertPan_?-1.f:1.f)*settings_.pan;
            Vec2 target{c0.x+(c1.x-c0.x)*pan,c0.y+(c1.y-c0.y)*pan};
            if (s0>8 && s1>8) cam_.zoom(std::pow(s1/s0,settings_.zoom));
            if (twist_) {
                float a0=std::atan2(pb.y-pa.y,pb.x-pa.x), a1=std::atan2(nb.y-na.y,nb.x-na.x);
                float d=a1-a0; if (d>kPi) d-=2*kPi; if (d<-kPi) d+=2*kPi;
                cam_.yaw-=d;
            }
            cam_.anchor(anchor,norm(target),m_.terrain.map);
            return;
        }
        if (f.kind==Finger::Ghost) { auto g=ground(p); ghost_={g.x,g.y}; return; }
        // Natural mobile RTS: 1-finger drag pans camera smoothly; Box button OR 220ms hold-drag draws selection box!
        if (f.kind==Finger::Tap && f.moved) {
            float heldBeforeMove=float(t.timestamp-f.downTick)/1000.f;
            f.kind=(boxMode_ || heldBeforeMove>=0.22f) ? Finger::Box : Finger::Pan;
        }
        if (f.kind==Finger::Pan) {
            cam_.aspect=float(w_)/float(h_);
            float pan=(invertPan_?-1.f:1.f)*settings_.pan;
            cam_.pan(norm(before),norm({before.x+(p.x-before.x)*pan,before.y+(p.y-before.y)*pan}),m_.terrain.map);
        }
        if (f.kind==Finger::Box) marquee_=std::pair{f.start,p};
        return;
    }
    // FINGERUP
    Finger done=f;
    fingers_.erase(it);
    pressedButton_=-1;
    if (int(done.id)==multiFinger_) { multiHeld_=false; multiFinger_=-1; }
    float held=float(t.timestamp-done.downTick)/1000.f;
    if (done.button>=0) {
        auto hit=std::find_if(buttons_.begin(),buttons_.end(),[&](const Button& b){return b.act==done.action && b.value==done.value;});
        if (hit==buttons_.end()) return;
        auto b=*hit;
        if (b.act==Act::Slider) { slide(b,p.x); persistSettings(); return; }
        if (b.act==Act::Minimap) {
            if (done.moved) { focusMinimap(b,p,true); return; }
            Vec2 at; minimapPoint(b,p,at);
            if (mode_==Mode::Rally) setRally(at);
            else if (mode_==Mode::Reticle && selectedBuilding()) {
                const auto* bd=selectedBuilding();
                issue({Command::UseAbility,0,{},at,bd->id,m_.catalog.building(bd->type).dockAbility});
                mode_=Mode::Normal;
            } else if (mode_==Mode::Patrol && !selectedUnits().empty()) {
                issue({Command::Patrol,0,selectedUnits(),at}); mode_=Mode::Normal; voice(SoundBank::Voice::Walk);
            } else if (!done.moved && (held>=.5f || force_) && !selectedUnits().empty()) {
                Command c{mode_==Mode::AttackMove ? Command::AttackMove : Command::Move,0,selectedUnits(),at};
                c.force=force_; issue(c); mode_=Mode::Normal; voice(SoundBank::Voice::Walk);
            } else if (mode_==Mode::AttackMove && !selectedUnits().empty()) {
                issue({Command::AttackMove,0,selectedUnits(),at}); mode_=Mode::Normal;
            } else focusMinimap(b,p,true);
            return;
        }
        if (!b.hit(p.x,p.y)) return;
        bool dbl=held<.5f && lastTap_.act==b.act && lastTap_.value==b.value && std::chrono::duration<float>(now-lastTap_.when).count()<.32f;
        if (held>=.5f) lastTap_={}; else lastTap_={b.act,b.value,-1,p,now};
        activate(b,dbl,held>=.5f);
        return;
    }
    if (!done.world) return;
    if (done.kind==Finger::Box) { boxSelect(done.start,done.pos,multiHeld_); marquee_.reset(); boxMode_=false; return; }
    if (done.kind!=Finger::Tap || done.moved) { marquee_.reset(); return; }
    if (!fingers_.empty() && std::any_of(fingers_.begin(),fingers_.end(),[](auto& x){ return x.second.world; })) return;
    int entity=pick(p);
    bool dbl=lastTap_.act==Act::None && lastTap_.entity==entity && std::hypot(lastTap_.at.x-p.x,lastTap_.at.y-p.y)<30*density_ &&
             std::chrono::duration<float>(now-lastTap_.when).count()<.32f;
    lastTap_={Act::None,-2,entity,p,now};
    tapWorld(p,dbl);
}

void Game::mouse(const SDL_Event& e) {
    // Hardware mouse: left select/box, right smart command, wheel zoom, middle drag pan.
    int lw,lh; SDL_GetWindowSize(window_,&lw,&lh);
    auto scale=[&](int x,int y){ return Vec2{float(x)*w_/std::max(1,lw),float(y)*h_/std::max(1,lh)}; };
    const Uint8* keys=SDL_GetKeyboardState(nullptr);
    bool shift=keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
    if (e.type==SDL_MOUSEWHEEL) { if (e.wheel.which!=SDL_TOUCH_MOUSEID) cam_.zoom(std::pow(e.wheel.y>0 ? 1.12f : 1/1.12f,settings_.zoom)); return; }
    if (e.type==SDL_MOUSEBUTTONDOWN) {
        if (e.button.which==SDL_TOUCH_MOUSEID) return;
        Vec2 p=scale(e.button.x,e.button.y);
        mouseDown_=p; mouseDrag_=false; mouseLeft_=e.button.button==SDL_BUTTON_LEFT;
        return;
    }
    if (e.type==SDL_MOUSEMOTION) {
        if (e.motion.which==SDL_TOUCH_MOUSEID) return;
        Vec2 p=scale(e.motion.x,e.motion.y);
        if (e.motion.state&SDL_BUTTON_LMASK) for (const auto& b : buttons_) {
            if (b.act==Act::Slider && b.hit(mouseDown_.x,mouseDown_.y)) { slide(b,p.x); return; }
            if (b.act==Act::Minimap && b.hit(mouseDown_.x,mouseDown_.y)) { focusMinimap(b,p,false); return; }
        }
        if (e.motion.state&SDL_BUTTON_MMASK) { cam_.aspect=float(w_)/float(h_); auto before=scale(e.motion.x-e.motion.xrel,e.motion.y-e.motion.yrel); cam_.pan(norm(invertPan_ ? p : before),norm(invertPan_ ? before : p),m_.terrain.map); }
        if ((e.motion.state&SDL_BUTTON_LMASK) && std::hypot(p.x-mouseDown_.x,p.y-mouseDown_.y)>6) { mouseDrag_=true; marquee_=std::pair{mouseDown_,p}; }
        return;
    }
    if (e.type==SDL_MOUSEBUTTONUP) {
        if (e.button.which==SDL_TOUCH_MOUSEID) return;
        Vec2 p=scale(e.button.x,e.button.y);
        if (e.button.button==SDL_BUTTON_LEFT) {
            for (const auto& b : buttons_) if (b.hit(mouseDown_.x,mouseDown_.y)) {
                if (b.act==Act::Slider) { slide(b,p.x); persistSettings(); return; }
                if (b.act==Act::Minimap) {
                    Vec2 at; minimapPoint(b,p,at);
                    if (std::hypot(p.x-mouseDown_.x,p.y-mouseDown_.y)>6) focusMinimap(b,p,true);
                    else if (mode_==Mode::Rally) setRally(at);
                    else if (mode_==Mode::AttackMove || force_) { Command c{mode_==Mode::AttackMove?Command::AttackMove:Command::Move,0,selectedUnits(),at}; c.force=force_; issue(c); mode_=Mode::Normal; }
                    else focusMinimap(b,p,true);
                    return;
                }
            }
            if (mouseDrag_) { boxSelect(mouseDown_,p,shift); marquee_.reset(); mouseDrag_=false; return; }
            for (int i=int(buttons_.size())-1;i>=0;--i) if (buttons_[i].hit(p.x,p.y)) {
                auto b=buttons_[i];
                if (b.act==Act::Minimap) focusMinimap(b,p,true);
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
                Vec2 at; minimapPoint(b,p,at); Command c{mode_==Mode::AttackMove?Command::AttackMove:Command::Move,0,selectedUnits(),at}; c.force=force_; issue(c); mode_=Mode::Normal; return;
            }
            if (mode_==Mode::Place || mode_==Mode::Reticle || mode_==Mode::AttackMove || mode_==Mode::Patrol) { mode_=Mode::Normal; return; }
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
        if (settingsOpen_) { settingsOpen_=false; persistSettings(); if (audio_) audio_->pause(true); }
        else if (mode_!=Mode::Normal) mode_=Mode::Normal;
        else if (paused_) { paused_=false; if (audio_) audio_->pause(false); }
        else { paused_=true; if (audio_) audio_->pause(true); }
        return;
    }
    if (paused_ || w().over()) return;
    if (k>=SDLK_1 && k<=SDLK_4) {
        int g=int(k-SDLK_1);
        Button b{Act::Group,g};
        activate(b,false,ctrl);
        return;
    }
    switch (k) {
    case SDLK_a: if (!units.empty()) mode_=Mode::AttackMove; break;
    case SDLK_t: if (!units.empty()) mode_=Mode::Patrol; break;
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
    const int viewer=me();
    for (const auto& ev : world.events) {
        auto report=[&](const char* issue) {
            logWarn("event_bounds type=%s(%d) entity=%d value=%d player=%d viewer=%d issue=%s",
                    eventName(ev.type),int(ev.type),ev.entity,ev.value,ev.player,viewer,issue);
        };
        const auto feedback=inspectEventFeedback(world,m_.terrain.map,ev,viewer);
        if (feedback.issue) { report(feedback.issue); continue; }
        if (ev.type==Event::Damage) {
            const auto* subject=feedback.subject;
            if (!world.isEnemy(viewer,subject->owner) && !subject->hidden) {
                auto p=project({ev.pos.x,ev.pos.y,feedback.ground+1.f});
                bool away=p.x<0 || p.y<0 || p.x>float(w_) || p.y>float(h_);
                if (alerts_.notify(clock_,ev.pos,away,ev.damage)) {
                    if (audio_) audio_->abilityCue(Audio::AbilityCue::Warning);
                    logInfo("under_attack entity=%d point=%.1f,%.1f",ev.entity,ev.pos.x,ev.pos.y);
                }
            }
            continue;
        }
        auto cue=[&](Audio::AbilityCue kind) {
            auto& next=lastAbilityCue_[size_t(kind)];
            if (audio_ && (feedback.visible || ev.player==viewer) && clock_>=next) {
                audio_->abilityCue(kind); next=clock_+.18f;
            }
        };
        auto abilityFx=[&](Renderer::AbilityVisual style,Color color,float radius,float life,const char* fallback="") {
            if (feedback.visible && fx_.size()<48) {
                int effect=-1;
                if (ev.type!=Event::GearSacrifice && ev.type!=Event::Companion)
                    if (auto it=m_.catalog.abilities.find(ev.value);it!=m_.catalog.abilities.end())
                        effect=ev.type==Event::Magic ? it->second.sourceEffect : it->second.targetEffect;
                fx_.push_back({{ev.pos.x,ev.pos.y,feedback.ground+.12f},clock_,life,radius,color,false,style,effect,fallback});
            }
        };
        // Feedback is non-authoritative; protect the match from a malformed
        // notification while retaining an exact diagnostic if a lookup regresses.
        try {
        switch (ev.type) {
        case Event::Died:
            if (feedback.unit && feedback.visible) {
                const auto& d=*feedback.subject;
                if (d.corpseLeft>0 && feedback.unit->organic) {
                    if (++bloodPools_<=3) logInfo("blood_pool entity=%d lifetime=%.1f",d.id,d.corpseLeft);
                }
                if (audio_ && d.id%3==0) audio_->speech(d.type,SoundBank::Voice::Death,.7f);
            }
            break;
        case Event::Hit:
            if (feedback.visible) {
                combatUntil_=clock_+12;
                Vec3 point{ev.pos.x,ev.pos.y,feedback.ground+1.1f};
                if (feedback.unit && feedback.unit->organic && ev.damage>0) {
                    if (bloodBursts_.size()<64) bloodBursts_.push_back({point,ev.direction,ev.damage,clock_,uint32_t(ev.entity)^uint32_t(world.tick())});
                    if (++bloodHits_<=3) logInfo("blood_hit entity=%d damage=%.2f direction=%.2f,%.2f",ev.entity,ev.damage,ev.direction.x,ev.direction.y);
                } else if (feedback.building && ev.damage>0) {
                    const auto& k=*feedback.building;
                    float r=std::max(.5f,.5f*std::max(k.hi.x-k.lo.x,k.hi.y-k.lo.y));
                    point.x-=ev.direction.x*r*.73f;
                    point.y-=ev.direction.y*r*.73f;
                    const auto z=m_.terrain.map.tryFloor(point.x,point.y);
                    if (!z) { report("building hit terrain sample invalid"); break; }
                    point.z=*z+std::clamp(r*.65f,.8f,2.5f);
                    if (buildingHits_.size()>=64) buildingHits_.erase(buildingHits_.begin());
                    buildingHits_.push_back({ev.entity,point,ev.direction,ev.damage,clock_,r,
                                             uint32_t(ev.entity)^uint32_t(world.tick())});
                } else if (fx_.size()<48) fx_.push_back({point,clock_,0.32f,0.65f,{1.f,.82f,.35f,.85f}});
                if (audio_) {
                    Vec2 s=norm(project({ev.pos.x,ev.pos.y,0}));
                    float vol=(s.x>-.2f && s.x<1.2f && s.y>-.2f && s.y<1.2f) ? 1.f : .35f;
                    int sound=-1;
                    auto weapon=m_.catalog.weapon(ev.value);
                    if (auto it=m_.rules.projectiles.find(weapon.projectile);it!=m_.rules.projectiles.end()) {
                        const char* key=feedback.unit ? "SoundCollisionFlesh" : "SoundCollisionWood";
                        if (it->second.contains(key)) sound=it->second.integer(key);
                    }
                    if (!audio_->effectEvent(sound,vol*.6f)) audio_->impact(ev.value,feedback.building!=nullptr,vol);
                }
                if (fx_.size()<48) {
                    int effect=-1;
                    auto weapon=m_.catalog.weapon(ev.value);
                    if (auto it=m_.rules.projectiles.find(weapon.projectile);it!=m_.rules.projectiles.end()) {
                        const char* key=feedback.unit ? "EffectCollisionFlesh" : "EffectCollisionWood";
                        if (it->second.contains(key)) effect=it->second.integer(key);
                    }
                    if (effect>=0 || !feedback.unit) fx_.push_back({point,clock_,.32f,.65f,{1,.82f,.35f,.85f},false,
                        Renderer::AbilityVisual::Aura,effect,"Weapon_Spark.LFX"});
                }
            }
            break;
        case Event::Explosion:
            if (feedback.visible && fx_.size()<48) {
                combatUntil_=clock_+12;
                fx_.push_back({{ev.pos.x,ev.pos.y,feedback.ground+.12f},clock_,.65f,float(ev.value)/100.f,{1.f,.5f,.1f,1.f},true,
                    Renderer::AbilityVisual::Aura,-1,"Explosion_01.UVA"});
            }
            break;
        case Event::Ignite:
            if (ev.player==me()) toast("Fire is spreading!");
            break;
        case Event::Harvest:
            if (ev.value==3 && feedback.visible && fx_.size()<48) {
                fx_.push_back({{ev.pos.x,ev.pos.y,feedback.ground+0.25f},clock_,0.75f,1.5f,{.28f,.78f,1.f,.9f},false,
                    Renderer::AbilityVisual::Aura,-1,"Water_Splash.LFX"});
            }
            break;
        case Event::Magic:
            if (auto it=m_.catalog.abilities.find(ev.value); it!=m_.catalog.abilities.end() && it->second.dot)
                abilityFx(Renderer::AbilityVisual::Expire,{.42f,.95f,.22f,.9f},2.f,1.f,"Poison.lfx");
            else abilityFx(Renderer::AbilityVisual::Aura,{.72f,.45f,1.f,.9f},1.8f,.85f,"glow.UVA");
            cue(Audio::AbilityCue::Cast);
            break;
        case Event::Heal:
            abilityFx(Renderer::AbilityVisual::Cleanse,{.25f,1.f,.45f,.95f},1.6f,1.f,"Healing_Glow.LFX"); cue(Audio::AbilityCue::Heal);
            break;
        case Event::Cleanse:
            abilityFx(Renderer::AbilityVisual::Cleanse,{.25f,.9f,1.f,.95f},2.f,1.f); cue(Audio::AbilityCue::Cleanse);
            break;
        case Event::Raise:
            abilityFx(Renderer::AbilityVisual::Raise,{.75f,.35f,1.f,.95f},2.f,1.2f); cue(Audio::AbilityCue::Raise);
            if (ev.player==viewer) toast("Corpse raised");
            break;
        case Event::Link:
            abilityFx(Renderer::AbilityVisual::Link,{.25f,.95f,1.f,.95f},1.7f,.8f); cue(Audio::AbilityCue::Link);
            if (ev.player==viewer && ev.damage==0) toast("Damage link active");
            break;
        case Event::Steal:
            abilityFx(Renderer::AbilityVisual::Theft,{1.f,.85f,.28f,.95f},2.f,1.1f); cue(Audio::AbilityCue::Steal);
            if (ev.player==viewer) toast("Resources recovered");
            break;
        case Event::Sacrifice:
            abilityFx(Renderer::AbilityVisual::Sacrifice,{1.f,.2f,.1f,.95f},3.5f,1.1f); cue(Audio::AbilityCue::Sacrifice);
            combatUntil_=clock_+12;
            break;
        case Event::Disarm:
            abilityFx(Renderer::AbilityVisual::Blind,{1.f,.93f,.5f,.95f},1.9f,.6f); cue(Audio::AbilityCue::Disarm);
            break;
        case Event::SweepStarted: case Event::SweepHit:
            abilityFx(Renderer::AbilityVisual::Sweep,{1.f,.42f,.1f,.95f},2.5f,.8f); cue(Audio::AbilityCue::Sweep);
            if (ev.type==Event::SweepStarted && ev.player==viewer) toast("Sweep unleashed");
            combatUntil_=clock_+12;
            break;
        case Event::SummonExpired:
            abilityFx(Renderer::AbilityVisual::Expire,{.58f,.47f,.7f,.9f},1.5f,.8f); cue(Audio::AbilityCue::Expire);
            if (ev.player==viewer) toast("Summon faded");
            break;
        case Event::GearSacrifice:
            abilityFx(Renderer::AbilityVisual::Sacrifice,{.85f,.16f,.25f,.95f},1.8f,1.f,"Blood_Spurt1.LFX");
            cue(Audio::AbilityCue::Sacrifice);
            if (ev.player==viewer) toast("Worker sacrificed for gear");
            break;
        case Event::Contagion:
            abilityFx(Renderer::AbilityVisual::Expire,{.38f,.92f,.1f,.9f},1.5f,.8f,"Poison.lfx"); cue(Audio::AbilityCue::Contagion);
            break;
        case Event::Companion:
            abilityFx(Renderer::AbilityVisual::Raise,{.68f,.9f,.35f,.9f},1.6f,.9f,"glow.UVA"); cue(Audio::AbilityCue::Companion);
            if (ev.player==viewer) toast("Companion joined its leader");
            break;
        case Event::Feral:
            abilityFx(Renderer::AbilityVisual::Sacrifice,{1,.4f,.08f,.95f},2.f,.7f,"Flame_Glow.UVA"); cue(Audio::AbilityCue::Feral);
            if (ev.player==viewer) toast("Feral state active");
            break;
        case Event::Armor:
            abilityFx(Renderer::AbilityVisual::Blind,{.65f,.85f,1,.95f},1.5f,.6f,"Barrier_Glow.UVA"); cue(Audio::AbilityCue::Armor);
            break;
        case Event::Blessing:
            abilityFx(Renderer::AbilityVisual::Cleanse,{.6f,1,.5f,.95f},1.4f,.8f,"Healing_Glow.LFX"); cue(Audio::AbilityCue::Blessing);
            break;
        case Event::Charge: case Event::Trample:
            abilityFx(Renderer::AbilityVisual::Sweep,{.95f,.75f,.42f,.85f},ev.type==Event::Charge ? 2.f : 1.2f,.45f,"smoke.UVA");
            cue(Audio::AbilityCue::Sweep); combatUntil_=clock_+12;
            break;
        case Event::Mount:
            abilityFx(Renderer::AbilityVisual::Aura,{.85f,.76f,.45f,.8f},1.2f,.6f,"glow.UVA");
            cue(Audio::AbilityCue::Companion);
            if (ev.player==viewer) toast(ev.value ? "Horse acquired" : "Dismounted");
            break;
        case Event::Attack:
            if (feedback.visible) {
                combatUntil_=clock_+12;
                auto weapon=m_.catalog.weapon(ev.value);
                if (auto it=m_.rules.projectiles.find(weapon.projectile);it!=m_.rules.projectiles.end()) {
                    if (audio_ && it->second.contains("SoundLaunch")) audio_->effectEvent(it->second.integer("SoundLaunch"),.55f);
                    if (fx_.size()<48 && it->second.contains("EffectLaunch")) {
                        int asset=it->second.integer("EffectLaunch");
                        const auto* unit=world.entityRecord(ev.entity);
                        if (asset>=0 && unit && unit->kind==Kind::Unit) {
                            auto k=m_.catalog.units.find(unit->type);
                            if (k!=m_.catalog.units.end()) {
                                Vec3 launch{ev.pos.x,ev.pos.y,unit->z+std::max(k->second.releaseHeight,weapon.launchHeight)+(unit->mounted?.85f:0.f)};
                                for (const auto& shot:world.projectiles()) if (shot.source==ev.entity && shot.weapon.type==ev.value && shot.time<=Dt*1.1f) { launch=shot.from; break; }
                                fx_.push_back({launch,clock_,.45f,.6f,{1,1,1,.9f},false,Renderer::AbilityVisual::Aura,asset,""});
                            }
                        }
                    }
                }
            }
            break;
        case Event::Birds: if (feedback.explored && birds_.size()<128) birds_.push_back({{ev.pos.x,ev.pos.y,feedback.ground},clock_}); break;
        case Event::Built:
            if (ev.player==viewer) {
                if (audio_) audio_->clanEffect(feedback.viewer->clan,"SFXBuildingComplete");
                toast(shortName(feedback.building->name)+" complete");
            }
            break;
        case Event::Trained:
            if (ev.player==viewer) {
                logInfo("event_trained player=%d entity=%d value=%d name=%s",ev.player,ev.entity,ev.value,feedback.unit->name.c_str());
                toast(shortName(feedback.unit->name)+" trained");
            }
            break;
        case Event::Summon: if (ev.player==viewer) toast(shortName(feedback.unit->name)+" has arrived"); break;
        case Event::Gear: if (ev.player==viewer && feedback.subject->alive && feedback.subject->kind==Kind::Building) toast("Battle gear ready"); break;
        default: break;
        }
        } catch (const std::out_of_range& e) {
            report(e.what());
        } catch (const std::exception& e) {
            report(e.what());
            throw;
        }
        logAudioWarnings(&ev);
    }
    world.events.clear();
    logAudioWarnings();
    std::erase_if(birds_,[&](auto& b){ return clock_-b.second>2.5f; });
    std::erase_if(fx_,[&](auto& x){ return clock_-x.time>x.life; });
    std::erase_if(bloodBursts_,[&](auto& x){ return clock_-x.time>.65f; });
    std::erase_if(buildingHits_,[&](auto& x){ return clock_-x.time>.60f; });
}

void Game::simulate(float dt) {
    if (paused_ || w().over()) return;
    bool isLan=m_.args.lan && m_.args.lan->active();
    accumulator_+=dt*float(isLan ? 1 : m_.args.speed);
    animClock_+=dt*float(isLan ? 1 : m_.args.speed);
    int steps=0;
    while (accumulator_>=Dt && steps<8*std::max(1,m_.args.speed)) {
        if (isLan && (w().tick()%net::kLockstepInterval)==0) {
            std::vector<Command> turnCmds;
            if (!m_.args.lan->stepTurn(lanTurn_,w().stateHash(),turnCmds)) {
                lanWaiting_=true;
                accumulator_=std::min(accumulator_,Dt);
                break;
            }
            lanWaiting_=false;
            ++lanTurn_;
            for (const auto& cmd : turnCmds) w().issue(cmd);
        }
        auto& ents=w().entities();
        prev_.resize(ents.size());
        for (auto& e : ents) prev_[e.id]=e.pos;
        stage("ai",[&]{ for (auto& b : m_.brains) b.update(w()); });
        stage("sim_step",[&]{ w().step(); });
        if (m_.campaign) { m_.campaign->update(w()); missionCues(); }
        stage("events",[&]{ events(); });
        accumulator_-=Dt; ++steps;
        if (w().tick()%4==0) renderer_->fog(w().fog(me()),w().fogWidth(),w().fogHeight());
        if (w().tick()%(TickHz*10)==0 && w().players().size()>=2) {
            const auto& a=w().players()[0]; const auto& b=w().players()[1];
            logInfo("match t=%.0f players=%zu pop=%d,%d rice=%d,%d water=%d,%d yy=%d,%d kills=%d,%d commands=%d",w().seconds(),w().players().size(),w().population(0),w().population(1),
                    int(a.rice),int(b.rice),int(a.water),int(b.water),a.points,b.points,a.kills,b.kills,commands_);
        }
        if (w().over()) break;
    }
    if (accumulator_>Dt*4) accumulator_=0;
    if (m_.campaign) missionCues();
    if (audio_) {
        bool combat=clock_<combatUntil_;
        if (m_.campaign && m_.campaign->music()=="combat") combat=true;
        else if (m_.campaign && m_.campaign->music()=="normal") combat=false;
        audio_->music(w().players()[me()].clan,combat);
    }
    std::erase_if(selection_,[&](int id){ auto* e=w().get(id); return !e || e->hidden; });
}

Game::Outcome Game::run() {
    auto previous=Clock::now(), window=previous;
    std::vector<float> frames;
    bool active=true, done=false, reset=false, resumeAudio=false;
#ifdef BR_VERIFY_CONTEXT_LOSS
    bool forceLoss=true;
#endif
    while (!done) {
        if (toMenu_) { if (audio_) audio_->pause(true); return advancing_ ? Outcome::Advance : Outcome::Menu; }
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type==SDL_QUIT) { done=true; break; }
            if (e.type==SDL_RENDER_DEVICE_RESET) { reset=true; logInfo("%s","SDL_RENDER_DEVICE_RESET"); continue; }
            if (e.type==SDL_APP_WILLENTERBACKGROUND || e.type==SDL_APP_DIDENTERBACKGROUND) {
                if (active) {
                    active=false; fingers_.clear(); marquee_.reset(); pressedButton_=-1; multiHeld_=false; multiFinger_=-1;
                    if (audio_) audio_->pause(true); persistSettings();
                    if (!w().over() && !(m_.args.lan && m_.args.lan->active())) try {
                        m_.saveMission(); logInfo("suspend_checkpoint tick=%llu",(unsigned long long)w().tick());
                    } catch (const std::exception& ex) { logWarn("suspend_checkpoint_failed %s",ex.what()); }
#ifdef BR_VERIFY_CONTEXT_LOSS
                    // EGL defers deletion until SDL unbinds on surface teardown.
                    // Its real Android restore path must then create a new context.
                    if (forceLoss && eglGetCurrentContext()!=EGL_NO_CONTEXT) {
                        forceLoss=false;
                        require(eglDestroyContext(eglGetCurrentDisplay(),eglGetCurrentContext())==EGL_TRUE,"Could not force EGL context loss");
                        logInfo("%s","egl_context_destruction_requested");
                    }
#endif
                }
            }
            else if (e.type==SDL_APP_DIDENTERFOREGROUND) {
                active=true; previous=window=Clock::now(); frames.clear(); insets_=os_.insets();
                SDL_GL_GetDrawableSize(window_,&w_,&h_);
                if (SDL_GL_GetCurrentContext() && w_>0 && h_>0) renderer_->resize(w_,h_);
                resumeAudio=true;
                logInfo("foreground_resume tick=%llu viewport=%dx%d",(unsigned long long)w().tick(),w_,h_);
            } else if (e.type==SDL_WINDOWEVENT && e.window.event==SDL_WINDOWEVENT_SIZE_CHANGED) {
                SDL_GL_GetDrawableSize(window_,&w_,&h_); renderer_->resize(w_,h_); insets_=os_.insets();
            } else if (active) handle(e);
        }
        if (done) break;
        if (!active) { SDL_Delay(30); continue; }
        if (w_<=0 || h_<=0 || !SDL_GL_GetCurrentContext()) { SDL_Delay(30); continue; }
        if (reset || !renderer_->valid() || !canvas_->valid()) {
            if (reset) { renderer_->contextLost(); canvas_->contextLost(); }
            loadGraphics(); layoutSignature_.clear();
            previous=window=Clock::now(); frames.clear();
            logInfo("gles_resources_recovered reset=%d textures=%d meshes=%zu hud=%d tick=%llu",int(reset),
                int(renderer_->valid()),renderer_->residentModels(),int(canvas_->valid() && glIsTexture(art_.stop.tex)),
                (unsigned long long)w().tick());
            reset=false;
        }
        if (resumeAudio) {
            // Streaming is pumped on this thread. Keep the mixer paused until
            // model/atlas uploads finish and it can be fed again every frame.
            if (audio_ && (!paused_ || settingsOpen_)) { audio_->pump(); audio_->pause(false); }
            resumeAudio=false;
        }
        auto now=Clock::now();
        float dt=std::min(.1f,std::chrono::duration<float>(now-previous).count());
        previous=now; clock_+=dt;
        stage("simulate",[&]{ simulate(dt); });
        if (audio_ && (!paused_ || settingsOpen_)) audio_->pump();
        cam_.aspect=float(w_)/float(h_);
        stage("layout",[&]{ layout(); });
        stage("draw_world",[&]{ drawWorld(); });
        stage("draw_hud",[&]{ drawHud(); });
        SDL_GL_SwapWindow(window_);
        if (!logged_) { logged_=true; os_.text("showStatus",""); logInfo("hud_ready buttons=%zu u=%.0f",buttons_.size(),u()); }
        // Re-log the HUD whenever its button set changes so device tests can target real controls.
        std::string signature;
        for (auto& b : buttons_) signature+=std::to_string(int(b.act))+":"+std::to_string(b.value)+":"+std::to_string(int(b.x))+","+std::to_string(int(b.y))+","+std::to_string(int(b.w))+","+std::to_string(int(b.h))+":"+std::to_string(b.on)+";";
        if (auto* b=selectedBuilding()) signature+="training:"+std::to_string(b->training)+":"+std::to_string(b->queue.size());
        char view[64];
        std::snprintf(view,sizeof view,"cam:%d,%d,%d",int(cam_.focus.x),int(cam_.focus.y),int(cam_.half*4));
        if (view!=cameraSignature_) { cameraSignature_=view; cameraMoved_=clock_; }
        else if (cameraMoved_>0 && clock_-cameraMoved_>.5f) { cameraMoved_=-1; signature+=view; layoutSignature_.clear(); }
        if (signature!=layoutSignature_) {
            layoutSignature_=signature;
            logInfo("hud_layout buttons=%zu viewport=%dx%d insets=%d,%d,%d,%d",buttons_.size(),w_,h_,insets_[0],insets_[1],insets_[2],insets_[3]);
            for (auto& b : buttons_) logInfo("hud_button act=%d value=%d x=%.0f y=%.0f w=%.0f h=%.0f on=%d",int(b.act),b.value,b.x,b.y,b.w,b.h,int(b.on));
            // Own buildings on screen (trains=1 for dojos), so device tests can tap real structures.
            for (auto& e : w().entities()) {
                if (!e.alive || e.kind!=Kind::Building || !mine(e) || !e.complete) continue;
                const auto& k=m_.catalog.building(e.type);
                auto s=project({e.pos.x,e.pos.y,m_.terrain.map.floor(e.pos.x,e.pos.y)+1.f});
                if (s.x<0 || s.y<0 || s.x>w_ || s.y>h_) continue;
                bool trains=std::any_of(k.slots.begin(),k.slots.end(),[](auto& sl){ return sl.input>=0; });
                logInfo("hud_building id=%d type=%d trains=%d x=%.0f y=%.0f name=%s",e.id,e.type,int(trains),s.x,s.y,k.name.c_str());
                if (trainingDestination(e)) logInfo("training_target building=%d",e.id);
            }
            if (auto* b=selectedBuilding()) logInfo("training_card building=%d active=%d queue=%zu remaining=%.2f",b->id,b->training,b->queue.size(),b->trainLeft);
        }
        if (w().over() && !overLogged_) {
            overLogged_=true;
            int win=w().winner();
            int k0=w().players().empty() ? 0 : w().players()[0].kills;
            int k1=w().players().size()>1 ? w().players()[1].kills : 0;
            logInfo("match_over winner=%d team=%d clan=%d seconds=%.0f kills=%d,%d sounds_played=%d sounds_decoded=%d audio_device=%d",win,
                    w().winningTeam(),win>=0 && size_t(win)<w().players().size() ? w().players()[win].clan : -1,w().seconds(),k0,k1,
                    audio_ ? audio_->played() : 0,audio_ ? audio_->decoded() : 0,audio_ && audio_->ready() ? 1 : 0);
            if (m_.campaign && w().isWinner(me())) {
                try {
                    const auto& script=m_.campaign->script();
                    const auto branch=m_.campaign->alignmentUnlock();
                    completeMission(missionStorage(),script.id,branch);
                    if (m_.args.missions) {
                        const auto completed=readMissionProgress(missionStorage());
                        if (const auto* next=nextMission(*m_.args.missions,script,completed,branch)) nextChapter_=next->id;
                    }
                    logInfo("mission_unlocked id=%s next=%s",script.id.c_str(),nextChapter_.c_str());
                }
                catch (const std::exception& e) { logWarn("mission_progress_failed %s",e.what()); }
            }
            if (audio_) audio_->clanSpeech(w().players()[me()].clan,w().isWinner(me()) ? "SpeechFXVictory" : "SpeechFXLoss");
        }
        auto present=Clock::now();
        frames.push_back(std::chrono::duration<float,std::milli>(present-now).count()+dt*0);
        float elapsed=std::chrono::duration<float>(present-window).count();
        if (elapsed>=5) {
            size_t n=frames.size();
            std::vector<float> sorted=frames; std::nth_element(sorted.begin(),sorted.begin()+(n-1)*95/100,sorted.end());
            fps_=n/elapsed;
            logInfo("frames=%zu seconds=%.2f fps=%.1f p95_ms=%.1f entities=%zu",n,elapsed,fps_,sorted[(n-1)*95/100],w().entities().size());
            if (audio_) audio_->reportHealth();
            frames.clear(); window=present;
        }
    }
    return Outcome::Quit;
}
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_org_battlerealms_skirmish_LibraryActivity_mapNames(JNIEnv* env,jclass,jint fd,jlong offset,jlong length) {
    try {
        Archive a(fileFromRange(fd,offset,length));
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
        SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE,8);
        // 4x MSAA smooths model and prop silhouettes; drop it if the device refuses the config.
        for (int samples : {4,0}) {
            SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS,samples ? 1 : 0);
            SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES,samples);
            window=SDL_CreateWindow("Battle Realms",0,0,960,540,SDL_WINDOW_OPENGL|SDL_WINDOW_FULLSCREEN_DESKTOP|SDL_WINDOW_ALLOW_HIGHDPI);
            if (window && (gl=SDL_GL_CreateContext(window))) { logInfo("gl_config msaa=%d stencil=8",samples); break; }
            if (window) { SDL_DestroyWindow(window); window=nullptr; }
            logWarn("gl_config msaa=%d failed reason=%s",samples,SDL_GetError());
        }
        require(window!=nullptr && gl!=nullptr,SDL_GetError());
        SDL_GL_SetSwapInterval(1);
        // Title and Skirmish setup screens (unless the launcher asked for an immediate start),
        // then the match; quitting a match returns to the setup screen.
        auto menu=std::make_unique<Menu>(window,platform);
        MenuChoice choice;
        choice.map=args.map; choice.profile=args.profile; choice.clan=args.clan; choice.enemy=args.enemy;
        choice.hud=args.hud; choice.left=args.left; choice.twist=args.twist; choice.invertPan=args.invertPan;
        choice.speed=args.speed; choice.fogOfWar=args.fogOfWar; choice.difficulty=args.difficulty;
        bool showMenu=args.menu, atSetup=false;
        std::string advance;
        while (true) {
            if (showMenu) {
                const bool advancing=!advance.empty() && menu->startCampaign(choice,advance);
                advance.clear();
                if (!advancing && !menu->run(choice,atSetup)) break;
                args.mode=choice.mode; args.map=choice.map; args.profile=choice.profile;
                args.clan=choice.clan; args.enemy=choice.enemy;
                args.hud=choice.hud; args.left=choice.left; args.twist=choice.twist; args.invertPan=choice.invertPan;
                args.town=choice.town; args.army=choice.army; args.speed=choice.speed;
                args.fogOfWar=choice.fogOfWar; args.slots=choice.slots;
                args.localPlayer=choice.localPlayer; args.missionId=choice.missionId;
                args.missionScript=choice.missionScript; args.resumeMission=choice.resumeMission; args.missions=choice.missions;
                args.skirmishResume=choice.skirmishResume;
                args.lan=choice.lan; args.difficulty=choice.difficulty;
                platform.saveSettings(args.hud,args.left,args.twist,args.invertPan);
            }
            menu->loading(args.map,"Reading terrain, models, audio and the workbook",0.45f);
            auto t0=Clock::now();
            std::unique_ptr<Match> match;
            try { match=std::make_unique<Match>([&](const std::string& p){ return platform.open(p); },args); }
            catch (const std::exception& e) {
                if (!args.skirmishResume && (args.mode!=MenuChoice::Mode::Campaign || !args.resumeMission)) throw;
                logWarn("mission_resume_failed reason=%s",e.what());
                menu->reportMissionError("Saved mission could not be restored.");
                args.resumeMission=choice.resumeMission=false;
                args.skirmishResume.reset(); choice.skirmishResume.reset();
                showMenu=true; atSetup=true; continue;
            }
            menu->loading(args.map,"Preparing battlefield",0.92f);
            for (auto& w : match->terrain.warnings) logWarn("asset_warning %s",w.c_str());
            for (auto& w : match->catalog.warnings) logWarn("asset_warning %s",w.c_str());
            for (const auto& diagnostic:match->catalog.projectileDiagnostics) logWarn("%s",diagnostic.c_str());
            logInfo("match_loaded seconds=%.2f models=%zu units=%zu",std::chrono::duration<float>(Clock::now()-t0).count(),match->models.size(),match->world->entities().size());
            Game::Outcome outcome;
            menu.reset();
            {
                Game game(window,platform,*match);
                outcome=game.run();
                if (outcome==Game::Outcome::Advance) advance=game.nextChapter();
            }
            args.invertPan=choice.invertPan=match->args.invertPan;
            if (outcome==Game::Outcome::Quit) break;
            menu=std::make_unique<Menu>(window,platform);
            showMenu=true; atSetup=true;
        }
        platform.leave();
    } catch (const std::exception& e) {
        __android_log_print(ANDROID_LOG_ERROR,"BRSkirmish","game_failed reason=%s",e.what());
        platform.text("showProblem",e.what());
        SDL_Event event;
        while (SDL_WaitEvent(&event) && event.type!=SDL_QUIT) {}
    }
    if (auto current=SDL_GL_GetCurrentContext()) SDL_GL_DeleteContext(current);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
