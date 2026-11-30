#include "skin.hpp"
#include "menu_motion.hpp"
#include <algorithm>

namespace br {
std::string stemOf(const std::string& path) {
    auto p=canonical(path);
    if (auto s=p.find_last_of('/'); s!=p.npos) p=p.substr(s+1);
    if (auto d=p.rfind('.'); d!=p.npos) p.resize(d);
    return p;
}
namespace {
// Preserve the cursor namespace instead of shadowing ordinary menu/HUD stems.
std::string uvaKey(const std::string& name) {
    return canonical(name).starts_with("cursors/") ? "cursors/"+stemOf(name) : stemOf(name);
}
}

Skin::Skin(File file,Canvas& canvas,int clan) : archive_(std::make_unique<Archive>(std::move(file))), canvas_(canvas) {
    // Enum_ClanType: 0 Dragon, 2 Lotus, 3 Serpent, 5 Wolf.
    clanName_=clan==3 ? "Serpent" : clan==2 ? "Lotus" : clan==5 ? "Wolf" : "Dragon";
    letter_=clanName_[0];
    for (auto& m : archive_->list()) {
        auto p=canonical(m.path);
        if (p.ends_with(".uva")) uvaPath_.emplace(uvaKey(p),m.path);
        else if (p.ends_with(".tga")) tgaPath_.emplace(stemOf(p),m.path);
    }
}

Skin::Tex* Skin::texture(const std::string& name) {
    auto key=stemOf(name);
    auto& t=textures_[key];
    if (t.tried) return t.id ? &t : nullptr;
    t.tried=true;
    auto it=tgaPath_.find(key);
    if (it==tgaPath_.end()) { warnings.push_back("hud_texture_missing name="+name); return nullptr; }
    try {
        auto img=decodeTga(archive_->read(it->second));
        t.id=canvas_.upload(img.w,img.h,img.rgba.data()); t.w=img.w; t.h=img.h;
        return &t;
    } catch (const std::exception& e) {
        warnings.push_back("hud_texture_failed name="+name+" reason="+e.what());
        return nullptr;
    }
}

Sprite Skin::get(const std::string& name,uint32_t frame) {
    auto key=uvaKey(name);
    auto u=uvas_.find(key);
    if (u==uvas_.end()) {
        auto p=uvaPath_.find(key);
        if (p==uvaPath_.end()) { uvas_.emplace(key,Uva{}); warnings.push_back("hud_record_missing name="+name); return {}; }
        try { u=uvas_.emplace(key,parseUva(archive_->read(p->second))).first; }
        catch (const std::exception& e) { uvas_.emplace(key,Uva{}); warnings.push_back("hud_record_failed name="+name+" reason="+e.what()); return {}; }
    }
    if (u->second.texture.empty()) return {};
    auto* t=texture(u->second.texture);
    if (!t) return {};
    auto f=u->second.frame(frame);
    // Inset half a texel so linear filtering never bleeds a neighbouring atlas cell in.
    float hx=.5f/float(t->w), hy=.5f/float(t->h);
    return {t->id,{f[0]+hx,f[1]+hy,f[2]-hx,f[3]-hy},(f[2]-f[0])*float(t->w),(f[3]-f[1])*float(t->h)};
}

Sprite Skin::crop(const std::string& name,float x,float y,float w,float h) {
    auto* t=texture(name);
    if (!t) return {};
    float W=float(t->w), H=float(t->h);
    return {t->id,{(x+.5f)/W,(y+.5f)/H,(x+w-.5f)/W,(y+h-.5f)/H},w,h};
}
SpriteSequence Skin::sequence(const std::string& name) {
    SpriteSequence out;
    if (!get(name)) return out;
    const auto& u=uvas_.at(uvaKey(name));
    out.interval=u.interval;
    for (uint32_t i=0;i<u.frames;++i) {
        auto f=u.frame(i);
        if (std::all_of(f.begin(),f.end(),[](float v){return std::isfinite(v) && v>=0 && v<=1.001f;}) &&
            f[2]>f[0] && f[3]>f[1]) {
            auto s=get(name,i);
            if (s) out.frames.push_back(s);
        }
    }
    return out;
}
PlaneMesh Skin::plane(const std::string& descriptor) {
    try {
        ModelLibrary models(*archive_);
        auto mesh=models.load(descriptor,descriptor,warnings,true);
        const auto& img=mesh.texture;
        require(img.w>0 && img.h>0 && img.rgba.size()==size_t(img.w)*img.h*4 &&
                mesh.indices.size()%3==0 && !mesh.indices.empty(),"Missing planar model texture or triangles");
        PlaneMesh out;
        out.vertices=std::move(mesh.vertices);
        std::vector<std::array<float,2>> planar;
        for (const auto& v:out.vertices) {
            require(std::isfinite(v.p.x) && std::isfinite(v.p.y) && std::isfinite(v.p.z) &&
                    std::isfinite(v.uv.x) && std::isfinite(v.uv.y),"Nonfinite planar vertex");
            planar.push_back({v.p.x,-v.p.z});
        }
        auto center=circularMenuCenter(planar);
        for (auto& v:out.vertices) {
            v.p.x-=center[0]; v.p.z+=center[1];
            out.radius=std::max(out.radius,std::hypot(v.p.x,v.p.z));
        }
        require(out.radius>1e-5f,"Empty planar model bounds");
        // Painter order for a front-facing orthographic view along +Y.
        std::vector<std::array<uint16_t,3>> triangles;
        for (size_t i=0;i<mesh.indices.size();i+=3) {
            std::array<uint16_t,3> t{mesh.indices[i],mesh.indices[i+1],mesh.indices[i+2]};
            require(std::all_of(t.begin(),t.end(),[&](auto n){return n<out.vertices.size();}),"Invalid planar index");
            triangles.push_back(t);
        }
        auto depth=[&](const auto& t){return out.vertices[t[0]].p.y+out.vertices[t[1]].p.y+out.vertices[t[2]].p.y;};
        std::stable_sort(triangles.begin(),triangles.end(),[&](const auto& a,const auto& b){return depth(a)>depth(b);});
        for (const auto& t:triangles) out.indices.insert(out.indices.end(),t.begin(),t.end());
        out.tex=canvas_.upload(img.w,img.h,img.rgba.data());
        return out;
    } catch (const std::exception& e) {
        warnings.push_back("menu_plane_failed name="+descriptor+" reason="+e.what());
        return {};
    }
}
SpriteSequence Skin::sequence(const WorldSprite& asset) {
    SpriteSequence out;
    if (!asset.image || asset.frames.empty()) return out;
    const auto& img=*asset.image;
    if (img.w<=0 || img.h<=0 || img.rgba.size()!=size_t(img.w)*img.h*4) return out;
    auto id=canvas_.upload(img.w,img.h,img.rgba.data());
    out.interval=asset.atlas.interval;
    for (auto i:asset.frames) {
        auto f=asset.atlas.frame(i);
        out.frames.push_back({id,{f[0]+.5f/img.w,f[1]+.5f/img.h,f[2]-.5f/img.w,f[3]-.5f/img.h},
                              (f[2]-f[0])*img.w,(f[3]-f[1])*img.h});
    }
    return out;
}
}
