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

void Model::pose(float seconds,bool walking,BonePalette& palette) const {
    const auto& s = rig.value();
    const Clip& clip = walking ? s.walk : s.idle;
    float time = std::fmod(seconds,clip.duration)/clip.duration;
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
}
