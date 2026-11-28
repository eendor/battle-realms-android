// Model audit renderer: rasterizes installed models on the CPU into RGBA tiles for contact sheets.
//   model_audit <game-dir> <out-dir> <group>
// Groups: <clan>-units, <clan>-buildings (clan = dragon, serpent, lotus, wolf) and props-and-trees.
// Each model is posed (units: first idle frame), turned toward the camera, viewed at the in-game
// isometric pitch, lit like the GLES renderer (hemisphere ambient + warm sun), alpha-tested and
// supersampled 2x. Output: <out-dir>/<group>/<n>.rgba (tile x tile RGBA8) plus manifest.txt with
// "n|label|vertices|triangles|pieces|height" lines. tools/model_audit.py composes the sheets.
#include "sim.hpp"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numbers>

using namespace br;
using namespace br::sim;

namespace {
constexpr int tile=384, ss=2, big=tile*ss;
constexpr float sinPitch=.64f, cosPitch=.76837491f;

struct Rgb { float r,g,b; };
Rgb sample(const Image& img,float u,float v,float& alpha) {
    float x=(u-std::floor(u))*float(img.w)-.5f, y=(v-std::floor(v))*float(img.h)-.5f;
    int x0=int(std::floor(x)), y0=int(std::floor(y));
    float fx=x-float(x0), fy=y-float(y0);
    auto at=[&](int xx,int yy) {
        xx=(xx%img.w+img.w)%img.w; yy=std::clamp(yy,0,img.h-1);
        return &img.rgba[(size_t(yy)*img.w+xx)*4];
    };
    float c[4]{};
    const uint8_t* p[4]={at(x0,y0),at(x0+1,y0),at(x0,y0+1),at(x0+1,y0+1)};
    float w[4]={(1-fx)*(1-fy),fx*(1-fy),(1-fx)*fy,fx*fy};
    for (int i=0;i<4;++i) for (int k=0;k<4;++k) c[k]+=w[i]*p[i][k];
    alpha=c[3]/255.f;
    return {c[0]/255.f,c[1]/255.f,c[2]/255.f};
}

std::vector<uint8_t> render(const Model& m,float yaw) {
    std::vector<Vertex> posed;
    if (m.rig) m.sample(0,false,posed); else posed=m.vertices;
    // Camera basis at yaw 45 degrees; the model is turned so its front (+Y) faces the viewer.
    float cy=std::numbers::pi_v<float>/4;
    Vec2 R{std::cos(cy),-std::sin(cy)}, F{std::sin(cy),std::cos(cy)};
    float facing=std::atan2(F.y,F.x)-std::numbers::pi_v<float>/2+yaw;
    float ca=std::cos(facing), sa=std::sin(facing);
    struct P { float x,y,depth; Vec3 n; Vec2 uv; };
    std::vector<P> pts(posed.size());
    float lo[2]={1e9f,1e9f}, hi[2]={-1e9f,-1e9f};
    for (size_t i=0;i<posed.size();++i) {
        auto v=posed[i];
        Vec3 p{ca*v.p.x-sa*v.p.y,sa*v.p.x+ca*v.p.y,v.p.z};
        Vec3 n{ca*v.n.x-sa*v.n.y,sa*v.n.x+ca*v.n.y,v.n.z};
        float along=p.x*F.x+p.y*F.y;
        pts[i]={p.x*R.x+p.y*R.y,p.z*cosPitch-along*sinPitch,along*cosPitch+p.z*sinPitch,normalized(n),v.uv};
        lo[0]=std::min(lo[0],pts[i].x); hi[0]=std::max(hi[0],pts[i].x);
        lo[1]=std::min(lo[1],pts[i].y); hi[1]=std::max(hi[1],pts[i].y);
    }
    float scale=.86f*float(big)/std::max({hi[0]-lo[0],hi[1]-lo[1],1e-3f});
    float ox=float(big)*.5f-(lo[0]+hi[0])*.5f*scale, oy=float(big)*.5f+(lo[1]+hi[1])*.5f*scale;
    std::vector<float> depth(size_t(big)*big,-1e30f);
    std::vector<float> color(size_t(big)*big*4,0.f);
    // Soft contact shadow under the model origin.
    {
        float along=0, gy=oy-(0*cosPitch-along*sinPitch)*scale, gx=ox;
        float rx=std::max(hi[0]-lo[0],.5f)*.42f*scale, ry=rx*sinPitch;
        for (int y=0;y<big;++y) for (int x=0;x<big;++x) {
            float d=((x-gx)*(x-gx))/(rx*rx)+((y-gy)*(y-gy))/(ry*ry);
            if (d<1) { auto* c=&color[(size_t(y)*big+x)*4]; c[3]=std::max(c[3],.45f*(1-d)); }
        }
    }
    const Vec3 sun=normalized({-.36f,-.48f,.8f});
    // Sun direction in the turned model frame (lighting stays fixed relative to the camera).
    auto shade=[&](Vec3 n,Rgb base) {
        Vec3 ambient{.40f+(.58f-.40f)*(n.z*.5f+.5f),.33f+(.64f-.33f)*(n.z*.5f+.5f),.24f+(.74f-.24f)*(n.z*.5f+.5f)};
        float s=std::max(0.f,dot(n,sun))*.8f;
        return Rgb{base.r*(ambient.x*.62f+s),base.g*(ambient.y*.62f+.9f*s),base.b*(ambient.z*.62f+.74f*s)};
    };
    auto drawRange=[&](uint32_t first,uint32_t count,const Image& img) {
        for (uint32_t t=first;t+2<first+count+0 && t+2<m.indices.size()+0;t+=3) {
            const P* v[3]={&pts[m.indices[t]],&pts[m.indices[t+1]],&pts[m.indices[t+2]]};
            float sx[3], sy[3];
            for (int k=0;k<3;++k) { sx[k]=ox+v[k]->x*scale; sy[k]=oy-v[k]->y*scale; }
            float area=(sx[1]-sx[0])*(sy[2]-sy[0])-(sx[2]-sx[0])*(sy[1]-sy[0]);
            if (std::abs(area)<1e-6f) continue;
            int x0=std::max(0,int(std::floor(std::min({sx[0],sx[1],sx[2]})))), x1=std::min(big-1,int(std::ceil(std::max({sx[0],sx[1],sx[2]}))));
            int y0=std::max(0,int(std::floor(std::min({sy[0],sy[1],sy[2]})))), y1=std::min(big-1,int(std::ceil(std::max({sy[0],sy[1],sy[2]}))));
            for (int y=y0;y<=y1;++y) for (int x=x0;x<=x1;++x) {
                float px=float(x)+.5f, py=float(y)+.5f;
                float w0=((sx[1]-px)*(sy[2]-py)-(sx[2]-px)*(sy[1]-py))/area;
                float w1=((sx[2]-px)*(sy[0]-py)-(sx[0]-px)*(sy[2]-py))/area;
                float w2=1-w0-w1;
                if (w0<0 || w1<0 || w2<0) continue;
                float z=w0*v[0]->depth+w1*v[1]->depth+w2*v[2]->depth;
                size_t i=size_t(y)*big+x;
                if (z<=depth[i]) continue;
                Vec2 uv{w0*v[0]->uv.x+w1*v[1]->uv.x+w2*v[2]->uv.x,w0*v[0]->uv.y+w1*v[1]->uv.y+w2*v[2]->uv.y};
                float a;
                Rgb base=sample(img,uv.x,uv.y,a);
                if (a<.3f) continue;
                Vec3 n=normalized(v[0]->n*w0+v[1]->n*w1+v[2]->n*w2);
                auto c=shade(n,base);
                depth[i]=z;
                color[i*4]=c.r; color[i*4+1]=c.g; color[i*4+2]=c.b; color[i*4+3]=1;
            }
        }
    };
    if (m.parts.empty()) drawRange(0,uint32_t(m.indices.size()),m.texture);
    else for (auto& p : m.parts) if (!p.need) drawRange(p.first,p.count,p.texture);   // idle: no carried items
    // 2x2 box downsample; colour is premultiplied by coverage so silhouettes stay smooth.
    std::vector<uint8_t> out(size_t(tile)*tile*4);
    for (int y=0;y<tile;++y) for (int x=0;x<tile;++x) {
        float acc[4]{};
        for (int dy=0;dy<ss;++dy) for (int dx=0;dx<ss;++dx) {
            const float* c=&color[((size_t(y)*ss+dy)*big+x*ss+dx)*4];
            bool model=depth[(size_t(y)*ss+dy)*big+x*ss+dx]>-1e29f;
            float a=c[3];
            acc[0]+=model ? c[0]*a : 0; acc[1]+=model ? c[1]*a : 0; acc[2]+=model ? c[2]*a : 0; acc[3]+=a;
        }
        auto* o=&out[(size_t(y)*tile+x)*4];
        float a=acc[3]/float(ss*ss);
        for (int k=0;k<3;++k) o[k]=uint8_t(std::clamp(acc[k]/float(ss*ss)/std::max(a,1e-4f),0.f,1.f)*255);
        o[3]=uint8_t(std::clamp(a,0.f,1.f)*255);
    }
    return out;
}

std::string shortName(std::string name) {
    for (const char* p : {"Dragon ","Serpent ","Lotus ","Wolf ","Hero "}) if (name.starts_with(p)) return name.substr(std::strlen(p));
    return name;
}
}

int main(int argc,char** argv) {
    if (argc<4) { std::cerr<<"usage: model_audit <game-dir> <out-dir> <group>\n"; return 2; }
    try {
        std::filesystem::path root(argv[1]), out(argv[2]);
        std::string group=argv[3];
        auto open=[&](const std::string& name) { return File(std::fopen((root/name).string().c_str(),"rb"),std::fclose); };
        Rules rules(open("Battle Realms.xlsx"));
        auto catalog=Catalog::build(rules);
        Archive models(open("Models/Models.H2O"));
        ModelLibrary library(models);
        std::vector<std::pair<std::string,std::string>> items;   // label, descriptor
        const std::pair<const char*,int> clans[]={{"dragon",0},{"serpent",3},{"lotus",2},{"wolf",5}};
        for (auto [name,code] : clans) {
            if (group==std::string(name)+"-units") {
                std::set<int> heroes;
                for (auto& [id,b] : catalog.buildings) if (b.keep && b.clan==code) for (auto& s : b.slots) if (s.input<0) heroes.insert(s.output);
                for (auto& [id,u] : catalog.units) if ((u.clan==code || heroes.contains(id)) && !u.descriptor.empty())
                    items.emplace_back(shortName(u.name)+(u.hero ? " (Zen Master)" : ""),u.descriptor);
            }
            if (group==std::string(name)+"-buildings")
                for (auto& [id,b] : catalog.buildings)
                    if (b.clan==code && !b.riceField && !b.descriptor.empty() && b.symbol.find("BURNING")==std::string::npos)
                        items.emplace_back(shortName(b.name),b.descriptor);
        }
        if (group=="props-and-trees") {
            Archive levels(open("Levels/Levels_Multi.H2O"));
            std::map<std::string,std::string> kinds;
            for (auto& e : levels.list()) {
                auto p=canonical(e.path);
                if (!p.ends_with(".bre") && !p.ends_with(".sam")) continue;
                auto map=parseMap(levels.read(e.path));
                for (auto& prop : map.props) {
                    const auto& kind=map.objectNames[prop.kind];
                    if (auto d=rules.propDescriptor(kind); !d.empty()) kinds.emplace(kind,d);
                }
            }
            std::set<std::string> seen;
            for (auto& [kind,d] : kinds) if (seen.insert(canonical(d)).second) {
                std::string label=kind;
                for (const char* p : {"STATIC_OBJECT_","OBJECT_STATIC_","OBJECT_","ZZ_"}) if (label.starts_with(p)) { label=label.substr(std::strlen(p)); break; }
                items.emplace_back(label,d);
            }
        }
        if (items.empty()) throw std::runtime_error("unknown or empty group "+group);
        auto dir=out/group;
        std::filesystem::create_directories(dir);
        std::ofstream manifest(dir/"manifest.txt");
        int n=0, failed=0;
        std::set<std::string> done;
        for (auto& [label,descriptor] : items) {
            if (!done.insert(canonical(descriptor)+"|"+label).second) continue;
            std::vector<std::string> warnings;
            try {
                auto m=library.load(descriptor,label,warnings);
                require(!m.vertices.empty(),"empty mesh");
                auto rgba=render(m,0);
                std::ofstream(dir/(std::to_string(n)+".rgba"),std::ios::binary).write(reinterpret_cast<const char*>(rgba.data()),std::streamsize(rgba.size()));
                manifest<<n<<'|'<<label<<'|'<<m.vertices.size()<<'|'<<m.indices.size()/3<<'|'<<m.parts.size()<<'|'<<m.height<<"\n";
                ++n;
            } catch (const std::exception& e) {
                ++failed;
                std::cerr<<"failed "<<label<<" ("<<descriptor<<"): "<<e.what()<<"\n";
            }
        }
        std::cout<<group<<": "<<n<<" models rendered, "<<failed<<" failed\n";
        return failed ? 1 : 0;
    } catch (const std::exception& e) { std::cerr<<"error: "<<e.what()<<"\n"; return 1; }
}
