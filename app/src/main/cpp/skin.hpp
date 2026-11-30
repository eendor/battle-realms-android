#pragma once
// HUD art from the player's installed Interface/Interface.H2O, addressed by the
// game's own UVA record names (Data_Units UnitPortrait, Data_Buildings
// BuildingPortrait, Data_BattleGear ButtonUVA and the Console_* records).
// Nothing is bundled in the APK; a missing record yields an empty Sprite and
// the HUD falls back to a text label.
#include "canvas.hpp"
#include "interface.hpp"
#include <map>
#include <memory>

namespace br {
struct Sprite {
    GLuint tex{}; Uv uv{0,0,1,1}; float w{}, h{};   // w,h: region size in atlas pixels
    explicit operator bool() const { return tex!=0; }
};
struct SpriteSequence {
    std::vector<Sprite> frames;
    float interval{};
    Sprite sample(float seconds,uint32_t phase=0) const {
        return frames.empty()?Sprite{}:frames[sequenceFrameIndex(frames.size(),interval,seconds,phase)];
    }
};
// Orthographic presentation of a local textured planar mesh (X/Z plane).
struct PlaneMesh {
    GLuint tex{};
    std::vector<Vertex> vertices;
    std::vector<uint16_t> indices;
    float radius{};
    explicit operator bool() const { return tex && radius>0 && !indices.empty(); }
};
class Skin {
public:
    Skin(File archive,Canvas& canvas,int clan);
    // UVA record by name; folder prefixes, case and the .uva extension are ignored.
    Sprite get(const std::string& name,uint32_t frame=0);
    SpriteSequence sequence(const std::string& name);
    SpriteSequence sequence(const WorldSprite& asset);
    PlaneMesh plane(const std::string& descriptor);
    // Clan record: "Button_Cancel" -> Dragon_Button_Cancel for the player's clan.
    Sprite clan(const std::string& suffix) { return get(clanName_+"_"+suffix); }
    // A pixel rectangle on a named atlas (for regions of the console backings that have no record).
    Sprite crop(const std::string& texture,float x,float y,float w,float h);
    const std::string& clanName() const { return clanName_; }
    char letter() const { return letter_; }
    std::vector<std::string> warnings;
private:
    struct Tex { GLuint id{}; int w{}, h{}; bool tried{}; };
    std::unique_ptr<Archive> archive_;
    Canvas& canvas_;
    std::map<std::string,std::string> uvaPath_, tgaPath_;   // canonical stem -> member
    std::map<std::string,Uva> uvas_;
    std::map<std::string,Tex> textures_;
    std::string clanName_; char letter_;
    Tex* texture(const std::string& name);
};
std::string stemOf(const std::string& path);
}
