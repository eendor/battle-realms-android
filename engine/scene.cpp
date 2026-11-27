#include "scene.hpp"
#include <set>

namespace br {
Scene loadScene(const OpenAsset& open, const std::string& mapName) {
    Scene scene;
    Archive maps(open("Levels/Levels_Multi.H2O"));
    scene.map=parseMap(maps.read(mapName));
    Archive terrain(open("Terrain/"+scene.map.tileset+"_Medium.H2O"));
    // Keep only layers used by this map. All layers use one common GPU size.
    std::set<int> used;
    for (auto t : scene.map.tiles) if (t.texture>=0) used.insert(t.texture);
    std::unordered_map<int,int> layers;
    constexpr int side=128;
    scene.tiles.push_back({side,side,Bytes(side*side*4,160)});
    for (int texture : used) {
        auto& path=scene.map.textures[texture];
        try {
            auto src=decodeTga(terrain.read(path));
            Image mip{side,side,Bytes(side*side*4)};
            for (int y=0; y<side; ++y) for (int x=0; x<side; ++x) {
                int sx = x*src.w/side, sy = y*src.h/side;
                std::memcpy(&mip.rgba[(y*side+x)*4], &src.rgba[(sy*src.w+sx)*4],4);
            }
            layers[texture]=int(scene.tiles.size());
            scene.tiles.push_back(std::move(mip));
        } catch (const std::exception& ex) {
            scene.warnings.emplace_back("terrain_texture path="+path+" reason="+ex.what());
        }
    }
    require(scene.tiles.size()>1,"Map has no usable terrain textures");
    for (auto& t : scene.map.tiles) t.texture=layers[t.texture];
    Archive models(open("Models/Models.H2O"));
    struct Example { const char* id; const char* label; bool building; Vec2 offset; };
    constexpr Example units[] = {
        {"d_peasant","Dragon Peasant",false,{0,0}},
        {"d_archer","Dragon Archer",false,{2.0f,-1.4f}},
        {"d_chemist","Dragon Chemist",false,{-.5f,2.5f}},
        {"d_dojo","Dragon Dojo",true,{-7,-5}},
        {"d_peasanthut","Dragon Peasant Hut",true,{3.2f,-6.8f}}
    };
    auto site=scene.map.villageSite();
    for (auto& u : units) {
        auto model=loadModel(models,u.id,u.label,u.building,scene.warnings);
        scene.models.push_back(std::move(model));
        scene.positions.push_back({std::clamp(site.x+u.offset.x,0.f,(scene.map.width-1)*Map::tileSize),
                                   std::clamp(site.y+u.offset.y,0.f,(scene.map.height-1)*Map::tileSize)});
    }
    return scene;
}
}
