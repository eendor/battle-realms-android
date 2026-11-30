// Headless Phase 3 and Phase 4 gates against the installed Battle Realms data.
//   check_match <game-dir> scenario        scripted economy, alchemy, gear, Zen Master and combat
//   check_match <game-dir> match [seconds] AI vs AI 1v1 on Crescent Island until victory
#include "ai.hpp"
#include <chrono>
#include <limits>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

using namespace br;
using namespace br::sim;

namespace {
std::filesystem::path root;
File open(const std::string& name) { return File(std::fopen((root/name).string().c_str(),"rb"),std::fclose); }
std::string text(const std::filesystem::path& p) { std::ifstream f(p,std::ios::binary); std::stringstream s; s<<f.rdbuf(); return s.str(); }

struct Fixture {
    Rules rules{open("Battle Realms.xlsx")};
    Map map;
    Catalog catalog;
    std::map<std::string,Model> models;
    Fixture(const std::string& level,const std::set<int>& clans) {
        Archive maps(open("Levels/Levels_Multi.H2O"));
        map=parseMap(maps.read(level));
        auto tts=open("Terrain/"+map.tileset+".tts");
        require(bool(tts),"Missing tileset "+map.tileset);
        Bytes bytes;
        std::fseek(tts.get(),0,SEEK_END); bytes.resize(size_t(std::ftell(tts.get()))); std::fseek(tts.get(),0,SEEK_SET);
        require(std::fread(bytes.data(),1,bytes.size(),tts.get())==bytes.size(),"Short tileset read");
        map.applyTileset(bytes);
        catalog=Catalog::build(rules);
        Archive archive(open("Models/Models.H2O"));
        ModelLibrary library(archive);
        catalog.measure(library,clans,models);
    }
};

int typeNamed(const Catalog& c,const std::string& symbol) {
    for (auto& [id,b] : c.buildings) if (b.symbol==symbol) return id;
    throw std::runtime_error("No building "+symbol);
}
int unitNamed(const Rules& r,const std::string& symbol) {
    for (auto& [id,s] : r.unitSymbols) if (s==symbol) return id;
    throw std::runtime_error("No unit "+symbol);
}
void run(World& w,float seconds,const std::function<bool()>& until={}) {
    int ticks=int(seconds*TickHz);
    for (int i=0;i<ticks;++i) { w.step(); w.events.clear(); if (until && until()) return; }
}
std::vector<int> owned(World& w,int player,int type) {
    std::vector<int> ids;
    for (auto& e : w.entities()) if (e.alive && !e.hidden && e.owner==player && e.kind==Kind::Unit && (type<0 || e.type==type)) ids.push_back(e.id);
    return ids;
}

// Regression: a melee Swordsman ordered onto an enemy building walks in, swings, and destroys it.
int melee() {
    Fixture f("[ZE] Crescent Island.bre",{0,3});
    MatchSetup setup; setup.players={{3,false},{0,false}}; setup.town=2; setup.army=2; setup.seed=11;
    World w(f.catalog,f.map,setup);
    int sword=unitNamed(f.rules,"UNIT_S_SWORDSMAN");
    const auto& kind=f.catalog.unit(sword);
    require(kind.melee.valid() && kind.melee.maxRange<=.75f,"Swordsman should be a short-reach melee unit");
    int hut=typeNamed(f.catalog,"BUILDING_D_PEASANTHUT");
    // An enemy hut a short walk from the Swordsman, away from both villages.
    Vec2 site=w.grid().nearestOpen({w.players()[0].start.x*.5f+w.players()[1].start.x*.5f,
                                    w.players()[0].start.y*.5f+w.players()[1].start.y*.5f},12);
    int target=w.placeBuilding(1,hut,site,true);
    require(target>=0,"Could not place the enemy hut");
    Vec2 from=w.grid().nearestOpen({site.x+9,site.y+3},12);
    int id=w.spawnUnit(0,sword,from);
    float hp0=w.get(target)->hp;
    Command c{Command::Attack,0,{id},site,target};
    w.issue(c);
    int swings=0;
    while (w.get(target) && w.seconds()<600) {
        w.step();
        for (auto& ev : w.events) {
            if (ev.type==Event::Attack && ev.entity==id) ++swings;
        }
        w.events.clear();
        auto* s=w.get(id);
        require(s!=nullptr,"Swordsman died before finishing the hut");
        if (w.seconds()>40 && swings==0) {
            const auto* b=w.get(target);
            throw std::runtime_error("Swordsman never swung: order "+std::to_string(int(s->order))+" at "+
                std::to_string(s->pos.x)+","+std::to_string(s->pos.y)+" hut hp "+std::to_string(b ? b->hp : 0));
        }
    }
    require(!w.get(target),"Enemy hut not destroyed within ten minutes");
    std::cout<<"Swordsman destroyed an enemy Peasant Hut ("<<hp0<<" hp) in "<<w.seconds()<<" s: "<<swings
             <<" swings\n";
    return 0;
}

int scenario() {
    Fixture f("[ZE] Crescent Island.bre",{0,3});
    for (auto& w : f.catalog.warnings) std::cerr<<"warning "<<w<<'\n';
    const auto& peasantKind=f.catalog.unit(f.rules.peasants.at(0));
    require(peasantKind.walk>2 && peasantKind.walk<2.6f && peasantKind.run>5,"Root-motion locomotion speed not recovered");
    std::cout<<"Dragon Peasant walk "<<peasantKind.walk<<" run "<<peasantKind.run<<" u/s\n";
    MatchSetup setup; setup.players={{0,false},{3,false}}; setup.town=2; setup.army=2;
    World w(f.catalog,f.map,setup);
    std::cout<<"navigation blocked fraction "<<w.grid().blockedFraction()<<'\n';
    auto& me=w.players()[0];
    require(w.grid().component(me.start)==w.grid().component(w.players()[1].start),"Starts are not connected by land");
    int peasant=f.rules.peasants.at(0);
    float startRice=me.rice, startWater=me.water;
    // 1. Peasants spawn from the hut on the workbook schedule.
    size_t before=owned(w,0,peasant).size();
    run(w,30);
    size_t after=owned(w,0,peasant).size();
    require(after>before,"No peasant spawned at the hut");
    std::cout<<"peasants "<<before<<" -> "<<after<<" after 30 s\n";
    // 2. Harvest rice and water.
    auto ps=owned(w,0,peasant);
    std::vector<int> riceCrew(ps.begin(),ps.begin()+std::min<size_t>(ps.size(),2)), waterCrew(ps.begin()+riceCrew.size(),ps.end());
    Command c{Command::Gather,0,riceCrew}; c.value=int(Resource::Rice); w.issue(c);
    c.units=waterCrew; c.value=int(Resource::Water); w.issue(c);
    run(w,70);
    std::cout<<"rice "<<startRice<<" -> "<<me.rice<<", water "<<startWater<<" -> "<<me.water<<'\n';
    require(me.rice>startRice && me.water>startWater,"Harvest did not deposit rice and water");
    // 3. Build a Dojo with two peasants.
    int dojo=typeNamed(f.catalog,"BUILDING_D_DOJO"), range=typeNamed(f.catalog,"BUILDING_D_TARGETRANGE");
    auto place=[&](int type) {
        for (int ring=2;ring<20;++ring) for (int a=0;a<16;++a) {
            Vec2 at{me.start.x+std::cos(a*.3927f)*ring*2.5f,me.start.y+std::sin(a*.3927f)*ring*2.5f};
            if (w.canPlace(0,type,at)) return at;
        }
        throw std::runtime_error("No site");
    };
    run(w,120,[&]{ return w.canAfford(0,f.catalog.building(dojo).rice,f.catalog.building(dojo).water); });
    require(w.canAfford(0,f.catalog.building(dojo).rice,f.catalog.building(dojo).water),"Could not afford a Dojo from harvest");
    auto builders=std::vector<int>(riceCrew.begin(),riceCrew.end());
    w.issue({Command::Build,0,builders,place(dojo),-1,dojo});
    require(w.count(0,dojo,false)==1,"Dojo placement rejected");
    run(w,90,[&]{ return w.hasComplete(0,dojo); });
    require(w.hasComplete(0,dojo),"Dojo construction did not finish");
    std::cout<<"Dojo complete at "<<w.seconds()<<" s\n";
    w.issue({Command::Gather,0,builders,{},-1,int(Resource::Rice)});
    // 4. Tier 1: peasant -> Spearman at the Dojo (Call Peasant pulls the nearest one).
    int spearman=unitNamed(f.rules,"UNIT_D_SPEARMAN"), warrior=unitNamed(f.rules,"UNIT_D_DRAGONWARRIOR");
    int dojoId=-1;
    for (auto& e : w.entities()) if (e.alive && e.type==dojo && e.kind==Kind::Building) dojoId=e.id;
    run(w,120,[&]{ return w.canAfford(0,f.catalog.unit(spearman).rice*2,f.catalog.unit(spearman).water*2); });
    w.issue({Command::CallPeasant,0,{},{},dojoId});
    w.issue({Command::CallPeasant,0,{},{},dojoId});
    run(w,90,[&]{ return owned(w,0,spearman).size()>=2; });
    require(owned(w,0,spearman).size()>=2,"Dojo did not train two Spearmen");
    std::cout<<"tier 1 Spearmen trained at "<<w.seconds()<<" s\n";
    // 5. Tier 2: Spearman -> Dragon Warrior at the Target Range.
    run(w,200,[&]{ return w.canAfford(0,f.catalog.building(range).rice,f.catalog.building(range).water); });
    auto crew=owned(w,0,peasant);
    crew.resize(std::min<size_t>(crew.size(),3));
    w.issue({Command::Build,0,crew,place(range),-1,range});
    run(w,90,[&]{ return w.hasComplete(0,range); });
    require(w.hasComplete(0,range),"Target Range did not finish");
    w.issue({Command::Gather,0,crew,{},-1,int(Resource::Rice)});
    int rangeId=-1;
    for (auto& e : w.entities()) if (e.alive && e.type==range && e.kind==Kind::Building) rangeId=e.id;
    run(w,120,[&]{ return w.canAfford(0,f.catalog.unit(warrior).rice,f.catalog.unit(warrior).water); });
    w.issue({Command::Enter,0,owned(w,0,spearman),{},rangeId});
    run(w,120,[&]{ return !owned(w,0,warrior).empty(); });
    require(!owned(w,0,warrior).empty(),"No Dragon Warrior from the Target Range");
    std::cout<<"tier 2 Dragon Warrior trained at "<<w.seconds()<<" s\n";
    // 6. Stamina: running drains, walking restores.
    auto army=owned(w,0,warrior);
    auto spear=owned(w,0,spearman);
    army.insert(army.end(),spear.begin(),spear.end());
    auto* lead=w.get(army.front());
    float full=lead->stamina;
    w.issue({Command::SetRun,0,army,{},-1,-1,false,true});
    w.issue({Command::Move,0,army,{me.start.x+18,me.start.y}});
    run(w,4);
    float tired=w.get(army.front())->stamina;
    require(tired<full,"Running did not drain stamina");
    w.issue({Command::SetRun,0,army,{},-1,-1,false,false});
    run(w,6);
    require(w.get(army.front())->stamina>tired,"Stamina did not recover while walking");
    std::cout<<"stamina "<<full<<" -> "<<tired<<" running -> "<<w.get(army.front())->stamina<<" walking\n";
    // 7. High-ground: the weapon's own height threshold selects Up/Down multipliers.
    {
        Entity a=*w.get(army.front()), t=a;
        const auto& weapon=f.catalog.unit(a.type).melee;
        t.z=a.z-weapon.heightDiff-.5f;
        float high=w.multiplier(a,t,weapon);
        t.z=a.z; float level=w.multiplier(a,t,weapon);
        t.z=a.z+weapon.heightDiff+.5f; float low=w.multiplier(a,t,weapon);
        require(high>level && low<level,"High-ground multipliers not applied");
        std::cout<<"high ground x"<<high/level<<", uphill x"<<low/level<<'\n';
    }
    // 8. Battle Gear: Fire Arrows bought at the Fireworks Factory change the Archer's weapon.
    int factory=typeNamed(f.catalog,"BUILDING_D_FIREWORKSFACTORY"), archer=unitNamed(f.rules,"UNIT_D_ARCHER");
    int fireArrows=-1;
    for (auto& [id,g] : f.catalog.gear) if (g.building==factory && std::count(f.catalog.unit(archer).gear.begin(),f.catalog.unit(archer).gear.end(),id)) fireArrows=id;
    require(fireArrows>=0,"No Fireworks Factory gear for the Archer");
    int factoryId=w.placeBuilding(0,factory,place(factory),true);
    me.rice=std::max(me.rice,200.f); me.water=std::max(me.water,200.f);
    w.issue({Command::BuyGear,0,{},{},factoryId,fireArrows});
    run(w,f.catalog.gear.at(fireArrows).seconds+1);
    require(me.gear.contains(fireArrows),"Battle Gear purchase did not complete");
    int bowman=w.spawnUnit(0,archer,{me.start.x+12,me.start.y+3});
    w.issue({Command::ToggleAbility,0,{bowman}});
    require(w.get(bowman)->abilityOn,"Fire Arrows did not toggle on");
    // 9. Zen Master: Yin/Yang points summon a hero from the Keep.
    int keep=f.rules.keeps.at(0);
    int keepId=w.placeBuilding(0,keep,place(keep),true);
    int hero=-1;
    for (auto& s : f.catalog.building(keep).slots) if (s.input<0) { hero=s.output; break; }
    me.points=std::max(me.points,f.catalog.unit(hero).yinyang);
    me.rice=std::max(me.rice,float(f.catalog.unit(hero).rice)); me.water=std::max(me.water,float(f.catalog.unit(hero).water));
    w.issue({Command::Summon,0,{},{},keepId,hero});
    run(w,60,[&]{ return !owned(w,0,hero).empty(); });
    require(!owned(w,0,hero).empty(),"Zen Master was not summoned");
    std::cout<<"Zen Master "<<f.catalog.unit(hero).name<<" summoned at "<<w.seconds()<<" s\n";
    // 10. Engage the enemy until victory: their buildings are removed, leaving their peasants.
    for (auto& e : w.entities()) if (e.alive && e.owner==1 && e.kind==Kind::Building) w.destroy(e.id);
    army.push_back(bowman); army.push_back(owned(w,0,hero).front());
    float scoreBefore=me.score+me.points*1000.f;
    w.issue({Command::AttackMove,0,army,w.players()[1].start});
    bool fireShot=false;
    for (int i=0;i<TickHz*300 && !w.over();++i) {
        w.step();
        for (auto& ev : w.events) if (ev.type==Event::Attack && ev.entity==bowman && ev.value==f.catalog.abilities.at(w.get(bowman) ? w.get(bowman)->ability : 0).setWeapon) fireShot=true;
        w.events.clear();
        if (i%(TickHz*10)==0) {
            for (auto& e : w.entities()) if (e.alive && !e.hidden && e.owner==1) { w.issue({Command::AttackMove,0,army,e.pos}); break; }
        }
        if (std::getenv("BR_TRACE") && i%TickHz==0) if (auto* u=w.get(army.front()))
            std::cerr<<"t "<<w.seconds()<<" order "<<int(u->order)<<" target "<<u->target<<" pos "<<u->pos.x<<","<<u->pos.y<<" path "<<u->path.size()
                     <<" step "<<u->step<<" stuck "<<u->stuck<<" anim "<<int(u->anim)<<" stamina "<<u->stamina<<"\n";
    }
    if (!w.over()) for (auto& e : w.entities()) if (e.alive && e.owner==1)
        std::cerr<<"survivor "<<f.catalog.unit(e.type).name<<" order "<<int(e.order)<<" hidden "<<e.hidden<<" pos "<<e.pos.x<<","<<e.pos.y
                 <<" ground "<<int(w.ground(e.pos))<<" seen "<<w.sees(0,e)<<"\n";
    if (!w.over()) for (int id : army) if (auto* u=w.get(id))
        std::cerr<<"army "<<f.catalog.unit(u->type).name<<" order "<<int(u->order)<<" pos "<<u->pos.x<<","<<u->pos.y<<" goal "<<u->goal.x<<","<<u->goal.y
                 <<" path "<<u->path.size()<<" stuck "<<u->stuck<<" component "<<w.grid().component(u->pos)<<"/"<<w.grid().component(u->goal)
                 <<" replan "<<w.grid().path(u->pos,u->goal).size()<<" ends "<<w.grid().path(u->pos,u->goal).back().x<<","<<w.grid().path(u->pos,u->goal).back().y
                 <<" open "<<w.grid().open(u->pos)<<" clear "<<w.grid().clear(u->pos,w.grid().path(u->pos,u->goal).front())
                 <<" first "<<w.grid().path(u->pos,u->goal).front().x<<","<<w.grid().path(u->pos,u->goal).front().y<<"\n";
    require(w.over() && w.winner()==0,"Scenario combat did not end in victory");
    require(me.score+me.points*1000.f>scoreBefore,"Combat earned no Yin/Yang score");
    std::cout<<"victory at "<<w.seconds()<<" s, kills "<<me.kills<<", Yin/Yang points "<<me.points<<" score "<<me.score
             <<(fireShot ? ", Fire Arrows fired" : ", Fire Arrows toggled")<<'\n';
    return 0;
}

int match(float limit,const std::string& level,int a,int b,uint32_t seed) {
    Fixture f(level,{a,b});
    MatchSetup setup; setup.players={{a,true},{b,true}}; setup.town=1; setup.army=2; setup.seed=seed;
    World w(f.catalog,f.map,setup);
    std::vector<Brain> brains{{0,parseProfile(text(root/"AIProfiles/Kenji.ini"))},{1,parseProfile(text(root/"AIProfiles/Shinja.ini"))}};
    auto t0=std::chrono::steady_clock::now();
    size_t peakEntities=0, peakShots=0, peakAlive=0;
    uint64_t lastChange=0; float lastHp=0;
    std::array<int,2> trained{}, built{}, summoned{}, gearBought{};
    while (!w.over() && w.seconds()<limit) {
        for (auto& b : brains) b.update(w);
        w.step();
        for (auto& ev : w.events) {
            if (ev.player<0 || ev.player>1) continue;
            if (ev.type==Event::Trained) ++trained[ev.player];
            if (ev.type==Event::Built) ++built[ev.player];
            if (ev.type==Event::Summon) ++summoned[ev.player];
            if (ev.type==Event::Gear && w.get(ev.entity) && w.get(ev.entity)->kind==Kind::Building) ++gearBought[ev.player];
        }
        w.events.clear();
        size_t alive=0; float hp=0;
        for (auto& e : w.entities()) if (e.alive) { ++alive; hp+=e.hp; }
        peakEntities=std::max(peakEntities,w.entities().size()); peakShots=std::max(peakShots,w.projectiles().size());
        peakAlive=std::max(peakAlive,alive);
        if (std::abs(hp-lastHp)>.5f) { lastHp=hp; lastChange=w.tick(); }
        if (w.tick()-lastChange>=uint64_t(TickHz*600)) {
            const char* orders[]={"idle","move","amove","attack","gather","deliver","build","repair","enter","extinguish"};
            for (auto& p : w.players()) {
                std::map<std::string,int> tally;
                for (auto& e : w.entities()) if (e.alive && e.owner==p.id) {
                    if (e.kind==Kind::Unit) tally[f.catalog.unit(e.type).name+(e.hidden?" (inside)":"")+" "+orders[int(e.order)]]++;
                    else tally[f.catalog.building(e.type).name+(e.complete?"":" (site)")+" q"+std::to_string(e.queue.size())+(e.training>=0?" training":"")]++;
                }
                std::cerr<<p.name<<" rice "<<p.rice<<" water "<<p.water<<" alive "<<p.alive<<"\n";
                for (auto& [k,v] : tally) std::cerr<<"   "<<v<<" x "<<k<<"\n";
                for (auto& e : w.entities()) if (e.alive && e.owner==p.id && e.kind==Kind::Unit && (e.order==Order::Gather || e.order==Order::Deliver))
                    std::cerr<<"     #"<<e.id<<" job "<<int(e.job)<<" carry "<<e.carryRice<<"/"<<e.carryWater<<" node "<<e.node
                             <<" pos "<<e.pos.x<<","<<e.pos.y<<" goal "<<e.goal.x<<","<<e.goal.y<<" path "<<e.path.size()<<" stuck "<<e.stuck<<"\n";
                int free=0; for (auto& r : w.rice()) if (r.user<0 && !(r.unreachable>>p.id&1)) ++free;
                std::cerr<<"   free rice nodes "<<free<<" of "<<w.rice().size()<<"\n";
            }
            throw std::runtime_error("Softlock: no health change for ten minutes");
        }
        if (w.tick()%(TickHz*120)==0) {
            std::cout<<int(w.seconds()/60)<<" min:";
            for (auto& p : w.players()) std::cout<<"  "<<p.name<<" pop "<<w.population(p.id)<<" rice "<<int(p.rice)<<" water "<<int(p.water)
                <<" yy "<<p.points<<" kills "<<p.kills;
            std::cout<<"  waves "<<brains[0].waves()<<"/"<<brains[1].waves()<<'\n';
        }
    }
    float wall=std::chrono::duration<float>(std::chrono::steady_clock::now()-t0).count();
    std::cout<<"match "<<(w.over() ? "ended" : "timed out")<<" at "<<w.seconds()/60<<" min in "<<wall<<" s wall; winner "
             <<(w.winner()>=0 ? w.players()[w.winner()].name : "none")<<"; peak entities "<<peakEntities<<" alive "<<peakAlive
             <<" projectiles "<<peakShots<<'\n';
    for (int i=0;i<2;++i) std::cout<<w.players()[i].name<<": built "<<built[i]<<", trained "<<trained[i]<<", Zen Masters "<<summoned[i]
        <<", gear "<<gearBought[i]<<", kills "<<w.players()[i].kills<<'\n';
    require(w.over() && w.winner()>=0,"1v1 match did not finish with a winner");
    require(peakEntities<4096 && peakShots<2000,"Unbounded entity or projectile growth");
    require(trained[0]+trained[1]>0 && built[0]+built[1]>0,"AI never built or trained");
    return 0;
}
}

// Regression for the Android `game_failed reason=vector` crash seen just after the first
// Yin/Yang points. 1) Invalid coordinates (NaN, infinite, negative, past the edge) must never
// reach a cell lookup. 2) AI-vs-AI matches that also consume the world RNG on deaths, as the
// app's death-voice roll does, run through the first Yin/Yang award to victory on many seeds.
int crash(int seeds) {
    Fixture f("[ZE] Crescent Island.bre",{0,2,3,5});
    MatchSetup setup; setup.players={{0,true},{3,true}}; setup.seed=1;
    {
        World w(f.catalog,f.map,setup);
        const float bad[]={std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity(),
                           -std::numeric_limits<float>::infinity(),-3.f,-1e9f,1e9f,(f.map.width+4)*Map::tileSize};
        for (float x : bad) for (float y : bad) {
            Vec2 p{x,y};
            (void)f.map.floor(x,y); (void)w.ground(p); (void)w.visible(0,p); (void)w.explored(0,p);
            (void)w.grid().open(p); (void)w.grid().component(p); (void)w.grid().nearestOpen(p,3);
        }
        // A unit pushed off the map or given a NaN position is repaired on the next tick.
        int id=-1;
        for (auto& e : w.entities()) if (e.kind==Kind::Unit && e.alive) { id=e.id; break; }
        require(id>=0,"No unit to perturb");
        w.entities()[id].pos={std::numeric_limits<float>::quiet_NaN(),-5.f};
        w.step();
        auto& e=w.entities()[id];
        require(std::isfinite(e.pos.x) && std::isfinite(e.pos.y) && e.pos.x>=0 && e.pos.y>=0 && w.repairs()==1,"NaN unit position not repaired");
        w.entities()[id].pos={-2.f,(f.map.height+3)*Map::tileSize};
        w.step();
        require(e.pos.x>=0 && e.pos.y<=(f.map.height-1)*Map::tileSize,"Off-map unit not clamped");
        std::cout<<"invalid coordinates: lookups safe, unit positions repaired\n";
    }
    const std::pair<int,int> pairings[]={{0,3},{3,0},{5,2},{2,5},{0,5},{3,2}};
    auto kenji=parseProfile(text(root/"AIProfiles/Kenji.ini")), shinja=parseProfile(text(root/"AIProfiles/Shinja.ini"));
    int finished=0;
    for (int s=0;s<seeds;++s) {
        auto [a,b]=pairings[s%6];
        MatchSetup m; m.players={{a,true},{b,true}}; m.town=1; m.army=2; m.seed=uint32_t(1000+s*7919);
        World w(f.catalog,f.map,m);
        std::vector<Brain> brains{{0,kenji},{1,shinja}};
        float firstPoints=-1;
        uint32_t rolls=0;
        try {
            while (!w.over() && w.seconds()<2400) {
                for (auto& br : brains) br.update(w);
                w.step();
                for (auto& ev : w.events)
                    if (ev.type==Event::Died && ev.entity>=0 && size_t(ev.entity)<w.entities().size() && w.visible(0,ev.pos)) { w.random(); ++rolls; }
                w.events.clear();
                if (firstPoints<0 && (w.players()[0].points>0 || w.players()[1].points>0)) firstPoints=w.seconds();
            }
        } catch (const std::exception& e) {
            throw std::runtime_error("seed "+std::to_string(m.seed)+" clans "+std::to_string(a)+","+std::to_string(b)+" at "+
                                     std::to_string(int(w.seconds()))+" s: "+e.what());
        }
        require(firstPoints>=0,"No Yin/Yang points awarded on seed "+std::to_string(m.seed));
        if (w.over()) ++finished;
        std::cout<<"seed "<<m.seed<<" clans "<<a<<"v"<<b<<": first yin/yang "<<int(firstPoints)<<" s, "<<(w.over() ? "winner "+std::to_string(w.winner()) : std::string("time limit"))
                 <<" at "<<int(w.seconds()/60)<<" min, rng rolls "<<rolls<<", repairs "<<w.repairs()<<'\n';
    }
    require(finished*2>=seeds,"Most stress matches did not finish");
    std::cout<<"crash regression passed: "<<seeds<<" seeds, "<<finished<<" to victory\n";
    return 0;
}

// Longer multiplayer stress: two identical simulations execute each AI and
// malformed command sequence. Compare peers every second, not just at victory.
int stress(int seconds) {
    const int clans[]={0,2,3,5};
    auto profile=parseProfile(text(root/"AIProfiles/Kenji.ini"));
    for (auto [map,players]:std::vector<std::pair<std::string,int>>{
        {"Old Gods Land (4).bre",4},{"After the Eruption (8).bre",8}}) {
        Fixture f(map,{0,2,3,5});
        MatchSetup setup; setup.seed=72317+players; setup.army=2; setup.town=1;
        require(f.map.maxPlayers>=uint32_t(players),"Stress map insufficient player slots");
        for (int i=0;i<players;++i) setup.slots.push_back({clans[i%4],true,i%2,i,"Stress "+std::to_string(i)});
        World a(f.catalog,f.map,setup), b(f.catalog,f.map,setup);
        std::vector<Brain> first,second;
        for (int i=0;i<players;++i) {
            first.emplace_back(i,profile,Difficulty(i%3)); second.emplace_back(i,profile,Difficulty(i%3));
        }
        size_t peak=0,shots=0; int commands=0,built=0,trained=0;
        for (int t=0;t<seconds*TickHz && !a.over();++t) {
            if (t%(TickHz*5)==0) {
                const float bad=std::numeric_limits<float>::quiet_NaN();
                for (World* w:{&a,&b}) {
                    const auto h=w->stateHash();
                    w->issue({Command::Build,0,{-1,999999},{bad,0},-1,999999});
                    w->issue({Command::Move,-1,{0},{10,10}});
                    w->issue({Command::Attack,players+10,{0},{},-2});
                    require(w->stateHash()==h,"Invalid commands changed simulation state");
                }
                commands+=3;
            }
            for (auto& brain:first) brain.update(a);
            for (auto& brain:second) brain.update(b);
            a.step(); b.step();
            for (const auto& ev:a.events) { built+=ev.type==Event::Built; trained+=ev.type==Event::Trained; }
            a.events.clear(); b.events.clear();
            peak=std::max(peak,a.entities().size()); shots=std::max(shots,a.projectiles().size());
            if (t%TickHz==0) {
                require(a.stateHash()==b.stateHash() && a.over()==b.over(),"Multiplayer peer desync at tick "+std::to_string(t));
                require(a.repairs()==0,"Spontaneous coordinate repair in multiplayer stress");
                for (const auto& e:a.entities()) if (e.alive) {
                    require(e.owner>=-1 && e.owner<players && e.id>=0 && size_t(e.id)<a.entities().size(),"Invalid live entity reference");
                    require(std::isfinite(e.pos.x) && std::isfinite(e.pos.y) && std::isfinite(e.z) &&
                            std::isfinite(e.hp) && e.hp>0,"Nonfinite/dead live entity");
                }
            }
            if (t%(TickHz*120)==0) std::cout<<"stress "<<players<<"P seconds="<<a.seconds()<<" entities="<<peak<<std::endl;
        }
        require(a.stateHash()==b.stateHash() && a.repairs()==0,"Final multiplayer peer mismatch");
        require(built>0 && trained>0,"Multiplayer stress never exercised construction/training");
        std::cout<<"stress_pass map="<<map<<" players="<<players<<" seconds="<<a.seconds()<<" built="<<built
                 <<" trained="<<trained<<" peak_entities="<<peak<<" peak_shots="<<shots<<" invalid_commands="<<commands
                 <<" winner="<<a.winner()<<" hash="<<a.stateHash()<<std::endl;
    }
    return 0;
}

int main(int argc,char** argv) {
    try {
        if (argc<3) return 2;
        root=argv[1];
        std::string mode=argv[2];
        if (mode=="scenario") return scenario();
        if (mode=="crash") return crash(argc>3 ? std::stoi(argv[3]) : 12);
        if (mode=="stress") return stress(argc>3 ? std::stoi(argv[3]) : 1200);
        if (mode=="melee") return melee();
        if (mode=="match") return match(argc>3 ? std::stof(argv[3]) : 7200.f,argc>4 ? argv[4] : "[ZE] Crescent Island.bre",
                                        argc>5 ? std::stoi(argv[5]) : 0,argc>6 ? std::stoi(argv[6]) : 3,argc>7 ? uint32_t(std::stoul(argv[7])) : 7);
        return 2;
    } catch (const std::exception& e) { std::cerr<<"FAILED: "<<e.what()<<'\n'; return 1; }
}
