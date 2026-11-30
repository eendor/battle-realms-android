#pragma once
#include "sim.hpp"

namespace br::sim {

inline const char* eventName(Event::Type type) {
    switch (type) {
    case Event::Spawn: return "Spawn"; case Event::Trained: return "Trained";
    case Event::Built: return "Built"; case Event::Died: return "Died";
    case Event::Attack: return "Attack"; case Event::Hit: return "Hit";
    case Event::Birds: return "Birds"; case Event::Gear: return "Gear";
    case Event::Summon: return "Summon"; case Event::Harvest: return "Harvest";
    case Event::Defeat: return "Defeat"; case Event::Magic: return "Magic";
    case Event::Mount: return "Mount"; case Event::Garrison: return "Garrison";
    case Event::Upgrade: return "Upgrade"; case Event::Explosion: return "Explosion";
    case Event::Ignite: return "Ignite"; case Event::Heal: return "Heal";
    case Event::Cleanse: return "Cleanse"; case Event::Raise: return "Raise";
    case Event::Link: return "Link"; case Event::Steal: return "Steal";
    case Event::Sacrifice: return "Sacrifice"; case Event::Disarm: return "Disarm";
    case Event::SweepStarted: return "SweepStarted"; case Event::SweepHit: return "SweepHit";
    case Event::SummonExpired: return "SummonExpired";
    case Event::GearSacrifice: return "GearSacrifice"; case Event::Contagion: return "Contagion";
    case Event::Companion: return "Companion"; case Event::Feral: return "Feral";
    case Event::Armor: return "Armor"; case Event::Blessing: return "Blessing";
    case Event::Charge: return "Charge"; case Event::Trample: return "Trample";
    case Event::Damage: return "Damage";
    }
    return "Unknown";
}

// All pointers refer to immutable records during dispatch, before the next
// simulation step. A dead entity is still a valid subject for hit/death FX.
struct EventFeedback {
    const char* issue{};
    const Player* viewer{};
    const Entity* subject{};
    const UnitKind* unit{};
    const BuildingKind* building{};
    bool visible{}, explored{};
    float ground{};
};

inline EventFeedback inspectEventFeedback(const World& world,const Map& terrain,const Event& ev,int viewer) {
    EventFeedback result;
    auto fail=[&](const char* why) { result.issue=why; return result; };
    if (viewer<0 || size_t(viewer)>=world.players().size())
        return fail("viewer index out of range");
    result.viewer=&world.players()[viewer];
    const auto& cat=world.catalog();
    auto unit=[&](int type) {
        auto it=cat.units.find(type);
        return it==cat.units.end() ? nullptr : &it->second;
    };
    auto building=[&](int type) {
        auto it=cat.buildings.find(type);
        return it==cat.buildings.end() ? nullptr : &it->second;
    };
    Vec2 pos=ev.pos;
    bool fog=false, floor=false;
    switch (ev.type) {
    case Event::Damage:
        result.subject=world.entityRecord(ev.entity);
        if (!result.subject || !std::isfinite(ev.damage) || ev.damage<=0) return fail("invalid damage event");
        if (result.subject->owner<0 || size_t(result.subject->owner)>=world.players().size()) return fail("damage owner index out of range");
        if (auto z=terrain.tryFloor(pos.x,pos.y)) result.ground=*z;
        else return fail("invalid damage position");
        break;
    case Event::Died: case Event::Hit:
        result.subject=world.entityRecord(ev.entity);
        if (!result.subject) return fail("entity index out of range");
        if (result.subject->kind==Kind::Unit) {
            result.unit=unit(result.subject->type);
            if (!result.unit) return fail("entity unit type not in catalog");
        } else if (result.subject->kind==Kind::Building) {
            result.building=building(result.subject->type);
            if (!result.building) return fail("entity building type not in catalog");
        } else return fail("unknown entity kind");
        if (ev.type==Event::Died) {
            pos=result.subject->pos;
            fog=result.unit!=nullptr;
        } else {
            if (!std::isfinite(ev.damage) || ev.damage<0 ||
                !std::isfinite(ev.direction.x) || !std::isfinite(ev.direction.y))
                return fail("invalid hit damage/direction");
            fog=floor=true;
        }
        break;
    case Event::Built: case Event::Trained: case Event::Summon: case Event::Gear:
        if (ev.player<0 || size_t(ev.player)>=world.players().size())
            return fail("event player index out of range");
        result.subject=world.entityRecord(ev.entity);
        if (!result.subject) return fail("entity index out of range");
        if (ev.type==Event::Built) {
            result.building=building(ev.value);
            if (!result.building) return fail("built value not in building catalog");
        } else if (ev.type==Event::Trained || ev.type==Event::Summon) {
            result.unit=unit(ev.value);
            if (!result.unit) return fail("trained/summoned value not in unit catalog");
        }
        break;
    case Event::Harvest: fog=floor=ev.value==3; break;
    case Event::Explosion:
        if (ev.value<0) return fail("negative explosion radius");
        fog=floor=true; break;
    case Event::Magic: case Event::Heal: case Event::Cleanse: case Event::Raise: case Event::Birds:
    case Event::Link: case Event::Steal: case Event::Sacrifice: case Event::Disarm:
    case Event::SweepStarted: case Event::SweepHit: case Event::SummonExpired:
    case Event::GearSacrifice: case Event::Contagion: case Event::Companion:
    case Event::Feral: case Event::Armor: case Event::Blessing:
    case Event::Charge: case Event::Trample: case Event::Mount:
        fog=floor=true; break;
    case Event::Attack: fog=true; break;
    case Event::Ignite: case Event::Spawn: case Event::Defeat:
    case Event::Garrison: case Event::Upgrade: break;
    default: return fail("unknown event type");
    }
    if (fog) {
        const auto cell=world.fogState(viewer,pos);
        if (!cell) return fail("fog cell index out of range");
        result.visible=*cell==2;
        result.explored=*cell>=1;
    }
    if (floor && (result.visible || (ev.type==Event::Birds && result.explored))) {
        const auto z=terrain.tryFloor(pos.x,pos.y);
        if (!z) return fail("terrain cell index or height invalid");
        result.ground=*z;
    }
    return result;
}

} // namespace br::sim
