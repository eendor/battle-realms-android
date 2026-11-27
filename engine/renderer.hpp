#pragma once
#include "scene.hpp"
#include <GLES3/gl3.h>
#include <map>

namespace br {
struct Batch {
    GLuint vao{}, vbo{}, ebo{}, skin{};
    GLsizei count{};
    GLenum indexType{};
    void upload(std::span<const Vertex> vertices,std::span<const uint16_t> indices={},bool dynamic=false);
    void uploadSkin(const Model& model);
    void draw() const;
    void clear();
};
struct Patch { Vec2 minimum,maximum; Batch land, water; };

// Fixed-pitch isometric camera with optional yaw. Screen coordinates are 0..1.
struct Camera {
    Vec3 focus{};
    float half{14}, aspect{1}, yaw{.78539816f};
    static constexpr float sinPitch=.64f, cosPitch=.76837491f;
    Vec2 right() const { return {std::cos(yaw),-std::sin(yaw)}; }
    Vec2 forward() const { return {std::sin(yaw),std::cos(yaw)}; }
    Vec2 toScreen(Vec3 p) const;
    Vec3 toGround(Vec2 screen,const Map& map) const;
    void pan(Vec2 fromScreen,Vec2 toScreen,const Map& map);
    void zoom(float factor);
    void clamp(const Map& map);
};
struct Color { float r{1},g{1},b{1},a{1}; };
struct DrawModel {
    const Model* model{};
    Vec3 pos{};
    float angle{}, time{};
    Anim anim{Anim::Idle};
    Color tint{0,0,0,0};   // rgb mixed in by alpha
    bool fogged{true};
};

class Renderer {
public:
    Renderer(const Map& map,const std::vector<Image>& tiles,const std::map<std::string,Model>& models);
    ~Renderer();
    Renderer(const Renderer&)=delete;
    Renderer& operator=(const Renderer&)=delete;
    void resize(int width,int height);
    int width() const { return width_; }
    int height() const { return height_; }
    // Fog cells: 0 unexplored, 1 explored, 2 visible (one per terrain tile).
    void fog(const std::vector<uint8_t>& cells,int w,int h);
    void begin(const Camera& camera);
    void model(const DrawModel& item);
    void disc(Vec3 at,float radius,Color color,bool filled);
    void water();
    std::string driver() const;
    // The palette upload path falls back to bind pose for rigs beyond the GPU limits.
    static constexpr size_t maxBones=64;
private:
    const Map& map_;
    Camera cam_;
    int width_{1},height_{1};
    GLuint shader_{},tileArray_{},fog_{};
    GLint cameraLoc_{}, scaleLoc_{}, offsetLoc_{}, modeLoc_{}, angleLoc_{}, tintLoc_{}, basisLoc_{}, sizeLoc_{};
    GLint rotationsLoc_{},shiftsLoc_{},fogScaleLoc_{},fogOnLoc_{};
    std::vector<Patch> patches_;
    struct Body { Batch batch; GLuint texture{}; bool skinned{}; };
    std::map<const Model*,Body> bodies_;
    BonePalette palette_;
    Batch ring_, solid_;
    Vec2 center_{};
    bool visible(const Patch& p) const;
    void pose(Vec3 offset,float angle,int mode,float size=1) const;
};
}
