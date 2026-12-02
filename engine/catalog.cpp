#include "sim.hpp"
#include "visual_fx.hpp"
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
    w.poisonDamage=float(num(r,"PoisonDamage")); w.poisonSeconds=float(num(r,"PoisonTime"));
    w.heightDiff=float(num(r,"HeightDifferential",1.2)); w.up=float(num(r,"UpMultiplier",1)); w.down=float(num(r,"DownMultiplier",1));
    w.cls=whole(r,"Class"); w.damageClass=whole(r,"DamageClass"); w.projectile=whole(r,"AssociatedProjectile");
    if (w.projectile>=0 && rules->projectiles.contains(w.projectile)) {
        const auto& p=rules->projectiles.at(w.projectile);
        w.projectileSpeed=std::max(1.f,float(num(p,"Speed",20)));
        w.gravity=float(num(p,"Gravity",6));
        w.launchHeight=std::max(0.f,float(num(p,"LaunchHeight")));
        w.homing=whole(p,"TrackUnitFlag",1)!=0;
    }
    return w;
}

Catalog Catalog::build(const Rules& rules) {
    Catalog c;
    c.rules=&rules;
    c.cropCapacity=int(std::clamp(num(rules.world,"CropStock",60),5.,10000.)*1000);
    c.cropGrowPerTick=int(std::clamp(num(rules.world,"CropRegrowPerSecond",.2),.02,10.)*1000/TickHz);
    c.cropWaterGrowPerTick=int(std::clamp(num(rules.world,"WateredCropRegrowPerSecond",.6),.02,20.)*1000/TickHz);
    auto descriptor=[&](int model) -> std::string {
        if (model<0 || !rules.models.contains(model)) return {};
        return rules.models.at(model).text("FileName");
    };
    for (const auto& [id,row]:rules.projectiles) {
        ProjectileArt art;
        art.artType=whole(row,"ArtType"); art.artId=whole(row,"ArtID");
        art.inFlightEffect=whole(row,"EffectInFlight");
        art.motionTrailBeam=whole(row,"MotionTrailBeam",0)>0;
        art.scale=std::clamp(float(num(row,"ScaleInitial",1)),.1f,4.f);
        if (art.artType==2) {
            art.descriptor=descriptor(art.artId);
            // Compatibility substitute, not a claim of the missing descriptor's
            // geometry. Prefer the exact declared model whenever it is installed.
            if (canonical(art.descriptor)=="channeler_raven.lmd")
                art.alternateDescriptor=descriptor(330);
        } else if (art.artType==1) {
            if (auto m=rules.materials.find(art.artId); m!=rules.materials.end()) {
                art.material=m->second.text("RelativePath")+"/"+m->second.text("FileName");
                if (row.contains("UVAFile")) art.uva=m->second.text("RelativePath")+"/"+row.text("UVAFile");
            }
        }
        c.projectileArt.emplace(id,std::move(art));
    }
    // Abilities and gear
    for (const auto& [id,r] : rules.abilities) {
        Ability a; a.type=id; a.usage=whole(r,"UsageType",0);
        a.toggle=whole(r,"Toggleable",0); a.autoOff=whole(r,"AutoToggleOffAfterFirstUse",0);
        a.invulnerable=whole(r,"Invulnerability",0); a.immobile=whole(r,"DisableMobility",0);
        a.affectEnemies=whole(r,"AffectEnemyItems",0); a.affectAllies=whole(r,"AffectAlliedItems",0);
        a.affectUnits=whole(r,"AffectUnits",0); a.affectBuildings=whole(r,"AffectBuildings",0);
        a.charges=whole(r,"LimitedCharges",0); a.setWeapon=whole(r,"SetWeapon",-1);
        a.createMagic=whole(r,"CreateMagicAtTarget",-1); a.magicObject=whole(r,"MagicObject",-1);
        a.range=float(num(r,"Range")); a.staminaMin=float(num(r,"MinStaminaRequired")); a.staminaCost=float(num(r,"StaminaCost"));
        a.staminaDrain=float(num(r,"StaminaDrainRate"));
        a.duration=std::max(0.f,float(num(r,"DurationOfEffect",0))*.001f);
        a.moveMult=float(num(r,"MoveTimeScaleMultiplier",1));
        if (a.moveMult<=0) a.moveMult=1;
        a.attackMult=float(num(r,"AttackTimeScaleMultiplier",1));
        if (a.attackMult<=0) a.attackMult=1;
        a.damageMult=float(num(r,"DamageMultiplier",1));
        if (a.damageMult<=0) a.damageMult=1;
        a.losMult=float(num(r,"LOSMultiplier",1));
        if (a.losMult<=0) a.losMult=1;
        static constexpr const char* armApply[]={"ApplyBluntArmorMultiplier","ApplyCuttingArmorMultiplier","ApplyExplosiveArmorMultiplier",
            "ApplyFireArmorMultiplier","ApplyMagicalArmorMultiplier","ApplyPiercingArmorMultiplier"};
        static constexpr const char* armVal[]={"BluntArmorMultiplier","CuttingArmorMultiplier","ExplosiveArmorMultiplier",
            "FireArmorMultiplier","MagicalArmorMultiplier","PiercingArmorMultiplier"};
        for (int k=0;k<6;++k) if (whole(r,armApply[k],0)) a.armorDelta[k]=float(num(r,armVal[k],0));
        a.disableOrders=whole(r,"DisableOrderProcessing",0)!=0;
        a.disableAttack=whole(r,"DisableAttackCapable",0)!=0;
        a.conceal=whole(r,"Concealment",0)!=0;
        a.revealStealth=whole(r,"RevealConcealedEnemiesInLOS",0)!=0 || whole(r,"RevealAllConcealedEnemies",0)!=0;
        a.killSelf=whole(r,"KillSelf",0)!=0;
        a.dot=whole(r,"ApplyDamageOverTime",0)!=0;
        // Optional extension columns in an independently authored rules workbook.
        a.cleanse=whole(r,"CleanseHarmfulEffects",0)!=0;
        a.consumeCorpse=whole(r,"ConsumeCorpse",0)!=0;
        a.targetRange=std::max(0.f,float(num(r,"TargetRange",0)));
        a.summonLifetime=std::max(0.f,float(num(r,"SummonLifetime",0)));
        a.summonRiceUpkeep=std::max(0.f,float(num(r,"SummonRiceUpkeep",0)));
        a.shareDamage=std::clamp(float(num(r,"DamageSharePercent",
            whole(r,"RedirectDamageFromSourceToTarget",0) ? 100 : 0))/100.f,0.f,1.f);
        a.knockback=std::max(0.f,float(num(r,"KnockbackStrength",0)));
        a.stealRice=std::max(0.f,float(num(r,"StealRice",0)));
        a.stealWater=std::max(0.f,float(num(r,"StealWater",0)));
        a.removeEnemyUpgrade=whole(r,"RemoveEnemyUpgrade",0)!=0;
        a.upgradeRefund=std::clamp(float(num(r,"GainPercentageCostOfEnemyUpgrade",0))/100.f,0.f,1.f);
        a.contagionRadius=std::clamp(float(num(r,"ContagionRadius",a.dot && std::any_of(a.armorDelta.begin(),a.armorDelta.end(),
            [](float v){return v>0;}) ? 3.f : 0.f)),0.f,20.f);
        a.contagionInterval=std::clamp(float(num(r,"ContagionInterval",1)),.1f,20.f);
        a.regenMult=whole(r,"ApplyHealthRegenerationMultiplier",0) ?
            std::clamp(float(num(r,"HealthRegenerationMultiplier",1)),0.f,10.f) : 1.f;
        a.regenPerSecond=std::clamp(float(num(r,"RegenerationPerSecond",0)),0.f,100.f);
        a.feral=whole(r,"FeralTransformation",0)!=0;
        a.reactiveArmor=std::clamp(float(num(r,"ReactiveArmorPercent",0))/100.f,0.f,.9f);
        a.reactiveDuration=std::clamp(float(num(r,"ReactiveArmorDuration",3)),.1f,30.f);
        a.companionHowl=whole(r,"PackMasterWolfHowl",0)!=0;
        a.sourceEffect=whole(r,"ParticleEffectAtSource",-1); a.targetEffect=whole(r,"ParticleEffectAtAffectedItem",-1);
        if (whole(r,"CreateUnit",0)) { a.createUnit=whole(r,"CreatedUnitType",-1); a.maxCreated=std::max(1,whole(r,"MaxCreatedUnits",1)); }
        if (whole(r,"AddStamina",0)) a.staminaAdd=float(num(r,"StaminaPercentageToAdd",0));
        a.yinyangCost=float(num(r,"YinCost",0)+num(r,"YangCost",0));
        a.riceCost=whole(r,"RiceCost",0); a.waterCost=whole(r,"WaterCost",0);
        if (whole(r,"AddHealth",0)) { a.healthPercent=float(num(r,"HealthPercentageToAdd")); a.healOverTime=whole(r,"HealthAddedOverTime",0); }
        static constexpr std::pair<const char*,const char*> direct[]={
            {"ApplyBluntDamage","BluntDamage"},{"ApplyCuttingDamage","CuttingDamage"},{"ApplyExplosiveDamage","ExplosiveDamage"},
            {"ApplyFireDamage","FireDamage"},{"ApplyMagicalDamage","MagicalDamage"},{"ApplyPiercingDamage","PiercingDamage"}};
        float strongest=0;
        for (int k=0;k<6;++k) if (whole(r,direct[k].first,0)) {
            float damage=std::max(0.f,float(num(r,direct[k].second)));
            a.damage+=damage;
            if (damage>strongest) { strongest=damage; a.damageClassIndex=float(k); }
            if (k==3) a.fire=std::clamp(damage/100.f,0.f,1.f);
        }
        c.abilities[id]=a;
    }
    for (const auto& [id,r]:rules.magicObjects) {
        MagicKind m; m.type=id; m.effect=whole(r,"ParticleEffect",-1);
        m.maxPerPlayer=std::max(0,whole(r,"MaxPerPlayer",0));
        m.abilities={whole(r,"Ability1",-1),whole(r,"Ability2",-1)};
        m.radius=std::clamp(float(num(r,"LOS",4)),1.f,24.f);
        float duration=0;
        for (int ab:m.abilities) if (c.abilities.contains(ab)) {
            const auto& a=c.abilities.at(ab);
            if (a.range>0) m.radius=std::clamp(a.range,1.f,24.f);
            duration=std::max(duration,a.duration);
        }
        m.duration=std::clamp(float(num(r,"LifetimeSeconds",duration>0 ? duration : 10)),.5f,120.f);
        c.magicObjects[id]=m;
    }
    std::map<std::string,int> buildingBySquash;
    for (const auto& [id,sym] : rules.buildingSymbols) buildingBySquash[squash(sym)]=id;
    auto findBuilding=[&](const std::string& sym) -> int {
        auto it=buildingBySquash.find(squash(sym));
        return it!=buildingBySquash.end() ? it->second : -1;
    };
    for (const auto& [id,r] : rules.gear) {
        GearKind g; g.type=id; g.ability=whole(r,"AbilityType"); g.rice=whole(r,"RiceCost",0); g.water=whole(r,"WaterCost",0);
        g.seconds=float(num(r,"Time",5)); g.name=r.contains("ButtonUVA") ? r.text("ButtonUVA") : "";
        auto acq=whole(r,"AcquisitionType");
        if (acq<0) {
            g.innate=true;
        } else if (rules.acquisitionSymbols.contains(acq)) {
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
                int bld=findBuilding(std::string("BUILDING_")+letter+"_"+what);
                // Fix workbook acquisition symbol mismatches & non-building clan rules:
                if (bld<0 && sym=="BATTLE_GEAR_ACQUIRE_SERPENT_METAL_WORKS") bld=findBuilding("BUILDING_S_METALSHOP");
                else if (bld<0 && (what.starts_with("BROTHER") || what=="EAT_PEASANT")) {
                    bld=findBuilding("BUILDING_L_BROTHERSCRYPT");
                    if (what=="EAT_PEASANT") g.eatPeasant=true;
                } else if (bld<0 && sym=="BATTLE_GEAR_ACQUIRE_LOTUS_THIRDTRAIN") bld=findBuilding("BUILDING_L_TRAININGYARD");
                else if (bld<0 && sym=="BATTLE_GEAR_ACQUIRE_WOLF_DRUIDESS_BLESSING") bld=findBuilding("BUILDING_W_CAIRN");
                g.building=bld;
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
        b.stables=b.symbol.ends_with("_STABLES"); b.watchtower=b.symbol.ends_with("_WATCHTOWER");
        b.wolvesDen=b.symbol.ends_with("_WOLVESDEN"); b.townSquare=b.symbol.ends_with("_TOWNSQUARE");
        b.dropOff=b.hut || b.townSquare;
        b.upgradeTo=whole(r,"UpgradeToType",-1);
        b.upgradeRice=whole(r,"UpgradeRiceCost",0); b.upgradeWater=whole(r,"UpgradeWaterCost",0);
        b.dockUnit=whole(r,"UnitToDock",-1); b.dockCount=whole(r,"DockingUnitCount",0);
        b.dockAbility=whole(r,"DockedAbility",-1); b.dockSpawn=whole(r,"DockingUnitToSpawn",-1);
        b.dockTime=float(num(r,"DockingTrainingTime",25));
        b.companionTime=std::clamp(float(num(r,"CompanionTrainingTime",10)),.1f,120.f);
        b.companionRecruitRange=std::clamp(float(num(r,"CompanionRecruitRange",12)),2.f,40.f);
        if (rules.training.contains(id)) b.slots=rules.training.at(id);
        if (rules.prerequisites.contains(id)) b.prerequisites=rules.prerequisites.at(id);
        b.aiPriority=whole(r,"AIBuildingPriority",99); b.aiMax=whole(r,"AIMaxDefault",1);
        b.aiClass=whole(r,"AIBuildingClass",-1); b.aiFirstPass=whole(r,"AIMustHaveFirstPass",0);
        c.buildings[id]=b;
    }
    // Techniques from Data_Techniques (attached to their clan's research buildings via AssociatedBuilding)
    for (const auto& [id,r] : rules.techniques) {
        int bld=whole(r,"AssociatedBuilding",-1);
        if (bld<0 || !c.buildings.contains(bld)) continue;
        TechniqueKind tk; tk.type=id; tk.building=bld; tk.clan=c.buildings.at(bld).clan;
        tk.rice=0; tk.water=0; tk.yinyang=std::max(0,whole(r,"Cost",1));
        tk.seconds=std::max(Dt,float(num(r,"Time",20)));
        if (r.contains("Portrait")) tk.icon=r.text("Portrait");
        // Derive clean display name from Portrait UVA (e.g. "Dragon\Dragon_Button_Arrow_Craftsmanship.UVA" -> "Arrow Craftsmanship").
        std::string nm=tk.icon;
        if (auto sl=nm.find_last_of("/\\"); sl!=nm.npos) nm=nm.substr(sl+1);
        if (auto dt=nm.rfind('.'); dt!=nm.npos) nm.resize(dt);
        if (auto bp=nm.find("_Button_"); bp!=nm.npos) nm=nm.substr(bp+8);
        for (char& ch : nm) if (ch=='_') ch=' ';
        tk.name=nm.empty() ? ("Technique "+std::to_string(id)) : nm;
        tk.entireClan=whole(r,"AffectEntireClan"); tk.weaponSlot=whole(r,"WeaponSlotAffected1");
        tk.trainingBuilding=whole(r,"TrainBuildingType1"); tk.longParam=whole(r,"LongParam1",0);
        tk.abilities={whole(r,"AbilityAffected1"),whole(r,"AbilityAffected2")};
        for (size_t i=0;i<tk.effects.size();++i) {
            auto n=std::to_string(i+1);
            tk.units[i]=whole(r,("Unit"+n).c_str());
            tk.effects[i]={Tech(whole(r,("Effect"+n).c_str())),float(num(r,("FloatParam"+n).c_str()))};
        }
        c.techniques[id]=tk;
        c.buildings[bld].techniques.push_back(id);
    }
    std::set<int> heroes;
    for (const auto& [id,b] : c.buildings) if (b.keep) for (auto& s : b.slots) if (s.input<0) heroes.insert(s.output);
    c.horseWildType=rules.unitCode("UNIT_U_WILDHORSE");
    c.horseTrainedType=rules.unitCode("UNIT_U_TRAINEDHORSE");
    c.wolfType=rules.unitCode("UNIT_U_WOLF");
    // Units
    for (const auto& [id,r] : rules.units) {
        UnitKind u; u.type=id; u.clan=whole(r,"Clan"); u.cls=whole(r,"UnitClass"); u.model=whole(r,"ModelType");
        u.name=r.text("Name"); u.descriptor=descriptor(u.model);
        if (r.contains("UnitPortrait")) u.portrait=r.text("UnitPortrait");
        u.hp=float(num(r,"MaxHealth",100)); u.regen=float(num(r,"HealthRecoveryRate")); u.regenCap=float(num(r,"MaxHealthRecovery",1));
        u.stamina=float(num(r,"MaxFatigue",100)); u.recovery=float(num(r,"FatigueRecovery")); u.runDrain=float(num(r,"StaminaWhenRunning"));
        u.initialStamina=std::clamp(float(num(r,"InitialFatigue",u.stamina)),0.f,u.stamina);
        u.initialHealthPercent=std::clamp(float(num(r,"InitialHealth",100)),0.f,100.f);
        u.los=float(num(r,"LOS",16)); u.losForest=float(num(r,"LOSForestMult",.5));
        u.up=float(num(r,"AscendHillMultiplier",1)); u.down=float(num(r,"DescendHillMultiplier",1));
        static constexpr const char* ground[]={"DirtSpeedMultiplier","ForestSpeedMultiplier","GrassSpeedMultiplier",
            "MudSpeedMultiplier","RiceSpeedMultiplier","RockSpeedMultiplier","SnowSpeedMultiplier","WaterSpeedMultiplier"};
        for (size_t k=0;k<u.ground.size();++k) u.ground[k]=float(num(r,ground[k],1));
        u.armor=armor(r);
        u.melee=c.weapon(whole(r,"MeleeWeapon")); u.missile=c.weapon(whole(r,"MissileWeapon"));
        u.primary=whole(r,"PrimaryWeapon"); u.secondary=whole(r,"SecondaryWeapon");
        if (u.missile.valid() && u.missile.cls==1) std::swap(u.melee,u.missile);
        u.rice=whole(r,"RiceTrainCost",0); u.water=whole(r,"WaterTrainCost",0); u.yinyang=whole(r,"YinYangTrainCost",0);
        u.deathYY=whole(r,"DeathYinYangAwarded",0);
        u.attacks=whole(r,"AttackCapable",1)!=0 && (u.melee.valid() || u.missile.valid());
        u.peasant=u.cls==rules.peasantClass; u.hero=heroes.contains(id);
        u.mountType=whole(r,"Mount",-1);
        u.mountSpeed=std::clamp(float(num(r,"MountedSpeedMultiplier",1.55)),1.f,3.f);
        u.chargeBonus=std::clamp(float(num(r,"MountedChargeBonus",.5)),0.f,3.f);
        u.chargeDistance=std::clamp(float(num(r,"MountedChargeDistance",4)),1.f,20.f);
        u.trampleDamage=std::clamp(float(num(r,"MountedTrampleDamage",6)),0.f,100.f);
        u.canEnterWatchtower=whole(r,"CanEnterWatchtower",0)!=0;
        u.spooksHorses=whole(r,"SpooksHorses",0)!=0;
        u.numOwnedWolves=whole(r,"NumOwnedWolves",0);
        u.companionBonus=std::clamp(float(num(r,"CompanionDamageBonus",.1)),0.f,1.f);
        u.companionRange=std::clamp(float(num(r,"CompanionBuffRange",6)),1.f,20.f);
        // The installed damage-effect profile indicates which units bleed.
        // Independent rulesets may explicitly override it with Organic.
        u.organic=id==c.horseWildType || id==c.horseTrainedType || id==c.wolfType;
        for (const char* field : {"DamageEffectCutting","DamageEffectPiercing","DamageEffectBlunt",
                                  "DamageEffectFire","DamageEffectExplosive","DamageEffectMagical"}) {
            int effect=whole(r,field,-1);
            if (!rules.effects.contains(effect)) continue;
            std::string name=rules.effects.at(effect).text("Name")+" "+rules.effects.at(effect).text("FileName");
            std::transform(name.begin(),name.end(),name.begin(),[](unsigned char ch){return char(std::tolower(ch));});
            if (name.find("blood")!=std::string::npos) u.organic=true;
        }
        u.organic=whole(r,"Organic",u.organic)!=0;
        u.defaultGear=whole(r,"DefaultBattleGear",-1);
        auto addGear=[&](int g) {
            if (g>=0 && c.gear.contains(g) && std::find(u.gear.begin(),u.gear.end(),g)==u.gear.end()) u.gear.push_back(g);
        };
        addGear(u.defaultGear);
        for (int k=1;k<=3;++k) addGear(whole(r,("BattleGear"+std::to_string(k)).c_str(),-1));
        for (const auto& [gid,g] : rules.unitGear) if (whole(g,"UnitType")==id) addGear(whole(g,"BattleGearType",-1));
        for (const auto& [iid,ir] : rules.unitInnates) if (whole(ir,"UnitType")==id && whole(ir,"AbilityType",-1)>=0) u.innates.push_back(whole(ir,"AbilityType",-1));
        // Healers: Geisha, Fan Geisha, Channeler, Druidess (or units with a healing spell/innate).
        auto sym=rules.unitSymbols.contains(id) ? rules.unitSymbols.at(id) : "";
        u.healer=(sym.find("GEISHA")!=sym.npos || sym.find("CHANNELER")!=sym.npos || sym.find("DRUIDESS")!=sym.npos);
        for (int i=1;i<=5;++i) {
            int spell=whole(r,("Spell"+std::to_string(i)).c_str());
            if ((spell!=4 && spell!=11 && spell!=16) || !rules.spells.contains(spell)) continue;
            const auto& row=rules.spells.at(spell);
            u.healer=true; u.healSpell=spell; u.healRange=float(num(row,"Range",6));
            u.healCost=float(num(row,"StaminaCost",8)); u.healMinimum=float(num(row,"MinStamina",12));
        }
        for (int k=0;k<3;++k) u.needs[k]=whole(r,("BuildingRequired"+std::to_string(k+1)).c_str());
        c.units[id]=u;
    }
    return c;
}

void Catalog::measure(ModelLibrary& library,const std::set<int>& clans,std::map<std::string,Model>& cache,
                      const std::set<int>& extraUnits,const std::set<int>& extraBuildings) {
    auto model=[&](const std::string& name,const std::string& label,bool rigidAllowed=false) -> const Model* {
        if (name.empty()) return nullptr;
        auto key=canonical(name);
        if (auto it=cache.find(key); it!=cache.end()) return &it->second;
        try {
            return &cache.emplace(key,library.load(name,label,warnings,rigidAllowed)).first->second;
        } catch (const std::exception& e) {
            warnings.push_back("model_missing descriptor="+name+" reason="+e.what());
            cache.emplace(key,Model{});
            return nullptr;
        }
    };
    std::set<int> summonable=extraUnits;
    for (auto& [id,b] : buildings) {
        if (!clans.contains(b.clan)) continue;
        if (b.keep) for (auto& s : b.slots) if (s.input<0) summonable.insert(s.output);
        if (b.dockSpawn>=0) summonable.insert(b.dockSpawn);
    }
    // Always load summoned creatures/units (Pack Master wolves, Soban Golem, Spirit Warriors, Monks, Horses)
    for (auto& [aid,ab] : abilities) if (ab.createUnit>=0) summonable.insert(ab.createUnit);
    if (horseWildType>=0) summonable.insert(horseWildType);
    if (horseTrainedType>=0) summonable.insert(horseTrainedType);
    if (wolfType>=0) summonable.insert(wolfType);
    for (auto& [id,u] : units) {
        if (!clans.contains(u.clan) && !summonable.contains(id)) continue;
        auto* m=const_cast<Model*>(model(u.descriptor,u.name));
        if (!m || m->vertices.empty()) continue;
        // Load PC Battle Realms team-color mask TGA from TEXTURE/MASK_TEXTURES/ (Data_Units).
        if (!m->mask.w && rules->units.contains(id)) {
            const auto& r=rules->units.at(id);
            std::string maskHi=r.contains("MaskTextureName_HighLOD") ? r.text("MaskTextureName_HighLOD") : "";
            std::string maskLo=r.contains("MaskTextureName") ? r.text("MaskTextureName") : "";
            if (m->isHighLod && !maskHi.empty()) m->mask=library.loadMask(maskHi);
            if (!m->mask.w && !maskLo.empty()) m->mask=library.loadMask(maskLo);
            if (!m->mask.w && !maskHi.empty()) m->mask=library.loadMask(maskHi);
        }
        if (m->rig && m->rig->walkSpeed>0) {
            u.walk=m->rig->walkSpeed;
            u.run=m->rig->runSpeed>0 ? m->rig->runSpeed : u.walk*1.8f;
        } else if (id!=horseWildType && id!=horseTrainedType && id!=wolfType) warnings.push_back("unit_speed_fallback unit="+u.name);
        float span=std::max(m->hi.x-m->lo.x,m->hi.y-m->lo.y);
        u.radius=std::clamp(span*.3f,.35f,1.6f);
        u.releaseHeight=std::max(.3f,m->height*.72f);
        u.bodyHeight=std::max(.25f,m->height*.55f);
        modelOf[id]=canonical(u.descriptor);
    }
    for (auto& [id,b] : buildings) {
        // Rice fields have no mesh: the game draws the crop from the Rice.UVA material.
        if ((!clans.contains(b.clan) && !extraBuildings.contains(id)) || b.riceField) continue;
        auto* m=const_cast<Model*>(model(b.descriptor,b.name));
        if (!m || m->vertices.empty()) continue;
        if (m->hasClip(Anim::BldgDestroy)) b.destroyTime=std::max(1.25f,m->rig->clip(Anim::BldgDestroy).duration);
        if (!m->mask.w && rules->buildings.contains(id)) {
            const auto& r=rules->buildings.at(id);
            if (r.contains("TeamTextureMaskNormal")) m->mask=library.loadMask(r.text("TeamTextureMaskNormal"));
            if (r.contains("TeamTextureMaskDamaged")) m->damagedMask=library.loadMask(r.text("TeamTextureMaskDamaged"));
        }
        Vec2 inset{(m->hi.x-m->lo.x)*.06f,(m->hi.y-m->lo.y)*.06f};
        b.lo={m->lo.x+inset.x,m->lo.y+inset.y}; b.hi={m->hi.x-inset.x,m->hi.y-inset.y};
        b.bodyHeight=std::max(.5f,m->height*.5f);
        buildingModelOf[id]=canonical(b.descriptor);
    }
    for (auto& [id,art]:projectileArt) {
        if (art.artType!=2) continue;
        std::string resolved=art.descriptor;
        if ((resolved.empty() || !library.find(resolved)) && !art.alternateDescriptor.empty() && library.find(art.alternateDescriptor)) {
            resolved=art.alternateDescriptor;
            projectileDiagnostics.push_back("projectile_art_substitute type="+std::to_string(id)+" descriptor="+art.descriptor+" actual="+resolved);
        }
        if (resolved.empty() || !library.find(resolved)) {
            projectileDiagnostics.push_back("projectile_art_fallback type="+std::to_string(id)+" descriptor="+art.descriptor+" reason="+(art.artId<0 ? "no_model_id" : "absent_model")+" visual=oriented_streak");
            continue;
        }
        auto* m=model(resolved,"projectile "+std::to_string(id),true);
        if (!m || m->vertices.empty()) continue;
        art.modelKey=canonical(resolved);
        art.axis=longModelAxis(m->vertices);
    }
}
}
