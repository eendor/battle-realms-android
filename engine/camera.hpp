#pragma once
#include "scene.hpp"

namespace br {
// Orthographic ground look-at camera; screen coordinates range from 0 to 1.
struct Camera {
    Vec3 focus{};
    static constexpr float defaultYaw=0.f;
    float half{14}, aspect{1}, yaw{defaultYaw};
    static constexpr float sinPitch=.64f, cosPitch=.76837491f;
    Vec2 right() const { return {std::cos(yaw),-std::sin(yaw)}; }
    Vec2 forward() const { return {std::sin(yaw),std::cos(yaw)}; }
    Vec2 toScreen(Vec3 p) const;
    Vec2 groundAtFocusPlane(Vec2 screen) const;
    Vec3 toGround(Vec2 screen,const Map& map) const;
    void pan(Vec2 fromScreen,Vec2 toScreen,const Map& map);
    void anchor(Vec3 point,Vec2 screen,const Map& map);
    void zoom(float factor);
    void clamp(const Map& map);
};

// North-up minimap. World +X is screen-right, +Y is screen-up at
// default camera yaw. Its inverse is shared by rendering and touch input.
struct MinimapView {
    float x,y,w,h,worldW,worldH;
    Vec2 pixel(Vec2 point) const { return {x+point.x/worldW*w,y+h-point.y/worldH*h}; }
    Vec2 world(Vec2 point) const {
        return {std::clamp((point.x-x)/w,0.f,1.f)*worldW,
                (1.f-std::clamp((point.y-y)/h,0.f,1.f))*worldH};
    }
};
}
