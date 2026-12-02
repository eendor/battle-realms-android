#pragma once
// Battle Realms Campaign Stories (Kenji's Journey: Dragon & Serpent, Winter of the Wolf, Tutorials),
// LTE text/subtitle table decoding, and Dialogue archive playback.
#include "sim.hpp"
#include <string>
#include <vector>
#include <unordered_map>
#include <map>
#include <set>
#include <span>

namespace br {

enum class CampaignId : uint8_t { KenjiDragon, KenjiSerpent, WinterOfTheWolf, Tutorials };

struct LteTable {
    std::unordered_map<uint32_t, std::string> strings;
    std::string get(uint32_t id) const {
        auto it = strings.find(id);
        return it == strings.end() ? std::string{} : it->second;
    }
};
LteTable parseLte(View bytes);

struct DialogueCue {
    float triggerSeconds{0};
    std::string speaker;
    std::string portrait;
    std::string text;
    std::string archive;   // e.g. "Sound/Dialogue/Kenji_Dialogue.H2O"
    std::string wavHint;   // optional substring match inside archive
    bool shown{false};
};

struct MissionDef {
    std::string id;        // unique mission key, e.g. "dragon_1a"
    CampaignId campaign{CampaignId::KenjiDragon};
    int chapter{1};
    std::string title;
    std::string mapFile;   // inside Levels/Levels_Single.H2O
    std::string briefing;
    std::string objective;
    int playerClan{0};     // 0 Dragon, 2 Lotus, 3 Serpent, 5 Wolf
    int enemyClan{3};
    std::string heroSymbol;     // e.g. "UNIT_H_KENJI_1" or "UNIT_H_GRAYBACK"
    std::string enemyAiProfile; // e.g. "shinja", "zymeth", "lotus"
    int enemyCount{1};          // 1..3 enemy AI factions
    bool heroMustSurvive{true};
    bool hasAlignmentChoice{false}; // Mission 1A: choose Dragon (peasants) or Serpent (bandits)
    int startingTown{1};
    int startingArmy{1};
    std::vector<DialogueCue> cues;
};

// Returns all playable chapters for the requested story campaign.
const std::vector<MissionDef>& campaignMissions(CampaignId id);
const MissionDef* findMission(const std::string& id);

// Loads a single-player campaign terrain from Levels/Levels_Single.H2O.
Terrain loadCampaignTerrain(const OpenAsset& open, const std::string& mapName);

// Active campaign mission controller: spawns story heroes, runs dialogue cues & tracks objectives.
class CampaignRunner {
public:
    CampaignRunner(const MissionDef& mission, sim::World& world);
    // Returns a newly triggered dialogue cue (if any) on this tick.
    const DialogueCue* update(sim::World& world);
    const MissionDef& mission() const { return mission_; }
    std::string objectiveStatus(const sim::World& world) const;
    int heroEntityId() const { return heroId_; }
    bool alignmentPromptActive() const { return mission_.hasAlignmentChoice && !alignmentChosen_ && elapsed_ >= 4.f; }
    void chooseAlignment(bool dragonPath) { alignmentChosen_ = true; choseDragon_ = dragonPath; }
    bool choseDragon() const { return choseDragon_; }
private:
    MissionDef mission_;
    int heroId_{-1};
    float elapsed_{0};
    bool alignmentChosen_{false};
    bool choseDragon_{true};
    bool waveSent_{false};
};

// Original declarative scenario format. All values are validated before use.
enum class MissionKind { Unit, Building, Any };
enum class ObjectiveState { Active, Complete, Failed, Pending };
enum class ObjectiveClass { Primary, Secondary, Bonus };
struct MissionObjective {
    std::string id, text;
    ObjectiveClass category{};
    ObjectiveState state{};
    std::vector<std::string> sites;
};
struct MissionZone { std::string id; int anchor{-1}; Vec2 point{}; float radius{}; std::string landmark; };
struct MissionSelector { int owner{-2}; MissionKind kind{MissionKind::Any}; std::string type{"any"}, group{"*"}; };
enum class ConditionKind { Timer, Interval, Enter, Exit, Count, Death, Resource, Flag, Counter, Inside, Mounted, Garrisoned, Researched, FireOut, Harvest };
struct MissionCondition {
    ConditionKind kind{};
    MissionSelector select;
    std::string key, comparison{">="};
    int player{}, value{};
    uint64_t ticks{};
};
enum class MissionActionKind { Spawn, Order, Objective, Reveal, Conceal, Flag, Counter, Dialogue, Music, Focus, Victory, Defeat, Transfer, Ignite, Remove, Points };
struct MissionAction {
    MissionActionKind kind{};
    MissionSelector select;
    std::string key, value, text, archive, member;
    int player{}, amount{};
    bool subtitleOnly{};
};
struct MissionTrigger {
    std::string id;
    bool repeat{};
    std::vector<MissionCondition> conditions;
    std::vector<MissionAction> actions;
};
struct MissionScript {
    std::string id, title, mapFile, briefing, unlockAfter;
    std::string section{"Operations"}, heroType;
    struct CastSlot { int owner; std::string group; };
    std::map<int,CastSlot> cast;
    struct Branch { std::string label, targetGroup, unlock; };
    std::vector<Branch> branches;
    int goal{-1};
    int playerClan{}, enemyClan{3};
    uint32_t seed{1};
    uint64_t fingerprint{};
    std::vector<MissionZone> zones;
    std::vector<MissionObjective> objectives;
    std::vector<MissionTrigger> triggers;
};
std::vector<MissionScript> parseMissionScripts(std::string_view text);
const MissionScript* nextMission(std::span<const MissionScript> scripts,const MissionScript& current,
                                 const std::set<std::string>& completed,const std::string& branch);
void resolveChapterText(std::vector<MissionScript>& chapters,const Rules& rules,const OpenAsset& open);
struct MissionCue {
    MissionActionKind kind{};
    DialogueCue dialogue;
    std::string music;
    Vec2 point{};
};
class MissionRuntime {
public:
    MissionRuntime(const MissionScript& script,sim::World& world);
    void update(sim::World& world);
    void issue(const sim::Command& command,sim::World& world);
    int alignmentTarget(bool dragon,const sim::World& world) const;
    std::string alignmentUnlock() const;
    std::vector<Vec2> activeObjectiveSites() const;
    const MissionScript& script() const { return script_; }
    const std::vector<MissionObjective>& objectives() const { return objectives_; }
    int counter(const std::string& key) const;
    const std::vector<int>& group(const std::string& key) const;
    std::vector<MissionCue> takeCues();
    std::string save() const;
    void restore(std::string_view data,const sim::World& world);
    uint64_t lastTick() const { return lastTick_; }
    const std::string& music() const { return music_; }
    Vec2 zoneCenter(const std::string& id) const { return centers_.at(id); }
private:
    struct TriggerState {
        bool fired{}, armed{true};
        uint64_t lastFire{};
        std::vector<std::set<int>> occupants;
    };
    MissionScript script_;
    std::vector<MissionObjective> objectives_;
    std::map<std::string,Vec2> centers_;
    std::map<std::string,int> counters_;
    std::map<std::string,std::vector<int>> groups_;
    std::vector<TriggerState> states_;
    std::vector<MissionCue> cues_;
    std::string music_;
    uint64_t lastTick_{};
    bool initialized_{};
    std::vector<int> select(const MissionSelector&,const sim::World&,bool dead=false) const;
    bool condition(const MissionCondition&,TriggerState&,size_t,const sim::World&);
    void action(const MissionAction&,sim::World&);
    const MissionZone& zone(const std::string& key) const;
};

struct MissionJournalEntry { uint64_t tick{}; sim::Command command; };
struct MissionSave {
    std::string missionId, runtime;
    uint64_t fingerprint{}, tick{}, worldHash{};
    std::vector<MissionJournalEntry> commands;
};
std::string encodeMissionSave(const MissionSave& save);
MissionSave decodeMissionSave(std::string_view data);
void replayMission(const MissionSave& save,sim::World& world,MissionRuntime& runtime);
// Atomic filesystem persistence; paths are supplied by the application's private storage.
void writeMissionFile(const std::string& path,std::string_view text);
std::string readMissionFile(const std::string& path);
std::set<std::string> readMissionProgress(const std::string& path);
void completeMission(const std::string& path,const std::string& id,const std::string& alignment={});

}
