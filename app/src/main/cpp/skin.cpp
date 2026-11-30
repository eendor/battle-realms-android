#include "skin.hpp"
#include <algorithm>

namespace br {
std::string stemOf(const std::string& path) {
    auto p=canonical(path);
    if (auto s=p.find_last_of('/'); s!=p.npos) p=p.substr(s+1);
    if (auto d=p.rfind('.'); d!=p.npos) p.resize(d);
    return p;
}

Skin::Skin(File file,Canvas& canvas,int clan) : archive_(std::make_unique<Archive>(std::move(file))), canvas_(canvas) {
    // Enum_ClanType: 0 Dragon, 2 Lotus, 3 Serpent, 5 Wolf.
    clanName_=clan==3 ? "Serpent" : clan==2 ? "Lotus" : clan==5 ? "Wolf" : "Dragon";
    letter_=clanName_[0];
    for (auto& m : archive_->list()) {
        auto p=canonical(m.path);
        if (p.ends_with(".uva") && !p.starts_with("cursors/")) uvaPath_.emplace(stemOf(p),m.path);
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
    auto key=stemOf(name);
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
    const auto& u=uvas_.at(stemOf(name));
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
