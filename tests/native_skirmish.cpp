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
        auto scene=br::loadScene(open,argc>2 ? argv[2] : "[ZE] Crescent Island.bre");
        br::require(scene.models.size()==5 && scene.tiles.size()>1,"Incomplete sample scene");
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
