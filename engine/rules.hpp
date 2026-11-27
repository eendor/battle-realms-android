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
    Table unitGear, gearSlots, pathing, forests, startingTowns, startingArmies, models, projectiles;
    Table sounds, soundEvents, speech, speechEvents, unitSpeech, weaponSfx, music, clanSfx;
    std::map<int,std::string> buildingSymbols, acquisitionSymbols, unitSymbols;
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
