#include "scene.hpp"
#include <filesystem>
#include <iostream>

int main(int argc,char** argv) {
    if (argc<2) return 2;
    try {
        std::filesystem::path root(argv[1]);
        auto open=[&](const std::string& name) {
            return br::File(std::fopen((root/name).string().c_str(),"rb"),std::fclose);
        };
        if (argc>2 && std::string_view(argv[2])=="--verify-multiplayer") {
            br::Archive maps(open("Levels/Levels_Multi.H2O"));
            size_t starts=0,plants=0;
            for (const auto& entry : maps.list()) {
                auto map=br::parseMap(maps.read(entry.path));
                br::require(!map.starts.empty(),"Missing starts in "+entry.path);
                br::require(!map.rice.empty(),"Missing rice in "+entry.path);
                plants+=map.rice.size();
                for (int y=0; y+2<map.height; y+=2) for (int x=0; x+2<map.width; x+=2) {
                    auto first=map.terrainUV(x,y,0);
                    auto last=map.terrainUV(x+1,y+1,3);
                    auto topRight=map.terrainUV(x+1,y,0), bottomLeft=map.terrainUV(x,y+1,0);
                    br::require(first.z==map.at(x,y).texture && last.z==first.z &&
                                topRight.z==first.z && bottomLeft.z==first.z &&
                                first.x==0 && first.y==1 && last.x==1 && last.y==0 &&
                                topRight.x==.5f && bottomLeft.y==.5f,"Inconsistent terrain UV in "+entry.path);
                }
                for (const auto& start : map.starts) {
                    auto p=start.p;
                    br::require(std::abs(p.z-map.floor(p.x,p.y)-.5f)<.0001f,
                                "Terrain scale or diagonal mismatch in "+entry.path);
                }
                starts+=map.starts.size();
            }
            std::cout << maps.list().size() << " multiplayer maps, " << starts << " authored starts, "
                      << plants << " rice placements\n";
            return 0;
        }
        auto scene=br::loadScene(open,argc>2 ? argv[2] : "[ZE] Crescent Island.bre");
        br::require(scene.models.size()==5 && scene.tiles.size()>1,"Incomplete sample scene");
        br::require(std::count_if(scene.models.begin(),scene.models.end(),[](const auto& m){return m.rig.has_value();})==3,
                    "Expected three animated units");
        br::require(!scene.map.starts.empty(),"Missing authored team starts");
        for (auto start : scene.map.starts)
            br::require(std::abs(start.p.z-scene.map.floor(start.p.x,start.p.y)-.5f)<.0001f,
                        "Start marker does not match terrain scale or triangulation");
        for (auto& m : scene.models) {
            std::cout << m.label << "  " << m.indices.size()/3 << " triangles";
            if (m.rig) {
                for (bool walk : {false,true}) {
                    std::vector<br::Vertex> a,b;
                    m.sample(.04f,walk,a); m.sample(.55f,walk,b);
                    float motion=0;
                    for (size_t i=0;i<a.size();++i) {
                        auto d=a[i].p-b[i].p;
                        br::require(std::isfinite(br::dot(d,d)),"Nonfinite animation");
                        motion=std::max(motion,br::dot(d,d));
                    }
                    br::require(motion>.000001f,"Animation did not move");
                    if (!walk && m.rig->idle.duration>1.5f) {
                        m.sample(m.rig->idle.duration*.7f,false,a);
                        m.sample(m.rig->idle.duration*.86f,false,b);
                        float shift=0;
                        for (size_t i=0;i<a.size();++i) {
                            auto d=a[i].p-b[i].p;
                            shift=std::max(shift,br::dot(d,d));
                        }
                        br::require(shift>.000001f,"Idle held its last key early");
                    }
                }
                std::cout << "  idle/walk";
            }
            std::cout << '\n';
        }
        std::cout << scene.map.name << "  " << scene.map.width << " x " << scene.map.height
                  << "  terrain layers " << scene.tiles.size() << '\n';
        for (auto& w : scene.warnings) std::cerr << w << '\n';
    } catch (const std::exception& ex) { std::cerr << ex.what() << '\n'; return 1; }
    return 0;
}
