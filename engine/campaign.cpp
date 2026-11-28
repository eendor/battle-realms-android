#include "campaign.hpp"
#include <algorithm>
#include <cmath>
#include <set>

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

}
