#include "sound.hpp"
#include <charconv>

namespace br {
namespace {
int field(const DataRow& r,const std::string& column,int fallback=-1) {
    auto it=r.find(column);
    if (it==r.end() || it->second.empty()) return fallback;
    int value{};
    const auto& s=it->second;
    const auto parsed=std::from_chars(s.data(),s.data()+s.size(),value);
    return parsed.ec==std::errc{} ? value : fallback;
}
// Weighted pick over numbered columns: <prefix>01..10 with Weight01..10.
template<class Valid> int weighted(const DataRow& r,const std::string& prefix,uint32_t roll,Valid valid) {
    std::vector<std::pair<int,int>> options;
    uint64_t total=0;
    for (int i=1;i<=10;++i) {
        char n[3]={char('0'+i/10),char('0'+i%10),0};
        int id=field(r,prefix+n), w=std::max(1,field(r,std::string("Weight")+n,1));
        if (id>=0 && valid(id)) { options.push_back({id,w}); total+=w; }
    }
    if (options.empty()) return -1;
    uint64_t pick=roll%total;
    for (auto [id,w] : options) { if (pick<uint64_t(w)) return id; pick-=uint64_t(w); }
    return options.back().first;
}
std::string lower(std::string s) { return canonical(std::move(s)); }
std::string filename(const DataRow& row) {
    auto field=row.find("FileName");
    return field==row.end() ? "" : lower(field->second);
}
}

std::string SoundBank::speechEvent(int id,uint32_t roll) const {
    auto it=rules_.speechEvents.find(id);
    if (it==rules_.speechEvents.end()) return {};
    int file=weighted(it->second,"SpeechFX",roll,[&](int f){ return rules_.speech.contains(f); });
    auto found=rules_.speech.find(file);
    return found==rules_.speech.end() ? "" : filename(found->second);
}

std::string SoundBank::speech(int unitType,Voice voice,uint32_t roll) const {
    auto it=rules_.unitSpeech.find(unitType);
    if (it==rules_.unitSpeech.end()) return {};
    // Several units leave the selection event empty; fall back to the order replies.
    static const char* selected[]={"SpeechUnitSelected","SpeechWalkOrder","SpeechAttackUnitOrder"};
    static const char* walk[]={"SpeechWalkOrder","SpeechUnitSelected","SpeechAttackUnitOrder"};
    static const char* attack[]={"SpeechAttackUnitOrder","SpeechAttackYell","SpeechWalkOrder"};
    static const char* death[]={"SpeechDeath","SpeechDeath","SpeechDeath"};
    const char** chain=voice==Voice::Selected ? selected : voice==Voice::Walk ? walk : voice==Voice::Attack ? attack : death;
    for (int i=0;i<3;++i) {
        auto name=speechEvent(field(it->second,chain[i]),roll);
        if (!name.empty()) return name;
    }
    return {};
}

std::string SoundBank::event(int id,uint32_t roll) const {
    auto it=rules_.soundEvents.find(id);
    if (it==rules_.soundEvents.end()) return {};
    int sound=weighted(it->second,"SoundType",roll,[&](int s){ return rules_.sounds.contains(s); });
    auto found=rules_.sounds.find(sound);
    return found==rules_.sounds.end() ? "" : filename(found->second);
}

std::string SoundBank::impact(int weaponType,bool building,uint32_t roll) const {
    auto w=rules_.weapons.find(weaponType);
    if (w==rules_.weapons.end()) return {};
    auto row=rules_.weaponSfx.find(field(w->second,"WeaponImpactType"));
    if (row==rules_.weaponSfx.end()) return {};
    return event(field(row->second,building ? "ImpactWood" : "ImpactFlesh"),roll);
}

std::string SoundBank::clanEffect(int clan,const std::string& column,uint32_t roll) const {
    auto it=rules_.clanSfx.find(clan);
    return it==rules_.clanSfx.end() ? "" : event(field(it->second,column),roll);
}

std::string SoundBank::clanSpeech(int clan,const std::string& column) const {
    auto it=rules_.clanSfx.find(clan);
    if (it==rules_.clanSfx.end()) return {};
    int id=field(it->second,column);
    auto found=rules_.speech.find(id);
    return found==rules_.speech.end() ? "" : filename(found->second);
}

std::vector<std::string> SoundBank::music(int clan) const {
    std::vector<std::string> names;
    for (const auto& [id,r] : rules_.music) {
        if (field(r,"Menu",0)) continue;
        for (int k=1;k<=4;++k) if (field(r,"Clan"+std::to_string(k))==clan) { names.push_back(r.text("MusicName")); break; }
    }
    return names;
}
}
