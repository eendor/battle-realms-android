#include "rules.hpp"
#include <cmath>

namespace br {
namespace {
Rules::Table keyed(Workbook& book,const std::string& name,const std::string& key="Type") {
    Rules::Table table;
    for (auto& row : book.rows(name)) {
        int id=row.integer(key);
        require(table.emplace(id,std::move(row)).second,"Duplicate ID in "+name);
    }
    return table;
}
}

Rules::Rules(File file) {
    Workbook book(std::move(file));
    clans=keyed(book,"Data_Clans"); units=keyed(book,"Data_Units");
    buildings=keyed(book,"Data_Buildings"); weapons=keyed(book,"Data_Weapons");
    gear=keyed(book,"Data_BattleGear"); abilities=keyed(book,"Data_Abilities");
    unitGear=keyed(book,"Data_UnitAndBattleGear"); gearSlots=keyed(book,"Data_UnitToUnitAndBattleGear");
    techniques=keyed(book,"Data_Techniques"); upgrades=keyed(book,"Data_Upgrades");
    pathing=keyed(book,"Data_PathingCategory","Category"); forests=keyed(book,"Data_ForestAlerts");
    startingTowns=keyed(book,"Data_StartingTowns"); startingArmies=keyed(book,"Data_StartingArmies");
    world=keyed(book,"Data_WorldVariables").at(0);
    models=keyed(book,"Data_Models"); projectiles=keyed(book,"Data_Projectiles");
    sounds=keyed(book,"Data_Sounds"); soundEvents=keyed(book,"Data_SoundEvents");
    speech=keyed(book,"Data_SpeechFX"); speechEvents=keyed(book,"Data_SpeechFXEvents");
    unitSpeech=keyed(book,"Data_UnitSpeechFXEvents"); weaponSfx=keyed(book,"Data_WeaponSFX");
    music=keyed(book,"Data_Music"); clanSfx=keyed(book,"Data_ClanSFX");
    staticObjects=keyed(book,"Data_StaticObjects"); objects=keyed(book,"Data_Objects");
    teamColors=keyed(book,"Data_TeamColors","TeamColor");
    auto optionalTable=[&](const std::string& sheet,const std::string& key="Type") {
        try { return keyed(book,sheet,key); } catch (const std::exception&) { return Rules::Table{}; }
    };
    unitInnates=optionalTable("Data_UnitAndInnateAbilities");
    spells=optionalTable("Data_Spells");
    magicObjects=optionalTable("Data_MagicObjects");
    effects=optionalTable("Data_Effects");
    provinces=optionalTable("Data_Provinces");
    dialogueResources=optionalTable("Data_DialogueResources","ActorID");
    materials=optionalTable("Data_Materials");
    for (auto& [id,row] : keyed(book,"Enum_StaticObjectType","Code")) staticObjectCodes[row.text("Description")]=id;
    for (auto& [id,row] : keyed(book,"Enum_ObjectType","Code")) objectCodes[row.text("Description")]=id;
    for (auto& [id,row] : keyed(book,"Enum_BattleGearAcquisitionType","Code")) acquisitionSymbols[id]=row.text("Description");
    for (auto& [id,row] : keyed(book,"Enum_UnitType","Code")) {
        unitSymbols[id]=row.text("Description");
        unitBySymbol[row.text("Description")]=id;
    }
    auto classes=keyed(book,"Enum_UnitClassType","Code");
    auto role=std::find_if(classes.begin(),classes.end(),[](const auto& row) {
        return row.second.text("Description")=="UNITCLASS_PEASANT";
    });
    require(role!=classes.end(),"The workbook has no peasant class"); peasantClass=role->first;
    for (auto& [id,row] : keyed(book,"Enum_DamageClassType","Code")) {
        auto symbol=row.text("Description");
        if (symbol=="DAMAGECLASS_BLUNT") armorColumns[id]="AMBlunt";
        else if (symbol=="DAMAGECLASS_CUTTING") armorColumns[id]="AMCutting";
        else if (symbol=="DAMAGECLASS_PIERCING") armorColumns[id]="AMPiercing";
        else if (symbol=="DAMAGECLASS_FIRE") armorColumns[id]="AMFire";
        else if (symbol=="DAMAGECLASS_MAGICAL") armorColumns[id]="AMMagical";
        else if (symbol=="DAMAGECLASS_EXPLOSIVE") armorColumns[id]="AMExplosive";
    }
    auto symbols=keyed(book,"Enum_BuildingType","Code");
    for (auto& [id,row] : symbols) {
        buildingSymbols[id]=row.text("Description");
        buildingBySymbol[row.text("Description")]=id;
    }
    for (const auto& [id,building] : buildings) {
        int clan=building.integer("Clan");
        const auto& symbol=symbols.at(id).text("Description");
        if (symbol.starts_with("BUILDING_") && symbol.ends_with("_KEEP")) keeps[clan]=id;
        for (int i=1;i<=6;++i) {
            auto n=std::to_string(i);
            int before=building.integer("UnitIn"+n),after=building.integer("UnitOut"+n);
            if (before==-1 && after==-1) continue;
            require(units.contains(after) && (before==-1 || units.contains(before)),"Unresolved training slot");
            training[id].push_back({before,after,building.number("UnitTrainingRate"+n),building.number("UnitTrainingTime"+n)});
            if (before==-1 && symbol.ends_with("_PEASANTHUT") && units.at(after).integer("UnitClass")==peasantClass) {
                huts[clan]=id; peasants[clan]=after;
            }
        }
    }
    for (auto& row : book.rows("Data_BuildingTechTree")) {
        auto& needed=prerequisites[row.integer("Type")];
        for (int i=1;i<=4;++i) {
            int prereq=row.integer("Prerequisite"+std::to_string(i));
            if (prereq>=0) needed.push_back(prereq);
        }
    }
}

const Training* Rules::recipe(int building,int unit) const {
    auto it=training.find(building);
    if (it!=training.end())
        for (const auto& t : it->second) if (t.input==unit) return &t;
    return nullptr;
}

int Rules::spawnMilliseconds(int clan,int population,int cap,int workingHuts) const {
    if (workingHuts<=0 || population>=cap) return -1;
    const auto& c=clans.at(clan);
    int low=c.integer("MinTimeToCreatePeasant")*1000,high=c.integer("MaxTimeToCreatePeasant")*1000;
    int threshold=int(float(cap)*float(c.number("FastUnitPercent")))-1;
    if (population<=threshold) return low;
    // Original Skirmish scheduling routine at 0x580253. The curve denominator
    // uses 40, even for the lower population cap settings.
    float progress=float(population-threshold)/float(40-threshold);
    float hutWeight=0;
    for (int i=1;i<workingHuts;++i) hutWeight+=(1.f-hutWeight)/10.f;
    float blend=(1.f-hutWeight)*progress+hutWeight*progress*progress*progress;
    return low+int(float(high-low)*blend);
}
std::string Rules::propDescriptor(const std::string& kind) const {
    auto lookup=[&](const std::map<std::string,int>& codes,const Table& table) -> std::string {
        auto code=codes.find(kind);
        if (code==codes.end()) return {};
        auto row=table.find(code->second);
        if (row==table.end()) return {};
        int model=row->second.integer("ModelType");
        auto m=models.find(model);
        return model<0 || m==models.end() ? std::string{} : m->second.text("FileName");
    };
    auto name=lookup(staticObjectCodes,staticObjects);
    return name.empty() ? lookup(objectCodes,objects) : name;
}
std::array<float,3> Rules::teamColor(int index) const {
    if (teamColors.empty()) return {1,1,1};
    auto it=teamColors.begin();
    std::advance(it,size_t(std::max(0,index))%teamColors.size());
    return {float(it->second.number("R")),float(it->second.number("G")),float(it->second.number("B"))};
}
}
