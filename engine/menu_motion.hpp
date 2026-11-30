#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace br {
// Presentation clock, independent of simulation and drawable size.
struct MenuMotion {
    static constexpr float revolution=6.28318530718f;
    float time{}, screenAge{}, pressAmount{}, emblemAngle{}, pointerOpacity{};
    void enter() { screenAge=0; }
    void point() { pointerOpacity=1; }
    void advance(float dt,bool active,bool pressed) {
        if (!active || !std::isfinite(dt)) return;
        dt=std::clamp(dt,0.f,.1f);
        time+=dt;
        emblemAngle=std::fmod(emblemAngle+dt*revolution/6.f,revolution);
        pointerOpacity=std::max(0.f,pointerOpacity-dt*3.f);
        screenAge=std::min(1.f,screenAge+dt);
        pressAmount=std::lerp(pressAmount,pressed?1.f:0.f,1.f-std::exp(-dt*22.f));
    }
    float veil() const {
        float t=std::clamp(screenAge/.24f,0.f,1.f);
        return .32f*(1.f-t)*(1.f-t);
    }
    float glow() const { return .65f+.35f*std::sin(time*2.7f); }
};
inline std::array<float,2> rotateMenuPoint(float x,float y,float angle) {
    float c=std::cos(angle), s=std::sin(angle);
    return {x*c-y*s,x*s+y*c};
}
// Circular planar decorations may have individually authored mesh origins.
// Fit their exterior arc centers before rotating them as an assembly. This is
// presentation geometry, not an assumption about a source animation format.
inline std::array<float,2> circularMenuCenter(const std::vector<std::array<float,2>>& vertices) {
    using Point=std::array<float,2>;
    if (vertices.empty()) return {};
    std::vector<Point> pts;
    Point lo=vertices.front(),hi=lo;
    for (auto p:vertices) {
        for (int i=0;i<2;++i) { lo[i]=std::min(lo[i],p[i]); hi[i]=std::max(hi[i],p[i]); }
        if (pts.size()<96 && std::none_of(pts.begin(),pts.end(),[&](auto q){
            return std::hypot(p[0]-q[0],p[1]-q[1])<.001f;
        })) pts.push_back(p);
    }
    Point best{(lo[0]+hi[0])*.5f,(lo[1]+hi[1])*.5f};
    float extent=std::max(hi[0]-lo[0],hi[1]-lo[1]), scoreBest=-1e9f;
    if (extent<1e-5f) return best;
    for (size_t i=0;i<pts.size();++i) for (size_t j=i+1;j<pts.size();++j) for (size_t k=j+1;k<pts.size();++k) {
        const auto a=pts[i],b=pts[j],c=pts[k];
        float x=b[0]-a[0],y=b[1]-a[1],u=c[0]-a[0],v=c[1]-a[1];
        float det=2*(x*v-y*u);
        if (std::abs(det)<extent*extent*.00005f) continue;
        float b2=x*x+y*y,c2=u*u+v*v;
        Point center{a[0]+(v*b2-y*c2)/det,a[1]+(x*c2-u*b2)/det};
        float r=std::hypot(a[0]-center[0],a[1]-center[1]);
        if (r<extent*.4f || r>extent*.7f) continue;
        float score=0;
        for (auto p:pts) {
            float e=(std::hypot(p[0]-center[0],p[1]-center[1])-r)/r;
            if (std::abs(e)<.016f) score+=1.f;
            score-=80.f*std::max(0.f,e-.022f);
        }
        if (score>scoreBest) { scoreBest=score; best=center; }
    }
    return best;
}
}
