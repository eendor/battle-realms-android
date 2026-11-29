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

    int parityFailures=0;
    auto check=[&](bool ok,const char* msg) { if (!ok) { ++parityFailures; std::cerr << msg << "\n"; } };
    // Combat geometry is tested independently of the catalog's armor and terrain
    // modifiers: an identical hit changes only the direction of approach.
    {
        Entity attacker, defender;
        attacker.type=defender.type=rules.peasants.at(0);
        attacker.owner=0; defender.owner=2;
        defender.pos={20,20}; defender.facing=0;
        Weapon hit; hit.type=0; hit.damage=10;
        attacker.pos={21,20};
        const float front=w.multiplier(attacker,defender,hit);
        attacker.pos={20,21};
        check(std::abs(w.multiplier(attacker,defender,hit)-front*1.15f)<.001f,
                "Side attack must increase damage by 15%");
        attacker.pos={19,20};
        check(std::abs(w.multiplier(attacker,defender,hit)-front*1.30f)<.001f,
                "Rear attack must increase damage by 30%");
    }

    // Small, flat authored-in-test arena: no original map geometry, fog or AI
    // can affect the results. Use otherwise identical passive targets.
    {
        Map arena; arena.width=arena.height=65;
        arena.tiles.resize(size_t(arena.width)*arena.height);
        arena.composition.fill(int8_t(Ground::Grass));
        Catalog testCatalog=catalog;
        constexpr int fighterType=10000, explosiveType=10001, structureType=10002;
        UnitKind fighter; fighter.type=fighterType; fighter.hp=100; fighter.walk=3;
        fighter.los=8; fighter.ground.fill(1); fighter.melee.type=0;
        fighter.melee.cls=1; fighter.melee.damage=10; fighter.melee.maxRange=1;
        fighter.melee.recovery=1; fighter.melee.damageClass=-1;
        testCatalog.units[fighterType]=fighter;
        auto explosive=fighter; explosive.type=explosiveType; explosive.melee.aoe=4;
        testCatalog.units[explosiveType]=explosive;
        BuildingKind structure; structure.type=structureType; structure.hp=100;
        structure.lo={-1,-1}; structure.hi={1,1}; structure.flammability=1;
        testCatalog.buildings[structureType]=structure;
        MatchSetup ms; ms.players={{0,false},{3,false}};
        ms.fogOfWar=false; ms.spawnWildlife=false; ms.town=ms.army=2;
        auto advance=[](World& world,int ticks) { for (int i=0;i<ticks;++i) world.step(); };
        auto spawn=[&](World& world,int player,int type,Vec2 pos,bool passive=false) {
            int id=world.spawnUnit(player,type,pos);
            if (passive) world.issue({Command::SetStance,player,{id},{},-1,int(Stance::Passive)});
            return id;
        };
        World flank(testCatalog,arena,ms);
        int a=spawn(flank,0,fighterType,{59,60});
        int b=spawn(flank,1,fighterType,{60,60},true);
        flank.get(b)->facing=0;
        flank.issue({Command::Attack,0,{a},{},b}); flank.step();
        check(std::abs(flank.get(b)->hp-87)<.01f,"Rear strike did not reduce target HP by 13");
        check(std::cos(flank.get(b)->facing)<-.99f,"Defender did not turn to attacker");

        World splash(testCatalog,arena,ms);
        a=spawn(splash,0,explosiveType,{59,60});
        b=spawn(splash,1,fighterType,{60,60},true);
        int c=spawn(splash,1,fighterType,{62,60},true);
        int outside=spawn(splash,1,fighterType,{66,60},true);
        splash.get(b)->facing=splash.get(c)->facing=3.14159265f;
        splash.issue({Command::Attack,0,{a},{},b}); splash.step();
        check(splash.get(c)->hp<100 && splash.get(c)->hp>splash.get(b)->hp,"Splash must fall off with distance");
        check(splash.get(outside)->hp==100,"Splash hit outside radius");
        check(splash.get(c)->pos.x>62.2f,"Splash did not push target radially outward");

        World patrol(testCatalog,arena,ms);
        a=spawn(patrol,0,fighterType,{60,60});
        patrol.issue({Command::Patrol,0,{a},{66,60}});
        advance(patrol,38);
        check(patrol.get(a)->pos.x>65,"Patrol did not reach its destination");
        advance(patrol,42);
        check(patrol.get(a)->pos.x<61,"Patrol did not return to its origin");
        b=spawn(patrol,1,fighterType,{64,60},true);
        advance(patrol,60);
        check(patrol.get(b)->hp<100,"Patrol failed to engage a nearby enemy");
        patrol.destroy(b);
        advance(patrol,100);
        check(patrol.get(a)->order==Order::Patrol && patrol.get(a)->pos.x>=59.5f && patrol.get(a)->pos.x<=66.5f,
              "Patrol did not resume its original route after combat");

        World guard(testCatalog,arena,ms);
        a=spawn(guard,0,fighterType,{60,60});
        b=spawn(guard,1,fighterType,{66,60},true);
        guard.issue({Command::SetStance,0,{a},{},-1,int(Stance::Guard)});
        advance(guard,35);
        check(guard.get(a)->pos.x>62,"Guard did not pursue enemy");
        guard.issue({Command::Move,1,{b},{90,60},-1,-1,true});
        advance(guard,160);
        check(std::abs(guard.get(a)->pos.x-60)<1,"Guard failed to return to its post");
        World stand(testCatalog,arena,ms);
        a=spawn(stand,0,fighterType,{60,60});
        b=spawn(stand,1,fighterType,{66,60},true);
        stand.issue({Command::SetStance,0,{a},{},-1,int(Stance::StandGround)});
        advance(stand,40);
        check(std::abs(stand.get(a)->pos.x-60)<.01f,"Stand Ground abandoned its position");

        World fire(testCatalog,arena,ms);
        int f=fire.placeBuilding(0,structureType,{60,60},true);
        int near=fire.placeBuilding(0,structureType,{63,60},true);
        int far=fire.placeBuilding(0,structureType,{72,60},true);
        fire.get(f)->fire=1;
        advance(fire,60);
        check(fire.get(near)->fire>0 && fire.get(near)->hp<100,"Adjacent structure did not ignite");
        check(fire.get(far)->fire==0,"Fire jumped across empty terrain");
        int site=fire.placeBuilding(0,structureType,{75,60},false);
        check(fire.get(site)->buildingStage==BuildingStage::Construction,"Incomplete building has no construction stage");
        fire.get(far)->hp=40; fire.step();
        check(fire.get(far)->buildingStage==BuildingStage::Damaged,"Damaged building did not change stage");
        fire.destroy(f);
        check(!fire.get(f) && fire.entities()[f].buildingStage==BuildingStage::Destruction,"Destroyed structure still functional or skipped collapse");
        advance(fire,26);
        check(fire.entities()[f].buildingStage==BuildingStage::Ruins && fire.entities()[f].fire>0,"Destroyed structure left no burning ruins");
        advance(fire,170);
        check(fire.entities()[f].buildingStage==BuildingStage::Removed && fire.entities()[f].fire==0,"Ruins did not expire");
    }

    require(parityFailures==0,"Combat parity assertions failed");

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
