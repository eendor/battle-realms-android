#include "renderer.hpp"
#include "visual_fx.hpp"
#include <cstddef>
#include <cstring>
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
uniform vec3 camera, shift, size3;
uniform vec2 scale, turn, fogScale;
uniform vec4 basis;
uniform vec4 orientation;
uniform highp int mode;
uniform float shadowPass;
uniform vec4 boneRot[64];
uniform vec3 boneShift[64];
out vec3 normal;
out vec3 texCoord;
out vec3 worldPos;
out float distanceFromCenter;
out float casterHeight;
out vec2 fogCoord;
const vec3 sun=vec3(-0.3600,-0.4800,0.8000);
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
    p0=rotateBone(orientation,p0*size3);
    n0=rotateBone(orientation,n0);
    vec3 world=vec3(rotate2(p0.xy),p0.z)+shift;
    casterHeight=max(0.0,world.z-shift.z);
    if (shadowPass>0.5) {
        // Planar projection along the sun onto the ground plane under the model origin.
        world.xy-=sun.xy/sun.z*casterHeight;
        world.z=shift.z+0.05;
    }
    vec3 v=world-camera;
    float along=dot(v.xy,basis.zw);
    gl_Position=vec4(dot(v.xy,basis.xy)*scale.x,
                     (v.z*0.76837491+along*0.64)*scale.y,
                     -(-along*0.76837491+v.z*0.64)/4096.0,1.0);
    normal=vec3(rotate2(n0.xy),n0.z);
    texCoord=vec3(mode==7 ? p.xy : uv,layer);
    worldPos=world;
    distanceFromCenter=length(v.xy);
    fogCoord=world.xy*fogScale;
})";
const char* frag=R"(#version 300 es
precision highp float;
precision highp sampler2DArray;
uniform sampler2DArray terrain;
uniform sampler2D body;
uniform sampler2D fogMap;
uniform sampler2D maskTex;
uniform highp int mode;
uniform vec4 tint, team, basis;
uniform float fogOn, time, shadowPass;
in vec3 normal;
in vec3 texCoord;
in vec3 worldPos;
in float distanceFromCenter;
in float casterHeight;
in vec2 fogCoord;
out vec4 color;
const vec3 sun=vec3(-0.3600,-0.4800,0.8000);
const vec3 fillDir=vec3(0.5500,0.4500,0.6800);
const vec3 sunColor=vec3(1.04,0.95,0.82);
const vec3 skyColor=vec3(0.62,0.68,0.78);
const vec3 groundColor=vec3(0.42,0.36,0.28);
void main() {
    float f=texture(fogMap,fogCoord).r;
    float shade=mix(1.0,mix(0.12,1.0,f),fogOn);
    // Vector toward camera (fixed sign on basis.zw so front faces are lit, not inverted).
    vec3 view=normalize(vec3(-basis.zw*0.76837491,0.64));
    if (shadowPass>0.5) {
        float coverage=mode!=0 && mode!=3 ? smoothstep(.23,.58,texture(body,texCoord.xy).a) : 1.0;
        if (coverage<.025) discard;
        float contact=mix(.38,.18,smoothstep(.15,5.0,casterHeight));
        color=vec4(.038,.043,.045,contact*coverage*smoothstep(.22,1.0,shade)); return;
    }
    if (mode==2) {
        // Animated water: two scrolling ripple layers, depth tint, sun glint and a soft shoreline.
        float depth=texCoord.z;
        vec2 w=worldPos.xy;
        float a1=w.x*.71+w.y*.34+time*1.2, a2=w.y*.94-w.x*.34-time*.9;
        float a3=(w.x+w.y)*1.66+time*1.8+sin(a1)*.45;
        float ripple=(sin(a1)+sin(a2))*.20+sin(a3)*.10;
        vec2 slope=cos(a1)*vec2(.09,.043)+cos(a2)*vec2(-.034,.10)+cos(a3)*.058;
        vec3 nw=normalize(vec3(-slope,1.0));
        vec3 c=mix(vec3(0.20,0.50,0.53),vec3(0.06,0.24,0.34),smoothstep(0.0,2.6,depth));
        c+=vec3(0.07,0.09,0.09)*ripple;
        float grazing=pow(1.0-clamp(dot(nw,view),0.0,1.0),3.0);
        c=mix(c,vec3(.37,.52,.60),grazing*.56);
        float spec=pow(max(0.0,dot(nw,normalize(sun+view))),44.0);
        c+=sunColor*spec*.30;
        float foam=(1.0-smoothstep(.04,.46,depth))*smoothstep(.28,.92,sin(a3*.65+time*.7));
        c=mix(c,vec3(.73,.84,.81),foam*.24);
        float alpha=mix(.58,.89,smoothstep(.08,2.0,depth))*smoothstep(-.05,.56,depth);
        color=vec4(c*shade,alpha); return;
    }
    if (mode==7) {
        float rim=length(texCoord.xy);
        float wave=sin(dot(worldPos.xy,vec2(9.2,5.8))-time*2.4);
        float crossWave=sin(dot(worldPos.xy,vec2(-6.1,12.0))+time*1.8);
        float ripples=.5+.5*sin(rim*19.0-time*2.2+wave*.55);
        vec3 water=mix(vec3(.055,.23,.31),vec3(.11,.44,.55),(.5+.5*wave)*.45+ripples*.42);
        water+=vec3(.39,.53,.55)*pow(max(0.0,crossWave),7.0)*ripples*.33;
        color=vec4(water*shade,(1.0-smoothstep(.86,1.0,rim))*.97);
        return;
    }
    if (mode==3) { color=vec4(tint.rgb*shade,tint.a); return; }
    if (mode==5) {
        vec4 decal=texture(body,texCoord.xy);
        color=vec4(decal.rgb*shade,decal.a*tint.a); return;
    }
    if (mode==6) {
        vec4 tex=texture(body,texCoord.xy);
        color=vec4(tex.rgb*tint.rgb*shade,tex.a*tint.a); return;
    }
    vec4 base=mode==0 ? texture(terrain,texCoord) : texture(body,texCoord.xy);
    if (mode!=0 && base.a<0.3) discard;
    vec3 nn=normalize(normal);
    // PC 3-point warm key + cool fill + hemisphere ambient lighting.
    vec3 ambient=mix(groundColor,skyColor,nn.z*0.5+0.5);
    float keyN=max(0.0,dot(nn,sun));
    float fillN=max(0.0,dot(nn,fillDir));
    vec3 light=ambient*.49+sunColor*keyN*.88+skyColor*fillN*.17;
    vec3 albedo=base.rgb;
    if (mode!=0 && team.a>0.5) {
        // Exact PC Battle Realms multitexture team mask (sub_679605 / sub_5B756F):
        // Black pixels in TEXTURE/MASK_TEXTURES/*.tga take Data_TeamColors RGB; white stays unchanged!
        vec3 m=texture(maskTex,texCoord.xy).rgb;
        float keep=smoothstep(0.04,0.35,(m.r+m.g+m.b)*0.3333);
        albedo*=mix(team.rgb,vec3(1.0),keep);
    }
    vec3 lit=albedo*light;
    if (mode!=0) {
        lit=mix(vec3(dot(lit,vec3(.299,.587,.114))),lit,1.12);
        float highlight=pow(max(0.0,dot(nn,normalize(sun+view))),26.0)*keyN;
        lit+=sunColor*highlight*.045;
    }
    lit=mix(lit,tint.rgb,tint.a);
    lit=mix(lit,vec3(0.55,0.60,0.62),smoothstep(85.0,300.0,distanceFromCenter)*.19);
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

// Anisotropic filtering keeps ground and roof textures sharp at the isometric pitch.
float anisotropy() {
    static float level=-1;
    if (level<0) {
        level=0;
        auto* ext=reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
        if (ext && std::strstr(ext,"GL_EXT_texture_filter_anisotropic")) {
            glGetFloatv(0x84FF,&level);   // MAX_TEXTURE_MAX_ANISOTROPY_EXT
            level=std::min(level,8.f);
        }
    }
    return level;
}
void sharpen(GLenum target) { if (anisotropy()>1) glTexParameterf(target,0x84FE,anisotropy()); }

bool validImage(const Image& img) {
    return img.w>0 && img.h>0 && img.rgba.size()>=size_t(img.w)*size_t(img.h)*4;
}

GLuint imageTexture(const Image& img) {
    static constexpr uint8_t fallback[4]={168,159,143,255};
    const bool ok=validImage(img);
    GLuint texture;
    glGenTextures(1,&texture);
    glBindTexture(GL_TEXTURE_2D,texture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,ok ? img.w : 1,ok ? img.h : 1,0,GL_RGBA,GL_UNSIGNED_BYTE,
                 ok ? img.rgba.data() : fallback);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    sharpen(GL_TEXTURE_2D);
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
void Batch::drawRange(uint32_t first,uint32_t n) const {
    if (!n || !ebo) return;
    glBindVertexArray(vao);
    glDrawElements(GL_TRIANGLES,GLsizei(n),indexType,reinterpret_cast<const void*>(uintptr_t(first)*sizeof(uint16_t)));
}
void Batch::uploadSkin(const Model& model,const std::vector<uint32_t>& bones) {
    const auto& rig=model.rig.value();
    if (bones.empty() || bones.size()>Renderer::maxBones ||
        std::any_of(rig.spans.begin(),rig.spans.end(),[](Span s){ return s.count>4; })) return;
    struct Attributes { std::array<uint16_t,4> joints{}; std::array<float,4> weights{}; };
    std::vector<Attributes> attributes(model.vertices.size());
    for (size_t i=0;i<attributes.size();++i) {
        auto span=rig.spans.at(model.positionIndex[i]);
        for (size_t j=0;j<span.count;++j) {
            auto w=rig.weights[span.first+j];
            attributes[i].joints[j]=uint16_t(std::lower_bound(bones.begin(),bones.end(),w.bone)-bones.begin());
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

Renderer::Renderer(const Map& map,const std::vector<Image>& tiles,const std::map<std::string,Model>& models)
    : map_(map), shader_(program()) {
    while (glGetError()!=GL_NO_ERROR) {}
    auto checkGl=[](const char* stage) {
        if (auto err=glGetError(); err!=GL_NO_ERROR)
            throw std::runtime_error(std::string("GLES scene upload failed at ")+stage+" with error "+std::to_string(err));
    };
    glUseProgram(shader_);
    cameraLoc_=glGetUniformLocation(shader_,"camera");
    scaleLoc_=glGetUniformLocation(shader_,"scale"); offsetLoc_=glGetUniformLocation(shader_,"shift");
    modeLoc_=glGetUniformLocation(shader_,"mode"); angleLoc_=glGetUniformLocation(shader_,"turn");
    tintLoc_=glGetUniformLocation(shader_,"tint"); basisLoc_=glGetUniformLocation(shader_,"basis");
    sizeLoc_=glGetUniformLocation(shader_,"size3");
    orientationLoc_=glGetUniformLocation(shader_,"orientation");
    teamLoc_=glGetUniformLocation(shader_,"team"); timeLoc_=glGetUniformLocation(shader_,"time");
    shadowLoc_=glGetUniformLocation(shader_,"shadowPass");
    fogScaleLoc_=glGetUniformLocation(shader_,"fogScale"); fogOnLoc_=glGetUniformLocation(shader_,"fogOn");
    rotationsLoc_=glGetUniformLocation(shader_,"boneRot[0]");
    shiftsLoc_=glGetUniformLocation(shader_,"boneShift[0]");
    glUniform1i(glGetUniformLocation(shader_,"terrain"),0);
    glUniform1i(glGetUniformLocation(shader_,"body"),1);
    glUniform1i(glGetUniformLocation(shader_,"fogMap"),2);
    glUniform1i(glGetUniformLocation(shader_,"maskTex"),3);
    glUniform3f(sizeLoc_,1,1,1); glUniform1f(shadowLoc_,0); glUniform4f(teamLoc_,0,0,0,0);
    // 1x1 white fallback mask so untinted props/attachments leave diffuse RGB untouched.
    Image white{1,1,{255,255,255,255}};
    glActiveTexture(GL_TEXTURE3);
    whiteTex_=imageTexture(white);
    // A stencil buffer lets each pixel take one shadow, so overlapping casters do not stack.
    GLint bits=0;
    glGetIntegerv(GL_STENCIL_BITS,&bits);
    if (glGetError()!=GL_NO_ERROR || bits==0) {
        bits=0;
        glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER,GL_STENCIL,GL_FRAMEBUFFER_ATTACHMENT_STENCIL_SIZE,&bits);
        glGetError();
    }
    stencil_=bits>0;
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1,&tileArray_); glBindTexture(GL_TEXTURE_2D_ARRAY,tileArray_);
    GLint limit=0;
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS,&limit);
    require(tiles.size()<=size_t(limit),"Map exceeds available texture layers");
    uploadTerrainLayers(tiles);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    sharpen(GL_TEXTURE_2D_ARRAY);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    checkGl("terrain");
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
                    if (plane!=map.water.end()) { Vertex v=corners[j]; v.layer=plane->second-v.p.z; v.p.z=plane->second; water.push_back(v); }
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
        if (m.rig) {
            for (auto weight : m.rig->weights) b.bones.push_back(weight.bone);
            std::sort(b.bones.begin(),b.bones.end());
            b.bones.erase(std::unique(b.bones.begin(),b.bones.end()),b.bones.end());
            b.cpuSkin=b.bones.size()>maxBones || std::any_of(m.rig->spans.begin(),m.rig->spans.end(),[](Span s){ return s.count>4; });
        }
        b.batch.upload(m.vertices,m.indices,b.cpuSkin);
        if (m.rig && !b.cpuSkin) { b.batch.uploadSkin(m,b.bones); b.skinned=b.batch.skin!=0; }
        b.texture=imageTexture(m.texture);
        if (validImage(m.damagedTexture)) b.dmgTexture=imageTexture(m.damagedTexture);
        if (validImage(m.mask)) b.mask=imageTexture(m.mask);
        if (validImage(m.damagedMask)) b.dmgMask=imageTexture(m.damagedMask);
        for (const auto& part : m.parts) {
            GLuint dt=validImage(part.damagedTexture) ? imageTexture(part.damagedTexture) : 0;
            Model::Part draw{part.first,part.count,{},part.need,part.forbid};
            draw.animations=part.animations; draw.reveal=part.reveal;
            b.parts.push_back({std::move(draw),imageTexture(part.texture),dt});
        }
        bodies_.emplace(&m,std::move(b));
    }
    checkGl("models");
    GroundRingMesh ring{};
    std::vector<Vertex> solid;
    for (int i=0;i<40;++i) {
        float a0=twoPi*float(i)/40, a1=twoPi*float(i+1)/40;
        solid.push_back({{0,0,0},{0,0,1},{}});
        solid.push_back({{std::cos(a0),std::sin(a0),0},{0,0,1},{}});
        solid.push_back({{std::cos(a1),std::sin(a1),0},{0,0,1},{}});
    }
    ring_.upload(ring,{},true); solid_.upload(solid);
    // Irregular angular silhouette for procedural wood/stone chips and sparks.
    const std::array<Vertex,6> shard{{
        {{-1,0,0},{0,0,1},{}}, {{.15f,-.65f,0},{0,0,1},{}}, {{1,.12f,0},{0,0,1},{}},
        {{-1,0,0},{0,0,1},{}}, {{1,.12f,0},{0,0,1},{}}, {{-.2f,.8f,0},{0,0,1},{}}
    }};
    shard_.upload(shard);
    std::array<Vertex,6> spriteVerts{};
    spriteMesh_.upload(spriteVerts,{},true);
    checkGl("markers");
}

Renderer::~Renderer() {
    if (lost_) return;
    for (auto& p : patches_) { p.land.clear(); p.water.clear(); }
    for (auto& [m,b] : bodies_) {
        b.batch.clear(); glDeleteTextures(1,&b.texture);
        if (b.dmgTexture) glDeleteTextures(1,&b.dmgTexture);
        if (b.mask) glDeleteTextures(1,&b.mask);
        if (b.dmgMask) glDeleteTextures(1,&b.dmgMask);
        for (auto& pt : b.parts) { glDeleteTextures(1,&pt.tex); if (pt.dmgTex) glDeleteTextures(1,&pt.dmgTex); }
    }
    ring_.clear(); solid_.clear(); shard_.clear(); decalMesh_.clear(); spriteMesh_.clear();
    for (auto& [image,tex]:spriteTextures_) glDeleteTextures(1,&tex);
    if (bloodDecal_) glDeleteTextures(1,&bloodDecal_);
    glDeleteTextures(1,&tileArray_); glDeleteTextures(1,&fog_); glDeleteTextures(1,&whiteTex_);
    glDeleteProgram(shader_);
}
size_t Renderer::residentModels() const {
    return std::count_if(bodies_.begin(),bodies_.end(),[](const auto& entry){
        const auto& b=entry.second;
        return glIsVertexArray(b.batch.vao) && glIsBuffer(b.batch.vbo) && glIsTexture(b.texture) &&
            (!b.batch.ebo || glIsBuffer(b.batch.ebo)) && (!b.batch.skin || glIsBuffer(b.batch.skin));
    });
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
void Renderer::pose(Vec3 offset,float angle,int mode,Vec3 size,Quat orientation) const {
    glUniform3f(offsetLoc_,offset.x,offset.y,offset.z);
    glUniform2f(angleLoc_,std::cos(angle),std::sin(angle)); glUniform1i(modeLoc_,mode);
    glUniform3f(sizeLoc_,size.x,size.y,size.z);
    glUniform4f(orientationLoc_,orientation.w,orientation.x,orientation.y,orientation.z);
}
void Renderer::begin(const Camera& camera,float seconds) {
    cam_=camera; cam_.aspect=float(width_)/float(height_); seconds_=seconds;
    queue_.clear(); discs_.clear(); decals_.clear(); spriteDraws_.clear(); wellWater_.clear();
    glClearColor(.05f,.07f,.07f,1); glClearStencil(0);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT|(stencil_ ? GL_STENCIL_BUFFER_BIT : 0));
    glEnable(GL_DEPTH_TEST); glDisable(GL_BLEND); glUseProgram(shader_);
    glUniform3f(cameraLoc_,cam_.focus.x,cam_.focus.y,cam_.focus.z);
    glUniform2f(scaleLoc_,1/(cam_.half*cam_.aspect),1/cam_.half);
    auto r=cam_.right(), f=cam_.forward();
    glUniform4f(basisLoc_,r.x,r.y,f.x,f.y);
    glUniform4f(tintLoc_,0,0,0,0); glUniform4f(teamLoc_,0,0,0,0); glUniform1f(fogOnLoc_,1);
    glUniform1f(timeLoc_,std::fmod(seconds_,628.3f)); glUniform1f(shadowLoc_,0);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D_ARRAY,tileArray_);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D,fog_);
    pose({},0,0);
    for (const auto& p : patches_) if (visible(p)) p.land.draw();
    glActiveTexture(GL_TEXTURE1);
}
void Renderer::model(const DrawModel& item) {
    if (bodies_.contains(item.model)) queue_.push_back(item);
}
void Renderer::structure(DrawModel item,float progress,float integrity,float collapse) {
    progress=std::clamp(progress,0.f,1.f);
    collapse=std::clamp(collapse,0.f,1.f);
    item.damaged=integrity<=.5f && progress>=1.f;
    if (item.anim==Anim::BldgDestroy || item.anim==Anim::BldgRuins) {
        bool hasDestruction=item.model->hasClip(Anim::BldgDestroy);
        if (item.anim==Anim::BldgRuins && !item.model->hasClip(Anim::BldgRuins) && hasDestruction) {
            item.anim=Anim::BldgDestroy; collapse=1;
        }
        item.shadow=false;
        item.tint={.22f,.18f,.14f,.45f};
        item.damaged=true;
        if (item.model->hasClip(item.anim)) {
            item.phase=item.anim==Anim::BldgRuins ? 1.f : collapse;
            item.time=item.model->rig->clip(item.anim).duration*item.phase;
            model(item);
        } else {
            // Missing lifecycle geometry: leave a scorched footprint and
            // irregular rubble, never a vertically compressed idle mesh.
            float radius=.45f*std::max(item.model->hi.x-item.model->lo.x,item.model->hi.y-item.model->lo.y);
            disc(item.pos,radius,{.20f,.15f,.12f,.75f},true);
            for (int i=0;i<11;++i) {
                float a=float(i)*2.399963f, r=radius*(.2f+.06f*float(i));
                Vec3 p{item.pos.x+std::cos(a)*r,item.pos.y+std::sin(a)*r,item.pos.z};
                p.z=map_.floor(p.x,p.y)+.1f;
                disc(p,radius*(.10f+.025f*float(i%3)),{.35f,.28f,.22f,.83f},true);
            }
        }
        return;
    }
    if (item.anim==Anim::BldgConstruct) {
        if (item.model->hasClip(item.anim)) {
            item.phase=progress;
            item.time=item.model->rig->clip(item.anim).duration*progress;
        } else {
            item.anim=Anim::Idle;
            item.tint={.52f,.40f,.24f,.38f*(1-progress)};
        }
    }
    model(item);
}
void Renderer::shockwave(Vec3 at,float radius,float phase) {
    phase=std::clamp(phase,0.f,1.f);
    float alpha=1-phase;
    disc(at,radius*(.15f+.85f*phase),{1.f,.48f,.12f,.85f*alpha},false);
    disc(at,radius*(.08f+.45f*phase),{1.f,.8f,.3f,.35f*alpha},true);
}
void Renderer::corpse(DrawModel item,float age,float remaining) {
    item.anim=Anim::Death; item.time=age;
    item.shadow=false;
    item.tint={.36f,.31f,.27f,std::min(.7f,.15f+age*.025f)};
    if (remaining<2.f) item.pos.z-=(2.f-remaining)*.3f;
    model(item);
}
void Renderer::abilityAura(Vec3 at,float radius,Color color,float phase) {
    phase=std::clamp(phase,0.f,1.f);
    const float alpha=color.a*(1.f-phase);
    disc(at,radius*(.5f+phase*.5f),{color.r,color.g,color.b,alpha},false);
    at.z+=.25f+.65f*phase;
    disc(at,radius*.6f*(1.f-phase),{color.r,color.g,color.b,alpha*.45f},true);
}
void Renderer::abilityPulse(Vec3 at,float radius,Color color,float phase,AbilityVisual kind) {
    phase=std::clamp(phase,0.f,1.f);
    if (kind==AbilityVisual::Aura) { abilityAura(at,radius,color,phase); return; }
    if (kind==AbilityVisual::Sacrifice || kind==AbilityVisual::Sweep) shockwave(at,radius,phase);
    const int count=kind==AbilityVisual::Blind ? 8 : 12;
    float alpha=color.a*(1.f-phase);
    for (int i=0;i<count;++i) {
        float angle=float(i)*6.2831853f/count;
        float r=radius*(.2f+.8f*phase), z=.4f+phase;
        switch (kind) {
        case AbilityVisual::Cleanse: r=radius*(.9f-.6f*phase); z=.4f+2.f*phase; break;
        case AbilityVisual::Blind: r=radius*(.1f+.9f*phase); z=1.5f; break;
        case AbilityVisual::Link: angle+=phase*6.f; r=radius*.7f; z=.7f; break;
        case AbilityVisual::Theft: r=radius*(1.f-phase); z=.4f+1.6f*phase; break;
        case AbilityVisual::Sacrifice: z=.3f+2.f*std::sin(phase*3.14159265f); break;
        case AbilityVisual::Raise: angle+=phase*8.f; r=radius*(1.f-.5f*phase); z=.2f+2.4f*phase; break;
        case AbilityVisual::Sweep: z=.3f+phase*1.5f; break;
        case AbilityVisual::Expire: r=radius*phase; z=.4f+1.2f*phase; break;
        default: break;
        }
        Vec3 p{at.x+std::cos(angle)*r,at.y+std::sin(angle)*r,at.z+z};
        fragment(p,.12f+.14f*(1.f-phase),kind==AbilityVisual::Blind ? 2.f : 1.f,angle,
                 {color.r,color.g,color.b,alpha});
    }
    disc(at,radius*(.35f+.65f*phase),{color.r,color.g,color.b,alpha*.8f},false);
}
void Renderer::abilityLink(Vec3 a,Vec3 b,float phase) {
    a.z+=.9f; b.z+=.9f;
    for (int i=0;i<=12;++i) {
        float t=float(i)/12.f;
        Vec3 p=a+(b-a)*t;
        float pulse=.5f+.5f*std::sin(phase*8.f-t*12.f);
        disc(p,.09f+.08f*pulse,{.25f,.95f,1.f,.35f+.5f*pulse},true);
    }
}
void Renderer::abilitySweep(Vec3 head,Vec2 direction,float radius,float phase) {
    disc(head,radius,{1,.35f,.05f,.8f},false);
    float length=std::hypot(direction.x,direction.y);
    if (length>.001f) { direction.x/=length; direction.y/=length; }
    for (int i=0;i<12;++i) {
        float f=float(i)/12.f, wave=std::sin(phase*10.f+f*8.f);
        Vec3 p{head.x-direction.x*f*radius*2.f-direction.y*wave*radius*.35f,
               head.y-direction.y*f*radius*2.f+direction.x*wave*radius*.35f,head.z+1.2f+wave*.4f};
        fragment(p,.25f+radius*.12f*(1.f-f),1.8f,phase+f*6.f,{1.f,.25f+.55f*(1.f-f),.08f,.9f*(1.f-f)});
    }
}
void Renderer::setBloodDecal(const Image& img) {
    if (!validImage(img) || bloodDecal_) return;
    bloodDecal_=imageTexture(img);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    std::array<Vertex,96> verts{};
    decalMesh_.upload(verts,{},true);
}
void Renderer::bloodPool(Vec2 at,float radius,float angle,float opacity) {
    if (opacity<=0) return;
    if (bloodDecal_) { decals_.push_back({at,radius,angle,opacity}); return; }
    // Procedural, irregular pool if the selected installation has no usable texture.
    for (int i=0;i<7;++i) {
        float a=angle+i*2.39996f, d=i==0 ? 0.f : radius*.42f;
        Vec2 p{at.x+d*std::cos(a),at.y+d*std::sin(a)};
        disc({p.x,p.y,map_.floor(p.x,p.y)+.025f},radius*(i==0 ? .58f : .23f),{.42f,.009f,.035f,opacity*.7f},true);
    }
}
void Renderer::bloodSplatter(Vec3 at,Vec2 direction,float damage,float phase,uint32_t seed) {
    float power=std::clamp(damage/30.f,.15f,2.f);
    int count=std::clamp(int(5+damage*.23f),5,18);
    float angle=std::atan2(direction.y,direction.x);
    for (int i=0;i<count;++i) {
        uint32_t h=seed*1664525u+1013904223u+uint32_t(i)*2654435761u;
        float spread=(float(h&255)/255.f-.5f)*1.5f;
        float speed=(.45f+float((h>>8)&255)/255.f)*(.65f+power);
        float d=speed*phase, a=angle+spread;
        Vec3 p{at.x+d*std::cos(a),at.y+d*std::sin(a),
               at.z+(.45f+power*.25f)*4*phase*(1-phase)-.55f*phase};
        p.z=std::max(p.z,map_.floor(p.x,p.y)+.08f);
        float radius=(.07f+float((h>>16)&255)/255.f*.11f)*(.8f+power*.3f);
        disc(p,radius,{.78f,.016f,.055f,.95f*(1-phase)},true);
    }
}
void Renderer::drawBody(const DrawModel& item,bool shadowPass) {
    const auto& body=bodies_.at(item.model);
    const Model& m=*item.model;
    if (body.skinned) {
        static_assert(sizeof(Quat)==4*sizeof(float) && sizeof(Vec3)==3*sizeof(float));
        m.pose(item.time,item.anim,palette_);
        compactPalette_.rotations.clear(); compactPalette_.shifts.clear();
        for (auto bone : body.bones) {
            compactPalette_.rotations.push_back(palette_.rotations[bone]);
            compactPalette_.shifts.push_back(palette_.shifts[bone]);
        }
        auto count=GLsizei(body.bones.size());
        glUniform4fv(rotationsLoc_,count,&compactPalette_.rotations.front().w);
        glUniform3fv(shiftsLoc_,count,&compactPalette_.shifts.front().x);
    } else if (body.cpuSkin) {
        m.sample(item.time,item.anim,posed_);
        glBindBuffer(GL_ARRAY_BUFFER,body.batch.vbo);
        glBufferSubData(GL_ARRAY_BUFFER,0,GLsizeiptr(posed_.size()*sizeof(Vertex)),posed_.data());
    }
    if (!shadowPass) {
        glUniform4f(tintLoc_,item.tint.r,item.tint.g,item.tint.b,item.tint.a);
        glUniform4f(teamLoc_,item.team.r,item.team.g,item.team.b,item.team.a);
    }
    glUniform1f(fogOnLoc_,item.fogged ? 1.f : 0.f);
    pose(item.pos,item.angle,body.skinned ? 4 : 1,item.scale,item.orientation);
    GLuint activeMask=(item.damaged && body.dmgMask) ? body.dmgMask : (body.mask ? body.mask : whiteTex_);
    if (body.parts.empty()) {
        glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D,activeMask);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D,(item.damaged && body.dmgTexture) ? body.dmgTexture : body.texture);
        body.batch.draw();
    } else for (size_t pi=0;pi<body.parts.size();++pi) {
        const auto& pt=body.parts[pi];
        if ((item.show&pt.part.need)!=pt.part.need || (item.show&pt.part.forbid) || !pt.part.visible(item.anim,item.phase)) continue;
        // Apply body's team mask to part 0 (main body mesh); attachments with separate texture sheets stay clean.
        glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D,pi==0 ? activeMask : whiteTex_);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D,(item.damaged && pt.dmgTex) ? pt.dmgTex : pt.tex);
        body.batch.drawRange(pt.part.first,pt.part.count);
    }
}
void Renderer::disc(Vec3 at,float radius,Color c,bool filled) { discs_.push_back({at,radius,c,filled}); }
void Renderer::fragment(Vec3 at,float radius,float aspect,float angle,Color color) {
    discs_.push_back({at,radius,color,true,true,aspect,angle});
}
bool Renderer::sprite(const WorldSprite& asset,Vec3 at,float width,float time,Color color,bool ground,uint32_t phase,bool additive,Vec3 direction) {
    if (!asset.image || asset.frames.empty() || !validImage(*asset.image) ||
        !std::isfinite(width) || width<=0 || color.a<=0 || spriteDraws_.size()>=384) return false;
    auto it=spriteTextures_.find(asset.image.get());
    if (it==spriteTextures_.end()) {
        glActiveTexture(GL_TEXTURE1);
        auto tex=imageTexture(*asset.image);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        it=spriteTextures_.emplace(asset.image.get(),tex).first;
    }
    auto uv=asset.frame(time,phase);
    float aspect=(uv[3]-uv[1])*asset.image->h/std::max(.001f,(uv[2]-uv[0])*asset.image->w);
    spriteDraws_.push_back({it->second,at,width,width*std::clamp(aspect,.15f,6.f),uv,color,ground,additive,direction});
    return true;
}
bool Renderer::projectileMaterial(const WorldSprite& asset,Vec3 at,Vec3 direction,float scale,float time,Color trail) {
    if (!sprite(asset,at,scale,time,{1,1,1,1},false,0,false,direction)) return false;
    // A spherical material may look the same when rotated. Its narrow
    // trailing wake makes the actual travel direction apparent.
    trail.a*=.36f;
    streak(at-direction*(scale*.35f),direction,scale*1.45f,scale*.14f,trail);
    return true;
}
void Renderer::streak(Vec3 head,Vec3 direction,float length,float width,Color color) {
    if (spriteDraws_.size()>=384 || length<=0 || width<=0 || dot(direction,direction)<.5f) return;
    spriteDraws_.push_back({whiteTex_,head-direction*(length*.5f),length,width,{0,0,1,1},color,false,true,direction});
}
void Renderer::wellWater(Vec3 origin,const Model::WellSurface& surface) {
    wellWater_.push_back(exposedWellSurface(map_,origin,surface));
}

void Renderer::flush() {
    glActiveTexture(GL_TEXTURE1);
    if (!decals_.empty() && bloodDecal_) {
        glBindTexture(GL_TEXTURE_2D,bloodDecal_);
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE); glUniform1f(fogOnLoc_,1);
        pose({},0,5);
        for (const auto& d : decals_) {
            // Subdivide the decal so it follows slopes rather than floating above them.
            std::array<Vertex,96> mesh{};
            size_t n=0;
            const int tri[]={0,1,2,2,1,3};
            float c=std::cos(d.angle), s=std::sin(d.angle);
            for (int y=0;y<4;++y) for (int x=0;x<4;++x) for (int v : tri) {
                float u=float(x+(v&1))*.25f, w=float(y+(v>>1))*.25f;
                float lx=(u*2-1)*d.radius, ly=(w*2-1)*d.radius;
                Vec2 p{d.at.x+lx*c-ly*s,d.at.y+lx*s+ly*c};
                mesh[n++]={{p.x,p.y,map_.floor(p.x,p.y)+.045f},{0,0,1},{u,w}};
            }
            glUniform4f(tintLoc_,1,1,1,d.opacity);
            glBindBuffer(GL_ARRAY_BUFFER,decalMesh_.vbo);
            glBufferSubData(GL_ARRAY_BUFFER,0,sizeof(mesh),mesh.data());
            decalMesh_.draw();
        }
        glDepthMask(GL_TRUE); glDisable(GL_BLEND);
        glUniform4f(tintLoc_,0,0,0,0);
    }
    if (stencil_) {
        // Shadow pass: every caster flattened along the sun onto its ground plane,
        // darkening each pixel at most once.
        glDisable(GL_DEPTH_TEST); glDepthMask(GL_FALSE);
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        glEnable(GL_STENCIL_TEST); glStencilFunc(GL_EQUAL,0,0xFF); glStencilOp(GL_KEEP,GL_KEEP,GL_INCR); glStencilMask(0xFF);
        glUniform1f(shadowLoc_,1);
        for (const auto& item : queue_) if (item.shadow && item.tint.a<.5f) drawBody(item,true);
        glUniform1f(shadowLoc_,0);
        glDisable(GL_STENCIL_TEST);
        glDisable(GL_BLEND); glDepthMask(GL_TRUE); glEnable(GL_DEPTH_TEST);
    }
    for (const auto& item : queue_) drawBody(item,false);
    glUniform4f(teamLoc_,0,0,0,0);
    if (!wellWater_.empty()) {
        // Keep the terrain and opaque well rim in the depth test.
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE); glUniform1f(fogOnLoc_,1);
        for (const auto& surface:wellWater_) {
            pose(surface.center,0,7,{surface.radius.x,surface.radius.y,1});
            solid_.draw();
        }
        glDepthMask(GL_TRUE); glDisable(GL_BLEND);
        wellWater_.clear();
    }
    if (!spriteDraws_.empty()) {
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE); glUniform1f(fogOnLoc_,1);
        pose({},0,6);
        const auto right=cam_.right(), forward=cam_.forward();
        auto depth=[&](const SpriteDraw& s){return -(s.at.x*forward.x+s.at.y*forward.y)*.76837491f+s.at.z*.64f;};
        std::stable_sort(spriteDraws_.begin(),spriteDraws_.end(),[&](const auto& a,const auto& b){return depth(a)<depth(b);});
        for (const auto& s:spriteDraws_) {
            glBlendFunc(GL_SRC_ALPHA,s.additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
            Vec3 dx{right.x*s.width*.5f,right.y*s.width*.5f,0};
            Vec3 dy=s.ground ? Vec3{forward.x*s.height*.5f,forward.y*s.height*.5f,0}
                            : Vec3{forward.x*s.height*.32f,forward.y*s.height*.32f,s.height*.38418746f};
            std::array<Vec3,4> pos{s.at-dx-dy,s.at+dx-dy,s.at+dx+dy,s.at-dx+dy};
            if (dot(s.direction,s.direction)>.5f)
                pos=directionalQuad(s.at,s.direction,{-forward.x*.76837491f,-forward.y*.76837491f,.64f},s.width,s.height);
            if (s.ground) for (auto& p:pos) p.z=map_.floor(p.x,p.y)+.08f;
            const auto [u0,v0,u1,v1]=s.uv;
            std::array<Vec2,4> tex{{{u0,v1},{u1,v1},{u1,v0},{u0,v0}}};
            std::array<Vertex,6> mesh{};
            const int indices[]={0,1,2,0,2,3};
            for (int i=0;i<6;++i) mesh[i]={pos[indices[i]],{0,0,1},tex[indices[i]]};
            glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D,s.tex);
            glUniform4f(tintLoc_,s.color.r,s.color.g,s.color.b,s.color.a);
            glBindBuffer(GL_ARRAY_BUFFER,spriteMesh_.vbo);
            glBufferSubData(GL_ARRAY_BUFFER,0,sizeof(mesh),mesh.data());
            spriteMesh_.draw();
        }
        glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    }
    if (!discs_.empty()) {
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glUniform1f(fogOnLoc_,1);
        // Ground outlines are terrain meshes; filled discs stay at their
        // original altitude for airborne particles and projectiles.
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(-2.f,-2.f);
        pose({},0,3);
        for (const auto& d : discs_) if (!d.filled) {
            const auto ring=groundRingMesh(map_,{d.at.x,d.at.y},d.radius);
            glUniform4f(tintLoc_,d.color.r,d.color.g,d.color.b,d.color.a);
            glBindBuffer(GL_ARRAY_BUFFER,ring_.vbo);
            glBufferSubData(GL_ARRAY_BUFFER,0,sizeof(ring),ring.data());
            ring_.draw();
        }
        glDisable(GL_POLYGON_OFFSET_FILL);
        for (const auto& d : discs_) if (d.filled) {
            glUniform4f(tintLoc_,d.color.r,d.color.g,d.color.b,d.color.a);
            pose({d.at.x,d.at.y,d.at.z+.06f},d.angle,3,{d.radius,d.radius*d.aspect,d.radius});
            (d.shard ? shard_ : solid_).draw();
        }
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
    glUniform4f(tintLoc_,0,0,0,0);
    pose({},0,0);
    queue_.clear(); discs_.clear(); decals_.clear(); spriteDraws_.clear();
}
void Renderer::water() {
    flush();
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
    glUniform1f(fogOnLoc_,1); glUniform4f(tintLoc_,0,0,0,0);
    pose({},0,2);
    for (const auto& p : patches_) if (visible(p)) p.water.draw();
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
}
}
