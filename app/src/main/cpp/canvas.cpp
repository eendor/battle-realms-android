#include "canvas.hpp"
#include <cmath>
#include <cstddef>
#include <stdexcept>

namespace br {
namespace {
const char* vs=R"(#version 300 es
layout(location=0) in vec2 p;
layout(location=1) in vec2 uv;
layout(location=2) in vec4 c;
uniform vec2 size;
out vec2 t; out vec4 col;
void main(){ t=uv; col=c; gl_Position=vec4(p.x/size.x*2.0-1.0,1.0-p.y/size.y*2.0,0.0,1.0); })";
const char* fs=R"(#version 300 es
precision mediump float;
uniform sampler2D glyphs;
in vec2 t; in vec4 col; out vec4 o;
void main(){ float a=t.x<0.0 ? 1.0 : texture(glyphs,t).r; o=vec4(col.rgb,col.a*a); })";
GLuint shader(GLenum type,const char* src) {
    GLuint s=glCreateShader(type); glShaderSource(s,1,&src,nullptr); glCompileShader(s);
    GLint ok; glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
    if (!ok) throw std::runtime_error("HUD shader compile failed");
    return s;
}
}

Canvas::Canvas(int cellW,int cellH,const std::vector<uint8_t>& atlas,const std::array<float,96>& advance)
    : cellW_(cellW), cellH_(cellH), advance_(advance) {
    prog_=glCreateProgram();
    GLuint a=shader(GL_VERTEX_SHADER,vs), b=shader(GL_FRAGMENT_SHADER,fs);
    glAttachShader(prog_,a); glAttachShader(prog_,b); glLinkProgram(prog_);
    glDeleteShader(a); glDeleteShader(b);
    sizeLoc_=glGetUniformLocation(prog_,"size");
    glGenVertexArrays(1,&vao_); glBindVertexArray(vao_);
    glGenBuffers(1,&vbo_); glBindBuffer(GL_ARRAY_BUFFER,vbo_);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,sizeof(V),nullptr);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,sizeof(V),reinterpret_cast<void*>(offsetof(V,u)));
    glEnableVertexAttribArray(2); glVertexAttribPointer(2,4,GL_FLOAT,GL_FALSE,sizeof(V),reinterpret_cast<void*>(offsetof(V,r)));
    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE3);
    glGenTextures(1,&tex_); glBindTexture(GL_TEXTURE_2D,tex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT,1);
    glTexImage2D(GL_TEXTURE_2D,0,GL_R8,cellW*16,cellH*6,0,GL_RED,GL_UNSIGNED_BYTE,atlas.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT,4);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glUseProgram(prog_);
    glUniform1i(glGetUniformLocation(prog_,"glyphs"),3);
    glActiveTexture(GL_TEXTURE0);
}
Canvas::~Canvas() { glDeleteProgram(prog_); glDeleteBuffers(1,&vbo_); glDeleteVertexArrays(1,&vao_); glDeleteTextures(1,&tex_); }

void Canvas::begin(int w,int h) { width_=w; height_=h; verts_.clear(); }
void Canvas::quad(float x0,float y0,float x1,float y1,float u0,float v0,float u1,float v1,Rgba c) {
    V a{x0,y0,u0,v0,c.r,c.g,c.b,c.a}, b{x1,y0,u1,v0,c.r,c.g,c.b,c.a}, d{x0,y1,u0,v1,c.r,c.g,c.b,c.a}, e{x1,y1,u1,v1,c.r,c.g,c.b,c.a};
    verts_.insert(verts_.end(),{a,b,d,b,e,d});
}
void Canvas::tri(float ax,float ay,float bx,float by,float cx,float cy,Rgba c) {
    verts_.insert(verts_.end(),{V{ax,ay,-1,0,c.r,c.g,c.b,c.a},V{bx,by,-1,0,c.r,c.g,c.b,c.a},V{cx,cy,-1,0,c.r,c.g,c.b,c.a}});
}
void Canvas::rect(float x,float y,float w,float h,Rgba c) { quad(x,y,x+w,y+h,-1,0,-1,0,c); }
void Canvas::frame(float x,float y,float w,float h,float t,Rgba c) {
    rect(x,y,w,t,c); rect(x,y+h-t,w,t,c); rect(x,y+t,t,h-2*t,c); rect(x+w-t,y+t,t,h-2*t,c);
}
void Canvas::disc(float cx,float cy,float r,Rgba c,int n) {
    for (int i=0;i<n;++i) {
        float a0=6.2831853f*i/n, a1=6.2831853f*(i+1)/n;
        tri(cx,cy,cx+r*std::cos(a0),cy+r*std::sin(a0),cx+r*std::cos(a1),cy+r*std::sin(a1),c);
    }
}
void Canvas::ring(float cx,float cy,float r,float t,float fraction,Rgba c) {
    int n=int(32*std::clamp(fraction,0.f,1.f));
    for (int i=0;i<n;++i) {
        float a0=-1.5707963f+6.2831853f*i/32, a1=-1.5707963f+6.2831853f*(i+1)/32;
        float ox0=cx+r*std::cos(a0), oy0=cy+r*std::sin(a0), ox1=cx+r*std::cos(a1), oy1=cy+r*std::sin(a1);
        float ix0=cx+(r-t)*std::cos(a0), iy0=cy+(r-t)*std::sin(a0), ix1=cx+(r-t)*std::cos(a1), iy1=cy+(r-t)*std::sin(a1);
        tri(ox0,oy0,ox1,oy1,ix0,iy0,c); tri(ox1,oy1,ix1,iy1,ix0,iy0,c);
    }
}
float Canvas::measure(const std::string& s,float px) const {
    float w=0, k=px/float(cellH_);
    for (unsigned char ch : s) w+=advance_[ch>=32 && ch<128 ? ch-32 : 0]*k;
    return w;
}
float Canvas::text(float x,float y,const std::string& s,float px,Rgba c) {
    float k=px/float(cellH_), start=x;
    float aw=float(cellW_*16), ah=float(cellH_*6);
    for (unsigned char ch : s) {
        int i=ch>=32 && ch<128 ? ch-32 : 0;
        float cx=float(i%16*cellW_), cy=float(i/16*cellH_);
        quad(x,y,x+cellW_*k,y+cellH_*k,cx/aw,cy/ah,(cx+cellW_)/aw,(cy+cellH_)/ah,c);
        x+=advance_[i]*k;
    }
    return x-start;
}
void Canvas::end() {
    if (verts_.empty()) return;
    glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(prog_);
    glUniform2f(sizeLoc_,float(width_),float(height_));
    glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D,tex_);
    glBindVertexArray(vao_); glBindBuffer(GL_ARRAY_BUFFER,vbo_);
    glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(verts_.size()*sizeof(V)),verts_.data(),GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES,0,GLsizei(verts_.size()));
    glBindVertexArray(0);
    glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST);
    glActiveTexture(GL_TEXTURE0);
    verts_.clear();
}
}
