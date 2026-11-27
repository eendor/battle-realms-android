// Resolves workbook sound events to members of Sound/*.H2O and checks their WAV headers.
#include "archive.hpp"
#include "sound.hpp"
#include <filesystem>
#include <iostream>
#include <map>

using namespace br;

int main(int argc,char** argv) {
    if (argc!=2) return 2;
    try {
        std::filesystem::path root(argv[1]);
        auto open=[&](const std::string& n){ return File(std::fopen((root/n).string().c_str(),"rb"),std::fclose); };
        Rules rules(open("Battle Realms.xlsx"));
        SoundBank bank(rules);
        struct Lib { Archive a; std::map<std::string,std::string> names; };
        auto index=[&](const char* path) {
            Lib l{Archive(open(path)),{}};
            for (auto& m : l.a.list()) {
                auto c=canonical(m.path);
                l.names.emplace(c.substr(c.find_last_of('/')+1),m.path);
            }
            return l;
        };
        Lib sfx=index("Sound/SFX.H2O"), speech=index("Sound/SpeechFX.H2O"), music=index("Sound/Music.H2O");
        int checked=0;
        auto check=[&](Lib& lib,const std::string& name,const std::string& what) {
            require(!name.empty(),"No sound resolved for "+what);
            auto it=lib.names.find(name);
            require(it!=lib.names.end(),"Missing "+name+" for "+what);
            auto bytes=lib.a.read(it->second);
            require(bytes.size()>44 && !std::memcmp(bytes.data(),"RIFF",4) && !std::memcmp(bytes.data()+8,"WAVE",4),"Not a WAV: "+name);
            ++checked;
        };
        int voiced=0, units=0;
        for (auto& [id,u] : rules.units) {
            int clan=u.integer("Clan");
            if (clan!=0 && clan!=2 && clan!=3 && clan!=5) continue;
            ++units;
            auto name=bank.speech(id,SoundBank::Voice::Selected,7);
            if (name.empty()) continue;
            check(speech,name,u.text("Name")); ++voiced;
        }
        require(voiced*2>units,"Fewer than half the clan units have selection speech");
        for (int w : {5,17,62,121,124}) check(sfx,bank.impact(w,false,3),"weapon "+std::to_string(w));
        for (int clan : {0,2,3}) {
            check(sfx,bank.clanEffect(clan,"SFXBuildingPlaced",1),"building placed");
            check(speech,bank.clanSpeech(clan,"SpeechFXVictory"),"victory speech");
            auto tracks=bank.music(clan);
            require(!tracks.empty(),"No music for clan");
            check(music,canonical(tracks.front()+"_Normal.wav"),"music");
            check(music,canonical(tracks.front()+"_Combat.wav"),"combat music");
        }
        std::cout<<voiced<<" of "<<units<<" clan units voiced, "<<checked<<" sound members verified\n";
    } catch (const std::exception& e) { std::cerr<<"FAILED: "<<e.what()<<'\n'; return 1; }
}
