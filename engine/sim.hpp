#pragma once
// Deterministic fixed-step Skirmish simulation. Every gameplay number comes
// from Battle Realms.xlsx, the installed map/model files, or a documented
// provisional rule listed in docs/SIMULATION.md.
#include "nav.hpp"
#include "rules.hpp"
#include "scene.hpp"
#include <deque>
#include <map>
#include <set>

namespace br::sim {
constexpr int TickHz=20;
constexpr float Dt=1.f/TickHz;
constexpr float CorpseLifetime=30.f;

// Terrain compositions from the TTS tilesets (Enum_TerrainCompositionType order).
enum class Ground : uint8_t { Dirt, Forest, Grass, Mud, Rice, Rock, Snow, Water, Count };

struct Weapon {
    int type{-1};
    float damage{}, recovery{1}, minRange{}, maxRange{}, aoe{}, siege{1}, fire{};
    float heightDiff{1.2f}, up{1}, down{1};
    int cls{-1}, damageClass{-1}, projectile{-1};
    float projectileSpeed{20}, gravity{6}, launchHeight{};
    float poisonDamage{}, poisonSeconds{};
    bool homing{true};
    bool valid() const { return type>=0; }
};
struct Ability {
    int type{-1}, usage{0};
    bool toggle{}, autoOff{}, invulnerable{}, immobile{}, affectEnemies{}, affectAllies{}, affectUnits{}, affectBuildings{};
    int charges{}, setWeapon{-1}, createMagic{-1}, magicObject{-1};
    float range{}, staminaMin{}, staminaCost{}, staminaDrain{}, healthPercent{}, damage{}, damageClassIndex{-1};
    bool healOverTime{};
    // Expanded workbook ability fields: timed buffs/debuffs, stat multipliers, crowd control, unit spawns, costs.
    float duration{0}, moveMult{1}, attackMult{1}, damageMult{1}, losMult{1}, staminaAdd{0}, yinyangCost{0};
    std::array<float,6> armorDelta{};
    bool disableOrders{}, disableAttack{}, conceal{}, revealStealth{}, killSelf{}, dot{};
    int createUnit{-1}, maxCreated{0}, riceCost{0}, waterCost{0};
    // Optional generic ability extensions for authored rulesets.
    bool cleanse{}, consumeCorpse{};
    float targetRange{}, summonLifetime{}, summonRiceUpkeep{}, shareDamage{}, knockback{}, fire{};
    float stealRice{}, stealWater{}, upgradeRefund{};
    bool removeEnemyUpgrade{};
    float contagionRadius{}, contagionInterval{1.f}, regenMult{1.f}, regenPerSecond{};
    float reactiveArmor{}, reactiveDuration{3.f};
    bool feral{}, companionHowl{};
    int sourceEffect{-1}, targetEffect{-1};
};
// Enum_TechniqueEffectType (the armor order differs from Enum_DamageClassType).
enum class Tech { None=-1, Blunt, Explosive, Fire, Magic, Pierce, Slash, Charges, Duration, GearRange, StaminaCost,
    TrainCost, TrainTime, HealRate, Health, Stamina, Speed, RunCost, StaminaRate, Poison, Siege, Area, Damage,
    FireValue, Height, Range, CatchHorse, IgnoreSlopes, MissileAvoidance, RavenRecovery, TerrainSpeed, StayMounted };
struct TechniqueKind {
    int type{-1}, clan{-1}, building{-1}, rice{}, water{}, yinyang{};
    float seconds{12};
    std::string name, icon;
    struct Effect { Tech kind{Tech::None}; float value{}; };
    std::array<Effect,4> effects{};
    std::array<int,4> units{-1,-1,-1,-1};
    std::array<int,2> abilities{-1,-1};
    int entireClan{-1}, weaponSlot{-1}, trainingBuilding{-1}, longParam{};
    bool affects(int type,int clanId) const {
        return (entireClan>=0 && entireClan==clanId) || std::find(units.begin(),units.end(),type)!=units.end();
    }
};
struct UnitKind {
    int type{-1}, clan{-1}, cls{-1}, model{-1};
    std::string name, descriptor, portrait;  // portrait: Data_Units UnitPortrait UVA
    float hp{100}, initialHealthPercent{100}, regen{}, regenCap{1}, stamina{100}, initialStamina{100}, recovery{}, runDrain{};
    float walk{2}, run{4}, los{16}, losForest{.5f}, radius{.45f}, up{1}, down{1};
    float releaseHeight{1.5f}, bodyHeight{1.f};
    std::array<float,size_t(Ground::Count)> ground{};
    std::array<float,6> armor{1,1,1,1,1,1};  // Enum_DamageClassType order
    Weapon melee, missile;
    int primary{-1}, secondary{-1};
    int healSpell{-1};
    float healRange{6}, healCost{8}, healMinimum{12};
    int rice{}, water{}, yinyang{}, deathYY{};
    bool attacks{true}, peasant{}, hero{}, healer{}, canEnterWatchtower{}, spooksHorses{}, organic{true};
    int mountType{-1}, defaultGear{-1}, numOwnedWolves{0};
    float companionBonus{.1f}, companionRange{6.f};
    float mountSpeed{1.55f}, chargeBonus{.5f}, trampleDamage{6.f}, chargeDistance{4.f};
    std::vector<int> gear;     // battle gear types this unit can use (including DefaultBattleGear)
    std::vector<int> innates;  // innate ability types from Data_UnitAndInnateAbilities
    std::array<int,3> needs{-1,-1,-1};
};
struct BuildingKind {
    int type{-1}, clan{-1}, model{-1};
    std::string name, symbol, descriptor, icon;  // icon: Data_Buildings BuildingPortrait UVA
    float hp{500}, los{25}, buildTime{30}, maxFire{8}, extinguish{.25f}, consume{.85f}, destroyTime{1.25f};
    float flammability{1};
    float bodyHeight{1.f};
    std::array<float,6> armor{1,1,1,1,1,1};
    Vec2 lo{-3,-3}, hi{3,3};
    int rice{}, water{};
    bool hut{}, keep{}, well{}, riceField{}, dropOff{}, unique{}, stables{}, watchtower{}, wolvesDen{}, townSquare{};
    int upgradeTo{-1}, upgradeRice{0}, upgradeWater{0};
    int dockUnit{-1}, dockCount{0}, dockAbility{-1}, dockSpawn{-1};
    float dockTime{25};
    float companionTime{10.f}, companionRecruitRange{12.f};
    std::vector<Training> slots;
    std::vector<int> prerequisites;
    std::vector<int> techniques;
    int aiPriority{99}, aiMax{1}, aiClass{-1};
    bool aiFirstPass{};
};
struct GearKind {
    int type{-1}, ability{-1}, building{-1}, rice{}, water{};
    float seconds{5};
    std::string name;
    bool innate{};       // hero/default gear automatically unlocked
    bool eatPeasant{};   // Lotus corrupted gear acquired by consuming a peasant or Crypt
};

struct MagicKind {
    int type{-1}, effect{-1}, maxPerPlayer{};
    std::array<int,2> abilities{-1,-1};
    float radius{4.f}, duration{10.f};
};
struct ProjectileArt {
    int artType{-1}, artId{-1}, inFlightEffect{-1};
    bool motionTrailBeam{};
    std::string descriptor, modelKey, alternateDescriptor, material, uva;
    float scale{1.f};
    Vec3 axis{0,1,0};
};

struct Catalog {
    std::map<int,UnitKind> units;
    std::map<int,BuildingKind> buildings;
    std::map<int,GearKind> gear;
    std::map<int,Ability> abilities;
    std::map<int,TechniqueKind> techniques;
    std::map<int,MagicKind> magicObjects;
    std::map<int,ProjectileArt> projectileArt;
    int horseWildType{-1}, horseTrainedType{-1}, wolfType{-1};
    int cropCapacity{60000}, cropGrowPerTick{10}, cropWaterGrowPerTick{30};
    const Rules* rules{};
    std::vector<std::string> warnings;
    std::vector<std::string> projectileDiagnostics; // absent external art, not a model decoding failure
    std::map<int,std::string> modelOf, buildingModelOf;  // unit/building type -> model cache key
    static Catalog build(const Rules& rules);
    // Loads the clans' rigs and meshes for root-motion speeds, radii and footprints.
    void measure(ModelLibrary& library,const std::set<int>& clans,std::map<std::string,Model>& cache,
                 const std::set<int>& extraUnits={},const std::set<int>& extraBuildings={});
    Weapon weapon(int type) const;
    const UnitKind& unit(int t) const { return units.at(t); }
    const BuildingKind& building(int t) const { return buildings.at(t); }
};

enum class Kind : uint8_t { Unit, Building };
enum class Order : uint8_t { Idle, Move, AttackMove, Attack, Gather, Deliver, Build, Repair, Enter, Extinguish, TameHorse, MountHorse, Garrison, Heal, WaterRice, Patrol, LeadHorse };
enum class Resource : uint8_t { None, Rice, Water, Irrigation };
enum class Stance : uint8_t { Default, Guard, StandGround, Passive };
enum class BuildingStage : uint8_t { Construction, Idle, Damaged, Destruction, Ruins, Removed };

struct StatusEffect {
    int ability{-1};
    float left{0};
    float moveMult{1}, attackMult{1}, damageMult{1}, losMult{1};
    std::array<float,6> armorDelta{};
    bool stunned{}, disarmed{}, concealed{}, invulnerable{};
    float dotDps{0};
    float healPerSecond{0};
    int sourcePlayer{-1};
    int linkTarget{-1};
    float shareDamage{}, linkRange{};
    float contagionRadius{}, contagionInterval{1.f}, spreadLeft{};
    float regenMult{1.f}, hitKnockback{}, reactiveArmor{}, reactiveDuration{3.f}, reactiveLeft{};
    bool feral{};
};

struct Corpse {
    int entity{-1}, owner{-1}, type{-1};
    Vec2 pos{};
    float z{}, facing{}, left{};
};

// A transient summoned effect with deterministic travel and one hit per target.
struct Sweep {
    int owner{-1}, source{-1}, ability{-1};
    Vec2 pos{}, destination{};
    float radius{}, speed{}, damage{}, knockback{}, fire{}, left{};
    int damageClass{3};
    bool affectUnits{true}, affectBuildings{true};
    std::set<int> hit;
};

enum class ZoneStyle : uint8_t { Aura, Fire, Frost, Poison, Blessing, Reveal, Shock };
struct MagicZone {
    int owner{-1}, magicType{-1}, ability{-1};
    Vec2 pos{};
    float radius{3.5f}, left{8.f}, tickAccum{0};
    float dps{0};
    int damageClass{4};
    bool reveals{}, slows{}, burns{};
    std::array<int,2> payload{-1,-1};
    int visualEffect{-1};
    ZoneStyle style{ZoneStyle::Aura};
};

struct Entity {
    int id{-1}, owner{-1}, type{-1};
    Kind kind{Kind::Unit};
    bool alive{true}, hidden{};
    Vec2 pos{}, goal{};
    float z{}, facing{}, hp{1}, maxHp{1};
    float corpseLeft{}; // dead units may be used by corpse-consuming abilities
    // Units
    Order order{Order::Idle};
    Stance stance{Stance::Default};
    Vec2 orderPoint{}, patrolOrigin{}, guardPost{}; // independent of the transient path goal
    bool patrolReturning{}, guardReturning{};
    float stagger{};
    Resource job{Resource::None};
    int target{-1}, node{-1}, buildType{-1};
    bool run{}, force{}, exhausted{}, mounted{}, invincible{};
    float horseHp{0};
    float chargeTravel{}, chargeLeft{};
    std::set<int> trampled;
    int escortHandler{-1}, escortStable{-1};
    int garrisonedIn{-1};     // Watchtower entity id when garrisoned
    int masterUnit{-1};       // owner unit id for summoned wolves
    bool companion{};
    bool raised{};
    float summonLeft{}, summonRiceUpkeep{};
    float stamina{}, cooldown{}, work{}, lastHit{-100}, animTime{};
    Anim anim{Anim::Idle};
    int carryRice{}, carryWater{};  // milli-units, compared against 1000 * clan capacity
    std::vector<Vec2> path;
    size_t step{};
    int repath{}, stuck{};
    int ability{-1}; bool abilityOn{}; int charges{};
    std::map<int,int> abilityCharges; // per-ability charge balance, persistent across selection
    std::vector<int> gearAbilities; // all usable ability IDs for this unit
    std::vector<StatusEffect> effects;
    int ignore{-1}; float ignoreUntil{};  // target found unreachable
    std::set<int> attackers;
    // Buildings
    float progress{1}, fire{}, trainLeft{}, towerCharge{1.f};
    bool complete{true};
    BuildingStage buildingStage{BuildingStage::Idle};
    float stageLeft{};
    float dockLeft{};
    float companionLeft{};
    bool dockAimed{};
    Vec2 dockTarget{};
    std::deque<int> queue;     // units waiting inside
    std::vector<int> garrison; // units garrisoned in Watchtower or docked in Monument/Tower/Throne
    int storedHorses{0};       // horses stabled in a Stables
    std::deque<float> stabledHealth;
    int training{-1}, trainSlot{-1};
    std::deque<int> produce;   // keep summons waiting for a slot
    int gearResearch{-1}; float gearLeft{};
    int techResearch{-1}; float techLeft{};
    Vec2 rally{};
    Resource rallyResource{Resource::None};
    int rallyNode{-1};
    bool rallySet{};
};
struct RiceNode {
    Vec2 pos; int owner{-1}; int field{-1}; int user{-1}; uint32_t unreachable{};
    float wateredUntil{0};
    int stock{}, capacity{60000}; uint64_t lastHarvest{}; bool active{true};
    float fullness() const { return float(stock)/std::max(1,capacity); }
};
struct Projectile {
    int owner, source, target; Weapon weapon; Vec3 from, to; float time, flight, sourceGroundZ{};
    Vec3 posAt(float f) const {
        f=std::clamp(f,0.f,1.f);
        Vec3 p=from+(to-from)*f;
        p.z+=weapon.gravity*.8f*flight*flight*f*(1-f);
        return p;
    }
    Vec3 direction(float f) const {
        Vec3 d=posAt(f+.005f)-posAt(f-.005f);
        if (dot(d,d)<1e-10f) d=to-from;
        return dot(d,d)>1e-10f ? normalized(d) : Vec3{1,0,0};
    }
    // Presentation-only wake: a short time window on the actual ballistic
    // curve, never extended behind the weapon release point.
    std::array<Vec3,4> trailPoints(float f,float seconds=.15f) const {
        f=std::clamp(f,0.f,1.f);
        float start=flight>0 ? std::max(0.f,f-std::max(0.f,seconds)/flight) : f;
        std::array<Vec3,4> points{};
        for (size_t i=0;i<points.size();++i)
            points[i]=posAt(std::lerp(f,start,float(i)/float(points.size()-1)));
        return points;
    }
};

struct Player {
    int id{}, clan{}, team{}, colorIndex{};
    std::string name;
    float rice{}, water{};
    int points{}; float score{};
    int spawnLeft{};  // milliseconds until the next peasant
    bool alive{true}, ai{};
    Vec2 start{};
    std::set<int> gear;        // purchased battle gear
    std::set<int> techniques;  // researched techniques
    int kills{}, losses{};
};
struct Event { enum Type { Spawn, Trained, Built, Died, Attack, Hit, Birds, Gear, Summon, Harvest, Defeat, Magic, Mount, Garrison, Upgrade, Explosion, Ignite, Heal, Cleanse, Raise, Link, Steal, Sacrifice, Disarm, SweepStarted, SweepHit, SummonExpired, GearSacrifice, Contagion, Companion, Feral, Armor, Blessing, Charge, Trample, Damage } type; int player; int entity; Vec2 pos; int value{}; float damage{}; Vec2 direction{}; };

struct Command {
    enum Type { Move, AttackMove, Attack, Gather, Build, Repair, Enter, Stop, SetStance, SetRun, BuyGear,
                ToggleAbility, UseAbility, Summon, CallPeasant, Extinguish,
                TameHorse, MountHorse, Dismount, Garrison, Ungarrison, TowerPower,
                BuyTechnique, UpgradeBuilding, Demolish, SelectAbility, WaterRice, Patrol, SetRally } type{Move};
    int player{};
    std::vector<int> units;
    Vec2 point{};
    int target{-1}, value{-1};
    bool force{}, flag{};
};

struct PlayerSlot {
    int clan{0};
    bool ai{true};
    int team{-1};   // -1 => unique FFA team
    int color{-1};  // -1 => default distinct color index
    std::string name;
};

struct MatchSetup {
    std::vector<std::pair<int,bool>> players;  // legacy 1v1/simple list: clan, ai
    std::vector<PlayerSlot> slots;             // full 2-8 player configuration (takes precedence if non-empty)
    int town{1}, army{2};                      // Enum_StartingTownType / ArmyType size offset (0 large .. 2 small)
    int cap{-1};                               // population cap, defaults to the clan NormalUnitCap
    uint32_t seed{1};
    bool fogOfWar{true};
    bool spawnWildlife{true};
    bool scripted{false}; // scenario defines its own initial forces and victory
};

class World {
public:
    World(const Catalog& catalog,const Map& map,const MatchSetup& setup);
    void issue(const Command& c);
    void step();
    // Queries
    const Catalog& catalog() const { return cat_; }
    const Map& map() const { return map_; }
    const Grid& grid() const { return grid_; }
    std::vector<Entity>& entities() { return ents_; }
    const std::vector<Entity>& entities() const { return ents_; }
    std::vector<Player>& players() { return players_; }
    const std::vector<Player>& players() const { return players_; }
    const std::vector<RiceNode>& rice() const { return rice_; }
    const std::vector<Projectile>& projectiles() const { return shots_; }
    const std::vector<MagicZone>& zones() const { return zones_; }
    const std::vector<Corpse>& corpses() const { return corpses_; }
    const std::vector<Sweep>& sweeps() const { return sweeps_; }
    std::vector<Event> events;  // cleared by the caller
    uint64_t tick() const { return tick_; }
    float seconds() const { return tick_*Dt; }
    int winner() const { return winner_; }
    int winningTeam() const { return winningTeam_; }
    bool isWinner(int player) const { return finished_ && player>=0 && size_t(player)<players_.size() && players_[player].team==winningTeam_; }
    bool over() const { return winner_>=-1 && finished_; }
    bool fogEnabled() const { return fogEnabled_; }
    uint64_t stateHash() const;
    Entity* get(int id) { return id>=0 && size_t(id)<ents_.size() && ents_[id].alive ? &ents_[id] : nullptr; }
    const Entity* get(int id) const { return id>=0 && size_t(id)<ents_.size() && ents_[id].alive ? &ents_[id] : nullptr; }
    // Feedback events can refer to a dead entity in the same simulation tick.
    const Entity* entityRecord(int id) const {
        return id>=0 && size_t(id)<ents_.size() && ents_[id].id==id ? &ents_[id] : nullptr;
    }
    int population(int player) const;
    int cap(int player) const;
    int riceCap(int player) const;
    int waterCap(int player) const;
    bool canPlace(int player,int type,Vec2 at) const;
    bool canAfford(int player,int rice,int water) const;
    bool prerequisitesMet(int player,int buildingType) const;
    bool hasComplete(int player,int buildingType) const;
    int count(int player,int buildingType,bool completeOnly) const;
    bool visible(int player,Vec2 p) const;
    bool explored(int player,Vec2 p) const;
    std::optional<uint8_t> fogState(int player,Vec2 p) const;
    bool sees(int player,const Entity& e) const;
    Ground ground(Vec2 p) const;
    float radius(const Entity& e) const;
    Vec2 edgeTowards(const Entity& building,Vec2 from) const;
    bool isEnemy(int a,int b) const { return a!=b && a>=0 && b>=0 && size_t(a)<players_.size() && size_t(b)<players_.size() && players_[a].team!=players_[b].team; }
    int spawnUnit(int player,int type,Vec2 at);
    int placeBuilding(int player,int type,Vec2 at,bool complete);
    bool gearReady(const Entity& u) const;
    bool abilityReady(const Entity& u,int abilityId) const;
    bool canCastAbility(const Entity& u,int abilityId) const;
    bool dockReady(const Entity& b) const;
    int sacrificeCandidate(const Entity& b) const;
    int ownedCompanions(int master) const;
    int trainingCandidate(const Entity& building,int output) const;
    int fogWidth() const { return fogW_; }
    int fogHeight() const { return fogH_; }
    const std::vector<uint8_t>& fog(int player) const { return fog_[player]; }  // 0 unknown 1 explored 2 visible
    uint32_t random();
    float multiplier(const Entity& attacker,const Entity& target,const Weapon& w) const;
    Weapon researchedWeapon(const Entity& u,Weapon weapon) const;
    void destroy(int id) { if (auto* e=get(id)) killed(*e,-1); }  // scenario setup and scripted removal
    void finishCampaign(int winningTeam);
    void missionFog(int player,Vec2 center,float radius,bool reveal);
    bool transferMissionEntity(int id,int owner);
    int repairs() const { return repairs_; }  // non-finite unit positions repaired by sanitize()
private:
    const Catalog& cat_;
    const Map& map_;
    Grid grid_;
    std::vector<Entity> ents_;
    std::vector<Player> players_;
    std::vector<RiceNode> rice_;
    std::vector<Projectile> shots_;
    std::vector<MagicZone> zones_;
    std::vector<Corpse> corpses_;
    std::vector<Sweep> sweeps_;
    std::vector<Ground> ground_;
    std::vector<std::vector<uint8_t>> fog_;
    int fogW_{}, fogH_{};
    uint64_t tick_{};
    uint32_t rng_;
    int cap_{};
    int winner_{-2}, winningTeam_{-2};
    bool finished_{};
    bool fogEnabled_{true};
    bool scripted_{};
    struct FogOverride { int player; Vec2 center; float radius; bool reveal; };
    std::vector<FogOverride> missionFog_;
    void applyMissionFog();
    int repairs_{};
    float techValue(int owner,int type,Tech effect,int subject=-1) const;
    void refreshResearch(Entity& unit,int previousOwner,const TechniqueKind* changed=nullptr,int sign=0);
    float trainingTime(const Entity& building,const Training& slot) const;
    void stepBody();
    void sanitize();
    void think(Entity& u);
    void thinkWildlife(Entity& u);
    void updateCrops();
    void resetCharge(Entity& u);
    int nearestStable(const Entity& u) const;
    void updateZones();
    void updateContagion();
    void updateCompanion(Entity& u);
    bool produceCompanion(Entity& b,const BuildingKind& k);
    void updateSweeps();
    void updateCorpsesAndSummons();
    void updateEffects(Entity& u);
    void moveUnit(Entity& u,float speed);
    bool travel(Entity& u,Vec2 to,float reach);
    bool approach(Entity& u,Vec2 to,float reach);
    void setPath(Entity& u,Vec2 to);
    void attack(Entity& u,Entity& t);
    void impact(const Entity& source,int target,Vec2 at,const Weapon& w,bool splash);
    void knockback(Entity& target,Vec2 at,Vec2 fallback,float strength);
    void updateBuildingStages();
    void damage(Entity& t,float amount,int damageClass,int sourcePlayer,int sourceEntity,bool allowLink=true);
    const Weapon& weaponFor(const Entity& u,float distance) const;
    int nearestEnemy(const Entity& u,float range) const;
    int nearestDropOff(const Entity& u) const;
    int findRice(const Entity& u);
    std::optional<Vec2> waterPoint(const Entity& u) const;
    bool waterSource(Vec2 at,int owner) const;
    void updateBuilding(Entity& b);
    void updateProjectiles();
    Vec3 projectileAim(const Entity& e) const;
    void launchProjectile(const Entity& source,const Entity& target,const Weapon& weapon,float flight);
    void updateFog();
    void spawnPeasants();
    void killed(Entity& e,int byPlayer);
    void award(int player,float score);
    void checkVictory();
    void startTraining(Entity& b);
    void finishTraining(Entity& b);
    void applyRally(Entity& u,const Entity& building);
    void block(const Entity& b,bool on);
    float speedOf(const Entity& u) const;
    void applyAbility(Entity& u,const Ability& a,Vec2 at,int target);
    void applyEffectTo(Entity& target,const Ability& effectAbility,int sourcePlayer);
    void castDock(Entity& b,const BuildingKind& k);
    void initUnitAbilities(Entity& u);
    Weapon swapped_;
};

// Fill the map with players using authored starts, workbook towns and armies.
std::vector<Vec2> startPositions(const Map& map,size_t players);
}
