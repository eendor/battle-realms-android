#pragma once
#include "scene.hpp"
#include <algorithm>
#include <array>
#include <numbers>

namespace br {
// Rigid assets have no universal authored forward axis. Use their principal
// bounding-box extent; near-spherical models use the normal +Y convention.
inline Vec3 longModelAxis(std::span<const Vertex> vertices) {
    if (vertices.empty()) return {0,1,0};
    Vec3 lo=vertices.front().p,hi=lo;
    for (const auto& v:vertices) {
        lo={std::min(lo.x,v.p.x),std::min(lo.y,v.p.y),std::min(lo.z,v.p.z)};
        hi={std::max(hi.x,v.p.x),std::max(hi.y,v.p.y),std::max(hi.z,v.p.z)};
    }
    Vec3 d=hi-lo;
    if (d.x>d.y*1.1f && d.x>d.z) return {1,0,0};
    if (d.z>d.y*1.1f && d.z>d.x) return {0,0,1};
    return {0,1,0};
}
inline Quat alignDirection(Vec3 axis,Vec3 direction) {
    axis=normalized(axis); direction=normalized(direction);
    if (dot(axis,axis)<.5f || dot(direction,direction)<.5f) return {};
    float cosine=std::clamp(dot(axis,direction),-1.f,1.f);
    if (cosine<-.99999f) {
        Vec3 n=normalized(cross(axis,std::abs(axis.x)<.9f ? Vec3{1,0,0} : Vec3{0,1,0}));
        return {0,n.x,n.y,n.z};
    }
    Vec3 n=cross(axis,direction);
    float scale=std::sqrt(2.f*(1.f+cosine));
    return {scale*.5f,n.x/scale,n.y/scale,n.z/scale};
}
// The long edge follows the physical tangent, even for a camera-parallel
// flight. A perpendicular side vector prevents degenerate quads at the poles.
inline std::array<Vec3,4> directionalQuad(Vec3 at,Vec3 direction,Vec3 view,float length,float width) {
    direction=normalized(direction);
    if (!(dot(direction,direction)>.5f)) direction={1,0,0};
    auto side=cross(direction,view);
    if (!(dot(side,side)>1e-6f))
        side=cross(direction,std::abs(direction.z)<.9f?Vec3{0,0,1}:Vec3{0,1,0});
    Vec3 dx=direction*(length*.5f),dy=normalized(side)*(width*.5f);
    return {at-dx-dy,at+dx-dy,at+dx+dy,at-dx+dy};
}
// The inner and outer edges both follow the ground. The fixed mesh stays
// small enough to stream for each visible marker with no per-marker allocation.
// Keep the horizontal surface above the terrain inside the basin.
inline Model::WellSurface exposedWellSurface(const Map& map,Vec3 origin,Model::WellSurface surface) {
    surface.center=origin+surface.center;
    float floor=map.floor(surface.center.x,surface.center.y);
    for (int i=0;i<16;++i) {
        const float angle=2.f*std::numbers::pi_v<float>*float(i)/16.f;
        const float x=surface.center.x+surface.radius.x*std::cos(angle);
        const float y=surface.center.y+surface.radius.y*std::sin(angle);
        if (const auto z=map.tryFloor(x,y)) floor=std::max(floor,*z);
    }
    surface.center.z=std::max(surface.center.z+.035f,floor+.055f);
    return surface;
}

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
