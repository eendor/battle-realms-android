#pragma once
#include "campaign.hpp"
#include "ai.hpp"
#include <iomanip>
#include <sstream>

namespace br {
struct SkirmishConfig {
    std::string map,profile;
    sim::MatchSetup setup;
    int difficulty{1},localPlayer{},speed{1};
    std::string encode() const {
        std::ostringstream out;
        auto slots=setup.slots;
        if (slots.empty()) for (auto [clan,ai]:setup.players) slots.push_back({clan,ai,-1,-1,{}});
        out<<"SKIRMISH 1 "<<std::quoted(map)<<' '<<std::quoted(profile)<<' '<<setup.seed<<' '
           <<setup.town<<' '<<setup.army<<' '<<setup.cap<<' '<<int(setup.fogOfWar)<<' '<<int(setup.spawnWildlife)<<' '
           <<difficulty<<' '<<localPlayer<<' '<<speed<<' '<<slots.size();
        for (auto& s:slots) out<<' '<<s.clan<<' '<<int(s.ai)<<' '<<s.team<<' '<<s.color<<' '<<std::quoted(s.name);
        return out.str();
    }
    static SkirmishConfig decode(std::string_view data) {
        require(data.size()<=8192,"Oversized skirmish setup");
        std::istringstream in{std::string(data)}; SkirmishConfig c;
        std::string magic,extra; int ver{},fog{},wild{},n{};
        require(bool(in>>magic>>ver>>std::quoted(c.map)>>std::quoted(c.profile)>>c.setup.seed>>
            c.setup.town>>c.setup.army>>c.setup.cap>>fog>>wild>>c.difficulty>>c.localPlayer>>c.speed>>n),"Invalid skirmish setup");
        require(magic=="SKIRMISH" && ver==1 && !c.map.empty() && c.map.size()<=256 &&
            c.map.find_first_of("/\\:") == std::string::npos && c.map.find("..")==std::string::npos &&
            !c.profile.empty() && c.profile.size()<=64 && c.profile.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==std::string::npos &&
            c.setup.seed>0 && c.setup.town>=0 && c.setup.town<=2 && c.setup.army>=0 && c.setup.army<=2 &&
            c.setup.cap>=-1 && c.setup.cap<=1024 && (fog==0||fog==1) && (wild==0||wild==1) &&
            c.difficulty>=0 && c.difficulty<=2 && n>=2 && n<=8 && c.localPlayer>=0 && c.localPlayer<n &&
            c.speed>=1 && c.speed<=32,"Invalid skirmish setup bounds");
        c.setup.fogOfWar=fog; c.setup.spawnWildlife=wild;
        for (int i=0;i<n;++i) {
            sim::PlayerSlot s; int ai{};
            require(bool(in>>s.clan>>ai>>s.team>>s.color>>std::quoted(s.name)) &&
                (s.clan==0||s.clan==2||s.clan==3||s.clan==5) && (ai==0||ai==1) &&
                s.team>=-1 && s.team<8 && s.color>=-1 && s.color<8 && s.name.size()<=128,"Invalid skirmish player");
            s.ai=ai; c.setup.slots.push_back(std::move(s));
        }
        require(!(in>>extra),"Trailing skirmish setup data"); return c;
    }
    uint64_t fingerprint() const {
        uint64_t h=14695981039346656037ULL;
        for (unsigned char ch:encode()) { h^=ch; h*=1099511628211ULL; }
        return h;
    }
};
inline MissionSave saveSkirmish(const SkirmishConfig& c,const sim::World& w,const std::vector<MissionJournalEntry>& commands) {
    require(!w.over() && !c.setup.scripted,"No active skirmish");
    return {"skirmish",c.encode(),c.fingerprint(),w.tick(),w.stateHash(),commands};
}
inline SkirmishConfig skirmishConfig(const MissionSave& s) {
    require(s.missionId=="skirmish","Not a skirmish checkpoint");
    auto c=SkirmishConfig::decode(s.runtime);
    require(s.fingerprint==c.fingerprint(),"Skirmish setup fingerprint mismatch"); return c;
}
inline void replaySkirmish(const MissionSave& s,const SkirmishConfig& c,sim::World& w,std::vector<sim::Brain>& brains) {
    require(s.missionId=="skirmish" && s.fingerprint==c.fingerprint() && w.tick()==0 &&
            s.tick<=uint64_t(7200)*sim::TickHz,"Invalid skirmish replay");
    size_t next=0;
    for (;;) {
        while (next<s.commands.size() && s.commands[next].tick==w.tick()) {
            const auto& command=s.commands[next++].command;
            require(command.player==c.localPlayer && !w.over(),"Invalid skirmish command owner/state");
            w.issue(command);
        }
        if (w.tick()==s.tick) break;
        require(!w.over(),"Skirmish ended before saved tick");
        for (auto& b:brains) b.update(w);
        w.step(); w.events.clear();
    }
    require(next==s.commands.size() && w.stateHash()==s.worldHash,"Skirmish replay state diverged");
    w.events.clear();
}
}
