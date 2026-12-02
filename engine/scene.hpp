#pragma once
#include "archive.hpp"
#include <cmath>
#include <functional>
#include <optional>

namespace br {
struct Vec2 { float x, y; };
struct Vec3 {
    float x{}, y{}, z{};
    Vec3 operator+(Vec3 v) const { return {x+v.x,y+v.y,z+v.z}; }
    Vec3 operator-(Vec3 v) const { return {x-v.x,y-v.y,z-v.z}; }
    Vec3 operator*(float s) const { return {x*s,y*s,z*s}; }
};
inline float dot(Vec3 a, Vec3 b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
inline Vec3 normalized(Vec3 v) { return v*(1.f/std::max(0.000001f, std::sqrt(dot(v,v)))); }

struct Quat {
    float w{1}, x{}, y{}, z{};
    Quat operator*(Quat b) const;
    Vec3 rotate(Vec3 v) const;
    static Quat blend(Quat a, Quat b, float t);
};
struct Vertex { Vec3 p, n; Vec2 uv; float layer{}; };
struct Tile { float z; int texture; uint32_t water; uint8_t material; };
struct Map {
    static constexpr float tileSize = 2.f;
    std::string name, tileset;
    std::vector<uint16_t> preview;   // 128x128 RGB565 thumbnail from the map header
    std::vector<std::string> textures;
    std::unordered_map<uint32_t,float> water;
    int width{}, height{};
    uint32_t maxPlayers{2};
    struct TeamStart { Vec3 p; uint32_t slot; };
    std::vector<TeamStart> starts;
    struct RicePlant { Vec3 position, adjacent; uint32_t cell; };
    std::vector<RicePlant> rice;
    // Placed static objects (trees, rocks, ruins) from the 56-byte object records; kind/label index objectNames.
    struct Prop { Vec3 position; std::array<float,4> rotation; Vec3 scale; uint32_t kind, label; };
    std::vector<Prop> props;
    // Wildlife/creature spawn points (CREATURE_HORSE, CREATURE_WOLF, etc.) from 40-byte records.
    struct SpawnPoint { Vec3 position; float radius{12.f}; uint32_t maxCount{1}, kind{}, label{}; };
    std::vector<SpawnPoint> spawns;
    // Campaign/script waypoints (WP_*, CAM_*) decoded from object names or records.
    struct Waypoint { Vec3 position; std::string name; };
    std::vector<Waypoint> waypoints;
    struct Placement {
        Vec3 position;
        float facing;
        int type, slot, healthPercent;
        bool building;
        std::string label;
    };
    std::vector<Placement> cast;
    std::vector<std::string> objectNames;
    std::vector<Tile> tiles;
    // TTS material letter -> Enum_TerrainCompositionType, -1 when unknown.
    std::array<int8_t,256> composition{};
    void applyTileset(View tts);
    const Tile& at(int x, int y) const {
        require(x>=0 && y>=0 && x<width && y<height,"Map cell out of range: "+std::to_string(x)+","+std::to_string(y));
        return tiles[size_t(y)*width+x];
    }
    float floor(float x, float y) const;
    std::optional<float> tryFloor(float x,float y) const;
    Vec3 terrainUV(int x,int y,int corner) const;
    Vec2 villageSite() const;
};
Map parseMap(View bytes);
struct Image { int w{}, h{}; Bytes rgba; };
Image decodeTga(View bytes);

struct Track {
    std::vector<float> times;
    std::vector<Vec3> translations;
    std::vector<Quat> rotations;
};
struct Clip { float duration{}; std::vector<Track> tracks; std::string name; };
struct Span { uint32_t first, count; };
struct Weight { uint32_t bone; float weight; };
enum class Anim : uint8_t { Idle, Walk, Run, Melee, Missile, Death, Harvest, Build, MntIdle, MntWalk, MntRun, MntMelee, MntMissile, Special, BldgConstruct, BldgDestroy, BldgRuins, RiceWalk, RiceIdle, WaterWalk, WaterIdle, WaterGather, WaterWell, WaterPour, WaterThrow, Count };
constexpr uint32_t animBit(Anim a) { return 1u<<unsigned(a); }
struct Rig {
    std::vector<Vec3> local, bind;
    std::vector<Vec3> world;        // LSK bind-pose bone positions (model space)
    std::vector<Quat> worldRot;     // LSK bind-pose bone orientations, w-first
    std::vector<std::string> names; // bone names
    std::vector<int32_t> parents;
    std::vector<Span> spans;
    std::vector<Weight> weights;
    Clip idle, walk;
    std::array<Clip,size_t(Anim::Count)> extra;  // Run and later, indexed by Anim
    // World units per second, from the root bone's forward travel over one cycle.
    float walkSpeed{}, runSpeed{};
    bool rigidBuilding{};
    const Clip& clip(Anim a) const;
    bool hasClip(Anim a) const { return a==Anim::Idle ? !idle.tracks.empty() : a==Anim::Walk ? !walk.tracks.empty() : !extra[size_t(a)].tracks.empty(); }
};
struct BonePalette {
    std::vector<Quat> rotations;
    std::vector<Vec3> shifts;
};
struct Model {
    std::string label;
    std::vector<Vertex> vertices;
    std::vector<uint16_t> indices;
    std::vector<uint32_t> positionIndex;
    std::optional<Rig> rig;
    Image texture;
    Image mask;            // TEXTURE/MASK_TEXTURES/*.tga: black pixels receive team color, white stay unchanged
    Image damagedTexture;  // *_Damaged.tga for buildings at <= 50% HP
    Image damagedMask;     // TeamTextureMaskDamaged for buildings at <= 50% HP
    bool isHighLod{};
    // Multi-piece assemblies (Wolf buildings) draw index ranges with their own texture sheets.
    // need/forbid: Model::Carry bits that must be set / clear in DrawModel::show for the part to draw.
    struct Part {
        uint32_t first, count; Image texture; uint8_t need{}, forbid{}; Image damagedTexture{};
        uint32_t animations{~0u};
        float reveal{};
        bool visible(Anim a,float phase) const { return (animations&animBit(a)) && (a!=Anim::BldgConstruct || phase>=reveal); }
    };
    enum Carry : uint8_t { CarryWater=1, CarryRice=2, WorkTool=4 };
    static uint8_t workProps(Anim a,int rice,int water) {
        if (a==Anim::Build) return WorkTool;
        if (a==Anim::Harvest) return 0; // sickle hand remains free; the pack is for transport
        if (a==Anim::WaterGather || a==Anim::WaterWell || a==Anim::WaterPour || a==Anim::WaterThrow || a==Anim::WaterWalk || a==Anim::WaterIdle) return CarryWater;
        if (a==Anim::RiceWalk || a==Anim::RiceIdle) return CarryRice;
        return uint8_t((rice>0 ? CarryRice : 0) | (water>0 ? CarryWater : 0));
    }
    std::vector<Part> parts;
    float height{};
    Vec2 lo{}, hi{};  // horizontal mesh bounds
    // Scaffolding and debris can legitimately extend beyond the intact
    // collision mesh. Keep the visual footprint separate from navigation.
    float constructionRadius{}, ruinsRadius{};
    struct WellSurface { Vec3 center; Vec2 radius; };
    std::optional<WellSurface> wellSurface;
    void pose(float seconds,Anim anim,BonePalette& palette) const;
    void pose(float seconds,bool walking,BonePalette& palette) const { pose(seconds,walking?Anim::Walk:Anim::Idle,palette); }
    void sample(float seconds, bool walking, std::vector<Vertex>& posed) const;
    void sample(float seconds,Anim anim,std::vector<Vertex>& posed) const;
    bool hasClip(Anim a) const { return rig && rig->hasClip(a); }
};
Model loadModel(Archive& archive, const std::string& id, const std::string& label, bool building,
                std::vector<std::string>& warnings);
// Resolves workbook Data_Models descriptors (for example D_ARCHER.lmd) through
// the resource names listed inside each LMD, for every clan's folders.
class ModelLibrary {
public:
    explicit ModelLibrary(Archive& archive);
    Model load(const std::string& descriptor,const std::string& label,std::vector<std::string>& warnings,bool rigidAllowed=false);
    std::optional<std::string> find(const std::string& basename) const;
    Image loadMask(const std::string& maskName) const;
private:
    void attachBuilding(Model& m,View lmd,const std::string& descriptor,const std::string& skeleton,std::vector<std::string>& warnings);
    void attach(Model& m,View lmd,const std::string& descriptor,uint32_t lodBit,std::vector<std::string>& warnings);
    std::optional<Model> assemble(const std::vector<std::string>& names,const std::string& label,std::vector<std::string>& warnings);
    Archive& archive_;
    std::unordered_map<std::string,std::string> byPath_;
    std::unordered_map<std::string,std::string> byName_;
};
struct Scene {
    Map map;
    std::vector<Image> tiles;
    std::vector<Model> models;
    std::vector<Vec2> positions;
    std::vector<std::string> warnings;
};
using OpenAsset = std::function<File(const std::string&)>;
Scene loadScene(const OpenAsset& open, const std::string& mapName);
struct Terrain {
    Map map;
    std::vector<Image> tiles;  // layer 0 is a neutral fallback
    std::vector<std::string> warnings;
};
// Map, tileset compositions and the terrain texture layers it uses.
Terrain loadTerrain(const OpenAsset& open, const std::string& mapName);
Bytes readAll(File& file);
}
