#include "scene.hpp"
#include <limits>

namespace br {
namespace {
// The two actor lists immediately follow the player table. An absent list
// occupies one zero word, not a version/count pair.
void readCast(View bytes,const std::vector<std::string>& names,Map& map) {
    Reader r(bytes);
    for (bool building:{false,true}) {
        if (!r.get<uint32_t>()) continue;
        auto count=r.get<uint32_t>();
        require(count<=r.left()/56,"Truncated map cast");
        for (uint32_t i=0;i<count;++i) {
            auto q=r.get<std::array<float,4>>();
            auto at=r.get<Vec3>();
            auto type=r.get<uint32_t>(), symbol=r.get<uint32_t>();
            r.take(4);
            auto label=r.get<uint32_t>(), slot=r.get<uint32_t>();
            r.take(4);
            auto hp=r.get<uint32_t>();
            require(symbol<names.size() && label<names.size() && type<65536 && slot<=9 && hp<=100 &&
                    std::isfinite(at.x) && std::isfinite(at.y) && std::isfinite(at.z),"Invalid map cast member");
            map.cast.push_back({at,2*std::atan2(q[3],q[0]),int(type),int(slot),int(hp),building,names[label]});
        }
    }
}

void readWaypoints(View bytes,const std::vector<std::string>& names,Map& map) {
    // Only accept a complete versioned array of distinct labels, on-map XYZ
    // and finite radii. Other sections also contain individual name indices.
    for (size_t off=0;off+28<=bytes.size();++off) {
        if (bytes[off]!=1) continue;
        Reader r(bytes.subspan(off));
        if (r.get<uint32_t>()!=1) continue;
        auto count=r.get<uint32_t>();
        if (!count || count>names.size() || count>r.left()/20) continue;
        bool named=false;
        std::vector<Map::Waypoint> found;
        for (uint32_t i=0;i<count;++i) {
            auto index=r.get<uint32_t>(); auto pos=r.get<Vec3>(); auto radius=r.get<float>();
            if (index>=names.size() || names[index].empty() || !(radius>0 && radius<500) ||
                !(pos.x>=0 && pos.x<map.width*2 && pos.y>=0 && pos.y<map.height*2) || !std::isfinite(pos.z)) break;
            auto key=canonical(names[index]);
            named|=key.starts_with("wp_") || key.starts_with("waypoint");
            if (std::any_of(found.begin(),found.end(),[&](const auto& p){return p.name==names[index];})) break;
            found.push_back({pos,names[index]});
        }
        if (named && found.size()==count && count>map.waypoints.size()) map.waypoints=std::move(found);
    }
}

std::vector<Map::RicePlant> findRice(View tail,const std::vector<std::string>& names,const Map& map) {
    auto name=std::find(names.begin(),names.end(),"OBJECT_STATIC_RICEWILD");
    if (name==names.end() || tail.size()<68) return {};
    uint32_t index=uint32_t(name-names.begin());
    const auto* key=reinterpret_cast<const uint8_t*>(&index);
    std::vector<Map::RicePlant> found;
    auto it=tail.begin()+40;
    while ((it=std::search(it,tail.end(),key,key+4))!=tail.end()) {
        Reader r(tail.subspan(size_t(it-tail.begin())-40));
        ++it;
        if (r.get<uint32_t>()!=1) continue;
        auto count=r.get<uint32_t>();
        if (!count || count>r.left()/60) continue;
        std::vector<Map::RicePlant> plants;
        auto onMap=[&](Vec3 p) {
            return p.x>=0 && p.y>=0 && p.x<(map.width-1)*Map::tileSize &&
                   p.y<(map.height-1)*Map::tileSize && std::isfinite(p.z);
        };
        for (uint32_t i=0;i<count;++i) {
            r.take(16);
            auto p=r.get<Vec3>();
            r.take(4);
            auto kind=r.get<uint32_t>(),label=r.get<uint32_t>();
            r.take(4);
            auto adjacent=r.get<Vec3>();
            auto cell=r.get<uint32_t>();
            if (kind!=index || label>=names.size() || !onMap(p) || !onMap(adjacent) ||
                cell!=uint32_t(int(p.x/Map::tileSize)+(map.width-1)*int(p.y/Map::tileSize))) break;
            plants.push_back({p,adjacent,cell});
        }
        if (plants.size()!=count) continue;
        require(found.empty(),"Ambiguous rice section");
        found=std::move(plants);
    }
    return found;
}

// Static object sections: u32 version 1, u32 count, then count 56-byte records of
// rotation quaternion (4 f32), world XYZ, u32, kind and label name indices, u32 and XYZ scale.
// A section is accepted only when every record has a unit quaternion, an on-map
// position, valid name indices and a sane scale; overlapping matches are skipped.
std::vector<Map::Prop> findProps(View tail,const std::vector<std::string>& names,const Map& map) {
    constexpr size_t stride=56;
    std::vector<Map::Prop> found;
    float W=(map.width-1)*Map::tileSize, H=(map.height-1)*Map::tileSize;
    size_t off=0;
    while (off+8<=tail.size()) {
        uint32_t version, count;
        std::memcpy(&version,tail.data()+off,4); std::memcpy(&count,tail.data()+off+4,4);
        if (version!=1 || !count || count>20000 || off+8+size_t(count)*stride>tail.size()) { ++off; continue; }
        std::vector<Map::Prop> section;
        section.reserve(count);
        for (uint32_t i=0;i<count;++i) {
            Reader r(tail.subspan(off+8+size_t(i)*stride,stride));
            auto q=r.get<std::array<float,4>>();
            auto p=r.get<Vec3>();
            r.take(4);
            auto kind=r.get<uint32_t>(), label=r.get<uint32_t>();
            r.take(4);
            auto s=r.get<Vec3>();
            float n=q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3];
            bool ok=std::abs(n-1)<1e-3f && p.x>=0 && p.y>=0 && p.x<=W && p.y<=H && std::isfinite(p.z) &&
                    kind<names.size() && label<names.size() && s.x>.05f && s.y>.05f && s.z>.05f && s.x<20 && s.y<20 && s.z<20;
            if (!ok) break;
            section.push_back({p,q,s,kind,label});
        }
        if (section.size()!=count) { ++off; continue; }
        found.insert(found.end(),section.begin(),section.end());
        off+=8+size_t(count)*stride;
    }
    return found;
}

std::vector<Map::SpawnPoint> findSpawns(View tail,const std::vector<std::string>& names,const Map& map) {
    auto sp=std::find(names.begin(),names.end(),"STATIC_OBJECT_SPAWNPOINT");
    if (sp==names.end() || tail.size()<48) return {};
    uint32_t spIdx=uint32_t(sp-names.begin());
    constexpr size_t stride=40;
    float W=(map.width-1)*Map::tileSize, H=(map.height-1)*Map::tileSize;
    std::vector<Map::SpawnPoint> found;
    size_t off=0;
    while (off+8+stride<=tail.size()) {
        uint32_t ver, cnt;
        std::memcpy(&ver,tail.data()+off,4); std::memcpy(&cnt,tail.data()+off+4,4);
        if (ver!=1 || !cnt || cnt>4096 || off+8+size_t(cnt)*stride>tail.size()) { ++off; continue; }
        std::vector<Map::SpawnPoint> sec;
        sec.reserve(cnt);
        for (uint32_t i=0;i<cnt;++i) {
            Reader r(tail.subspan(off+8+size_t(i)*stride,stride));
            uint32_t u0=r.get<uint32_t>(), kind=r.get<uint32_t>(), label=r.get<uint32_t>();
            auto p=r.get<Vec3>();
            float rad=r.get<float>();
            uint32_t maxC=r.get<uint32_t>(), objEnum=r.get<uint32_t>(), objName=r.get<uint32_t>();
            bool ok=(kind<names.size() && label<names.size() && objName==spIdx && objEnum==66 &&
                     p.x>=0 && p.y>=0 && p.x<=W && p.y<=H && std::isfinite(p.z) &&
                     std::isfinite(rad) && rad>=0 && rad<500 && maxC<=128);
            if (!ok) break;
            sec.push_back({p,rad,maxC,kind,label});
        }
        if (sec.size()!=cnt) { ++off; continue; }
        found.insert(found.end(),sec.begin(),sec.end());
        off+=8+size_t(cnt)*stride;
    }
    return found;
}

std::vector<Map::TeamStart> findTeamStarts(View tail, const std::vector<std::string>& names,
                                          const Map& map, uint32_t count) {
    if (!count || count>16) return {};
    std::array<uint32_t,2> header{1,count};
    const auto* key=reinterpret_cast<const uint8_t*>(header.data());
    std::vector<Map::TeamStart> found;
    while (tail.size()>=8+count*20) {
        auto it=std::search(tail.begin(),tail.end(),key,key+8);
        if (it==tail.end()) break;
        auto candidate=tail.subspan(size_t(it-tail.begin()));
        if (candidate.size()<8+count*20) break;
        Reader records(candidate.subspan(8));
        tail=candidate.subspan(1);
        std::vector<Map::TeamStart> starts;
        for (uint32_t i=0;i<count;++i) {
            auto p=records.get<Vec3>();
            auto index=records.get<uint32_t>(),slot=records.get<uint32_t>();
            if (index>=names.size() || canonical(names[index])!="team_start_point_"+std::to_string(slot) ||
                !(p.x>=0 && p.x<=(map.width-1)*Map::tileSize && p.y>=0 && p.y<=(map.height-1)*Map::tileSize) ||
                !std::isfinite(p.z) || std::any_of(starts.begin(),starts.end(),[&](auto s){ return s.slot==slot; })) break;
            starts.push_back({p,slot});
        }
        if (starts.size()!=count) continue;
        if (!found.empty()) return {};
        found=std::move(starts);
    }
    return found;
}
}

Map parseMap(View bytes) {
    Reader r(bytes);
    Map m;
    float version = r.get<float>();
    require(version == .68f || version == .70f, "Unsupported multiplayer map version");
    m.name = r.string();
    r.string();
    r.take(8);
    auto players=r.get<uint32_t>();
    m.maxPlayers=std::clamp(players,2u,8u);
    r.take(8);
    require(r.get<uint32_t>() == 1 && r.get<uint16_t>() == 0, "Unsupported map preview");
    {
        auto thumb=r.take(128*128*2);
        m.preview.resize(128*128);
        std::memcpy(m.preview.data(),thumb.data(),thumb.size());
    }
    require(r.get<uint32_t>() == 1, "Invalid map texture table");
    m.textures = stringTable(r.take(r.get<uint32_t>()));
    require(r.get<uint32_t>() == 1, "Invalid tileset record");
    m.tileset = r.string();
    require(!m.tileset.empty() && m.tileset.find_first_of("/\\.") == std::string::npos, "Invalid tileset name");
    require(r.get<uint32_t>() == 2, "Invalid map environment");
    r.take(48);
    auto hasWater = r.get<uint32_t>();
    require(hasWater <= 1, "Invalid water table");
    if (hasWater) {
        auto count = r.get<uint32_t>();
        for (uint32_t i = 0; i < count; ++i) {
            auto id = r.get<uint32_t>();
            float z = r.get<float>();
            require(std::isfinite(z), "Invalid water elevation");
            m.water.emplace(id,z);
        }
    }
    r.take(version == .70f ? 44 : 40);
    m.width = r.get<int32_t>();
    m.height = r.get<int32_t>();
    r.take(4);
    require(m.width > 1 && m.height > 1 && uint64_t(m.width)*m.height <= 4'000'000, "Invalid grid dimensions");
    auto block = decodeBlock(r);
    size_t cells = size_t(m.width)*m.height;
    require(block.size() == cells*21, "Map grid length mismatch");
    Reader grid(block);
    m.tiles.reserve(cells);
    for (size_t i = 0; i < cells; ++i) {
        float z = grid.get<float>();
        grid.take(5);
        auto material = grid.get<uint8_t>();
        int tex = grid.get<int32_t>();
        auto water = grid.get<uint32_t>();
        grid.take(3);
        require(std::isfinite(z) && tex >= -1 && tex < int(m.textures.size()), "Invalid terrain sample");
        m.tiles.push_back({z,tex,water,material});
    }
    r.take(version == .70f ? 28 : 24);
    auto names=stringTable(r.take(r.get<uint32_t>()));
    require(r.get<uint32_t>()==1,"Invalid player records");
    r.take(size_t(r.get<uint32_t>())*72);
    auto objects=r.take(r.left());
    readCast(objects,names,m);
    readWaypoints(objects,names,m);
    m.starts=findTeamStarts(objects,names,m,players);
    m.rice=findRice(objects,names,m);
    m.props=findProps(objects,names,m);
    m.spawns=findSpawns(objects,names,m);
    m.objectNames=std::move(names);
    return m;
}

void Map::applyTileset(View tts) {
    composition.fill(-1);
    Reader r(tts);
    require(r.get<uint32_t>()==4,"Unsupported TTS version");
    r.take(4); r.string();
    auto count=r.get<uint32_t>();
    require(count<=256,"Invalid TTS material count");
    for (uint32_t i=0;i<count;++i) {
        r.string();
        auto code=r.get<uint8_t>();
        r.string();
        auto kind=r.get<uint32_t>();
        r.take(4);
        require(kind<16,"Invalid TTS composition");
        composition[code]=int8_t(kind);
    }
}

Vec3 Map::terrainUV(int x,int y,int corner) const {
    const auto& surface=at(x-x%2,y-y%2);
    return {float(x%2+(corner&1))*.5f,1.f-float(y%2+(corner>>1))*.5f,float(surface.texture)};
}

float Map::floor(float x, float y) const {
    if (!std::isfinite(x)) x = 0;
    if (!std::isfinite(y)) y = 0;
    return tryFloor(x,y).value_or(0.f);
}
std::optional<float> Map::tryFloor(float x,float y) const {
    if (!std::isfinite(x) || !std::isfinite(y) || width<2 || height<2 ||
        size_t(width)>tiles.size()/size_t(height)) return std::nullopt;
    float u = std::clamp(x/tileSize,0.f,float(width-1)), v = std::clamp(y/tileSize,0.f,float(height-1));
    int i = std::min(int(u),width-2), j = std::min(int(v),height-2);
    u -= i; v -= j;
    const size_t index=size_t(j)*width+i;
    float a=tiles[index].z, b=tiles[index+1].z, c=tiles[index+width].z, d=tiles[index+width+1].z;
    float z=u+v <= 1 ? a + u*(b-a) + v*(c-a) : d + (1-u)*(c-d) + (1-v)*(b-d);
    if (!std::isfinite(z)) return std::nullopt;
    return z;
}

Vec2 Map::villageSite() const {
    if (!starts.empty()) {
        auto p=starts.front().p;
        return {p.x,p.y};
    }
    int radius = std::min({3, (width-1)/2, (height-1)/2});
    Vec2 winner{(width-1)*tileSize/2,(height-1)*tileSize/2};
    float best = std::numeric_limits<float>::max();
    for (int y=radius; y<height-radius; ++y) {
        for (int x=radius; x<width-radius; ++x) {
            float roughness = 0;
            for (int dy=-radius; dy<=radius; ++dy) {
                for (int dx=-radius; dx<=radius; ++dx) {
                    const auto& t = at(x+dx,y+dy);
                    roughness = std::max(roughness, std::abs(t.z-at(x,y).z));
                    auto plane = water.find(t.water);
                    if ((plane != water.end() && plane->second >= t.z) || t.texture < 0)
                        roughness = 10000.f;
                }
            }
            float cost = roughness + .012f * (std::abs(x-width*.5f) + std::abs(y-height*.5f));
            if (cost < best) { best=cost; winner={x*tileSize,y*tileSize}; }
        }
    }
    return winner;
}

Image decodeTga(View bytes) {
    Reader r(bytes);
    uint8_t id = r.get<uint8_t>(), palette = r.get<uint8_t>(), type = r.get<uint8_t>();
    r.take(9);
    int w=r.get<uint16_t>(), h=r.get<uint16_t>(), bits=r.get<uint8_t>();
    auto flags = r.get<uint8_t>();
    require(!palette && type == 2 && (bits == 24 || bits == 32), "Unsupported TGA pixel layout");
    require(w && h && uint64_t(w)*h <= 16777216, "Invalid TGA dimensions");
    r.take(id);
    auto src = r.take(size_t(w)*h*(bits/8));
    Image image{w,h,Bytes(size_t(w)*h*4)};
    // File order is normalized to top-left to match the game's Direct3D UVs.
    for (int y=0; y<h; ++y) for (int x=0; x<w; ++x) {
        int sx = flags & 16 ? w-1-x : x;
        int sy = flags & 32 ? y : h-1-y;
        auto s = (size_t(sy)*w+sx)*(bits/8);
        auto d = (size_t(y)*w+x)*4;
        image.rgba[d] = src[s+2]; image.rgba[d+1] = src[s+1]; image.rgba[d+2] = src[s];
        image.rgba[d+3] = bits == 32 ? src[s+3] : 255;
    }
    return image;
}
}
