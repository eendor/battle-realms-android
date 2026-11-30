#pragma once
#include "workbook.hpp"
#include <array>
#include <map>

namespace br {
struct Cost { int rice{},water{},points{}; };
struct Training { int input,output; double rate,seconds; };

class Rules {
public:
    explicit Rules(File workbook);
    using Table=std::map<int,DataRow>;
    Table units, buildings, clans, weapons, gear, abilities, techniques, upgrades;
    Table unitGear, gearSlots, pathing, forests, startingTowns, startingArmies, models, projectiles, materials;
    Table unitInnates, spells, magicObjects, effects, provinces, dialogueResources;
    Table sounds, soundEvents, speech, speechEvents, unitSpeech, weaponSfx, music, clanSfx;
    Table staticObjects, objects, teamColors;   // map props (Data_StaticObjects / Data_Objects), player colours
    std::map<std::string,int> staticObjectCodes, objectCodes;   // Enum_StaticObjectType / Enum_ObjectType symbol -> code
    std::map<std::string,int> unitBySymbol, buildingBySymbol;
    // Map object kind symbol (STATIC_OBJECT_FLORA_TREE1, OBJECT_STONE_HEAD) -> Data_Models descriptor, empty if none.
    std::string propDescriptor(const std::string& kind) const;
    // Data_TeamColors RGB, 0..1; index wraps over the table.
    std::array<float,3> teamColor(int index) const;
    std::map<int,std::string> buildingSymbols, acquisitionSymbols, unitSymbols;
    int unitCode(const std::string& sym) const { auto it=unitBySymbol.find(sym); return it==unitBySymbol.end() ? -1 : it->second; }
    int buildingCode(const std::string& sym) const { auto it=buildingBySymbol.find(sym); return it==buildingBySymbol.end() ? -1 : it->second; }
    DataRow world;
    std::map<int,std::vector<Training>> training;
    std::map<int,std::vector<int>> prerequisites;
    std::map<int,int> huts,peasants,keeps;
    std::map<int,std::string> armorColumns;
    int peasantClass{};
    const Training* recipe(int building,int unit) const;
    int spawnMilliseconds(int clan,int population,int cap,int workingHuts) const;
};
}
