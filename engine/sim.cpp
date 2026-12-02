#include "sim.hpp"
#include <numbers>

namespace br::sim {
namespace {
float len(Vec2 v) { return std::sqrt(v.x*v.x+v.y*v.y); }
// NaN-safe tile index: non-finite coordinates fall outside every grid (-1).
int tileOf(float v) { return std::isfinite(v) ? int(std::floor(std::clamp(v/Map::tileSize,-1.f,1e6f))) : -1; }
Vec2 sub(Vec2 a,Vec2 b) { return {a.x-b.x,a.y-b.y}; }
Vec2 add(Vec2 a,Vec2 b) { return {a.x+b.x,a.y+b.y}; }
Vec2 mul(Vec2 a,float s) { return {a.x*s,a.y*s}; }
float dist(Vec2 a,Vec2 b) { return len(sub(a,b)); }
// Provisional rules (docs/SIMULATION.md): one rice or water unit per work swing,
// one-second fallback swing, and stamina exhaustion recovering at 25 percent.
constexpr int milliPerSwing=1000;
constexpr float fallbackSwing=1.f;
constexpr float exhaustedUntil=.25f;
constexpr float regenDelay=5.f;
constexpr float fogEvery=4;
constexpr int clanRow(int clan) { return clan==0 ? 0 : clan==2 ? 1 : clan==3 ? 2 : clan==5 ? 3 : 0; }
bool harmful(const StatusEffect& x) {
    return x.dotDps>0 || x.stunned || x.disarmed || x.moveMult<1 || x.attackMult<1 ||
        x.damageMult<1 || x.losMult<1 ||
        std::any_of(x.armorDelta.begin(),x.armorDelta.end(),[](float v){return v>0;});
}
}

std::vector<Vec2> startPositions(const Map& map,size_t players) {
    auto starts=map.starts;
    std::sort(starts.begin(),starts.end(),[](auto& a,auto& b){ return a.slot<b.slot; });
    std::vector<Vec2> out;
    for (auto& s : starts) out.push_back({s.p.x,s.p.y});
    float w=(map.width-1)*Map::tileSize, h=(map.height-1)*Map::tileSize;
    const Vec2 corners[]={{w*.2f,h*.2f},{w*.8f,h*.8f},{w*.8f,h*.2f},{w*.2f,h*.8f},
                          {w*.5f,h*.18f},{w*.5f,h*.82f},{w*.18f,h*.5f},{w*.82f,h*.5f}};
    for (size_t i=out.size();i<players;++i) out.push_back(corners[i%8]);
    // With two players use the most distant authored pair.
    if (players==2 && out.size()>2) {
        float best=-1; std::pair<size_t,size_t> pick{0,1};
        for (size_t i=0;i<out.size();++i) for (size_t j=i+1;j<out.size();++j)
            if (float d=dist(out[i],out[j]); d>best) { best=d; pick={i,j}; }
        out={out[pick.first],out[pick.second]};
    }
    out.resize(players);
    return out;
}

World::World(const Catalog& catalog,const Map& map,const MatchSetup& setup)
    : cat_(catalog), map_(map), rng_(setup.seed ? setup.seed : 1), fogEnabled_(setup.fogOfWar), scripted_(setup.scripted) {
    grid_.build(map);
    ents_.reserve(4096);
    fogW_=map.width-1; fogH_=map.height-1;
    ground_.resize(size_t(fogW_)*fogH_);
    for (int y=0;y<fogH_;++y) for (int x=0;x<fogW_;++x) {
        const auto& t=map.at(x,y);
        int c=map.composition[t.material];
        auto plane=map.water.find(t.water);
        Ground g=c>=0 && c<int(Ground::Water) ? Ground(c) : Ground::Grass;
        if (plane!=map.water.end() && plane->second>map.floor((x+.5f)*Map::tileSize,(y+.5f)*Map::tileSize)) g=Ground::Water;
        ground_[size_t(y)*fogW_+x]=g;
    }
    std::vector<PlayerSlot> slots=setup.slots;
    if (slots.empty()) {
        for (auto [clan,ai] : setup.players) slots.push_back({clan,ai,-1,-1,{}});
    }
    static constexpr int defaultColors[8]={0,4,2,6,3,1,5,7};
    auto starts=startPositions(map,slots.size());
    const auto& rules=*cat_.rules;
    for (size_t i=0;i<slots.size();++i) {
        const auto& sl=slots[i];
        Player p; p.id=int(i); p.clan=sl.clan; p.ai=sl.ai;
        p.team=sl.team>=0 ? sl.team : int(i);
        p.colorIndex=sl.color>=0 ? sl.color : defaultColors[i%8];
        const auto& clan=rules.clans.at(p.clan);
        std::string clanTitle=p.clan==0?"Dragon":p.clan==2?"Lotus":p.clan==3?"Serpent":"Wolf";
        p.name=sl.name.empty() ? (slots.size()>2 ? clanTitle+" "+std::to_string(i+1) : clanTitle) : sl.name;
        p.rice=float(clan.integer("InitialRiceDefault")); p.water=float(clan.integer("InitialWaterDefault"));
        p.start=grid_.nearestOpen(starts[i],20);
        players_.push_back(p);
        if (cap_<=0) cap_=setup.cap>0 ? setup.cap : clan.integer("NormalUnitCap");
    }
    fog_.assign(players_.size(),std::vector<uint8_t>(size_t(fogW_)*fogH_,fogEnabled_ ? 0 : 2));
    for (const auto& r : map.rice) {
        RiceNode node; node.pos={r.position.x,r.position.y}; node.capacity=node.stock=cat_.cropCapacity;
        rice_.push_back(node);
    }
    for (auto& p : players_) {
        if (scripted_) {
            p.spawnLeft=std::max(1000,rules.spawnMilliseconds(p.clan,0,cap(p.id),0));
            continue;
        }
        int row=clanRow(p.clan)*3+std::clamp(setup.town,0,2);
        const auto& town=rules.startingTowns.at(row);
        // Lay the town out on a spiral around the authored start.
        int placed=0;
        for (int k=1;k<=5;++k) {
            int type=town.integer("Building"+std::to_string(k));
            if (type<0) continue;
            bool done=false;
            for (int ring=0;ring<14 && !done;++ring) for (int a=0;a<12 && !done;++a) {
                float angle=float(a+placed*5)*std::numbers::pi_v<float>/6;
                Vec2 at=add(p.start,{std::cos(angle)*(7.f+ring*2.5f),std::sin(angle)*(7.f+ring*2.5f)});
                if (canPlace(p.id,type,at)) { placeBuilding(p.id,type,at,true); done=true; }
            }
            if (!done) events.push_back({Event::Defeat,p.id,-1,p.start,type});
            ++placed;
        }
        const auto& army=rules.startingArmies.at(clanRow(p.clan)*3+std::clamp(setup.army,0,2));
        for (int k=1;k<=8;++k) {
            int type=army.integer("Unit"+std::to_string(k));
            if (type>=0) spawnUnit(p.id,type,add(p.start,{float(k%4)*1.3f-2,float(k/4)*1.3f-1}));
        }
        p.spawnLeft=std::max(1000,rules.spawnMilliseconds(p.clan,population(p.id),cap(p.id),count(p.id,-2,true)));
    }
    // Spawn wild horses from map creature spawn points (CREATURE_HORSE).
    if (setup.spawnWildlife && cat_.horseWildType>=0 && cat_.units.contains(cat_.horseWildType)) {
        int spawnedHorses=0;
        for (const auto& sp : map.spawns) {
            if (sp.kind>=map.objectNames.size()) continue;
            if (map.objectNames[sp.kind]!="CREATURE_HORSE") continue;
            uint32_t want=std::min<uint32_t>(std::max<uint32_t>(1,sp.maxCount),3);
            for (uint32_t j=0;j<want && spawnedHorses<24;++j) {
                float ang=float(j)*2.1f;
                Vec2 at{sp.position.x+std::cos(ang)*2.5f,sp.position.y+std::sin(ang)*2.5f};
                spawnUnit(-1,cat_.horseWildType,at);
                ++spawnedHorses;
            }
        }
    }
    events.clear();
    updateFog();
}

uint32_t World::random() { rng_^=rng_<<13; rng_^=rng_>>17; rng_^=rng_<<5; return rng_; }

uint64_t World::stateHash() const {
    uint64_t h=14695981039346656037ULL;
    auto mix=[&](uint64_t v){ h^=v; h*=1099511628211ULL; };
    mix(tick_); mix(rng_); mix(ents_.size());
    for (const auto& p : players_) {
        mix(uint64_t(int(p.rice))); mix(uint64_t(int(p.water)));
        mix(uint64_t(p.points)); mix(uint64_t(p.kills));
    }
    for (const auto& e : ents_) {
        if (!e.alive && e.corpseLeft<=0 && (e.kind!=Kind::Building || e.buildingStage==BuildingStage::Removed)) continue;
        mix(uint64_t(e.id)); mix(uint64_t(e.owner+2)); mix(uint64_t(e.type));
        mix(uint64_t(int(e.pos.x*10))); mix(uint64_t(int(e.pos.y*10))); mix(uint64_t(int(e.hp)));
        mix(uint64_t(e.order)); mix(uint64_t(e.job)); mix(uint64_t(e.stance)); mix(uint64_t(e.target+1));
        mix(uint64_t(int(e.orderPoint.x*10))); mix(uint64_t(int(e.orderPoint.y*10)));
        mix(uint64_t(int(e.patrolOrigin.x*10))); mix(uint64_t(int(e.patrolOrigin.y*10)));
        mix(uint64_t(int(e.guardPost.x*10))); mix(uint64_t(int(e.guardPost.y*10)));
        mix(e.patrolReturning); mix(e.guardReturning); mix(uint64_t(int(e.stagger*100)));
        if (e.rallySet) {
            mix(0x52414c4c59ULL); mix(uint64_t(int(e.rally.x*100))); mix(uint64_t(int(e.rally.y*100)));
            mix(uint64_t(e.rallyResource)); mix(e.rallyNode+1);
        }
        mix(uint64_t(e.buildingStage)); mix(uint64_t(int(e.stageLeft*100))); mix(uint64_t(int(e.fire*1000)));
        mix(uint64_t(int(e.corpseLeft*100)));
        mix(e.masterUnit+1); mix(e.raised); mix(e.companion); mix(uint64_t(int(e.summonLeft*100)));
        mix(uint64_t(int(e.companionLeft*100)));
        mix(e.mounted); mix(uint64_t(int(e.horseHp*100))); mix(e.storedHorses);
        mix(e.escortHandler+1); mix(e.escortStable+1);
        mix(uint64_t(int(e.chargeTravel*100))); mix(uint64_t(int(e.chargeLeft*100)));
        for (float hp:e.stabledHealth) mix(uint64_t(int(hp*100)));
        for (auto id:e.trampled) mix(id+1);
        mix(uint64_t(int(e.summonRiceUpkeep*100)));
        mix(uint64_t(int(e.dockLeft*100))); mix(e.dockAimed);
        mix(uint64_t(int(e.dockTarget.x*10))); mix(uint64_t(int(e.dockTarget.y*10)));
        for (int id:e.garrison) mix(id+1);
        mix(uint64_t(e.ability+1)); mix(e.abilityOn); mix(uint64_t(int(e.stamina*100)));
        for (auto [id,charges] : e.abilityCharges) { mix(id); mix(charges); }
        for (const auto& effect : e.effects) {
            mix(effect.ability+1); mix(uint64_t(int(effect.left*100))); mix(effect.sourcePlayer+1);
            mix(effect.linkTarget+1); mix(uint64_t(int(effect.shareDamage*1000)));
            mix(uint64_t(int(effect.spreadLeft*1000))); mix(uint64_t(int(effect.reactiveLeft*1000))); mix(effect.feral);
        }
    }
    for (const auto& r:rice_) { mix(r.active); mix(r.stock); mix(r.lastHarvest); mix(r.user+1); mix(uint64_t(int(r.wateredUntil*100))); }
    for (const auto& c:corpses_) { mix(c.entity+1); mix(uint64_t(int(c.left*100))); }
    if (!shots_.empty()) {
        mix(0x50524f4aULL); mix(shots_.size());
        auto real=[&](float v){mix(std::bit_cast<uint32_t>(v));};
        auto point=[&](Vec3 v){real(v.x); real(v.y); real(v.z);};
        for (const auto& s:shots_) {
            mix(s.owner+1); mix(s.source+1); mix(s.target+1); mix(s.weapon.type+1); mix(s.weapon.projectile+1);
            point(s.from); point(s.to); real(s.time); real(s.flight); real(s.sourceGroundZ);
            real(s.weapon.damage); real(s.weapon.aoe); real(s.weapon.gravity); real(s.weapon.fire);
            real(s.weapon.siege); real(s.weapon.heightDiff); real(s.weapon.up); real(s.weapon.down);
            mix(s.weapon.damageClass+1); mix(s.weapon.homing);
        }
    }
    for (const auto& z:zones_) { mix(z.owner+1); mix(z.magicType+1); mix(z.ability+1); mix(uint64_t(int(z.left*100)));
        mix(uint64_t(int(z.pos.x*100))); mix(uint64_t(int(z.pos.y*100))); mix(uint64_t(int(z.tickAccum*100))); }
    for (const auto& s:sweeps_) {
        mix(s.owner+1); mix(s.source+1); mix(s.ability+1);
        mix(uint64_t(int(s.pos.x*100))); mix(uint64_t(int(s.pos.y*100)));
        mix(uint64_t(int(s.destination.x*100))); mix(uint64_t(int(s.destination.y*100)));
        mix(uint64_t(int(s.left*100))); for (int id:s.hit) mix(id+1);
    }
    if (scripted_) {
        mix(finished_); mix(winner_+2); mix(winningTeam_+2);
        for (const auto& f:missionFog_) {
            mix(f.player); mix(uint64_t(int(f.center.x*100))); mix(uint64_t(int(f.center.y*100)));
            mix(uint64_t(int(f.radius*100))); mix(f.reveal);
        }
    }
    return h;
}

float World::techValue(int owner,int type,Tech effect,int subject) const {
    bool additive=effect==Tech::Charges || effect==Tech::CatchHorse || effect==Tech::StayMounted || effect==Tech::IgnoreSlopes;
    float result=additive ? 0.f : 1.f;
    if (owner<0 || size_t(owner)>=players_.size()) return result;
    for (int id:players_[owner].techniques) {
        const auto& tk=cat_.techniques.at(id);
        if (!tk.affects(type,cat_.unit(type).clan)) continue;
        if ((effect==Tech::TrainCost || effect==Tech::TrainTime) && tk.trainingBuilding>=0 && tk.trainingBuilding!=subject) continue;
        if (effect>=Tech::Charges && effect<=Tech::StaminaCost && (tk.abilities[0]>=0 || tk.abilities[1]>=0) &&
            std::find(tk.abilities.begin(),tk.abilities.end(),subject)==tk.abilities.end()) continue;
        for (const auto& e:tk.effects) if (e.kind==effect) {
            if (additive) result+=effect==Tech::Charges ? tk.longParam : 1;
            else result*=e.value;
        }
    }
    return result;
}

Weapon World::researchedWeapon(const Entity& u,Weapon w) const {
    if (!w.valid() || u.owner<0 || size_t(u.owner)>=players_.size()) return w;
    const auto& k=cat_.unit(u.type);
    for (int id:players_[u.owner].techniques) {
        const auto& tk=cat_.techniques.at(id);
        if (!tk.affects(u.type,k.clan) || (tk.weaponSlot==1 && k.primary!=w.type) ||
            (tk.weaponSlot==2 && k.secondary!=w.type)) continue;
        for (const auto& e:tk.effects) switch (e.kind) {
        case Tech::Damage: w.damage*=e.value; break;
        case Tech::Range: w.maxRange*=e.value; break;
        case Tech::Area: w.aoe*=e.value; break;
        case Tech::Siege: w.siege*=e.value; break;
        case Tech::FireValue: w.fire*=e.value; break;
        case Tech::Height: w.up*=e.value; w.down*=e.value; break;
        case Tech::Poison: w.poisonDamage+=e.value; w.poisonSeconds=std::max(w.poisonSeconds,float(tk.longParam)); break;
        default: break;
        }
    }
    return w;
}

float World::trainingTime(const Entity& b,const Training& slot) const {
    return float(slot.seconds/std::max(.01,slot.rate))*techValue(b.owner,slot.output,Tech::TrainTime,b.type);
}

void World::refreshResearch(Entity& u,int previousOwner,const TechniqueKind* changed,int sign) {
    const auto& k=cat_.unit(u.type);
    float hp=k.hp*techValue(u.owner,u.type,Tech::Health);
    if (hp!=u.maxHp) { u.hp*=hp/std::max(1.f,u.maxHp); u.maxHp=hp; }
    u.stamina=std::min(u.stamina,k.stamina*techValue(u.owner,u.type,Tech::Stamina));
    for (auto& [id,left]:u.abilityCharges) {
        int delta=int(techValue(u.owner,u.type,Tech::Charges,id)-techValue(previousOwner,u.type,Tech::Charges,id));
        if (changed && changed->affects(u.type,k.clan) &&
            ((changed->abilities[0]<0 && changed->abilities[1]<0) ||
             std::find(changed->abilities.begin(),changed->abilities.end(),id)!=changed->abilities.end()))
            for (const auto& effect:changed->effects) if (effect.kind==Tech::Charges) delta+=sign*changed->longParam;
        left=std::max(0,left+delta);
        if (id==u.ability) u.charges=left;
    }
}

void World::initUnitAbilities(Entity& u) {
    const auto& k=cat_.unit(u.type);
    u.gearAbilities.clear();
    u.abilityCharges.clear();
    u.ability=-1; u.abilityOn=false; u.charges=0;
    for (int g : k.gear) {
        if (!cat_.gear.contains(g)) continue;
        int ab=cat_.gear.at(g).ability;
        if (ab>=0 && cat_.abilities.contains(ab) &&
            std::find(u.gearAbilities.begin(),u.gearAbilities.end(),ab)==u.gearAbilities.end()) {
            u.gearAbilities.push_back(ab);
            u.abilityCharges[ab]=cat_.abilities.at(ab).charges+int(techValue(u.owner,u.type,Tech::Charges,ab));
        }
    }
    if (!u.gearAbilities.empty()) {
        u.ability=u.gearAbilities.front();
        u.charges=u.abilityCharges.at(u.ability);
    }
}

int World::spawnUnit(int player,int type,Vec2 at) {
    const auto& k=cat_.unit(type);
    Entity e; e.id=int(ents_.size()); e.owner=player; e.type=type; e.kind=Kind::Unit;
    e.pos=grid_.nearestOpen(at); e.goal=e.pos; e.orderPoint=e.guardPost=e.patrolOrigin=e.pos; e.z=map_.floor(e.pos.x,e.pos.y);
    float hpScale=techValue(player,type,Tech::Health);
    e.maxHp=k.hp*hpScale; e.hp=e.maxHp*k.initialHealthPercent*.01f;
    e.stamina=std::min(k.stamina,k.initialStamina); e.facing=float(random()%628)/100.f;
    initUnitAbilities(e);
    ents_.push_back(std::move(e));
    events.push_back({Event::Spawn,player,ents_.back().id,ents_.back().pos,type});
    return ents_.back().id;
}

int World::placeBuilding(int player,int type,Vec2 at,bool complete) {
    const auto& k=cat_.building(type);
    Entity e; e.id=int(ents_.size()); e.owner=player; e.type=type; e.kind=Kind::Building;
    e.pos=at; e.z=map_.floor(at.x,at.y); e.maxHp=k.hp;
    e.complete=complete; e.progress=complete ? 1.f : 0.f; e.hp=complete ? k.hp : k.hp*.1f;
    e.buildingStage=complete ? BuildingStage::Idle : BuildingStage::Construction;
    e.rally=add(at,{k.hi.x+2,k.lo.y-2});
    ents_.push_back(std::move(e));
    block(ents_.back(),true);
    if (k.riceField) for (int i=0;i<4;++i) {
        RiceNode node; node.pos=add(at,{(i&1?.5f:-.5f)*(k.hi.x-k.lo.x)*.5f,(i&2?.5f:-.5f)*(k.hi.y-k.lo.y)*.5f});
        node.owner=player; node.field=ents_.back().id; node.capacity=cat_.cropCapacity;
        node.stock=complete ? node.capacity : node.capacity/4;
        rice_.push_back(node);
    }
    return ents_.back().id;
}

void World::block(const Entity& b,bool on) {
    const auto& k=cat_.building(b.type);
    grid_.addBlock(add(b.pos,k.lo),add(b.pos,k.hi),on ? 1 : -1);
}

bool World::canPlace(int player,int type,Vec2 at) const {
    if (!cat_.buildings.contains(type) || !map_.tryFloor(at.x,at.y)) return false;
    const auto& k=cat_.building(type);
    Vec2 lo=add(at,k.lo), hi=add(at,k.hi);
    if (!map_.tryFloor(lo.x,lo.y) || !map_.tryFloor(hi.x,hi.y)) return false;
    float z=map_.floor(at.x,at.y);
    for (float y=std::floor(lo.y)-1;y<=hi.y+1;y+=1) for (float x=std::floor(lo.x)-1;x<=hi.x+1;x+=1) {
        int cx=int(x/Grid::cell), cy=int(y/Grid::cell);
        if (!grid_.open(cx,cy)) return false;
        if (std::abs(map_.floor(x+.5f,y+.5f)-z)>2.2f) return false;
    }
    for (const auto& r : rice_) if (r.active && r.pos.x>lo.x-1 && r.pos.x<hi.x+1 && r.pos.y>lo.y-1 && r.pos.y<hi.y+1) return false;
    for (const auto& e : ents_)
        if (e.alive && e.kind==Kind::Unit && !e.hidden && e.owner!=player && e.pos.x>lo.x && e.pos.x<hi.x && e.pos.y>lo.y && e.pos.y<hi.y)
            return false;
    if (player>=0 && k.unique && count(player,type,false)>0) return false;
    return true;
}

bool World::canAfford(int player,int rice,int water) const {
    return player>=0 && size_t(player)<players_.size() && players_[player].rice>=rice && players_[player].water>=water;
}
int World::count(int player,int type,bool completeOnly) const {
    int n=0;
    for (const auto& e : ents_) {
        if (!e.alive || e.kind!=Kind::Building || e.owner!=player || (completeOnly && !e.complete)) continue;
        if (type==-2 ? cat_.building(e.type).hut : e.type==type) ++n;
    }
    return n;
}
bool World::hasComplete(int player,int type) const { return count(player,type,true)>0; }
bool World::prerequisitesMet(int player,int type) const {
    for (int need : cat_.building(type).prerequisites) if (!hasComplete(player,need)) return false;
    return true;
}
int World::population(int player) const {
    int n=0;
    for (const auto& e : ents_) if (e.alive && e.kind==Kind::Unit && e.owner==player) ++n;
    return n;
}
int World::cap(int) const { return cap_; }
int World::riceCap(int player) const {
    const auto& c=cat_.rules->clans.at(players_[player].clan);
    int huts=count(player,-2,true);
    int squares=0;
    for (const auto& e : ents_) if (e.alive && e.complete && e.owner==player && e.kind==Kind::Building && cat_.building(e.type).townSquare) ++squares;
    return std::min(c.integer("MaxRiceDefault"),c.integer("InitialRiceCapacity")+huts*c.integer("RiceCapacityPerHut")+squares*c.integer("TownSquareRiceCapacity"));
}
int World::waterCap(int player) const {
    const auto& c=cat_.rules->clans.at(players_[player].clan);
    int huts=count(player,-2,true);
    int squares=0;
    for (const auto& e : ents_) if (e.alive && e.complete && e.owner==player && e.kind==Kind::Building && cat_.building(e.type).townSquare) ++squares;
    return std::min(c.integer("MaxWaterDefault"),c.integer("InitialWaterCapacity")+huts*c.integer("WaterCapacityPerHut")+squares*c.integer("TownSquareWaterCapacity"));
}

Ground World::ground(Vec2 p) const {
    int x=std::clamp(tileOf(p.x),0,fogW_-1), y=std::clamp(tileOf(p.y),0,fogH_-1);
    return ground_[size_t(y)*fogW_+x];
}
float World::radius(const Entity& e) const {
    if (e.kind==Kind::Unit) return cat_.unit(e.type).radius;
    const auto& k=cat_.building(e.type);
    return .5f*std::max(k.hi.x-k.lo.x,k.hi.y-k.lo.y);
}
namespace {
float gap(const World& w,const Entity& a,const Entity& b) {
    if (b.kind==Kind::Building) {
        const auto& k=w.catalog().building(b.type);
        float dx=std::max({b.pos.x+k.lo.x-a.pos.x,0.f,a.pos.x-(b.pos.x+k.hi.x)});
        float dy=std::max({b.pos.y+k.lo.y-a.pos.y,0.f,a.pos.y-(b.pos.y+k.hi.y)});
        return std::sqrt(dx*dx+dy*dy)-w.radius(a);
    }
    return dist(a.pos,b.pos)-w.radius(a)-w.radius(b);
}
}
Vec2 World::edgeTowards(const Entity& b,Vec2 from) const {
    const auto& k=cat_.building(b.type);
    Vec2 lo=add(b.pos,k.lo), hi=add(b.pos,k.hi);
    Vec2 p{std::clamp(from.x,lo.x-.8f,hi.x+.8f),std::clamp(from.y,lo.y-.8f,hi.y+.8f)};
    if (p.x>lo.x-.8f && p.x<hi.x+.8f && p.y>lo.y-.8f && p.y<hi.y+.8f) {
        float l=p.x-lo.x, r=hi.x-p.x, d=p.y-lo.y, u=hi.y-p.y;
        float m=std::min({l,r,d,u});
        if (m==l) p.x=lo.x-.8f; else if (m==r) p.x=hi.x+.8f; else if (m==d) p.y=lo.y-.8f; else p.y=hi.y+.8f;
    }
    return grid_.nearestOpen(p,6);
}

std::optional<uint8_t> World::fogState(int player,Vec2 p) const {
    int x=tileOf(p.x), y=tileOf(p.y);
    if (player<0 || size_t(player)>=players_.size() || size_t(player)>=fog_.size() ||
        x<0 || y<0 || x>=fogW_ || y>=fogH_) return std::nullopt;
    const auto& cells=fog_[player];
    const size_t index=size_t(y)*fogW_+x;
    if (index>=cells.size()) return std::nullopt;
    return cells[index];
}
bool World::visible(int player,Vec2 p) const {
    return fogState(player,p).value_or(0)==2;
}
bool World::explored(int player,Vec2 p) const {
    return fogState(player,p).value_or(0)>=1;
}
bool World::sees(int player,const Entity& e) const {
    if (!e.alive || e.hidden) return false;
    if (!fogEnabled_) return true;
    if (e.owner<0) return visible(player,e.pos);
    if (!isEnemy(player,e.owner)) return true;
    if (e.kind==Kind::Building) return explored(player,e.pos);
    if (!visible(player,e.pos)) return false;
    bool concealed=false;
    for (const auto& ef : e.effects) if (ef.concealed) concealed=true;
    if (!concealed && (ground(e.pos)!=Ground::Forest || e.lastHit>seconds()-2)) return true;
    // Forest concealment / stealth: viewer must be within LOS * LOSForestMult (or revealing).
    for (const auto& v : ents_) {
        if (!v.alive || v.hidden || v.kind!=Kind::Unit || isEnemy(player,v.owner)) continue;
        const auto& k=cat_.unit(v.type);
        float mult=concealed ? 0.35f : k.losForest;
        if (dist(v.pos,e.pos)<=k.los*mult) return true;
    }
    return false;
}

bool World::abilityReady(const Entity& u,int abilityId) const {
    if (u.kind!=Kind::Unit || abilityId<0 || !cat_.abilities.contains(abilityId) ||
        u.owner<0 || size_t(u.owner)>=players_.size()) return false;
    if (auto it=u.abilityCharges.find(abilityId); it!=u.abilityCharges.end() &&
        cat_.abilities.at(abilityId).charges>0 && it->second<=0) return false;
    const auto& uk=cat_.unit(u.type);
    for (int g : uk.gear) {
        if (!cat_.gear.contains(g)) continue;
        const auto& gk=cat_.gear.at(g);
        if (gk.ability!=abilityId) continue;
        if (gk.innate || g==uk.defaultGear || uk.hero || players_[u.owner].gear.contains(g)) return true;
    }
    return false;
}

bool World::canCastAbility(const Entity& u,int abilityId) const {
    if (!u.alive || u.hidden || u.mounted || !abilityReady(u,abilityId)) return false;
    const auto& a=cat_.abilities.at(abilityId);
    return u.stamina>=std::max(a.staminaMin,a.staminaCost)*techValue(u.owner,u.type,Tech::StaminaCost,abilityId) &&
        canAfford(u.owner,std::max(0,a.riceCost),std::max(0,a.waterCost)) &&
        players_[u.owner].points>=int(std::max(0.f,a.yinyangCost)) &&
        std::none_of(u.effects.begin(),u.effects.end(),[](const auto& ef){return ef.stunned;});
}

bool World::dockReady(const Entity& b) const {
    if (!b.alive || !b.complete || b.kind!=Kind::Building || b.owner<0 || size_t(b.owner)>=players_.size()) return false;
    const auto& k=cat_.building(b.type);
    if (k.dockCount<=0 || b.dockLeft>0) return false;
    int count=0;
    for (int id:b.garrison) if (const auto* u=get(id); u && u->owner==b.owner && u->hidden && u->type==k.dockUnit) ++count;
    if (count<k.dockCount) return false;
    if (auto it=cat_.abilities.find(k.dockAbility); it!=cat_.abilities.end()) {
        const auto& a=it->second;
        return canAfford(b.owner,std::max(0,a.riceCost),std::max(0,a.waterCost)) &&
            players_[b.owner].points>=int(std::max(0.f,a.yinyangCost));
    }
    return k.dockSpawn>=0 && cat_.units.contains(k.dockSpawn);
}

bool World::gearReady(const Entity& u) const {
    return abilityReady(u,u.ability);
}
int World::trainingCandidate(const Entity& building,int output) const {
    int best=-1; float distance=1e30f;
    if (!building.alive || !building.complete || building.kind!=Kind::Building) return best;
    for (const auto& e : ents_) {
        if (!e.alive || e.hidden || e.owner!=building.owner || e.kind!=Kind::Unit ||
            e.order!=Order::Idle || e.mounted || e.companion || e.raised) continue;
        const auto* recipe=cat_.rules->recipe(building.type,e.type);
        if (!recipe || (output>=0 && recipe->output!=output)) continue;
        const auto& result=cat_.unit(recipe->output);
        const float cost=techValue(e.owner,result.type,Tech::TrainCost,building.type);
        if (!canAfford(e.owner,int(std::ceil(result.rice*cost)),int(std::ceil(result.water*cost)))) continue;
        const int component=grid_.component(e.pos);
        if (component<0 || component!=grid_.component(edgeTowards(building,e.pos))) continue;
        float d=dist(e.pos,building.pos);
        if (d<distance) { best=e.id; distance=d; }
    }
    return best;
}

// ---------------------------------------------------------------- commands
void World::issue(const Command& c) {
    if (c.player<0 || size_t(c.player)>=players_.size() || !players_[c.player].alive) return;
    if (!std::isfinite(c.point.x) || !std::isfinite(c.point.y)) return;
    auto& pl=players_[c.player];
    auto mine=[&](int id) -> Entity* { auto* e=get(id); return e && e->owner==c.player ? e : nullptr; };
    // Group moves fan out on a square formation around the goal.
    std::vector<Entity*> group;
    for (int id : c.units) if (auto* e=mine(id); e && e->kind==Kind::Unit && !e->hidden) group.push_back(e);
    std::sort(group.begin(),group.end(),[](auto* a,auto* b){ return a->id<b->id; });
    group.erase(std::unique(group.begin(),group.end()),group.end());
    auto slot=[&](size_t i) {
        int side=int(std::ceil(std::sqrt(float(group.size()))));
        float spacing=1.4f;
        float ox=(float(int(i)%side)-(side-1)*.5f)*spacing, oy=(float(int(i)/side)-(side-1)*.5f)*spacing;
        return grid_.nearestOpen(add(c.point,{ox,oy}),6);
    };
    auto reset=[&](Entity& u) {
        if (u.node>=0 && size_t(u.node)<rice_.size() && rice_[u.node].user==u.id) rice_[u.node].user=-1;
        u.target=-1; u.node=-1; u.path.clear(); u.stuck=0; u.repath=0; u.force=false; u.guardReturning=false; u.patrolReturning=false; u.work=0; resetCharge(u);
    };
    switch (c.type) {
    case Command::SetRally: {
        auto* b=mine(c.target);
        if (!b || b->kind!=Kind::Building || !b->complete || !map_.tryFloor(c.point.x,c.point.y)) break;
        const auto& k=cat_.building(b->type);
        if (!k.hut && k.slots.empty() && k.dockSpawn<0) break;
        Vec2 destination=grid_.nearestOpen(c.point,8);
        Resource resource=Resource::None; int node=-1;
        if (c.value==int(Resource::Rice)) {
            float best=3.f;
            for (size_t i=0;i<rice_.size();++i) {
                const auto& r=rice_[i];
                if (!r.active || (r.owner>=0 && r.owner!=c.player) ||
                    (r.field>=0 && (!get(r.field) || !get(r.field)->complete))) continue;
                float d=dist(c.point,r.pos);
                if (d<best) { best=d; node=int(i); destination=r.pos; }
            }
            if (node<0) break;
            resource=Resource::Rice;
        } else if (c.value==int(Resource::Water)) {
            float best=5.f;
            for (const auto& e:ents_) if (e.alive && e.complete && e.kind==Kind::Building &&
                e.owner==c.player && cat_.building(e.type).well && dist(c.point,e.pos)<best) {
                best=dist(c.point,e.pos); destination=edgeTowards(e,b->pos); node=-2;
            }
            int cx=Grid::cellOf(c.point.x), cy=Grid::cellOf(c.point.y);
            for (int y=cy-4;y<=cy+4;++y) for (int x=cx-4;x<=cx+4;++x) {
                if (!grid_.open(x,y) || !(grid_.water(x+1,y)||grid_.water(x-1,y)||grid_.water(x,y+1)||grid_.water(x,y-1))) continue;
                Vec2 at{x+.5f,y+.5f};
                if (dist(c.point,at)<best) { best=dist(c.point,at); destination=at; node=-2; }
            }
            if (node!=-2) break;
            resource=Resource::Water;
        } else if (c.value!=-1 && c.value!=int(Resource::None)) break;
        b->rally=destination; b->rallyResource=resource; b->rallyNode=node; b->rallySet=true;
        break;
    }
    case Command::Move: case Command::AttackMove: case Command::Patrol:
        for (size_t i=0;i<group.size();++i) {
            auto& u=*group[i];
            if (u.order==Order::Gather || u.order==Order::Deliver) for (auto& r : rice_) if (r.user==u.id) r.user=-1;
            reset(u); u.order=c.type==Command::Move ? Order::Move : c.type==Command::Patrol ? Order::Patrol : Order::AttackMove;
            u.goal=u.orderPoint=slot(i); u.patrolOrigin=u.pos;
            u.force=c.force; u.job=Resource::None;
        }
        break;
    case Command::Attack: {
        auto* t=get(c.target);
        if (!t || !isEnemy(c.player,t->owner)) break;
        for (auto* u : group) if (cat_.unit(u->type).attacks) { reset(*u); u->order=Order::Attack; u->target=c.target; u->job=Resource::None; }
        break;
    }
    case Command::Gather:
        for (auto* u : group) {
            if (!cat_.unit(u->type).peasant) continue;
            reset(*u); u->order=Order::Gather;
            u->job=c.value==int(Resource::Water) ? Resource::Water : Resource::Rice;
            u->goal=c.point;
            if (c.target>=0) u->node=c.target;
        }
        break;
    case Command::Build: {
        if (!cat_.buildings.contains(c.value)) break;
        if (std::none_of(group.begin(),group.end(),[&](const auto* e){return cat_.unit(e->type).peasant;})) break;
        const auto& k=cat_.building(c.value);
        auto* existing=get(c.target);
        int site=-1;
        if (existing && existing->kind==Kind::Building && existing->owner==c.player && !existing->complete) site=existing->id;
        else {
            if (k.clan!=pl.clan || !prerequisitesMet(c.player,c.value) || !canAfford(c.player,k.rice,k.water) ||
                !canPlace(c.player,c.value,c.point)) break;
            pl.rice-=float(k.rice); pl.water-=float(k.water);
            site=placeBuilding(c.player,c.value,c.point,false);
            group.clear();
            for (int id : c.units) if (auto* e=mine(id); e && e->kind==Kind::Unit && !e->hidden) group.push_back(e);
            std::sort(group.begin(),group.end(),[](auto* a,auto* b){return a->id<b->id;});
            group.erase(std::unique(group.begin(),group.end()),group.end());
        }
        for (auto* u : group) if (cat_.unit(u->type).peasant) { reset(*u); u->order=Order::Build; u->target=site; }
        break;
    }
    case Command::Repair: case Command::Extinguish: {
        auto* b=get(c.target);
        if (!b || b->kind!=Kind::Building || isEnemy(c.player,b->owner)) break;
        for (auto* u : group) if (cat_.unit(u->type).peasant) {
            reset(*u); u->target=b->id; u->node=-1;
            u->order=c.type==Command::Repair ? (b->complete ? Order::Repair : Order::Build) : Order::Extinguish;
        }
        break;
    }
    case Command::WaterRice:
        for (auto* u : group) {
            if (!cat_.unit(u->type).peasant) continue;
            for (auto& r : rice_) if (r.user==u->id) r.user=-1;
            reset(*u);
            u->order=Order::WaterRice;
            u->job=Resource::Irrigation;
            int targetNode=-1;
            if (c.target>=0 && size_t(c.target)<rice_.size() && rice_[c.target].active &&
                (rice_[c.target].owner<0 || rice_[c.target].owner==c.player)) {
                targetNode=c.target;
            } else {
                Vec2 ref=(c.point.x>0.1f || c.point.y>0.1f) ? c.point : u->pos;
                float best=1e30f;
                for (size_t i=0;i<rice_.size();++i) {
                    if (!rice_[i].active || (rice_[i].owner>=0 && rice_[i].owner!=c.player)) continue;
                    float penalty=(rice_[i].wateredUntil>seconds()+10.f) ? 35.f : 0.f;
                    float d=dist(ref,rice_[i].pos)+penalty;
                    if (d<best) { best=d; targetNode=int(i); }
                }
            }
            u->node=targetNode;
            if (targetNode>=0) u->goal=rice_[size_t(targetNode)].pos;
        }
        break;
    case Command::Enter: {
        auto* b=get(c.target);
        if (!b || b->kind!=Kind::Building || b->owner!=c.player) break;
        const auto& bk=cat_.building(b->type);
        for (auto* u : group) {
            if (bk.watchtower && cat_.unit(u->type).canEnterWatchtower) {
                reset(*u); u->order=Order::Garrison; u->target=b->id; u->job=Resource::None;
            } else if (bk.stables && cat_.unit(u->type).mountType>=0 && !u->mounted && b->storedHorses>0) {
                reset(*u); u->order=Order::MountHorse; u->target=b->id; u->job=Resource::None;
            } else if (cat_.rules->recipe(b->type,u->type) || (bk.dockUnit>=0 && u->type==bk.dockUnit)) {
                reset(*u); u->order=Order::Enter; u->target=b->id; u->job=Resource::None;
            }
        }
        break;
    }
    case Command::TameHorse: {
        auto* h=get(c.target);
        if (!h || h->kind!=Kind::Unit || h->type!=cat_.horseWildType || h->owner>=0) break;
        for (auto* u : group) if (cat_.unit(u->type).peasant) { reset(*u); u->order=Order::TameHorse; u->target=h->id; u->job=Resource::None; }
        break;
    }
    case Command::MountHorse: {
        auto* t=get(c.target);
        if (!t || t->owner!=c.player || t->hidden) break;
        if (t->kind==Kind::Building ? (!t->complete || !cat_.building(t->type).stables || t->storedHorses<=0) :
            (t->type!=cat_.horseTrainedType || t->escortHandler>=0)) break;
        for (auto* u : group) if (cat_.unit(u->type).mountType>=0 && !u->mounted) {
            reset(*u); u->order=Order::MountHorse; u->target=t->id; u->job=Resource::None;
        }
        break;
    }
    case Command::Dismount:
        // Spawning can reallocate entities; reacquire each rider by ID.
        for (int id:c.units) if (auto* u=mine(id); u && u->kind==Kind::Unit && !u->hidden && u->mounted) {
            const float hp=u->horseHp; const Vec2 pos=u->pos;
            u->mounted=false; u->horseHp=0; u->anim=Anim::Idle; resetCharge(*u);
            events.push_back({Event::Mount,c.player,id,pos,0});
            if (hp>0 && cat_.units.contains(cat_.horseTrainedType)) {
                int horse=spawnUnit(c.player,cat_.horseTrainedType,grid_.nearestOpen(add(pos,{1.f,0.f}),4));
                auto& h=ents_[horse]; h.hp=std::min(h.maxHp,hp);
            }
        }
        break;
    case Command::Garrison: {
        auto* b=get(c.target);
        if (!b || b->kind!=Kind::Building || b->owner!=c.player || !b->complete || !cat_.building(b->type).watchtower) break;
        for (auto* u : group) if (cat_.unit(u->type).canEnterWatchtower) {
            reset(*u); u->order=Order::Garrison; u->target=b->id; u->job=Resource::None;
        }
        break;
    }
    case Command::Ungarrison: {
        auto* b=get(c.target);
        if (!b || b->kind!=Kind::Building || b->owner!=c.player) break;
        for (int id : b->garrison) if (auto* u=get(id)) {
            u->hidden=false; u->garrisonedIn=-1;
            u->pos=edgeTowards(*b,b->rally); u->z=map_.floor(u->pos.x,u->pos.y); u->order=Order::Idle;
        }
        b->garrison.clear();
        events.push_back({Event::Garrison,c.player,b->id,b->pos,0});
        break;
    }
    case Command::TowerPower: {
        auto* b=get(c.target);
        if (!b || b->kind!=Kind::Building || b->owner!=c.player || !b->complete || !cat_.building(b->type).watchtower) break;
        if (b->towerCharge<.5f) break;
        b->towerCharge=0.f;
        Vec2 center=c.point;
        // Apply watchtower power: Dragon daze, Serpent blind, Wolf slow, Lotus drain.
        for (auto& e : ents_) {
            if (!e.alive || e.hidden || e.kind!=Kind::Unit || !isEnemy(c.player,e.owner)) continue;
            if (dist(e.pos,center)>10.f) continue;
            StatusEffect ef; ef.left=6.f; ef.sourcePlayer=c.player;
            if (pl.clan==0) { ef.stunned=true; ef.moveMult=0.25f; }      // Dragon Watchtower Daze
            else if (pl.clan==3) { ef.disarmed=true; ef.losMult=0.3f; }  // Serpent Blinding Flash
            else if (pl.clan==5) { ef.moveMult=0.45f; ef.attackMult=0.6f; } // Wolf Slowdown
            else { ef.dotDps=8.f; ef.moveMult=0.65f; }                   // Lotus Corruption Drain
            e.effects.push_back(ef);
        }
        zones_.push_back({c.player,-1,-1,center,8.f,4.f,0,0,4,false,true,false});
        events.push_back({Event::Magic,c.player,b->id,center,pl.clan});
        break;
    }
    case Command::BuyTechnique: {
        auto* b=get(c.target);
        if (!b || b->kind!=Kind::Building || b->owner!=c.player || !b->complete || b->techResearch>=0) break;
        if (!cat_.techniques.contains(c.value) || pl.techniques.contains(c.value)) break;
        if (std::any_of(ents_.begin(),ents_.end(),[&](const auto& e){return e.alive && e.owner==c.player && e.techResearch==c.value;})) break;
        const auto& tk=cat_.techniques.at(c.value);
        if (tk.building!=b->type || !canAfford(c.player,tk.rice,tk.water) || pl.points<tk.yinyang) break;
        pl.rice-=float(tk.rice); pl.water-=float(tk.water); pl.points-=tk.yinyang;
        b->techResearch=tk.type; b->techLeft=tk.seconds;
        break;
    }
    case Command::UpgradeBuilding: {
        auto* b=get(c.target);
        if (!b || b->kind!=Kind::Building || b->owner!=c.player || !b->complete) break;
        const auto& bk=cat_.building(b->type);
        if (bk.upgradeTo<0 || !cat_.buildings.contains(bk.upgradeTo)) break;
        if (!canAfford(c.player,bk.upgradeRice,bk.upgradeWater)) break;
        pl.rice-=float(bk.upgradeRice); pl.water-=float(bk.upgradeWater);
        block(*b,false);
        b->type=bk.upgradeTo;
        const auto& nk=cat_.building(b->type);
        b->maxHp=nk.hp; b->hp=nk.hp;
        block(*b,true);
        events.push_back({Event::Upgrade,c.player,b->id,b->pos,b->type});
        break;
    }
    case Command::Demolish: {
        auto* b=get(c.target);
        if (!b || b->kind!=Kind::Building || b->owner!=c.player) break;
        const auto& bk=cat_.building(b->type);
        pl.rice=std::min(float(riceCap(c.player)),pl.rice+float(bk.rice)*0.5f);
        pl.water=std::min(float(waterCap(c.player)),pl.water+float(bk.water)*0.5f);
        killed(*b,-1);
        break;
    }
    case Command::SelectAbility:
        for (auto* u : group) {
            if (abilityReady(*u,c.value) && u->ability!=c.value) {
                u->ability=c.value; u->abilityOn=false;
                u->charges=u->abilityCharges.at(u->ability);
            }
        }
        break;
    case Command::CallPeasant: {
        auto* b=get(c.target);
        if (!b || b->kind!=Kind::Building || b->owner!=c.player || !b->complete) break;
        Entity* best=get(trainingCandidate(*b,c.value));
        if (best) {
            for (auto& r : rice_) if (r.user==best->id) r.user=-1;
            reset(*best); best->order=Order::Enter; best->target=b->id; best->job=Resource::None;
        }
        break;
    }
    case Command::Stop:
        for (auto* u : group) { for (auto& r : rice_) if (r.user==u->id) r.user=-1; reset(*u); u->order=Order::Idle; u->job=Resource::None; u->goal=u->guardPost=u->pos; }
        break;
    case Command::SetStance:
        for (auto* u : group) {
            u->stance=Stance(std::clamp(c.value,0,3));
            if (u->stance==Stance::Guard || u->stance==Stance::StandGround) {
                reset(*u); u->guardPost=u->goal=u->pos; u->order=Order::Idle; u->job=Resource::None;
                for (auto& r : rice_) if (r.user==u->id) r.user=-1;
            }
        }
        break;
    case Command::SetRun:
        for (auto* u : group) if (!u->exhausted) u->run=c.flag;
        break;
    case Command::BuyGear: {
        auto* b=get(c.target);
        if (!cat_.gear.contains(c.value) || !b || b->kind!=Kind::Building || b->owner!=c.player || !b->complete || b->gearResearch>=0) break;
        const auto& g=cat_.gear.at(c.value);
        if (g.building!=b->type || pl.gear.contains(g.type) || !canAfford(c.player,g.rice,g.water)) break;
        if (std::any_of(ents_.begin(),ents_.end(),[&](const auto& e){return e.alive && e.owner==c.player &&
            e.kind==Kind::Building && e.gearResearch==g.type;})) break;
        auto* victim=g.eatPeasant ? get(sacrificeCandidate(*b)) : nullptr;
        if (g.eatPeasant && !victim) break;
        if (victim) {
            events.push_back({Event::GearSacrifice,c.player,victim->id,victim->pos,g.type});
            victim->hidden=true; killed(*victim,-1);
        }
        pl.rice-=float(g.rice); pl.water-=float(g.water);
        b->gearResearch=g.type; b->gearLeft=g.seconds;
        break;
    }
    case Command::ToggleAbility:
        // Casting may create entities and invalidate group pointers.
        for (int id : c.units) {
            auto* u=mine(id);
            if (!u || u->kind!=Kind::Unit || u->hidden || !gearReady(*u)) continue;
            const auto& a=cat_.abilities.at(u->ability);
            if (a.toggle && a.setWeapon>=0) u->abilityOn=!u->abilityOn && canCastAbility(*u,a.type);
            else if (a.toggle && u->abilityOn) u->abilityOn=false;
            else applyAbility(*u,a,u->pos,-1);
        }
        break;
    case Command::UseAbility:
        if (c.units.empty()) {
            auto* b=mine(c.target);
            if (!b || b->kind!=Kind::Building || !dockReady(*b)) break;
            const auto& k=cat_.building(b->type);
            if (k.dockAbility<0 || (c.value>=0 && c.value!=k.dockAbility) || !cat_.abilities.contains(k.dockAbility)) break;
            const auto& a=cat_.abilities.at(k.dockAbility);
            float reach=std::max(a.range,a.targetRange);
            if (!std::isfinite(c.point.x) || !std::isfinite(c.point.y) ||
                !map_.tryFloor(c.point.x,c.point.y) || !grid_.inside(Grid::cellOf(c.point.x),Grid::cellOf(c.point.y)) ||
                (reach>0 && dist(b->pos,c.point)>reach)) break;
            b->dockAimed=true; b->dockTarget=c.point;
            break;
        }
        for (int id : c.units) if (auto* u=mine(id); u && !u->hidden && gearReady(*u)) applyAbility(*u,cat_.abilities.at(u->ability),c.point,c.target);
        break;
    case Command::Summon: {
        auto* b=get(c.target);
        if (!b || b->kind!=Kind::Building || b->owner!=c.player || !b->complete || !cat_.units.contains(c.value)) break;
        if (cat_.building(b->type).stables && c.value==cat_.horseTrainedType &&
            b->storedHorses+int(b->produce.size())>=4) break;
        const auto& slots=cat_.building(b->type).slots;
        if (std::none_of(slots.begin(),slots.end(),[&](auto& s){ return s.input<0 && s.output==c.value; })) break;
        const auto& u=cat_.unit(c.value);
        if (u.hero) {
            for (auto& e : ents_) if (e.alive && e.kind==Kind::Unit && e.owner==c.player && e.type==c.value) return;
            for (auto& e : ents_) if (e.alive && e.owner==c.player && std::find(e.produce.begin(),e.produce.end(),c.value)!=e.produce.end()) return;
        }
        float cost=techValue(c.player,u.type,Tech::TrainCost,b->type);
        if (!canAfford(c.player,int(std::ceil(u.rice*cost)),int(std::ceil(u.water*cost))) || pl.points<u.yinyang || population(c.player)>=cap(c.player)) break;
        pl.rice-=u.rice*cost; pl.water-=u.water*cost; pl.points-=u.yinyang;
        if (b->produce.empty()) for (auto& s : slots) if (s.output==c.value) b->trainLeft=trainingTime(*b,s);
        b->produce.push_back(c.value);
        break;
    }
    }
}

// ---------------------------------------------------------------- tick
void World::step() {
    if (finished_) return;
    sanitize();
    ++tick_;
    stepBody();
    sanitize();
}

// A unit that leaves the map or acquires a non-finite position (separation at the edge,
// a degenerate steering vector) is put back on the nearest open cell instead of later
// reaching a cell lookup with an invalid index. Each repair is counted and reported.
void World::sanitize() {
    float W=(map_.width-1)*Map::tileSize-.01f, H=(map_.height-1)*Map::tileSize-.01f;
    for (auto& e : ents_) {
        if (!e.alive || e.kind!=Kind::Unit) continue;
        bool finite=std::isfinite(e.pos.x) && std::isfinite(e.pos.y);
        Vec2 fixed=finite ? Vec2{std::clamp(e.pos.x,0.f,W),std::clamp(e.pos.y,0.f,H)} : players_[std::max(0,e.owner)%int(players_.size())].start;
        if (!finite || fixed.x!=e.pos.x || fixed.y!=e.pos.y) {
            if (!finite) { fixed=grid_.nearestOpen(fixed); ++repairs_; e.path.clear(); }
            e.pos=fixed; e.z=map_.floor(e.pos.x,e.pos.y);
        }
        if (!std::isfinite(e.facing)) e.facing=0;
        if (!std::isfinite(e.goal.x) || !std::isfinite(e.goal.y)) e.goal=e.pos;
    }
}

void World::stepBody() {
    spawnPeasants();
    updateBuildingStages();
    updateCorpsesAndSummons();
    updateCrops();
    size_t count=ents_.size();
    for (size_t i=0;i<count;++i) if (ents_[i].alive && ents_[i].kind==Kind::Building) updateBuilding(ents_[i]);
    count=ents_.size();
    for (size_t i=0;i<count;++i) {
        if (!ents_[i].alive || ents_[i].kind!=Kind::Unit || ents_[i].hidden) continue;
        if (ents_[i].owner<0) thinkWildlife(ents_[i]);
        else { updateCompanion(ents_[i]); think(ents_[i]); }
    }
    // Soft separation keeps groups from stacking without hard deadlocks.
    for (size_t i=0;i<count;++i) {
        auto& a=ents_[i];
        if (!a.alive || a.hidden || a.kind!=Kind::Unit) continue;
        float ra=radius(a);
        for (size_t j=i+1;j<count;++j) {
            auto& b=ents_[j];
            if (!b.alive || b.hidden || b.kind!=Kind::Unit) continue;
            Vec2 d=sub(b.pos,a.pos);
            float r=ra+radius(b), dd=d.x*d.x+d.y*d.y;
            if (dd>=r*r) continue;
            float l=std::sqrt(dd);
            static constexpr Vec2 overlapAxes[]={{1,0},{0,1},{.70710678f,.70710678f},{.70710678f,-.70710678f}};
            Vec2 n=l>1e-4f ? mul(d,1/l) : overlapAxes[(i+j)%std::size(overlapAxes)];
            // Working units (harvesting, building) hold their spot; others give way.
            bool fixedA=a.anim==Anim::Harvest || a.anim==Anim::Build, fixedB=b.anim==Anim::Harvest || b.anim==Anim::Build;
            if (fixedA && fixedB) continue;
            float push=std::min(.08f,(r-l)*.5f);
            float wa=fixedA ? 0.f : fixedB ? 2.f : 1.f, wb=fixedB ? 0.f : fixedA ? 2.f : 1.f;
            Vec2 na=sub(a.pos,mul(n,push*wa)), nb=add(b.pos,mul(n,push*wb));
            if (wa>0 && grid_.clear(a.pos,na)) { a.pos=na; a.z=map_.floor(na.x,na.y); }
            if (wb>0 && grid_.clear(b.pos,nb)) { b.pos=nb; b.z=map_.floor(nb.x,nb.y); }
        }
    }
    updateContagion();
    updateZones();
    updateSweeps();
    updateProjectiles();
    if (tick_%int(fogEvery)==0) updateFog();
    if (!scripted_ && tick_%TickHz==0) checkVictory();
}

void World::updateCrops() {
    for (auto& r:rice_) {
        if (!r.active) continue;
        if (r.field>=0) {
            const auto* f=get(r.field);
            if (!f) { r.active=false; r.user=-1; continue; }
            if (!f->complete) continue;
        }
        if (r.user>=0) {
            auto* u=get(r.user);
            if (!u || u->hidden || u->node<0 || size_t(u->node)>=rice_.size() || &rice_[u->node]!=&r ||
                (u->order!=Order::Gather && u->order!=Order::Deliver)) r.user=-1;
        }
        if (r.stock>=r.capacity || tick_-r.lastHarvest<3*TickHz) continue;
        const int rate=r.wateredUntil>seconds() ? cat_.cropWaterGrowPerTick : cat_.cropGrowPerTick;
        // New shoots grow fast, then slow continuously as the node approaches capacity.
        const int growth=std::max(1,int(int64_t(rate)*(r.capacity+3LL*(r.capacity-r.stock))/(4LL*std::max(1,r.capacity))));
        r.stock=std::min(r.capacity,r.stock+growth);
    }
}

void World::resetCharge(Entity& u) {
    u.chargeTravel=u.chargeLeft=0; u.trampled.clear();
}

int World::nearestStable(const Entity& u) const {
    int best=-1; float distance=1e30f;
    for (const auto& b:ents_) if (b.alive && b.complete && b.owner==u.owner && b.kind==Kind::Building &&
        cat_.building(b.type).stables && b.storedHorses+int(b.produce.size())<4) {
        float d=dist(u.pos,b.pos);
        if (d<distance) { distance=d; best=b.id; }
    }
    return best;
}

void World::thinkWildlife(Entity& u) {
    u.animTime+=Dt;
    // Wild horses gently wander and flee when spooked by nearby warriors.
    if (u.type==cat_.horseWildType) {
        Vec2 flee{};
        bool spooked=false;
        if ((u.id+tick_)%10==0) {
            for (const auto& e : ents_) {
                if (!e.alive || e.hidden || e.kind!=Kind::Unit || e.owner<0) continue;
                if (!cat_.unit(e.type).spooksHorses) continue;
                float d=dist(u.pos,e.pos);
                if (d<7.f && d>0.01f) { flee=add(flee,mul(sub(u.pos,e.pos),1.f/d)); spooked=true; }
            }
        }
        if (spooked) {
            u.run=true; u.goal=grid_.nearestOpen(add(u.pos,mul(flee,10.f)),8); u.path.clear();
        } else if (u.path.empty() && (random()%200)==0) {
            u.run=false;
            float a=float(random()%628)/100.f;
            u.goal=grid_.nearestOpen(add(u.pos,{std::cos(a)*8.f,std::sin(a)*8.f}),6);
        }
        if (dist(u.pos,u.goal)>1.f) {
            if (travel(u,u.goal,0.8f)) u.run=false;
        } else { u.anim=Anim::Idle; u.run=false; }
    }
}

void World::updateEffects(Entity& u) {
    for (size_t i=0;i<u.effects.size();) {
        auto& ef=u.effects[i];
        const float elapsed=std::min(Dt,ef.left);
        if (ef.healPerSecond>0)
            u.hp=std::min(u.maxHp,u.hp+ef.healPerSecond*elapsed);
        ef.left-=Dt;
        ef.reactiveLeft=std::max(0.f,ef.reactiveLeft-Dt);
        if (ef.dotDps>0) damage(u,ef.dotDps*elapsed,4,ef.sourcePlayer,-1);
        if (!u.alive) return;
        if (ef.left<=0) { u.effects[i]=u.effects.back(); u.effects.pop_back(); }
        else ++i;
    }
}

int World::sacrificeCandidate(const Entity& b) const {
    int chosen=-1; float best=8.f;
    for (const auto& e:ents_) {
        if (!e.alive || e.hidden || e.owner!=b.owner || e.kind!=Kind::Unit ||
            e.order!=Order::Idle || e.raised || e.companion || !cat_.unit(e.type).peasant) continue;
        float d=dist(e.pos,b.pos);
        if (d<best) { best=d; chosen=e.id; }
    }
    return chosen;
}

int World::ownedCompanions(int master) const {
    return int(std::count_if(ents_.begin(),ents_.end(),[&](const auto& e){
        return e.alive && e.companion && e.masterUnit==master;
    }));
}

bool World::produceCompanion(Entity& b,const BuildingKind& k) {
    if (!k.wolvesDen || b.owner<0 || !cat_.units.contains(cat_.wolfType)) return false;
    b.companionLeft=std::max(0.f,b.companionLeft-Dt);
    if (b.companionLeft>0 || population(b.owner)>=cap(b.owner)) return false;
    const auto& wolf=cat_.unit(cat_.wolfType);
    if (!canAfford(b.owner,wolf.rice,wolf.water)) return false;
    int master=-1; float best=k.companionRecruitRange;
    for (const auto& e:ents_) {
        if (!e.alive || e.hidden || e.owner!=b.owner || e.kind!=Kind::Unit || e.companion) continue;
        int limit=cat_.unit(e.type).numOwnedWolves;
        if (limit<=0 || ownedCompanions(e.id)>=limit) continue;
        float d=dist(e.pos,b.pos);
        if (d<best) { best=d; master=e.id; }
    }
    if (master<0) return false;
    const int owner=b.owner;
    Vec2 at=edgeTowards(b,ents_[master].pos);
    b.companionLeft=k.companionTime;
    players_[owner].rice-=float(wolf.rice); players_[owner].water-=float(wolf.water);
    int id=spawnUnit(owner,wolf.type,at);
    ents_[id].masterUnit=master; ents_[id].companion=true;
    events.push_back({Event::Companion,owner,id,ents_[id].pos,master});
    return true;
}

void World::updateCompanion(Entity& u) {
    if (!u.companion) return;
    auto* master=get(u.masterUnit);
    if (!master || master->owner!=u.owner || master->kind!=Kind::Unit) {
        u.masterUnit=-1; u.companion=false; u.target=-1; u.order=Order::Idle; u.path.clear();
        return;
    }
    if (u.force || master->hidden || u.stance==Stance::Passive || u.stance==Stance::StandGround) return;
    float range=cat_.unit(master->type).companionRange;
    auto* target=get(master->target);
    if (target && isEnemy(u.owner,target->owner) &&
        (master->order==Order::Attack || master->order==Order::AttackMove || master->order==Order::Patrol) &&
        dist(master->pos,target->pos)<=range*2.f && dist(u.pos,master->pos)<=range*2.f) {
        if (u.target!=target->id || u.order!=Order::Attack) {
            u.order=Order::Attack; u.target=target->id; u.path.clear();
        }
        return;
    }
    if (dist(u.pos,master->pos)>2.5f &&
        (u.order==Order::Idle || u.order==Order::Move || dist(u.pos,master->pos)>range)) {
        if (dist(u.goal,master->pos)>1.2f || u.order!=Order::Move) {
            u.goal=master->pos; u.path.clear();
        }
        u.order=Order::Move; u.target=-1;
    }
}

void World::updateContagion() {
    struct Spread { int from, to; StatusEffect effect; };
    std::vector<Spread> pending;
    for (auto& source:ents_) {
        if (!source.alive || source.hidden || source.kind!=Kind::Unit) continue;
        for (auto& ef:source.effects) {
            if (ef.contagionRadius<=0 || ef.left<=0 || ef.sourcePlayer<0) continue;
            ef.spreadLeft-=Dt;
            if (ef.spreadLeft>0) continue;
            ef.spreadLeft=ef.contagionInterval;
            for (const auto& other:ents_) {
                if (!other.alive || other.hidden || other.id==source.id || other.kind!=Kind::Unit ||
                    !isEnemy(ef.sourcePlayer,other.owner) || dist(source.pos,other.pos)>ef.contagionRadius) continue;
                if (std::any_of(other.effects.begin(),other.effects.end(),[&](const auto& current){return current.ability==ef.ability;})) continue;
                pending.push_back({source.id,other.id,ef});
            }
        }
    }
    for (auto& spread:pending) if (auto* target=get(spread.to)) {
        if (std::any_of(target->effects.begin(),target->effects.end(),[&](const auto& current){return current.ability==spread.effect.ability;})) continue;
        target->effects.push_back(spread.effect);
        events.push_back({Event::Contagion,spread.effect.sourcePlayer,target->id,target->pos,spread.effect.ability});
    }
}

void World::updateCorpsesAndSummons() {
    for (auto& c:corpses_) {
        c.left=std::max(0.f,c.left-Dt);
        if (c.entity>=0 && size_t(c.entity)<ents_.size()) ents_[c.entity].corpseLeft=c.left;
    }
    std::erase_if(corpses_,[](const auto& c){return c.left<=0;});
    for (auto& e:ents_) {
        if (!e.alive || !e.raised) continue;
        float cost=e.summonRiceUpkeep*Dt;
        e.summonLeft=std::max(0.f,e.summonLeft-Dt);
        const auto* master=get(e.masterUnit);
        if (e.owner<0 || size_t(e.owner)>=players_.size() || !master || master->owner!=e.owner ||
            e.summonLeft<=0 || players_[e.owner].rice<cost) {
            events.push_back({Event::SummonExpired,e.owner,e.id,e.pos,e.type});
            killed(e,-1);
        } else players_[e.owner].rice-=cost;
    }
}

void World::updateSweeps() {
    for (auto& s:sweeps_) {
        Vec2 previous=s.pos, delta=sub(s.destination,previous);
        float distance=len(delta), travel=std::min(distance,s.speed*Dt);
        if (distance>1e-5f) s.pos=add(previous,mul(delta,travel/distance));
        Vec2 segment=sub(s.pos,previous);
        float length2=segment.x*segment.x+segment.y*segment.y;
        for (auto& e:ents_) {
            if (!e.alive || e.hidden || !isEnemy(s.owner,e.owner) || s.hit.contains(e.id) ||
                (e.kind==Kind::Unit ? !s.affectUnits : !s.affectBuildings)) continue;
            Vec2 relative=sub(e.pos,previous);
            float t=length2>1e-8f ? std::clamp((relative.x*segment.x+relative.y*segment.y)/length2,0.f,1.f) : 0.f;
            Vec2 nearest=add(previous,mul(segment,t));
            if (dist(nearest,e.pos)>s.radius) continue;
            s.hit.insert(e.id);
            const Vec2 point=e.pos;
            float before=e.hp;
            damage(e,s.damage,s.damageClass,s.owner,s.source);
            if (e.alive) {
                knockback(e,nearest,previous,s.knockback);
                if (e.kind==Kind::Building)
                    e.fire=std::min(1.f,e.fire+s.fire*cat_.building(e.type).flammability);
            }
            events.push_back({Event::SweepHit,s.owner,e.id,point,s.ability,before-e.hp,segment});
        }
        s.left=std::max(0.f,s.left-Dt);
        if (distance<=travel+.0001f) s.left=0;
    }
    std::erase_if(sweeps_,[](const auto& s){return s.left<=0;});
}

void World::updateZones() {
    for (size_t i=0;i<zones_.size();) {
        auto& z=zones_[i];
        z.left-=Dt;
        z.tickAccum+=Dt;
        if (z.tickAccum>=0.5f) {
            z.tickAccum-=0.5f;
            for (auto& e : ents_) {
                if (!e.alive || e.hidden || e.owner<0) continue;
                if (dist(e.pos,z.pos)>z.radius) continue;
                if (z.payload[0]>=0 || z.payload[1]>=0) {
                    for (int ab:z.payload) {
                        auto it=cat_.abilities.find(ab);
                        if (!e.alive || it==cat_.abilities.end()) continue;
                        const auto& a=it->second;
                        bool enemy=isEnemy(z.owner,e.owner);
                        if ((enemy ? !a.affectEnemies : !a.affectAllies) ||
                            (e.kind==Kind::Unit ? !a.affectUnits : !a.affectBuildings)) continue;
                        // Periodic direct values are per second, while timed modifiers refresh
                        // only within this field. A zone never recurses into another cast.
                        Ability pulse=a;
                        if (!pulse.dot) pulse.damage*=.5f;
                        if (!pulse.healOverTime) pulse.healthPercent*=.5f;
                        pulse.duration=std::min(std::max(.55f,pulse.duration),std::max(.55f,z.left+.5f));
                        applyEffectTo(e,pulse,z.owner);
                    }
                    continue;
                }
                if (!isEnemy(z.owner,e.owner)) continue;
                if (z.dps>0) damage(e,z.dps*0.5f,z.damageClass,z.owner,-1);
                if (z.burns && e.kind==Kind::Building) e.fire=std::min(1.f,e.fire+0.08f);
                if (z.slows && e.kind==Kind::Unit) {
                    StatusEffect sf; sf.ability=z.ability; sf.left=1.f; sf.moveMult=0.55f; sf.sourcePlayer=z.owner;
                    auto it=std::find_if(e.effects.begin(),e.effects.end(),[&](const auto& ef){return ef.ability==sf.ability;});
                    if (it==e.effects.end()) e.effects.push_back(sf); else *it=sf;
                }
            }
        }
        if (z.left<=0) { zones_[i]=zones_.back(); zones_.pop_back(); }
        else ++i;
    }
}

void World::spawnPeasants() {
    const auto& rules=*cat_.rules;
    for (auto& p : players_) {
        if (!p.alive) continue;
        int huts=count(p.id,-2,true);
        if (!huts) continue;
        p.spawnLeft-=int(Dt*1000);
        if (p.spawnLeft>0) continue;
        int pop=population(p.id);
        if (pop<cap(p.id)) {
            std::vector<int> list;
            for (auto& e : ents_) if (e.alive && e.complete && e.owner==p.id && e.kind==Kind::Building && cat_.building(e.type).hut) list.push_back(e.id);
            int hutId=list[random()%list.size()];
            const auto& hut=ents_[hutId];
            Vec2 door=edgeTowards(hut,hut.rally);
            int id=spawnUnit(p.id,rules.peasants.at(p.clan),door);
            auto& u=ents_[id];
            if (ents_[hutId].rallySet) applyRally(u,ents_[hutId]);
            else {
                u.goal=grid_.nearestOpen(ents_[hutId].rally);
                if (dist(u.pos,u.goal)>1) u.order=Order::Move;
            }
            ++pop;
        }
        int ms=rules.spawnMilliseconds(p.clan,pop,cap(p.id),huts);
        p.spawnLeft=ms<0 ? 1000 : ms;
    }
}

float World::speedOf(const Entity& u) const {
    const auto& k=cat_.unit(u.type);
    float s=(u.run && !u.exhausted ? k.run : k.walk)*k.ground[size_t(ground(u.pos))];
    if (u.mounted) s*=k.mountSpeed;
    s*=techValue(u.owner,u.type,Tech::Speed);
    if (u.mounted && cat_.horseTrainedType>=0) s*=techValue(u.owner,cat_.horseTrainedType,Tech::Speed);
    for (const auto& ef : u.effects) {
        if (ef.stunned) return 0;
        s*=ef.moveMult;
    }
    if (!u.path.empty() && u.step<u.path.size() && !techValue(u.owner,u.type,Tech::IgnoreSlopes)) {
        Vec2 to=u.path[u.step], d=sub(to,u.pos);
        float l=len(d);
        if (l>.01f) {
            Vec2 ahead=add(u.pos,mul(d,std::min(1.f,1/l)));
            float rise=map_.floor(ahead.x,ahead.y)-u.z;
            if (rise>.25f) s*=k.up; else if (rise<-.25f) s*=k.down;
        }
    }
    if (u.abilityOn && u.ability>=0 && cat_.abilities.contains(u.ability) && cat_.abilities.at(u.ability).immobile) return 0;
    return s;
}

void World::setPath(Entity& u,Vec2 to) {
    u.path=grid_.path(u.pos,to);
    u.step=0; u.goal=to; u.repath=TickHz*2;
}

void World::moveUnit(Entity& u,float speed) {
    if (u.step>=u.path.size()) return;
    float left=speed*Dt;
    Vec2 before=u.pos;
    while (left>0 && u.step<u.path.size()) {
        Vec2 d=sub(u.path[u.step],u.pos);
        float l=len(d);
        if (l<=left) { u.pos=u.path[u.step]; ++u.step; left-=l; continue; }
        Vec2 next=add(u.pos,mul(d,left/l));
        if (!grid_.clear(u.pos,next) && (grid_.open(u.pos) || !grid_.open(next))) {
            // Slide along one axis around a grazed corner before replanning.
            Vec2 alongX{next.x,u.pos.y}, alongY{u.pos.x,next.y};
            if (std::abs(d.x)>=std::abs(d.y) && grid_.clear(u.pos,alongX)) next=alongX;
            else if (grid_.clear(u.pos,alongY)) next=alongY;
            else if (grid_.clear(u.pos,alongX)) next=alongX;
            else { u.path.clear(); break; }
        }
        const Vec2 moved=sub(next,u.pos);
        if (len(moved)>.001f) u.facing=std::atan2(moved.y,moved.x);
        u.pos=next; left=0;
    }
    u.z=map_.floor(u.pos.x,u.pos.y);
    // Charge is earned by real running displacement, not merely a Run toggle.
    if (u.mounted && u.run && !u.exhausted && (u.order==Order::Attack || u.order==Order::AttackMove)) {
        const auto& k=cat_.unit(u.type);
        const Vec2 travelDelta=sub(u.pos,before); const float traveled=len(travelDelta);
        if (traveled>.001f && k.melee.valid()) {
            u.chargeTravel=std::min(k.chargeDistance*2.f,u.chargeTravel+traveled); u.chargeLeft=.65f;
            if (u.chargeTravel>=k.chargeDistance*.65f && k.trampleDamage>0) {
                for (auto& target:ents_) {
                    if (!target.alive || target.hidden || target.kind!=Kind::Unit || !isEnemy(u.owner,target.owner) ||
                        target.id==u.target || target.garrisonedIn>=0 || u.trampled.contains(target.id)) continue;
                    Vec2 rel=sub(target.pos,before);
                    float t=std::clamp((rel.x*travelDelta.x+rel.y*travelDelta.y)/(traveled*traveled),0.f,1.f);
                    Vec2 at=add(before,mul(travelDelta,t));
                    if (dist(at,target.pos)>radius(target)+1.f) continue;
                    u.trampled.insert(target.id);
                    float hp=target.hp; Vec2 pos=target.pos;
                    damage(target,k.trampleDamage,0,u.owner,u.id);
                    if (target.hp<hp) {
                        knockback(target,at,before,.45f);
                        events.push_back({Event::Trample,u.owner,target.id,pos,0,hp-target.hp,mul(travelDelta,1.f/traveled)});
                    }
                }
            }
        }
    } else if (u.chargeTravel>0) resetCharge(u);
    u.anim=u.mounted ? (u.run && !u.exhausted ? Anim::MntRun : Anim::MntWalk)
                     : (u.run && !u.exhausted ? Anim::Run : Anim::Walk);
    if (!u.mounted && cat_.unit(u.type).peasant) {
        if (u.carryWater>0) u.anim=Anim::WaterWalk;
        else if (u.carryRice>0) u.anim=Anim::RiceWalk;
    }
    // Stuck detection: repeated low progress triggers a repath, then gives up.
    if (dist(before,u.pos)<speed*Dt*.2f) ++u.stuck; else u.stuck=std::max(0,u.stuck-1);
    // Birds rise from forests when troops move through them.
    if (ground(u.pos)==Ground::Forest && ground(before)!=Ground::Forest)
        events.push_back({Event::Birds,u.owner,u.id,u.pos});
}

bool World::travel(Entity& u,Vec2 to,float reach) {
    if (dist(u.pos,to)<=reach) { u.path.clear(); return true; }
    if (u.path.empty() || u.step>=u.path.size() || dist(u.goal,to)>1.f || --u.repath<=0 || u.stuck>TickHz) {
        if (u.stuck>TickHz*4) { u.stuck=0; u.path.clear(); return true; }  // unreachable: give up cleanly
        if (u.stuck>TickHz) u.stuck+=TickHz/2;
        setPath(u,to);
        if (u.path.empty()) return true;
        // An unreachable goal ends at the closest open cell: standing there counts as arrival.
        if (dist(u.pos,u.path.back())<.5f) { u.path.clear(); return true; }
    }
    moveUnit(u,speedOf(u));
    return false;
}
bool World::approach(Entity& u,Vec2 to,float reach) {
    // travel() deliberately lets a move order finish at a partial path. Work,
    // training and healing must never treat that partial path as proximity.
    if (dist(u.pos,to)<=reach) { u.path.clear(); return true; }
    if (u.path.empty() && dist(u.goal,to)<.5f && u.repath>0) { --u.repath; return false; }
    if (travel(u,to,reach) && dist(u.pos,to)>reach) {
        u.goal=to; u.repath=TickHz*2; return false;
    }
    return dist(u.pos,to)<=reach;
}

const Weapon& World::weaponFor(const Entity& u,float d) const {
    const auto& k=cat_.unit(u.type);
    if (u.abilityOn && u.ability>=0) {
        const auto& a=cat_.abilities.at(u.ability);
        if (a.setWeapon>=0 && swapped_.type==a.setWeapon) return swapped_;
    }
    if (k.missile.valid() && (d>=k.missile.minRange || !k.melee.valid())) return k.missile;
    return k.melee.valid() ? k.melee : k.missile;
}

float World::multiplier(const Entity& a,const Entity& t,const Weapon& w) const {
    float m=1;
    int dc=std::clamp(w.damageClass,0,5);
    if (w.damageClass>=0) {
        float arm=t.kind==Kind::Unit ? cat_.unit(t.type).armor[dc] : cat_.building(t.type).armor[dc];
        if (t.kind==Kind::Unit) {
            for (const auto& ef : t.effects) arm+=ef.armorDelta[dc];
            static constexpr Tech armor[]={Tech::Blunt,Tech::Slash,Tech::Explosive,Tech::Fire,Tech::Magic,Tech::Pierce};
            arm*=techValue(t.owner,t.type,armor[dc]);
            arm=std::clamp(arm,0.15f,3.f);
        }
        m*=arm;
    }
    float az=a.z+(a.mounted ? 1.f : 0.f)+(a.garrisonedIn>=0 ? 5.f : 0.f);
    float dz=az-t.z;
    if (dz>w.heightDiff) m*=w.down;        // striking downhill: high-ground bonus
    else if (-dz>w.heightDiff) m*=w.up;    // striking uphill
    for (const auto& ef : a.effects) m*=ef.damageMult;
    if (a.kind==Kind::Unit) {
        const auto& k=cat_.unit(a.type);
        if (k.numOwnedWolves>0) {
            int nearby=0;
            for (const auto& p:ents_) if (p.alive && !p.hidden && p.companion && p.masterUnit==a.id &&
                    p.owner==a.owner && dist(p.pos,a.pos)<=k.companionRange) ++nearby;
            m*=1.f+k.companionBonus*std::min(k.numOwnedWolves,nearby);
        }
        if (a.companion) if (const auto* master=get(a.masterUnit); master && master->owner==a.owner && !master->hidden) {
            const auto& mk=cat_.unit(master->type);
            if (dist(a.pos,master->pos)<=mk.companionRange) m*=1.f+mk.companionBonus;
        }
    }
    if (t.kind==Kind::Building) m*=w.siege;
    else {
        Vec2 approach=sub(a.pos,t.pos);
        float distance=len(approach);
        if (distance>1e-4f) {
            float alignment=(approach.x*std::cos(t.facing)+approach.y*std::sin(t.facing))/distance;
            // 90-degree rear cone, two 90-degree side cones, and front cone.
            if (alignment<-.70710678f) m*=1.30f;
            else if (alignment<.70710678f) m*=1.15f;
        }
    }
    return m;
}

void World::attack(Entity& u,Entity& t) {
    if (!isEnemy(u.owner,t.owner)) {
        u.target=-1; u.path.clear();
        if (u.order==Order::Attack) { u.order=Order::Idle; u.guardReturning=u.stance==Stance::Guard; }
        return;
    }
    if (std::any_of(u.effects.begin(),u.effects.end(),[](const auto& ef){return ef.disarmed || ef.stunned;})) {
        u.anim=u.mounted ? Anim::MntIdle : Anim::Idle;
        u.path.clear(); return;
    }
    float d=gap(*this,u,t);
    auto ability=u.abilityOn && u.ability>=0 ? &cat_.abilities.at(u.ability) : nullptr;
    if (ability && ability->setWeapon>=0 && swapped_.type!=ability->setWeapon) swapped_=cat_.weapon(ability->setWeapon);
    const Weapon w=researchedWeapon(u,weaponFor(u,d));
    if (!w.valid()) { u.order=Order::Idle; return; }
    float reach=std::max(.4f,w.maxRange);
    // Range to a building is measured to its footprint edge (gap). Blocked navigation cells
    // round the footprint out to whole 1 u cells, so the closest standing point can be up to
    // about one cell beyond the edge: melee units get that much slack against buildings.
    bool building=t.kind==Kind::Building;
    float slack=building && w.cls!=2 ? Grid::cell*1.25f : 0.f;
    if (d>reach+slack+.15f) {
        if (u.stance==Stance::StandGround) { u.target=-1; return; }
        Vec2 at=building ? edgeTowards(t,u.pos) : t.pos;
        // Walk right up to the approach point for buildings; stopping reach*0.8 short of it left
        // short-reach melee units (0.5 u swords) standing just outside range without swinging.
        if (travel(u,at,building ? (w.cls==2 ? reach*.8f+.6f : .3f) : reach*.8f+radius(u)+radius(t)) &&
            gap(*this,u,t)>reach+slack+1.f) {
            u.ignore=t.id; u.ignoreUntil=seconds()+8; u.target=-1;
            if (u.order==Order::Attack) { u.order=Order::Idle; u.guardReturning=u.stance==Stance::Guard; }
        }
        return;
    }
    u.path.clear();
    u.facing=std::atan2(t.pos.y-u.pos.y,t.pos.x-u.pos.x);
    if (u.cooldown>0) return;
    u.cooldown=w.recovery;
    u.anim=u.mounted ? (w.cls==2 ? Anim::MntMissile : Anim::MntMelee) : (w.cls==2 ? Anim::Missile : Anim::Melee); u.animTime=0;
    if (ability && ability->setWeapon==w.type) {
        float cost=techValue(u.owner,u.type,Tech::StaminaCost,ability->type);
        u.stamina-=ability->staminaCost*cost;
        if (ability->autoOff || u.stamina<ability->staminaMin*cost) u.abilityOn=false;
        if (ability->charges>0) {
            u.charges=--u.abilityCharges[u.ability];
            if (u.charges<=0) u.abilityOn=false;
        }
    }
    events.push_back({Event::Attack,u.owner,u.id,u.pos,w.type});
    if (w.cls==2 || w.cls==0) {
        float flight=w.cls==0 ? 0.f : std::max(.05f,dist(u.pos,t.pos)/w.projectileSpeed);
        launchProjectile(u,t,w,flight);
    } else {
        const auto& k=cat_.unit(u.type);
        bool charge=u.mounted && u.chargeTravel>=k.chargeDistance && u.chargeLeft>0;
        Weapon strike=w;
        if (charge) strike.damage*=1.f+k.chargeBonus;
        const float hp=t.hp; const Vec2 point=t.pos;
        impact(u,t.id,point,strike,strike.aoe>0);
        if (charge) {
            if (t.hp<hp) {
                knockback(t,u.pos,u.pos,.7f);
                events.push_back({Event::Charge,u.owner,t.id,point,w.type,hp-t.hp});
            }
            resetCharge(u);
        }
    }
}

void World::knockback(Entity& target,Vec2 at,Vec2 fallback,float strength) {
    if (!target.alive || target.kind!=Kind::Unit || target.garrisonedIn>=0 || strength<=0) return;
    Vec2 away=sub(target.pos,at);
    if (len(away)<1e-4f) away=sub(at,fallback);
    if (len(away)<1e-4f) away={1,0};
    away=mul(away,1.f/len(away));
    float remaining=2.5f*strength;
    while (remaining>0) {
        float step=std::min(.2f,remaining); Vec2 next=add(target.pos,mul(away,step));
        if (!grid_.clear(target.pos,next)) break;
        target.pos=next; remaining-=step;
    }
    target.z=map_.floor(target.pos.x,target.pos.y);
    target.stagger=std::max(target.stagger,.45f*strength);
    target.path.clear(); target.repath=0;
}

void World::impact(const Entity& source,int target,Vec2 at,const Weapon& w,bool splash) {
    auto hit=[&](Entity& e,float falloff) {
        const float before=e.hp;
        const Vec2 point=e.pos;
        damage(e,w.damage*multiplier(source,e,w)*falloff,w.damageClass,source.owner,source.id);
        if (e.hp>=before) return;
        if (e.alive && e.kind==Kind::Unit && w.poisonDamage>0 && w.poisonSeconds>0) {
            StatusEffect poison; poison.ability=-2-w.type; poison.left=w.poisonSeconds;
            poison.dotDps=w.poisonDamage*falloff/w.poisonSeconds; poison.sourcePlayer=source.owner;
            std::erase_if(e.effects,[&](const auto& ef){return ef.ability==poison.ability && ef.sourcePlayer==source.owner;});
            e.effects.push_back(poison);
        }
        Vec2 direction=sub(point,splash ? at : source.pos);
        if (len(direction)<1e-4f) direction=sub(point,source.pos);
        direction=len(direction)>1e-4f ? mul(direction,1.f/len(direction)) : Vec2{1,0};
        events.push_back({Event::Hit,source.owner,e.id,point,w.type,before-e.hp,direction});
        float impulse=splash ? falloff : 0.f;
        for (const auto& effect:source.effects) impulse=std::max(impulse,effect.hitKnockback*falloff);
        if (impulse>0) knockback(e,at,source.pos,impulse);
        if (w.fire>0 && e.kind==Kind::Building && e.alive)
            e.fire=std::min(1.f,e.fire+w.fire/100.f*cat_.building(e.type).flammability*falloff);
    };
    if (splash) {
        for (auto& e : ents_) {
            if (!e.alive || e.hidden || !isEnemy(source.owner,e.owner)) continue;
            float d=e.kind==Kind::Building ? std::max(0.f,dist(e.pos,at)-radius(e)) : dist(e.pos,at);
            if (d<=w.aoe) hit(e,1.f-.5f*d/w.aoe);
        }
        events.push_back({Event::Explosion,source.owner,target,at,int(w.aoe*100)});
    } else if (auto* e=get(target); e && !e->hidden && isEnemy(source.owner,e->owner)) hit(*e,1.f);
}

Vec3 World::projectileAim(const Entity& e) const {
    float height=e.kind==Kind::Building ? cat_.building(e.type).bodyHeight : cat_.unit(e.type).bodyHeight;
    if (e.kind==Kind::Unit && e.mounted) height+=.85f;
    return {e.pos.x,e.pos.y,e.z+height};
}
void World::launchProjectile(const Entity& source,const Entity& target,const Weapon& weapon,float flight) {
    float height=std::max(cat_.unit(source.type).releaseHeight,weapon.launchHeight)+(source.mounted ? .85f : 0.f);
    Vec3 from{source.pos.x,source.pos.y,source.z+height};
    shots_.push_back({source.owner,source.id,target.id,weapon,from,projectileAim(target),0,flight,source.z});
}
void World::updateProjectiles() {
    for (size_t i=0;i<shots_.size();) {
        auto& s=shots_[i];
        s.time+=Dt;
        auto* t=get(s.target);
        if (t && s.weapon.homing && !t->hidden) s.to=projectileAim(*t);
        if (s.time<s.flight) { ++i; continue; }
        Vec2 at{s.to.x,s.to.y};
        if (s.source>=0 && size_t(s.source)<ents_.size()) {
            // The launch position determines attack direction, even if the firer moved or died.
            Entity source=ents_[s.source]; source.pos={s.from.x,s.from.y}; source.owner=s.owner;
            source.z=s.sourceGroundZ;
            if (s.weapon.aoe>0) impact(source,s.target,at,s.weapon,true);
            else if (t && !t->hidden && (t->kind==Kind::Building || dist(t->pos,at)<radius(*t)+.6f)) {
                float avoidance=t->kind==Kind::Unit ? techValue(t->owner,t->type,Tech::MissileAvoidance) : 1.f;
                if (avoidance<=1 || random()%1000>=std::min(900.f,(avoidance-1)*100.f)) impact(source,s.target,at,s.weapon,false);
            }
        }
        shots_[i]=shots_.back(); shots_.pop_back();
    }
}

void World::damage(Entity& t,float amount,int damageClass,int sourcePlayer,int sourceEntity,bool allowLink) {
    if (!t.alive || amount<=0 || t.invincible) return;
    if (t.kind==Kind::Unit && t.abilityOn && t.ability>=0 && cat_.abilities.at(t.ability).invulnerable) return;
    for (const auto& ef : t.effects) if (ef.invulnerable) return;
    if (sourceEntity>=0 && isEnemy(t.owner,sourcePlayer)) {
        float reduction=0;
        for (auto& ef:t.effects) if (ef.reactiveArmor>0 && ef.left>0) {
            if (ef.reactiveLeft>0) reduction=std::max(reduction,ef.reactiveArmor);
            else {
                ef.reactiveLeft=std::min(ef.left,ef.reactiveDuration);
                events.push_back({Event::Armor,t.owner,t.id,t.pos,ef.ability});
            }
        }
        amount*=1.f-std::clamp(reduction,0.f,.9f);
    }
    if (allowLink) for (const auto& ef:t.effects) {
        if (ef.left<=0 || ef.shareDamage<=0) continue;
        auto* linked=get(ef.linkTarget);
        if (!linked || linked->id==t.id || linked->hidden || linked->invincible ||
            isEnemy(t.owner,linked->owner) || dist(t.pos,linked->pos)>ef.linkRange ||
            std::any_of(linked->effects.begin(),linked->effects.end(),[](const auto& x){return x.invulnerable;})) continue;
        float redirected=amount*std::clamp(ef.shareDamage,0.f,1.f);
        amount-=redirected;
        damage(*linked,redirected,damageClass,sourcePlayer,sourceEntity,false);
        events.push_back({Event::Link,t.owner,linked->id,linked->pos,ef.ability,redirected});
        break;
    }
    if (amount<=0) return;
    // Mounted horse absorbs a portion of incoming damage before dismounting.
    if (t.kind==Kind::Unit && t.mounted && t.horseHp>0) {
        float absorbed=std::min(t.horseHp,amount*0.5f);
        t.horseHp-=absorbed; amount-=absorbed;
        if (t.horseHp<=0) { t.mounted=false; t.horseHp=0; resetCharge(t); t.anim=Anim::Idle; events.push_back({Event::Mount,t.owner,t.id,t.pos,0}); }
    }
    if (t.owner>=0 && amount>0 && (sourcePlayer<0 || isEnemy(t.owner,sourcePlayer)))
        events.push_back({Event::Damage,t.owner,t.id,t.pos,sourcePlayer,std::min(t.hp,amount)});
    t.hp-=amount; t.lastHit=seconds();
    const auto& w=cat_.rules->world;
    float ratio=float(w.number("DamageToYinYangRatio"));
    if (sourcePlayer>=0) award(sourcePlayer,amount*ratio);
    if (t.owner>=0 && t.kind==Kind::Unit) award(t.owner,amount*ratio*float(w.number("ReceivedDamageYYMultiplier")));
    if (t.kind==Kind::Building && t.complete && t.hp<=t.maxHp*.5f) t.buildingStage=BuildingStage::Damaged;
    // Facing responds to a successful blow, after the directional bonus is calculated.
    if (t.kind==Kind::Unit) if (auto* src=get(sourceEntity); src && src->id!=t.id && isEnemy(t.owner,src->owner))
        t.facing=std::atan2(src->pos.y-t.pos.y,src->pos.x-t.pos.x);
    // Units under attack answer back unless passive or busy constructing.
    if (t.kind==Kind::Unit && sourceEntity>=0 && t.order!=Order::Attack && t.stance!=Stance::Passive && !t.force) {
        auto* src=get(sourceEntity);
        if (src && !t.guardReturning && cat_.unit(t.type).attacks && (!cat_.unit(t.type).peasant || gap(*this,t,*src)<3)) {
            if (t.order!=Order::Build && t.order!=Order::Enter) {
                if (t.order!=Order::Patrol && t.order!=Order::AttackMove) t.order=Order::Attack;
                t.target=src->id; t.path.clear();
            }
        }
    }
    if (t.hp<=0) killed(t,sourcePlayer);
}

void World::award(int player,float score) {
    if (player<0) return;
    auto& p=players_[player];
    const auto& w=cat_.rules->world;
    int maxPoints=w.integer("MaximumYinYangPoints");
    float lo=float(w.number("YinYangScoreToPointMin")), hi=float(w.number("YinYangScoreToPointMax"));
    p.score+=score;
    while (p.points<maxPoints) {
        float need=lo+(hi-lo)*float(p.points)/float(std::max(1,maxPoints));
        if (p.score<need) break;
        p.score-=need; ++p.points;
    }
    if (p.points>=maxPoints) p.score=std::min(p.score,hi);
}

void World::killed(Entity& e,int byPlayer) {
    e.alive=false; e.hp=0;
    events.push_back({Event::Died,e.owner,e.id,e.pos,e.type});
    if (byPlayer>=0) ++players_[byPlayer].kills;
    if (e.owner>=0) ++players_[e.owner].losses;
    if (e.kind==Kind::Unit) {
        e.corpseLeft=!e.hidden && !e.raised && cat_.unit(e.type).organic ? CorpseLifetime : 0.f;
        if (e.corpseLeft>0) corpses_.push_back({e.id,e.owner,e.type,e.pos,e.z,e.facing,e.corpseLeft});
        award(byPlayer,float(cat_.unit(e.type).deathYY));
        for (auto& r : rice_) if (r.user==e.id) r.user=-1;
    } else {
        e.buildingStage=BuildingStage::Destruction; e.stageLeft=cat_.building(e.type).destroyTime;
        block(e,false);
        for (auto& r:rice_) if (r.field==e.id) { r.active=false; r.stock=0; r.user=-1; }
        auto release=[&](int id,bool fallDamage) {
            if (auto* u=get(id)) {
                u->hidden=false; u->garrisonedIn=-1;
                u->pos=edgeTowards(e,e.rally); u->z=map_.floor(u->pos.x,u->pos.y); u->order=Order::Idle;
                if (fallDamage) damage(*u,20.f,0,-1,-1);
            }
        };
        for (int id : e.queue) release(id,false);
        for (int id : e.garrison) release(id,cat_.building(e.type).watchtower);
        if (e.training>=0) release(e.training,false);
        e.queue.clear(); e.garrison.clear(); e.training=-1;
    }
}

void World::checkVictory() {
    std::set<int> teams;
    for (auto& p : players_) {
        if (!p.alive) continue;
        bool any=false;
        for (auto& e : ents_) if (e.alive && e.owner==p.id) { any=true; break; }
        if (!any) { p.alive=false; events.push_back({Event::Defeat,p.id,-1,p.start}); continue; }
        teams.insert(p.team);
    }
    if (teams.size()<=1) {
        finished_=true;
        winner_=-1; winningTeam_=-1;
        for (auto& p : players_) if (p.alive) { winner_=p.id; winningTeam_=p.team; break; }
    }
}

void World::finishCampaign(int winningTeam) {
    if (finished_) return;
    finished_=true; winningTeam_=winningTeam; winner_=-1;
    for (const auto& p:players_) if (p.team==winningTeam) { winner_=p.id; break; }
}

void World::missionFog(int player,Vec2 center,float radius,bool reveal) {
    require(player>=0 && size_t(player)<players_.size() && map_.tryFloor(center.x,center.y) &&
            std::isfinite(radius) && radius>0 && radius<=512,"Invalid mission fog region");
    std::erase_if(missionFog_,[&](const auto& f){return f.player==player && f.center.x==center.x && f.center.y==center.y && f.radius==radius;});
    require(missionFog_.size()<128,"Too many mission fog overrides");
    missionFog_.push_back({player,center,radius,reveal});
    applyMissionFog();
}

void World::applyMissionFog() {
    for (const auto& f:missionFog_) {
        int cx=int(f.center.x/Map::tileSize), cy=int(f.center.y/Map::tileSize), r=int(f.radius/Map::tileSize)+1;
        for (int y=std::max(0,cy-r);y<=std::min(fogH_-1,cy+r);++y)
            for (int x=std::max(0,cx-r);x<=std::min(fogW_-1,cx+r);++x) {
                float dx=(x+.5f)*Map::tileSize-f.center.x, dy=(y+.5f)*Map::tileSize-f.center.y;
                if (dx*dx+dy*dy<=f.radius*f.radius) fog_[f.player][size_t(y)*fogW_+x]=f.reveal ? 2 : 0;
            }
    }
}

bool World::transferMissionEntity(int id,int owner) {
    auto* e=get(id);
    if (!e || e->hidden || owner<0 || size_t(owner)>=players_.size() ||
        e->training>=0 || !e->queue.empty() || !e->garrison.empty() || e->masterUnit>=0) return false;
    if (e->kind==Kind::Unit && e->owner>=0) issue({Command::Stop,e->owner,{id}});
    e=get(id); int oldOwner=e->owner; e->owner=owner; e->target=-1; e->order=Order::Idle; e->job=Resource::None;
    if (e->kind==Kind::Unit && oldOwner!=owner) refreshResearch(*e,oldOwner);
    e->path.clear(); e->goal=e->guardPost=e->pos;
    for (auto& r:rice_) if (r.field==id) r.owner=owner;
    return true;
}

void World::updateFog() {
    if (!fogEnabled_) {
        for (auto& f : fog_) std::fill(f.begin(),f.end(),uint8_t(2));
        applyMissionFog();
        return;
    }
    for (size_t p=0;p<players_.size();++p) {
        auto& f=fog_[p];
        for (auto& c : f) if (c==2) c=1;
        for (const auto& e : ents_) {
            if (!e.alive || e.hidden || isEnemy(int(p),e.owner) || e.owner<0) continue;
            float los=e.kind==Kind::Unit ? cat_.unit(e.type).los : cat_.building(e.type).los*(e.complete ? 1.f : .5f);
            if (e.kind==Kind::Building && cat_.building(e.type).watchtower && !e.garrison.empty()) los+=6.f;
            for (const auto& ef : e.effects) los*=ef.losMult;
            // Higher viewers see a little further, capped at half again their LOS.
            int r=int(los/Map::tileSize)+1;
            int cx=int(e.pos.x/Map::tileSize), cy=int(e.pos.y/Map::tileSize);
            for (int y=std::max(0,cy-r);y<=std::min(fogH_-1,cy+r);++y)
                for (int x=std::max(0,cx-r);x<=std::min(fogW_-1,cx+r);++x) {
                    float dx=(x+.5f)*Map::tileSize-e.pos.x, dy=(y+.5f)*Map::tileSize-e.pos.y;
                    if (dx*dx+dy*dy<=los*los) f[size_t(y)*fogW_+x]=2;
                }
        }
        // Zen Arrows and vision magic zones reveal terrain for allies.
        for (const auto& z : zones_) {
            if (!z.reveals || isEnemy(int(p),z.owner)) continue;
            int r=int(z.radius/Map::tileSize)+1;
            int cx=int(z.pos.x/Map::tileSize), cy=int(z.pos.y/Map::tileSize);
            for (int y=std::max(0,cy-r);y<=std::min(fogH_-1,cy+r);++y)
                for (int x=std::max(0,cx-r);x<=std::min(fogW_-1,cx+r);++x) {
                    float dx=(x+.5f)*Map::tileSize-z.pos.x, dy=(y+.5f)*Map::tileSize-z.pos.y;
                    if (dx*dx+dy*dy<=z.radius*z.radius) f[size_t(y)*fogW_+x]=2;
                }
        }
    }
    // Startled birds reveal movement to everyone around the flock.
    for (const auto& ev : events) {
        if (ev.type!=Event::Birds) continue;
        int cx=int(ev.pos.x/Map::tileSize), cy=int(ev.pos.y/Map::tileSize);
        for (auto& f : fog_)
            for (int y=std::max(0,cy-2);y<=std::min(fogH_-1,cy+2);++y)
                for (int x=std::max(0,cx-2);x<=std::min(fogW_-1,cx+2);++x) f[size_t(y)*fogW_+x]=std::max<uint8_t>(f[size_t(y)*fogW_+x],1);
    }
    applyMissionFog();
}

int World::nearestEnemy(const Entity& u,float range) const {
    int best=-1; float bd=1e30f;
    for (const auto& e : ents_) {
        if (!e.alive || e.hidden || !isEnemy(u.owner,e.owner)) continue;
        if (e.id==u.ignore && seconds()<u.ignoreUntil) continue;
        float d=dist(u.pos,e.pos)-(e.kind==Kind::Building ? radius(e) : 0.f);
        if (d>range) continue;
        // Units before buildings, then the nearest.
        float score=d+(e.kind==Kind::Building ? 40.f : 0.f);
        if (score<bd && sees(u.owner,e)) { bd=score; best=e.id; }
    }
    return best;
}

int World::nearestDropOff(const Entity& u) const {
    int best=-1; float bd=1e30f;
    for (const auto& e : ents_) {
        if (!e.alive || e.kind!=Kind::Building || e.owner!=u.owner || !e.complete || !cat_.building(e.type).dropOff) continue;
        if (grid_.component(u.pos)!=grid_.component(edgeTowards(e,u.pos))) continue;
        float d=dist(u.pos,e.pos);
        if (d<bd) { bd=d; best=e.id; }
    }
    return best;
}

int World::findRice(const Entity& u) {
    int best=-1; float bd=1e30f;
    for (size_t i=0;i<rice_.size();++i) {
        auto& r=rice_[i];
        if (!r.active || r.stock<1000 || (r.user>=0 && r.user!=u.id && get(r.user))) continue;
        if ((r.owner>=0 && r.owner!=u.owner) || (r.unreachable>>u.owner&1)) continue;
        if (r.field>=0) { auto* f=get(r.field); if (!f || !f->complete) continue; }
        float d=dist(u.pos,r.pos)+(r.field>=0 ? -6.f : 0.f);
        if (d<bd) { bd=d; best=int(i); }
    }
    if (best>=0) rice_[best].user=u.id;
    return best;
}

std::optional<Vec2> World::waterPoint(const Entity& u) const {
    float bd=1e30f; Vec2 at=u.pos; bool found=false;
    const int component=grid_.component(u.pos);
    for (const auto& e : ents_) {
        if (!e.alive || e.kind!=Kind::Building || e.owner!=u.owner || !e.complete || !cat_.building(e.type).well) continue;
        Vec2 door=edgeTowards(e,u.pos);
        if (grid_.component(door)!=component) continue;
        if (float d=dist(u.pos,e.pos); d<bd) { bd=d; at=door; found=true; }
    }
    // Shorelines: an open cell beside deep water.
    int cx=int(u.pos.x), cy=int(u.pos.y);
    for (int r=1;r<=60 && (!found || r<bd);++r) {
        for (int y=cy-r;y<=cy+r;++y) for (int x=cx-r;x<=cx+r;++x) {
            if (std::max(std::abs(x-cx),std::abs(y-cy))!=r || !grid_.open(x,y)) continue;
            if (!(grid_.water(x+1,y) || grid_.water(x-1,y) || grid_.water(x,y+1) || grid_.water(x,y-1))) continue;
            Vec2 c{x+.5f,y+.5f};
            if (grid_.component(c)!=component) continue;
            float d=dist(u.pos,c);
            if (d>=bd) continue;
            // Spread gatherers along the shore instead of stacking on one cell.
            for (const auto& o : ents_)
                if (o.alive && o.id!=u.id && o.kind==Kind::Unit && o.node==-2 && o.owner==u.owner && dist(o.goal,c)<1.2f) d+=3.f;
            if (d<bd) { bd=d; at=c; found=true; }
        }
        if (found && r>=bd) break;
    }
    return found ? std::optional<Vec2>(at) : std::nullopt;
}
bool World::waterSource(Vec2 at,int owner) const {
    for (const auto& e:ents_) if (e.alive && e.kind==Kind::Building && e.owner==owner &&
        e.complete && cat_.building(e.type).well && dist(at,edgeTowards(e,at))<=.5f) return true;
    int x=Grid::cellOf(at.x),y=Grid::cellOf(at.y);
    return grid_.open(x,y) && (grid_.water(x+1,y)||grid_.water(x-1,y)||grid_.water(x,y+1)||grid_.water(x,y-1));
}

void World::applyEffectTo(Entity& target,const Ability& ef,int sourcePlayer) {
    StatusEffect s;
    s.ability=ef.type;
    s.left=ef.duration>0 ? ef.duration : 8.f;
    s.moveMult=ef.moveMult; s.attackMult=ef.attackMult; s.damageMult=ef.damageMult; s.losMult=ef.losMult;
    s.armorDelta=ef.armorDelta;
    s.stunned=ef.disableOrders || ef.immobile;
    s.disarmed=ef.disableAttack;
    s.concealed=ef.conceal;
    s.invulnerable=ef.invulnerable;
    s.dotDps=ef.dot ? std::max(4.f,ef.damage/std::max(1.f,s.left)) : 0.f;
    s.healPerSecond=ef.regenPerSecond+(ef.healOverTime ? target.maxHp*ef.healthPercent/(100.f*s.left) : 0.f);
    s.sourcePlayer=sourcePlayer;
    s.feral=ef.feral; s.regenMult=ef.regenMult;
    s.hitKnockback=ef.feral ? ef.knockback : 0.f;
    s.reactiveArmor=ef.reactiveArmor; s.reactiveDuration=ef.reactiveDuration;
    s.contagionRadius=ef.contagionRadius; s.contagionInterval=std::max(.1f,ef.contagionInterval); s.spreadLeft=s.contagionInterval;
    if (ef.cleanse && !isEnemy(sourcePlayer,target.owner)) {
        auto removed=std::erase_if(target.effects,harmful);
        if (removed) events.push_back({Event::Cleanse,sourcePlayer,target.id,target.pos,int(removed)});
    }
    if (ef.healthPercent>0 && !ef.healOverTime) target.hp=std::min(target.maxHp,target.hp+target.maxHp*ef.healthPercent/100.f);
    if (ef.healthPercent>0) events.push_back({Event::Heal,sourcePlayer,target.id,target.pos,ef.type});
    if (ef.staminaAdd>0 && target.kind==Kind::Unit) target.stamina=std::min(cat_.unit(target.type).stamina,target.stamina+cat_.unit(target.type).stamina*ef.staminaAdd/100.f);
    if (!ef.dot && ef.damage>0 && isEnemy(sourcePlayer,target.owner))
        damage(target,ef.damage,int(std::max(0.f,ef.damageClassIndex)),sourcePlayer,-1);
    if (target.alive && target.kind==Kind::Building && ef.fire>0 && isEnemy(sourcePlayer,target.owner))
        target.fire=std::min(1.f,target.fire+ef.fire*cat_.building(target.type).flammability);
    if (target.alive && (s.moveMult!=1 || s.attackMult!=1 || s.damageMult!=1 || s.losMult!=1 ||
        s.stunned || s.disarmed || s.concealed || s.invulnerable || s.dotDps>0 || s.healPerSecond>0 ||
        s.feral || s.regenMult!=1.f || s.reactiveArmor>0 || s.contagionRadius>0 ||
        std::any_of(s.armorDelta.begin(),s.armorDelta.end(),[](float v){ return v!=0; }))) {
        // Refresh existing effect of the same ability instead of stacking infinitely.
        auto it=std::find_if(target.effects.begin(),target.effects.end(),[&](auto& x){ return x.ability==s.ability; });
        if (it!=target.effects.end()) *it=s; else target.effects.push_back(s);
        if (s.disarmed) events.push_back({Event::Disarm,sourcePlayer,target.id,target.pos,ef.type});
        if (s.feral) events.push_back({Event::Feral,sourcePlayer,target.id,target.pos,ef.type});
        if (!isEnemy(sourcePlayer,target.owner) && ef.affectAllies &&
            (ef.damageMult>1.f || ef.moveMult>1.f || ef.regenMult>1.f || ef.healthPercent>0))
            events.push_back({Event::Blessing,sourcePlayer,target.id,target.pos,ef.type});
    }
}

void World::applyAbility(Entity& u,const Ability& a,Vec2 at,int target) {
    if (!canCastAbility(u,a.type)) return;
    auto& pl=players_[u.owner];
    Vec2 center=a.usage==2 ? at : u.pos;
    if (auto* t=get(target); t && a.usage==2) center=t->pos;
    if (!std::isfinite(center.x) || !std::isfinite(center.y) ||
        !grid_.inside(Grid::cellOf(center.x),Grid::cellOf(center.y)) ||
        (a.targetRange>0 && dist(u.pos,center)>a.targetRange)) return;
    const Ability* sub=(a.createMagic>=0 && cat_.abilities.contains(a.createMagic)) ? &cat_.abilities.at(a.createMagic) : nullptr;
    int object=a.magicObject>=0 ? a.magicObject : sub && sub->magicObject>=0 ? sub->magicObject :
        !sub ? a.createMagic : -1;
    auto magic=cat_.magicObjects.find(object);
    const MagicKind* field=magic==cat_.magicObjects.end() ? nullptr : &magic->second;
    if (field && field->maxPerPlayer>0 && std::count_if(zones_.begin(),zones_.end(),[&](const auto& z){
            return z.owner==u.owner && z.magicType==object;})>=field->maxPerPlayer) return;
    Entity* partner=a.shareDamage>0 ? get(target) : nullptr;
    if (a.shareDamage>0 && (!partner || partner->id==u.id || partner->hidden || partner->kind!=Kind::Unit ||
        partner->owner<0 || isEnemy(u.owner,partner->owner) ||
        dist(u.pos,partner->pos)>std::max({2.f,a.range,a.targetRange}))) return;
    int corpse=-1;
    if (a.consumeCorpse) {
        if (a.createUnit<0 || !cat_.units.contains(a.createUnit)) return;
        float best=std::max(.5f,a.range);
        for (const auto& e : corpses_) if (e.left>0) {
            float distance=dist(e.pos,center);
            if (distance<=best) { corpse=e.entity; best=distance; }
        }
        if (corpse<0) return;
        center=ents_[corpse].pos;
    }
    // Validate the requested creation before deducting anything.
    if (a.createUnit>=0) {
        if (!cat_.units.contains(a.createUnit)) return;
        int owned=0;
        for (const auto& e : ents_) if (e.alive && e.kind==Kind::Unit && e.owner==u.owner && e.type==a.createUnit && e.masterUnit==u.id) ++owned;
        if ((a.maxCreated>0 && owned>=a.maxCreated) || population(u.owner)>=cap(u.owner)+2) return;
    }
    pl.rice-=float(std::max(0,a.riceCost)); pl.water-=float(std::max(0,a.waterCost)); pl.points-=int(std::max(0.f,a.yinyangCost));
    u.stamina-=std::max(0.f,a.staminaCost)*techValue(u.owner,u.type,Tech::StaminaCost,a.type);
    if (a.charges>0) u.charges=--u.abilityCharges[a.type];
    if (a.createUnit>=0 && cat_.units.contains(a.createUnit)) {
        const int uid=u.id, owner=u.owner;
        u.anim=Anim::Special; u.animTime=0;
        if (corpse>=0) {
            ents_[corpse].corpseLeft=0;
            std::erase_if(corpses_,[&](const auto& c){return c.entity==corpse;});
        }
        int sid=spawnUnit(owner,a.createUnit,add(center,{1.2f,0.4f}));
        ents_[sid].masterUnit=uid;
        if (corpse>=0 || a.summonLifetime>0) {
            ents_[sid].raised=true;
            ents_[sid].summonLeft=a.summonLifetime>0 ? a.summonLifetime : CorpseLifetime;
            ents_[sid].summonRiceUpkeep=a.summonRiceUpkeep>0 ? a.summonRiceUpkeep : corpse>=0 ? .25f : 0.f;
        }
        events.push_back({Event::Summon,owner,sid,ents_[sid].pos,a.createUnit});
        events.push_back({Event::Magic,owner,uid,center,a.type});
        if (corpse>=0) events.push_back({Event::Raise,owner,sid,center,a.type});
        if (a.killSelf) if (auto* source=get(uid)) killed(*source,-1);
        return;
    }
    if (partner) {
        auto attach=[&](Entity& e,int linked) {
            StatusEffect effect; effect.ability=a.type; effect.sourcePlayer=u.owner;
            effect.left=a.duration>0 ? a.duration : 8.f;
            effect.linkTarget=linked; effect.shareDamage=a.shareDamage;
            effect.linkRange=std::max({2.f,a.range,a.targetRange});
            std::erase_if(e.effects,[&](const auto& ef){return ef.ability==a.type;});
            e.effects.push_back(effect);
        };
        attach(u,partner->id); attach(*partner,u.id);
        events.push_back({Event::Link,u.owner,partner->id,partner->pos,a.type});
        u.anim=Anim::Special; u.animTime=0;
        return;
    }
    // A self effect is independent of area spells targeting allies or enemies.
    if (!a.affectEnemies && !a.affectAllies) {
        applyEffectTo(u,a,u.owner);
    }
    // Area / targeted effect and direct damage or healing.
    float rad=std::max(a.range>0 ? a.range : 5.f, 2.f);
    std::set<int> affectedOwners;
    for (auto& e : ents_) {
        if (!e.alive || e.hidden || (e.kind==Kind::Building ? !a.affectBuildings : !a.affectUnits)) continue;
        if (dist(e.pos,center)>rad) continue;
        bool enemy=isEnemy(u.owner,e.owner);
        if ((enemy && a.affectEnemies) || (!enemy && e.owner>=0 && a.affectAllies)) {
            applyEffectTo(e,a,u.owner);
            if (sub && !field && e.alive) applyEffectTo(e,*sub,u.owner);
            if (enemy) {
                affectedOwners.insert(e.owner);
                float impulse=a.knockback>0 ? a.knockback : a.killSelf && a.damage>0 ? 1.f : 0.f;
                if (e.alive && impulse>0) knockback(e,center,u.pos,impulse*std::max(.25f,1.f-dist(e.pos,center)/rad));
            }
        }
    }
    if (a.companionHowl) {
        for (auto& e:ents_) if (e.alive && e.companion && e.masterUnit==u.id && e.owner==u.owner &&
            dist(e.pos,u.pos)<=cat_.unit(u.type).companionRange) {
            Ability howl=a; howl.damage=0; howl.dot=false; howl.healthPercent=0;
            howl.duration=a.duration>0 ? a.duration : 5.f; howl.damageMult=std::max(1.2f,a.damageMult);
            howl.affectAllies=true; applyEffectTo(e,howl,u.owner);
        }
    }
    for (int owner:affectedOwners) {
        auto& enemy=players_[owner];
        float rice=std::max(0.f,std::min({a.stealRice,enemy.rice,float(riceCap(u.owner))-pl.rice}));
        float water=std::max(0.f,std::min({a.stealWater,enemy.water,float(waterCap(u.owner))-pl.water}));
        pl.rice+=rice; enemy.rice-=rice; pl.water+=water; enemy.water-=water;
        int refund=0;
        if (a.removeEnemyUpgrade && !enemy.techniques.empty()) {
            auto it=cat_.techniques.find(*enemy.techniques.begin());
            if (it!=cat_.techniques.end()) {
                const auto& k=it->second;
                enemy.techniques.erase(it->first);
                for (auto& e:ents_) if (e.alive && e.owner==owner && e.kind==Kind::Unit) refreshResearch(e,owner,&k,-1);
                refund=int(std::floor(k.yinyang*a.upgradeRefund));
                pl.points=std::min(cat_.rules->world.integer("MaximumYinYangPoints"),pl.points+refund);
            }
        }
        if (rice+water>0 || refund>0)
            events.push_back({Event::Steal,u.owner,u.id,center,a.type,rice+water+float(refund)});
    }
    // Spawn persistent magic zone for MagicObject abilities (Burning Tar, Caltrops, Mines, Zen Arrow, Smoke, Poison).
    if (field || sub) {
        MagicZone z;
        z.owner=u.owner; z.magicType=field ? object : a.magicObject; z.ability=a.type;
        z.pos=center; z.radius=std::clamp(rad*.5f,3.f,9.f);
        z.left=sub && sub->duration>0 ? sub->duration : 10.f;
        z.dps=(a.damage>0 && !a.dot ? a.damage*.25f : (sub && sub->damage>0 && !sub->dot ? sub->damage*.2f : 0.f));
        z.reveals=a.revealStealth || (!a.affectEnemies && a.usage==2);
        z.slows=a.affectEnemies && (sub && sub->moveMult<1.f);
        z.burns=(a.damageClassIndex==3);
        if (field) {
            z.payload=field->abilities; z.radius=field->radius; z.left=field->duration;
            z.visualEffect=field->effect; z.dps=0; z.slows=z.burns=false;
        } else if (sub) z.payload={sub->type,-1};
        auto classify=[&](const Ability& effect) {
            if (effect.revealStealth) z.reveals=true;
            if (effect.fire>0 || effect.damageClassIndex==3) z.style=ZoneStyle::Fire;
            else if (effect.dot) z.style=ZoneStyle::Poison;
            else if (effect.moveMult<1.f || effect.disableAttack) z.style=ZoneStyle::Frost;
            else if (effect.affectAllies && (effect.healthPercent>0 || effect.damageMult>1.f || effect.regenMult>1.f)) z.style=ZoneStyle::Blessing;
            else if (effect.damage>0) z.style=ZoneStyle::Shock;
            else if (effect.revealStealth && z.style==ZoneStyle::Aura) z.style=ZoneStyle::Reveal;
        };
        classify(a);
        for (int ab:z.payload) if (cat_.abilities.contains(ab)) classify(cat_.abilities.at(ab));
        zones_.push_back(z);
    }
    events.push_back({Event::Magic,u.owner,u.id,center,a.type});
    if (a.toggle && !a.autoOff && u.alive) u.abilityOn=true;
    if (a.killSelf && u.alive) {
        events.push_back({Event::Sacrifice,u.owner,u.id,center,a.type,a.damage});
        killed(u,-1);
    }
    else { u.anim=Anim::Special; u.animTime=0; }
}

void World::updateBuildingStages() {
    // Take the sources from the start of the tick, so spread is independent of
    // entity storage order and a newly ignited building cannot chain instantly.
    std::vector<int> burning;
    for (auto& b : ents_) {
        if (b.kind!=Kind::Building) continue;
        if (!b.alive) {
            if (b.buildingStage==BuildingStage::Removed) continue;
            b.stageLeft=std::max(0.f,b.stageLeft-Dt);
            if (b.buildingStage==BuildingStage::Destruction && b.stageLeft<=0) {
                b.buildingStage=BuildingStage::Ruins; b.stageLeft=8.f;
            } else if (b.buildingStage==BuildingStage::Ruins) {
                b.fire=std::max(0.f,b.fire-.12f*Dt);
                if (b.stageLeft<=0) { b.buildingStage=BuildingStage::Removed; b.fire=0; }
            }
        } else {
            b.buildingStage=!b.complete ? BuildingStage::Construction : b.hp<=b.maxHp*.5f ? BuildingStage::Damaged : BuildingStage::Idle;
        }
        if (b.fire>=.65f && b.buildingStage!=BuildingStage::Removed) burning.push_back(b.id);
    }
    for (int id : burning) {
        const auto& from=ents_[id]; const auto& fk=cat_.building(from.type);
        for (auto& b : ents_) {
            if (!b.alive || b.kind!=Kind::Building || b.id==id || b.fire>=1) continue;
            const auto& k=cat_.building(b.type);
            float dx=std::max({from.pos.x+fk.lo.x-b.pos.x-k.hi.x,b.pos.x+k.lo.x-from.pos.x-fk.hi.x,0.f});
            float dy=std::max({from.pos.y+fk.lo.y-b.pos.y-k.hi.y,b.pos.y+k.lo.y-from.pos.y-fk.hi.y,0.f});
            if (dx*dx+dy*dy>2.25f) continue;
            bool wasCold=b.fire<=.01f;
            b.fire=std::min(1.f,b.fire+.20f*from.fire*k.flammability*Dt);
            if (wasCold && b.fire>.01f) events.push_back({Event::Ignite,b.owner,b.id,b.pos,b.type});
        }
    }
}

void World::castDock(Entity& b,const BuildingKind& k) {
    if (!dockReady(b)) return;
    const int owner=b.owner, bid=b.id;
    const bool spawn=k.dockSpawn>=0 && cat_.units.contains(k.dockSpawn);
    const auto it=cat_.abilities.find(k.dockAbility);
    if (!spawn && (it==cat_.abilities.end() || !b.dockAimed)) return;
    const Vec2 aim=b.dockAimed ? b.dockTarget : b.rally;
    const Vec2 at=edgeTowards(b,aim);
    if (it!=cat_.abilities.end()) {
        const auto& a=it->second;
        auto& p=players_[owner];
        p.rice-=float(std::max(0,a.riceCost)); p.water-=float(std::max(0,a.waterCost));
        p.points-=int(std::max(0.f,a.yinyangCost));
        if (!spawn) {
            Sweep s; s.owner=owner; s.source=bid; s.ability=a.type;
            s.pos=at; s.destination=aim; s.radius=std::clamp(a.range,1.f,8.f);
            s.speed=12.f; s.damage=a.damage; s.knockback=a.knockback>0 ? a.knockback : .65f;
            s.fire=a.fire; s.left=std::max(Dt,dist(at,aim)/s.speed+Dt);
            s.damageClass=int(std::max(0.f,a.damageClassIndex)); s.affectUnits=a.affectUnits; s.affectBuildings=a.affectBuildings;
            sweeps_.push_back(std::move(s));
            events.push_back({Event::SweepStarted,owner,bid,at,a.type});
        }
    }
    for (int uid:b.garrison) if (auto* u=get(uid)) {
        if (spawn) killed(*u,-1);
        else {
            u->hidden=false; u->garrisonedIn=-1; u->pos=at; u->goal=at; u->z=map_.floor(at.x,at.y);
            u->order=Order::Idle; u->path.clear();
        }
    }
    b.garrison.clear(); b.dockAimed=false; b.dockLeft=std::max(0.f,k.dockTime);
    if (spawn) {
        int nid=spawnUnit(owner,k.dockSpawn,at);
        if (ents_[bid].rallySet) applyRally(ents_[nid],ents_[bid]);
        else { ents_[nid].goal=ents_[bid].rally; ents_[nid].order=Order::Move; }
        events.push_back({Event::Summon,owner,nid,at,k.dockSpawn});
    }
}

void World::updateBuilding(Entity& b) {
    const auto& k=cat_.building(b.type);
    updateEffects(b);
    if (!b.alive) return;
    if (b.fire>0) {
        damage(b,b.fire*k.maxFire*Dt,3,-1,-1);
        if (!b.alive) return;
        if (b.fire<k.extinguish) b.fire=std::max(0.f,b.fire-.01f*Dt);
        else if (b.fire>k.consume) b.fire=std::min(1.f,b.fire+.01f*Dt);
    }
    if (!b.complete) return;
    if (produceCompanion(b,k)) return;
    // All occupants are elevated lookouts; only actual ranged weapons can fire.
    if (k.watchtower) {
        b.towerCharge=std::min(1.f,b.towerCharge+0.02f*Dt);
        for (size_t gi=0;gi<b.garrison.size();++gi) {
            auto* u=get(b.garrison[gi]);
            if (!u) continue;
            updateEffects(*u);
            if (!u->alive) continue;
            float spread=b.garrison.size()>1 ? (gi==0 ? -0.55f : 0.55f) : 0.f;
            u->pos={b.pos.x+spread,b.pos.y}; u->z=b.z+4.5f;
            u->cooldown=std::max(0.f,u->cooldown-Dt);
            u->animTime+=Dt;
            if ((u->anim==Anim::Missile || u->anim==Anim::Melee) && u->animTime>0.9f) u->anim=Anim::Idle;
            const auto& uk=cat_.unit(u->type);
            const Weapon w=researchedWeapon(*u,uk.missile);
            if (!w.valid() || u->cooldown>0 ||
                std::any_of(u->effects.begin(),u->effects.end(),[](const auto& ef){return ef.disarmed || ef.stunned;})) continue;
            float range=std::max(6.f,w.maxRange+5.f);
            int tid=nearestEnemy(*u,range);
            if (tid<0) continue;
            auto* t=get(tid);
            if (!t) continue;
            u->facing=std::atan2(t->pos.y-u->pos.y,t->pos.x-u->pos.x);
            u->anim=Anim::Missile;
            u->animTime=0;
            u->cooldown=w.recovery;
            float flight=std::max(.05f,dist(u->pos,t->pos)/w.projectileSpeed);
            launchProjectile(*u,*t,w,flight);
            events.push_back({Event::Attack,u->owner,u->id,u->pos,w.type});
        }
    }
    // Docking is independent of ordinary training. A configured unit output
    // completes automatically; a targeted sweep waits for an aim and costs.
    if (k.dockUnit>=0 && k.dockCount>0) {
        std::erase_if(b.garrison,[&](int id){const auto* u=get(id); return !u || !u->hidden || u->owner!=b.owner || u->type!=k.dockUnit;});
        if (int(b.garrison.size())<k.dockCount) {
            b.dockLeft=std::max(0.f,k.dockTime); b.dockAimed=false;
        } else {
            b.dockLeft=std::max(0.f,b.dockLeft-Dt);
            if (dockReady(b)) {
                bool spawn=k.dockSpawn>=0 && cat_.units.contains(k.dockSpawn);
                if (!spawn && !b.dockAimed && b.owner>=0 && players_[b.owner].ai) {
                    const auto& a=cat_.abilities.at(k.dockAbility);
                    int target=-1; float nearest=std::max(a.range,a.targetRange);
                    for (const auto& e:ents_) if (e.alive && !e.hidden && isEnemy(b.owner,e.owner)) {
                        float d=dist(b.pos,e.pos);
                        if (d<=nearest) { nearest=d; target=e.id; }
                    }
                    if (const auto* e=get(target)) { b.dockAimed=true; b.dockTarget=e->pos; }
                }
                if (spawn || b.dockAimed) { castDock(b,k); return; }
            }
        }
    }
    // Technique research completion.
    if (b.techResearch>=0 && (b.techLeft-=Dt)<=0) {
        if (cat_.techniques.contains(b.techResearch)) {
            const auto& tk=cat_.techniques.at(b.techResearch);
            auto& pl=players_[b.owner];
            if (pl.techniques.insert(tk.type).second)
                for (auto& e:ents_) if (e.alive && e.owner==b.owner && e.kind==Kind::Unit) refreshResearch(e,b.owner,&tk,1);
            events.push_back({Event::Gear,b.owner,b.id,b.pos,tk.type});
        }
        b.techResearch=-1;
    }
    if (b.gearResearch>=0 && (b.gearLeft-=Dt)<=0) {
        players_[b.owner].gear.insert(b.gearResearch);
        events.push_back({Event::Gear,b.owner,b.id,b.pos,b.gearResearch});
        b.gearResearch=-1;
    }
    if (!b.produce.empty() && (b.trainLeft-=Dt)<=0) {
        int type=b.produce.front(); b.produce.pop_front();
        // Stables store one trained mount; no duplicated physical horse.
        if (k.stables && type==cat_.horseTrainedType) {
            if (b.storedHorses<4) {
                ++b.storedHorses; b.stabledHealth.push_back(cat_.unit(type).hp*techValue(b.owner,type,Tech::Health));
                events.push_back({Event::Mount,b.owner,b.id,b.pos,1});
            }
            if (!b.produce.empty())
                for (auto& s : k.slots) if (s.output==b.produce.front()) b.trainLeft=trainingTime(b,s);
            return;
        }
        Vec2 at=edgeTowards(b,b.rally), rally=b.rally;
        int owner=b.owner, bid=b.id;
        int id=spawnUnit(owner,type,at);  // may reallocate: do not touch b afterwards
        auto& u=ents_[id];
        if (ents_[bid].rallySet) applyRally(u,ents_[bid]);
        else { u.goal=rally; u.order=Order::Move; }
        events.push_back({Event::Summon,owner,id,at,type});
        auto& bb=ents_[bid];
        if (!bb.produce.empty())
            for (auto& s : cat_.building(bb.type).slots) if (s.output==bb.produce.front()) bb.trainLeft=trainingTime(bb,s);
        return;
    }
    if (b.training<0 && !b.queue.empty()) startTraining(b);
    if (b.training>=0 && (b.trainLeft-=Dt)<=0) finishTraining(b);
}

void World::startTraining(Entity& b) {
    int id=b.queue.front();
    auto* u=get(id);
    if (!u) { b.queue.pop_front(); return; }
    const auto* r=cat_.rules->recipe(b.type,u->type);
    if (!r) { b.queue.pop_front(); u->hidden=false; u->pos=edgeTowards(b,b.rally); return; }
    const auto& out=cat_.unit(r->output);
    float cost=techValue(b.owner,out.type,Tech::TrainCost,b.type);
    if (!canAfford(b.owner,int(std::ceil(out.rice*cost)),int(std::ceil(out.water*cost)))) return;
    players_[b.owner].rice-=out.rice*cost; players_[b.owner].water-=out.water*cost;
    b.queue.pop_front();
    b.training=id; b.trainLeft=trainingTime(b,*r);
}

void World::finishTraining(Entity& b) {
    auto* u=get(b.training);
    b.training=-1;
    if (!u) return;
    const auto* r=cat_.rules->recipe(b.type,u->type);
    if (r) {
        const auto& out=cat_.unit(r->output);
        float health=u->hp/std::max(1.f,u->maxHp);
        u->type=r->output; u->maxHp=out.hp*techValue(b.owner,out.type,Tech::Health); u->hp=std::max(1.f,u->maxHp*std::max(health,.5f));
        u->stamina=out.stamina; u->carryRice=u->carryWater=0;
        initUnitAbilities(*u);
        events.push_back({Event::Trained,b.owner,u->id,b.pos,r->output});
    }
    u->hidden=false; u->pos=edgeTowards(b,b.rally); u->z=map_.floor(u->pos.x,u->pos.y);
    if (b.rallySet) applyRally(*u,b);
    else { u->order=Order::Move; u->goal=grid_.nearestOpen(b.rally); u->path.clear(); u->job=Resource::None; }
}

void World::applyRally(Entity& u,const Entity& b) {
    u.path.clear(); u.target=-1; u.work=0; u.node=-1;
    u.job=Resource::None; u.order=Order::Move;
    u.goal=u.orderPoint=grid_.nearestOpen(b.rally);
    if (!cat_.unit(u.type).peasant || b.rallyResource==Resource::None) return;
    u.order=Order::Gather; u.job=b.rallyResource; u.node=b.rallyNode;
    if (u.job==Resource::Water) u.goal=b.rally;
}

void World::think(Entity& u) {
    const auto& k=cat_.unit(u.type);
    updateEffects(u);
    if (!u.alive) return;
    if (u.chargeLeft>0 && (u.chargeLeft-=Dt)<=0) resetCharge(u);
    if (u.escortHandler>=0) {
        auto* handler=get(u.escortHandler);
        if (!handler || handler->owner!=u.owner || handler->order!=Order::LeadHorse || handler->target!=u.id) {
            u.escortHandler=-1; u.order=Order::Idle; u.path.clear();
        } else {
            u.animTime+=Dt; u.run=false;
            if (dist(u.pos,handler->pos)>1.5f) travel(u,handler->pos,1.3f);
            else u.anim=Anim::Idle;
            return;
        }
    }
    float atkScale=1.f;
    bool stunned=false, disarmed=false;
    for (const auto& ef : u.effects) {
        atkScale*=ef.attackMult;
        if (ef.stunned) stunned=true;
        if (ef.disarmed) disarmed=true;
    }
    u.cooldown=std::max(0.f,u.cooldown-Dt*atkScale);
    u.animTime+=Dt;
    bool moving=false;
    auto workAnim=[](Anim a) {
        return a==Anim::Harvest || a==Anim::Build || a==Anim::WaterGather ||
               a==Anim::WaterWell || a==Anim::WaterPour || a==Anim::WaterThrow;
    };
    // The order below reselects work animation on every working tick.
    // Do not continue hammering/harvesting after work completes or is canceled.
    if (k.peasant && workAnim(u.anim)) u.anim=Anim::Idle;
    auto waterAnim=[&]() {
        for (const auto& e : ents_) {
            if (e.alive && e.kind==Kind::Building && e.owner==u.owner && e.complete && cat_.building(e.type).well &&
                dist(u.pos,edgeTowards(e,u.pos))<=1.8f) return Anim::WaterWell;
        }
        return Anim::WaterGather;
    };
    // Stamina: running drains it; walking or standing restores it.
    if (u.abilityOn && u.ability>=0 && cat_.abilities.contains(u.ability)) {
        const auto& a=cat_.abilities.at(u.ability);
        u.stamina-=a.staminaDrain*Dt;
        if (a.healOverTime && a.healthPercent>0) u.hp=std::min(u.maxHp,u.hp+u.maxHp*a.healthPercent/100.f*Dt);
        if (u.stamina<=0) { u.stamina=0; u.abilityOn=false; }
    }
    // Health recovers slowly out of combat up to the unit's recovery cap.
    float regenMultiplier=techValue(u.owner,u.type,Tech::HealRate);
    for (const auto& effect:u.effects) regenMultiplier*=effect.regenMult;
    if (seconds()-u.lastHit>regenDelay && u.hp<u.maxHp*k.regenCap) u.hp=std::min(u.maxHp*k.regenCap,u.hp+k.regen*regenMultiplier*Dt);
    if (u.stagger>0) { u.stagger=std::max(0.f,u.stagger-Dt); u.anim=u.mounted ? Anim::MntIdle : Anim::Idle; return; }
    if (stunned) { u.anim=u.mounted ? Anim::MntIdle : Anim::Idle; return; }
    // A generic healer prioritizes wounded or debuffed nearby allies.
    float healCost=k.healer ? techValue(u.owner,u.type,Tech::StaminaCost) : 1.f;
    int healTicks=k.healSpell==11 ? std::max(1,int(std::round(10*techValue(u.owner,u.type,Tech::RavenRecovery)))) : 10;
    if (k.healer && u.stamina>=std::max(k.healMinimum,k.healCost)*healCost && (u.id+tick_)%healTicks==0 && (u.order==Order::Idle || u.order==Order::Move || u.order==Order::AttackMove)) {
        Entity* wounded=nullptr; float worst=0.92f;
        for (auto& e : ents_) {
            if (!e.alive || e.hidden || e.kind!=Kind::Unit || e.owner<0 || isEnemy(u.owner,e.owner) || e.id==u.id) continue;
            if (dist(u.pos,e.pos)>k.healRange) continue;
            float frac=e.hp/std::max(1.f,e.maxHp);
            if (std::any_of(e.effects.begin(),e.effects.end(),harmful)) frac-=.35f;
            if (frac<worst) { worst=frac; wounded=&e; }
        }
        if (wounded) {
            wounded->hp=std::min(wounded->maxHp,wounded->hp+18.f);
            auto removed=std::erase_if(wounded->effects,harmful);
            if (removed) events.push_back({Event::Cleanse,u.owner,wounded->id,wounded->pos,int(removed)});
            u.stamina=std::max(0.f,u.stamina-k.healCost*healCost);
            u.anim=Anim::Special; u.animTime=0;
            events.push_back({Event::Heal,u.owner,wounded->id,wounded->pos,0});
        }
    }

    auto engage=[&](float range) {
        if (!k.attacks || disarmed || u.stance==Stance::Passive || u.force) return false;
        if ((u.id+tick_)%5) return false;  // stagger acquisition
        int t=nearestEnemy(u,range);
        if (t<0) return false;
        if (k.peasant && ents_[t].kind==Kind::Building) return false;
        u.target=t; return true;
    };
    float sight=k.los;
    for (const auto& ef:u.effects) sight*=ef.losMult;
    auto resumeWork=[&] {
        u.target=-1; u.node=-1; u.path.clear(); u.work=0; u.repath=0;
        if (u.job==Resource::Irrigation) {
            float best=14.f;
            const int component=grid_.component(u.pos);
            for (size_t i=0;i<rice_.size();++i) {
                const auto& crop=rice_[i];
                if (!crop.active || (crop.owner>=0 && crop.owner!=u.owner)) continue;
                const auto* field=get(crop.field);
                const Vec2 location=field ? edgeTowards(*field,u.pos) : crop.pos;
                if (grid_.component(location)!=component) continue;
                const float distance=dist(location,u.pos)+(crop.wateredUntil>seconds()+15.f ? 4.f : 0.f);
                if (distance<best) { best=distance; u.node=int(i); }
            }
            if (u.node>=0) {
                u.goal=rice_[size_t(u.node)].pos; u.order=Order::WaterRice; return;
            }
        }
        if (u.job==Resource::Rice || u.job==Resource::Water) {
            u.goal=u.pos;
            u.order=(u.carryRice>0 || u.carryWater>0) ? Order::Deliver : Order::Gather;
        } else {
            u.job=Resource::None; u.order=Order::Idle;
        }
    };
    switch (u.order) {
    case Order::Idle: {
        if (u.stance==Stance::Guard && (u.guardReturning || dist(u.pos,u.guardPost)>1.f)) {
            moving=!travel(u,u.guardPost,.35f);
            u.guardReturning=moving;
            break;
        }
        float range=u.stance==Stance::StandGround ? std::max(researchedWeapon(u,k.melee).maxRange,researchedWeapon(u,k.missile).maxRange)+1 : k.peasant ? 3.f : sight;
        if (engage(range)) {
            u.order=Order::Attack;
            attack(u,ents_[u.target]); moving=!u.path.empty();
        }
        break;
    }
    case Order::Move:
        moving=!travel(u,u.goal,.35f);
        if (!moving) { u.order=Order::Idle; u.force=false; u.goal=u.guardPost=u.pos; }
        break;
    case Order::AttackMove:
        if (u.target<0) engage(sight*.8f);
        if (auto* t=get(u.target); t && sees(u.owner,*t)) { attack(u,*t); moving=!u.path.empty(); break; }
        u.target=-1;
        moving=!travel(u,u.orderPoint,.6f);
        if (!moving) { u.order=Order::Idle; u.guardPost=u.pos; }
        break;
    case Order::Patrol: {
        auto* t=get(u.target);
        // Disengage enemies that leave the route's local aggro range.
        if (t && (!sees(u.owner,*t) || dist(u.pos,t->pos)>sight*1.25f)) { u.target=-1; u.path.clear(); t=nullptr; }
        if (!t && engage(sight*.8f)) t=get(u.target);
        if (t) { attack(u,*t); moving=!u.path.empty(); break; }
        u.target=-1;
        Vec2 waypoint=u.patrolReturning ? u.patrolOrigin : u.orderPoint;
        moving=!travel(u,waypoint,.35f);
        if (!moving) { u.patrolReturning=!u.patrolReturning; u.path.clear(); }
        break;
    }
    case Order::Attack: {
        auto* t=get(u.target);
        float leash=std::max(4.f,sight*1.5f);
        if (!t || !sees(u.owner,*t) || (u.stance==Stance::Guard && (dist(u.pos,u.guardPost)>=leash || dist(t->pos,u.guardPost)>leash+radius(*t)))) {
            u.target=-1; u.path.clear();
            u.order=Order::Idle;
            u.guardReturning=u.stance==Stance::Guard;
            break;
        }
        attack(u,*t);
        moving=!u.path.empty();
        break;
    }
    case Order::Gather: {
        const auto& clan=cat_.rules->clans.at(players_[u.owner].clan);
        int capRice=1000*clan.integer("PeasantMaxRiceCapacity"), capWater=1000*clan.integer("PeasantMaxWaterCapacity");
        if (u.job==Resource::Rice ? u.carryRice>=capRice : u.carryWater>=capWater) { u.order=Order::Deliver; u.path.clear(); break; }
        if (u.job==Resource::Rice) {
            auto usable=[&](int node) {
                if (node<0 || size_t(node)>=rice_.size()) return false;
                const auto& r=rice_[node];
                return r.active && r.stock>0 && (r.owner<0 || r.owner==u.owner) &&
                    (r.user<0 || r.user==u.id) && (r.field<0 || (get(r.field) && get(r.field)->complete));
            };
            if (!usable(u.node)) {
                if (u.node>=0 && size_t(u.node)<rice_.size() && rice_[u.node].user==u.id) rice_[u.node].user=-1;
                u.node=findRice(u);
                if (u.node<0) { if (u.carryRice>0) u.order=Order::Deliver; break; }
            }
            auto& crop=rice_[u.node]; crop.user=u.id;
            Vec2 workAt=crop.field>=0 ? edgeTowards(*get(crop.field),u.pos) : crop.pos;
            if (!approach(u,workAt,1.2f)) {
                moving=!u.path.empty();
                if (!moving && grid_.component(u.pos)!=grid_.component(workAt)) {
                rice_[u.node].unreachable|=1u<<u.owner; rice_[u.node].user=-1; u.node=-1; break;
                }
                break;
            }
            u.anim=Anim::Harvest;
            float swing=std::max(.3f,fallbackSwing);
            if ((u.work+=Dt)>=swing) {
                u.work=0;
                int yield=crop.wateredUntil>seconds() ? (milliPerSwing*3/2) : milliPerSwing;
                int taken=std::min({yield,crop.stock,capRice-u.carryRice});
                if (taken>0) {
                    crop.stock-=taken; crop.lastHarvest=tick_; u.carryRice+=taken;
                    events.push_back({Event::Harvest,u.owner,u.id,u.pos,1});
                }
            }
        } else {
            if (u.node!=-2 || !waterSource(u.goal,u.owner)) {
                if (tick_%TickHz!=uint64_t(u.id)%TickHz) break;
                auto point=waterPoint(u);
                if (!point) { u.node=-1; break; }
                u.goal=*point; u.node=-2; u.path.clear(); u.repath=0;
            }
            if (!approach(u,u.goal,1.4f)) { moving=!u.path.empty(); break; }
            u.anim=waterAnim();
            if ((u.work+=Dt)>=fallbackSwing) { u.work=0; u.carryWater=std::min(capWater,u.carryWater+milliPerSwing);
                events.push_back({Event::Harvest,u.owner,u.id,u.pos,2}); }
        }
        break;
    }
    case Order::Deliver: {
        int drop=nearestDropOff(u);
        if (drop<0) break; // retain cargo and resume when a drop-off is rebuilt
        if (!approach(u,edgeTowards(ents_[drop],u.pos),1.2f)) { moving=!u.path.empty(); break; }
        auto& p=players_[u.owner];
        p.rice=std::min(float(riceCap(u.owner)),p.rice+u.carryRice/1000.f);
        p.water=std::min(float(waterCap(u.owner)),p.water+u.carryWater/1000.f);
        u.carryRice=u.carryWater=0;
        u.order=Order::Gather;
        if (u.job==Resource::Water) u.node=-1;
        break;
    }
    case Order::Build: case Order::Repair: {
        auto* b=get(u.target);
        if (!b || (u.order==Order::Build && b->complete) || (u.order==Order::Repair && b->hp>=b->maxHp)) {
            resumeWork(); break;
        }
        if (!approach(u,edgeTowards(*b,u.pos),1.2f)) { moving=!u.path.empty(); break; }
        u.facing=std::atan2(b->pos.y-u.pos.y,b->pos.x-u.pos.x);
        u.anim=Anim::Build;
        const auto& bk=cat_.building(b->type);
        if (u.order==Order::Build) {
            b->progress+=Dt/bk.buildTime;
            b->hp=std::min(b->maxHp,b->hp+b->maxHp*.9f*Dt/bk.buildTime);
            if (b->progress>=1) {
                b->progress=1; b->complete=true; b->buildingStage=b->hp<=b->maxHp*.5f ? BuildingStage::Damaged : BuildingStage::Idle;
                events.push_back({Event::Built,b->owner,b->id,b->pos,b->type});
            }
        } else {
            b->hp=std::min(b->maxHp,b->hp+b->maxHp*float(cat_.rules->world.number("BuildingRepairMult"))*Dt/bk.buildTime);
        }
        break;
    }
    case Order::Extinguish: {
        auto* b=get(u.target);
        if (!b || b->fire<=0) { resumeWork(); break; }
        const auto& clan=cat_.rules->clans.at(players_[u.owner].clan);
        int capWater=1000*clan.integer("PeasantMaxWaterCapacity");
        if (u.carryWater<=0) {
            if (u.node!=-2 || !waterSource(u.goal,u.owner)) {
                if (tick_%TickHz!=uint64_t(u.id)%TickHz) break;
                auto point=waterPoint(u);
                if (!point) { u.node=-1; break; }
                u.goal=*point; u.node=-2; u.path.clear(); u.repath=0;
            }
            if (!approach(u,u.goal,1.4f)) { moving=!u.path.empty(); break; }
            u.anim=waterAnim();
            if ((u.work+=Dt)>=fallbackSwing) {
                u.work=0; u.carryWater=std::min(capWater,u.carryWater+milliPerSwing*2);
                events.push_back({Event::Harvest,u.owner,u.id,u.pos,2});
                if (u.carryWater>=std::min(capWater,milliPerSwing*2)) { u.node=-1; u.path.clear(); }
            }
            break;
        }
        if (!approach(u,edgeTowards(*b,u.pos),1.2f)) { moving=!u.path.empty(); break; }
        u.facing=std::atan2(b->pos.y-u.pos.y,b->pos.x-u.pos.x);
        u.anim=Anim::WaterThrow;
        // MilliwaterPerFireUnit milliwater douses one hundredth of the fire.
        int per=std::max(1,cat_.rules->world.integer("MilliwaterPerFireUnit"));
        int pour=std::min(u.carryWater,per*4);
        u.carryWater-=pour; b->fire=std::max(0.f,b->fire-.01f*float(pour)/float(per));
        events.push_back({Event::Harvest,u.owner,u.id,b->pos,3});
        break;
    }
    case Order::WaterRice: {
        if (u.node<0 || size_t(u.node)>=rice_.size() || !rice_[u.node].active ||
            (rice_[u.node].owner>=0 && rice_[u.node].owner!=u.owner)) { u.order=Order::Idle; break; }
        const auto& clan=cat_.rules->clans.at(players_[u.owner].clan);
        int capWater=std::max(milliPerSwing,1000*clan.integer("PeasantMaxWaterCapacity"));
        if (u.carryWater<milliPerSwing) {
            // Fetch a full bucket of water from nearest Well or water shoreline first, keeping target rice node.
            if (!waterSource(u.goal,u.owner)) {
                if (tick_%TickHz!=uint64_t(u.id)%TickHz) break;
                auto wp=waterPoint(u);
                if (!wp) break;
                u.goal=*wp; u.path.clear(); u.repath=0;
            }
            if (!approach(u,u.goal,1.5f)) { moving=!u.path.empty(); break; }
            u.anim=waterAnim();
            if ((u.work+=Dt)>=fallbackSwing) {
                u.work=0; u.carryWater=std::min(capWater,u.carryWater+milliPerSwing*2);
                events.push_back({Event::Harvest,u.owner,u.id,u.pos,2});
                if (u.carryWater>=capWater) u.path.clear();
            }
            break;
        }
        Vec2 rpos=rice_[size_t(u.node)].pos;
        if (!approach(u,rpos,1.5f)) { moving=!u.path.empty(); break; }
        u.facing=std::atan2(rpos.y-u.pos.y,rpos.x-u.pos.x);
        u.anim=Anim::WaterPour;
        if ((u.work+=Dt)>=0.8f) {
            u.work=0;
            u.carryWater=std::max(0,u.carryWater-milliPerSwing);
            // Irrigate this rice plant and nearby crops within 4.0 units for 45 seconds (+50% harvest yield).
            for (auto& r : rice_) {
                if (r.active && (r.owner<0 || r.owner==u.owner) && dist(r.pos,rpos)<=4.0f) r.wateredUntil=seconds()+45.f;
            }
            events.push_back({Event::Harvest,u.owner,u.id,rpos,3});
            // Find next nearest dry rice plant within 14 units; otherwise cycle back to water again.
            int nextNode=-1; float best=14.f;
            for (size_t i=0;i<rice_.size();++i) {
                if (!rice_[i].active || (rice_[i].owner>=0 && rice_[i].owner!=u.owner)) continue;
                if (rice_[i].wateredUntil>seconds()+15.f) continue;
                float d=dist(rpos,rice_[i].pos);
                if (d<best) { best=d; nextNode=int(i); }
            }
            if (nextNode>=0) { u.node=nextNode; u.path.clear(); }
        }
        break;
    }
    case Order::Enter: {
        auto* b=get(u.target);
        if (!b || !b->complete || b->owner!=u.owner) { u.order=Order::Idle; break; }
        if (!approach(u,edgeTowards(*b,u.pos),1.2f)) { moving=!u.path.empty(); break; }
        const auto& bk=cat_.building(b->type);
        if (bk.dockUnit>=0 && u.type==bk.dockUnit && int(b->garrison.size())<bk.dockCount) {
            u.hidden=true; u.order=Order::Idle; u.path.clear();
            b->garrison.push_back(u.id);
            if (int(b->garrison.size())==bk.dockCount) b->dockLeft=std::max(0.f,bk.dockTime);
            break;
        }
        if (!cat_.rules->recipe(b->type,u.type)) { u.order=Order::Idle; break; }
        for (auto& r : rice_) if (r.user==u.id) r.user=-1;
        u.hidden=true; u.order=Order::Idle; u.path.clear();
        b->queue.push_back(u.id);
        break;
    }
    case Order::TameHorse: {
        auto* h=get(u.target);
        if (!h || h->type!=cat_.horseWildType || h->owner>=0 || !cat_.units.contains(cat_.horseTrainedType)) { u.order=Order::Idle; break; }
        if (!travel(u,h->pos,1.6f) || dist(u.pos,h->pos)>1.8f) { moving=true; u.work=0; break; }
        u.anim=Anim::Harvest;
        if ((u.work+=Dt)>=2.5f || techValue(u.owner,u.type,Tech::CatchHorse)) {
            u.work=0;
            h->owner=u.owner; h->type=cat_.horseTrainedType; h->maxHp=cat_.unit(h->type).hp*techValue(h->owner,h->type,Tech::Health);
            h->hp=std::min(h->hp,h->maxHp); h->path.clear(); h->order=Order::Idle; h->run=false;
            u.escortStable=nearestStable(u);
            if (u.escortStable>=0) { h->escortHandler=u.id; u.order=Order::LeadHorse; }
            else { u.order=Order::Idle; u.target=-1; }
            events.push_back({Event::Mount,u.owner,u.id,u.pos,1});
        }
        break;
    }
    case Order::LeadHorse: {
        auto* h=get(u.target);
        if (!h || h->owner!=u.owner || h->escortHandler!=u.id) { u.order=Order::Idle; break; }
        auto* b=get(u.escortStable);
        if (!b || !b->complete || b->owner!=u.owner || b->storedHorses+int(b->produce.size())>=4) {
            u.escortStable=nearestStable(u); b=get(u.escortStable);
        }
        if (!b) { h->escortHandler=-1; u.order=Order::Idle; u.target=-1; break; }
        Vec2 door=edgeTowards(*b,u.pos);
        // Let the horse catch up before continuing the escort.
        if (dist(u.pos,h->pos)<3.f) moving=!travel(u,door,.8f);
        if (dist(u.pos,door)<=1.5f && dist(h->pos,door)<=2.5f) {
            ++b->storedHorses; b->stabledHealth.push_back(h->hp);
            h->alive=false; h->escortHandler=-1;
            events.push_back({Event::Mount,u.owner,b->id,b->pos,1});
            u.order=Order::Idle; u.target=-1; u.escortStable=-1;
        }
        break;
    }
    case Order::MountHorse: {
        auto* t=get(u.target);
        if (!t || t->owner!=u.owner || t->hidden || u.mounted || k.mountType<0) { u.order=Order::Idle; break; }
        Vec2 at=t->kind==Kind::Building ? edgeTowards(*t,u.pos) : t->pos;
        if (!travel(u,at,1.6f)) { moving=true; break; }
        if (dist(u.pos,at)>2.f) { u.order=Order::Idle; break; }
        if (t->kind==Kind::Building && t->complete && cat_.building(t->type).stables && t->storedHorses>0 && cat_.units.contains(cat_.horseTrainedType)) {
            t->storedHorses--;
            u.mounted=true; u.horseHp=t->stabledHealth.empty() ? cat_.unit(cat_.horseTrainedType).hp : t->stabledHealth.front();
            if (!t->stabledHealth.empty()) t->stabledHealth.pop_front();
            u.abilityOn=false; resetCharge(u);
            events.push_back({Event::Mount,u.owner,u.id,u.pos,1});
        } else if (t->kind==Kind::Unit && t->escortHandler<0 && t->type==cat_.horseTrainedType) {
            t->alive=false;
            u.mounted=true; u.horseHp=t->hp; u.abilityOn=false; resetCharge(u);
            events.push_back({Event::Mount,u.owner,u.id,u.pos,1});
        }
        u.order=Order::Idle; u.target=-1;
        break;
    }
    case Order::Garrison: {
        auto* b=get(u.target);
        if (!b || !b->complete || b->owner!=u.owner || !cat_.building(b->type).watchtower || b->garrison.size()>=2) { u.order=Order::Idle; break; }
        if (!approach(u,edgeTowards(*b,u.pos),1.2f)) { moving=!u.path.empty(); break; }
        u.hidden=true; u.garrisonedIn=b->id; u.order=Order::Idle; u.path.clear();
        b->garrison.push_back(u.id);
        events.push_back({Event::Garrison,u.owner,b->id,b->pos,1});
        break;
    }
    case Order::Heal: {
        auto* t=get(u.target);
        if (!t || t->hp>=t->maxHp) { u.order=Order::Idle; break; }
        if (!approach(u,t->pos,k.healRange)) { moving=!u.path.empty(); break; }
        if (u.stamina>=k.healMinimum*healCost) {
            t->hp=std::min(t->maxHp,t->hp+22.f*Dt);
            u.stamina=std::max(0.f,u.stamina-k.healCost*healCost*Dt);
            u.anim=Anim::Special;
        }
        break;
    }
    }
    if (moving && u.run && !u.exhausted) {
        float drain=techValue(u.owner,u.type,Tech::RunCost);
        if (u.mounted && cat_.horseTrainedType>=0) drain*=techValue(u.owner,cat_.horseTrainedType,Tech::RunCost);
        u.stamina-=k.runDrain*drain*Dt;
        if (u.stamina<=0) { u.stamina=0; u.exhausted=true; }
    } else {
        float rec=k.recovery*techValue(u.owner,u.type,Tech::StaminaRate);
        float maximum=k.stamina*techValue(u.owner,u.type,Tech::Stamina);
        u.stamina=std::min(maximum,u.stamina+rec*Dt);
        if (u.exhausted && u.stamina>=maximum*exhaustedUntil) u.exhausted=false;
    }
    bool busyAnim=u.anim==Anim::Melee || u.anim==Anim::Missile || u.anim==Anim::MntMelee || u.anim==Anim::MntMissile ||
                  workAnim(u.anim) || u.anim==Anim::Special;
    if (!moving && !busyAnim) {
        u.anim=u.mounted ? Anim::MntIdle : Anim::Idle;
        if (!u.mounted && k.peasant) {
            if (u.carryWater>0) u.anim=Anim::WaterIdle;
            else if (u.carryRice>0) u.anim=Anim::RiceIdle;
        }
    }
    if ((u.anim==Anim::Melee || u.anim==Anim::Missile || u.anim==Anim::MntMelee || u.anim==Anim::MntMissile || u.anim==Anim::Special) && u.animTime>.9f)
        u.anim=u.mounted ? Anim::MntIdle : Anim::Idle;
    if (!moving && (u.order==Order::Idle || u.order==Order::Attack) && u.anim==Anim::Harvest) u.anim=u.mounted ? Anim::MntIdle : Anim::Idle;
}
}
