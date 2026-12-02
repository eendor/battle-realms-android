#pragma once
#include <GLES3/gl3.h>
#include <array>
#include <string>
#include <vector>

namespace br {
struct Rgba { float r,g,b,a; };
using Uv=std::array<float,4>;  // u0,v0,u1,v1
// Immediate-mode 2D batch in pixel coordinates (origin top-left).
class Canvas {
public:
    // atlas: 16 x 6 cells covering ASCII 32..127, each cell w x h pixels (alpha in the red channel).
    Canvas(int cellW,int cellH,const std::vector<uint8_t>& atlas,const std::array<float,96>& advance);
    ~Canvas();
    void contextLost() { lost_=true; }
    bool valid() const { return glIsProgram(prog_) && glIsTexture(tex_) && glIsBuffer(vbo_) && glIsVertexArray(vao_); }
    void begin(int width,int height);
    void rect(float x,float y,float w,float h,Rgba c);
    void frame(float x,float y,float w,float h,float t,Rgba c);
    void disc(float cx,float cy,float r,Rgba c,int segments=24);
    void ring(float cx,float cy,float r,float t,float fraction,Rgba c);
    // Thick line segment clipped to the rectangle clip = {x0,y0,x1,y1}.
    void line(float ax,float ay,float bx,float by,float t,Rgba c,std::array<float,4> clip);
    float text(float x,float y,const std::string& s,float px,Rgba c);   // returns advance
    // Draws a straight-alpha RGBA texture region. Batches split only when the texture changes.
    void image(GLuint tex,float x,float y,float w,float h,Uv uv,Rgba tint={1,1,1,1});
    // Pixel-space quad with arbitrary corners (for rotated arrows and ripples).
    void imageQuad(GLuint tex,const std::array<float,8>& xy,Uv uv,Rgba tint);
    void imageTriangle(GLuint tex,const std::array<float,6>& xy,const std::array<float,6>& uv,Rgba tint);
    GLuint upload(int w,int h,const uint8_t* rgba);
    float measure(const std::string& s,float px) const;
    void end();
private:
    struct V { float x,y,u,v,r,g,b,a,k; };   // k: 0 solid, 1 glyph alpha, 2 RGBA image
    struct Draw { GLuint tex; GLint first; GLsizei count; };
    std::vector<V> verts_;
    std::vector<Draw> draws_;
    std::vector<GLuint> owned_;
    bool lost_{};
    void bind(GLuint tex);
    GLuint prog_{}, vao_{}, vbo_{}, tex_{};
    GLint sizeLoc_{};
    int cellW_, cellH_, width_{1}, height_{1};
    std::array<float,96> advance_;
    void quad(float x0,float y0,float x1,float y1,float u0,float v0,float u1,float v1,Rgba c,float k);
    void tri(float ax,float ay,float bx,float by,float cx,float cy,Rgba c);
};
}
