#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace br {
// Presentation clock, independent of simulation and drawable size.
struct MenuMotion {
    float time{}, screenAge{}, pressAmount{};
    void enter() { screenAge=0; }
    void advance(float dt,bool active,bool pressed) {
        if (!active || !std::isfinite(dt)) return;
        dt=std::clamp(dt,0.f,.1f);
        time+=dt;
        screenAge=std::min(1.f,screenAge+dt);
        pressAmount=std::lerp(pressAmount,pressed?1.f:0.f,1.f-std::exp(-dt*22.f));
    }
    float veil() const {
        float t=std::clamp(screenAge/.24f,0.f,1.f);
        return .32f*(1.f-t)*(1.f-t);
    }
    float glow() const { return .65f+.35f*std::sin(time*2.7f); }
};
}
