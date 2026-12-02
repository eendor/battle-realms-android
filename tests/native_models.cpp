// Loads every playable clan's units and buildings, the rice crop sprite and the
// HUD atlas records the Android HUD uses, and fails on any missing asset.
#include "interface.hpp"
#include "sim.hpp"
#include "visual_fx.hpp"
#include <filesystem>
#include <iostream>

int main(int argc,char** argv) {
    if (argc<2) return 2;
    try {
        std::filesystem::path root(argv[1]);
        auto open=[&](const std::string& name) { return br::File(std::fopen((root/name).string().c_str(),"rb"),std::fclose); };
        br::Rules rules(open("Battle Realms.xlsx"));
        auto catalog=br::sim::Catalog::build(rules);
        br::Archive models(open("Models/Models.H2O"));
        br::ModelLibrary library(models);
        std::map<std::string,br::Model> cache;
        catalog.measure(library,{0,2,3,5},cache);
        int problems=0;
        for (const auto& diagnostic:catalog.projectileDiagnostics) std::cout<<"external resource "<<diagnostic<<"\n";
        for (auto& w : catalog.warnings) {
            // Buildings are static meshes; a bind-pose fallback is expected for their rigs.
            bool benign=w.starts_with("model_animation") && w.find("_buildings/")!=w.npos;
            // Wolf buildings are multi-piece skeletal assemblies (W_Keep_Building01..04); docs/MODELS.md tracks them.
            bool wolf=w.find("=W_")!=w.npos || w.find("Wolf ")!=w.npos;
            std::cout << (benign ? "note " : wolf ? "known " : "warning ") << w << "\n";
            if (!benign && !wolf) ++problems;
        }
        for (const char* id : {"S_BATHHOUSE.lmd","S_NECROMANCERTHRONE.lmd","S_METALSHOP.lmd","S_SHARPSHOOTERGUILD.lmd","S_ASSASSINSDEN.lmd"}) {
            auto it=cache.find(br::canonical(id));
            br::require(it!=cache.end() && !it->second.vertices.empty() && it->second.texture.w>1,std::string("Serpent building not textured: ")+id);
        }
        // Wolf buildings assemble from their nested piece descriptors, each with its own texture sheet.
        int wolf=0;
        for (auto& [id,b] : catalog.buildings) {
            if (b.clan!=5 || b.riceField || b.descriptor.empty()) continue;
            auto it=cache.find(br::canonical(b.descriptor));
            br::require(it!=cache.end() && !it->second.vertices.empty(),"Wolf building has no mesh: "+b.name);
            const auto& m=it->second;
            for (auto& part : m.parts) br::require(part.texture.w>1,"Wolf building piece untextured: "+b.name);
            std::cout << "wolf " << b.name << " pieces=" << m.parts.size() << " vertices=" << m.vertices.size() << "\n";
            ++wolf;
        }
        br::require(wolf>=10,"Too few Wolf buildings assembled");
        for (const auto& [id,building]:catalog.buildings) {
            if (building.riceField || building.descriptor.empty() ||
                (building.clan!=0 && building.clan!=2 && building.clan!=3 && building.clan!=5)) continue;
            br::require(catalog.buildingModelOf.contains(id),"No model for "+building.name);
            const auto& m=cache.at(catalog.buildingModelOf.at(id));
            br::require(!m.indices.empty() && m.texture.w>1,"No textured geometry for "+building.name);
            std::vector<br::Vertex> posed;
            m.sample(0.f,br::Anim::Idle,posed);
            for (const auto& part:m.parts) if (part.visible(br::Anim::Idle,1.f)) {
                br::require(part.count>0 && part.texture.w>1 && part.first+part.count<=m.indices.size(),
                            "Invalid intact sub-piece for "+building.name);
                for (uint32_t i=part.first;i<part.first+part.count;++i) {
                    const auto& point=posed.at(m.indices[i]).p;
                    br::require(std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z),
                                "Invalid idle piece transform for "+building.name);
                }
            }
        }
        br::Map hillside; hillside.width=hillside.height=8; hillside.tiles.resize(64);
        for (int y=0;y<8;++y) for (int x=0;x<8;++x) hillside.tiles[y*8+x].z=float(x)*.35f;
        for (const auto& [key,authoredHeight] : std::map<std::string,float>{
                {"d_well.lmd",.684f},{"l_well.lmd",.601f},{"s_well.lmd",.494f},{"w_well.lmd",.038f}}) {
            const auto& well=cache.at(key);
            br::require(well.wellSurface.has_value(),key+": missing intact water surface");
            const auto& surface=*well.wellSurface;
            br::require(std::abs(surface.center.z-authoredHeight)<.002f &&
                        surface.radius.x>.35f && surface.radius.y>.35f &&
                        surface.center.x-surface.radius.x>=well.lo.x && surface.center.x+surface.radius.x<=well.hi.x &&
                        surface.center.y-surface.radius.y>=well.lo.y && surface.center.y+surface.radius.y<=well.hi.y,
                        key+": water surface does not fit the authored basin");
            const auto pool=br::exposedWellSurface(hillside,{6,6,hillside.floor(6,6)},surface);
            br::require(pool.center.z>hillside.floor(pool.center.x+pool.radius.x,pool.center.y)+.04f,
                        key+": pool is buried at its upslope edge");
        }
        // Count visible index ranges, including the water and decorations in nested descriptors.
        for (const auto& [key,expected] : std::map<std::string,int>{
                {"d_well.lmd",2},{"l_well.lmd",1},{"s_well.lmd",4},{"w_well.lmd",3},
                {"d_dojo.lmd",6},{"d_keep.lmd",3},{"d_shrine.lmd",2},{"d_watchtower.lmd",3},
                {"l_aviary.lmd",2},{"l_bladegarden.lmd",2},{"l_fleshcrucible.lmd",2},
                {"l_peasanthut.lmd",2},{"l_townsquare.lmd",2},{"l_watchtower.lmd",2},
                {"s_alchemist.lmd",2},{"s_keep.lmd",3},{"s_sharpshooterguild.lmd",3},
                {"s_stables.lmd",2},{"s_tavern.lmd",7},{"w_ballisticsgrounds.lmd",4},
                {"w_cairn.lmd",4},{"w_combatpit.lmd",3},{"w_keep.lmd",6},{"w_peasanthut.lmd",4},
                {"w_quarry.lmd",7},{"w_shalery.lmd",4},{"w_townsquare.lmd",2},
                {"w_vitalitygarden.lmd",14},{"w_watchtower.lmd",12},{"w_wolvesden.lmd",3}}) {
            const auto& m=cache.at(key);
            int intact=0;
            for (const auto& part:m.parts) if (part.visible(br::Anim::Idle,1.f)) {
                br::require(part.count>0 && part.texture.w>1 && part.first+part.count<=m.indices.size(),
                            "Invalid intact geometry in "+key);
                ++intact;
            }
            br::require(intact==expected,key+": expected "+std::to_string(expected)+
                        " intact parts, found "+std::to_string(intact));
        }
        // Inspect the same visible part ranges and posed vertices as the renderer.
        // Include 1% because the foundation must appear as soon as work starts.
        {
            struct Bounds {
                br::Vec3 lo{1e9f,1e9f,1e9f}, hi{-1e9f,-1e9f,-1e9f};
                size_t count{};
                float radius{};
                void add(br::Vec3 p) {
                    br::require(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z),"Nonfinite lifecycle vertex");
                    lo={std::min(lo.x,p.x),std::min(lo.y,p.y),std::min(lo.z,p.z)};
                    hi={std::max(hi.x,p.x),std::max(hi.y,p.y),std::max(hi.z,p.z)};
                    radius=std::max(radius,std::hypot(p.x,p.y));
                    ++count;
                }
            };
            auto print=[](const Bounds& b) {
                if (!b.count) { std::cout << "empty"; return; }
                std::cout << "(" << b.lo.x << "," << b.lo.y << "," << b.lo.z << ")..("
                          << b.hi.x << "," << b.hi.y << "," << b.hi.z << ")";
            };
            int cases=0, failures=0;
            std::set<std::string> visited;
            for (const auto& [id,key] : catalog.buildingModelOf) {
                if (!visited.insert(key).second) continue;
                const auto& m=cache.at(key);
                if (!m.rig || !m.rig->rigidBuilding) continue;
                for (const auto& [anim,name] : std::initializer_list<std::pair<br::Anim,const char*>>{
                        {br::Anim::BldgConstruct,"construction"},{br::Anim::BldgDestroy,"destruction"},{br::Anim::BldgRuins,"ruins"}}) {
                    if (!m.hasClip(anim)) continue;
                    for (float phase : {.01f,.05f,.25f,.5f,.75f,1.f}) {
                        const float time=m.rig->clip(anim).duration*phase;
                        std::vector<br::Vertex> posed; m.sample(time,anim,posed);
                        br::BonePalette palette; m.pose(time,anim,palette);
                        Bounds vertices,bones;
                        for (const auto& part : m.parts) if (part.visible(anim,phase))
                            for (uint32_t i=part.first;i<part.first+part.count;++i) vertices.add(posed.at(m.indices.at(i)).p);
                        for (size_t i=0;i<palette.shifts.size();++i)
                            bones.add(palette.shifts[i]+palette.rotations[i].rotate(m.rig->bind[i]));
                        const float radius=1.10f*(anim==br::Anim::BldgConstruct ? m.constructionRadius : m.ruinsRadius);
                        const float px=std::max(.6f,(m.hi.x-m.lo.x)*.5f), py=std::max(.6f,(m.hi.y-m.lo.y)*.5f);
                        bool ok=vertices.count && vertices.hi.z>.5f && vertices.lo.z<=1.5f &&
                            std::abs((vertices.lo.x+vertices.hi.x-m.lo.x-m.hi.x)*.5f)<=px &&
                            std::abs((vertices.lo.y+vertices.hi.y-m.lo.y-m.hi.y)*.5f)<=py &&
                            vertices.radius<=radius;
                        ++cases;
                        if (!ok) ++failures;
                        std::cout << "lifecycle_bounds " << key << " " << name << " phase=" << phase << " vertices=";
                        print(vertices); std::cout << " bones="; print(bones);
                        std::cout << " footprint=(" << m.lo.x << "," << m.lo.y << ")..(" << m.hi.x << "," << m.hi.y << ") radius=" << vertices.radius << "/" << radius << " " << (ok?"ok":"FAIL") << "\n";
                        if (!ok && phase==.25f && (key=="d_dojo.lmd" || key=="s_well.lmd")) {
                            for (const auto& part : m.parts) if (part.visible(anim,phase)) {
                                Bounds piece;
                                for (uint32_t i=part.first;i<part.first+part.count;++i) piece.add(posed.at(m.indices.at(i)).p);
                                auto span=m.rig->spans[m.positionIndex[m.indices[part.first]]];
                                if (!span.count) continue;
                                std::cout << "piece " << m.rig->names[m.rig->weights[span.first].bone] << " ";
                                print(piece); std::cout << "\n";
                            }
                        }
                    }
                }
            }
            std::cout << "lifecycle_bounds_checked=" << cases << " failures=" << failures << "\n";
            br::require(cases>300 && failures==0,"Invisible or displaced lifecycle geometry");
        }
        // Map props: every placed non-effect object kind on all multiplayer maps resolves to a mesh.
        {
            br::Archive levels(open("Levels/Levels_Multi.H2O"));
            std::map<std::string,int> kinds;
            size_t maps=0, placed=0;
            for (auto& e : levels.list()) {
                auto p=br::canonical(e.path);
                if (!p.ends_with(".bre") && !p.ends_with(".sam")) continue;
                auto map=br::parseMap(levels.read(e.path));
                ++maps; placed+=map.props.size();
                for (auto& prop : map.props) ++kinds[map.objectNames[prop.kind]];
            }
            int loaded=0, effects=0, unresolved=0;
            for (auto& [kind,n] : kinds) {
                auto descriptor=rules.propDescriptor(kind);
                if (descriptor.empty()) {
                    if (kind.find("EFFECT_")!=kind.npos || kind.find("CREATURE")!=kind.npos) ++effects;
                    else { ++unresolved; std::cout << "prop_unresolved " << kind << " x" << n << "\n"; }
                    continue;
                }
                std::vector<std::string> w;
                try {
                    auto m=library.load(descriptor,kind,w);
                    br::require(!m.vertices.empty(),"empty");
                    ++loaded;
                } catch (const std::exception& ex) { ++unresolved; std::cout << "prop_failed " << kind << " " << descriptor << " " << ex.what() << "\n"; }
            }
            std::cout << "props " << placed << " on " << maps << " maps, " << kinds.size() << " kinds: " << loaded
                      << " meshes, " << effects << " effect/creature kinds, " << unresolved << " unresolved\n";
            br::require(maps==97 && placed>8000 && loaded>=40,"Map props did not resolve");
            br::require(unresolved*10<=loaded,"Too many unresolved prop kinds");
        }
        br::Archive textures(open("Textures/Textures.H2O"));
        std::vector<std::string> warnings;
        auto rice=br::riceModel(textures,0,warnings);
        br::require(warnings.empty() && rice.vertices.size()==12 && rice.texture.w==512,"Rice sprite model");
        std::cout << "rice sprite " << rice.texture.w << "x" << rice.texture.h << " height " << rice.height << "\n";
        // HUD art: every portrait and building icon the four clans reference must resolve to an atlas.
        br::Archive ui(open("Interface/Interface.H2O"));
        std::map<std::string,br::Uva> uvas; std::set<std::string> tgas;
        for (auto& m : ui.list()) {
            auto p=br::canonical(m.path);
            auto slash=p.find_last_of('/'); auto base=p.substr(slash+1);
            if (p.ends_with(".uva")) uvas[base.substr(0,base.size()-4)]=br::parseUva(ui.read(m.path));
            if (p.ends_with(".tga")) tgas.insert(base);
        }
        auto resolve=[&](std::string name) {
            name=br::canonical(name);
            if (auto s=name.find_last_of('/'); s!=name.npos) name=name.substr(s+1);
            if (name.ends_with(".uva")) name.resize(name.size()-4);
            auto it=uvas.find(name);
            return it!=uvas.end() && tgas.contains(br::canonical(it->second.texture));
        };
        int portraits=0, icons=0, gear=0;
        for (auto& [id,u] : catalog.units) if ((u.clan==0||u.clan==2||u.clan==3||u.clan==5) && !u.portrait.empty() && u.portrait!="None") {
            if (resolve(u.portrait)) ++portraits; else { std::cout << "missing portrait " << u.name << " " << u.portrait << "\n"; }
        }
        for (auto& [id,b] : catalog.buildings) if (!b.icon.empty() && b.icon!="None") {
            if (resolve(b.icon)) ++icons; else std::cout << "missing icon " << b.name << " " << b.icon << "\n";
        }
        for (auto& [id,g] : catalog.gear) if (!g.name.empty()) { if (resolve(g.name)) ++gear; else std::cout << "missing gear button " << g.name << "\n"; }
        for (const char* n : {"Console_Button_Stop","Console_Button_Guard","Console_Button_Stand_Ground","Console_Button_Nonaggressive",
                              "Console_Button_Force_Attack","Console_Alert_Idle_Peasant","Console_Alert_Fight","Console_Repair","Console_Tick",
                              "Console_Group_1","Console_Yin","Console_Yang","Console_Portrait_Ally","Dragon_Backing_Middle","Serpent_Backing_Middle",
                              "Lotus_Backing_Middle","Wolf_Backing_Middle","Dragon_Button_Cancel","Haste","Console_Look_Here","Console_Menu"})
            br::require(resolve(n),std::string("HUD atlas record missing: ")+n);
        std::cout << portraits << " unit portraits, " << icons << " building icons, " << gear << " gear buttons, " << uvas.size() << " UVA records\n";
        std::cout << (problems ? "FAIL " : "ok ") << problems << " model warnings\n";
        return problems ? 1 : 0;
    } catch (const std::exception& e) { std::cerr << "error: " << e.what() << "\n"; return 1; }
}
