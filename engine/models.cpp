#include "scene.hpp"

namespace br {
namespace {
template<class T> std::vector<T> array(Reader& r, uint32_t count) {
    auto bytes = r.take(size_t(count)*sizeof(T));
    std::vector<T> result(count);
    if (count) std::memcpy(result.data(),bytes.data(),bytes.size());
    return result;
}

void parseMesh(View bytes, Model& m, std::string& material) {
    Reader r(bytes);
    require(r.get<uint32_t>() == 1, "Unsupported LMS version");
    r.string();
    material = r.string();
    auto header = r.get<std::array<uint32_t,11>>();
    auto [faces, verts] = std::pair{header[1],header[2]};
    require(verts <= 65536 && faces <= 1000000, "Invalid LMS geometry counts");
    auto pos = array<Vec3>(r,header[3]);
    auto normals = array<Vec3>(r,header[4]);
    r.take(size_t(header[5])*20);
    auto uv = array<Vec2>(r,header[6]);
    m.indices = array<uint16_t>(r,faces*3);
    for (auto v : m.indices) require(v < verts, "LMS triangle index out of range");
    m.positionIndex = array<uint32_t>(r,verts);
    auto normalIndex = array<uint32_t>(r,verts);
    r.take(size_t(verts)*4);
    auto uvIndex = array<uint32_t>(r,verts);
    for (uint32_t i=0; i<verts; ++i) {
        Vertex v{pos.at(m.positionIndex[i]), normals.at(normalIndex[i]), uv.at(uvIndex[i])};
        m.vertices.push_back(v);
        m.height = std::max(m.height,v.p.z);
        m.lo={std::min(m.lo.x,v.p.x),std::min(m.lo.y,v.p.y)};
        m.hi={std::max(m.hi.x,v.p.x),std::max(m.hi.y,v.p.y)};
    }
    require(!m.indices.empty(), "Empty LMS mesh");
}

Rig parseRig(View skeleton, View weights, const std::string& id) {
    Rig rig;
    Reader w(weights);
    require(w.get<uint32_t>() == 1, "Unsupported LWT version");
    uint32_t vertices=w.get<uint32_t>(), influences=w.get<uint32_t>(), bones=w.get<uint32_t>();
    require(bones > 0 && bones <= 4096, "Invalid bone count");
    rig.spans = array<Span>(w,vertices);
    rig.weights = array<Weight>(w,influences);
    rig.bind = array<Vec3>(w,bones);
    require(w.left() == 0, "Unexpected LWT suffix");
    for (auto s : rig.spans) require(uint64_t(s.first)+s.count <= influences, "Invalid weight span");
    for (auto v : rig.weights) require(v.bone < bones && std::isfinite(v.weight), "Invalid bone weight");

    Reader r(skeleton);
    require(r.get<uint32_t>() == 101 && r.get<uint32_t>() == bones, "Incompatible LSK skeleton");
    uint32_t children=r.get<uint32_t>(), clips=r.get<uint32_t>();
    r.take(4+size_t(children)*4);
    rig.local = array<Vec3>(r,bones);
    r.take(size_t(bones)*(sizeof(Vec3)+sizeof(Quat)));
    for (uint32_t i=0; i<bones; ++i) {
        r.string();
        r.take(4);
        int parent = r.get<int32_t>();
        require(parent >= -1 && parent < int(i), "Unsupported LSK parent order");
        rig.parents.push_back(parent);
        r.take(8);
    }
    for (uint32_t c=0; c<clips; ++c) {
        auto name = canonical(r.string());
        float duration = r.get<float>();
        Clip* clip = name == id+"_idle_00" ? &rig.idle : name == id+"_walk_00" ? &rig.walk : nullptr;
        static constexpr std::pair<const char*,Anim> named[]={
            {"_run_00",Anim::Run},{"_attmel_00",Anim::Melee},{"_attmis_00",Anim::Missile},
            {"_death_00",Anim::Death},{"_riceharv_00",Anim::Harvest},{"_build_00",Anim::Build}};
        for (auto [suffix,anim] : named) if (name==id+suffix) clip=&rig.extra[size_t(anim)];
        if (clip) {
            require(duration > 0 && std::isfinite(duration), "Invalid animation duration");
            clip->duration = duration;
            clip->tracks.resize(bones);
        }
        for (uint32_t j=0; j<bones; ++j) {
            uint32_t keys=r.get<uint32_t>(), xyz=r.get<uint32_t>(), rot=r.get<uint32_t>();
            require(xyz<=1 && rot<=1, "Unknown LSK channel flags");
            if (!clip) { r.take(size_t(keys)*(4+xyz*12+rot*16)); continue; }
            Track& t = clip->tracks[j];
            t.times = array<float>(r,keys);
            if (xyz) t.translations = array<Vec3>(r,keys);
            if (rot) t.rotations = array<Quat>(r,keys);
            require(std::is_sorted(t.times.begin(),t.times.end()), "Unordered LSK keys");
        }
    }
    require(r.left()==0 && !rig.idle.tracks.empty() && !rig.walk.tracks.empty(), "Missing Skirmish animation");
    // Root motion: the first bone's forward travel over one loop is the locomotion speed.
    auto travel=[&](const Clip& c) {
        if (c.tracks.empty() || c.duration<=0) return 0.f;
        const auto& t=c.tracks[0].translations;
        if (t.size()<2) return 0.f;
        auto d=t.back()-t.front();
        return std::sqrt(d.x*d.x+d.y*d.y)/c.duration;
    };
    rig.walkSpeed=travel(rig.walk);
    rig.runSpeed=travel(rig.extra[size_t(Anim::Run)]);
    return rig;
}
}

Quat Quat::operator*(Quat b) const {
    return {w*b.w-x*b.x-y*b.y-z*b.z, w*b.x+x*b.w+y*b.z-z*b.y,
            w*b.y+y*b.w+z*b.x-x*b.z, w*b.z+z*b.w+x*b.y-y*b.x};
}
Vec3 Quat::rotate(Vec3 v) const {
    Vec3 axis{x,y,z};
    auto t = cross(axis,v)*2;
    return v+t*w+cross(axis,t);
}
Quat Quat::blend(Quat a, Quat b, float t) {
    float sign = a.w*b.w+a.x*b.x+a.y*b.y+a.z*b.z < 0 ? -1.f : 1.f;
    float u=1-t, v=t*sign;
    Quat q{u*a.w+v*b.w,u*a.x+v*b.x,u*a.y+v*b.y,u*a.z+v*b.z};
    float k=1.f/std::max(.000001f,std::sqrt(q.w*q.w+q.x*q.x+q.y*q.y+q.z*q.z));
    return {q.w*k,q.x*k,q.y*k,q.z*k};
}

const Clip& Rig::clip(Anim a) const {
    if (a==Anim::Idle) return idle;
    if (a==Anim::Walk) return walk;
    const auto& c=extra[size_t(a)];
    if (!c.tracks.empty()) return c;
    return a==Anim::Run ? walk : idle;
}

void Model::pose(float seconds,Anim anim,BonePalette& palette) const {
    const auto& s = rig.value();
    const Clip& clip = s.clip(anim);
    bool loopsInPlace = anim==Anim::Walk || anim==Anim::Run;
    float time = anim==Anim::Death ? std::min(seconds,clip.duration*.999f)/clip.duration
                                   : std::fmod(seconds,clip.duration)/clip.duration;
    auto& origin=palette.shifts;
    auto& rotation=palette.rotations;
    origin.resize(s.parents.size());
    rotation.resize(s.parents.size());
    for (size_t i=0; i<origin.size(); ++i) {
        const Track& t = clip.tracks[i];
        Vec3 offset = s.local[i];
        Quat q{};
        if (!t.times.empty()) {
            auto it = std::upper_bound(t.times.begin(),t.times.end(),time);
            size_t hi = std::min(size_t(it-t.times.begin()),t.times.size()-1), lo = hi ? hi-1 : 0;
            float dt=t.times[hi]-t.times[lo];
            float f=dt>0 ? std::clamp((time-t.times[lo])/dt,0.f,1.f) : 0;
            if (!t.translations.empty()) offset=t.translations[lo]*(1-f)+t.translations[hi]*f;
            // The simulation owns horizontal travel; keep the root over its start key.
            if (loopsInPlace && s.parents[i]<0 && !t.translations.empty()) {
                offset.x=t.translations.front().x; offset.y=t.translations.front().y;
            }
            if (!t.rotations.empty()) q=Quat::blend(t.rotations[lo],t.rotations[hi],f);
        }
        int parent=s.parents[i];
        origin[i] = parent < 0 ? offset : origin[parent]+rotation[parent].rotate(offset);
        rotation[i] = parent < 0 ? q : rotation[parent]*q;
    }
    for (size_t i=0;i<origin.size();++i) origin[i]=origin[i]-rotation[i].rotate(s.bind[i]);
}

void Model::sample(float seconds, bool walking, std::vector<Vertex>& posed) const {
    posed = vertices;
    if (!rig) return;
    const auto& s=*rig;
    BonePalette palette;
    pose(seconds,walking,palette);
    for (size_t i=0; i<posed.size(); ++i) {
        auto range=s.spans.at(positionIndex[i]);
        if (!range.count) continue;
        Vec3 p{}, n{};
        for (uint32_t j=0; j<range.count; ++j) {
            auto [b,w]=s.weights[range.first+j];
            p=p+(palette.shifts[b]+palette.rotations[b].rotate(vertices[i].p))*w;
            n=n+palette.rotations[b].rotate(vertices[i].n)*w;
        }
        posed[i].p=p; posed[i].n=normalized(n);
    }
}

Model loadModel(Archive& archive, const std::string& id, const std::string& label, bool building,
                std::vector<std::string>& warnings) {
    Model m;
    m.label=label;
    auto base=building ? "mesh/dragon_buildings/"+id+"_building" : "mesh/dragon_units/"+id+"/"+id+"_hp";
    std::string material;
    parseMesh(archive.read(base+".lms"),m,material);
    auto dotPos=material.rfind('.');
    require(dotPos != std::string::npos, "Missing mesh material");
    auto texturePath="texture/"+material.substr(0,dotPos)+".tga";
    try {
        m.texture=decodeTga(archive.read(texturePath));
    } catch (const std::runtime_error& error) {
        m.texture={1,1,{168,159,143,255}};
        warnings.push_back("model_texture path="+texturePath+" reason="+error.what());
    }
    if (!building) {
        try {
            auto rig=parseRig(archive.read("skeleton/dragon_units/"+id+".lsk"),
                              archive.read("weight/dragon_units/"+id+"_hp.lwt"),id);
            for (auto index : m.positionIndex) require(index<rig.spans.size(),"Skin does not fit mesh");
            m.rig=std::move(rig);
        } catch (const std::runtime_error& error) {
            warnings.push_back("model_animation id="+id+" fallback=bind_pose reason="+error.what());
        }
    }
    return m;
}

namespace {
// LMD descriptors are binary command lists with UTF-16LE resource names.
std::vector<std::string> descriptorNames(View bytes) {
    std::vector<std::string> names;
    std::string run;
    auto flush=[&] {
        auto dot=run.rfind('.');
        if (run.size()>=5 && dot!=run.npos && run.size()-dot>=4) names.push_back(canonical(run));
        run.clear();
    };
    // Tagged strings have a five-byte prefix, so names sit at either byte parity.
    for (size_t parity=0;parity<2;++parity) {
        for (size_t i=parity;i+1<bytes.size();i+=2) {
            char16_t c=char16_t(bytes[i]|bytes[i+1]<<8);
            if (c>=0x20 && c<0x7f && c!='"') run.push_back(char(c));
            else flush();
        }
        flush();
    }
    return names;
}
std::string stem(const std::string& name) {
    auto slash=name.find_last_of('/');
    auto base=slash==name.npos ? name : name.substr(slash+1);
    auto dot=base.rfind('.');
    return dot==base.npos ? base : base.substr(0,dot);
}
}

ModelLibrary::ModelLibrary(Archive& archive) : archive_(archive) {
    for (const auto& m : archive.list()) {
        auto path=canonical(m.path);
        auto slash=path.find_last_of('/');
        byName_.emplace(slash==path.npos ? path : path.substr(slash+1),path);
    }
}
std::optional<std::string> ModelLibrary::find(const std::string& name) const {
    auto key=canonical(name);
    if (archive_.list().size() && key.find('/')!=key.npos) {
        auto slash=key.find_last_of('/');
        auto it=byName_.find(key.substr(slash+1));
        if (it!=byName_.end() && it->second==key) return key;
        key=key.substr(slash+1);
    }
    auto it=byName_.find(key);
    if (it==byName_.end()) return std::nullopt;
    return it->second;
}

// Wolf buildings (W_Keep.lmd and friends) have no mesh of their own. Their descriptor
// nests piece descriptors from the same folder (W_Keep_Building01..04.lmd), each naming
// one mesh and one texture sheet, authored in the building's model space; the GENERIC
// folder holds construction scaffolding and ruins attachments that the idle state hides.
std::optional<Model> ModelLibrary::assemble(const std::vector<std::string>& names,const std::string& label,
                                            std::vector<std::string>& warnings) {
    std::vector<std::string> pieces;
    for (auto& n : names) {
        if (!n.ends_with(".lmd") || n.find("/generic/")!=n.npos || n.find("\\generic\\")!=n.npos) continue;
        if (std::find(pieces.begin(),pieces.end(),n)==pieces.end()) pieces.push_back(n);
    }
    // Keep the authored order (Building01, 02, ...) regardless of where the scan found each name.
    std::sort(pieces.begin(),pieces.end(),[](auto& a,auto& b){ return stem(a)<stem(b); });
    Model m;
    m.label=label;
    for (auto& piece : pieces) {
        auto path=find(piece);
        if (!path) { warnings.push_back("model_piece_missing piece="+piece); continue; }
        std::string mesh, sheet;
        for (auto& x : descriptorNames(archive_.read(*path))) {
            if (x.ends_with(".lms") && mesh.empty()) mesh=x;
            if (x.ends_with(".tga") && !stem(x).ends_with("_damaged") && sheet.empty()) sheet=x;
        }
        auto meshPath=mesh.empty() ? std::nullopt : find(mesh);
        if (!meshPath) { warnings.push_back("model_piece_mesh_missing piece="+piece); continue; }
        Model part;
        std::string material;
        parseMesh(archive_.read(*meshPath),part,material);
        if (m.vertices.size()+part.vertices.size()>65535) { warnings.push_back("model_piece_skipped piece="+piece+" reason=16-bit index limit"); continue; }
        // The material names the sheet; a "_damaged" material falls back to its clean sheet.
        auto base=stem(material);
        if (base.ends_with("_damaged")) base.resize(base.size()-8);
        auto texture=find(base+".tga");
        if (!texture && !sheet.empty()) texture=find(sheet);
        Model::Part out{uint32_t(m.indices.size()),uint32_t(part.indices.size()),{1,1,{168,159,143,255}}};
        try {
            require(texture.has_value(),"missing "+base+".tga");
            out.texture=decodeTga(archive_.read(*texture));
        } catch (const std::runtime_error& e) {
            warnings.push_back("model_texture piece="+piece+" reason="+e.what());
        }
        auto offset=uint16_t(m.vertices.size());
        for (auto i : part.indices) m.indices.push_back(uint16_t(i+offset));
        m.vertices.insert(m.vertices.end(),part.vertices.begin(),part.vertices.end());
        m.positionIndex.insert(m.positionIndex.end(),part.positionIndex.begin(),part.positionIndex.end());
        if (m.parts.empty()) { m.lo=part.lo; m.hi=part.hi; }
        m.height=std::max(m.height,part.height);
        m.lo={std::min(m.lo.x,part.lo.x),std::min(m.lo.y,part.lo.y)};
        m.hi={std::max(m.hi.x,part.hi.x),std::max(m.hi.y,part.hi.y)};
        m.parts.push_back(std::move(out));
    }
    if (m.parts.empty()) return std::nullopt;
    m.texture=m.parts.front().texture;
    return m;
}

Model ModelLibrary::load(const std::string& descriptor,const std::string& label,std::vector<std::string>& warnings) {
    auto lmd=find(descriptor);
    require(lmd.has_value(),"Missing model descriptor "+descriptor);
    auto names=descriptorNames(archive_.read(*lmd));
    auto id=stem(descriptor);
    // Building descriptors such as S_AssassinsDen.lmd nest a *_Building.lmd that
    // names the real mesh (S_Assassin_Den_Building.lms, S_MetalShop_Buildling.lms).
    std::vector<std::string> nested;
    for (auto& n : names)
        if (n.ends_with(".lmd") && stem(n).ends_with("_building"))
            if (auto inner=find(n)) for (auto& x : descriptorNames(archive_.read(*inner))) nested.push_back(x);
    std::string skeleton;
    std::vector<std::string> weights, meshes, textures;
    for (auto& n : names) {
        if (n.ends_with(".lsk") && skeleton.empty()) skeleton=n;
        if (n.ends_with(".lwt")) weights.push_back(n);
        if (n.ends_with(".tga") && !stem(n).ends_with("_damaged")) textures.push_back(n);
    }
    for (auto& n : nested) {
        if (n.ends_with(".lms")) meshes.push_back(n);
        if (n.ends_with(".tga") && !stem(n).ends_with("_damaged")) textures.push_back(n);
    }
    // Prefer the high-detail mesh, then the descriptor's own stem, then building meshes.
    std::vector<std::pair<std::string,std::string>> candidates;
    std::stable_sort(weights.begin(),weights.end(),[](auto& a,auto& b){
        return stem(a).ends_with("_hp") > stem(b).ends_with("_hp"); });
    for (auto& w : weights) candidates.emplace_back(stem(w)+".lms",w);
    candidates.emplace_back(id+"_hp.lms",id+"_hp.lwt");
    candidates.emplace_back(id+".lms",id+".lwt");
    candidates.emplace_back(id+"_building.lms","");
    for (auto& mesh : meshes) candidates.emplace_back(mesh,"");
    // World objects name their mesh directly (Tree01.lmd -> Flora_Tree1.lms).
    for (auto& n : names) if (n.ends_with(".lms")) candidates.emplace_back(n,"");
    Model m;
    m.label=label;
    std::string material, chosenWeight;
    bool found=false;
    for (auto& [mesh,weight] : candidates) {
        auto path=find(mesh);
        if (!path) continue;
        parseMesh(archive_.read(*path),m,material);
        chosenWeight=weight; found=true; break;
    }
    if (!found) {
        if (auto assembled=assemble(names,label,warnings)) return std::move(*assembled);
    }
    require(found,"No mesh for "+descriptor);
    auto dotPos=material.rfind('.');
    auto texture=find(dotPos==material.npos ? material+".tga" : material.substr(0,dotPos)+".tga");
    // Some materials name a texture that was renamed (S_BathHouse_new.mat, S_Necromancer.mat);
    // the descriptor lists the texture the game actually binds.
    for (size_t i=0;!texture && i<textures.size();++i) texture=find(textures[i]);
    try {
        require(texture.has_value(),"missing");
        m.texture=decodeTga(archive_.read(*texture));
    } catch (const std::runtime_error& error) {
        m.texture={1,1,{168,159,143,255}};
        warnings.push_back("model_texture model="+descriptor+" material="+material+" reason="+error.what());
    }
    if (!skeleton.empty() && !chosenWeight.empty()) {
        try {
            auto lsk=find(skeleton), lwt=find(chosenWeight);
            require(lsk && lwt,"missing skeleton "+skeleton+(lsk?"(ok)":"(none)")+" or weights "+chosenWeight+(lwt?"(ok)":"(none)"));
            auto rig=parseRig(archive_.read(*lsk),archive_.read(*lwt),stem(skeleton));
            for (auto index : m.positionIndex) require(index<rig.spans.size(),"Skin does not fit mesh");
            m.rig=std::move(rig);
        } catch (const std::runtime_error& error) {
            warnings.push_back("model_animation model="+descriptor+" fallback=bind_pose reason="+error.what());
        }
    }
    return m;
}
}
