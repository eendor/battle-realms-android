#include "campaign.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>
#include <iomanip>
#include <charconv>
#include <fstream>
#include <filesystem>
#include <limits>

namespace br {

LteTable parseLte(View bytes) {
    LteTable out;
    if (bytes.size() < 8) return out;
    Reader r(bytes);
    uint32_t ver = r.get<uint32_t>();
    if (ver != 1) return out;
    uint32_t count = r.get<uint32_t>();
    for (uint32_t i = 0; i < count && r.left() >= 5; ++i) {
        uint32_t id = r.get<uint32_t>();
        std::string text = r.string();
        out.strings.emplace(id, std::move(text));
    }
    return out;
}

Terrain loadCampaignTerrain(const OpenAsset& open, const std::string& mapName) {
    Terrain out;
    Archive maps(open("Levels/Levels_Single.H2O"));
    out.map = parseMap(maps.read(mapName));
    try {
        auto tts = open("Terrain/" + out.map.tileset + ".tts");
        out.map.applyTileset(readAll(tts));
    } catch (const std::exception& e) {
        out.map.composition.fill(-1);
        out.warnings.emplace_back("tileset path=" + out.map.tileset + ".tts reason=" + e.what());
    }
    Archive terrain(open("Terrain/" + out.map.tileset + "_Medium.H2O"));
    std::set<int> used;
    for (auto t : out.map.tiles) if (t.texture >= 0) used.insert(t.texture);
    std::unordered_map<int, int> layers;
    constexpr int side = 256;
    out.tiles.push_back({side, side, Bytes(side * side * 4, 160)});
    for (int texture : used) {
        auto& path = out.map.textures[texture];
        try {
            auto src = decodeTga(terrain.read(path));
            Image mip{side, side, Bytes(side * side * 4)};
            for (int y = 0; y < side; ++y) for (int x = 0; x < side; ++x) {
                int x0 = x * src.w / side, x1 = std::max(x0 + 1, (x + 1) * src.w / side);
                int y0 = y * src.h / side, y1 = std::max(y0 + 1, (y + 1) * src.h / side);
                uint32_t sum[4]{}, n = 0;
                for (int sy = y0; sy < y1; ++sy) for (int sx = x0; sx < x1; ++sx, ++n)
                    for (int c = 0; c < 4; ++c) sum[c] += src.rgba[(size_t(sy) * src.w + sx) * 4 + c];
                for (int c = 0; c < 4; ++c) mip.rgba[(size_t(y) * side + x) * 4 + c] = uint8_t((sum[c] + n / 2) / n);
            }
            layers[texture] = int(out.tiles.size());
            out.tiles.push_back(std::move(mip));
        } catch (const std::exception& ex) {
            out.warnings.emplace_back("terrain_texture path=" + path + " reason=" + ex.what());
        }
    }
    require(out.tiles.size() > 1, "Campaign map has no usable terrain textures");
    for (auto& t : out.map.tiles) t.texture = layers[t.texture];
    return out;
}

namespace {
std::vector<MissionDef> buildKenjiDragon() {
    return {
        {"dragon_1a", CampaignId::KenjiDragon, 1, "Ch. 1: Homecoming (The Choice)", "Dragon1A.sam",
         "Returning from exile, Kenji discovers Serpent bandits raiding a defenseless peasant village. Choose whether to defend the peasants (Dragon Path) or join the raiders (Serpent Path).",
         "Defeat the Serpent raiders and keep Kenji alive.", 0, 3, "UNIT_H_KENJI_1", "shinja", 1, true, true, 2, 1,
         {{1.f, "Kenji", "Portrait_H_Kenji", "I am Kenji, last heir of the Serpent... Yet these villagers cry out for mercy.", "Sound/Dialogue/Kenji_Dialogue.H2O", "kenji"},
          {8.f, "Otomo", "Portrait_H_Otomo", "Stand with the people, Kenji. Show them the Dragon still lives!", "Sound/Dialogue/Otomo_Dialogue.H2O", "otomo"}}},
        {"dragon_2b", CampaignId::KenjiDragon, 2, "Ch. 2: The Serpent's Hold", "Dragon B.sam",
         "With Otomo at his side, Kenji strikes back against Shinja's garrisons holding the eastern valley.",
         "Destroy the Serpent garrison and secure the valley.", 0, 3, "UNIT_H_KENJI_1", "shinja", 1, true, false, 1, 1,
         {{1.f, "Otomo", "Portrait_H_Otomo", "Shinja's men tax every harvest. Break their camp before reinforcements arrive.", "Sound/Dialogue/Otomo_Dialogue.H2O", "otomo"}}},
        {"dragon_2c", CampaignId::KenjiDragon, 3, "Ch. 3: Road to Swan's Pool", "Dragon C.sam",
         "Bandit strongholds block the mountain passes leading toward the Dragon's ancient homelands.",
         "Clear the Serpent outposts along the mountain pass.", 0, 3, "UNIT_H_KENJI_1", "budo", 1, true, false, 1, 1,
         {{1.f, "Kenji", "Portrait_H_Kenji", "Budo's thugs guard the bridge. Train Archers and take the high ground.", "Sound/Dialogue/Kenji_Dialogue.H2O", "kenji"}}},
        {"dragon_3d", CampaignId::KenjiDragon, 4, "Ch. 4: Blood in the Snow", "Dragon D.sam",
         "Lotus warlocks have descended from the northern peaks, corrupting the shrines along the border.",
         "Drive out the Lotus warband from the frozen valley.", 0, 2, "UNIT_H_KENJI_1", "koril", 1, true, false, 1, 1,
         {{1.f, "Kenji", "Portrait_H_Kenji", "The Lotus Clan! Their corruption spreads faster than winter frost.", "Sound/Dialogue/Kenji_Dialogue.H2O", "kenji"}}},
        {"dragon_3e", CampaignId::KenjiDragon, 5, "Ch. 5: Valley of the Wolves", "Dragon E.sam",
         "Wild Wolf warriors clash with Serpent slavers in the highland forests.",
         "Defeat the hostile clans and claim the highland shrine.", 0, 5, "UNIT_H_KENJI_1", "grayback", 1, true, false, 1, 1,
         {{1.f, "Garrin", "Portrait_H_Garrin", "The Wolf Clan fights like beasts cornered in their own woods.", "Sound/Dialogue/Dragon_Dialogue.H2O", "garrin"}}},
        {"dragon_4g", CampaignId::KenjiDragon, 6, "Ch. 6: Shadows of the Lotus", "Dragon G.sam",
         "Zymeth's acolytes fortify the river crossings to cut off Kenji's growing Dragon army.",
         "Shatter the Lotus river fortress.", 0, 2, "UNIT_H_KENJI_1", "issyl", 1, true, false, 0, 1,
         {{1.f, "Zymeth", "Portrait_H_Zymeth", "So the Serpent's whelp plays at being a Dragon. Let the storm take him.", "Sound/Dialogue/Lotus_Dialogue.H2O", "zymeth"}}},
        {"dragon_6h", CampaignId::KenjiDragon, 7, "Ch. 7: Siege of the Keep", "Dragon 6H.sam",
         "Shinja rallies the Serpent Clan for a decisive assault on Kenji's stronghold.",
         "Defend your settlement and crush Shinja's siege.", 0, 3, "UNIT_H_KENJI_1", "shinja", 1, true, false, 0, 0,
         {{1.f, "Shinja", "Portrait_H_Shinja", "Your father's empire belongs to the strong, Kenji. Kneel or burn!", "Sound/Dialogue/Shinja_Dialogue.H2O", "shinja"}}},
        {"dragon_7i", CampaignId::KenjiDragon, 8, "Ch. 8: The Flooded Basin", "Dragon I.sam",
         "Lotus channelers threaten to breach the ancient dam and drown the Dragon heartland.",
         "Overrun the Lotus warlocks before they overwhelm the basin.", 0, 2, "UNIT_H_KENJI_1", "soban", 1, true, false, 0, 1,
         {{1.f, "Kenji", "Portrait_H_Kenji", "Soban's golems march from the ridge. Bring Samurai and Powder Kegs!", "Sound/Dialogue/Kenji_Dialogue.H2O", "kenji"}}},
        {"dragon_8l", CampaignId::KenjiDragon, 9, "Ch. 9: Trials of the Dragon", "Dragon L.sam",
         "To awaken the Dragon's full might, Kenji must defeat the combined Serpent and Lotus defenders guarding the sacred peaks.",
         "Defeat both enemy strongholds.", 0, 3, "UNIT_H_KENJI_1", "utara", 2, true, false, 0, 0,
         {{1.f, "Arah", "Portrait_H_Arah", "Steady your bow, Kenji. Both Serpent and Lotus stand before us.", "Sound/Dialogue/Dragon_Dialogue.H2O", "arah"}}},
        {"dragon_10h", CampaignId::KenjiDragon, 10, "Ch. 10: Fall of Serpentholm", "Dragon 10H.sam",
         "Kenji marches on the ancient capital of Serpentholm to confront Shinja once and for all.",
         "Conquer Serpentholm and defeat Shinja.", 0, 3, "UNIT_H_KENJI_1", "shinja", 2, true, false, 0, 0,
         {{1.f, "Shinja", "Portrait_H_Shinja", "Serpentholm will be your tomb, traitor!", "Sound/Dialogue/Shinja_Dialogue.H2O", "shinja"}}},
        {"dragon_12p", CampaignId::KenjiDragon, 11, "Ch. 11: Gates of the Orb", "Dragon P.sam",
         "The Lotus Clan makes a desperate stand before the shattered Citadel of the Orb.",
         "Breach the Lotus citadel defenses.", 0, 2, "UNIT_H_KENJI_1", "zymeth", 2, true, false, 0, 0,
         {{1.f, "Kenji", "Portrait_H_Kenji", "The Orb's power twists the very sky. Push forward to Zymeth's sanctum!", "Sound/Dialogue/Kenji_Dialogue.H2O", "kenji"}}},
        {"dragon_13r", CampaignId::KenjiDragon, 12, "Ch. 12: Awakening of the Dragon", "Dragon R.sam",
         "Final Battle: Zymeth commands the full fury of the Lotus Clan. Awaken the Dragon and restore balance to the realm!",
         "Defeat Zymeth and destroy the Lotus Citadel.", 0, 2, "UNIT_H_KENJI_1", "zymeth", 2, true, false, 0, 0,
         {{1.f, "Zymeth", "Portrait_H_Zymeth", "The Orb is mine! No mortal Dragon can withstand the storm!", "Sound/Dialogue/Lotus_Dialogue.H2O", "zymeth"},
          {10.f, "Kenji", "Portrait_H_Kenji", "For the Dragon! For the people of this land—charge!", "Sound/Dialogue/Kenji_Dialogue.H2O", "kenji"}}}
    };
}

std::vector<MissionDef> buildKenjiSerpent() {
    return {
        {"serpent_2b", CampaignId::KenjiSerpent, 1, "Ch. 1: Blood of the Serpent", "Serpent B.sam",
         "Choosing ruthlessness over mercy, Kenji reclaims his birthright as Warlord of the Serpent Clan alongside Shinja.",
         "Crush the rebellious peasant militias and Dragon loyalists.", 3, 0, "UNIT_H_KENJI_1", "otomo", 1, true, false, 1, 1,
         {{1.f, "Shinja", "Portrait_H_Shinja", "Now you speak like Lord Oja's son! Let the peasants learn fear again.", "Sound/Dialogue/Shinja_Dialogue.H2O", "shinja"}}},
        {"serpent_2c", CampaignId::KenjiSerpent, 2, "Ch. 2: Iron & Gunpowder", "Serpent C.sam",
         "Expand the Serpent war machine by seizing the mountain ironworks from Dragon defenders.",
         "Destroy the Dragon camp and claim the pass.", 3, 0, "UNIT_H_KENJI_1", "garrin", 1, true, false, 1, 1,
         {{1.f, "Kenji", "Portrait_H_Kenji", "With Musketeers and Cannoneers, no wall will hold us back.", "Sound/Dialogue/Kenji_Dialogue.H2O", "kenji"}}},
        {"serpent_3d", CampaignId::KenjiSerpent, 3, "Ch. 3: The Wolf Hunt", "Serpent D.sam",
         "Wild Wolf raiders strike Serpent supply lines in the northern woods.",
         "Hunt down and eliminate the Wolf Clan raiders.", 3, 5, "UNIT_H_KENJI_1", "grayback", 1, true, false, 1, 1,
         {{1.f, "Budo", "Portrait_H_Budo", "Break their backs! We need fresh laborers for the mines.", "Sound/Dialogue/Serpent_Dialogue.H2O", "budo"}}},
        {"serpent_4g", CampaignId::KenjiSerpent, 4, "Ch. 4: Betrayal of the Lotus", "Serpent G.sam",
         "Zymeth's Lotus warlocks attempt to claim the Serpent's ancient tribute lands.",
         "Purge the Lotus invaders from Serpent territory.", 3, 2, "UNIT_H_KENJI_1", "koril", 1, true, false, 0, 1,
         {{1.f, "Utara", "Portrait_H_Utara", "The Lotus forget who rules these valleys. Make them scream.", "Sound/Dialogue/Serpent_Dialogue.H2O", "utara"}}},
        {"serpent_6h", CampaignId::KenjiSerpent, 5, "Ch. 5: Otomo's Last Stand", "Serpent 6H.sam",
         "Otomo rallies the surviving Dragon faithful in a fortified valley to stop Kenji's conquest.",
         "Defeat Otomo and raze the Dragon fortress.", 3, 0, "UNIT_H_KENJI_1", "otomo", 1, true, false, 0, 0,
         {{1.f, "Otomo", "Portrait_H_Otomo", "You have become everything your father feared, Kenji!", "Sound/Dialogue/Otomo_Dialogue.H2O", "otomo"}}},
        {"serpent_8l", CampaignId::KenjiSerpent, 6, "Ch. 6: Necromancer's Bargain", "Serpent L.sam",
         "Dark spirits stir in the swamplands as Kenji unlocks the forbidden Necromancer's Throne.",
         "Destroy both Lotus and Wolf defenders.", 3, 2, "UNIT_H_KENJI_1", "soban", 2, true, false, 0, 0,
         {{1.f, "Vetkin", "Portrait_H_Vetkin", "Unleash the Ronin and Spirit Warriors—none will stand!", "Sound/Dialogue/Serpent_Dialogue.H2O", "vetkin"}}},
        {"serpent_10h", CampaignId::KenjiSerpent, 7, "Ch. 7: Crown of Serpentholm", "Serpent 10H.sam",
         "Shinja turns against Kenji for the throne of Serpentholm. Only one Serpent Lord will survive.",
         "Defeat Shinja's traitors and secure Serpentholm.", 3, 3, "UNIT_H_KENJI_1", "shinja", 2, true, false, 0, 0,
         {{1.f, "Kenji", "Portrait_H_Kenji", "You served my father in shadows, Shinja. Now step into the light and die.", "Sound/Dialogue/Kenji_Dialogue.H2O", "kenji"}}},
        {"serpent_13q", CampaignId::KenjiSerpent, 8, "Ch. 8: Reign of the Serpent", "Serpent Q.sam",
         "Final Battle: March upon Zymeth's citadel and seize the power of the Orb for the Serpent Empire!",
         "Destroy Zymeth and the Lotus Clan.", 3, 2, "UNIT_H_KENJI_1", "zymeth", 2, true, false, 0, 0,
         {{1.f, "Zymeth", "Portrait_H_Zymeth", "A Serpent cannot command the Orb! Witness true annihilation!", "Sound/Dialogue/Lotus_Dialogue.H2O", "zymeth"},
          {9.f, "Kenji", "Portrait_H_Kenji", "The realm bows to the Serpent today. Leave nothing standing!", "Sound/Dialogue/Kenji_Dialogue.H2O", "kenji"}}}
    };
}

std::vector<MissionDef> buildWinterOfTheWolf() {
    return {
        {"wolf_1", CampaignId::WinterOfTheWolf, 1, "Ch. 1: The Shale Mines", "Wolf 1.bre",
         "Seven years before Kenji's return, Grayback leads a desperate slave uprising against the Lotus overlords in the shale mines.",
         "Overthrow the Lotus mine overseers and keep Grayback alive.", 5, 2, "UNIT_H_GRAYBACK", "koril", 1, true, false, 2, 1,
         {{1.f, "Grayback", "Portrait_H_Grayback", "Seven years in Lotus chains ends tonight! Break the mines and free our brothers!", "Sound/Dialogue/WOTW_Wolf_Dialogue.H2O", "grayback"}}},
        {"wolf_2", CampaignId::WinterOfTheWolf, 2, "Ch. 2: Escape to the Wilds", "Wolf 2.bre",
         "Pursued by Lotus overseers and Reapers, Grayback fights through the valley to reach the Wolf heartlands.",
         "Destroy the Lotus pursuit camps.", 5, 2, "UNIT_H_GRAYBACK", "issyl", 1, true, false, 1, 1,
         {{1.f, "Longtooth", "Portrait_H_Longtooth", "The Lotus send Reapers after us. Let them taste Wolf iron!", "Sound/Dialogue/WOTW_Wolf_Dialogue.H2O", "longtooth"}}},
        {"wolf_3", CampaignId::WinterOfTheWolf, 3, "Ch. 3: The Forest Temple", "Wolf 3.bre",
         "Grayback seeks the aid of Gaihla and the Druidesses to restore the Wolf Clan's ancient connection to the wild.",
         "Clear the Lotus corruption from the sacred grove.", 5, 2, "UNIT_H_GRAYBACK", "soban", 1, true, false, 1, 1,
         {{1.f, "Gaihla", "Portrait_H_Gaihla", "The forest bleeds under Lotus blight. Heal the land and the wolves will answer.", "Sound/Dialogue/WOTW_Wolf_Dialogue.H2O", "gaihla"}}},
        {"wolf_4", CampaignId::WinterOfTheWolf, 4, "Ch. 4: Pack of the North", "Wolf 4.bre",
         "Rival Serpent slavers raid the northern border while the Wolf Clan rebuilds its strength.",
         "Drive the Serpent slavers out of the northern hills.", 5, 3, "UNIT_H_GRAYBACK", "budo", 1, true, false, 1, 1,
         {{1.f, "Grayback", "Portrait_H_Grayback", "First Lotus, now Serpent vultures. Show them the fang of the Wolf!", "Sound/Dialogue/WOTW_Wolf_Dialogue.H2O", "grayback"}}},
        {"wolf_5", CampaignId::WinterOfTheWolf, 5, "Ch. 5: Yvaine's Frozen Spire", "Wolf 5.bre",
         "Yvaine unleashes unnatural blizzards across the mountain passes to freeze the Wolf uprising.",
         "Storm Yvaine's ice stronghold.", 5, 2, "UNIT_H_GRAYBACK", "yvaine", 1, true, false, 0, 1,
         {{1.f, "Yvaine", "Portrait_H_Yvaine", "Let the snow bury your pack forever, Grayback.", "Sound/Dialogue/WOTW_Lotus_Dialogue.H2O", "yvaine"}}},
        {"wolf_6", CampaignId::WinterOfTheWolf, 6, "Ch. 6: The Shale Lord Awakes", "Wolf 6.bre",
         "Deep within the caverns, the ancient Shale Lord rises to fight beside the Wolf Clan against Lotus tyranny.",
         "Shatter the Lotus fortress guarding the high pass.", 5, 2, "UNIT_H_GRAYBACK", "zymeth", 2, true, false, 0, 0,
         {{1.f, "Grayback", "Portrait_H_Grayback", "With the Shale Lord beside us, even stone bows to our fury!", "Sound/Dialogue/WOTW_Wolf_Dialogue.H2O", "grayback"}}},
        {"wolf_8", CampaignId::WinterOfTheWolf, 7, "Ch. 7: Serpent's Ambush", "Wolf 8.bre",
         "Lord Oja's Serpent legions blockade the coastal valley in an uneasy alliance with the Lotus.",
         "Smash the Serpent blockade.", 5, 3, "UNIT_H_GRAYBACK", "shinja", 2, true, false, 0, 0,
         {{1.f, "Wildeye", "Portrait_H_Wildeye", "The spirits howl for blood! Unleash the Werewolves!", "Sound/Dialogue/WOTW_Wolf_Dialogue.H2O", "wildeye"}}},
        {"wolf_9", CampaignId::WinterOfTheWolf, 8, "Ch. 8: Heart of the Corruption", "Wolf 9.bre",
         "Grayback's pack crosses into the blighted Lotus wastelands to strike at the Overseers' strongholds.",
         "Raze the Lotus strongholds.", 5, 2, "UNIT_H_GRAYBACK", "soban", 2, true, false, 0, 0,
         {{1.f, "Grayback", "Portrait_H_Grayback", "Burn their towers of flesh and iron to the ground!", "Sound/Dialogue/WOTW_Wolf_Dialogue.H2O", "grayback"}}},
        {"wolf_10", CampaignId::WinterOfTheWolf, 9, "Ch. 9: Blood Moon", "Wolf 10.bre",
         "Under the blood moon, Wolf Berserkers and Pack Masters clash against combined Lotus and Serpent armies.",
         "Defeat the allied enemy armies.", 5, 2, "UNIT_H_GRAYBACK", "zymeth", 2, true, false, 0, 0,
         {{1.f, "Longtooth", "Portrait_H_Longtooth", "Hold the line! Tonight the Wolf Clan reclaims its freedom!", "Sound/Dialogue/WOTW_Wolf_Dialogue.H2O", "longtooth"}}},
        {"wolf_11", CampaignId::WinterOfTheWolf, 10, "Ch. 10: March on the Citadel", "Wolf 11.bre",
         "Only one heavily fortified ridge separates Grayback from the Lotus High Council.",
         "Break through the final Lotus defensive line.", 5, 2, "UNIT_H_GRAYBACK", "yvaine", 2, true, false, 0, 0,
         {{1.f, "Grayback", "Portrait_H_Grayback", "No more chains! Push through the gates!", "Sound/Dialogue/WOTW_Wolf_Dialogue.H2O", "grayback"}}},
        {"wolf_12", CampaignId::WinterOfTheWolf, 11, "Ch. 11: Freedom of the Wolf", "Wolf 12.bre",
         "Final Battle: Confront the Lotus masters and win eternal freedom for the Wolf Clan!",
         "Destroy the Lotus master citadel.", 5, 2, "UNIT_H_GRAYBACK", "zymeth", 2, true, false, 0, 0,
         {{1.f, "Grayback", "Portrait_H_Grayback", "For every brother lost in the mines—HOWL AND CHARGE!", "Sound/Dialogue/WOTW_Wolf_Dialogue.H2O", "grayback"}}}
    };
}

std::vector<MissionDef> buildTutorials() {
    return {
        {"tut_1", CampaignId::Tutorials, 1, "Tutorial 1: Peasants & Resources", "Tutorial 1.sam",
         "Learn camera movement, unit selection, harvesting Rice, gathering Water, and constructing Peasant Huts.",
         "Build your village economy and defeat the training raiders.", 0, 3, "UNIT_H_OTOMO", "budo", 1, false, false, 2, 2,
         {{1.f, "Otomo", "Portrait_H_Otomo", "Welcome, commander. Drag to select peasants, then tap rice crops or water to gather resources.", "Sound/Dialogue/Otomo_Dialogue.H2O", "otomo"}}},
        {"tut_2", CampaignId::Tutorials, 2, "Tutorial 2: Unit Alchemy", "Tutorial 2.sam",
         "Construct a Dojo, Archery Range, and Alchemist Hut to train peasants into Tier 1, 2, and 3 Dragon warriors.",
         "Train warriors through your Dojos and defeat the enemy outpost.", 0, 3, "UNIT_H_OTOMO", "budo", 1, false, false, 1, 2,
         {{1.f, "Otomo", "Portrait_H_Otomo", "Send peasants into the Dojo to train Spearmen, then into the Target Range for Dragon Warriors!", "Sound/Dialogue/Otomo_Dialogue.H2O", "otomo"}}},
        {"tut_3", CampaignId::Tutorials, 3, "Tutorial 3: Stamina, Terrain & Horses", "Tutorial 3.sam",
         "Use high ground for bonus ranged damage, tame wild horses with peasants, and garrison Watchtowers.",
         "Use tactical terrain and cavalry to defeat the opposing force.", 0, 3, "UNIT_H_GARRIN", "shinja", 1, false, false, 1, 1,
         {{1.f, "Garrin", "Portrait_H_Garrin", "Hold the hills for extra range and damage, and watch your warriors' stamina when sprinting.", "Sound/Dialogue/Dragon_Dialogue.H2O", "garrin"}}},
        {"tut_4", CampaignId::Tutorials, 4, "Tutorial 4: Battle Gear & Zen Masters", "Tutorial 4.sam",
         "Earn Yang points in combat, buy Battle Gear at the Fireworks Factory and Shrine, and summon Zen Masters from the Keep.",
         "Summon a Zen Master and destroy the enemy Keep.", 0, 3, "UNIT_H_OTOMO", "shinja", 1, false, false, 0, 1,
         {{1.f, "Otomo", "Portrait_H_Otomo", "Combat awards Yang points. Spend them at your Keep to summon legendary Zen Masters!", "Sound/Dialogue/Otomo_Dialogue.H2O", "otomo"}}}
    };
}
}

const std::vector<MissionDef>& campaignMissions(CampaignId id) {
    static const auto dragon = buildKenjiDragon();
    static const auto serpent = buildKenjiSerpent();
    static const auto wolf = buildWinterOfTheWolf();
    static const auto tuts = buildTutorials();
    switch (id) {
        case CampaignId::KenjiDragon: return dragon;
        case CampaignId::KenjiSerpent: return serpent;
        case CampaignId::WinterOfTheWolf: return wolf;
        case CampaignId::Tutorials: return tuts;
    }
    return dragon;
}

const MissionDef* findMission(const std::string& id) {
    for (CampaignId cid : {CampaignId::KenjiDragon, CampaignId::KenjiSerpent, CampaignId::WinterOfTheWolf, CampaignId::Tutorials}) {
        for (const auto& m : campaignMissions(cid)) if (m.id == id) return &m;
    }
    return nullptr;
}

CampaignRunner::CampaignRunner(const MissionDef& mission, sim::World& world) : mission_(mission) {
    if (world.players().empty()) return;
    const auto& rules = *world.catalog().rules;
    int heroType = rules.unitCode(mission_.heroSymbol);
    // Fallback to the clan's iconic Zen Master if campaign-specific Kenji variant isn't present in models.
    if (heroType < 0 || !world.catalog().modelOf.contains(heroType)) {
        const char* fallback = mission_.playerClan == 5 ? "UNIT_H_GRAYBACK" :
                               mission_.playerClan == 3 ? "UNIT_H_SHINJA" :
                               mission_.playerClan == 2 ? "UNIT_H_ZYMETH" : "UNIT_H_OTOMO";
        heroType = rules.unitCode(fallback);
    }
    if (heroType >= 0 && world.catalog().units.contains(heroType)) {
        Vec2 at = world.players()[0].start;
        heroId_ = world.spawnUnit(0, heroType, {at.x + 2.5f, at.y + 2.5f});
    }
}

const DialogueCue* CampaignRunner::update(sim::World& world) {
    elapsed_ = world.seconds();
    // Hero must survive objective check
    if (mission_.heroMustSurvive && heroId_ >= 0 && !world.get(heroId_) && !world.over()) {
        int enemyTeam = world.players().size() > 1 ? world.players()[1].team : 1;
        world.finishCampaign(enemyTeam);
        return nullptr;
    }
    for (auto& cue : mission_.cues) {
        if (!cue.shown && elapsed_ >= cue.triggerSeconds) {
            cue.shown = true;
            return &cue;
        }
    }
    return nullptr;
}

std::string CampaignRunner::objectiveStatus(const sim::World& world) const {
    int enemiesLeft = 0;
    for (const auto& e : world.entities()) {
        if (e.alive && e.kind == sim::Kind::Building && world.isEnemy(0, e.owner)) ++enemiesLeft;
    }
    std::string out = mission_.objective;
    if (enemiesLeft > 0) out += " (" + std::to_string(enemiesLeft) + " enemy structures left)";
    return out;
}

namespace {
constexpr uint64_t maxMissionTicks=uint64_t(sim::TickHz)*60*120;
constexpr size_t maxSaveSize=8u<<20;
template<class T> T field(std::istream& in) {
    T v{}; require(bool(in>>v),"Missing/invalid mission field"); return v;
}
std::string word(std::istream& in) {
    std::string s; require(bool(in>>std::quoted(s)) && s.size()<=512,"Invalid mission text field"); return s;
}
void endLine(std::istream& in) { in>>std::ws; require(in.eof(),"Unexpected trailing mission fields"); }
int bounded(std::istream& in,int lo,int hi) {
    int v=field<int>(in); require(v>=lo && v<=hi,"Mission integer outside allowed range"); return v;
}
float real(std::istream& in,float lo,float hi) {
    float v=field<float>(in); require(std::isfinite(v) && v>=lo && v<=hi,"Invalid mission coordinate"); return v;
}
MissionKind kind(std::istream& in) {
    auto s=word(in); if (s=="unit") return MissionKind::Unit; if (s=="building") return MissionKind::Building;
    require(s=="any","Unknown mission entity kind"); return MissionKind::Any;
}
MissionSelector selector(std::istream& in) {
    MissionSelector s; s.owner=bounded(in,-2,7); s.kind=kind(in); s.type=word(in); s.group=word(in); return s;
}
bool compare(int a,const std::string& op,int b) {
    if (op=="==") return a==b; if (op==">=") return a>=b; if (op=="<=") return a<=b;
    if (op==">") return a>b; if (op=="<") return a<b; if (op=="!=") return a!=b;
    throw std::runtime_error("Unknown mission comparison");
}
uint64_t ticks(std::istream& in) { return uint64_t(std::llround(real(in,0,7200)*sim::TickHz)); }
MissionCondition parseCondition(std::istream& in) {
    MissionCondition c; auto op=word(in);
    if (op=="timer" || op=="interval") {
        c.kind=op=="timer" ? ConditionKind::Timer : ConditionKind::Interval; c.ticks=ticks(in);
        require(c.kind!=ConditionKind::Interval || c.ticks>0,"Zero mission interval");
    } else if (op=="enter" || op=="exit" || op=="inside" || op=="count" || op=="death") {
        c.kind=op=="enter" ? ConditionKind::Enter : op=="exit" ? ConditionKind::Exit : op=="inside" ? ConditionKind::Inside : op=="count" ? ConditionKind::Count : ConditionKind::Death;
        c.select=selector(in);
        if (op=="enter" || op=="exit" || op=="inside") c.key=word(in);
        else { c.comparison=word(in); c.value=bounded(in,0,100000); compare(0,c.comparison,c.value); }
    } else if (op=="mounted" || op=="garrisoned" || op=="fire-out") {
        c.kind=op=="mounted" ? ConditionKind::Mounted : op=="garrisoned" ? ConditionKind::Garrisoned : ConditionKind::FireOut;
        c.select=selector(in);
    } else if (op=="researched" || op=="harvest") {
        c.kind=op=="researched" ? ConditionKind::Researched : ConditionKind::Harvest;
        c.player=bounded(in,0,7); c.value=bounded(in,0,10000);
    } else if (op=="resource" || op=="flag" || op=="counter") {
        c.kind=op=="resource" ? ConditionKind::Resource : op=="flag" ? ConditionKind::Flag : ConditionKind::Counter;
        if (c.kind==ConditionKind::Resource) c.player=bounded(in,0,7);
        c.key=word(in); c.comparison=word(in); c.value=bounded(in,-1000000,1000000);
        compare(0,c.comparison,c.value);
        if (c.kind==ConditionKind::Resource) require(c.key=="rice" || c.key=="water" || c.key=="points","Unknown resource");
        if (c.kind==ConditionKind::Flag) require(c.value==0 || c.value==1,"Flag must be boolean");
    } else throw std::runtime_error("Unknown mission condition "+op);
    return c;
}
MissionAction parseAction(std::istream& in) {
    MissionAction a; auto op=word(in);
    if (op=="spawn") {
        a.kind=MissionActionKind::Spawn; a.player=bounded(in,-1,7); a.select.kind=kind(in); a.select.type=word(in);
        require(a.select.kind!=MissionKind::Any && a.select.type!="any","Spawn needs a concrete entity type");
        a.amount=bounded(in,1,64); a.key=word(in); a.value=word(in);
    } else if (op=="order") {
        a.kind=MissionActionKind::Order; a.select=selector(in); a.value=word(in); a.key=word(in);
        require(a.value=="move" || a.value=="attack-move" || a.value=="patrol","Unknown mission group order");
        require(a.select.owner>=0 && a.select.kind==MissionKind::Unit,"Orders need a unit owner");
    } else if (op=="objective") {
        a.kind=MissionActionKind::Objective; a.key=word(in); a.value=word(in);
        require(a.value=="active" || a.value=="complete" || a.value=="failed","Unknown objective state");
    } else if (op=="reveal" || op=="conceal") {
        a.kind=op=="reveal" ? MissionActionKind::Reveal : MissionActionKind::Conceal; a.player=bounded(in,0,7); a.key=word(in);
    } else if (op=="flag" || op=="counter") {
        a.kind=op=="flag" ? MissionActionKind::Flag : MissionActionKind::Counter; a.key=word(in);
        a.amount=bounded(in,op=="flag"?0:-1000000,op=="flag"?1:1000000);
    } else if (op=="voice" || op=="subtitle") {
        a.kind=MissionActionKind::Dialogue; a.key=word(in); a.amount=bounded(in,0,100000); a.subtitleOnly=op=="subtitle";
    } else if (op=="ignite" || op=="remove") {
        a.kind=op=="ignite" ? MissionActionKind::Ignite : MissionActionKind::Remove; a.select=selector(in);
    } else if (op=="points") {
        a.kind=MissionActionKind::Points; a.player=bounded(in,0,7); a.amount=bounded(in,1,100);
    } else if (op=="dialogue") {
        a.kind=MissionActionKind::Dialogue; a.value=word(in); a.text=word(in); a.archive=word(in); a.member=word(in);
        require(a.archive.empty() || (canonical(a.archive).starts_with("sound/dialogue/") && a.archive.find("..")==std::string::npos &&
                canonical(a.archive).ends_with(".h2o")),"Dialogue archive outside approved runtime directory");
    } else if (op=="music") {
        a.kind=MissionActionKind::Music; a.value=word(in);
        require(a.value=="combat" || a.value=="normal" || a.value=="auto","Unknown mission music mode");
    } else if (op=="focus") {
        a.kind=MissionActionKind::Focus; a.key=word(in);
    } else if (op=="victory" || op=="defeat") {
        a.kind=op=="victory" ? MissionActionKind::Victory : MissionActionKind::Defeat; a.player=bounded(in,0,7);
    } else if (op=="transfer") {
        a.kind=MissionActionKind::Transfer; a.select=selector(in); a.player=bounded(in,0,7);
    } else throw std::runtime_error("Unknown mission action "+op);
    return a;
}
uint64_t hashText(std::string_view s) {
    uint64_t h=14695981039346656037ull; for (unsigned char c:s) { h^=c; h*=1099511628211ull; } return h;
}
int entityType(const sim::World& w,MissionKind k,int owner,const std::string& name) {
    if (name=="any") return -1;
    const auto& cat=w.catalog(); int id=-1;
    auto [ptr,err]=std::from_chars(name.data(),name.data()+name.size(),id);
    if (err!=std::errc{} || ptr!=name.data()+name.size()) {
        int clan=owner>=0 && size_t(owner)<w.players().size() ? w.players()[owner].clan : -1;
        if (k==MissionKind::Unit && name=="worker") {
            for (auto& [type,u]:cat.units) if (u.clan==clan && u.peasant) { id=type; break; }
        } else if (k==MissionKind::Unit && name=="fighter") {
            for (auto& [type,u]:cat.units) if (u.clan==clan && u.attacks && !u.peasant && !u.hero && u.organic &&
                (u.melee.valid() || u.missile.valid()) && cat.modelOf.contains(type)) { id=type; break; }
        } else if (k==MissionKind::Building && name=="hut") {
            for (auto& [type,b]:cat.buildings) if (b.clan==clan && b.hut) { id=type; break; }
        } else if (cat.rules) id=k==MissionKind::Unit ? cat.rules->unitCode(name) : cat.rules->buildingCode(name);
    }
    require(id>=0 && (k==MissionKind::Unit ? cat.units.contains(id) : cat.buildings.contains(id)),"Unknown mission entity type "+name);
    return id;
}
}

std::vector<MissionScript> parseMissionScripts(std::string_view text) {
    require(!text.empty() && text.size()<=1u<<20,"Invalid mission definition size");
    std::istringstream lines{std::string(text)}; std::string line, section;
    std::vector<MissionScript> out;
    MissionScript* m=nullptr; MissionTrigger* t=nullptr; int lineNo=0;
    std::vector<size_t> stages;
    // Chapter shorthand expands to the same ordered triggers as operations.
    auto effect=[](std::string s){std::istringstream in(s); return parseAction(in);};
    auto predicate=[](std::string s){std::istringstream in(s); return parseCondition(in);};
    auto unique=[](const auto& seq,const std::string& id) {
        return std::none_of(seq.begin(),seq.end(),[&](const auto& e){return e.id==id;});
    };
    try {
        while (std::getline(lines,line)) {
            ++lineNo; std::istringstream in(line); std::string op; if (!(in>>op) || op.starts_with("#")) continue;
            if (op=="mission") {
                require(!m && !t && out.size()<64,"Nested/too many missions");
                MissionScript s; s.id=word(in); s.title=word(in); s.mapFile=word(in);
                s.playerClan=bounded(in,0,5); s.enemyClan=bounded(in,0,5); s.seed=field<uint32_t>(in);
                require(!s.id.empty() && s.id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==std::string::npos &&
                        unique(out,s.id) && s.seed>0 && !s.mapFile.empty(),"Invalid mission header");
                out.push_back(std::move(s)); m=&out.back(); section=line+"\n"; stages.clear();
            } else {
                require(m,"Mission directive outside mission"); section+=line+"\n";
                if (op=="endmission") {
                    require(!t && !m->triggers.empty() && !m->objectives.empty(),"Incomplete mission");
                    for (size_t i=0;i<stages.size();++i) {
                        auto& tr=m->triggers[stages[i]];
                        tr.actions.push_back(effect("objective "+tr.id+" complete"));
                        tr.actions.push_back(effect("counter stage 1"));
                        tr.actions.push_back(i+1==stages.size() ? effect("victory 0") :
                            effect("objective "+m->triggers[stages[i+1]].id+" active"));
                    }
                    auto zoneExists=[&](const std::string& id){return !unique(m->zones,id);};
                    for (const auto& objective:m->objectives) for (const auto& site:objective.sites)
                        require(zoneExists(site),"Unknown objective site "+site);
                    for (auto& tr:m->triggers) {
                        for (auto& c:tr.conditions) {
                             if (c.kind==ConditionKind::Enter || c.kind==ConditionKind::Exit || c.kind==ConditionKind::Inside) require(zoneExists(c.key),"Unknown condition zone "+c.key);
                            require(c.select.kind!=MissionKind::Any || c.select.type=="any","Typed selector needs unit/building kind");
                        }
                        for (auto& a:tr.actions) {
                            if (a.kind==MissionActionKind::Spawn || a.kind==MissionActionKind::Order || a.kind==MissionActionKind::Reveal ||
                                a.kind==MissionActionKind::Conceal || a.kind==MissionActionKind::Focus) require(zoneExists(a.key),"Unknown action zone "+a.key);
                            if (a.kind==MissionActionKind::Objective) require(!unique(m->objectives,a.key),"Unknown objective "+a.key);
                        }
                    }
                    m->fingerprint=hashText(section); m=nullptr;
                } else if (op=="story") {
                    require(!t && m->heroType.empty(),"Duplicate story");
                    m->section=word(in); m->heroType=word(in);
                    m->zones.push_back({"home",-1,{},5,word(in)});
                    auto actor=word(in); int cue=bounded(in,0,100000); m->goal=bounded(in,-1,10000);
                    std::string cueKind="voice";
                    if (actor.starts_with("subtitle:")) { actor.erase(0,9); cueKind="subtitle"; }
                    m->triggers.push_back({"leader_lost",false,{predicate("death 0 unit any hero >= 1")},{effect("defeat 0")}});
                    m->triggers.push_back({"opening",false,{predicate("timer 0")},{effect("focus home"),effect("music normal"),
                        effect(cueKind+" "+actor+" "+std::to_string(cue))}});
                } else if (op=="branch") {
                    require(!t && m->branches.size()<2,"Invalid mission branch");
                    m->branches.push_back({word(in),word(in),word(in)});
                } else if (op=="cast") {
                    require(!t,"Cast inside trigger"); int slot=bounded(in,0,9),owner=bounded(in,-1,2);
                    require(m->cast.emplace(slot,MissionScript::CastSlot{owner,word(in)}).second,"Duplicate cast slot");
                } else if (op=="site") {
                    MissionZone z; z.id=word(in); z.landmark=word(in); z.radius=real(in,.5f,512);
                    require(!t && unique(m->zones,z.id),"Duplicate mission site"); m->zones.push_back(std::move(z));
                } else if (op=="stage") {
                    require(!t && !m->heroType.empty() && stages.size()<12,"Invalid chapter stage");
                    MissionObjective o; o.id=word(in); o.text=word(in); o.state=stages.empty()?ObjectiveState::Active:ObjectiveState::Pending;
                    require(unique(m->objectives,o.id) && unique(m->triggers,o.id),"Duplicate chapter stage");
                    m->objectives.push_back(o);
                    m->triggers.push_back({o.id,false,{predicate("counter stage == "+std::to_string(stages.size()))},{}});
                    stages.push_back(m->triggers.size()-1); t=&m->triggers.back();
                } else if (op=="raid") {
                    require(!t,"Raid inside trigger"); auto delay=ticks(in); auto type=word(in); auto count=bounded(in,1,64);
                    auto from=word(in), to=word(in), group="raid"+std::to_string(m->triggers.size());
                    MissionCondition timer; timer.kind=ConditionKind::Timer; timer.ticks=delay;
                    m->triggers.push_back({group,false,{timer},{effect("spawn 1 unit "+type+" "+std::to_string(count)+" "+from+" "+group),
                        effect("order 1 unit any "+group+" attack-move "+to),effect("music combat")}});
                } else if (op=="trigger") {
                    require(!t && m->triggers.size()<128,"Nested/too many triggers"); MissionTrigger tr;
                    tr.id=word(in); auto repeat=word(in); require(unique(m->triggers,tr.id) && (repeat=="once" || repeat=="repeat"),"Invalid trigger header");
                    tr.repeat=repeat=="repeat"; m->triggers.push_back(std::move(tr)); t=&m->triggers.back();
                } else if (op=="end") {
                    bool stage=t && !stages.empty() && &m->triggers[stages.back()]==t;
                    require(t && (stage ? t->conditions.size()>1 : !t->conditions.empty() && !t->actions.empty()),"Empty trigger"); t=nullptr;
                } else if (op=="mark") {
                    require(t && !stages.empty() && &m->triggers[stages.back()]==t,"Marker requires a stage");
                    auto objective=std::find_if(m->objectives.begin(),m->objectives.end(),
                        [&](const auto& entry){return entry.id==t->id;});
                    objective->sites.push_back(word(in));
                } else if (op=="when") {
                    require(t && t->conditions.size()<16,"Condition outside trigger or limit exceeded"); t->conditions.push_back(parseCondition(in));
                } else if (op=="do") {
                    require(t && t->actions.size()<32,"Action outside trigger or limit exceeded"); t->actions.push_back(parseAction(in));
                } else {
                    require(!t,"Unexpected directive in trigger");
                    if (op=="brief") m->briefing=word(in);
                    else if (op=="unlock") m->unlockAfter=word(in);
                    else if (op=="zone") {
                        MissionZone z; z.id=word(in); z.anchor=bounded(in,-1,7); z.point={real(in,-1024,1024),real(in,-1024,1024)}; z.radius=real(in,.5f,512);
                        require(unique(m->zones,z.id) && m->zones.size()<64,"Duplicate/too many mission zones"); m->zones.push_back(std::move(z));
                    } else if (op=="objective") {
                        MissionObjective o; o.id=word(in); auto cat=word(in); o.text=word(in);
                        require(cat=="primary" || cat=="secondary" || cat=="bonus","Unknown objective category");
                        o.category=cat=="primary" ? ObjectiveClass::Primary : cat=="secondary" ? ObjectiveClass::Secondary : ObjectiveClass::Bonus;
                        require(unique(m->objectives,o.id) && m->objectives.size()<12 && !o.text.empty(),"Invalid mission objective"); m->objectives.push_back(std::move(o));
                    } else throw std::runtime_error("Unknown mission directive "+op);
                }
            }
            endLine(in);
        }
        require(!m && !t && !out.empty(),"Unterminated/empty mission definitions");
        std::set<std::string> reachable, tokens;
        for (const auto& mission:out) {
            require(mission.unlockAfter.empty() || reachable.contains(mission.unlockAfter),
                    mission.id+": unlock must reference an earlier mission or branch: "+mission.unlockAfter);
            reachable.insert(mission.id);
            require(mission.branches.empty() || mission.branches.size()==2,mission.id+": expected two branch choices");
            std::set<std::string> groups;
            for (const auto& branch:mission.branches) {
                require(!branch.label.empty() && !branch.targetGroup.empty() && groups.insert(branch.targetGroup).second &&
                        !branch.unlock.empty() && unique(out,branch.unlock) && tokens.insert(branch.unlock).second &&
                        std::any_of(out.begin(),out.end(),[&](const auto& next){return next.unlockAfter==branch.unlock;}),
                        mission.id+": invalid branch: "+branch.unlock);
                reachable.insert(branch.unlock);
            }
        }
    } catch (const std::exception& e) { throw std::runtime_error("Mission line "+std::to_string(lineNo)+": "+e.what()); }
    return out;
}

const MissionScript* nextMission(std::span<const MissionScript> scripts,const MissionScript& current,
                                 const std::set<std::string>& completed,const std::string& branch) {
    auto it=std::find_if(scripts.begin(),scripts.end(),[&](const auto& mission){return mission.id==current.id;});
    if (it==scripts.end() || !completed.contains(current.id)) return nullptr;
    if (!branch.empty()) {
        auto next=std::find_if(std::next(it),scripts.end(),[&](const auto& mission){return mission.unlockAfter==branch;});
        return next!=scripts.end() && completed.contains(branch) ? &*next : nullptr;
    }
    for (++it;it!=scripts.end();++it)
        if (it->section==current.section && (it->unlockAfter.empty() || completed.contains(it->unlockAfter))) return &*it;
    return nullptr;
}

void resolveChapterText(std::vector<MissionScript>& chapters,const Rules& rules,const OpenAsset& open) {
    Archive text(open("Interface/Interface_Text.H2O"));
    auto goals=parseLte(text.read("Text/ENG/Goals.lte")), wolf=parseLte(text.read("Text/ENG/WOTW_Goals.lte"));
    std::map<std::string,Archive> archives;
    std::map<std::string,LteTable> subtitles;
    for (auto& m:chapters) {
        if (m.goal>=0) {
            m.briefing=(m.section=="Wolf" ? wolf : goals).get(m.goal);
            require(!m.briefing.empty(),"Missing goal in "+m.id);
        }
        for (auto& tr:m.triggers) for (auto& a:tr.actions) if (a.kind==MissionActionKind::Dialogue) {
            if (a.key.empty()) {
                require(a.archive.empty()==a.member.empty(),m.id+": incomplete dialogue audio reference");
                if (!a.archive.empty()) {
                    if (!archives.contains(a.archive)) archives.emplace(a.archive,Archive(open(a.archive)));
                    archives.at(a.archive).member(a.member);
                }
                continue;
            }
            if (a.key=="goal") {
                a.text=(m.section=="Wolf" ? wolf : goals).get(a.amount); a.value=m.section=="Wolf"?"Grayback":"Kenji";
            } else {
                auto row=std::find_if(rules.dialogueResources.begin(),rules.dialogueResources.end(),[&](const auto& pair){
                    return pair.second.text("ActorName")==a.key;});
                require(row!=rules.dialogueResources.end(),"Unknown dialogue actor "+a.key);
                auto path="Sound/Dialogue/"+row->second.text("ResourceFile");
                if (!archives.contains(path)) archives.emplace(path,Archive(open(path)));
                auto& arc=archives.at(path);
                if (!subtitles.contains(a.key)) subtitles.emplace(a.key,parseLte(arc.read("ENG/"+a.key+".lte")));
                a.text=subtitles.at(a.key).get(a.amount);
                a.value=a.key=="Geisha" && m.section=="Tutorials" ? "Yumi" : a.key.starts_with("WOTW_") ? a.key.substr(5) : a.key;
                std::ostringstream member; member<<"ENG/"<<a.key<<'_'<<std::setw(4)<<std::setfill('0')<<a.amount<<".wav";
                auto key=canonical(member.str());
                if (!a.subtitleOnly) {
                    auto entry=std::find_if(arc.list().begin(),arc.list().end(),[&](const auto& candidate) {
                        return canonical(candidate.path)==key;
                    });
                    require(entry!=arc.list().end(),m.id+": missing voice "+a.key+" "+std::to_string(a.amount));
                    a.archive=path; a.member=entry->path;
                }
            }
            require(!a.text.empty(),"Missing subtitle "+a.key+" "+std::to_string(a.amount)+" in "+m.id);
        }
    }
}

MissionRuntime::MissionRuntime(const MissionScript& script,sim::World& world):script_(script),objectives_(script.objectives) {
    auto player=[&](int id){require(id<0 || size_t(id)<world.players().size(),"Mission player missing");};
    auto validateSelector=[&](const MissionSelector& s) {
        player(s.owner);
        if (s.type!="any") {
            require(s.kind!=MissionKind::Any,"Typed selector needs entity kind");
            if (s.owner<0 && (s.type=="worker" || s.type=="fighter" || s.type=="hut"))
                throw std::runtime_error("Role selectors require a concrete owner");
            entityType(world,s.kind,s.owner,s.type);
        }
    };
    for (auto& t:script_.triggers) {
        for (auto& c:t.conditions) { validateSelector(c.select); if (c.kind==ConditionKind::Resource) player(c.player); }
        for (auto& a:t.actions) {
            if (a.kind==MissionActionKind::Spawn) { player(a.player); entityType(world,a.select.kind,a.player,a.select.type); }
            else { validateSelector(a.select); player(a.player); }
        }
    }
    for (auto& z:script_.zones) {
        Vec2 p=z.point;
        if (!z.landmark.empty()) {
            auto key=canonical(z.landmark);
            auto wp=std::find_if(world.map().waypoints.begin(),world.map().waypoints.end(),[&](const auto& it){return canonical(it.name)==key;});
            if (wp!=world.map().waypoints.end()) p={wp->position.x,wp->position.y};
            else {
                auto& cast=world.map().cast;
                auto it=std::find_if(cast.begin(),cast.end(),[&](const auto& e){return canonical(e.label)==key;});
                require(it!=cast.end(),"Unknown landmark "+z.landmark+" in "+script.id); p={it->position.x,it->position.y};
            }
        } else if (z.anchor>=0) {
            require(size_t(z.anchor)<world.players().size(),"Mission zone anchor missing");
            auto start=world.players()[z.anchor].start; p={start.x+p.x,start.y+p.y};
        }
        require(world.map().tryFloor(p.x,p.y).has_value(),script.id+": site outside terrain: "+z.id+" "+z.landmark);
        if (!world.grid().open(p)) p=world.grid().nearestOpen(p,32);
        require(world.map().tryFloor(p.x,p.y).has_value(),"Mission zone outside map");
        centers_.emplace(z.id,p);
    }
    if (!script_.heroType.empty()) {
        const int hero=entityType(world,MissionKind::Unit,0,script_.heroType);
        std::set<std::string> labels;
        for (const auto& tr:script_.triggers) {
            for (const auto& c:tr.conditions) labels.insert(c.select.group);
            for (const auto& a:tr.actions) labels.insert(a.select.group);
        }
        for (bool building:{true,false}) for (const auto& p:world.map().cast) {
            auto slot=script_.cast.find(p.slot); if (slot==script_.cast.end() || p.building!=building) continue;
            auto& [owner,group]=slot->second; player(owner);
            Vec2 at{p.position.x,p.position.y};
            int id=building ? world.placeBuilding(owner,p.type,at,true) : world.spawnUnit(owner,p.type,at);
            auto& e=*world.get(id); e.facing=p.facing; e.hp=std::max(1.f,e.maxHp*p.healthPercent*.01f);
            groups_[group].push_back(id);
            if (!p.label.empty() && labels.contains(p.label) && p.label!=group) groups_[p.label].push_back(id);
            if (!building && owner==0 && p.type==hero && groups_["hero"].empty()) groups_["hero"].push_back(id);
        }
        auto& heroes=groups_["hero"]; auto start=centers_.at("home");
        if (heroes.empty()) heroes.push_back(world.spawnUnit(0,hero,start));
        world.players()[0].start=world.get(heroes.front())->pos;
    }
    std::set<std::string> knownGroups{"*"};
    for (const auto& [id,entities]:groups_) if (!entities.empty()) knownGroups.insert(id);
    if (!script_.branches.empty()) knownGroups.insert("foes");
    for (const auto& trigger:script_.triggers) for (const auto& action:trigger.actions)
        if (action.kind==MissionActionKind::Spawn) knownGroups.insert(action.value);
    for (const auto& trigger:script_.triggers) {
        for (const auto& condition:trigger.conditions)
            require(knownGroups.contains(condition.select.group),
                    script.id+": "+trigger.id+": unknown group "+condition.select.group);
        for (const auto& action:trigger.actions)
            require(knownGroups.contains(action.select.group),
                    script.id+": "+trigger.id+": unknown group "+action.select.group);
    }
    for (auto& t:script_.triggers) {
        TriggerState s; s.occupants.resize(t.conditions.size()); states_.push_back(std::move(s));
    }
    for (size_t i=0;i<script_.branches.size();++i)
        require(alignmentTarget(i==0,world)>=0,script_.id+": branch has no target: "+script_.branches[i].targetGroup);
    // Snapshot initial membership without treating pre-existing occupants as an entry.
    for (size_t i=0;i<script_.triggers.size();++i) for (size_t j=0;j<script_.triggers[i].conditions.size();++j)
        condition(script_.triggers[i].conditions[j],states_[i],j,world);
    update(world);
}
const MissionZone& MissionRuntime::zone(const std::string& key) const {
    auto it=std::find_if(script_.zones.begin(),script_.zones.end(),[&](const auto& z){return z.id==key;});
    require(it!=script_.zones.end(),"Unknown mission zone"); return *it;
}
int MissionRuntime::counter(const std::string& key) const {
    auto it=counters_.find(key); return it==counters_.end()?0:it->second;
}
const std::vector<int>& MissionRuntime::group(const std::string& key) const {
    static const std::vector<int> empty; auto it=groups_.find(key); return it==groups_.end()?empty:it->second;
}
std::vector<int> MissionRuntime::select(const MissionSelector& s,const sim::World& w,bool dead) const {
    std::vector<int> out;
    for (const auto& e:w.entities()) {
        if (e.alive==dead || (s.owner!=-2 && e.owner!=s.owner) ||
            (s.kind==MissionKind::Unit && e.kind!=sim::Kind::Unit) || (s.kind==MissionKind::Building && e.kind!=sim::Kind::Building)) continue;
        if (s.type!="any" && entityType(w,s.kind,s.owner,s.type)!=e.type) continue;
        if (s.group!="*" && std::find(group(s.group).begin(),group(s.group).end(),e.id)==group(s.group).end()) continue;
        out.push_back(e.id);
    }
    return out;
}
bool MissionRuntime::condition(const MissionCondition& c,TriggerState& s,size_t i,const sim::World& w) {
    switch (c.kind) {
    case ConditionKind::Timer: return w.tick()>=c.ticks;
    case ConditionKind::Interval: return w.tick()-s.lastFire>=c.ticks;
    case ConditionKind::Count: case ConditionKind::Death:
        return compare(int(select(c.select,w,c.kind==ConditionKind::Death).size()),c.comparison,c.value);
    case ConditionKind::Mounted: case ConditionKind::Garrisoned: case ConditionKind::FireOut:
        for (int id:select(c.select,w)) {
            auto& e=*w.get(id);
            if (c.kind==ConditionKind::Mounted ? e.mounted : c.kind==ConditionKind::Garrisoned ? e.garrisonedIn>=0 : e.kind==sim::Kind::Building && e.fire<=0) return true;
        }
        return false;
    case ConditionKind::Researched: return w.players().at(c.player).techniques.contains(c.value);
    case ConditionKind::Harvest: return std::any_of(w.events.begin(),w.events.end(),[&](const auto& e){
        return e.type==sim::Event::Harvest && e.player==c.player && e.value==c.value;});
    case ConditionKind::Enter: case ConditionKind::Exit: case ConditionKind::Inside: {
        std::set<int> now; auto center=centers_.at(c.key); float r=zone(c.key).radius;
        for (int id:select(c.select,w)) if (auto* e=w.get(id); e && !e->hidden && std::hypot(e->pos.x-center.x,e->pos.y-center.y)<=r) now.insert(id);
        if (c.kind==ConditionKind::Inside) return !now.empty();
        auto& old=s.occupants[i]; bool edge=false;
        if (c.kind==ConditionKind::Enter) for (int id:now) edge|=!old.contains(id);
        else for (int id:old) if (w.get(id)) edge|=!now.contains(id);
        old=std::move(now); return edge;
    }
    case ConditionKind::Resource: {
        require(size_t(c.player)<w.players().size(),"Mission resource player missing");
        const auto& p=w.players()[c.player];
        return compare(int(c.key=="rice" ? p.rice : c.key=="water" ? p.water : p.points),c.comparison,c.value);
    }
    case ConditionKind::Flag: case ConditionKind::Counter: return compare(counter(c.key),c.comparison,c.value);
    }
    return false;
}
int MissionRuntime::alignmentTarget(bool dragon,const sim::World& world) const {
    if (script_.branches.size()!=2 || counter("alignment") || world.over()) return -1;
    for (int id:group(script_.branches[dragon?0:1].targetGroup)) if (auto* e=world.get(id);e && e->kind==sim::Kind::Unit &&
        e->type!=world.catalog().horseTrainedType) return id;
    return -1;
}
void MissionRuntime::issue(const sim::Command& c,sim::World& w) {
    const auto* target=w.get(c.target);
    if (script_.branches.size()==2 && !counter("alignment") && !w.over() && c.type==sim::Command::Attack && c.player==0 &&
        target && target->kind==sim::Kind::Unit && target->type!=w.catalog().horseTrainedType &&
        !group("hero").empty() && std::find(c.units.begin(),c.units.end(),group("hero").front())!=c.units.end()) {
        for (bool dragon:{true,false}) {
            const auto& foes=group(script_.branches[dragon?0:1].targetGroup);
            if (std::find(foes.begin(),foes.end(),c.target)==foes.end()) continue;
            for (int id:foes) if (auto* e=w.get(id);e && e->kind==sim::Kind::Unit && e->type!=w.catalog().horseTrainedType) {
                w.transferMissionEntity(id,1); groups_["foes"].push_back(id);
            }
            for (int id:group(script_.branches[dragon?1:0].targetGroup)) w.transferMissionEntity(id,0);
            counters_["alignment"]=dragon?1:2;
            break;
        }
    }
    w.issue(c);
}
std::string MissionRuntime::alignmentUnlock() const {
    if (script_.branches.size()!=2 || !counter("alignment")) return {};
    return script_.branches[counter("alignment")==1?0:1].unlock;
}
std::vector<Vec2> MissionRuntime::activeObjectiveSites() const {
    std::set<std::string> sites;
    for (const auto& objective:objectives_) {
        if (objective.state!=ObjectiveState::Active) continue;
        sites.insert(objective.sites.begin(),objective.sites.end());
        for (const auto& trigger:script_.triggers) {
            const bool advances=trigger.id==objective.id || std::any_of(trigger.actions.begin(),trigger.actions.end(),
                [&](const auto& action){return action.kind==MissionActionKind::Objective &&
                    action.key==objective.id && action.value=="complete";});
            if (!advances) continue;
            for (const auto& condition:trigger.conditions) {
                if (condition.kind==ConditionKind::Enter || condition.kind==ConditionKind::Exit ||
                    condition.kind==ConditionKind::Inside) sites.insert(condition.key);
                if (condition.select.group=="*") continue;
                for (const auto& source:script_.triggers) for (const auto& action:source.actions)
                    if (action.kind==MissionActionKind::Spawn && action.value==condition.select.group)
                        sites.insert(action.key);
                for (const auto& zone:script_.zones)
                    if (canonical(zone.landmark)==canonical(condition.select.group)) sites.insert(zone.id);
            }
        }
    }
    std::vector<Vec2> positions;
    for (const auto& site:sites) positions.push_back(zoneCenter(site));
    return positions;
}
void MissionRuntime::update(sim::World& world) {
    if ((initialized_ && lastTick_==world.tick()) || world.over()) return;
    require(world.tick()>=lastTick_,"Mission clock moved backwards");
    initialized_=true; lastTick_=world.tick();
    for (size_t i=0;i<script_.triggers.size();++i) {
        const auto& t=script_.triggers[i]; auto& s=states_[i]; if (s.fired && !t.repeat) continue;
        bool ready=true, periodic=false;
        for (size_t j=0;j<t.conditions.size();++j) {
            bool met=condition(t.conditions[j],s,j,world); ready=ready && met;
            periodic|=t.conditions[j].kind==ConditionKind::Interval || t.conditions[j].kind==ConditionKind::Enter || t.conditions[j].kind==ConditionKind::Exit;
        }
        if (!ready) s.armed=true;
        if (!ready || (!s.armed && !periodic)) continue;
        s.fired=true; s.armed=false; s.lastFire=world.tick();
        for (const auto& a:t.actions) { action(a,world); if (world.over()) break; }
        if (world.over()) break;
    }
}

// Action execution and persistence are kept separate from parsing and scheduling.
void MissionRuntime::action(const MissionAction& a,sim::World& w) {
    auto player=[&](int p,bool neutral=false) {
        require((neutral && p==-1) || (p>=0 && size_t(p)<w.players().size()),"Mission action player missing");
    };
    switch (a.kind) {
    case MissionActionKind::Spawn: {
        player(a.player,true);
        int type=entityType(w,a.select.kind,a.player,a.select.type);
        Vec2 center=centers_.at(a.key);
        auto& g=groups_[a.value]; require(g.size()+a.amount<=4096 && w.entities().size()+a.amount<=65536,"Mission reinforcement limit exceeded");
        for (int i=0;i<a.amount;++i) {
            if (a.select.kind==MissionKind::Unit) {
                int side=int(std::ceil(std::sqrt(float(a.amount))));
                Vec2 at{center.x+(i%side-(side-1)*.5f)*1.5f,center.y+(i/side-(side-1)*.5f)*1.5f};
                at=w.grid().nearestOpen(at,32); require(w.grid().open(at),"No open reinforcement position");
                g.push_back(w.spawnUnit(a.player,type,at));
            } else {
                bool found=false; Vec2 at{};
                for (int ring=0;ring<=16 && !found;++ring) {
                    for (int y=-ring;y<=ring && !found;++y) for (int x=-ring;x<=ring && !found;++x) {
                        if (std::max(std::abs(x),std::abs(y))!=ring) continue;
                        at={center.x+x*2.f,center.y+y*2.f};
                        found=w.map().tryFloor(at.x,at.y) && w.canPlace(a.player,type,at);
                    }
                }
                require(found,"No valid scripted building site");
                int id=w.placeBuilding(a.player,type,at,true); g.push_back(id);
                w.events.push_back({sim::Event::Built,a.player,id,at,type});
            }
        }
        break;
    }
    case MissionActionKind::Order: {
        player(a.select.owner);
        auto ids=select(a.select,w);
        auto command=a.value=="move" ? sim::Command::Move : a.value=="patrol" ? sim::Command::Patrol : sim::Command::AttackMove;
        w.issue({command,a.select.owner,std::move(ids),centers_.at(a.key)});
        break;
    }
    case MissionActionKind::Objective:
        for (auto& o:objectives_) if (o.id==a.key) o.state=a.value=="complete" ? ObjectiveState::Complete : a.value=="failed" ? ObjectiveState::Failed : ObjectiveState::Active;
        break;
    case MissionActionKind::Reveal: case MissionActionKind::Conceal:
        player(a.player); w.missionFog(a.player,centers_.at(a.key),zone(a.key).radius,a.kind==MissionActionKind::Reveal); break;
    case MissionActionKind::Flag: counters_[a.key]=a.amount; break;
    case MissionActionKind::Counter:
        counters_[a.key]=int(std::clamp<int64_t>(int64_t(counter(a.key))+a.amount,-1000000,1000000)); break;
    case MissionActionKind::Dialogue: {
        MissionCue cue; cue.kind=a.kind; cue.dialogue.speaker=a.value; cue.dialogue.text=a.text;
        cue.dialogue.archive=a.archive; cue.dialogue.wavHint=a.member; cues_.push_back(std::move(cue)); break;
    }
    case MissionActionKind::Music: {
        music_=a.value; MissionCue cue; cue.kind=a.kind; cue.music=music_; cues_.push_back(std::move(cue)); break;
    }
    case MissionActionKind::Focus: {
        MissionCue cue; cue.kind=a.kind; cue.point=centers_.at(a.key); cues_.push_back(std::move(cue)); break;
    }
    case MissionActionKind::Victory: case MissionActionKind::Defeat: {
        player(a.player); int team=w.players()[a.player].team;
        if (a.kind==MissionActionKind::Victory) {
            require(std::none_of(objectives_.begin(),objectives_.end(),[](const auto& o){return o.category==ObjectiveClass::Primary && o.state!=ObjectiveState::Complete;}),"Scripted victory requires completed primary objectives");
        } else {
            int rival=-1; for (const auto& p:w.players()) if (p.team!=team) { rival=p.team; break; }
            team=rival;
        }
        for (auto& o:objectives_) if (o.state==ObjectiveState::Active) o.state=ObjectiveState::Failed;
        w.finishCampaign(team); break;
    }
    case MissionActionKind::Transfer:
        player(a.player); for (int id:select(a.select,w)) w.transferMissionEntity(id,a.player); break;
    case MissionActionKind::Ignite:
        for (int id:select(a.select,w)) if (auto* e=w.get(id);e->kind==sim::Kind::Building) e->fire=.72f;
        break;
    case MissionActionKind::Remove:
        for (int id:select(a.select,w)) w.destroy(id);
        break;
    case MissionActionKind::Points: w.players().at(a.player).points+=a.amount; break;
    }
    require(counters_.size()<=256 && groups_.size()<=128 && cues_.size()<=512,"Mission state limit exceeded");
}
std::vector<MissionCue> MissionRuntime::takeCues() { std::vector<MissionCue> result; result.swap(cues_); return result; }

std::string MissionRuntime::save() const {
    std::ostringstream out;
    out<<"MISSION-RUNTIME 1 "<<script_.fingerprint<<' '<<lastTick_<<' '<<initialized_<<' '<<std::quoted(music_)<<'\n';
    out<<objectives_.size()<<'\n';
    for (auto& o:objectives_) out<<std::quoted(o.id)<<' '<<int(o.state)<<'\n';
    out<<counters_.size()<<'\n';
    for (auto& [k,v]:counters_) out<<std::quoted(k)<<' '<<v<<'\n';
    out<<groups_.size()<<'\n';
    for (auto& [k,ids]:groups_) {
        out<<std::quoted(k)<<' '<<ids.size(); for (int id:ids) out<<' '<<id; out<<'\n';
    }
    out<<states_.size()<<'\n';
    for (auto& s:states_) {
        out<<s.fired<<' '<<s.armed<<' '<<s.lastFire<<' '<<s.occupants.size()<<'\n';
        for (auto& ids:s.occupants) { out<<ids.size(); for (int id:ids) out<<' '<<id; out<<'\n'; }
    }
    return out.str();
}
void MissionRuntime::restore(std::string_view data,const sim::World& world) {
    require(data.size()<=maxSaveSize,"Mission state too large");
    std::istringstream in{std::string(data)};
    require(word(in)=="MISSION-RUNTIME" && field<int>(in)==1 && field<uint64_t>(in)==script_.fingerprint,"Mission state version/definition mismatch");
    auto tick=field<uint64_t>(in); require(tick==world.tick(),"Mission state tick mismatch");
    bool initialized=bounded(in,0,1)!=0; auto music=word(in);
    require(initialized && (music.empty() || music=="auto" || music=="combat" || music=="normal"),"Invalid mission state header");
    auto objectives=objectives_; auto states=states_;
    require(field<size_t>(in)==objectives.size(),"Mission objective count mismatch");
    for (auto& o:objectives) { require(word(in)==o.id,"Mission objective ID mismatch"); o.state=ObjectiveState(bounded(in,0,3)); }
    std::map<std::string,int> counters;
    for (int n=bounded(in,0,256);n>0;--n) { auto k=word(in); require(counters.emplace(k,bounded(in,-1000000,1000000)).second,"Duplicate mission counter"); }
    std::map<std::string,std::vector<int>> groups;
    auto id=[&]{int value=bounded(in,0,65535); require(world.entityRecord(value),"Unknown mission saved entity"); return value;};
    for (int n=bounded(in,0,128);n>0;--n) {
        auto k=word(in); std::vector<int> ids;
        for (int count=bounded(in,0,4096);count>0;--count) ids.push_back(id());
        require(groups.emplace(k,std::move(ids)).second,"Duplicate mission saved group");
    }
    require(field<size_t>(in)==states.size(),"Mission trigger count mismatch");
    for (auto& s:states) {
        s.fired=bounded(in,0,1)!=0; s.armed=bounded(in,0,1)!=0; s.lastFire=field<uint64_t>(in);
        require(s.lastFire<=tick && field<size_t>(in)==s.occupants.size(),"Invalid mission trigger timer/condition count");
        for (auto& ids:s.occupants) {
            ids.clear(); for (int n=bounded(in,0,65536);n>0;--n) require(ids.insert(id()).second,"Duplicate area member");
        }
    }
    endLine(in);
    objectives_=std::move(objectives); states_=std::move(states); counters_=std::move(counters); groups_=std::move(groups);
    lastTick_=tick; initialized_=initialized; music_=std::move(music); cues_.clear();
}

std::string encodeMissionSave(const MissionSave& s) {
    require(s.tick<=maxMissionTicks && s.commands.size()<=100000,"Mission replay save exceeds limits");
    std::ostringstream out; out<<std::setprecision(std::numeric_limits<float>::max_digits10);
    out<<"MISSION-SAVE 1 "<<std::quoted(s.missionId)<<' '<<s.fingerprint<<' '<<s.tick<<' '<<s.worldHash<<'\n'
       <<std::quoted(s.runtime)<<'\n'<<s.commands.size()<<'\n';
    for (auto& e:s.commands) {
        const auto& c=e.command;
        out<<e.tick<<' '<<int(c.type)<<' '<<c.player<<' '<<c.point.x<<' '<<c.point.y<<' '<<c.target<<' '<<c.value<<' '<<c.force<<' '<<c.flag<<' '<<c.units.size();
        for (int id:c.units) out<<' '<<id; out<<'\n';
    }
    auto data=out.str(); require(data.size()<=maxSaveSize,"Mission replay save too large"); return data;
}
MissionSave decodeMissionSave(std::string_view data) {
    require(data.size()<=maxSaveSize,"Mission replay save too large"); std::istringstream in{std::string(data)};
    require(word(in)=="MISSION-SAVE" && field<int>(in)==1,"Unsupported mission save");
    MissionSave s; s.missionId=word(in); s.fingerprint=field<uint64_t>(in); s.tick=field<uint64_t>(in); s.worldHash=field<uint64_t>(in);
    require(s.tick<=maxMissionTicks && bool(in>>std::quoted(s.runtime)),"Invalid mission replay header");
    uint64_t last=0;
    for (int n=bounded(in,0,100000);n>0;--n) {
        MissionJournalEntry e; auto& c=e.command;
        e.tick=field<uint64_t>(in); require(e.tick>=last && e.tick<=s.tick,"Unordered/out-of-range mission command"); last=e.tick;
        c.type=sim::Command::Type(bounded(in,0,int(sim::Command::SetRally))); c.player=bounded(in,0,7);
        c.point={real(in,-4096,4096),real(in,-4096,4096)}; c.target=bounded(in,-1,65535);
        c.value=bounded(in,-1,1000000); c.force=bounded(in,0,1)!=0; c.flag=bounded(in,0,1)!=0;
        for (int count=bounded(in,0,4096);count>0;--count) c.units.push_back(bounded(in,0,65535));
        s.commands.push_back(std::move(e));
    }
    endLine(in); return s;
}
void replayMission(const MissionSave& s,sim::World& w,MissionRuntime& runtime) {
    require(s.missionId==runtime.script().id && s.fingerprint==runtime.script().fingerprint &&
            w.tick()==0 && s.tick<=maxMissionTicks,"Mission replay definition/clock mismatch");
    size_t next=0;
    for (;;) {
        while (next<s.commands.size() && s.commands[next].tick==w.tick()) {
            const auto& c=s.commands[next++].command;
            require(c.player==0 && !w.over(),"Invalid replay command owner/state");
            runtime.issue(c,w);
        }
        if (w.tick()==s.tick) break;
        require(!w.over(),"Mission replay ended before saved tick");
        w.step(); runtime.update(w); w.events.clear(); runtime.takeCues();
    }
    require(next==s.commands.size() && w.stateHash()==s.worldHash && runtime.save()==s.runtime,"Mission replay state diverged");
    runtime.restore(s.runtime,w); w.events.clear(); runtime.takeCues();
}
void writeMissionFile(const std::string& path,std::string_view text) {
    require(text.size()<=maxSaveSize,"Mission file too large");
    const std::filesystem::path final(path), temp(path+".tmp");
    { std::ofstream out(temp,std::ios::binary|std::ios::trunc); require(bool(out),"Cannot open mission temporary file");
      out.write(text.data(),std::streamsize(text.size())); out.flush(); require(bool(out),"Cannot write mission file"); }
    std::filesystem::rename(temp,final);
}
std::string readMissionFile(const std::string& path) {
    std::ifstream in(path,std::ios::binary|std::ios::ate); if (!in) return {};
    auto n=in.tellg(); require(n>=0 && n<=std::streamoff(maxSaveSize),"Mission file too large");
    std::string text(size_t(n),'\0'); in.seekg(0); in.read(text.data(),std::streamsize(text.size()));
    require(bool(in),"Cannot read mission file"); return text;
}
std::set<std::string> readMissionProgress(const std::string& path) {
    auto data=readMissionFile(path); if (data.empty()) return {};
    std::istringstream in(data); require(word(in)=="MISSION-PROGRESS" && field<int>(in)==1,"Invalid mission progress version");
    std::set<std::string> completed;
    for (int n=bounded(in,0,128);n>0;--n) require(completed.insert(word(in)).second,"Duplicate mission completion");
    endLine(in); return completed;
}
void completeMission(const std::string& path,const std::string& id,const std::string& alignment) {
    auto completed=readMissionProgress(path); completed.insert(id);
    if (!alignment.empty()) completed.insert(alignment);
    require(completed.size()<=128,"Mission progress limit");
    std::ostringstream out; out<<"MISSION-PROGRESS 1 "<<completed.size()<<'\n';
    for (auto& s:completed) out<<std::quoted(s)<<'\n';
    writeMissionFile(path,out.str());
}

}
