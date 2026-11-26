#include "renderer.hpp"
#include <cstddef>
#include <numbers>

namespace br {
namespace {
constexpr float axis=.70710678f, sinPitch=.64f, cosPitch=.76837491f;
constexpr float twoPi=2*std::numbers::pi_v<float>;
const char* vert=R"(#version 300 es
layout(location=0) in vec3 p;
layout(location=1) in vec3 n;
layout(location=2) in vec2 uv;
layout(location=3) in float layer;
uniform vec3 camera, shift;
uniform vec2 scale, turn;
out vec3 normal;
out vec3 texCoord;
out float distanceFromCenter;
vec2 rotate2(vec2 v) { return vec2(turn.x*v.x-turn.y*v.y,turn.y*v.x+turn.x*v.y); }
void main() {
    vec3 world=vec3(rotate2(p.xy),p.z)+shift;
    vec3 v=world-camera;
    float along=dot(v.xy,vec2(0.70710678));
    gl_Position=vec4(dot(v.xy,vec2(0.70710678,-0.70710678))*scale.x,
                     (v.z*0.76837491-along*0.64)*scale.y,
                     -(along*0.76837491+v.z*0.64)/4096.0,1.0);
    normal=vec3(rotate2(n.xy),n.z);
    texCoord=vec3(uv,layer);
    distanceFromCenter=length(v.xy);
})";
const char* frag=R"(#version 300 es
precision highp float;
precision highp sampler2DArray;
uniform sampler2DArray terrain;
uniform sampler2D body;
uniform int mode;
uniform float selected;
in vec3 normal;
in vec3 texCoord;
in float distanceFromCenter;
out vec4 color;
void main() {
    if(mode==2) { color=vec4(0.16,0.48,0.61,0.55); return; }
    if(mode==3) { color=vec4(1.0,0.86,0.32,1.0); return; }
    vec4 base=mode==0 ? texture(terrain,texCoord) : texture(body,texCoord.xy);
    if (mode==1 && base.a<0.3) discard;
    float light=0.52+0.48*max(0.0,dot(normalize(normal),vec3(-0.36,-0.48,0.80)));
    vec3 lit=base.rgb*light+selected*vec3(0.16,0.12,0.02);
    color=vec4(mix(lit,vec3(0.41,0.51,0.56),smoothstep(32.0,220.0,distanceFromCenter)*0.6),1.0);
})";

GLuint compile(GLenum type,const char* source) {
    GLuint s=glCreateShader(type);
    glShaderSource(s,1,&source,nullptr);
    glCompileShader(s);
    GLint ok=0;
    glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
    if (!ok) {
        char message[2048]{};
        glGetShaderInfoLog(s,sizeof(message),nullptr,message);
        glDeleteShader(s);
        throw std::runtime_error(std::string("GLES shader compile failed: ")+message);
    }
    return s;
}

GLuint program() {
    auto vs=compile(GL_VERTEX_SHADER,vert), fs=compile(GL_FRAGMENT_SHADER,frag);
    GLuint p=glCreateProgram();
    glAttachShader(p,vs); glAttachShader(p,fs); glLinkProgram(p);
    glDeleteShader(vs); glDeleteShader(fs);
    GLint ok=0;
    glGetProgramiv(p,GL_LINK_STATUS,&ok);
    if (!ok) {
        char msg[2048]{};
        glGetProgramInfoLog(p,sizeof(msg),nullptr,msg);
        glDeleteProgram(p);
        throw std::runtime_error(std::string("GLES link failed: ")+msg);
    }
    return p;
}

GLuint imageTexture(const Image& img) {
    GLuint texture;
    glGenTextures(1,&texture);
    glBindTexture(GL_TEXTURE_2D,texture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,img.w,img.h,0,GL_RGBA,GL_UNSIGNED_BYTE,img.rgba.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    return texture;
}
}

void Batch::upload(std::span<const Vertex> vertices,std::span<const uint16_t> indices,bool dynamic) {
    if (vertices.empty()) return;
    glGenVertexArrays(1,&vao); glBindVertexArray(vao);
    glGenBuffers(1,&vbo); glBindBuffer(GL_ARRAY_BUFFER,vbo);
    glBufferData(GL_ARRAY_BUFFER,vertices.size_bytes(),vertices.data(),dynamic?GL_DYNAMIC_DRAW:GL_STATIC_DRAW);
    auto attribute=[](GLuint id,int size,size_t offset) {
        glEnableVertexAttribArray(id);
        glVertexAttribPointer(id,size,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<const void*>(offset));
    };
    attribute(0,3,offsetof(Vertex,p)); attribute(1,3,offsetof(Vertex,n));
    attribute(2,2,offsetof(Vertex,uv)); attribute(3,1,offsetof(Vertex,layer));
    if (indices.empty()) count=GLsizei(vertices.size());
    else {
        glGenBuffers(1,&ebo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,indices.size_bytes(),indices.data(),GL_STATIC_DRAW);
        count=GLsizei(indices.size());
        indexType=GL_UNSIGNED_SHORT;
    }
    glBindVertexArray(0);
}
void Batch::draw() const {
    if (!count) return;
    glBindVertexArray(vao);
    if (ebo) glDrawElements(GL_TRIANGLES,count,indexType,nullptr);
    else glDrawArrays(GL_TRIANGLES,0,count);
}
void Batch::clear() {
    glDeleteVertexArrays(1,&vao); glDeleteBuffers(1,&vbo); glDeleteBuffers(1,&ebo);
}

Renderer::Renderer(const Scene& s) : scene_(s), shader_(program()) {
    auto& map=s.map;
    auto center=s.positions.front();
    focus_={center.x,center.y,map.floor(center.x,center.y)};
    glUseProgram(shader_);
    cameraLoc_=glGetUniformLocation(shader_,"camera");
    scaleLoc_=glGetUniformLocation(shader_,"scale"); offsetLoc_=glGetUniformLocation(shader_,"shift");
    modeLoc_=glGetUniformLocation(shader_,"mode"); angleLoc_=glGetUniformLocation(shader_,"turn");
    tintLoc_=glGetUniformLocation(shader_,"selected");
    glUniform1i(glGetUniformLocation(shader_,"terrain"),0);
    glUniform1i(glGetUniformLocation(shader_,"body"),1);
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1,&tileArray_); glBindTexture(GL_TEXTURE_2D_ARRAY,tileArray_);
    auto& first=s.tiles.front();
    GLint limit=0;
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS,&limit);
    require(s.tiles.size()<=size_t(limit),"Map exceeds available texture layers");
    glTexStorage3D(GL_TEXTURE_2D_ARRAY,1+int(std::log2(first.w)),GL_RGBA8,first.w,first.h,GLsizei(s.tiles.size()));
    for (size_t i=0;i<s.tiles.size();++i)
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,GLint(i),first.w,first.h,1,GL_RGBA,GL_UNSIGNED_BYTE,s.tiles[i].rgba.data());
    glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);

    // Patches keep offscreen triangles out of the GPU queue on large maps.
    constexpr int patchSize=16;
    constexpr int order[]={0,1,2, 1,3,2};
    for (int py=0;py<map.height-1;py+=patchSize) for (int px=0;px<map.width-1;px+=patchSize) {
        Patch patch{};
        patch.center={(px+patchSize*.5f)*Map::tileSize,(py+patchSize*.5f)*Map::tileSize};
        patch.radius=patchSize*Map::tileSize;
        std::vector<Vertex> land,water;
        for (int y=py;y<std::min(py+patchSize,map.height-1);++y) {
            for (int x=px;x<std::min(px+patchSize,map.width-1);++x) {
                const Tile& cell=map.at(x,y);
                auto plane=map.water.find(cell.water);
                std::array<Vertex,4> corners;
                for (int j=0;j<4;++j) {
                    int i=x+(j&1), k=y+(j>>1);
                    float dx=map.at(std::min(map.width-1,i+1),k).z-map.at(std::max(0,i-1),k).z;
                    float dy=map.at(i,std::min(map.height-1,k+1)).z-map.at(i,std::max(0,k-1)).z;
                    corners[j]={{i*Map::tileSize,k*Map::tileSize,map.at(i,k).z},normalized({-dx,-dy,2*Map::tileSize}),
                                {float(j&1),float(j>>1)},float(cell.texture)};
                }
                for (int j : order) {
                    land.push_back(corners[j]);
                    if (plane!=map.water.end()) {
                        Vertex v=corners[j]; v.p.z=plane->second; water.push_back(v);
                    }
                }
            }
        }
        patch.land.upload(land); patch.water.upload(water);
        patches_.push_back(patch);
    }
    glActiveTexture(GL_TEXTURE1);
    bodies_.resize(s.models.size());
    for (size_t i=0;i<s.models.size();++i) {
        const auto& m=s.models[i];
        bodies_[i].upload(m.vertices,m.indices,bool(m.rig));
        textures_.push_back(imageTexture(m.texture));
        Vec2 p=s.positions[i]; places_.push_back({p.x,p.y,map.floor(p.x,p.y)});
        angles_.push_back(0.f);
    }
    std::vector<Vertex> ring;
    for (int i=0;i<48;++i) for (int j : order) {
        float angle=twoPi*(i+(j&1))/48, radius=(j>>1) ? 1.05f : .91f;
        ring.push_back({{radius*std::cos(angle),radius*std::sin(angle),.06f},{0,0,1},{}});
    }
    ring_.upload(ring);
    require(glGetError()==GL_NO_ERROR,"GLES scene upload failed");
}

Renderer::~Renderer() {
    for (auto& p : patches_) { p.land.clear(); p.water.clear(); }
    for (auto& b : bodies_) b.clear();
    ring_.clear();
    glDeleteTextures(GLsizei(textures_.size()),textures_.data()); glDeleteTextures(1,&tileArray_);
    glDeleteProgram(shader_);
}
void Renderer::resize(int w,int h) {
    width_=std::max(w,1); height_=std::max(h,1); aspect_=float(width_)/height_;
    glViewport(0,0,width_,height_);
}
Vec2 Renderer::screen(Vec3 p) const {
    auto v=p-focus_;
    return {.5f+.5f*(v.x-v.y)*axis/(halfHeight_*aspect_),
            .5f-.5f*(v.z*cosPitch-(v.x+v.y)*axis*sinPitch)/halfHeight_};
}
void Renderer::panZoom(Vec2 oldCenter,Vec2 newCenter,float factor) {
    auto onPlane=[&](Vec2 screenPos,float extent) -> Vec2 {
        float right=(screenPos.x-.5f)*2*extent*aspect_;
        float along=(screenPos.y-.5f)*2*extent/sinPitch;
        return {(along+right)*axis,(along-right)*axis};
    };
    auto a=onPlane(oldCenter,halfHeight_);
    halfHeight_=std::clamp(halfHeight_/std::max(.01f,factor),3.5f,100.f);
    auto b=onPlane(newCenter,halfHeight_);
    const auto& m=scene_.map;
    focus_.x=std::clamp(focus_.x+a.x-b.x,0.f,(m.width-1)*Map::tileSize);
    focus_.y=std::clamp(focus_.y+a.y-b.y,0.f,(m.height-1)*Map::tileSize);
    focus_.z=m.floor(focus_.x,focus_.y);
}
int Renderer::select(Vec2 tap) {
    float best=1.f;
    selection_=-1;
    for (size_t i=0;i<places_.size();++i) {
        Vec3 p=places_[i];
        p.z+=scene_.models[i].height*.48f;
        auto projected=screen(p);
        float dx=(tap.x-projected.x)*width_, dy=(tap.y-projected.y)*height_;
        float radius=std::max(height_*.035f,height_*scene_.models[i].height/(3.f*halfHeight_));
        float distance=(dx*dx+dy*dy)/(radius*radius);
        if (distance<best) { best=distance; selection_=int(i); }
    }
    return selection_;
}
void Renderer::pose(Vec3 offset,float angle,int mode) const {
    glUniform3f(offsetLoc_,offset.x,offset.y,offset.z);
    glUniform2f(angleLoc_,std::cos(angle),std::sin(angle)); glUniform1i(modeLoc_,mode);
}
void Renderer::frame(float time) {
    glClearColor(.41f,.51f,.56f,1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST); glDisable(GL_BLEND); glUseProgram(shader_);
    glUniform3f(cameraLoc_,focus_.x,focus_.y,focus_.z);
    glUniform2f(scaleLoc_,1/(halfHeight_*aspect_),1/halfHeight_);
    glUniform1f(tintLoc_,0);
    pose({},0,0);
    auto visible=[&](const Patch& p) {
        float dx=p.center.x-focus_.x, dy=p.center.y-focus_.y;
        return std::abs((dx-dy)*axis)<halfHeight_*aspect_+p.radius &&
               std::abs((dx+dy)*axis)<halfHeight_/sinPitch+p.radius+64;
    };
    for (const auto& p : patches_) if (visible(p)) p.land.draw();
    glActiveTexture(GL_TEXTURE1);
    for (size_t i=0;i<bodies_.size();++i) {
        const auto& m=scene_.models[i];
        // One walking exemplar follows a short loop so both named clips are visible.
        bool walking=i==2 && bool(m.rig);
        if (walking) {
            float a=time*.65f;
            auto home=scene_.positions[i];
            places_[i].x=home.x+1.3f*std::sin(a);
            places_[i].y=home.y+1.3f*(1.f-std::cos(a));
            places_[i].z=scene_.map.floor(places_[i].x,places_[i].y);
            angles_[i]=a+1.5707963f;
        }
        if (m.rig) {
            m.sample(time,walking,scratch_);
            glBindBuffer(GL_ARRAY_BUFFER,bodies_[i].vbo);
            glBufferSubData(GL_ARRAY_BUFFER,0,GLsizeiptr(scratch_.size()*sizeof(Vertex)),scratch_.data());
        }
        pose(places_[i],angles_[i],1);
        glUniform1f(tintLoc_,int(i)==selection_?1.f:0.f);
        glBindTexture(GL_TEXTURE_2D,textures_[i]); bodies_[i].draw();
    }
    if (selection_>=0) { pose(places_[selection_],0,3); ring_.draw(); }
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
    pose({},0,2);
    for (const auto& p : patches_) if (visible(p)) p.water.draw();
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
}
}
