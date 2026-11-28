#pragma once
// Battle Realms Campaign Stories (Kenji's Journey: Dragon & Serpent, Winter of the Wolf, Tutorials),
// LTE text/subtitle table decoding, and Dialogue archive playback.
#include "sim.hpp"
#include <string>
#include <vector>
#include <unordered_map>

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

}
