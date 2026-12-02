#include "canvas.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>

namespace br {
namespace {
const char* vs=R"(#version 300 es
layout(location=0) in vec2 p;
layout(location=1) in vec2 uv;
layout(location=2) in vec4 c;
layout(location=3) in float k;
uniform vec2 size;
out vec2 t; out vec4 col; flat out int kind;
void main(){ t=uv; col=c; kind=int(k+0.5); gl_Position=vec4(p.x/size.x*2.0-1.0,1.0-p.y/size.y*2.0,0.0,1.0); })";
const char* fs=R"(#version 300 es
precision mediump float;
uniform sampler2D tex;
in vec2 t; in vec4 col; flat in int kind; out vec4 o;
void main(){
    if (kind==0) { o=col; return; }
    vec4 s=texture(tex,t);
    if (kind==1) { o=vec4(col.rgb,col.a*s.r); return; }
    o=s*col;
})";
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
    glEnableVertexAttribArray(3); glVertexAttribPointer(3,1,GL_FLOAT,GL_FALSE,sizeof(V),reinterpret_cast<void*>(offsetof(V,k)));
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
    glUniform1i(glGetUniformLocation(prog_,"tex"),3);
    glActiveTexture(GL_TEXTURE0);
}
Canvas::~Canvas() {
    if (lost_) return;
    glDeleteProgram(prog_); glDeleteBuffers(1,&vbo_); glDeleteVertexArrays(1,&vao_); glDeleteTextures(1,&tex_);
    if (!owned_.empty()) glDeleteTextures(GLsizei(owned_.size()),owned_.data());
}

GLuint Canvas::upload(int w,int h,const uint8_t* rgba) {
    GLuint t;
    glActiveTexture(GL_TEXTURE3);
    glGenTextures(1,&t); glBindTexture(GL_TEXTURE_2D,t);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glActiveTexture(GL_TEXTURE0);
    owned_.push_back(t);
    return t;
}

void Canvas::begin(int w,int h) { width_=w; height_=h; verts_.clear(); draws_.clear(); }
void Canvas::bind(GLuint tex) {
    if (draws_.empty() || draws_.back().tex!=tex) {
        GLint first=GLint(verts_.size());
        if (!draws_.empty() && draws_.back().count==0) draws_.back()={tex,first,0};
        else draws_.push_back({tex,first,0});
    }
}
void Canvas::quad(float x0,float y0,float x1,float y1,float u0,float v0,float u1,float v1,Rgba c,float k) {
    V a{x0,y0,u0,v0,c.r,c.g,c.b,c.a,k}, b{x1,y0,u1,v0,c.r,c.g,c.b,c.a,k}, d{x0,y1,u0,v1,c.r,c.g,c.b,c.a,k}, e{x1,y1,u1,v1,c.r,c.g,c.b,c.a,k};
    verts_.insert(verts_.end(),{a,b,d,b,e,d});
    draws_.back().count+=6;
}
void Canvas::tri(float ax,float ay,float bx,float by,float cx,float cy,Rgba c) {
    if (draws_.empty()) bind(tex_);   // solids draw with whatever texture is bound
    verts_.insert(verts_.end(),{V{ax,ay,0,0,c.r,c.g,c.b,c.a,0},V{bx,by,0,0,c.r,c.g,c.b,c.a,0},V{cx,cy,0,0,c.r,c.g,c.b,c.a,0}});
    draws_.back().count+=3;
}
void Canvas::rect(float x,float y,float w,float h,Rgba c) {
    if (draws_.empty()) bind(tex_);
    quad(x,y,x+w,y+h,0,0,0,0,c,0);
}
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
void Canvas::line(float ax,float ay,float bx,float by,float t,Rgba c,std::array<float,4> clip) {
    // Liang-Barsky clipping of the segment to the rectangle.
    float t0=0, t1=1, dx=bx-ax, dy=by-ay;
    const float p[4]={-dx,dx,-dy,dy}, q[4]={ax-clip[0],clip[2]-ax,ay-clip[1],clip[3]-ay};
    for (int i=0;i<4;++i) {
        if (std::abs(p[i])<1e-6f) { if (q[i]<0) return; continue; }
        float r=q[i]/p[i];
        if (p[i]<0) t0=std::max(t0,r); else t1=std::min(t1,r);
        if (t0>t1) return;
    }
    float x0=ax+dx*t0, y0=ay+dy*t0, x1=ax+dx*t1, y1=ay+dy*t1;
    float len=std::hypot(x1-x0,y1-y0);
    if (len<1e-3f) return;
    float nx=-(y1-y0)/len*t*.5f, ny=(x1-x0)/len*t*.5f;
    tri(x0+nx,y0+ny,x1+nx,y1+ny,x0-nx,y0-ny,c);
    tri(x1+nx,y1+ny,x1-nx,y1-ny,x0-nx,y0-ny,c);
}
void Canvas::image(GLuint tex,float x,float y,float w,float h,Uv uv,Rgba tint) {
    if (!tex) return;
    bind(tex);
    quad(x,y,x+w,y+h,uv[0],uv[1],uv[2],uv[3],tint,2);
}
void Canvas::imageQuad(GLuint tex,const std::array<float,8>& p,Uv uv,Rgba c) {
    if (!tex) return;
    bind(tex);
    V a{p[0],p[1],uv[0],uv[1],c.r,c.g,c.b,c.a,2}, b{p[2],p[3],uv[2],uv[1],c.r,c.g,c.b,c.a,2},
      e{p[4],p[5],uv[2],uv[3],c.r,c.g,c.b,c.a,2}, d{p[6],p[7],uv[0],uv[3],c.r,c.g,c.b,c.a,2};
    verts_.insert(verts_.end(),{a,b,d,b,e,d});
    draws_.back().count+=6;
}
void Canvas::imageTriangle(GLuint tex,const std::array<float,6>& p,const std::array<float,6>& uv,Rgba c) {
    if (!tex) return;
    bind(tex);
    for (size_t i=0;i<6;i+=2)
        verts_.push_back({p[i],p[i+1],uv[i],uv[i+1],c.r,c.g,c.b,c.a,2});
    draws_.back().count+=3;
}
float Canvas::measure(const std::string& s,float px) const {
    float w=0, k=px/float(cellH_);
    for (unsigned char ch : s) w+=advance_[ch>=32 && ch<128 ? ch-32 : 0]*k;
    return w;
}
float Canvas::text(float x,float y,const std::string& s,float px,Rgba c) {
    float k=px/float(cellH_), start=x;
    float aw=float(cellW_*16), ah=float(cellH_*6);
    bind(tex_);
    for (unsigned char ch : s) {
        int i=ch>=32 && ch<128 ? ch-32 : 0;
        float cx=float(i%16*cellW_), cy=float(i/16*cellH_);
        quad(x,y+k,x+cellW_*k,y+(cellH_-1.5f)*k,(cx+.5f)/aw,(cy+1)/ah,(cx+cellW_-.5f)/aw,(cy+cellH_-1.5f)/ah,c,1);
        x+=advance_[i]*k;
    }
    return x-start;
}
void Canvas::end() {
    if (verts_.empty()) return;
    glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(prog_);
    glUniform2f(sizeLoc_,float(width_),float(height_));
    glBindVertexArray(vao_); glBindBuffer(GL_ARRAY_BUFFER,vbo_);
    glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(verts_.size()*sizeof(V)),verts_.data(),GL_STREAM_DRAW);
    glActiveTexture(GL_TEXTURE3);
    for (auto& d : draws_) {
        if (!d.count) continue;
        glBindTexture(GL_TEXTURE_2D,d.tex);
        glDrawArrays(GL_TRIANGLES,d.first,d.count);
    }
    glBindVertexArray(0);
    glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST);
    glActiveTexture(GL_TEXTURE0);
    verts_.clear(); draws_.clear();
}
}
