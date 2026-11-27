#include "renderer.hpp"
#include <cstddef>
#include <limits>
#include <numbers>

namespace br {
namespace {
constexpr float twoPi=2*std::numbers::pi_v<float>;
const char* vert=R"(#version 300 es
layout(location=0) in vec3 p;
layout(location=1) in vec3 n;
layout(location=2) in vec2 uv;
layout(location=3) in float layer;
layout(location=4) in uvec4 joints;
layout(location=5) in vec4 weights;
uniform vec3 camera, shift;
uniform vec2 scale, turn, fogScale;
uniform vec4 basis;
uniform float size;
uniform highp int mode;
uniform vec4 boneRot[64];
uniform vec3 boneShift[64];
out vec3 normal;
out vec3 texCoord;
out float distanceFromCenter;
out vec2 fogCoord;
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
    vec3 world=vec3(rotate2(p0.xy*size),p0.z*size)+shift;
    vec3 v=world-camera;
    float along=dot(v.xy,basis.zw);
    gl_Position=vec4(dot(v.xy,basis.xy)*scale.x,
                     (v.z*0.76837491-along*0.64)*scale.y,
                     -(along*0.76837491+v.z*0.64)/4096.0,1.0);
    normal=vec3(rotate2(n0.xy),n0.z);
    texCoord=vec3(uv,layer);
    distanceFromCenter=length(v.xy);
    fogCoord=world.xy*fogScale;
})";
const char* frag=R"(#version 300 es
precision highp float;
precision highp sampler2DArray;
uniform sampler2DArray terrain;
uniform sampler2D body;
uniform sampler2D fogMap;
uniform highp int mode;
uniform vec4 tint;
uniform float fogOn;
in vec3 normal;
in vec3 texCoord;
in float distanceFromCenter;
in vec2 fogCoord;
out vec4 color;
void main() {
    float f=texture(fogMap,fogCoord).r;
    float shade=mix(1.0,mix(0.12,1.0,f),fogOn);
    if(mode==2) { color=vec4(vec3(0.16,0.48,0.61)*shade,0.55); return; }
    if(mode==3) { color=vec4(tint.rgb*shade,tint.a); return; }
    vec4 base=mode==0 ? texture(terrain,texCoord) : texture(body,texCoord.xy);
    if (mode!=0 && base.a<0.3) discard;
    float light=0.52+0.48*max(0.0,dot(normalize(normal),vec3(-0.36,-0.48,0.80)));
    vec3 lit=mix(base.rgb*light,tint.rgb,tint.a);
    lit=mix(lit,vec3(0.41,0.51,0.56),smoothstep(48.0,260.0,distanceFromCenter)*0.5);
    color=vec4(lit*shade,1.0);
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
    for (int level=0; level<levels; ++level) {
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY,level,0,0,0,side,side,layers,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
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

Vec2 Camera::toScreen(Vec3 p) const {
    Vec3 v=p-focus;
    Vec2 R=right(), F=forward();
    float r=v.x*R.x+v.y*R.y, a=v.x*F.x+v.y*F.y;
    return {.5f+.5f*r/(half*aspect),.5f-.5f*(v.z*cosPitch-a*sinPitch)/half};
}
Vec3 Camera::toGround(Vec2 s,const Map& map) const {
    float r=(s.x-.5f)*2*half*aspect, u=(.5f-s.y)*2*half;
    float vz=0;
    Vec3 p=focus;
    Vec2 R=right(), F=forward();
    for (int i=0;i<5;++i) {
        float a=(vz*cosPitch-u)/sinPitch;
        p={focus.x+r*R.x+a*F.x,focus.y+r*R.y+a*F.y,0};
        p.z=map.floor(p.x,p.y);
        vz=p.z-focus.z;
    }
    return p;
}
void Camera::pan(Vec2 from,Vec2 to,const Map& map) {
    Vec2 R=right(), F=forward();
    auto flat=[&](Vec2 s) {
        float r=(s.x-.5f)*2*half*aspect, a=-(.5f-s.y)*2*half/sinPitch;
        return Vec2{r*R.x+a*F.x,r*R.y+a*F.y};
    };
    Vec2 a=flat(from), b=flat(to);
    focus.x+=a.x-b.x; focus.y+=a.y-b.y;
    clamp(map);
}
void Camera::zoom(float factor) { half=std::clamp(half/std::max(.01f,factor),5.f,70.f); }
void Camera::clamp(const Map& m) {
    focus.x=std::clamp(focus.x,0.f,(m.width-1)*Map::tileSize);
    focus.y=std::clamp(focus.y,0.f,(m.height-1)*Map::tileSize);
    focus.z=m.floor(focus.x,focus.y);
}

Renderer::Renderer(const Map& map,const std::vector<Image>& tiles,const std::map<std::string,Model>& models)
    : map_(map), shader_(program()) {
    glUseProgram(shader_);
    cameraLoc_=glGetUniformLocation(shader_,"camera");
    scaleLoc_=glGetUniformLocation(shader_,"scale"); offsetLoc_=glGetUniformLocation(shader_,"shift");
    modeLoc_=glGetUniformLocation(shader_,"mode"); angleLoc_=glGetUniformLocation(shader_,"turn");
    tintLoc_=glGetUniformLocation(shader_,"tint"); basisLoc_=glGetUniformLocation(shader_,"basis");
    sizeLoc_=glGetUniformLocation(shader_,"size");
    fogScaleLoc_=glGetUniformLocation(shader_,"fogScale"); fogOnLoc_=glGetUniformLocation(shader_,"fogOn");
    rotationsLoc_=glGetUniformLocation(shader_,"boneRot[0]");
    shiftsLoc_=glGetUniformLocation(shader_,"boneShift[0]");
    glUniform1i(glGetUniformLocation(shader_,"terrain"),0);
    glUniform1i(glGetUniformLocation(shader_,"body"),1);
    glUniform1i(glGetUniformLocation(shader_,"fogMap"),2);
    glUniform1f(sizeLoc_,1);
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1,&tileArray_); glBindTexture(GL_TEXTURE_2D_ARRAY,tileArray_);
    GLint limit=0;
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS,&limit);
    require(tiles.size()<=size_t(limit),"Map exceeds available texture layers");
    uploadTerrainLayers(tiles);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glActiveTexture(GL_TEXTURE2);
    glGenTextures(1,&fog_); glBindTexture(GL_TEXTURE_2D,fog_);
    uint8_t lit=255;
    glPixelStorei(GL_UNPACK_ALIGNMENT,1);
    glTexImage2D(GL_TEXTURE_2D,0,GL_R8,1,1,0,GL_RED,GL_UNSIGNED_BYTE,&lit);
    glPixelStorei(GL_UNPACK_ALIGNMENT,4);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glUniform2f(fogScaleLoc_,0,0);

    // Patches keep offscreen triangles out of the GPU queue on large maps.
    constexpr int patchSize=16;
    constexpr int order[]={0,1,2, 1,3,2};
    for (int py=0;py<map.height-1;py+=patchSize) for (int px=0;px<map.width-1;px+=patchSize) {
        Patch patch{};
        constexpr float inf=std::numeric_limits<float>::infinity();
        patch.minimum={inf,inf}; patch.maximum={-inf,-inf};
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
                    patch.minimum={std::min(patch.minimum.x,corners[j].p.x),std::min(patch.minimum.y,corners[j].p.y)};
                    patch.maximum={std::max(patch.maximum.x,corners[j].p.x),std::max(patch.maximum.y,corners[j].p.y)};
                }
                for (int j : order) {
                    land.push_back(corners[j]);
                    if (plane!=map.water.end()) { Vertex v=corners[j]; v.p.z=plane->second; water.push_back(v); }
                }
            }
        }
        patch.land.upload(land); patch.water.upload(water);
        patches_.push_back(patch);
    }
    glActiveTexture(GL_TEXTURE1);
    for (const auto& [key,m] : models) {
        if (m.vertices.empty()) continue;
        Body b;
        b.batch.upload(m.vertices,m.indices,false);
        if (m.rig && m.rig->parents.size()<=maxBones) { b.batch.uploadSkin(m); b.skinned=b.batch.skin!=0; }
        b.texture=imageTexture(m.texture);
        bodies_.emplace(&m,b);
    }
    std::vector<Vertex> ring, solid;
    for (int i=0;i<40;++i) {
        for (int j : order) {
            float angle=twoPi*float(i+(j&1))/40, radius=(j>>1) ? 1.f : .82f;
            ring.push_back({{radius*std::cos(angle),radius*std::sin(angle),0},{0,0,1},{}});
        }
        float a0=twoPi*float(i)/40, a1=twoPi*float(i+1)/40;
        solid.push_back({{0,0,0},{0,0,1},{}});
        solid.push_back({{std::cos(a0),std::sin(a0),0},{0,0,1},{}});
        solid.push_back({{std::cos(a1),std::sin(a1),0},{0,0,1},{}});
    }
    ring_.upload(ring); solid_.upload(solid);
    if (auto error=glGetError(); error!=GL_NO_ERROR)
        throw std::runtime_error("GLES scene upload failed with error "+std::to_string(error));
}

Renderer::~Renderer() {
    for (auto& p : patches_) { p.land.clear(); p.water.clear(); }
    for (auto& [m,b] : bodies_) { b.batch.clear(); glDeleteTextures(1,&b.texture); }
    ring_.clear(); solid_.clear();
    glDeleteTextures(1,&tileArray_); glDeleteTextures(1,&fog_);
    glDeleteProgram(shader_);
}
std::string Renderer::driver() const {
    return std::string(reinterpret_cast<const char*>(glGetString(GL_VERSION)))+" / "+
           reinterpret_cast<const char*>(glGetString(GL_RENDERER));
}
void Renderer::resize(int w,int h) {
    width_=std::max(w,1); height_=std::max(h,1);
    glViewport(0,0,width_,height_);
}
void Renderer::fog(const std::vector<uint8_t>& cells,int w,int h) {
    std::vector<uint8_t> level(cells.size());
    for (size_t i=0;i<cells.size();++i) level[i]=cells[i]==2 ? 255 : cells[i]==1 ? 120 : 0;
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D,fog_);
    glPixelStorei(GL_UNPACK_ALIGNMENT,1);
    glTexImage2D(GL_TEXTURE_2D,0,GL_R8,w,h,0,GL_RED,GL_UNSIGNED_BYTE,level.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT,4);
    glUseProgram(shader_);
    glUniform2f(fogScaleLoc_,1.f/(float(w)*Map::tileSize),1.f/(float(h)*Map::tileSize));
}
bool Renderer::visible(const Patch& p) const {
    float lo[2]={1e9f,1e9f}, hi[2]={-1e9f,-1e9f};
    for (int i=0;i<8;++i) {
        Vec3 c{i&1 ? p.maximum.x : p.minimum.x,i&2 ? p.maximum.y : p.minimum.y,i&4 ? 60.f : -20.f};
        auto s=cam_.toScreen(c);
        lo[0]=std::min(lo[0],s.x); lo[1]=std::min(lo[1],s.y); hi[0]=std::max(hi[0],s.x); hi[1]=std::max(hi[1],s.y);
    }
    return hi[0]>=0 && lo[0]<=1 && hi[1]>=0 && lo[1]<=1;
}
void Renderer::pose(Vec3 offset,float angle,int mode,float size) const {
    glUniform3f(offsetLoc_,offset.x,offset.y,offset.z);
    glUniform2f(angleLoc_,std::cos(angle),std::sin(angle)); glUniform1i(modeLoc_,mode);
    glUniform1f(sizeLoc_,size);
}
void Renderer::begin(const Camera& camera) {
    cam_=camera; cam_.aspect=float(width_)/float(height_);
    glClearColor(.05f,.07f,.07f,1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST); glDisable(GL_BLEND); glUseProgram(shader_);
    glUniform3f(cameraLoc_,cam_.focus.x,cam_.focus.y,cam_.focus.z);
    glUniform2f(scaleLoc_,1/(cam_.half*cam_.aspect),1/cam_.half);
    auto r=cam_.right(), f=cam_.forward();
    glUniform4f(basisLoc_,r.x,r.y,f.x,f.y);
    glUniform4f(tintLoc_,0,0,0,0); glUniform1f(fogOnLoc_,1);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D_ARRAY,tileArray_);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D,fog_);
    pose({},0,0);
    for (const auto& p : patches_) if (visible(p)) p.land.draw();
    glActiveTexture(GL_TEXTURE1);
}
void Renderer::model(const DrawModel& item) {
    auto it=bodies_.find(item.model);
    if (it==bodies_.end()) return;
    const auto& body=it->second;
    const Model& m=*item.model;
    if (body.skinned) {
        static_assert(sizeof(Quat)==4*sizeof(float) && sizeof(Vec3)==3*sizeof(float));
        m.pose(item.time,item.anim,palette_);
        auto count=GLsizei(palette_.rotations.size());
        glUniform4fv(rotationsLoc_,count,&palette_.rotations.front().w);
        glUniform3fv(shiftsLoc_,count,&palette_.shifts.front().x);
    }
    glUniform4f(tintLoc_,item.tint.r,item.tint.g,item.tint.b,item.tint.a);
    glUniform1f(fogOnLoc_,item.fogged ? 1.f : 0.f);
    pose(item.pos,item.angle,body.skinned ? 4 : 1);
    glBindTexture(GL_TEXTURE_2D,body.texture);
    body.batch.draw();
}
void Renderer::disc(Vec3 at,float radius,Color c,bool filled) {
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glUniform4f(tintLoc_,c.r,c.g,c.b,c.a); glUniform1f(fogOnLoc_,1);
    pose({at.x,at.y,at.z+.06f},0,3,radius);
    (filled ? solid_ : ring_).draw();
    pose({},0,0,1);
    glDisable(GL_BLEND);
}
void Renderer::water() {
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
    glUniform1f(fogOnLoc_,1); glUniform4f(tintLoc_,0,0,0,0);
    pose({},0,2);
    for (const auto& p : patches_) if (visible(p)) p.water.draw();
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
}
}
