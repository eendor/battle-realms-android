#include "rules.hpp"
#include <filesystem>
#include <iostream>

int main(int argc,char** argv) {
    try {
        if (argc!=2) return 2;
        const auto path=std::filesystem::path(argv[1])/"Battle Realms.xlsx";
        br::Rules rules(br::File(std::fopen(path.string().c_str(),"rb"),std::fclose));
        size_t routes=0,producers=0;
        for (const auto& [id,slots] : rules.training)
            for (auto& slot : slots) slot.input<0 ? ++producers : ++routes;
        br::require(routes==58 && producers==34 && rules.keeps.size()==4 && rules.huts.size()==4,
                    "The native workbook reader lost a training path, keep or hut");
        br::require(rules.recipe(2,5) && rules.recipe(2,5)->output==8 &&
                    rules.recipe(11,8) && rules.recipe(11,8)->output==2,"Dragon training chain mismatch");
        br::require(rules.units.at(0).text("Name")=="Dragon Archer" &&
                    rules.units.at(0).integer("MaxHealth")==210,"Incorrect workbook unit");
        br::require(rules.spawnMilliseconds(0,2,30,1)==8000 && rules.spawnMilliseconds(0,30,30,1)<0 &&
                    rules.spawnMilliseconds(0,15,30,2)<rules.spawnMilliseconds(0,15,30,1),
                    "Peasant population and hut-count curve mismatch");
        std::cout<<rules.units.size()<<" units, "<<rules.buildings.size()<<" buildings, "<<routes<<" training paths, "
                 <<producers<<" production slots, "<<rules.gear.size()<<" battle gear entries\n";
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n'; return 1;}
}
