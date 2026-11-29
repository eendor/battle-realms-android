#pragma once
#include "scene.hpp"
#include <algorithm>
#include <array>
#include <numbers>

namespace br {
// The inner and outer edges both follow the ground. The fixed mesh stays
// small enough to stream for each visible marker with no per-marker allocation.
inline constexpr int groundRingSegments=64;
inline constexpr float groundRingLift=.10f;
using GroundRingMesh=std::array<Vertex,groundRingSegments*6>;
inline GroundRingMesh groundRingMesh(const Map& map,Vec2 center,float radius) {
    GroundRingMesh mesh{};
    constexpr int order[]={0,1,2,1,3,2};
    size_t n=0;
    for (int i=0;i<groundRingSegments;++i) {
        for (int j : order) {
            float a=2.f*std::numbers::pi_v<float>*float(i+(j&1))/groundRingSegments;
            float r=radius*((j>>1) ? 1.f : .82f);
            float x=center.x+r*std::cos(a), y=center.y+r*std::sin(a);
            mesh[n++]={{x,y,map.floor(x,y)+groundRingLift},{0,0,1},{}};
        }
    }
    return mesh;
}

// This is a presentation-only severity; fire is intentionally independent.
enum class DamageSmoke { None, Light, Heavy };
inline DamageSmoke damageSmoke(float integrity,bool complete,bool alive) {
    if (!complete || !alive || integrity>.5f) return DamageSmoke::None;
    return integrity<=.25f ? DamageSmoke::Heavy : DamageSmoke::Light;
}
inline float buildingHitShake(float age,float damage) {
    constexpr float duration=.28f;
    if (age<0 || age>=duration) return 0;
    float phase=age/duration;
    return std::clamp(damage*.006f,.025f,.16f)*(1-phase)*(1-phase)*std::sin(phase*4.f*std::numbers::pi_v<float>);
}
}
