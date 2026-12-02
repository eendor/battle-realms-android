#pragma once
#include "camera.hpp"
#include "interface.hpp"
#include <GLES3/gl3.h>
#include <map>

namespace br {
struct Batch {
    GLuint vao{}, vbo{}, ebo{}, skin{};
    GLsizei count{};
    GLenum indexType{};
    void upload(std::span<const Vertex> vertices,std::span<const uint16_t> indices={},bool dynamic=false);
    void uploadSkin(const Model& model,const std::vector<uint32_t>& bones);
    void draw() const;
    void drawRange(uint32_t first,uint32_t count) const;
    void clear();
};
struct Patch { Vec2 minimum,maximum; Batch land, water; };

struct Color { float r{1},g{1},b{1},a{1}; };
struct DrawModel {
    const Model* model{};
    Vec3 pos{};
    float angle{}, time{};
    Anim anim{Anim::Idle};
    Color tint{0,0,0,0};   // rgb mixed in by alpha
    bool fogged{true};
    Color team{0,0,0,0};   // player team color (Data_TeamColors), alpha > 0.5 enables mask modulation
    Vec3 scale{1,1,1};     // per-axis scale (placed map props)
    bool shadow{true};     // casts a planar directional shadow
    uint8_t show{};        // Model::Carry bits: which carried attachments (bucket, rice pack) are out
    bool damaged{};        // true for buildings at <= 50% HP (swaps *_Damaged.tga & TeamTextureMaskDamaged)
    float phase{1.f};      // normalized lifecycle progress for building part visibility
    Quat orientation{};   // optional rigid rotation before ordinary yaw
};

// Frame order: begin (terrain) -> model/disc calls are queued -> water() flushes
// shadows, opaque models and blended discs, then draws the animated water.
class Renderer {
public:
    enum class AbilityVisual : uint8_t { Aura, Cleanse, Blind, Link, Theft, Sacrifice, Raise, Sweep, Expire };
    Renderer(const Map& map,const std::vector<Image>& tiles,const std::map<std::string,Model>& models);
    ~Renderer();
    void contextLost() { lost_=true; }
    size_t residentModels() const;
    bool valid() const { return glIsProgram(shader_) && glIsTexture(tileArray_) && glIsTexture(fog_) && glIsTexture(whiteTex_); }
    Renderer(const Renderer&)=delete;
    Renderer& operator=(const Renderer&)=delete;
    void resize(int width,int height);
    int width() const { return width_; }
    int height() const { return height_; }
    // Fog cells: 0 unexplored, 1 explored, 2 visible (one per terrain tile).
    void fog(const std::vector<uint8_t>& cells,int w,int h);
    void begin(const Camera& camera,float seconds=0);
    void model(const DrawModel& item);
    void structure(DrawModel item,float progress,float integrity,float collapse);
    void shockwave(Vec3 at,float radius,float phase);
    void corpse(DrawModel item,float age,float remaining);
    void abilityAura(Vec3 at,float radius,Color color,float phase);
    void abilityPulse(Vec3 at,float radius,Color color,float phase,AbilityVisual kind);
    void abilityLink(Vec3 a,Vec3 b,float phase);
    void abilitySweep(Vec3 head,Vec2 direction,float radius,float phase);
    void setBloodDecal(const Image& image);
    void bloodPool(Vec2 at,float radius,float angle,float opacity);
    void bloodSplatter(Vec3 at,Vec2 direction,float damage,float phase,uint32_t seed);
    void disc(Vec3 at,float radius,Color color,bool filled);
    void fragment(Vec3 at,float radius,float aspect,float angle,Color color);
    bool sprite(const WorldSprite& asset,Vec3 at,float width,float time,Color color={1,1,1,1},bool ground=false,uint32_t phase=0,bool additive=false,Vec3 direction={});
    bool projectileMaterial(const WorldSprite& asset,Vec3 at,Vec3 direction,float scale,float time,Color trail);
    void streak(Vec3 head,Vec3 direction,float length,float width,Color color);
    void wellWater(Vec3 origin,const Model::WellSurface& surface);
    void water();
    std::string driver() const;
    // Shadows need a stencil buffer; without one they are skipped rather than double-darkened.
    bool shadows() const { return stencil_; }
    // Only weighted bones occupy the GPU palette; oversized rigs use CPU skinning.
    static constexpr size_t maxBones=64;
private:
    const Map& map_;
    Camera cam_;
    int width_{1},height_{1};
    float seconds_{};
    bool stencil_{};
    bool lost_{};
    GLuint shader_{},tileArray_{},fog_{},whiteTex_{};
    GLint cameraLoc_{}, scaleLoc_{}, offsetLoc_{}, modeLoc_{}, angleLoc_{}, tintLoc_{}, basisLoc_{}, sizeLoc_{}, orientationLoc_{};
    GLint rotationsLoc_{},shiftsLoc_{},fogScaleLoc_{},fogOnLoc_{},teamLoc_{},timeLoc_{},shadowLoc_{};
    std::vector<Patch> patches_;
    struct PartTex { Model::Part part; GLuint tex{}, dmgTex{}; };
    struct Body { Batch batch; GLuint texture{}, dmgTexture{}, mask{}, dmgMask{}; std::vector<PartTex> parts; std::vector<uint32_t> bones; bool skinned{},cpuSkin{}; };
    std::map<const Model*,Body> bodies_;
    BonePalette palette_;
    BonePalette compactPalette_;
    std::vector<Vertex> posed_;
    Batch ring_, solid_, shard_;
    Batch decalMesh_;
    Batch spriteMesh_;
    std::map<const Image*,GLuint> spriteTextures_;
    struct SpriteDraw { GLuint tex; Vec3 at; float width,height; std::array<float,4> uv; Color color; bool ground; bool additive{}; Vec3 direction{}; };
    std::vector<SpriteDraw> spriteDraws_;
    GLuint bloodDecal_{};
    struct Decal { Vec2 at; float radius,angle,opacity; };
    std::vector<Decal> decals_;
    struct Disc { Vec3 at; float radius; Color color; bool filled; bool shard{}; float aspect{1},angle{}; };
    std::vector<DrawModel> queue_;
    std::vector<Disc> discs_;
    std::vector<Model::WellSurface> wellWater_;
    bool visible(const Patch& p) const;
    void pose(Vec3 offset,float angle,int mode,Vec3 size={1,1,1},Quat orientation={}) const;
    void drawBody(const DrawModel& item,bool shadowPass);
    void flush();
};
}
