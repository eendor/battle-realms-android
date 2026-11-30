#include "ai.hpp"
#include <charconv>

namespace br::sim {
Profile parseProfile(std::string_view ini) {
    Profile p;
    const std::pair<const char*,int Profile::*> keys[]={
        {"Aggressiveness",&Profile::aggressiveness},{"Cleverness",&Profile::cleverness},{"Exploration",&Profile::exploration},
        {"Harassment",&Profile::harassment},{"Intelligence",&Profile::intelligence},{"Attention_Span",&Profile::attention},
        {"Battle_Gear_Usage",&Profile::gearUsage},{"Memory",&Profile::memory},{"Horse_Usage",&Profile::horses},
        {"Hero_Usage",&Profile::heroes},{"Healer_Usage",&Profile::healers}};
    size_t pos=0;
    while (pos<ini.size()) {
        auto end=ini.find_first_of("\r\n",pos);
        auto line=ini.substr(pos,end==ini.npos ? ini.npos : end-pos);
        pos=end==ini.npos ? ini.size() : end+1;
        auto eq=line.find('=');
        if (eq==line.npos) continue;
        auto key=line.substr(0,eq), value=line.substr(eq+1);
        while (!value.empty() && (value.back()==' ' || value.back()=='\t')) value.remove_suffix(1);
        if (key=="Name") { p.name=std::string(value); continue; }
        for (auto [name,field] : keys) if (key==name) {
            int v{};
            auto [ptr,ec]=std::from_chars(value.data(),value.data()+value.size(),v);
            if (ec==std::errc{}) p.*field=std::clamp(v,0,100);
        }
    }
    return p;
}

namespace {
float dist(Vec2 a,Vec2 b) { return std::hypot(a.x-b.x,a.y-b.y); }
}

void Brain::update(World& w) {
    if (!w.players()[player_].alive || w.tick()<next_) return;
    // Attention span sets how often the planner re-evaluates, scaled by AI Difficulty.
    float pace=difficulty_==Difficulty::Easy ? 2.5f : difficulty_==Difficulty::Normal ? 1.4f : 1.0f;
    next_=w.tick()+uint64_t(TickHz*(3.f-2.f*p_.attention/100.f)*pace);
    tactics(w);
    economy(w);
    construct(w);
    train(w);
    gear(w);
    army(w);
}

std::optional<Vec2> Brain::site(World& w,int type) const {
    Vec2 home=w.players()[player_].start;
    const auto& k=w.catalog().building(type);
    if (k.watchtower && p_.cleverness>=35) {
        // Independent map-authoring convention, not a decoded mission opcode.
        // A nearby defensive waypoint can guide a valid tower site.
        float best=30.f; std::optional<Vec2> target;
        for (const auto& wp:w.map().waypoints) if (canonical(wp.name).starts_with("wp_ai_defend")) {
            Vec2 at{wp.position.x,wp.position.y}; float d=dist(home,at);
            if (d<best && w.explored(player_,at) && w.canPlace(player_,type,at)) { best=d; target=at; }
        }
        if (target) return target;
    }
    float step=std::max(k.hi.x-k.lo.x,k.hi.y-k.lo.y)+2.5f;
    for (int ring=1;ring<16;++ring) {
        int around=6+ring*4;
        for (int a=0;a<around;++a) {
            float angle=(float(a)+.37f*ring)*6.2831853f/around;
            Vec2 at{home.x+std::cos(angle)*step*ring*.75f,home.y+std::sin(angle)*step*ring*.75f};
            if (w.canPlace(player_,type,at)) return at;
        }
    }
    return std::nullopt;
}

void Brain::economy(World& w) {
    auto& me=w.players()[player_];
    const auto& cat=w.catalog();
    std::vector<int> idle;
    int rice=0, water=0;
    for (auto& e : w.entities()) {
        if (!e.alive || e.hidden || e.owner!=player_ || e.kind!=Kind::Unit || !cat.unit(e.type).peasant) continue;
        if (e.order==Order::Idle || (e.order==Order::Move && e.job==Resource::None && e.force==false && e.target<0 && dist(e.pos,e.goal)<3))
            idle.push_back(e.id);
        else if (e.job==Resource::Rice) ++rice;
        else if (e.job==Resource::Water) ++water;
    }
    // Repair and firefighting come first when a building is hurt.
    for (auto& b : w.entities()) {
        if (idle.empty()) break;
        if (!b.alive || b.owner!=player_ || b.kind!=Kind::Building || !b.complete) continue;
        if (b.fire>.05f || b.hp<b.maxHp*.6f) {
            Command c{b.fire>.05f ? Command::Extinguish : Command::Repair,player_,{idle.back()},{},b.id};
            w.issue(c); idle.pop_back();
        }
    }
    // Keep water at roughly half the rice intake, more when water runs short.
    float waterShare=me.water<me.rice*.4f ? .5f : .34f;
    // A full store sends new workers to the other resource.
    if (me.water>=w.waterCap(player_)-5) waterShare=0;
    else if (me.rice>=w.riceCap(player_)-5) waterShare=1;
    for (int id : idle) {
        bool wantWater=float(water)<float(rice+water+1)*waterShare;
        Command c{Command::Gather,player_,{id}};
        c.value=int(wantWater ? Resource::Water : Resource::Rice);
        w.issue(c);
        (wantWater ? water : rice)++;
    }
}

void Brain::construct(World& w) {
    auto& me=w.players()[player_];
    const auto& cat=w.catalog();
    // One site at a time; idle builders resume unfinished work first.
    for (auto& b : w.entities()) {
        if (!b.alive || b.owner!=player_ || b.kind!=Kind::Building || b.complete) continue;
        int builders=0;
        for (auto& u : w.entities()) if (u.alive && u.owner==player_ && u.order==Order::Build && u.target==b.id) ++builders;
        if (builders<2) {
            std::vector<int> pick;
            for (auto& u : w.entities())
                if (u.alive && !u.hidden && u.owner==player_ && u.kind==Kind::Unit && cat.unit(u.type).peasant && u.order!=Order::Build &&
                    u.order!=Order::TameHorse && u.order!=Order::LeadHorse && u.order!=Order::Enter && pick.size()<size_t(2-builders))
                    pick.push_back(u.id);
            if (!pick.empty()) w.issue({Command::Build,player_,pick,b.pos,b.id,b.type});
        }
        return;
    }
    int peasants=0;
    for (auto& u : w.entities()) if (u.alive && u.owner==player_ && u.kind==Kind::Unit && cat.unit(u.type).peasant) ++peasants;
    if (peasants<3) return;
    // Plan: huts scale with population, then the workbook AI priorities.
    std::vector<const BuildingKind*> plan;
    for (auto& [id,b] : cat.buildings) {
        if (b.clan!=me.clan || b.symbol.find("BURNING")!=std::string::npos || b.symbol.starts_with("ZZ_") || b.aiPriority<0) continue;
        if (b.symbol.ends_with("MONUMENT")) continue;
        if (b.watchtower && (difficulty_==Difficulty::Easy || p_.cleverness<25)) continue;
        if (b.stables && (p_.horses<25 || difficulty_==Difficulty::Easy)) continue;
        plan.push_back(&b);
    }
    std::sort(plan.begin(),plan.end(),[](auto* a,auto* b){
        if (a->aiFirstPass!=b->aiFirstPass) return a->aiFirstPass>b->aiFirstPass;
        return a->aiPriority<b->aiPriority || (a->aiPriority==b->aiPriority && a->type<b->type);
    });
    int pop=w.population(player_);
    int idleWorkers=0;
    for (auto& u : w.entities())
        if (u.alive && !u.hidden && u.owner==player_ && u.kind==Kind::Unit && cat.unit(u.type).peasant && u.order==Order::Idle) ++idleWorkers;
    const BuildingKind* chosen=nullptr;
    for (auto* b : plan) {
        int have=w.count(player_,b->type,false);
        int want=b->hut ? 2+pop/10 : std::max(1,std::min(b->aiMax,1+p_.intelligence/60));
        // Rice fields once wild rice no longer employs everyone.
        if (b->riceField) want=idleWorkers>=4 ? 1+idleWorkers/6 : 0;
        if (b->stables) want=pop>=7 ? 1 : 0;
        if (b->watchtower) want=pop>=8 ? (difficulty_==Difficulty::Hard ? 2 : 1) : 0;
        if (b->keep && (pop<10 || p_.heroes<20)) continue;
        if (have>=want || !w.prerequisitesMet(player_,b->type)) continue;
        chosen=b; break;
    }
    if (!chosen) return;
    // Keep training buildings busy before adding more of them.
    if (!chosen->hut && !chosen->riceField && !chosen->stables && !chosen->watchtower) {
        int halls=0, soldiers=0;
        for (auto& b : w.entities())
            if (b.alive && b.owner==player_ && b.kind==Kind::Building && !cat.building(b.type).hut && !cat.building(b.type).slots.empty()) ++halls;
        for (auto& u : w.entities()) if (u.alive && u.owner==player_ && u.kind==Kind::Unit && !cat.unit(u.type).peasant) ++soldiers;
        if (halls>=1 && soldiers<3*halls) return;
    }
    if (!w.canAfford(player_,chosen->rice,chosen->water)) return;
    auto at=site(w,chosen->type);
    if (!at) return;
    std::vector<std::pair<float,int>> near;
    for (auto& u : w.entities())
        if (u.alive && !u.hidden && u.owner==player_ && u.kind==Kind::Unit && cat.unit(u.type).peasant && u.order!=Order::Enter &&
            u.order!=Order::TameHorse && u.order!=Order::LeadHorse)
            near.push_back({dist(u.pos,*at),u.id});
    std::sort(near.begin(),near.end());
    std::vector<int> builders;
    for (size_t i=0;i<near.size() && i<2;++i) builders.push_back(near[i].second);
    w.issue({Command::Build,player_,builders,*at,-1,chosen->type});
}

void Brain::train(World& w) {
    const auto& cat=w.catalog();
    auto& me=w.players()[player_];
    int peasants=0, soldiers=0;
    for (auto& u : w.entities()) if (u.alive && u.owner==player_ && u.kind==Kind::Unit) (cat.unit(u.type).peasant ? peasants : soldiers)++;
    int keep=4+p_.intelligence/20;  // workers kept on the economy
    for (auto& b : w.entities()) {
        if (!b.alive || b.owner!=player_ || b.kind!=Kind::Building || !b.complete) continue;
        const auto& k=cat.building(b.type);
        if (k.keep) {
            // Zen Masters: summon when Yin/Yang points allow, scaled by Hero_Usage.
            if (int(w.random()%100)>=p_.heroes || !b.produce.empty()) continue;
            for (auto& s : k.slots) {
                if (s.input>=0) continue;
                const auto& hero=cat.unit(s.output);
                if (me.points>=hero.yinyang && w.canAfford(player_,hero.rice+60,hero.water+40)) {
                    w.issue({Command::Summon,player_,{},{},b.id,s.output});
                    break;
                }
            }
            continue;
        }
        if (k.slots.empty() || k.hut || k.stables || b.training>=0 || !b.queue.empty()) continue;
        // Prefer advancing an existing warrior (tier 2) before converting a peasant.
        const Training* best=nullptr; int candidate=-1; float bd=1e30f;
        for (int pass=0;pass<2 && !best;++pass) for (auto& s : k.slots) {
            if (s.input<0) continue;
            bool fromPeasant=cat.unit(s.input).peasant;
            if ((pass==0)==fromPeasant) continue;
            if (fromPeasant && peasants<=keep) continue;
            const auto& out=cat.unit(s.output);
            if (!w.canAfford(player_,out.rice,out.water)) continue;
            for (auto& u : w.entities()) {
                if (!u.alive || u.hidden || u.kind!=Kind::Unit || u.owner!=player_ || u.type!=s.input || u.order==Order::Enter || u.order==Order::Build ||
                    u.order==Order::TameHorse || u.order==Order::LeadHorse || u.order==Order::MountHorse || u.order==Order::Garrison || u.mounted) continue;
                if (!fromPeasant && u.order==Order::Attack) continue;
                float d=dist(u.pos,b.pos);
                if (d<bd) { bd=d; candidate=u.id; best=&s; }
            }
        }
        if (best && candidate>=0) {
            w.issue({Command::Enter,player_,{candidate},{},b.id});
            if (cat.unit(best->input).peasant) --peasants;
        }
    }
    (void)soldiers;
}

void Brain::tactics(World& w) {
    const auto& cat=w.catalog();
    const auto& me=w.players()[player_];
    const int threshold=difficulty_==Difficulty::Easy ? 80 : difficulty_==Difficulty::Normal ? 35 : 15;
    auto available=[](const Entity& u) { return u.order==Order::Idle || u.order==Order::Move || u.order==Order::Gather || u.order==Order::Deliver; };
    for (auto& b:w.entities()) {
        if (!b.alive || !b.complete || b.owner!=player_ || b.kind!=Kind::Building) continue;
        const auto& k=cat.building(b.type);
        if (p_.intelligence>=threshold && b.techResearch<0) for (int id:k.techniques) {
            auto it=cat.techniques.find(id); if (it==cat.techniques.end()) continue;
            const auto& tech=it->second;
            if (me.techniques.contains(id) || tech.yinyang>me.points || !w.canAfford(player_,tech.rice,tech.water)) continue;
            if (std::any_of(w.entities().begin(),w.entities().end(),[&](const auto& e){return e.alive && e.owner==player_ && e.techResearch==id;})) continue;
            w.issue({Command::BuyTechnique,player_,{},b.pos,b.id,id}); break;
        }
        if (k.stables && p_.horses>=threshold) {
            int pendingMounts=0, pendingTames=0;
            for (const auto& e:w.entities()) if (e.alive && e.owner==player_ && e.kind==Kind::Unit) {
                if (e.order==Order::MountHorse && e.target==b.id) ++pendingMounts;
                if (e.order==Order::TameHorse || e.order==Order::LeadHorse) ++pendingTames;
            }
            if (b.storedHorses>pendingMounts) {
                int pick=-1; float best=1e30f;
                for (const auto& e:w.entities()) if (e.alive && !e.hidden && e.owner==player_ && e.kind==Kind::Unit &&
                    !e.mounted && cat.unit(e.type).mountType>=0 && !cat.unit(e.type).peasant && available(e)) {
                    float d=dist(e.pos,b.pos); if (d<best) { best=d; pick=e.id; }
                }
                if (pick>=0) w.issue({Command::MountHorse,player_,{pick},{},b.id});
            }
            if (b.storedHorses+pendingTames+int(b.produce.size())<4 && pendingTames==0) {
                int worker=-1, horse=-1; float best=1e30f;
                for (const auto& h:w.entities()) if (h.alive && !h.hidden && h.owner<0 && h.kind==Kind::Unit &&
                    h.type==cat.horseWildType && w.sees(player_,h) && dist(h.pos,b.pos)<45)
                    for (const auto& u:w.entities()) if (u.alive && !u.hidden && u.owner==player_ && u.kind==Kind::Unit &&
                        cat.unit(u.type).peasant && available(u)) {
                        float d=dist(u.pos,h.pos); if (d<best) { best=d; worker=u.id; horse=h.id; }
                    }
                if (worker>=0) w.issue({Command::TameHorse,player_,{worker},{},horse});
                else if (b.storedHorses==0 && b.produce.empty() && cat.units.contains(cat.horseTrainedType)) {
                    const auto& mount=cat.unit(cat.horseTrainedType);
                    if (w.canAfford(player_,mount.rice+60,mount.water+40)) w.issue({Command::Summon,player_,{},b.pos,b.id,cat.horseTrainedType});
                }
            }
        }
        if (k.watchtower && p_.cleverness>=threshold && b.garrison.size()<2) {
            int incoming=0, pick=-1; float best=1e30f;
            for (const auto& e:w.entities()) {
                if (!e.alive || e.hidden || e.owner!=player_ || e.kind!=Kind::Unit) continue;
                if (e.order==Order::Garrison && e.target==b.id) ++incoming;
                const auto& unit=cat.unit(e.type);
                if (!e.mounted && !unit.peasant && unit.canEnterWatchtower && unit.missile.valid() && available(e)) {
                    float d=dist(e.pos,b.pos); if (d<best) { best=d; pick=e.id; }
                }
            }
            if (pick>=0 && int(b.garrison.size())+incoming<(difficulty_==Difficulty::Hard ? 2 : 1))
                w.issue({Command::Garrison,player_,{pick},{},b.id});
        }
    }
}

void Brain::gear(World& w) {
    const auto& cat=w.catalog();
    auto& me=w.players()[player_];
    int rate=difficulty_==Difficulty::Easy ? p_.gearUsage/3 : difficulty_==Difficulty::Normal ? (p_.gearUsage*2)/3 : p_.gearUsage;
    if (int(w.random()%100)>=rate) return;
    std::set<int> wanted;
    for (auto& u : w.entities()) if (u.alive && u.owner==player_ && u.kind==Kind::Unit) for (int g : cat.unit(u.type).gear) wanted.insert(g);
    for (int g : wanted) {
        if (me.gear.contains(g) || !cat.gear.contains(g)) continue;
        const auto& gk=cat.gear.at(g);
        if (gk.building<0 || !w.canAfford(player_,gk.rice+40,gk.water+20)) continue;
        for (auto& b : w.entities())
            if (b.alive && b.kind==Kind::Building && b.owner==player_ && b.type==gk.building && b.complete && b.gearResearch<0) {
                w.issue({Command::BuyGear,player_,{},{},b.id,g});
                return;
            }
    }
}

void Brain::army(World& w) {
    const auto& cat=w.catalog();
    std::vector<int> force;
    Vec2 center{};
    for (auto& u : w.entities()) {
        if (!u.alive || u.hidden || u.owner!=player_ || u.kind!=Kind::Unit) continue;
        const auto& k=cat.unit(u.type);
        if (k.peasant || !k.attacks || u.order==Order::MountHorse || u.order==Order::Garrison ||
            u.order==Order::TameHorse || u.order==Order::LeadHorse) continue;
        force.push_back(u.id); center.x+=u.pos.x; center.y+=u.pos.y;
    }
    // Battle gear toggles stay on while the unit has stamina in a fight.
    for (int id : force) {
        auto* u=w.get(id);
        if (u && w.gearReady(*u) && !u->abilityOn && u->order==Order::Attack && u->stamina>cat.unit(u->type).stamina*.5f &&
            int(w.random()%100)<p_.gearUsage)
            w.issue({Command::ToggleAbility,player_,{id}});
    }
    // Defend: enemies near our buildings (or allied teammates' buildings) pull the force.
    std::optional<Vec2> threat;
    for (auto& e : w.entities()) {
        if (!e.alive || e.hidden || e.kind!=Kind::Unit || !w.isEnemy(player_,e.owner)) continue;
        for (auto& b : w.entities())
            if (b.alive && b.owner>=0 && !w.isEnemy(player_,b.owner) && b.kind==Kind::Building && dist(e.pos,b.pos)<22 && w.sees(player_,e)) { threat=e.pos; break; }
        if (threat) break;
    }
    if (threat && !attacking_) {
        std::vector<int> idle;
        for (int id : force) if (auto* u=w.get(id); u->order!=Order::Attack) idle.push_back(id);
        if (!idle.empty()) w.issue({Command::AttackMove,player_,idle,*threat});
        // Peasants rally once the army is outnumbered at home.
        if (force.size()<3) {
            std::vector<int> militia;
            for (auto& u : w.entities())
                if (u.alive && !u.hidden && u.owner==player_ && u.kind==Kind::Unit && cat.unit(u.type).peasant && dist(u.pos,*threat)<18)
                    militia.push_back(u.id);
            if (!militia.empty()) w.issue({Command::AttackMove,player_,militia,*threat});
        }
        return;
    }
    // Early-game raid grace period based on AI Difficulty (Easy: 6 min, Normal: 3.5 min, Hard: immediate).
    float graceSeconds=difficulty_==Difficulty::Easy ? 360.f : difficulty_==Difficulty::Normal ? 210.f : 0.f;
    if (!attacking_ && w.seconds()<graceSeconds) return;
    // Attack waves grow; aggressive profiles launch earlier, moderated by Difficulty.
    int extraSize=difficulty_==Difficulty::Easy ? 4 : difficulty_==Difficulty::Normal ? 2 : 0;
    int size=std::max(3,10-p_.aggressiveness/12+waves_*2+extraSize);
    if (attacking_) {
        if (force.size()<size_t(std::max(2,size/3))) { attacking_=false; return; }
        std::vector<int> idle;
        for (int id : force) if (auto* u=w.get(id); u->order==Order::Idle || u->order==Order::Move) idle.push_back(id);
        if (idle.empty()) return;
        // Known enemy buildings, objective waypoints and scouting are independent
        // tactical choices, with profile weights affecting actual target scores.
        std::optional<Vec2> goal;
        float bd=1e30f;
        Vec2 from=force.empty() ? w.players()[player_].start : Vec2{center.x/force.size(),center.y/force.size()};
        if (p_.exploration>=35) {
            for (size_t i=0;i<w.map().waypoints.size();++i) {
                const auto& wp=w.map().waypoints[i];
                if (!canonical(wp.name).starts_with("wp_ai_attack") || visitedGoals_.contains(i)) continue;
                Vec2 at{wp.position.x,wp.position.y};
                if (dist(from,at)<4.f) { visitedGoals_.insert(i); continue; }
                if (!w.grid().open(at)) continue;
                float d=dist(from,at)*(1.f-p_.exploration*.006f);
                if (d<bd) { bd=d; goal=at; }
            }
        }
        for (auto& b : w.entities())
            if (b.alive && b.kind==Kind::Building && w.isEnemy(player_,b.owner) && w.explored(player_,b.pos))
                if (float d=dist(from,b.pos)*(w.sees(player_,b) ? 1.f : 1.6f-p_.memory*.006f) *
                    (cat.building(b.type).dropOff ? 1.f-p_.harassment*.004f : 1.f); d<bd) { bd=d; goal=b.pos; }
        if (!goal) {
            // Pick the nearest alive enemy player (multi-player 2-8P safe) rather than the first in the list.
            float bestP=1e30f;
            for (auto& p : w.players()) if (p.alive && w.isEnemy(player_,p.id)) {
                Vec2 target=p.start;
                if (w.explored(player_,p.start)) {
                    for (auto& e : w.entities()) if (e.alive && !e.hidden && e.owner==p.id) { target=e.pos; break; }
                }
                if (float d=dist(from,target); d<bestP) { bestP=d; goal=target; }
            }
        }
        if (goal) {
            w.issue({Command::AttackMove,player_,idle,*goal});
            for (int id : idle) if (auto* u=w.get(id); u && u->stamina>cat.unit(u->type).stamina*.6f) w.issue({Command::SetRun,player_,{id},{},-1,-1,false,dist(u->pos,*goal)>30});
        }
        return;
    }
    if (int(force.size())>=size) { attacking_=true; ++waves_; }
}
}
