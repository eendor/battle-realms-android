#pragma once
#include <GLES3/gl3.h>
#include <array>
#include <string>
#include <vector>

namespace br {
struct Rgba { float r,g,b,a; };
// Immediate-mode 2D batch in pixel coordinates (origin top-left).
class Canvas {
public:
    // atlas: 16 x 6 cells covering ASCII 32..127, each cell w x h pixels (alpha in the red channel).
    Canvas(int cellW,int cellH,const std::vector<uint8_t>& atlas,const std::array<float,96>& advance);
    ~Canvas();
    void begin(int width,int height);
    void rect(float x,float y,float w,float h,Rgba c);
    void frame(float x,float y,float w,float h,float t,Rgba c);
    void disc(float cx,float cy,float r,Rgba c,int segments=24);
    void ring(float cx,float cy,float r,float t,float fraction,Rgba c);
    float text(float x,float y,const std::string& s,float px,Rgba c);   // returns advance
    float measure(const std::string& s,float px) const;
    void end();
private:
    struct V { float x,y,u,v,r,g,b,a; };
    std::vector<V> verts_;
    GLuint prog_{}, vao_{}, vbo_{}, tex_{};
    GLint sizeLoc_{};
    int cellW_, cellH_, width_{1}, height_{1};
    std::array<float,96> advance_;
    void quad(float x0,float y0,float x1,float y1,float u0,float v0,float u1,float v1,Rgba c);
    void tri(float ax,float ay,float bx,float by,float cx,float cy,Rgba c);
};
}
