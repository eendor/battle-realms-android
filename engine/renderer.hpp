#pragma once
#include "scene.hpp"
#include <GLES3/gl3.h>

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
class Renderer {
public:
    explicit Renderer(const Scene& data);
    ~Renderer();
    Renderer(const Renderer&)=delete;
    Renderer& operator=(const Renderer&)=delete;
    void resize(int width,int height);
    void panZoom(Vec2 oldCenter,Vec2 newCenter,float factor);
    int select(Vec2 screen);
    void frame(float time);
    float extent() const { return halfHeight_; }
    Vec3 focus() const { return focus_; }
private:
    const Scene& scene_;
    Vec3 focus_{};
    float halfHeight_{10}, aspect_{1};
    int width_{1},height_{1},selection_{-1};
    GLuint shader_{},tileArray_{};
    GLint cameraLoc_{}, scaleLoc_{}, offsetLoc_{}, modeLoc_{}, angleLoc_{}, tintLoc_{};
    GLint rotationsLoc_{},shiftsLoc_{};
    std::vector<Patch> patches_;
    std::vector<Batch> bodies_;
    std::vector<GLuint> textures_;
    std::vector<Vertex> scratch_;
    BonePalette palette_;
    std::vector<Vec3> places_;
    std::vector<float> angles_;
    Batch ring_;
    std::vector<Vertex> ringVertices_;
    std::optional<Vec3> ringPosition_;
    Vec2 screen(Vec3 pos) const;
    void pose(Vec3 offset,float angle,int mode) const;
};
}
