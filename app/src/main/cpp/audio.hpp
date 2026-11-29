#pragma once
#include "scene.hpp"
#include "sound.hpp"
#include <SDL.h>
#include <map>
#include <memory>

namespace br {
// Native mixer on SDL's Android backend (AAudio / OpenSL ES). Clips stay in the
// user's Sound/*.H2O archives and are decoded (Microsoft ADPCM) on first use.
class Audio {
public:
    enum class AbilityCue : uint8_t { Cast, Heal, Cleanse, Disarm, Link, Steal, Sacrifice, Raise, Sweep, Expire, Contagion, Companion, Feral, Armor, Blessing, Count };
    Audio(const Rules& rules,const OpenAsset& open);
    ~Audio();
    Audio(const Audio&)=delete;
    Audio& operator=(const Audio&)=delete;
    bool ready() const { return device_!=0; }
    void music(int clan,bool combat);
    void speech(int unitType,SoundBank::Voice voice,float volume=1);
    void impact(int weaponType,bool building,float volume);
    bool effectEvent(int id,float volume=1.f);
    void clanEffect(int clan,const std::string& column);
    void clanSpeech(int clan,const std::string& column);
    void abilityCue(AbilityCue cue);
    void dialogue(const OpenAsset& open,const std::string& archivePath,const std::string& wavHint);
    void pause(bool paused);
    int played() const { return played_; }
    int decoded() const { return decoded_; }
    const std::vector<std::string>& warnings() const { return warnings_; }
private:
    using Clip=std::shared_ptr<const std::vector<int16_t>>;  // 44.1 kHz stereo
    struct Voice { Clip clip; size_t at{}; float gain{1}; bool loop{}, speech{}, music{}; };
    struct Library { std::unique_ptr<Archive> archive; std::map<std::string,std::string> names; };
    SoundBank bank_;
    SDL_AudioDeviceID device_{};
    Library sfx_, speech_, music_;
    std::map<std::string,Clip> cache_;
    std::array<Clip,size_t(AbilityCue::Count)> abilityCues_{};
    size_t cachedSamples_{};
    std::vector<Voice> voices_;
    std::string track_;
    int played_{}, decoded_{};
    uint32_t roll_{12345};
    // Diagnostics may be produced long after the constructor has returned.
    std::vector<std::string> warnings_;
    void warn(std::string message);
    uint32_t next() { roll_=roll_*1664525u+1013904223u; return roll_>>8; }
    Clip load(Library& lib,const std::string& name,bool keep=true);
    void play(Clip clip,float gain,bool loop,bool speech,bool music);
    static void mix(void* self,Uint8* out,int bytes);
};
}
