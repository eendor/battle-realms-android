#include "camera.hpp"
#include <algorithm>

namespace br {
Vec2 Camera::toScreen(Vec3 p) const {
    Vec3 v=p-focus;
    Vec2 R=right(), F=forward();
    float r=v.x*R.x+v.y*R.y, a=v.x*F.x+v.y*F.y;
    return {.5f+.5f*r/(half*aspect),.5f-.5f*(v.z*cosPitch+a*sinPitch)/half};
}
Vec2 Camera::groundAtFocusPlane(Vec2 s) const {
    const float r=(s.x-.5f)*2*half*aspect, a=(.5f-s.y)*2*half/sinPitch;
    const Vec2 R=right(),F=forward();
    return {focus.x+R.x*r+F.x*a,focus.y+R.y*r+F.y*a};
}
Vec3 Camera::toGround(Vec2 s,const Map& map) const {
    float r=(s.x-.5f)*2*half*aspect, u=(.5f-s.y)*2*half;
    Vec2 R=right(), F=forward();
    auto point=[&](float z) {
        float a=(u-(z-focus.z)*cosPitch)/sinPitch;
        return Vec3{focus.x+r*R.x+a*F.x,focus.y+r*R.y+a*F.y,z};
    };
    // Walk the viewing ray from above the highest terrain, then bisect its
    // first intersection. Fixed-point height iteration can miss steep slopes.
    auto [mn,mx]=std::minmax_element(map.tiles.begin(),map.tiles.end(),
        [](const Tile& a,const Tile& b){ return a.z<b.z; });
    float lo=mn->z-1.f, hi=mx->z+1.f, step=Map::tileSize*sinPitch/(4*cosPitch);
    for (float top=hi;top>lo;) {
        float bottom=std::max(lo,top-step);
        Vec3 p=point(bottom);
        if (p.z<=map.floor(p.x,p.y)) {
            for (int i=0;i<18;++i) {
                float mid=(top+bottom)*.5f; p=point(mid);
                if (p.z>map.floor(p.x,p.y)) top=mid; else bottom=mid;
            }
            p=point((top+bottom)*.5f); p.z=map.floor(p.x,p.y); return p;
        }
        top=bottom;
    }
    auto p=point(lo); p.z=map.floor(p.x,p.y); return p;
}
void Camera::anchor(Vec3 point,Vec2 screen,const Map& map) {
    // The new ground look-at lies on a parallel viewing ray through the
    // anchor. Solve its terrain height rather than keeping the old eye height.
    Camera target=*this;
    target.focus=point;
    auto at=target.toGround({1.f-screen.x,1.f-screen.y},map);
    focus=at;
    clamp(map);
}
void Camera::pan(Vec2 from,Vec2 to,const Map& map) {
    Vec3 a=toGround(from,map), b=toGround(to,map);
    focus.x+=a.x-b.x; focus.y+=a.y-b.y;
    clamp(map);
    anchor(a,to,map);
}
void Camera::zoom(float factor) { half=std::clamp(half/std::max(.01f,factor),5.f,70.f); }
void Camera::clamp(const Map& m) {
    focus.x=std::clamp(focus.x,0.f,(m.width-1)*Map::tileSize);
    focus.y=std::clamp(focus.y,0.f,(m.height-1)*Map::tileSize);
    focus.z=m.floor(focus.x,focus.y);
}
}
