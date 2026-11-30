#pragma once
#include "sim.hpp"
#include <iomanip>
#include <sstream>

namespace br {
inline bool selectableUnit(const sim::World& w,int player,int id) {
    auto* e=w.get(id);
    return e && e->kind==sim::Kind::Unit && e->owner==player && !e->hidden && w.sees(player,*e);
}
struct ControlGroups {
    std::array<std::vector<int>,4> slots;
    void clear() { for (auto& g:slots) g.clear(); }
    void assign(int slot,const sim::World& w,int player,const std::vector<int>& ids) {
        if (slot<0 || size_t(slot)>=slots.size()) return;
        auto& g=slots[slot]; g.clear();
        for (int id:ids) if (selectableUnit(w,player,id)) g.push_back(id);
        std::sort(g.begin(),g.end()); g.erase(std::unique(g.begin(),g.end()),g.end());
    }
    std::vector<int> recall(int slot,const sim::World& w,int player) const {
        if (slot<0 || size_t(slot)>=slots.size()) return {};
        auto g=slots[slot];
        std::erase_if(g,[&](int id){return !selectableUnit(w,player,id);});
        return g;
    }
};
template<class OnScreen> std::vector<int> visibleSameType(const sim::World& w,int player,int type,OnScreen onscreen) {
    std::vector<int> ids;
    for (const auto& e:w.entities())
        if (e.type==type && selectableUnit(w,player,e.id) && onscreen(e)) ids.push_back(e.id);
    return ids;
}
struct AttackAlerts {
    Vec2 point{};
    float until{-1}, nextWarning{-1};
    bool active(float now) const { return now<until; }
    bool notify(float now,Vec2 at,bool offscreen,float damage) {
        if (!offscreen || !std::isfinite(damage) || damage<=0 || !std::isfinite(now) ||
            !std::isfinite(at.x) || !std::isfinite(at.y)) return false;
        if (!active(now) || now>=nextWarning) { point=at; until=now+8.f; }
        else until=std::max(until,now+2.f);
        if (now<nextWarning) return false;
        nextWarning=now+5.f; return true;
    }
    void dismiss() { until=-1; }
};
inline Vec2 mobileChipFace(float width,float height,bool numbered) {
    if (!numbered) return {width,height};
    float s=std::min(width,height)*.64f;
    return {s,s};
}
struct MobileSettings {
    // Master, SFX (including unit replies), music, scripted dialogue.
    std::array<float,4> volume{1,1,1,1};
    float pan{1}, zoom{1};
    bool fps{};
    std::string encode() const {
        std::ostringstream out; out<<std::setprecision(9)<<"MOBILE-SETTINGS 1";
        for (auto v:volume) out<<' '<<v;
        out<<' '<<pan<<' '<<zoom<<' '<<int(fps); return out.str();
    }
    static MobileSettings decode(std::string_view encoded) {
        if (encoded.empty()) return {};
        require(encoded.size()<512,"Oversized mobile settings");
        std::istringstream in{std::string(encoded)}; std::string magic,extra; int version{}, show{};
        MobileSettings s;
        require(bool(in>>magic>>version) && magic=="MOBILE-SETTINGS" && version==1,"Invalid mobile settings version");
        for (auto& v:s.volume) require(bool(in>>v) && std::isfinite(v) && v>=0 && v<=1,"Invalid volume");
        require(bool(in>>s.pan>>s.zoom>>show) && std::isfinite(s.pan) && s.pan>=.5f && s.pan<=2 &&
            std::isfinite(s.zoom) && s.zoom>=.5f && s.zoom<=2 && (show==0 || show==1) && !(in>>extra),"Invalid mobile settings");
        s.fps=show!=0; return s;
    }
};
}
