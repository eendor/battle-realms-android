#include "scene.hpp"
#include <map>
#include <set>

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

Rig parseRig(View skeleton, View weights, const std::string& id,const std::map<std::string,Anim>& buildingClips={}) {
    Rig rig;
    Reader r(skeleton);
    require(r.get<uint32_t>() == 101,"Unsupported LSK version");
    uint32_t bones=r.get<uint32_t>();
    require(bones > 0 && bones <= 4096, "Invalid bone count");
    rig.rigidBuilding=weights.empty();
    if (rig.rigidBuilding) rig.bind.resize(bones); // rigid attachments are already in bone-local space
    else {
        Reader w(weights);
        require(w.get<uint32_t>() == 1, "Unsupported LWT version");
        uint32_t vertices=w.get<uint32_t>(), influences=w.get<uint32_t>();
        require(w.get<uint32_t>()==bones,"Incompatible LSK skeleton");
        rig.spans = array<Span>(w,vertices);
        rig.weights = array<Weight>(w,influences);
        rig.bind = array<Vec3>(w,bones);
        require(w.left() == 0, "Unexpected LWT suffix");
        for (auto s : rig.spans) require(uint64_t(s.first)+s.count <= influences, "Invalid weight span");
        for (auto v : rig.weights) require(v.bone < bones && std::isfinite(v.weight), "Invalid bone weight");
    }
    uint32_t children=r.get<uint32_t>(), clips=r.get<uint32_t>();
    r.take(4+size_t(children)*4);
    rig.local = array<Vec3>(r,bones);
    rig.world = array<Vec3>(r,bones);
    rig.worldRot = array<Quat>(r,bones);
    for (uint32_t i=0; i<bones; ++i) {
        rig.names.push_back(canonical(r.string()));
        r.take(4);
        int parent = r.get<int32_t>();
        require(parent >= -1 && parent < int(i), "Unsupported LSK parent order");
        rig.parents.push_back(parent);
        r.take(8);
    }
    for (uint32_t c=0; c<clips; ++c) {
        auto name = canonical(r.string());
        float duration = r.get<float>();
        Clip* clip = (name == id+"_idle_00" || (rig.idle.tracks.empty() && name.ends_with("_idle_00"))) ? &rig.idle
                   : (name == id+"_walk_00" || (rig.walk.tracks.empty() && name.ends_with("_walk_00"))) ? &rig.walk : nullptr;
        static constexpr std::pair<const char*,Anim> named[]={
            {"_run",Anim::Run},{"_run_00",Anim::Run},{"_attmel_00",Anim::Melee},{"_attmis_00",Anim::Missile},
            {"_death_00",Anim::Death},{"_riceharv_00",Anim::Harvest},{"_build_00",Anim::Build},
            {"_mntidle_00",Anim::MntIdle},{"_mntwalk_00",Anim::MntWalk},{"_mntrun_00",Anim::MntRun},
            {"_mntattmel_00",Anim::MntMelee},{"_mntattmis_00",Anim::MntMissile},
            {"_special1",Anim::Special},{"_special_00",Anim::Special},{"_cast_00",Anim::Special},
            {"_ricewalk_00",Anim::RiceWalk},{"_riceidle_00",Anim::RiceIdle},
            {"_watwalk_00",Anim::WaterWalk},{"_watidle_00",Anim::WaterIdle},{"_watnat_00",Anim::WaterGather},
            {"_watwell_00",Anim::WaterWell},{"_watpour_00",Anim::WaterPour},{"_watthrow_00",Anim::WaterThrow}};
        for (auto [suffix,anim] : named) {
            if (name==id+suffix || (rig.extra[size_t(anim)].tracks.empty() && name.ends_with(suffix)))
                clip=&rig.extra[size_t(anim)];
        }
        if (rig.rigidBuilding) {
            auto match=buildingClips.find(name);
            clip=match==buildingClips.end() ? nullptr : &rig.extra[size_t(match->second)];
        }
        if (clip) {
            require((rig.rigidBuilding ? duration>=0 : duration>0) && std::isfinite(duration), "Invalid animation duration");
            clip->duration = duration;
            clip->name=name;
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
    require(r.left()==0,"Unexpected LSK suffix");
    if (rig.rigidBuilding) {
        rig.idle.duration=1; rig.idle.tracks.resize(bones);
    } else require(!rig.idle.tracks.empty() && !rig.walk.tracks.empty(), "Missing Skirmish animation");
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
    if (a==Anim::Run || a==Anim::MntRun) return extra[size_t(Anim::Run)].tracks.empty() ? walk : extra[size_t(Anim::Run)];
    if (a==Anim::MntWalk || a==Anim::RiceWalk || a==Anim::WaterWalk) return walk;
    if (a==Anim::MntMelee) return extra[size_t(Anim::Melee)].tracks.empty() ? idle : extra[size_t(Anim::Melee)];
    if (a==Anim::MntMissile) return extra[size_t(Anim::Missile)].tracks.empty() ? idle : extra[size_t(Anim::Missile)];
    return idle;
}

void Model::pose(float seconds,Anim anim,BonePalette& palette) const {
    const auto& s = rig.value();
    const Clip& clip = s.clip(anim);
    bool loopsInPlace = anim==Anim::Walk || anim==Anim::Run || anim==Anim::MntWalk || anim==Anim::MntRun || anim==Anim::RiceWalk || anim==Anim::WaterWalk;
    bool oneShot=anim==Anim::Death || anim==Anim::Melee || anim==Anim::Missile ||
        anim==Anim::MntMelee || anim==Anim::MntMissile ||
        anim==Anim::BldgConstruct || anim==Anim::BldgDestroy || anim==Anim::BldgRuins;
    float time=clip.duration<=0 ? 1.f : oneShot ? std::clamp(seconds/clip.duration,0.f,1.f)
                                               : std::fmod(seconds,clip.duration)/clip.duration;
    auto& origin=palette.shifts;
    auto& rotation=palette.rotations;
    origin.resize(s.parents.size());
    rotation.resize(s.parents.size());
    for (size_t i=0; i<origin.size(); ++i) {
        const Track& t = clip.tracks[i];
        Vec3 offset = s.local[i];
        Quat q=s.rigidBuilding ? s.worldRot[i] : Quat{};
        if (s.rigidBuilding && s.parents[i]>=0) {
            const auto& parent=s.worldRot[size_t(s.parents[i])];
            q=Quat{parent.w,-parent.x,-parent.y,-parent.z}*q;
        }
        if (!t.times.empty()) {
            auto it = std::upper_bound(t.times.begin(),t.times.end(),time);
            size_t hi = std::min(size_t(it-t.times.begin()),t.times.size()-1), lo = hi ? hi-1 : 0;
            float dt=t.times[hi]-t.times[lo];
            float f=dt>0 ? std::clamp((time-t.times[lo])/dt,0.f,1.f) : 0;
            if (!t.translations.empty()) offset=t.translations[lo]*(1-f)+t.translations[hi]*f;
            if (loopsInPlace && s.parents[i]<0 && !t.translations.empty()) {
                offset.x=t.translations.front().x; offset.y=t.translations.front().y;
            }
            if (!t.rotations.empty()) {
                Quat delta=Quat::blend(t.rotations[lo],t.rotations[hi],f);
                q=s.rigidBuilding ? delta*q : delta;
            }
        }
        int parent=s.parents[i];
        // PC sub_644333: secondary root bones (i > 0, parent == -1) inherit bone 0's transform.
        if (parent < 0 && i > 0 && !s.rigidBuilding) parent = 0;
        origin[i] = parent < 0 ? offset : origin[parent]+rotation[parent].rotate(offset);
        rotation[i] = parent < 0 ? q : rotation[parent]*q;
    }
    if (s.rigidBuilding && oneShot) {
        // The lifecycle tracks are authored in scene space. Every attachment
        // shares the animated model-position offset, even with parent == -1.
        // Remove it once so the building's entity position stays authoritative.
        Vec3 anchor{};
        auto pivot=std::find(s.names.begin(),s.names.end(),"bone_model_position");
        if (pivot!=s.names.end()) {
            anchor=origin[size_t(pivot-s.names.begin())];
        } else {
            // Older descriptors omit the position marker. Repair/ground tags
            // are placed at fixed model-local points, so their median offset
            // recovers the shared translation without using animated debris.
            std::vector<float> x,y,z;
            for (size_t i=0;i<s.names.size();++i) {
                if (s.names[i].find("tag_repair")==std::string::npos && s.names[i].find("tag_ground")==std::string::npos) continue;
                Vec3 delta=origin[i]-s.local[i];
                x.push_back(delta.x); y.push_back(delta.y); z.push_back(delta.z);
            }
            auto median=[](std::vector<float>& v) {
                if (v.empty()) return 0.f;
                auto middle=v.begin()+v.size()/2;
                std::nth_element(v.begin(),middle,v.end());
                return *middle;
            };
            anchor={median(x),median(y),median(z)};
        }
        for (auto& p : origin) p=p-anchor;
    }
    for (size_t i=0;i<origin.size();++i) origin[i]=origin[i]-rotation[i].rotate(s.bind[i]);
}

void Model::sample(float seconds, bool walking, std::vector<Vertex>& posed) const {
    sample(seconds,walking ? Anim::Walk : Anim::Idle,posed);
}
void Model::sample(float seconds,Anim anim,std::vector<Vertex>& posed) const {
    posed = vertices;
    if (!rig) return;
    const auto& s=*rig;
    BonePalette palette;
    pose(seconds,anim,palette);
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
std::vector<std::string> descriptorStrings(View bytes) {
    std::vector<std::string> names;
    std::string run;
    auto flush=[&] {
        if (run.size()>=5) names.push_back(canonical(run));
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
std::vector<std::string> descriptorNames(View bytes) {
    auto names=descriptorStrings(bytes);
    std::erase_if(names,[](const auto& name){ auto dot=name.rfind('.'); return dot==name.npos || name.size()-dot<4; });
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
        byPath_.emplace(path,m.path);
        auto slash=path.find_last_of('/');
        byName_.emplace(slash==path.npos ? path : path.substr(slash+1),m.path);
    }
}
std::optional<std::string> ModelLibrary::find(const std::string& name) const {
    auto key=canonical(name);
    if (auto it=byPath_.find(key); it!=byPath_.end()) return it->second;
    if (auto slash=key.find_last_of('/'); slash!=key.npos) key=key.substr(slash+1);
    auto it=byName_.find(key);
    if (it==byName_.end()) return std::nullopt;
    return it->second;
}
Image ModelLibrary::loadMask(const std::string& maskName) const {
    if (maskName.empty() || maskName=="None" || maskName=="-1") return {};
    auto key=canonical(maskName);
    auto found=find("texture/mask_textures/"+key);
    if (!found) found=find(key);
    if (!found) return {};
    try { return decodeTga(archive_.read(*found)); }
    catch (const std::exception&) { return {}; }
}

namespace {
// Bind pose of a skeleton without clips or weights (attachment skeletons such as D_Peasant_Sickle.lsk).
struct BindPose { std::vector<std::string> names; std::vector<Vec3> pos; std::vector<Quat> rot; };
BindPose parseBind(View bytes) {
    Reader r(bytes);
    require(r.get<uint32_t>()==101,"Unsupported LSK version");
    uint32_t bones=r.get<uint32_t>(), children=r.get<uint32_t>();
    r.take(8+size_t(children)*4);
    require(bones>0 && bones<=4096,"Invalid bone count");
    BindPose b;
    r.take(size_t(bones)*sizeof(Vec3));
    b.pos=array<Vec3>(r,bones);
    b.rot=array<Quat>(r,bones);
    for (uint32_t i=0;i<bones;++i) { b.names.push_back(canonical(r.string())); r.take(16); }
    return b;
}
Quat conj(Quat q) { return {q.w,-q.x,-q.y,-q.z}; }
// Unit attachment record in an LMD (PC sub_63E105 / sub_62E284):
// 0x67, counted UTF-16 path, 11 i32 fields ([2] parent bone, [4] ownSkeleton, [5] pivot bone, [8] visible),
// followed by bs1 LOD visibility bitset: u32 present; if present != 0: u32 a, maxBits, words[0]...
struct AttachRecord { std::string path; int parent, ownSkeleton, pivot, visible; uint32_t lodMask; };
std::vector<AttachRecord> attachmentRecords(View b) {
    std::vector<AttachRecord> out;
    for (size_t i=0;i+9<b.size();++i) {
        if (b[i]!=0x67 || b[i+1] || b[i+2] || b[i+3] || b[i+4]) continue;
        uint32_t n; std::memcpy(&n,b.data()+i+5,4);
        if (n<5 || n>300 || i+9+size_t(n)*2+11*4>b.size()) continue;
        std::string path;
        for (uint32_t k=0;k<n;++k) {
            char16_t c=char16_t(b[i+9+k*2]|b[i+10+k*2]<<8);
            if (!c) break;
            path.push_back(c<0x80 ? char(c) : '?');
        }
        path=canonical(path);
        if (!path.ends_with(".lmd")) continue;
        size_t fOff=i+9+size_t(n)*2;
        int32_t f[11];
        std::memcpy(f,b.data()+fOff,sizeof f);
        uint32_t lodMask=0xFFFFFFFFu;
        size_t bsOff=fOff+sizeof f;
        if (bsOff+4<=b.size()) {
            uint32_t bs1Present=0; std::memcpy(&bs1Present,b.data()+bsOff,4);
            if (bs1Present!=0 && bsOff+16<=b.size()) {
                uint32_t words0=0; std::memcpy(&words0,b.data()+bsOff+12,4);
                lodMask=words0;
            }
        }
        out.push_back({path,f[2],f[4],f[5],f[8],lodMask});
        i+=8+size_t(n)*2;
    }
    return out;
}
bool handBone(const std::string& name) { return name.find("hand")!=name.npos || name.find("attached")!=name.npos; }
}

// Rigid unit attachments (heads, hands, hats, weapons, buckets, rice packs).
// Matches PC sub_62FCDA + sub_62E284: filters by LMD LOD bitset and uses rig.bind[parent]
// so Model::pose()'s -bind[p] cancels identically for every unit including Master Warlock & Hurler.
void ModelLibrary::attach(Model& m,View lmd,const std::string& descriptor,uint32_t lodBit,std::vector<std::string>& warnings) {
    auto& rig=*m.rig;
    auto records=attachmentRecords(lmd);
    if (records.empty()) return;
    std::map<std::string,Image> sheets;
    auto sheet=[&](const std::string& name) -> const Image* {
        auto path=find(name);
        if (!path) return nullptr;
        auto [it,fresh]=sheets.try_emplace(*path);
        if (fresh) { try { it->second=decodeTga(archive_.read(*path)); } catch (const std::exception&) { it->second={}; } }
        return it->second.w ? &it->second : nullptr;
    };
    bool peasant=stem(canonical(descriptor)).ends_with("_peasant");
    auto carryOf=[&](const std::string& path) -> uint8_t {
        auto s=stem(path);
        if (s.find("bucket")!=s.npos) return Model::CarryWater;
        if (s.ends_with("_rice") || s.find("ricepack")!=s.npos) return Model::CarryRice;
        if (peasant && (s.find("hammer")!=s.npos || s.find("buildtool")!=s.npos)) return Model::WorkTool;
        return 0;
    };
    // Hide combat-only duplicate attachments that UNITANIMSTATE_IDLE scripts disable (Chemist Rocket_Hand, Raider Torch, Ballistaman Bolt).
    auto hiddenInIdle=[](const std::string& s) {
        return s.ends_with("_rocket_hand") || s=="s_raider_torch" || s=="w_ballistaman_bolt";
    };
    std::map<int,uint8_t> carriedAt;
    for (auto& r : records) if ((r.visible || peasant) && (r.lodMask & lodBit)) if (auto c=carryOf(r.path)) carriedAt[r.parent]|=c;
    struct Pick { const AttachRecord* rec; uint8_t need, forbid; };
    std::vector<Pick> picks;
    std::map<std::string,std::vector<const AttachRecord*>> byPath;
    for (auto& r : records) if (r.lodMask & lodBit) byPath[r.path].push_back(&r);
    for (auto& [path,list] : byPath) {
        auto s=stem(path);
        if (s.ends_with("_lp") || s.ends_with("_lphp") || s.ends_with("_blood") || hiddenInIdle(s)) continue;
        std::vector<const AttachRecord*> shown;
        for (auto* r : list) if (r->visible) shown.push_back(r);
        uint8_t carry=carryOf(path), forbid=0;
        // Carry pieces can be disabled in the descriptor's initial state but
        // enabled by a work animation. Keep these records in the render model.
        if (shown.empty() && peasant && carry) shown=list;
        if (shown.empty()) continue;
        const AttachRecord* main=shown.front();
        for (auto* r : shown) if (size_t(r->parent)<rig.names.size() && !handBone(rig.names[size_t(r->parent)])) { main=r; break; }
        if (!carry) if (auto it=carriedAt.find(main->parent); it!=carriedAt.end()) forbid=it->second;
        if (peasant && s.find("sickle")!=s.npos) {
            // A rice pack uses the same hand. The disabled root duplicate is
            // not a stowed sickle; do not render it when that hand is occupied.
            picks.push_back({main,0,uint8_t(forbid|Model::WorkTool|Model::CarryWater|Model::CarryRice)});
            continue;
        }
        picks.push_back({main,carry,forbid});
        if (forbid) for (auto* r : list) if (r!=main && r->parent!=main->parent) { picks.push_back({r,forbid,0}); break; }
    }
    if (m.parts.empty()) m.parts.push_back({0,uint32_t(m.indices.size()),m.texture});
    for (auto& [rec,need,forbid] : picks) {
        if (rec->parent<0 || size_t(rec->parent)>=rig.bind.size()) { warnings.push_back("attachment_bone model="+descriptor+" item="+rec->path); continue; }
        auto nested=find(rec->path);
        if (!nested) { warnings.push_back("attachment_missing model="+descriptor+" item="+rec->path); continue; }
        auto names=descriptorNames(archive_.read(*nested));
        if (std::none_of(names.begin(),names.end(),[](auto& n){ return n.ends_with(".lms"); })) {
            auto inner=names;
            for (auto& n : inner) if (n.ends_with(".lmd")) if (auto x=find(n)) for (auto& y : descriptorNames(archive_.read(*x))) names.push_back(y);
        }
        std::string mesh, lsk, tex;
        for (auto& n : names) {
            auto s=stem(n);
            if (n.ends_with(".lsk") && lsk.empty()) lsk=n;
            if (n.ends_with(".tga") && tex.empty() && !s.ends_with("_damaged")) tex=n;
            if (!n.ends_with(".lms") || s.ends_with("_lp") || s.ends_with("_blood")) continue;
            if (mesh.empty() || (s.ends_with("_hp") && !stem(mesh).ends_with("_hp"))) mesh=n;
        }
        auto meshPath=mesh.empty() ? std::nullopt : find(mesh);
        if (!meshPath) { warnings.push_back("attachment_mesh model="+descriptor+" item="+rec->path); continue; }
        Model piece; std::string material;
        try { parseMesh(archive_.read(*meshPath),piece,material); }
        catch (const std::exception& e) { warnings.push_back("attachment_mesh model="+descriptor+" item="+rec->path+" reason="+e.what()); continue; }
        if (m.vertices.size()+piece.vertices.size()>65535) { warnings.push_back("attachment_skipped model="+descriptor+" reason=16-bit index limit"); continue; }
        Vec3 pivotPos{}; Quat pivotRot{};
        if (rec->ownSkeleton && !lsk.empty()) {
            if (auto lp=find(lsk)) {
                try {
                    auto b=parseBind(archive_.read(*lp));
                    size_t i=size_t(std::clamp(rec->pivot,0,int(b.pos.size())-1));
                    pivotPos=b.pos[i]; pivotRot=b.rot[i];
                } catch (const std::exception& e) { warnings.push_back("attachment_skeleton model="+descriptor+" item="+rec->path+" reason="+e.what()); }
            }
        }
        // PC sub_62FCDA: bind attachment directly into parent bone space using rig.bind[parent]
        // (no centroid heuristic; matches Model::pose()'s -s.bind[i] exactly).
        Quat inv=conj(pivotRot), parentRot=rig.worldRot[size_t(rec->parent)];
        Vec3 parentPos=rig.bind[size_t(rec->parent)];
        uint32_t span=uint32_t(rig.spans.size());
        rig.spans.push_back({uint32_t(rig.weights.size()),1});
        rig.weights.push_back({uint32_t(rec->parent),1.f});
        auto base=uint16_t(m.vertices.size());
        for (auto v : piece.vertices) {
            Vec3 local=inv.rotate(v.p-pivotPos);
            v.p=parentRot.rotate(local)+parentPos;
            v.n=normalized(parentRot.rotate(inv.rotate(v.n)));
            m.vertices.push_back(v);
            m.positionIndex.push_back(span);
            m.height=std::max(m.height,v.p.z);
        }
        Model::Part part{uint32_t(m.indices.size()),uint32_t(piece.indices.size()),{},need,forbid};
        for (auto i : piece.indices) m.indices.push_back(uint16_t(i+base));
        auto dot=material.rfind('.');
        const Image* img=sheet((dot==material.npos ? material : material.substr(0,dot))+".tga");
        if (!img && !tex.empty()) img=sheet(tex);
        part.texture=img ? *img : m.texture;
        m.parts.push_back(std::move(part));
    }
}

// Unparented building pieces are authored directly in model space.
std::optional<Model> ModelLibrary::assemble(const std::vector<std::string>& pieces,const std::string& label,
                                            std::vector<std::string>& warnings) {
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
        auto dmgTex=find(base+"_damaged.tga");
        Model::Part out{uint32_t(m.indices.size()),uint32_t(part.indices.size()),{1,1,{168,159,143,255}}};
        try {
            require(texture.has_value(),"missing "+base+".tga");
            out.texture=decodeTga(archive_.read(*texture));
        } catch (const std::runtime_error& e) {
            warnings.push_back("model_texture piece="+piece+" reason="+e.what());
        }
        if (dmgTex) {
            try { out.damagedTexture=decodeTga(archive_.read(*dmgTex)); } catch (const std::exception&) {}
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

// Building descriptors reference an unweighted skeleton and rigid piece
// descriptors. Preserve the idle mesh, and attach the lifecycle pieces in their
// authored local space instead of scaling the idle geometry.
void ModelLibrary::attachBuilding(Model& m,View lmd,const std::string& descriptor,const std::string& skeleton,std::vector<std::string>& warnings) {
    auto names=descriptorStrings(lmd);
    auto declares=[&](const char* state){ return std::find(names.begin(),names.end(),state)!=names.end(); };
    std::map<std::string,Anim> clips;
    for (const auto& n : names) {
        if (n.find('.')!=n.npos || n.starts_with("bone") || n.starts_with("bldganimstate")) continue;
        if (declares("bldganimstate_construction") && (n.ends_with("_construction") || n.ends_with("_const"))) clips[n]=Anim::BldgConstruct;
        if (declares("bldganimstate_destruction") && (n.ends_with("_destruction") || n.ends_with("_destroy"))) clips[n]=Anim::BldgDestroy;
        if (declares("bldganimstate_ruins") && n.ends_with("_ruins")) clips[n]=Anim::BldgRuins;
    }
    if (skeleton.empty()) return;
    auto sk=find(skeleton);
    if (!sk) { warnings.push_back("building_animation model="+descriptor+" skeleton_missing="+skeleton); return; }
    Rig rig;
    try { rig=parseRig(archive_.read(*sk),{},stem(skeleton),clips); }
    catch (const std::exception& e) { warnings.push_back("building_animation model="+descriptor+" reason="+e.what()); return; }
    if (m.parts.empty()) m.parts.push_back({0,uint32_t(m.indices.size()),m.texture,0,0,m.damagedTexture});
    uint32_t baseMask=~0u;
    if (rig.hasClip(Anim::BldgConstruct)) baseMask&=~animBit(Anim::BldgConstruct);
    if (rig.hasClip(Anim::BldgDestroy)) baseMask&=~animBit(Anim::BldgDestroy);
    if (rig.hasClip(Anim::BldgRuins)) baseMask&=~animBit(Anim::BldgRuins);
    for (auto& part : m.parts) part.animations=baseMask;
    // Mesh vertices belonging to the intact structure are unweighted.
    rig.spans.push_back({0,0});
    m.positionIndex.assign(m.vertices.size(),0);
    std::map<std::string, Image> sheets;
    int constructionParts=0, ruinParts=0;
    for (const auto& rec : attachmentRecords(lmd)) {
        if (rec.parent<0 || size_t(rec.parent)>=rig.parents.size()) continue;
        auto tag=stem(rec.path);
        bool construct=tag.find("_const_")!=tag.npos || tag.find("_construction")!=tag.npos;
        bool ruins=tag.find("_ruin")!=tag.npos;
        // Creature attachments are simulation entities, not fixed building decoration.
        if (rec.path.find("_units/")!=rec.path.npos) continue;
        uint32_t mask=!construct && !ruins ? baseMask :
            construct && rig.hasClip(Anim::BldgConstruct) ? animBit(Anim::BldgConstruct) : 0;
        if (ruins) {
            if (rig.hasClip(Anim::BldgDestroy)) mask|=animBit(Anim::BldgDestroy);
            if (rig.hasClip(Anim::BldgRuins)) mask|=animBit(Anim::BldgRuins);
        }
        if (!mask) continue;
        auto piecePath=find(rec.path);
        if (!piecePath) { warnings.push_back("building_piece_missing model="+descriptor+" item="+rec.path); continue; }
        std::string mesh,tex;
        for (const auto& n : descriptorNames(archive_.read(*piecePath))) {
            if (n.ends_with(".lms") && mesh.empty()) mesh=n;
            if (n.ends_with(".tga") && tex.empty() && !stem(n).ends_with("_damaged")) tex=n;
        }
        auto mp=find(mesh);
        if (!mp) { warnings.push_back("building_piece_mesh_missing model="+descriptor+" item="+rec.path); continue; }
        Model piece; std::string material;
        try { parseMesh(archive_.read(*mp),piece,material); }
        catch (const std::exception& e) { warnings.push_back("building_piece_mesh model="+descriptor+" reason="+e.what()); continue; }
        if (m.vertices.size()+piece.vertices.size()>65535) { warnings.push_back("building_piece_skipped model="+descriptor+" reason=16-bit index limit"); continue; }
        auto texture=find(stem(material)+".tga");
        if (!texture && !tex.empty()) texture=find(tex);
        if (!texture) { warnings.push_back("building_piece_texture model="+descriptor+" item="+rec.path); continue; }
        auto [sheet,fresh]=sheets.try_emplace(*texture);
        if (fresh) {
            try { sheet->second=decodeTga(archive_.read(*texture)); }
            catch (const std::exception& e) { warnings.push_back("building_piece_texture model="+descriptor+" reason="+e.what()); continue; }
        }
        if (!sheet->second.w) continue;
        uint32_t span=uint32_t(rig.spans.size());
        rig.spans.push_back({uint32_t(rig.weights.size()),1});
        rig.weights.push_back({uint32_t(rec.parent),1});
        auto offset=uint16_t(m.vertices.size());
        Model::Part part{uint32_t(m.indices.size()),uint32_t(piece.indices.size()),sheet->second};
        part.animations=mask;
        if (auto damaged=find(stem(material)+"_damaged.tga")) {
            try { part.damagedTexture=decodeTga(archive_.read(*damaged)); }
            catch (const std::exception&) {}
        }
        // The supplied construction clips have normalized keys but do not
        // include mesh visibility in LSK. Stage the physical pieces by their
        // final elevation; no mesh is scaled. Ground pieces appear first.
        if (construct) {
            float height=std::max(1.f,m.height);
            const auto& name=rig.names[rec.parent];
            bool foundation=tag.find("floor")!=tag.npos || tag.find("foundation")!=tag.npos ||
                tag.find("cornerpost")!=tag.npos || tag.find("stake")!=tag.npos ||
                tag.find("v_post")!=tag.npos || name.find("ground")!=name.npos;
            part.reveal=foundation ? 0.f : std::clamp((rig.local[rec.parent].z+piece.height*.3f)/height*.8f,0.f,.92f);
            ++constructionParts;
        }
        if (ruins) ++ruinParts;
        // Measure posed geometry in model space. Lifecycle debris has its own
        // selection radius and does not change the intact footprint.
        const Vec3 rest=rig.world[rec.parent];
        for (const auto& v : piece.vertices) {
            const Vec3 at=rest+rig.worldRot[rec.parent].rotate(v.p);
            if (construct || ruins) {
                float& radius=construct ? m.constructionRadius : m.ruinsRadius;
                radius=std::max(radius,std::hypot(at.x,at.y));
            } else {
                m.lo={std::min(m.lo.x,at.x),std::min(m.lo.y,at.y)};
                m.hi={std::max(m.hi.x,at.x),std::max(m.hi.y,at.y)};
                m.height=std::max(m.height,at.z);
            }
        }
        m.vertices.insert(m.vertices.end(),piece.vertices.begin(),piece.vertices.end());
        m.positionIndex.insert(m.positionIndex.end(),piece.vertices.size(),span);
        for (auto i : piece.indices) m.indices.push_back(uint16_t(offset+i));
        m.parts.push_back(std::move(part));
    }
    // A clip alone must not make the building invisible. Use the intact
    // silhouette for construction if there is no matching geometry.
    if (!constructionParts) {
        rig.extra[size_t(Anim::BldgConstruct)]={};
        for (auto& p : m.parts) if (p.animations==baseMask) p.animations|=animBit(Anim::BldgConstruct);
    }
    if (!ruinParts) {
        rig.extra[size_t(Anim::BldgDestroy)]={};
        rig.extra[size_t(Anim::BldgRuins)]={};
    }
    // The wells reference an LFX separate from the opaque geometry. Use
    // the basin tag when supplied, or the Wolf shimmer emitter.
    if (declares("water_shimmering.lfx")) {
        auto anchor=std::find(rig.names.begin(),rig.names.end(),"bone_tag_wellwater_1");
        Vec2 radius=stem(descriptor)=="l_well" ? Vec2{.70f,.65f} : Vec2{.52f,.52f};
        if (anchor==rig.names.end()) {
            anchor=std::find(rig.names.begin(),rig.names.end(),"bone_emmiter_shimmeringwater");
            radius={.77f,.69f};
        }
        if (anchor!=rig.names.end()) m.wellSurface=Model::WellSurface{
            rig.world[size_t(anchor-rig.names.begin())],radius};
    }
    m.rig=std::move(rig);
    // Include the swept envelope of moving pieces, not just the rest pose.
    // A stable ring covers the whole construction animation without pulsing
    // or changing the collision footprint as beams move.
    for (Anim anim : {Anim::BldgConstruct,Anim::BldgDestroy,Anim::BldgRuins}) {
        if (!m.hasClip(anim)) continue;
        const auto& clip=m.rig->clip(anim);
        std::set<float> phases{0.f,1.f};
        for (const auto& track : clip.tracks)
            for (float t : track.times) phases.insert(std::clamp(t,0.f,1.f));
        const std::vector<float> keys(phases.begin(),phases.end());
        for (size_t i=1;i<keys.size();++i) {
            const float a=keys[i-1],b=keys[i];
            for (int j=1;j<8;++j) phases.insert(a+(b-a)*float(j)/8.f);
        }
        float& radius=anim==Anim::BldgConstruct ? m.constructionRadius : m.ruinsRadius;
        std::vector<Vertex> posed;
        for (float phase : phases) {
            m.sample(clip.duration*phase,anim,posed);
            for (const auto& part : m.parts) if (part.visible(anim,phase)) {
                for (uint32_t i=part.first;i<part.first+part.count;++i) {
                    const Vec3 at=posed[m.indices[i]].p;
                    radius=std::max(radius,std::hypot(at.x,at.y));
                }
            }
        }
    }
}

Model ModelLibrary::load(const std::string& descriptor,const std::string& label,std::vector<std::string>& warnings,bool rigidAllowed) {
    auto lmd=find(descriptor);
    require(lmd.has_value(),"Missing model descriptor "+descriptor);
    auto definition=archive_.read(*lmd);
    auto names=descriptorNames(definition);
    auto id=stem(descriptor);
    const auto attachments=attachmentRecords(definition);
    const bool building=canonical(*lmd).find("_buildings/")!=std::string::npos ||
        std::any_of(attachments.begin(),attachments.end(),[](const auto& item) {
            return item.path.find("_buildings/")!=std::string::npos;
        });
    std::string skeleton;
    std::vector<std::string> weights, textures;
    for (auto& n : names) {
        if (n.ends_with(".lsk") && skeleton.empty()) skeleton=n;
        if (n.ends_with(".lwt")) weights.push_back(n);
        if (n.ends_with(".tga") && !stem(n).ends_with("_damaged")) textures.push_back(n);
    }
    if (building) {
        std::vector<std::string> pieces;
        for (const auto& child:attachments) {
            const auto tag=stem(child.path);
            if (child.parent<0 && tag.find("_const_")==tag.npos && tag.find("_construction")==tag.npos &&
                    tag.find("_ruin")==tag.npos) pieces.push_back(child.path);
        }
        if (auto assembled=assemble(pieces,label,warnings)) {
            attachBuilding(*assembled,definition,descriptor,skeleton,warnings);
            return std::move(*assembled);
        }
    }
    // Prefer the high-detail mesh, then the descriptor's own stem, then building meshes.
    std::vector<std::pair<std::string,std::string>> candidates;
    std::stable_sort(weights.begin(),weights.end(),[](auto& a,auto& b){
        return stem(a).ends_with("_hp") > stem(b).ends_with("_hp"); });
    for (auto& w : weights) candidates.emplace_back(stem(w)+".lms",w);
    candidates.emplace_back(id+"_hp.lms",id+"_hp.lwt");
    candidates.emplace_back(id+".lms",id+".lwt");
    candidates.emplace_back(id+"_building.lms","");
    // World objects name their mesh directly (Tree01.lmd -> Flora_Tree1.lms).
    for (auto& n : names) if (n.ends_with(".lms")) candidates.emplace_back(n,"");
    Model m;
    m.label=label;
    std::string material, chosenWeight, chosenMesh;
    bool found=false;
    for (auto& [mesh,weight] : candidates) {
        auto path=find(mesh);
        if (!path) continue;
        parseMesh(archive_.read(*path),m,material);
        chosenWeight=weight; chosenMesh=mesh; found=true; break;
    }
    if (!found && !building) {
        std::vector<std::string> pieces;
        for (const auto& name:names) if (name.ends_with(".lmd") && name.find("/generic/")==name.npos &&
                std::find(pieces.begin(),pieces.end(),name)==pieces.end()) pieces.push_back(name);
        if (auto assembled=assemble(pieces,label,warnings)) return std::move(*assembled);
    }
    require(found,"No mesh for "+descriptor);
    m.isHighLod=stem(chosenMesh).ends_with("_hp");
    auto dotPos=material.rfind('.');
    auto matBase=dotPos==material.npos ? material : material.substr(0,dotPos);
    auto texture=find(matBase+".tga");
    for (size_t i=0;!texture && i<textures.size();++i) texture=find(textures[i]);
    try {
        require(texture.has_value(),"missing");
        m.texture=decodeTga(archive_.read(*texture));
    } catch (const std::runtime_error& error) {
        m.texture={1,1,{168,159,143,255}};
        warnings.push_back("model_texture model="+descriptor+" material="+material+" reason="+error.what());
    }
    // Load *_Damaged.tga for buildings when present (PC ModelSetTextureResource(1) at <= 50% HP).
    if (auto dmg=find(matBase+"_damaged.tga")) {
        try { m.damagedTexture=decodeTga(archive_.read(*dmg)); } catch (const std::exception&) {}
    } else for (auto& n : names) if (n.ends_with(".tga") && stem(n).ends_with("_damaged")) {
        if (auto dp=find(n)) { try { m.damagedTexture=decodeTga(archive_.read(*dp)); } catch (const std::exception&) {} break; }
    }
    // Rigid projectile meshes often declare a position skeleton but no skin
    // weights at all. There is nothing to skin: draw them as rigid geometry.
    const bool hasWeights=find(chosenWeight).has_value() ||
        std::any_of(weights.begin(),weights.end(),[&](const auto& w){return find(w).has_value();});
    if (!skeleton.empty() && !chosenWeight.empty() && (!rigidAllowed || hasWeights)) {
        try {
            auto lsk=find(skeleton), lwt=find(chosenWeight);
            require(lsk && lwt,"missing skeleton "+skeleton+(lsk?"(ok)":"(none)")+" or weights "+chosenWeight+(lwt?"(ok)":"(none)"));
            auto rig=parseRig(archive_.read(*lsk),archive_.read(*lwt),stem(skeleton));
            for (auto index : m.positionIndex) require(index<rig.spans.size(),"Skin does not fit mesh");
            m.rig=std::move(rig);
        } catch (const std::runtime_error& error) {
            bool rescued=false;
            for (auto& w : weights) {
                if (w==chosenWeight) continue;
                auto lsk=find(skeleton), lwt=find(w), lms=find(stem(w)+".lms");
                if (!lsk || !lwt || !lms) continue;
                try {
                    Model alt; std::string altMaterial;
                    parseMesh(archive_.read(*lms),alt,altMaterial);
                    auto rig=parseRig(archive_.read(*lsk),archive_.read(*lwt),stem(skeleton));
                    for (auto index : alt.positionIndex) require(index<rig.spans.size(),"Skin does not fit mesh");
                    alt.label=m.label; alt.texture=m.texture; alt.rig=std::move(rig);
                    alt.isHighLod=stem(w).ends_with("_hp");
                    m=std::move(alt);
                    rescued=true;
                    break;
                } catch (const std::runtime_error&) {}
            }
            if (!rescued) warnings.push_back("model_animation model="+descriptor+" fallback=bind_pose reason="+error.what());
        }
    }
    if (!m.rig && building && !rigidAllowed) attachBuilding(m,definition,descriptor,skeleton,warnings);
    if (m.rig && !m.rig->rigidBuilding) {
        // LOD 0 = _HP mesh (bit 0 = 1u); LOD 1 = base mesh (bit 1 = 2u); if no _HP exists on this unit, bit 0 is valid.
        bool hasHpCandidate=std::any_of(weights.begin(),weights.end(),[](auto& w){ return stem(w).ends_with("_hp"); });
        uint32_t lodBit=(m.isHighLod || !hasHpCandidate) ? 1u : 2u;
        attach(m,archive_.read(*lmd),descriptor,lodBit,warnings);
    }
    return m;
}
}
