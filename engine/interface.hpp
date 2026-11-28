#pragma once
// Liquid UVA atlas records (Interface.H2O, Textures.H2O) and the rice crop
// sprite model built from Textures/World/Rice.UVA, as the game does.
#include "scene.hpp"

namespace br {
struct Uva {
    uint32_t version{}, frames{1}, columns{1}, mode{};
    float interval{}, u{}, v{}, w{1}, h{1};
    std::string texture;  // atlas file name inside the archive's texture folder
    // Frame rectangle in normalized texture coordinates (frames run left to right, then down).
    std::array<float,4> frame(uint32_t index) const {
        uint32_t i=frames ? index%frames : 0, cols=std::max(1u,columns);
        float x=u+w*float(i%cols), y=v+h*float(i/cols);
        return {x,y,x+w,y+h};
    }
};
// Layout proven against tools/interface_assets.py: version, frame count, columns,
// 16 version-dependent bytes, interval, u, v, width, height, mode, then the
// atlas name (version >= 2) and a trailing count (version >= 3).
Uva parseUva(View bytes);

// Crossed alpha-tested quads textured with one Rice.UVA growth frame.
Model riceModel(Archive& textures,uint32_t frame,std::vector<std::string>& warnings);
}
