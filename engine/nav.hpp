#pragma once
#include "scene.hpp"

namespace br {
// One-world-unit navigation cells over the level heightmap. Static blockers are
// water deeper than wading depth and cliffs. Buildings add dynamic blockers.
class Grid {
public:
    static constexpr float cell=1.f;
    static constexpr float wadeDepth=.45f;   // provisional, see docs/SIMULATION.md
    static constexpr float cliffRise=1.1f;   // max rise per world unit, provisional
    void build(const Map& map);
    int width() const { return w_; }
    int height() const { return h_; }
    bool inside(int x,int y) const { return x>=0 && y>=0 && x<w_ && y<h_; }
    bool open(int x,int y) const { return inside(x,y) && !terrain_[idx(x,y)] && !blocked_[idx(x,y)]; }
    // NaN or infinite coordinates map to -1 (outside) instead of an undefined int conversion.
    static int cellOf(float v) { return std::isfinite(v) ? int(std::floor(std::clamp(v/cell,-1.f,1e6f))) : -1; }
    bool open(Vec2 p) const { return open(cellOf(p.x),cellOf(p.y)); }
    bool terrainOpen(int x,int y) const { return inside(x,y) && !terrain_[idx(x,y)]; }
    bool water(int x,int y) const { return inside(x,y) && terrain_[idx(x,y)]==2; }
    void addBlock(Vec2 lo,Vec2 hi,int delta);
    Vec2 nearestOpen(Vec2 p,int radius=12) const;
    bool clear(Vec2 a,Vec2 b) const;
    // Returns world waypoints ending at the goal or the closest reachable point.
    std::vector<Vec2> path(Vec2 from,Vec2 to,int budget=16000) const;
    int component(Vec2 p) const;
    float blockedFraction() const;
private:
    int w_{}, h_{};
    std::vector<uint8_t> terrain_;   // 0 open, 1 cliff, 2 water
    std::vector<uint16_t> blocked_;
    std::vector<int> components_;
    size_t idx(int x,int y) const { return size_t(y)*w_+x; }
    void label();
    mutable std::vector<float> g_;
    mutable std::vector<int> parent_;
    mutable std::vector<uint32_t> stamp_;
    mutable uint32_t search_{};
};
}
