#include "interface.hpp"

namespace br {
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
