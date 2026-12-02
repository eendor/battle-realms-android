#include "interface.hpp"

namespace br {
namespace {
// Archive references are virtual paths, never host filesystem paths.
std::string effectPath(std::string input) {
    input=canonical(std::move(input));
    std::string out;
    size_t start=0;
    while (start<input.size()) {
        auto end=input.find('/',start);
        auto part=input.substr(start,end==std::string::npos ? end : end-start);
        if (part=="..") return {};
        if (!part.empty() && part!=".") { if (!out.empty()) out+='/'; out+=part; }
        if (end==std::string::npos) break;
        start=end+1;
    }
    return out;
}
}
Uva parseUva(View bytes) {
    Reader r(bytes);
    Uva a;
    a.version=r.get<uint32_t>();
    require(a.version>=1 && a.version<=3,"Unsupported UVA version");
    a.frames=r.get<uint32_t>(); a.columns=r.get<uint32_t>();
    r.take(16);
    a.interval=r.get<float>(); a.u=r.get<float>(); a.v=r.get<float>(); a.w=r.get<float>(); a.h=r.get<float>();
    a.mode=r.get<uint32_t>();
    if (a.version>=2) a.texture=r.string();
    if (a.version>=3) r.get<uint32_t>();
    require(r.left()==0,"Trailing UVA data");
    require(a.frames>=1 && a.frames<=4096,"Invalid UVA frame count");
    return a;
}

Lfx parseLfx(View bytes) {
    Reader h(bytes);
    Lfx fx; fx.version=h.get<uint32_t>(); fx.revision=h.get<uint32_t>();
    require(fx.version==15 && fx.revision==4,"Unsupported LFX version");
    require(bytes.size()<=4u*1024u*1024u,"Oversized LFX descriptor");
    // Records contain a zero-tagged, length-prefixed UTF-16 property name,
    // then a 32-bit value kind. Kind 1 can be a named sprite-layer property
    // (Type, smoke, flash, etc.) followed by another zero-tagged wide string.
    // Match that exact encoding, never raw substring references.
    auto named=[&](size_t at,const char* field) {
        size_t n=std::strlen(field);
        if (at+5+2*(n+1)>bytes.size() || bytes[at]!=0) return false;
        uint32_t count{}; std::memcpy(&count,bytes.data()+at+1,4);
        if (count!=n+1) return false;
        for (size_t i=0;i<n;++i) if (bytes[at+5+i*2]!=uint8_t(field[i]) || bytes[at+6+i*2]!=0) return false;
        return bytes[at+5+n*2]==0 && bytes[at+6+n*2]==0;
    };
    for (size_t i=8;i+15<=bytes.size();++i) {
        if (named(i,"Emitter")) ++fx.emitters;
        if (bytes[i]!=0) continue;
        uint32_t count{}; std::memcpy(&count,bytes.data()+i+1,4);
        if (count<2 || count>128 || i+5+size_t(count)*2+9>bytes.size()) continue;
        bool printable=true;
        for (size_t c=0;c<count-1;++c) {
            if (bytes[i+5+c*2]<32 || bytes[i+5+c*2]>126 || bytes[i+6+c*2]!=0) { printable=false; break; }
        }
        if (!printable || bytes[i+3+size_t(count)*2]!=0 || bytes[i+4+size_t(count)*2]!=0) continue;
        Reader r(bytes.subspan(i+5+size_t(count)*2));
        if (r.get<uint32_t>()!=1 || r.left()<5) continue;
        try {
            auto name=r.string();
            if (name.size()<=256 && canonical(name).ends_with(".uva") &&
                name.find("..")==std::string::npos) fx.spriteLayers.push_back(std::move(name));
        } catch (const std::exception&) { /* non-string Type variant */ }
        require(fx.spriteLayers.size()<=128,"Excessive LFX sprite layers");
    }
    return fx;
}

std::vector<ParticleSample> sampleEmitter(const EmitterSpec& raw,float age,uint32_t seed,size_t limit) {
    if (!std::isfinite(age) || age<0 || !limit) return {};
    auto bound=[](float v,float fallback,float lo,float hi) {
        return std::isfinite(v) ? std::clamp(v,lo,hi) : fallback;
    };
    const float rate=bound(raw.rate,3,0,50), life=bound(raw.lifetime,.8f,.02f,10);
    if (rate<=0) return {};
    const float velocity=bound(raw.speed,.5f,0,20);
    const float gravity=bound(raw.gravity,0,-20,20);
    const double count=std::floor(double(age)*rate);
    double newest=count/rate;
    size_t slots=std::min<size_t>(limit,64);
    std::vector<ParticleSample> out; out.reserve(slots);
    for (size_t i=0;i<slots && newest>=0;++i,newest-=1./rate) {
        float t=float(double(age)-newest);
        if (t>=life) break;
        float f=std::clamp(t/life,0.f,1.f);
        uint32_t roll=seed*1664525u+uint32_t(std::fmod(std::max(0.,count-double(i)),4294967296.))*1013904223u;
        float angle=float(roll%6283)*.001f;
        ParticleSample s;
        s.offset={std::cos(angle)*velocity*t,std::sin(angle)*velocity*t,velocity*t+gravity*t*t*.5f};
        s.age=t; s.phase=roll;
        s.scale=std::lerp(bound(raw.startScale,.8f,.05f,5),bound(raw.endScale,1.2f,.05f,5),f);
        s.alpha=std::lerp(bound(raw.startAlpha,1,0,1),bound(raw.endAlpha,0,0,1),f);
        out.push_back(s);
    }
    return out;
}

std::array<float,4> WorldSprite::frame(float seconds,uint32_t phase) const {
    if (frames.empty()) return {0,0,1,1};
    return atlas.frame(frames[sequenceFrameIndex(frames.size(),atlas.interval,seconds,phase)]);
}

EffectLibrary::EffectLibrary(File effects,File textures) {
    index(std::move(effects)); index(std::move(textures));
}
EffectLibrary::EffectLibrary(const OpenAsset& open):EffectLibrary(open("Effects/Effects.H2O"),open("Textures/Textures.H2O")) {
    index(open("Models/Models.H2O"));
    index(open("Interface/Interface.H2O"));
}
void EffectLibrary::index(File file) {
    int i=int(archives_.size());
    for (const auto& member:archives_.emplace_back(std::move(file)).list()) {
        auto key=effectPath(member.path);
        if (!key.ends_with(".lfx") && !key.ends_with(".uva") && !key.ends_with(".tga")) continue;
        auto it=members_.emplace(std::to_string(i)+":"+key,Location{i,member.path}).first;
        auto base=key.substr(key.find_last_of('/')+1);
        auto [b,fresh]=basenames_.emplace(std::pair{i,base},&it->second);
        if (!fresh) b->second=nullptr;
    }
}
const EffectLibrary::Location* EffectLibrary::locate(const std::string& input,int preferred) const {
    const std::string key=effectPath(input);
    if (key.empty()) return nullptr;
    for (int pass=-1;pass<int(archives_.size());++pass) {
        int i=pass<0 ? preferred : pass;
        if (i<0) continue;
        auto it=members_.find(std::to_string(i)+":"+key);
        if (it!=members_.end()) return &it->second;
    }
    const std::string base=key.substr(key.find_last_of('/')==std::string::npos ? 0 : key.find_last_of('/')+1);
    const Location* found=nullptr;
    for (int i=0;i<int(archives_.size());++i) {
        auto it=basenames_.find({i,base});
        if (it==basenames_.end()) continue;
        if (i==preferred) return it->second;
        if (found || !it->second) {
            auto priority=basenames_.find({preferred,base});
            return priority==basenames_.end() ? nullptr : priority->second;
        }
        found=it->second;
    }
    return found;
}
const WorldSprite* EffectLibrary::sprite(const std::string& name) {
    std::string key=effectPath(name);
    if (key.empty()) return nullptr;
    if (!key.ends_with(".uva")) key+=".uva";
    auto [it,newEntry]=sprites_.try_emplace(key);
    auto& result=it->second;
    if (!newEntry) return result.image ? &result : nullptr;
    try {
        const auto* source=locate(key);
        require(source!=nullptr,"Missing UVA record "+key);
         result.atlas=parseUva(archives_[source->archive].read(source->path));
        auto atlasName=result.atlas.texture;
        if (atlasName.empty()) atlasName=source->path.substr(0,source->path.size()-4)+".tga";
        const auto sourcePath=effectPath(source->path);
        const auto slash=sourcePath.find_last_of('/');
        auto* tex=slash==std::string::npos ? nullptr : locate(sourcePath.substr(0,slash+1)+atlasName,source->archive);
        if (!tex) tex=locate(atlasName,source->archive);
        require(tex!=nullptr,"Missing UVA texture "+atlasName);
        std::string tk=std::to_string(tex->archive)+":"+canonical(tex->path);
        auto found=images_.find(tk);
        if (found==images_.end()) {
            auto decoded=std::make_shared<Image>(decodeTga(archives_[tex->archive].read(tex->path)));
            require(decoded->w>0 && decoded->h>0 && decoded->rgba.size()==size_t(decoded->w)*decoded->h*4,"Invalid sprite texture");
            found=images_.emplace(tk,std::move(decoded)).first;
        }
        for (uint32_t i=0;i<result.atlas.frames;++i) {
            auto rect=result.atlas.frame(i);
            if (std::all_of(rect.begin(),rect.end(),[](float v){return std::isfinite(v) && v>=0 && v<=1.001f;}) &&
                rect[2]>rect[0] && rect[3]>rect[1]) result.frames.push_back(i);
        }
        require(!result.frames.empty(),"No supported UV cells");
        result.image=found->second;
        return &result;
    } catch (const std::exception& e) {
        warnings.push_back(key+": "+e.what());
        return nullptr;
    }
}
const WorldSprite* EffectLibrary::material(const std::string& name) {
    auto key=effectPath(name);
    if (key.empty() || !key.ends_with(".tga")) return nullptr;
    auto [it,fresh]=sprites_.try_emplace("material:"+key);
    auto& result=it->second;
    if (!fresh) return result.image ? &result : nullptr;
    try {
        const auto* source=locate(key,1);
        require(source,"Missing material texture "+key);
        auto tk=std::to_string(source->archive)+":"+canonical(source->path);
        auto found=images_.find(tk);
        if (found==images_.end()) {
            auto decoded=std::make_shared<Image>(decodeTga(archives_[source->archive].read(source->path)));
            require(decoded->w>0 && decoded->h>0 && decoded->rgba.size()==size_t(decoded->w)*decoded->h*4,"Invalid material texture");
            found=images_.emplace(tk,std::move(decoded)).first;
        }
        result.atlas.texture=source->path;
        result.frames={0};
        result.image=found->second;
        return &result;
    } catch (const std::exception& e) { warnings.push_back(key+": "+e.what()); return nullptr; }
}
const std::vector<const WorldSprite*>& EffectLibrary::effect(const std::string& descriptor) {
    auto key=effectPath(descriptor);
    auto [it,newEntry]=effects_.try_emplace(key);
    if (!newEntry) return it->second;
    try {
        if (key.ends_with(".uva")) {
            if (auto* layer=sprite(key)) it->second.push_back(layer);
            return it->second;
        }
        const auto* source=locate(key,0);
        require(source!=nullptr,"Missing LFX descriptor "+key);
        const auto record=parseLfx(archives_[source->archive].read(source->path));
        for (const auto& layer:record.spriteLayers) if (auto* s=sprite(layer)) it->second.push_back(s);
        require(!it->second.empty(),"No decodable sprite layers");
    } catch (const std::exception& e) { warnings.push_back(key+": "+e.what()); }
    return it->second;
}

Model riceModel(Archive& textures,uint32_t frame,std::vector<std::string>& warnings) {
    Model m;
    m.label="Rice";
    try {
        auto uva=parseUva(textures.read("World/Rice.UVA"));
        m.texture=decodeTga(textures.read("World/"+uva.texture));
        auto [u0,v0,u1,v1]=uva.frame(frame);
        // The sprite cell's aspect sets the plant height; one cell spans about one terrain tile.
        float width=1.7f, height=width*(v1-v0)*float(m.texture.h)/std::max(1e-6f,(u1-u0)*float(m.texture.w));
        for (int k=0;k<3;++k) {
            float a=float(k)*1.0471976f;
            Vec3 d{std::cos(a)*width*.5f,std::sin(a)*width*.5f,0}, n{-d.y,d.x,0};
            n=normalized(n*.35f+Vec3{0,0,1});
            auto base=uint16_t(m.vertices.size());
            m.vertices.push_back({{-d.x,-d.y,0},n,{u0,v1}});
            m.vertices.push_back({{d.x,d.y,0},n,{u1,v1}});
            m.vertices.push_back({{d.x,d.y,height},n,{u1,v0}});
            m.vertices.push_back({{-d.x,-d.y,height},n,{u0,v0}});
            for (uint16_t i : {0,1,2,0,2,3, 0,2,1,0,3,2}) m.indices.push_back(uint16_t(base+i));
            m.positionIndex.insert(m.positionIndex.end(),4,0);
        }
        m.height=height; m.lo={-width*.5f,-width*.5f}; m.hi={width*.5f,width*.5f};
    } catch (const std::exception& e) {
        warnings.push_back(std::string("rice_model fallback=disc reason=")+e.what());
        m.vertices.clear(); m.indices.clear();
    }
    return m;
}
}
