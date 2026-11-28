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
}

std::vector<Vec2> startPositions(const Map& map,size_t players) {
    auto starts=map.starts;
    std::sort(starts.begin(),starts.end(),[](auto& a,auto& b){ return a.slot<b.slot; });
    std::vector<Vec2> out;
    for (auto& s : starts) out.push_back({s.p.x,s.p.y});
    float w=(map.width-1)*Map::tileSize, h=(map.height-1)*Map::tileSize;
    const Vec2 corners[]={{w*.2f,h*.2f},{w*.8f,h*.8f},{w*.8f,h*.2f},{w*.2f,h*.8f}};
    for (size_t i=out.size();i<players;++i) out.push_back(corners[i%4]);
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
    : cat_(catalog), map_(map), rng_(setup.seed ? setup.seed : 1) {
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
    auto starts=startPositions(map,setup.players.size());
    const auto& rules=*cat_.rules;
    for (size_t i=0;i<setup.players.size();++i) {
        Player p; p.id=int(i); p.clan=setup.players[i].first; p.ai=setup.players[i].second; p.team=int(i);
        const auto& clan=rules.clans.at(p.clan);
        p.name=p.clan==0?"Dragon":p.clan==2?"Lotus":p.clan==3?"Serpent":"Wolf";
        p.rice=float(clan.integer("InitialRiceDefault")); p.water=float(clan.integer("InitialWaterDefault"));
        p.start=grid_.nearestOpen(starts[i],20);
        players_.push_back(p);
        if (cap_<=0) cap_=setup.cap>0 ? setup.cap : clan.integer("NormalUnitCap");
    }
    fog_.assign(players_.size(),std::vector<uint8_t>(size_t(fogW_)*fogH_,0));
    for (const auto& r : map.rice) rice_.push_back({{r.position.x,r.position.y}});
    for (auto& p : players_) {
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
    events.clear();
    updateFog();
}

uint32_t World::random() { rng_^=rng_<<13; rng_^=rng_>>17; rng_^=rng_<<5; return rng_; }

int World::spawnUnit(int player,int type,Vec2 at) {
    const auto& k=cat_.unit(type);
    Entity e; e.id=int(ents_.size()); e.owner=player; e.type=type; e.kind=Kind::Unit;
    e.pos=grid_.nearestOpen(at); e.goal=e.pos; e.z=map_.floor(e.pos.x,e.pos.y);
    e.hp=e.maxHp=k.hp; e.stamina=k.stamina; e.facing=float(random()%628)/100.f;
    for (int g : k.gear) if (cat_.gear.contains(g)) { e.ability=cat_.gear.at(g).ability; break; }
    if (e.ability>=0 && cat_.abilities.contains(e.ability)) e.charges=cat_.abilities.at(e.ability).charges;
    ents_.push_back(std::move(e));
    events.push_back({Event::Spawn,player,ents_.back().id,ents_.back().pos,type});
    return ents_.back().id;
}

int World::placeBuilding(int player,int type,Vec2 at,bool complete) {
    const auto& k=cat_.building(type);
    Entity e; e.id=int(ents_.size()); e.owner=player; e.type=type; e.kind=Kind::Building;
    e.pos=at; e.z=map_.floor(at.x,at.y); e.maxHp=k.hp;
    e.complete=complete; e.progress=complete ? 1.f : 0.f; e.hp=complete ? k.hp : k.hp*.1f;
    e.rally=add(at,{k.hi.x+2,k.lo.y-2});
    ents_.push_back(std::move(e));
    block(ents_.back(),true);
    if (k.riceField) for (int i=0;i<4;++i)
        rice_.push_back({add(at,{(i&1?.5f:-.5f)*(k.hi.x-k.lo.x)*.5f,(i&2?.5f:-.5f)*(k.hi.y-k.lo.y)*.5f}),player,ents_.back().id});
    return ents_.back().id;
}

void World::block(const Entity& b,bool on) {
    const auto& k=cat_.building(b.type);
    grid_.addBlock(add(b.pos,k.lo),add(b.pos,k.hi),on ? 1 : -1);
}

bool World::canPlace(int player,int type,Vec2 at) const {
    if (!cat_.buildings.contains(type)) return false;
    const auto& k=cat_.building(type);
    Vec2 lo=add(at,k.lo), hi=add(at,k.hi);
    float z=map_.floor(at.x,at.y);
    for (float y=std::floor(lo.y)-1;y<=hi.y+1;y+=1) for (float x=std::floor(lo.x)-1;x<=hi.x+1;x+=1) {
        int cx=int(x/Grid::cell), cy=int(y/Grid::cell);
        if (!grid_.open(cx,cy)) return false;
        if (std::abs(map_.floor(x+.5f,y+.5f)-z)>2.2f) return false;
    }
    for (const auto& r : rice_) if (r.pos.x>lo.x-1 && r.pos.x<hi.x+1 && r.pos.y>lo.y-1 && r.pos.y<hi.y+1) return false;
    for (const auto& e : ents_)
        if (e.alive && e.kind==Kind::Unit && !e.hidden && e.owner!=player && e.pos.x>lo.x && e.pos.x<hi.x && e.pos.y>lo.y && e.pos.y<hi.y)
            return false;
    if (player>=0 && k.unique && count(player,type,false)>0) return false;
    return true;
}

bool World::canAfford(int player,int rice,int water) const {
    return players_[player].rice>=rice && players_[player].water>=water;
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
    for (const auto& e : ents_) if (e.alive && e.complete && e.owner==player && cat_.building(e.type).symbol.ends_with("_TOWNSQUARE")) ++squares;
    return std::min(c.integer("MaxRiceDefault"),c.integer("InitialRiceCapacity")+huts*c.integer("RiceCapacityPerHut")+squares*c.integer("TownSquareRiceCapacity"));
}
int World::waterCap(int player) const {
    const auto& c=cat_.rules->clans.at(players_[player].clan);
    int huts=count(player,-2,true);
    int squares=0;
    for (const auto& e : ents_) if (e.alive && e.complete && e.owner==player && cat_.building(e.type).symbol.ends_with("_TOWNSQUARE")) ++squares;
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

bool World::visible(int player,Vec2 p) const {
    int x=tileOf(p.x), y=tileOf(p.y);
    if (x<0 || y<0 || x>=fogW_ || y>=fogH_) return false;
    return fog_[player][size_t(y)*fogW_+x]==2;
}
bool World::explored(int player,Vec2 p) const {
    int x=tileOf(p.x), y=tileOf(p.y);
    if (x<0 || y<0 || x>=fogW_ || y>=fogH_) return false;
    return fog_[player][size_t(y)*fogW_+x]>=1;
}
bool World::sees(int player,const Entity& e) const {
    if (!e.alive || e.hidden) return false;
    if (!isEnemy(player,e.owner)) return true;
    if (e.kind==Kind::Building) return explored(player,e.pos);
    if (!visible(player,e.pos)) return false;
    if (ground(e.pos)!=Ground::Forest || e.lastHit>seconds()-2) return true;
    // Forest concealment: a viewer must be within LOS times LOSForestMult.
    for (const auto& v : ents_) {
        if (!v.alive || v.hidden || v.kind!=Kind::Unit || isEnemy(player,v.owner)) continue;
        const auto& k=cat_.unit(v.type);
        if (dist(v.pos,e.pos)<=k.los*k.losForest) return true;
    }
    return false;
}

bool World::gearReady(const Entity& u) const {
    if (u.kind!=Kind::Unit || u.ability<0) return false;
    for (int g : cat_.unit(u.type).gear)
        if (cat_.gear.contains(g) && cat_.gear.at(g).ability==u.ability && players_[u.owner].gear.contains(g)) return true;
    return false;
}

// ---------------------------------------------------------------- commands
void World::issue(const Command& c) {
    if (c.player<0 || size_t(c.player)>=players_.size() || !players_[c.player].alive) return;
    auto& pl=players_[c.player];
    auto mine=[&](int id) -> Entity* { auto* e=get(id); return e && e->owner==c.player ? e : nullptr; };
    // Group moves fan out on a square formation around the goal.
    std::vector<Entity*> group;
    for (int id : c.units) if (auto* e=mine(id); e && e->kind==Kind::Unit && !e->hidden) group.push_back(e);
    std::sort(group.begin(),group.end(),[](auto* a,auto* b){ return a->id<b->id; });
    auto slot=[&](size_t i) {
        int side=int(std::ceil(std::sqrt(float(group.size()))));
        float spacing=1.4f;
        float ox=(float(int(i)%side)-(side-1)*.5f)*spacing, oy=(float(int(i)/side)-(side-1)*.5f)*spacing;
        return grid_.nearestOpen(add(c.point,{ox,oy}),6);
    };
    auto reset=[&](Entity& u) { u.target=-1; u.node=-1; u.path.clear(); u.stuck=0; u.repath=0; u.force=false; };
    switch (c.type) {
    case Command::Move: case Command::AttackMove:
        for (size_t i=0;i<group.size();++i) {
            auto& u=*group[i];
            if (u.order==Order::Gather || u.order==Order::Deliver) for (auto& r : rice_) if (r.user==u.id) r.user=-1;
            reset(u); u.order=c.type==Command::Move ? Order::Move : Order::AttackMove;
            u.goal=slot(i); u.force=c.force; u.job=Resource::None;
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
            for (int id : c.units) if (auto* e=mine(id); e && e->kind==Kind::Unit) group.push_back(e);
        }
        for (auto* u : group) if (cat_.unit(u->type).peasant) { reset(*u); u->order=Order::Build; u->target=site; u->job=Resource::None; }
        break;
    }
    case Command::Repair: case Command::Extinguish: {
        auto* b=get(c.target);
        if (!b || b->kind!=Kind::Building || isEnemy(c.player,b->owner)) break;
        for (auto* u : group) if (cat_.unit(u->type).peasant) {
            reset(*u); u->target=b->id; u->job=Resource::None;
            u->order=c.type==Command::Repair ? (b->complete ? Order::Repair : Order::Build) : Order::Extinguish;
        }
        break;
    }
    case Command::Enter: {
        auto* b=get(c.target);
        if (!b || b->kind!=Kind::Building || b->owner!=c.player) break;
        for (auto* u : group) if (cat_.rules->recipe(b->type,u->type)) { reset(*u); u->order=Order::Enter; u->target=b->id; u->job=Resource::None; }
        break;
    }
    case Command::CallPeasant: {
        auto* b=get(c.target);
        if (!b || b->kind!=Kind::Building || b->owner!=c.player || !b->complete) break;
        Entity* best=nullptr; float bestScore=1e30f;
        for (auto& e : ents_) {
            if (!e.alive || e.hidden || e.owner!=c.player || e.kind!=Kind::Unit || !cat_.rules->recipe(b->type,e.type)) continue;
            if (e.order==Order::Enter || e.order==Order::Build) continue;
            float score=dist(e.pos,b->pos)+(e.order==Order::Idle ? 0.f : 1000.f);
            if (score<bestScore) { bestScore=score; best=&e; }
        }
        if (best) {
            for (auto& r : rice_) if (r.user==best->id) r.user=-1;
            reset(*best); best->order=Order::Enter; best->target=b->id; best->job=Resource::None;
        }
        break;
    }
    case Command::Stop:
        for (auto* u : group) { for (auto& r : rice_) if (r.user==u->id) r.user=-1; reset(*u); u->order=Order::Idle; u->job=Resource::None; u->goal=u->pos; }
        break;
    case Command::SetStance:
        for (auto* u : group) { u->stance=Stance(std::clamp(c.value,0,3)); if (u->stance==Stance::Guard) u->goal=u->pos; }
        break;
    case Command::SetRun:
        for (auto* u : group) if (!u->exhausted) u->run=c.flag;
        break;
    case Command::BuyGear: {
        auto* b=get(c.target);
        if (!cat_.gear.contains(c.value) || !b || b->owner!=c.player || !b->complete || b->gearResearch>=0) break;
        const auto& g=cat_.gear.at(c.value);
        if (g.building!=b->type || pl.gear.contains(g.type) || !canAfford(c.player,g.rice,g.water)) break;
        pl.rice-=float(g.rice); pl.water-=float(g.water);
        b->gearResearch=g.type; b->gearLeft=g.seconds;
        break;
    }
    case Command::ToggleAbility:
        for (auto* u : group) {
            if (!gearReady(*u)) continue;
            const auto& a=cat_.abilities.at(u->ability);
            if (a.toggle) u->abilityOn=!u->abilityOn && u->stamina>=a.staminaMin;
            else applyAbility(*u,a,u->pos,-1);
        }
        break;
    case Command::UseAbility:
        for (auto* u : group) if (gearReady(*u)) applyAbility(*u,cat_.abilities.at(u->ability),c.point,c.target);
        break;
    case Command::Summon: {
        auto* b=get(c.target);
        if (!b || b->owner!=c.player || !b->complete || !cat_.units.contains(c.value)) break;
        const auto& slots=cat_.building(b->type).slots;
        if (std::none_of(slots.begin(),slots.end(),[&](auto& s){ return s.input<0 && s.output==c.value; })) break;
        const auto& u=cat_.unit(c.value);
        if (u.hero) {
            for (auto& e : ents_) if (e.alive && e.kind==Kind::Unit && e.owner==c.player && e.type==c.value) return;
            for (auto& e : ents_) if (e.alive && e.owner==c.player && std::find(e.produce.begin(),e.produce.end(),c.value)!=e.produce.end()) return;
        }
        if (!canAfford(c.player,u.rice,u.water) || pl.points<u.yinyang || population(c.player)>=cap(c.player)) break;
        pl.rice-=float(u.rice); pl.water-=float(u.water); pl.points-=u.yinyang;
        if (b->produce.empty()) for (auto& s : slots) if (s.output==c.value) b->trainLeft=float(s.seconds/std::max(.01,s.rate));
        b->produce.push_back(c.value);
        break;
    }
    }
}

// ---------------------------------------------------------------- tick
void World::step() {
    if (finished_) return;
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
    size_t count=ents_.size();
    for (size_t i=0;i<count;++i) if (ents_[i].alive && ents_[i].kind==Kind::Building) updateBuilding(ents_[i]);
    count=ents_.size();
    for (size_t i=0;i<count;++i) if (ents_[i].alive && ents_[i].kind==Kind::Unit && !ents_[i].hidden) think(ents_[i]);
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
            Vec2 n=l>1e-4f ? mul(d,1/l) : Vec2{float(int(i%3)-1)*.7f+.1f,float(int(j%3)-1)*.7f+.1f};
            // Working units (harvesting, building) hold their spot; others give way.
            bool fixedA=a.anim==Anim::Harvest || a.anim==Anim::Build, fixedB=b.anim==Anim::Harvest || b.anim==Anim::Build;
            if (fixedA && fixedB) continue;
            float push=std::min(.08f,(r-l)*.5f);
            float wa=fixedA ? 0.f : fixedB ? 2.f : 1.f, wb=fixedB ? 0.f : fixedA ? 2.f : 1.f;
            Vec2 na=sub(a.pos,mul(n,push*wa)), nb=add(b.pos,mul(n,push*wb));
            if (wa>0 && grid_.open(na)) a.pos=na;
            if (wb>0 && grid_.open(nb)) b.pos=nb;
        }
    }
    updateProjectiles();
    if (tick_%int(fogEvery)==0) updateFog();
    if (tick_%TickHz==0) checkVictory();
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
            const auto& hut=ents_[list[random()%list.size()]];
            Vec2 rally=hut.rally, door=edgeTowards(hut,rally);
            int id=spawnUnit(p.id,rules.peasants.at(p.clan),door);
            auto& u=ents_[id];
            u.goal=grid_.nearestOpen(rally);
            if (dist(u.pos,u.goal)>1) u.order=Order::Move;
            ++pop;
        }
        int ms=rules.spawnMilliseconds(p.clan,pop,cap(p.id),huts);
        p.spawnLeft=ms<0 ? 1000 : ms;
    }
}

float World::speedOf(const Entity& u) const {
    const auto& k=cat_.unit(u.type);
    float s=(u.run && !u.exhausted ? k.run : k.walk)*k.ground[size_t(ground(u.pos))];
    if (!u.path.empty() && u.step<u.path.size()) {
        Vec2 to=u.path[u.step], d=sub(to,u.pos);
        float l=len(d);
        if (l>.01f) {
            Vec2 ahead=add(u.pos,mul(d,std::min(1.f,1/l)));
            float rise=map_.floor(ahead.x,ahead.y)-u.z;
            if (rise>.25f) s*=k.up; else if (rise<-.25f) s*=k.down;
        }
    }
    if (u.abilityOn && cat_.abilities.at(u.ability).immobile) return 0;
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
        if (!grid_.open(next)) {
            // Slide along one axis around a grazed corner before replanning.
            Vec2 alongX{next.x,u.pos.y}, alongY{u.pos.x,next.y};
            if (std::abs(d.x)>=std::abs(d.y) && grid_.open(alongX)) next=alongX;
            else if (grid_.open(alongY)) next=alongY;
            else if (grid_.open(alongX)) next=alongX;
            else { u.path.clear(); break; }
        }
        u.pos=next; left=0;
        u.facing=std::atan2(d.y,d.x);
    }
    u.z=map_.floor(u.pos.x,u.pos.y);
    u.anim=u.run && !u.exhausted ? Anim::Run : Anim::Walk;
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
    if (w.damageClass>=0) m*=t.kind==Kind::Unit ? cat_.unit(t.type).armor[dc] : cat_.building(t.type).armor[dc];
    float dz=a.z-t.z;
    if (dz>w.heightDiff) m*=w.down;        // striking downhill: high-ground bonus
    else if (-dz>w.heightDiff) m*=w.up;    // striking uphill
    if (t.kind==Kind::Building) m*=w.siege;
    return m;
}

void World::attack(Entity& u,Entity& t) {
    float d=gap(*this,u,t);
    auto ability=u.abilityOn && u.ability>=0 ? &cat_.abilities.at(u.ability) : nullptr;
    if (ability && ability->setWeapon>=0 && swapped_.type!=ability->setWeapon) swapped_=cat_.weapon(ability->setWeapon);
    const Weapon& w=weaponFor(u,d);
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
            if (u.order==Order::Attack) u.order=Order::Idle;
        }
        return;
    }
    u.path.clear();
    u.facing=std::atan2(t.pos.y-u.pos.y,t.pos.x-u.pos.x);
    if (u.cooldown>0) return;
    u.cooldown=w.recovery;
    u.anim=w.cls==2 ? Anim::Missile : Anim::Melee; u.animTime=0;
    float m=multiplier(u,t,w);
    if (ability && ability->setWeapon==w.type) {
        u.stamina-=ability->staminaCost;
        if (ability->autoOff || u.stamina<ability->staminaMin) u.abilityOn=false;
        if (ability->charges>0 && --u.charges<=0) { u.abilityOn=false; u.ability=-1; }
    }
    events.push_back({Event::Attack,u.owner,u.id,u.pos,w.type});
    if (w.cls==2 || w.cls==0) {
        Vec3 from{u.pos.x,u.pos.y,u.z+1.5f}, to{t.pos.x,t.pos.y,t.z+1.f};
        float flight=w.cls==0 ? 0.f : std::max(.05f,dist(u.pos,t.pos)/w.projectileSpeed);
        shots_.push_back({u.owner,u.id,t.id,w,from,to,0,flight,m});
    } else {
        damage(t,w.damage*m,w.damageClass,u.owner,u.id);
        if (w.fire>0 && t.kind==Kind::Building) t.fire=std::min(1.f,t.fire+w.fire/100.f*cat_.building(t.type).flammability);
    }
}

void World::updateProjectiles() {
    for (size_t i=0;i<shots_.size();) {
        auto& s=shots_[i];
        s.time+=Dt;
        auto* t=get(s.target);
        if (t && s.weapon.homing && !t->hidden) s.to={t->pos.x,t->pos.y,t->z+1.f};
        if (s.time<s.flight) { ++i; continue; }
        Vec2 at{s.to.x,s.to.y};
        if (s.weapon.aoe>0) {
            for (auto& e : ents_) {
                if (!e.alive || e.hidden || !isEnemy(s.owner,e.owner)) continue;
                float d=e.kind==Kind::Building ? std::max(0.f,dist(e.pos,at)-radius(e)) : dist(e.pos,at);
                if (d<=s.weapon.aoe) damage(e,s.weapon.damage*s.mult*(1-.5f*d/s.weapon.aoe),s.weapon.damageClass,s.owner,s.source);
            }
        } else if (t && !t->hidden && (t->kind==Kind::Building || dist(t->pos,at)<radius(*t)+.6f)) {
            damage(*t,s.weapon.damage*s.mult,s.weapon.damageClass,s.owner,s.source);
            if (s.weapon.fire>0 && t->kind==Kind::Building)
                t->fire=std::min(1.f,t->fire+s.weapon.fire/100.f*cat_.building(t->type).flammability);
        }
        events.push_back({Event::Hit,s.owner,s.target,at,s.weapon.type});
        shots_[i]=shots_.back(); shots_.pop_back();
    }
}

void World::damage(Entity& t,float amount,int,int sourcePlayer,int sourceEntity) {
    if (!t.alive || amount<=0) return;
    if (t.kind==Kind::Unit && t.abilityOn && t.ability>=0 && cat_.abilities.at(t.ability).invulnerable) return;
    t.hp-=amount; t.lastHit=seconds();
    const auto& w=cat_.rules->world;
    float ratio=float(w.number("DamageToYinYangRatio"));
    if (sourcePlayer>=0) award(sourcePlayer,amount*ratio);
    if (t.owner>=0 && t.kind==Kind::Unit) award(t.owner,amount*ratio*float(w.number("ReceivedDamageYYMultiplier")));
    // Units under attack answer back unless passive or busy constructing.
    if (t.kind==Kind::Unit && sourceEntity>=0 && t.order!=Order::Attack && t.stance!=Stance::Passive && !t.force) {
        auto* src=get(sourceEntity);
        if (src && cat_.unit(t.type).attacks && (!cat_.unit(t.type).peasant || gap(*this,t,*src)<3)) {
            if (t.order!=Order::Build && t.order!=Order::Enter) { t.order=Order::Attack; t.target=src->id; t.path.clear(); }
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
        award(byPlayer,float(cat_.unit(e.type).deathYY));
        for (auto& r : rice_) if (r.user==e.id) r.user=-1;
    } else {
        block(e,false);
        std::erase_if(rice_,[&](auto& r){ return r.field==e.id; });
        auto release=[&](int id) {
            if (auto* u=get(id)) { u->hidden=false; u->pos=edgeTowards(e,e.rally); u->order=Order::Idle; }
        };
        for (int id : e.queue) release(id);
        if (e.training>=0) release(e.training);
        e.queue.clear(); e.training=-1;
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
        winner_=-1;
        for (auto& p : players_) if (p.alive) { winner_=p.id; break; }
    }
}

void World::updateFog() {
    for (size_t p=0;p<players_.size();++p) {
        auto& f=fog_[p];
        for (auto& c : f) if (c==2) c=1;
        for (const auto& e : ents_) {
            if (!e.alive || e.hidden || isEnemy(int(p),e.owner) || e.owner<0) continue;
            float los=e.kind==Kind::Unit ? cat_.unit(e.type).los : cat_.building(e.type).los*(e.complete ? 1.f : .5f);
            // Higher viewers see a little further, capped at half again their LOS.
            int r=int(los/Map::tileSize)+1;
            int cx=int(e.pos.x/Map::tileSize), cy=int(e.pos.y/Map::tileSize);
            for (int y=std::max(0,cy-r);y<=std::min(fogH_-1,cy+r);++y)
                for (int x=std::max(0,cx-r);x<=std::min(fogW_-1,cx+r);++x) {
                    float dx=(x+.5f)*Map::tileSize-e.pos.x, dy=(y+.5f)*Map::tileSize-e.pos.y;
                    if (dx*dx+dy*dy<=los*los) f[size_t(y)*fogW_+x]=2;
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
        float d=dist(u.pos,e.pos);
        if (d<bd) { bd=d; best=e.id; }
    }
    return best;
}

int World::findRice(const Entity& u) {
    int best=-1; float bd=1e30f;
    for (size_t i=0;i<rice_.size();++i) {
        auto& r=rice_[i];
        if (r.user>=0 && r.user!=u.id && get(r.user)) continue;
        if ((r.owner>=0 && r.owner!=u.owner) || (r.unreachable>>u.owner&1)) continue;
        if (r.field>=0) { auto* f=get(r.field); if (!f || !f->complete) continue; }
        float d=dist(u.pos,r.pos)+(r.field>=0 ? -6.f : 0.f);
        if (d<bd) { bd=d; best=int(i); }
    }
    if (best>=0) rice_[best].user=u.id;
    return best;
}

Vec2 World::waterPoint(const Entity& u) const {
    float bd=1e30f; Vec2 at=u.pos; bool found=false;
    for (const auto& e : ents_) {
        if (!e.alive || e.kind!=Kind::Building || e.owner!=u.owner || !e.complete || !cat_.building(e.type).well) continue;
        if (float d=dist(u.pos,e.pos); d<bd) { bd=d; at=edgeTowards(e,u.pos); found=true; }
    }
    // Shorelines: an open cell beside deep water.
    int cx=int(u.pos.x), cy=int(u.pos.y);
    for (int r=1;r<=60 && (!found || r<bd);++r) {
        for (int y=cy-r;y<=cy+r;++y) for (int x=cx-r;x<=cx+r;++x) {
            if (std::max(std::abs(x-cx),std::abs(y-cy))!=r || !grid_.open(x,y)) continue;
            if (!(grid_.water(x+1,y) || grid_.water(x-1,y) || grid_.water(x,y+1) || grid_.water(x,y-1))) continue;
            Vec2 c{x+.5f,y+.5f};
            float d=dist(u.pos,c);
            if (d>=bd) continue;
            // Spread gatherers along the shore instead of stacking on one cell.
            for (const auto& o : ents_)
                if (o.alive && o.id!=u.id && o.kind==Kind::Unit && o.node==-2 && o.owner==u.owner && dist(o.goal,c)<1.2f) d+=3.f;
            if (d<bd) { bd=d; at=c; found=true; }
        }
        if (found && r>=bd) break;
    }
    return at;
}

void World::applyAbility(Entity& u,const Ability& a,Vec2 at,int target) {
    if (u.stamina<a.staminaMin) return;
    u.stamina-=a.staminaCost;
    if (a.charges>0 && --u.charges<0) return;
    Vec2 center=a.usage==2 ? at : u.pos;
    if (auto* t=get(target); t && a.usage==2) center=t->pos;
    bool any=false;
    for (auto& e : ents_) {
        if (!e.alive || e.hidden || (e.kind==Kind::Building ? !a.affectBuildings : !a.affectUnits)) continue;
        if (dist(e.pos,center)>std::max(1.f,a.range)) continue;
        bool enemy=isEnemy(u.owner,e.owner);
        if (enemy && a.affectEnemies && a.damage>0) { damage(e,a.damage,int(a.damageClassIndex),u.owner,u.id); any=true; }
        if (!enemy && a.affectAllies && a.healthPercent>0) { e.hp=std::min(e.maxHp,e.hp+e.maxHp*a.healthPercent/100.f); any=true; }
    }
    if (!any && a.createMagic>=0)
        events.push_back({Event::Gear,u.owner,u.id,center,a.createMagic});  // magic object effect: visual placeholder
    u.anim=Anim::Missile; u.animTime=0;
}

void World::updateBuilding(Entity& b) {
    const auto& k=cat_.building(b.type);
    if (b.fire>0) {
        damage(b,b.fire*k.maxFire*Dt,3,-1,-1);
        if (!b.alive) return;
        if (b.fire<k.extinguish) b.fire=std::max(0.f,b.fire-.01f*Dt);
        else if (b.fire>k.consume) b.fire=std::min(1.f,b.fire+.01f*Dt);
    }
    if (!b.complete) return;
    if (b.gearResearch>=0 && (b.gearLeft-=Dt)<=0) {
        players_[b.owner].gear.insert(b.gearResearch);
        events.push_back({Event::Gear,b.owner,b.id,b.pos,b.gearResearch});
        b.gearResearch=-1;
    }
    if (!b.produce.empty() && (b.trainLeft-=Dt)<=0) {
        int type=b.produce.front(); b.produce.pop_front();
        Vec2 at=edgeTowards(b,b.rally), rally=b.rally;
        int owner=b.owner, bid=b.id;
        int id=spawnUnit(owner,type,at);  // may reallocate: do not touch b afterwards
        auto& u=ents_[id]; u.goal=rally; u.order=Order::Move;
        events.push_back({Event::Summon,owner,id,at,type});
        auto& bb=ents_[bid];
        if (!bb.produce.empty())
            for (auto& s : cat_.building(bb.type).slots) if (s.output==bb.produce.front()) bb.trainLeft=float(s.seconds/std::max(.01,s.rate));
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
    if (!canAfford(b.owner,out.rice,out.water)) return;  // waits inside until affordable
    players_[b.owner].rice-=float(out.rice); players_[b.owner].water-=float(out.water);
    b.queue.pop_front();
    b.training=id; b.trainLeft=float(r->seconds/std::max(.01,r->rate));
}

void World::finishTraining(Entity& b) {
    auto* u=get(b.training);
    b.training=-1;
    if (!u) return;
    const auto* r=cat_.rules->recipe(b.type,u->type);
    if (r) {
        const auto& out=cat_.unit(r->output);
        float health=u->hp/std::max(1.f,u->maxHp);
        u->type=r->output; u->maxHp=out.hp; u->hp=std::max(1.f,out.hp*std::max(health,.5f));
        u->stamina=out.stamina; u->carryRice=u->carryWater=0;
        u->ability=-1; u->abilityOn=false;
        for (int g : out.gear) if (cat_.gear.contains(g)) { u->ability=cat_.gear.at(g).ability; break; }
        if (u->ability>=0 && cat_.abilities.contains(u->ability)) u->charges=cat_.abilities.at(u->ability).charges;
        events.push_back({Event::Trained,b.owner,u->id,b.pos,r->output});
    }
    u->hidden=false; u->pos=edgeTowards(b,b.rally); u->z=map_.floor(u->pos.x,u->pos.y);
    u->order=Order::Move; u->goal=grid_.nearestOpen(b.rally); u->path.clear(); u->job=Resource::None;
}

void World::think(Entity& u) {
    const auto& k=cat_.unit(u.type);
    u.cooldown=std::max(0.f,u.cooldown-Dt);
    u.animTime+=Dt;
    bool moving=false;
    // Stamina: running drains it; walking or standing restores it.
    if (u.abilityOn && u.ability>=0) {
        const auto& a=cat_.abilities.at(u.ability);
        u.stamina-=a.staminaDrain*Dt;
        if (a.healOverTime && a.healthPercent>0) u.hp=std::min(u.maxHp,u.hp+u.maxHp*a.healthPercent/100.f*Dt);
        if (u.stamina<=0) { u.stamina=0; u.abilityOn=false; }
    }
    // Health recovers slowly out of combat up to the unit's recovery cap.
    if (seconds()-u.lastHit>regenDelay && u.hp<u.maxHp*k.regenCap) u.hp=std::min(u.maxHp*k.regenCap,u.hp+k.regen*Dt);

    auto engage=[&](float range) {
        if (!k.attacks || u.stance==Stance::Passive || u.force) return false;
        if ((u.id+tick_)%5) return false;  // stagger acquisition
        int t=nearestEnemy(u,range);
        if (t<0) return false;
        if (k.peasant && ents_[t].kind==Kind::Building) return false;
        u.target=t; return true;
    };
    float sight=k.los;
    switch (u.order) {
    case Order::Idle: {
        float range=u.stance==Stance::StandGround ? std::max(k.melee.maxRange,k.missile.maxRange)+1 : k.peasant ? 3.f : sight;
        if (engage(range)) { u.order=Order::Attack; break; }
        if (u.stance==Stance::Guard && dist(u.pos,u.goal)>2) moving=!travel(u,u.goal,1);
        break;
    }
    case Order::Move:
        moving=!travel(u,u.goal,.35f);
        if (!moving) { u.order=Order::Idle; u.force=false; u.goal=u.pos; }
        break;
    case Order::AttackMove:
        if (u.target<0 && engage(sight*.8f)) break;
        if (auto* t=get(u.target); t && sees(u.owner,*t)) { attack(u,*t); moving=!u.path.empty(); break; }
        u.target=-1;
        moving=!travel(u,u.goal,.6f);
        if (!moving) u.order=Order::Idle;
        break;
    case Order::Attack: {
        auto* t=get(u.target);
        if (!t || !sees(u.owner,*t) || (u.stance==Stance::Guard && dist(u.pos,u.goal)>sight*1.5f)) {
            u.target=-1; u.path.clear();
            u.order=u.stance==Stance::Guard ? Order::Move : Order::Idle;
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
            if (u.node<0 || size_t(u.node)>=rice_.size() || (rice_[u.node].user>=0 && rice_[u.node].user!=u.id)) {
                u.node=findRice(u);
                if (u.node<0) { u.order=Order::Idle; break; }
            }
            rice_[u.node].user=u.id;
            if (!travel(u,rice_[u.node].pos,1.2f)) { moving=true; break; }
            if (dist(u.pos,rice_[u.node].pos)>2.5f) {
                rice_[u.node].unreachable|=1u<<u.owner; rice_[u.node].user=-1; u.node=-1; break;
            }
            u.anim=Anim::Harvest;
            float swing=std::max(.3f,fallbackSwing);
            if ((u.work+=Dt)>=swing) { u.work=0; u.carryRice=std::min(capRice,u.carryRice+milliPerSwing);
                events.push_back({Event::Harvest,u.owner,u.id,u.pos,1}); }
        } else {
            if (u.node!=-2) { u.goal=waterPoint(u); u.node=-2; }
            if (!travel(u,u.goal,1.4f)) { moving=true; break; }
            u.anim=Anim::Harvest;
            if ((u.work+=Dt)>=fallbackSwing) { u.work=0; u.carryWater=std::min(capWater,u.carryWater+milliPerSwing);
                events.push_back({Event::Harvest,u.owner,u.id,u.pos,2}); }
        }
        break;
    }
    case Order::Deliver: {
        int drop=nearestDropOff(u);
        if (drop<0) { u.order=Order::Idle; break; }
        if (!travel(u,edgeTowards(ents_[drop],u.pos),1.2f)) { moving=true; break; }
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
            u.order=Order::Idle; u.target=-1; break;
        }
        if (!travel(u,edgeTowards(*b,u.pos),1.2f)) { moving=true; break; }
        u.anim=Anim::Build;
        const auto& bk=cat_.building(b->type);
        if (u.order==Order::Build) {
            b->progress+=Dt/bk.buildTime;
            b->hp=std::min(b->maxHp,b->hp+b->maxHp*.9f*Dt/bk.buildTime);
            if (b->progress>=1) {
                b->progress=1; b->complete=true;
                events.push_back({Event::Built,b->owner,b->id,b->pos,b->type});
            }
        } else {
            b->hp=std::min(b->maxHp,b->hp+b->maxHp*float(cat_.rules->world.number("BuildingRepairMult"))*Dt/bk.buildTime);
        }
        break;
    }
    case Order::Extinguish: {
        auto* b=get(u.target);
        if (!b || b->fire<=0) { u.order=Order::Idle; break; }
        if (u.carryWater<=0) { u.job=Resource::Water; u.order=Order::Gather; break; }
        if (!travel(u,edgeTowards(*b,u.pos),1.2f)) { moving=true; break; }
        // MilliwaterPerFireUnit milliwater douses one hundredth of the fire.
        int per=cat_.rules->world.integer("MilliwaterPerFireUnit");
        int pour=std::min(u.carryWater,per);
        u.carryWater-=pour; b->fire=std::max(0.f,b->fire-.01f*float(pour)/float(std::max(1,per)));
        break;
    }
    case Order::Enter: {
        auto* b=get(u.target);
        if (!b || !b->complete || b->owner!=u.owner) { u.order=Order::Idle; break; }
        if (!travel(u,edgeTowards(*b,u.pos),1.2f)) { moving=true; break; }
        if (!cat_.rules->recipe(b->type,u.type)) { u.order=Order::Idle; break; }
        for (auto& r : rice_) if (r.user==u.id) r.user=-1;
        u.hidden=true; u.order=Order::Idle; u.path.clear();
        b->queue.push_back(u.id);
        break;
    }
    }
    if (moving && u.run && !u.exhausted) {
        u.stamina-=k.runDrain*Dt;
        if (u.stamina<=0) { u.stamina=0; u.exhausted=true; }
    } else {
        u.stamina=std::min(k.stamina,u.stamina+k.recovery*Dt);
        if (u.exhausted && u.stamina>=k.stamina*exhaustedUntil) u.exhausted=false;
    }
    if (!moving && u.anim!=Anim::Melee && u.anim!=Anim::Missile && u.anim!=Anim::Harvest && u.anim!=Anim::Build) u.anim=Anim::Idle;
    if ((u.anim==Anim::Melee || u.anim==Anim::Missile) && u.animTime>.9f) u.anim=Anim::Idle;
    if (!moving && (u.order==Order::Idle || u.order==Order::Attack) && u.anim==Anim::Harvest) u.anim=Anim::Idle;
}
}
