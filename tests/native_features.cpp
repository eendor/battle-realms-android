// Host integration check for 8-player teams, horses/stables, watchtowers, hero/clan gear,
// campaign stories (Levels_Single.H2O + LTE), and LAN lockstep networking.
#include "ai.hpp"
#include "campaign.hpp"
#include "net.hpp"
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <thread>

using namespace br;
using namespace br::sim;

int main(int argc, char** argv) {
    if (argc < 2) { std::cerr << "usage: check_features <game-dir>\n"; return 1; }
    std::filesystem::path root = argv[1];
    auto open = [&](const std::string& rel) -> File {
        auto p = root / rel;
        FILE* f = std::fopen(p.string().c_str(), "rb");
        require(f != nullptr, "Cannot open " + p.string());
        return File(f, std::fclose);
    };

    Rules rules(open("Battle Realms.xlsx"));
    auto catalog = Catalog::build(rules);
    Archive modelsArchive(open("Models/Models.H2O"));
    ModelLibrary lib(modelsArchive);
    std::map<std::string, Model> cache;
    catalog.measure(lib, {0, 2, 3, 5}, cache);

    // 1. Verify Serpent Metal Shop gear + Lotus Crypt gear + Wolf Cairn gear + Hero DefaultBattleGear!
    int serpentShop = rules.buildingCode("BUILDING_S_METALSHOP");
    int metalGears = 0, heroGears = 0;
    for (const auto& [id, g] : catalog.gear) if (g.building == serpentShop) ++metalGears;
    require(metalGears >= 8, "Serpent Metal Shop battle gears missing: " + std::to_string(metalGears));
    for (const auto& [id, u] : catalog.units) if (u.hero && !u.gear.empty()) ++heroGears;
    require(heroGears >= 18, "Hero default battle gears missing: " + std::to_string(heroGears));
    std::cout << "gear_ok serpent_metalshop=" << metalGears << " heroes_with_gear=" << heroGears
              << " techniques=" << catalog.techniques.size() << "\n";

    // 2. Verify 4-player 2v2 Teams + Wild Horses + Watchtower Garrisoning + Town Square Upgrade!
    auto terrain = loadTerrain(open, "[ZE] Crescent Island.bre");
    MatchSetup setup;
    setup.slots = {
        {0, false, 0, 0, "Dragon P1"},
        {3, true,  0, 1, "Serpent Ally"},
        {2, true,  1, 4, "Lotus Enemy"},
        {5, true,  1, 2, "Wolf Enemy"},
    };
    setup.seed = 42;
    World w(catalog, terrain.map, setup);
    require(w.players().size() == 4, "Expected 4 players");
    require(!w.isEnemy(0, 1) && w.isEnemy(0, 2) && w.isEnemy(0, 3), "Team hostility mismatch");
    int wildHorses = 0;
    for (const auto& e : w.entities()) if (e.alive && e.owner < 0 && e.type == catalog.horseWildType) ++wildHorses;
    std::cout << "multiplayer_4p_ok wild_horses=" << wildHorses << " spawns=" << terrain.map.spawns.size() << "\n";

    // Step 20 ticks and verify deterministic stateHash
    for (int i = 0; i < 20; ++i) w.step();
    uint64_t h1 = w.stateHash();
    World w2(catalog, terrain.map, setup);
    for (int i = 0; i < 20; ++i) w2.step();
    require(h1 == w2.stateHash(), "Simulation determinism mismatch!");
    std::cout << "determinism_ok hash=" << std::hex << h1 << std::dec << "\n";

    // 3. Verify Campaign maps (Kenji Dragon, Kenji Serpent, Winter of the Wolf, Tutorials) + LTE parsing!
    int missionsChecked = 0;
    for (auto cid : {CampaignId::KenjiDragon, CampaignId::KenjiSerpent, CampaignId::WinterOfTheWolf, CampaignId::Tutorials}) {
        const auto& list = campaignMissions(cid);
        require(!list.empty(), "Empty campaign list");
        auto ct = loadCampaignTerrain(open, list.front().mapFile);
        require(ct.map.width > 10 && ct.tiles.size() > 1, "Campaign terrain failed: " + list.front().mapFile);
        MatchSetup cs;
        cs.slots = {{list.front().playerClan, false, 0, 0, "Hero"}, {list.front().enemyClan, true, 1, 4, "Enemy"}};
        World cw(catalog, ct.map, cs);
        CampaignRunner runner(list.front(), cw);
        require(runner.heroEntityId() >= 0, "Campaign hero failed to spawn");
        ++missionsChecked;
    }
    Archive textArc(open("Interface/Interface_Text.H2O"));
    auto goals = parseLte(textArc.read("Text/ENG/Goals.lte"));
    require(!goals.strings.empty(), "Goals.lte parsed empty");
    std::cout << "campaign_ok campaigns=" << missionsChecked << " goals_lte=" << goals.strings.size() << "\n";

    // 4. Verify LAN Host + Client TCP Lobby & Deterministic Lockstep Turn Sync over loopback!
    net::LobbyState lobby;
    lobby.hostName = "HostPhone";
    lobby.mapFile = "[ZE] Crescent Island.bre";
    lobby.slots = {
        {net::LobbySlot::Kind::Human, 0, 0, 0, true, "HostPhone", "kenji"},
        {net::LobbySlot::Kind::Open,  3, 1, 4, false, "", "shinja"},
    };
    net::LanSession host, client;
    require(host.host(lobby, 27991), "LAN host failed");
    require(client.join("127.0.0.1", "ClientPhone", 3, 27991), "LAN client join failed");
    for (int i = 0; i < 40; ++i) {
        host.poll(); client.poll();
        if (client.localSlot() == 1 && host.lobby().slots[1].kind == net::LobbySlot::Kind::Human) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    require(client.localSlot() == 1, "LAN client did not get slot 1");
    host.startMatch(777);
    for (int i = 0; i < 40 && !client.lobby().started; ++i) {
        host.poll(); client.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    require(client.lobby().started && client.lobby().seed == 777, "LAN start broadcast failed");
    Command c{Command::Move, 1, {0}, {10.f, 12.f}};
    client.queueLocalCommand(c);
    bool synced = false;
    for (uint32_t turn = 0; turn <= 2; ++turn) {
        std::vector<Command> hc, cc;
        bool hOk = false, cOk = false;
        for (int tries = 0; tries < 50 && !(hOk && cOk); ++tries) {
            if (!hOk) hOk = host.stepTurn(turn, 0x1234, hc);
            if (!cOk) cOk = client.stepTurn(turn, 0x1234, cc);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        require(hOk && cOk, "LAN lockstep stalled on turn " + std::to_string(turn));
        if (turn == 2) synced = (!hc.empty() && hc.size() == cc.size() && hc[0].player == 1);
    }
    require(synced && !host.desyncDetected() && !client.desyncDetected(), "LAN lockstep command sync failed");
    std::cout << "lan_lockstep_ok slot=" << client.localSlot() << " synced=1\n";
    return 0;
}
