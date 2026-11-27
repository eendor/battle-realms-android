#include "renderer.hpp"
#include <cstddef>
#include <limits>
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
layout(location=4) in uvec4 joints;
layout(location=5) in vec4 weights;
uniform vec3 camera, shift;
uniform vec2 scale, turn;
uniform highp int mode;
uniform vec4 boneRot[64];
uniform vec3 boneShift[64];
out vec3 normal;
out vec3 texCoord;
out float distanceFromCenter;
vec2 rotate2(vec2 v) { return vec2(turn.x*v.x-turn.y*v.y,turn.y*v.x+turn.x*v.y); }
vec3 rotateBone(vec4 q,vec3 v) {
    vec3 t=2.0*cross(q.yzw,v);
    return v+q.x*t+cross(q.yzw,t);
}
void main() {
    vec3 p0=p, n0=n;
    if (mode==4 && dot(weights,vec4(1.0))>0.0) {
        p0=vec3(0.0); n0=vec3(0.0);
        for (int j=0;j<4;++j) {
            int bone=int(joints[j]);
            p0+=weights[j]*(rotateBone(boneRot[bone],p)+boneShift[bone]);
            n0+=weights[j]*rotateBone(boneRot[bone],n);
        }
    }
    vec3 world=vec3(rotate2(p0.xy),p0.z)+shift;
    vec3 v=world-camera;
    float along=dot(v.xy,vec2(0.70710678));
    gl_Position=vec4(dot(v.xy,vec2(0.70710678,-0.70710678))*scale.x,
                     (v.z*0.76837491-along*0.64)*scale.y,
                     -(along*0.76837491+v.z*0.64)/4096.0,1.0);
    normal=vec3(rotate2(n0.xy),n0.z);
    texCoord=vec3(uv,layer);
    distanceFromCenter=length(v.xy);
})";
const char* frag=R"(#version 300 es
precision highp float;
precision highp sampler2DArray;
uniform sampler2DArray terrain;
uniform sampler2D body;
uniform highp int mode;
uniform float selected;
in vec3 normal;
in vec3 texCoord;
in float distanceFromCenter;
out vec4 color;
void main() {
    if(mode==2) { color=vec4(0.16,0.48,0.61,0.55); return; }
    if(mode==3) { color=vec4(1.0,0.86,0.32,1.0); return; }
    vec4 base=mode==0 ? texture(terrain,texCoord) : texture(body,texCoord.xy);
    if (mode!=0 && base.a<0.3) discard;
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

void uploadTerrainLayers(const std::vector<Image>& tiles) {
    int side=tiles.front().w;
    const int layers=int(tiles.size());
    const int levels=1+int(std::log2(side));
    glTexStorage3D(GL_TEXTURE_2D_ARRAY,levels,GL_RGBA8,side,side,layers);
    Bytes pixels, reduced;
    pixels.reserve(size_t(layers)*side*side*4);
    for (const auto& tile : tiles) {
        require(tile.w==side && tile.h==side,"Terrain layers must have a common square size");
        pixels.insert(pixels.end(),tile.rgba.begin(),tile.rgba.end());
    }
    // Some Android GLES encoders reject glGenerateMipmap for a texture array.
    // Filter each slice independently and submit one contiguous upload per level.
    for (int level=0; level<levels; ++level) {
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY,level,0,0,0,side,side,layers,
                        GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        if (side==1) break;
        int half=side/2;
        reduced.resize(size_t(layers)*half*half*4);
        for (int layer=0; layer<layers; ++layer) {
            for (int y=0; y<half; ++y) for (int x=0; x<half; ++x) {
                auto src=pixels.data()+((size_t(layer)*side+2*y)*side+2*x)*4;
                auto dst=reduced.data()+((size_t(layer)*half+y)*half+x)*4;
                for (int c=0; c<4; ++c)
                    dst[c]=uint8_t((src[c]+src[4+c]+src[side*4+c]+src[side*4+4+c]+2)/4);
            }
        }
        pixels.swap(reduced);
        side=half;
    }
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
void Batch::uploadSkin(const Model& model) {
    const auto& rig=model.rig.value();
    if (rig.parents.size()>64 ||
        std::any_of(rig.spans.begin(),rig.spans.end(),[](Span s){ return s.count>4; })) return;
    struct Attributes { std::array<uint16_t,4> joints{}; std::array<float,4> weights{}; };
    std::vector<Attributes> attributes(model.vertices.size());
    for (size_t i=0;i<attributes.size();++i) {
        auto span=rig.spans.at(model.positionIndex[i]);
        for (size_t j=0;j<span.count;++j) {
            auto w=rig.weights[span.first+j];
            attributes[i].joints[j]=uint16_t(w.bone);
            attributes[i].weights[j]=w.weight;
        }
    }
    glBindVertexArray(vao);
    glGenBuffers(1,&skin); glBindBuffer(GL_ARRAY_BUFFER,skin);
    glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(attributes.size()*sizeof(Attributes)),attributes.data(),GL_STATIC_DRAW);
    glEnableVertexAttribArray(4);
    glVertexAttribIPointer(4,4,GL_UNSIGNED_SHORT,sizeof(Attributes),nullptr);
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5,4,GL_FLOAT,GL_FALSE,sizeof(Attributes),reinterpret_cast<const void*>(offsetof(Attributes,weights)));
    glBindVertexArray(0);
}
void Batch::clear() {
    glDeleteVertexArrays(1,&vao); glDeleteBuffers(1,&vbo); glDeleteBuffers(1,&ebo);
    glDeleteBuffers(1,&skin);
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
    rotationsLoc_=glGetUniformLocation(shader_,"boneRot[0]");
    shiftsLoc_=glGetUniformLocation(shader_,"boneShift[0]");
    glUniform1i(glGetUniformLocation(shader_,"terrain"),0);
    glUniform1i(glGetUniformLocation(shader_,"body"),1);
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1,&tileArray_); glBindTexture(GL_TEXTURE_2D_ARRAY,tileArray_);
    GLint limit=0;
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS,&limit);
    require(s.tiles.size()<=size_t(limit),"Map exceeds available texture layers");
    uploadTerrainLayers(s.tiles);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);

    // Patches keep offscreen triangles out of the GPU queue on large maps.
    constexpr int patchSize=16;
    constexpr int order[]={0,1,2, 1,3,2};
    for (int py=0;py<map.height-1;py+=patchSize) for (int px=0;px<map.width-1;px+=patchSize) {
        Patch patch{};
        constexpr float inf=std::numeric_limits<float>::infinity();
        patch.minimum={inf,inf}; patch.maximum={-inf,-inf};
        auto include=[&](Vec3 p) {
            Vec2 projected{(p.x-p.y)*axis,p.z*cosPitch-(p.x+p.y)*axis*sinPitch};
            patch.minimum={std::min(patch.minimum.x,projected.x),std::min(patch.minimum.y,projected.y)};
            patch.maximum={std::max(patch.maximum.x,projected.x),std::max(patch.maximum.y,projected.y)};
        };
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
                    auto uv=map.terrainUV(x,y,j);
                    corners[j]={{i*Map::tileSize,k*Map::tileSize,map.at(i,k).z},normalized({-dx,-dy,2*Map::tileSize}),
                                {uv.x,uv.y},uv.z};
                    auto p=corners[j].p;
                    include(p);
                    if (plane!=map.water.end()) { p.z=plane->second; include(p); }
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
        if (m.rig) bodies_[i].uploadSkin(m);
        textures_.push_back(imageTexture(m.texture));
        Vec2 p=s.positions[i]; places_.push_back({p.x,p.y,map.floor(p.x,p.y)});
        angles_.push_back(0.f);
    }
    for (int i=0;i<48;++i) for (int j : order) {
        float angle=twoPi*(i+(j&1))/48, radius=(j>>1) ? 1.05f : .91f;
        ringVertices_.push_back({{radius*std::cos(angle),radius*std::sin(angle),0},{0,0,1},{}});
    }
    ring_.upload(ringVertices_,{},true);
    if (auto error=glGetError(); error!=GL_NO_ERROR)
        throw std::runtime_error("GLES scene upload failed with error "+std::to_string(error));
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
    Vec2 center{(focus_.x-focus_.y)*axis,focus_.z*cosPitch-(focus_.x+focus_.y)*axis*sinPitch};
    auto visible=[&](const Patch& p) {
        return p.maximum.x>=center.x-halfHeight_*aspect_ && p.minimum.x<=center.x+halfHeight_*aspect_ &&
               p.maximum.y>=center.y-halfHeight_ && p.minimum.y<=center.y+halfHeight_;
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
        if (bodies_[i].skin) {
            static_assert(sizeof(Quat)==4*sizeof(float) && sizeof(Vec3)==3*sizeof(float));
            m.pose(time,walking,palette_);
            auto count=GLsizei(palette_.rotations.size());
            glUniform4fv(rotationsLoc_,count,&palette_.rotations.front().w);
            glUniform3fv(shiftsLoc_,count,&palette_.shifts.front().x);
        } else if (m.rig) {
            m.sample(time,walking,scratch_);
            glBindBuffer(GL_ARRAY_BUFFER,bodies_[i].vbo);
            glBufferSubData(GL_ARRAY_BUFFER,0,GLsizeiptr(scratch_.size()*sizeof(Vertex)),scratch_.data());
        }
        pose(places_[i],angles_[i],bodies_[i].skin ? 4 : 1);
        glUniform1f(tintLoc_,int(i)==selection_?1.f:0.f);
        glBindTexture(GL_TEXTURE_2D,textures_[i]); bodies_[i].draw();
    }
    if (selection_>=0) {
        auto base=places_[selection_];
        if (!ringPosition_ || base.x!=ringPosition_->x || base.y!=ringPosition_->y) {
            for (auto& v : ringVertices_)
                v.p.z=scene_.map.floor(base.x+v.p.x,base.y+v.p.y)-base.z+.035f;
            glBindBuffer(GL_ARRAY_BUFFER,ring_.vbo);
            glBufferSubData(GL_ARRAY_BUFFER,0,GLsizeiptr(ringVertices_.size()*sizeof(Vertex)),ringVertices_.data());
            ringPosition_=base;
        }
        pose(base,0,3); ring_.draw();
    }
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
    pose({},0,2);
    for (const auto& p : patches_) if (visible(p)) p.water.draw();
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
}
}
