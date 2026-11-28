#include "sim.hpp"
#include <cctype>
#include <cstdlib>

namespace br::sim {
namespace {
double num(const DataRow& r,const char* column,double fallback=0) {
    auto it=r.find(column);
    if (it==r.end() || it->second.empty()) return fallback;
    char* end{};
    double v=std::strtod(it->second.c_str(),&end);
    return end==it->second.c_str() || !std::isfinite(v) ? fallback : v;
}
int whole(const DataRow& r,const char* column,int fallback=-1) { return int(num(r,column,fallback)); }

std::array<float,6> armor(const DataRow& r) {
    // Enum_DamageClassType: blunt, cutting, explosive, fire, magical, piercing.
    return {float(num(r,"AMBlunt",1)),float(num(r,"AMCutting",1)),float(num(r,"AMExplosive",1)),
            float(num(r,"AMFire",1)),float(num(r,"AMMagical",1)),float(num(r,"AMPiercing",1))};
}
std::string squash(std::string s) { std::erase(s,'_'); return s; }
}

Weapon Catalog::weapon(int type) const {
    Weapon w;
    if (type<0 || !rules->weapons.contains(type)) return w;
    const auto& r=rules->weapons.at(type);
    w.type=type;
    w.damage=float(num(r,"BaseDamage")); w.recovery=std::max(.1f,float(num(r,"Recovery",1)));
    w.minRange=float(num(r,"MinRange")); w.maxRange=float(num(r,"MaxRange"));
    w.aoe=float(num(r,"AreaOfEffect")); w.siege=float(num(r,"SiegeMult",1)); w.fire=float(num(r,"FirePointDamage"));
    w.heightDiff=float(num(r,"HeightDifferential",1.2)); w.up=float(num(r,"UpMultiplier",1)); w.down=float(num(r,"DownMultiplier",1));
    w.cls=whole(r,"Class"); w.damageClass=whole(r,"DamageClass"); w.projectile=whole(r,"AssociatedProjectile");
    if (w.projectile>=0 && rules->projectiles.contains(w.projectile)) {
        const auto& p=rules->projectiles.at(w.projectile);
        w.projectileSpeed=std::max(1.f,float(num(p,"Speed",20)));
        w.gravity=float(num(p,"Gravity",6));
        w.homing=whole(p,"TrackUnitFlag",1)!=0;
    }
    return w;
}

Catalog Catalog::build(const Rules& rules) {
    Catalog c;
    c.rules=&rules;
    auto descriptor=[&](int model) -> std::string {
        if (model<0 || !rules.models.contains(model)) return {};
        return rules.models.at(model).text("FileName");
    };
    // Abilities and gear
    for (const auto& [id,r] : rules.abilities) {
        Ability a; a.type=id; a.usage=whole(r,"UsageType",0);
        a.toggle=whole(r,"Toggleable",0); a.autoOff=whole(r,"AutoToggleOffAfterFirstUse",0);
        a.invulnerable=whole(r,"Invulnerability",0); a.immobile=whole(r,"DisableMobility",0);
        a.affectEnemies=whole(r,"AffectEnemyItems",0); a.affectAllies=whole(r,"AffectAlliedItems",0);
        a.affectUnits=whole(r,"AffectUnits",0); a.affectBuildings=whole(r,"AffectBuildings",0);
        a.charges=whole(r,"LimitedCharges",0); a.setWeapon=whole(r,"SetWeapon",-1); a.createMagic=whole(r,"CreateMagicAtTarget",-1);
        a.range=float(num(r,"Range")); a.staminaMin=float(num(r,"MinStaminaRequired")); a.staminaCost=float(num(r,"StaminaCost"));
        a.staminaDrain=float(num(r,"StaminaDrainRate"));
        if (whole(r,"AddHealth",0)) { a.healthPercent=float(num(r,"HealthPercentageToAdd")); a.healOverTime=whole(r,"HealthAddedOverTime",0); }
        static constexpr std::pair<const char*,const char*> direct[]={
            {"ApplyBluntDamage","BluntDamage"},{"ApplyCuttingDamage","CuttingDamage"},{"ApplyExplosiveDamage","ExplosiveDamage"},
            {"ApplyFireDamage","FireDamage"},{"ApplyMagicalDamage","MagicalDamage"},{"ApplyPiercingDamage","PiercingDamage"}};
        for (int k=0;k<6;++k) if (whole(r,direct[k].first,0)) { a.damage=float(num(r,direct[k].second)); a.damageClassIndex=float(k); }
        c.abilities[id]=a;
    }
    std::map<std::string,int> buildingBySquash;
    for (const auto& [id,sym] : rules.buildingSymbols) buildingBySquash[squash(sym)]=id;
    for (const auto& [id,r] : rules.gear) {
        GearKind g; g.type=id; g.ability=whole(r,"AbilityType"); g.rice=whole(r,"RiceCost",0); g.water=whole(r,"WaterCost",0);
        g.seconds=float(num(r,"Time",5)); g.name=r.contains("ButtonUVA") ? r.text("ButtonUVA") : "";
        auto acq=whole(r,"AcquisitionType");
        if (rules.acquisitionSymbols.contains(acq)) {
            // BATTLE_GEAR_ACQUIRE_DRAGON_FIREWORKS_FACTORY -> BUILDING_D_FIREWORKSFACTORY
            auto sym=rules.acquisitionSymbols.at(acq);
            const std::string prefix="BATTLE_GEAR_ACQUIRE_";
            if (sym.starts_with(prefix)) {
                auto rest=sym.substr(prefix.size());
                auto under=rest.find('_');
                auto clan=rest.substr(0,under);
                auto what=under==rest.npos ? "" : rest.substr(under+1);
                if (what.starts_with("THIRDTRAIN_")) what=what.substr(11);
                char letter=clan=="DRAGON"?'D':clan=="LOTUS"?'L':clan=="SERPENT"?'S':clan=="WOLF"?'W':'?';
                auto it=buildingBySquash.find(squash(std::string("BUILDING_")+letter+"_"+what));
                if (it!=buildingBySquash.end()) g.building=it->second;
            }
        }
        c.gear[id]=g;
    }
    // Buildings
    for (const auto& [id,r] : rules.buildings) {
        BuildingKind b; b.type=id; b.clan=whole(r,"Clan"); b.model=whole(r,"ModelType");
        b.name=r.text("Name"); b.symbol=rules.buildingSymbols.contains(id) ? rules.buildingSymbols.at(id) : "";
        b.descriptor=descriptor(b.model);
        if (r.contains("BuildingPortrait")) b.icon=r.text("BuildingPortrait");
        b.hp=float(num(r,"MaxHealth",500)); b.los=float(num(r,"LOS",25)); b.buildTime=std::max(1.f,float(num(r,"BuildTime",30)));
        b.maxFire=float(num(r,"MaxFireDamagePerSec",8)); b.extinguish=float(num(r,"FireExtinguishPoint",.25));
        b.consume=float(num(r,"FireConsumePoint",.85)); b.flammability=float(num(r,"Flammability",1));
        b.armor=armor(r); b.rice=whole(r,"RiceCost",0); b.water=whole(r,"WaterCost",0);
        b.unique=whole(r,"CanOnlyHaveOne",0);
        b.hut=b.symbol.ends_with("_PEASANTHUT"); b.keep=b.symbol.ends_with("_KEEP");
        b.well=b.symbol.ends_with("_WELL"); b.riceField=b.symbol.ends_with("_RICEFIELD");
        b.dropOff=b.hut || b.symbol.ends_with("_TOWNSQUARE");
        if (rules.training.contains(id)) b.slots=rules.training.at(id);
        if (rules.prerequisites.contains(id)) b.prerequisites=rules.prerequisites.at(id);
        b.aiPriority=whole(r,"AIBuildingPriority",99); b.aiMax=whole(r,"AIMaxDefault",1);
        b.aiClass=whole(r,"AIBuildingClass",-1); b.aiFirstPass=whole(r,"AIMustHaveFirstPass",0);
        c.buildings[id]=b;
    }
    std::set<int> heroes;
    for (const auto& [id,b] : c.buildings) if (b.keep) for (auto& s : b.slots) if (s.input<0) heroes.insert(s.output);
    // Units
    for (const auto& [id,r] : rules.units) {
        UnitKind u; u.type=id; u.clan=whole(r,"Clan"); u.cls=whole(r,"UnitClass"); u.model=whole(r,"ModelType");
        u.name=r.text("Name"); u.descriptor=descriptor(u.model);
        if (r.contains("UnitPortrait")) u.portrait=r.text("UnitPortrait");
        u.hp=float(num(r,"MaxHealth",100)); u.regen=float(num(r,"HealthRecoveryRate")); u.regenCap=float(num(r,"MaxHealthRecovery",1));
        u.stamina=float(num(r,"MaxFatigue",100)); u.recovery=float(num(r,"FatigueRecovery")); u.runDrain=float(num(r,"StaminaWhenRunning"));
        u.los=float(num(r,"LOS",16)); u.losForest=float(num(r,"LOSForestMult",.5));
        u.up=float(num(r,"AscendHillMultiplier",1)); u.down=float(num(r,"DescendHillMultiplier",1));
        static constexpr const char* ground[]={"DirtSpeedMultiplier","ForestSpeedMultiplier","GrassSpeedMultiplier",
            "MudSpeedMultiplier","RiceSpeedMultiplier","RockSpeedMultiplier","SnowSpeedMultiplier","WaterSpeedMultiplier"};
        for (size_t k=0;k<u.ground.size();++k) u.ground[k]=float(num(r,ground[k],1));
        u.armor=armor(r);
        u.melee=c.weapon(whole(r,"MeleeWeapon")); u.missile=c.weapon(whole(r,"MissileWeapon"));
        if (u.missile.valid() && u.missile.cls==1) std::swap(u.melee,u.missile);
        u.rice=whole(r,"RiceTrainCost",0); u.water=whole(r,"WaterTrainCost",0); u.yinyang=whole(r,"YinYangTrainCost",0);
        u.deathYY=whole(r,"DeathYinYangAwarded",0);
        u.attacks=whole(r,"AttackCapable",1)!=0 && (u.melee.valid() || u.missile.valid());
        u.peasant=u.cls==rules.peasantClass; u.hero=heroes.contains(id);
        for (int k=0;k<3;++k) u.needs[k]=whole(r,("BuildingRequired"+std::to_string(k+1)).c_str());
        for (const auto& [gid,g] : rules.unitGear) if (whole(g,"UnitType")==id && whole(g,"BattleGearType")>=0) u.gear.push_back(whole(g,"BattleGearType"));
        c.units[id]=u;
    }
    return c;
}

void Catalog::measure(ModelLibrary& library,const std::set<int>& clans,std::map<std::string,Model>& cache) {
    auto model=[&](const std::string& name,const std::string& label) -> const Model* {
        if (name.empty()) return nullptr;
        auto key=canonical(name);
        if (auto it=cache.find(key); it!=cache.end()) return &it->second;
        try {
            return &cache.emplace(key,library.load(name,label,warnings)).first->second;
        } catch (const std::exception& e) {
            warnings.push_back("model_missing descriptor="+name+" reason="+e.what());
            cache.emplace(key,Model{});
            return nullptr;
        }
    };
    std::set<int> summonable;
    for (auto& [id,b] : buildings) if (b.keep && clans.contains(b.clan)) for (auto& s : b.slots) if (s.input<0) summonable.insert(s.output);
    for (auto& [id,u] : units) {
        if (!clans.contains(u.clan) && !summonable.contains(id)) continue;
        auto* m=model(u.descriptor,u.name);
        if (!m || m->vertices.empty()) continue;
        if (m->rig && m->rig->walkSpeed>0) {
            u.walk=m->rig->walkSpeed;
            u.run=m->rig->runSpeed>0 ? m->rig->runSpeed : u.walk*1.8f;
        } else warnings.push_back("unit_speed_fallback unit="+u.name);
        float span=std::max(m->hi.x-m->lo.x,m->hi.y-m->lo.y);
        u.radius=std::clamp(span*.3f,.35f,1.6f);
        modelOf[id]=canonical(u.descriptor);
    }
    for (auto& [id,b] : buildings) {
        // Rice fields have no mesh: the game draws the crop from the Rice.UVA material.
        if (!clans.contains(b.clan) || b.riceField) continue;
        auto* m=model(b.descriptor,b.name);
        if (!m || m->vertices.empty()) continue;
        // Footprint from the static building mesh, slightly inset so lanes stay open.
        Vec2 inset{(m->hi.x-m->lo.x)*.06f,(m->hi.y-m->lo.y)*.06f};
        b.lo={m->lo.x+inset.x,m->lo.y+inset.y}; b.hi={m->hi.x-inset.x,m->hi.y-inset.y};
        buildingModelOf[id]=canonical(b.descriptor);
    }
}
}
