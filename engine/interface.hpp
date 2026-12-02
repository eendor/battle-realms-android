#pragma once
// Liquid UVA atlas records (Interface.H2O, Textures.H2O) and the rice crop
// sprite model built from Textures/World/Rice.UVA, as the game does.
#include "scene.hpp"
#include <map>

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
// Uniform looping timeline for validated cells; unknown original playback
// modes are not interpreted. Avoid integer overflow on very long sessions.
inline size_t sequenceFrameIndex(size_t count,float interval,float seconds,uint32_t phase=0) {
    if (!count) return 0;
    size_t i=phase%count;
    if (std::isfinite(seconds) && seconds>0 && std::isfinite(interval) && interval>0)
        i=(i+size_t(std::fmod(std::floor(double(seconds)/interval),double(count))))%count;
    return i;
}
// Layout proven against tools/interface_assets.py: version, frame count, columns,
// 16 version-dependent bytes, interval, u, v, width, height, mode, then the
// atlas name (version >= 2) and a trailing count (version >= 3).
Uva parseUva(View bytes);

// Version 15/4 LFX sprite-layer records, resolved from the user's archives.
// The binary emitter's remaining numeric channels are not interpreted here.
struct Lfx {
    uint32_t version{}, revision{};
    std::vector<std::string> spriteLayers;
    size_t emitters{};
};
Lfx parseLfx(View bytes);
// Independently authored emitter controls. The numeric channels of the
// proprietary LFX binary are not interpreted as these values.
struct EmitterSpec {
    float rate{3}, lifetime{.8f}, speed{.5f}, gravity{0};
    float startScale{.8f}, endScale{1.2f}, startAlpha{1}, endAlpha{0};
};
struct ParticleSample { Vec3 offset; float age{}, scale{1}, alpha{1}; uint32_t phase{}; };
std::vector<ParticleSample> sampleEmitter(const EmitterSpec& spec,float age,uint32_t seed,size_t limit=4);
struct WorldSprite {
    Uva atlas;
    std::shared_ptr<const Image> image;
    std::vector<uint32_t> frames;
    std::array<float,4> frame(float seconds,uint32_t phase=0) const;
};
class EffectLibrary {
public:
    EffectLibrary(File effects,File textures);
    explicit EffectLibrary(const OpenAsset& open);
    const std::vector<const WorldSprite*>& effect(const std::string& descriptor);
    const WorldSprite* sprite(const std::string& name);
    // A declared material texture without a UVA record is a valid single-cell sprite.
    const WorldSprite* material(const std::string& name);
    std::vector<std::string> warnings;
private:
    struct Location { int archive; std::string path; };
    std::vector<Archive> archives_;
    std::map<std::string,Location> members_;
    std::map<std::pair<int,std::string>,const Location*> basenames_;
    std::map<std::string,WorldSprite> sprites_;
    std::map<std::string,std::shared_ptr<const Image>> images_;
    std::map<std::string,std::vector<const WorldSprite*>> effects_;
    const Location* locate(const std::string& key,int preferred=-1) const;
    void index(File file);
};

// Crossed alpha-tested quads textured with one Rice.UVA growth frame.
Model riceModel(Archive& textures,uint32_t frame,std::vector<std::string>& warnings);
}
