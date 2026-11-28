#include "scene.hpp"
#include <set>

namespace br {
Bytes readAll(File& file) {
    require(bool(file),"Missing file");
    std::fseek(file.get(),0,SEEK_END);
    long size=std::ftell(file.get());
    require(size>=0 && size<=(256L<<20),"Unreadable file size");
    std::fseek(file.get(),0,SEEK_SET);
    Bytes bytes(static_cast<size_t>(size));
    require(std::fread(bytes.data(),1,bytes.size(),file.get())==bytes.size(),"Short read");
    return bytes;
}

Terrain loadTerrain(const OpenAsset& open, const std::string& mapName) {
    Terrain out;
    Archive maps(open("Levels/Levels_Multi.H2O"));
    out.map=parseMap(maps.read(mapName));
    try {
        auto tts=open("Terrain/"+out.map.tileset+".tts");
        out.map.applyTileset(readAll(tts));
    } catch (const std::exception& e) {
        out.map.composition.fill(-1);
        out.warnings.emplace_back("tileset path="+out.map.tileset+".tts reason="+e.what());
    }
    Archive terrain(open("Terrain/"+out.map.tileset+"_Medium.H2O"));
    // Keep only layers used by this map. All layers use one common GPU size.
    std::set<int> used;
    for (auto t : out.map.tiles) if (t.texture>=0) used.insert(t.texture);
    std::unordered_map<int,int> layers;
    constexpr int side=256;
    out.tiles.push_back({side,side,Bytes(side*side*4,160)});
    for (int texture : used) {
        auto& path=out.map.textures[texture];
        try {
            auto src=decodeTga(terrain.read(path));
            // Box filter (area average) to the common layer size; nearest sampling aliased badly.
            Image mip{side,side,Bytes(side*side*4)};
            for (int y=0; y<side; ++y) for (int x=0; x<side; ++x) {
                int x0=x*src.w/side, x1=std::max(x0+1,(x+1)*src.w/side);
                int y0=y*src.h/side, y1=std::max(y0+1,(y+1)*src.h/side);
                uint32_t sum[4]{}, n=0;
                for (int sy=y0; sy<y1; ++sy) for (int sx=x0; sx<x1; ++sx, ++n)
                    for (int c=0;c<4;++c) sum[c]+=src.rgba[(size_t(sy)*src.w+sx)*4+c];
                for (int c=0;c<4;++c) mip.rgba[(size_t(y)*side+x)*4+c]=uint8_t((sum[c]+n/2)/n);
            }
            layers[texture]=int(out.tiles.size());
            out.tiles.push_back(std::move(mip));
        } catch (const std::exception& ex) {
            out.warnings.emplace_back("terrain_texture path="+path+" reason="+ex.what());
        }
    }
    require(out.tiles.size()>1,"Map has no usable terrain textures");
    for (auto& t : out.map.tiles) t.texture=layers[t.texture];
    return out;
}

Scene loadScene(const OpenAsset& open, const std::string& mapName) {
    Scene scene;
    auto terrain=loadTerrain(open,mapName);
    scene.map=std::move(terrain.map); scene.tiles=std::move(terrain.tiles); scene.warnings=std::move(terrain.warnings);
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
