#include "nav.hpp"
#include <limits>
#include <queue>

namespace br {
void Grid::build(const Map& map) {
    w_=int((map.width-1)*Map::tileSize/cell);
    h_=int((map.height-1)*Map::tileSize/cell);
    terrain_.assign(size_t(w_)*h_,0);
    blocked_.assign(size_t(w_)*h_,0);
    for (int y=0;y<h_;++y) for (int x=0;x<w_;++x) {
        float cx=(x+.5f)*cell, cy=(y+.5f)*cell;
        float z=map.floor(cx,cy);
        float rise=0;
        for (auto [dx,dy] : {std::pair{.5f,0.f},{-.5f,0.f},{0.f,.5f},{0.f,-.5f}})
            rise=std::max(rise,std::abs(map.floor(cx+dx,cy+dy)-z)/.5f);
        const auto& t=map.at(std::min(map.width-1,int(cx/Map::tileSize)),std::min(map.height-1,int(cy/Map::tileSize)));
        auto plane=map.water.find(t.water);
        uint8_t v=0;
        if (rise>cliffRise) v=1;
        if (plane!=map.water.end() && plane->second-z>wadeDepth) v=2;
        if (x==0 || y==0 || x==w_-1 || y==h_-1) v=std::max<uint8_t>(v,1);
        terrain_[idx(x,y)]=v;
    }
    label();
}

void Grid::label() {
    components_.assign(terrain_.size(),-1);
    int next=0;
    std::vector<int> stack;
    for (int start=0;start<int(terrain_.size());++start) {
        if (terrain_[start] || components_[start]>=0) continue;
        stack.push_back(start); components_[start]=next;
        while (!stack.empty()) {
            int c=stack.back(); stack.pop_back();
            int x=c%w_, y=c/w_;
            for (auto [dx,dy] : {std::pair{1,0},{-1,0},{0,1},{0,-1}}) {
                int nx=x+dx, ny=y+dy;
                if (!inside(nx,ny)) continue;
                int n=int(idx(nx,ny));
                if (terrain_[n] || components_[n]>=0) continue;
                components_[n]=next; stack.push_back(n);
            }
        }
        ++next;
    }
}

int Grid::component(Vec2 p) const {
    int x=cellOf(p.x), y=cellOf(p.y);
    return inside(x,y) ? components_[idx(x,y)] : -1;
}

float Grid::blockedFraction() const {
    return float(std::count_if(terrain_.begin(),terrain_.end(),[](uint8_t v){return v!=0;}))/terrain_.size();
}

void Grid::addBlock(Vec2 lo,Vec2 hi,int delta) {
    if (!std::isfinite(lo.x)||!std::isfinite(lo.y)||!std::isfinite(hi.x)||!std::isfinite(hi.y)) return;
    lo={std::clamp(lo.x,0.f,w_*cell),std::clamp(lo.y,0.f,h_*cell)};
    hi={std::clamp(hi.x,0.f,w_*cell),std::clamp(hi.y,0.f,h_*cell)};
    int x0=std::max(0,int(std::floor(lo.x/cell))), y0=std::max(0,int(std::floor(lo.y/cell)));
    int x1=std::min(w_-1,int(std::ceil(hi.x/cell))-1), y1=std::min(h_-1,int(std::ceil(hi.y/cell))-1);
    for (int y=y0;y<=y1;++y) for (int x=x0;x<=x1;++x)
        blocked_[idx(x,y)]=uint16_t(std::max(0,int(blocked_[idx(x,y)])+delta));
}

Vec2 Grid::nearestOpen(Vec2 p,int radius) const {
    int cx=cellOf(p.x), cy=cellOf(p.y);
    if (open(cx,cy)) return p;
    for (int r=1;r<=radius;++r) {
        float best=1e30f; Vec2 found{};
        for (int y=cy-r;y<=cy+r;++y) for (int x=cx-r;x<=cx+r;++x) {
            if (std::max(std::abs(x-cx),std::abs(y-cy))!=r || !open(x,y)) continue;
            Vec2 c{(x+.5f)*cell,(y+.5f)*cell};
            float d=(c.x-p.x)*(c.x-p.x)+(c.y-p.y)*(c.y-p.y);
            if (d<best) { best=d; found=c; }
        }
        if (best<1e30f) return found;
    }
    return p;
}

bool Grid::clear(Vec2 a,Vec2 b) const {
    // Exact cell traversal (Amanatides-Woo); crossing a corner requires both side cells.
    int x=cellOf(a.x), y=cellOf(a.y), tx=cellOf(b.x), ty=cellOf(b.y);
    if (!open(x,y) || !open(tx,ty)) return false;
    float dx=b.x-a.x, dy=b.y-a.y;
    int sx=dx>0 ? 1 : -1, sy=dy>0 ? 1 : -1;
    float inf=std::numeric_limits<float>::infinity();
    float ddx=dx!=0 ? cell/std::abs(dx) : inf, ddy=dy!=0 ? cell/std::abs(dy) : inf;
    float nx=dx!=0 ? ((sx>0 ? (x+1)*cell-a.x : a.x-x*cell)/std::abs(dx)) : inf;
    float ny=dy!=0 ? ((sy>0 ? (y+1)*cell-a.y : a.y-y*cell)/std::abs(dy)) : inf;
    for (int guard=0;(x!=tx || y!=ty) && guard<100000;++guard) {
        // An endpoint on a tile edge belongs to the floored cell. Once this
        // axis reaches that cell, stop testing crossings past the endpoint.
        if (x==tx) nx=inf;
        if (y==ty) ny=inf;
        if (std::abs(nx-ny)<1e-6f) {
            if (!open(x+sx,y) || !open(x,y+sy)) return false;
            x+=sx; y+=sy; nx+=ddx; ny+=ddy;
        } else if (nx<ny) { x+=sx; nx+=ddx; }
        else { y+=sy; ny+=ddy; }
        if (nx>1+ddx && ny>1+ddy) break;
        if (!open(x,y)) return false;
    }
    return x==tx && y==ty;
}

std::vector<Vec2> Grid::path(Vec2 from,Vec2 to,int budget) const {
    if (!inside(cellOf(from.x),cellOf(from.y)) || !inside(cellOf(to.x),cellOf(to.y))) return {};
    from=nearestOpen(from,4);
    to=nearestOpen(to);
    if (clear(from,to)) return {to};
    int sx=int(from.x/cell), sy=int(from.y/cell), tx=int(to.x/cell), ty=int(to.y/cell);
    if (!inside(sx,sy) || !inside(tx,ty) || !open(sx,sy) || !open(tx,ty)) return {};
    size_t n=size_t(w_)*h_;
    if (g_.size()!=n) { g_.assign(n,0); parent_.assign(n,-1); stamp_.assign(n,0); }
    if (++search_==0) { std::fill(stamp_.begin(),stamp_.end(),0); search_=1; }
    auto h=[&](int x,int y) {
        int dx=std::abs(x-tx), dy=std::abs(y-ty);
        return float(std::max(dx,dy))+.41421356f*float(std::min(dx,dy));
    };
    using Node=std::pair<float,int>;
    std::priority_queue<Node,std::vector<Node>,std::greater<Node>> open;
    int start=int(idx(sx,sy)), goal=int(idx(tx,ty));
    g_[start]=0; parent_[start]=-1; stamp_[start]=search_;
    open.push({h(sx,sy),start});
    int best=start; float bestH=h(sx,sy);
    int expanded=0;
    while (!open.empty() && expanded<budget) {
        auto [f,c]=open.top(); open.pop();
        int x=c%w_, y=c/w_;
        if (f-h(x,y)>g_[c]+1e-4f) continue;
        if (c==goal) { best=c; break; }
        ++expanded;
        float hc=h(x,y);
        if (hc<bestH) { bestH=hc; best=c; }
        for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx) {
            if (!dx && !dy) continue;
            int nx=x+dx, ny=y+dy;
            if (!this->open(nx,ny)) continue;
            if (dx && dy && (!this->open(x+dx,y) || !this->open(x,y+dy))) continue;
            int nc=int(idx(nx,ny));
            float cost=g_[c]+(dx && dy ? 1.41421356f : 1.f);
            if (stamp_[nc]==search_ && g_[nc]<=cost) continue;
            stamp_[nc]=search_; g_[nc]=cost; parent_[nc]=c;
            open.push({cost+h(nx,ny),nc});
        }
    }
    std::vector<Vec2> cells;
    for (int c=best;c>=0;c=parent_[c]) cells.push_back({(c%w_+.5f)*cell,(c/w_+.5f)*cell});
    std::reverse(cells.begin(),cells.end());
    if (best==goal) cells.back()=to;
    // String pulling: keep only waypoints needed for straight walkable segments.
    std::vector<Vec2> pulled;
    Vec2 anchor=from;
    size_t i=0;
    while (i<cells.size()) {
        size_t j=cells.size()-1;
        while (j>i && !clear(anchor,cells[j])) --j;
        pulled.push_back(cells[j]);
        anchor=cells[j];
        i=j+1;
    }
    if (pulled.empty()) pulled.push_back(from);
    return pulled;
}
}
