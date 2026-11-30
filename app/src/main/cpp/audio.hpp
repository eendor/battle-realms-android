#pragma once
#include "scene.hpp"
#include "sound.hpp"
#include "audio_stream.hpp"
#include <SDL.h>
#include <map>
#include <memory>

namespace br {
// Native mixer on SDL's Android backend (AAudio / OpenSL ES). Clips stay in the
// user's Sound/*.H2O archives and are decoded (Microsoft ADPCM) on first use.
class Audio {
public:
    enum class AbilityCue : uint8_t { Cast, Heal, Cleanse, Disarm, Link, Steal, Sacrifice, Raise, Sweep, Expire, Contagion, Companion, Feral, Armor, Blessing, Warning, Count };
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
    void stopDialogue();
    void pause(bool paused);
    void pump();
    void setVolumes(const std::array<float,4>& volume);
    void reportHealth();
    int played() const { return played_; }
    int decoded() const { return decoded_; }
    const std::vector<std::string>& warnings() const { return warnings_; }
private:
    using Clip=std::shared_ptr<const std::vector<int16_t>>;  // 44.1 kHz stereo
    struct Voice { Clip clip; size_t at{}; float gain{1}; bool loop{}, speech{}, music{}, dialogue{}; };
    struct Library { std::shared_ptr<Archive> archive; std::map<std::string,std::string> names; std::string id; };
    struct StreamVoice {
        std::unique_ptr<WaveStream> decoder;
        std::array<int16_t,65536> pcm{};
        size_t head{}, count{};
        float gain{1.f};
        bool loop{}, done{};
        bool next(int16_t& sample) {
            if (!count) return false;
            sample=pcm[head]; head=(head+1)%pcm.size(); --count; return true;
        }
    };
    SoundBank bank_;
    SDL_AudioDeviceID device_{};
    Library sfx_, speech_, music_;
    std::map<std::string,Clip> cache_;
    std::array<Clip,size_t(AbilityCue::Count)> abilityCues_{};
    size_t cachedSamples_{};
    std::vector<Voice> voices_;
    std::unique_ptr<StreamVoice> musicStream_, dialogueStream_;
    std::array<float,4> volume_{1,1,1,1};
    float limiterGain_{1.f};
    uint64_t musicSamples_{}, dialogueSamples_{}, underruns_{}, streamErrors_{};
    std::string track_;
    int played_{}, decoded_{};
    uint32_t roll_{12345};
    // Diagnostics may be produced long after the constructor has returned.
    std::vector<std::string> warnings_;
    void warn(std::string message);
    uint32_t next() { roll_=roll_*1664525u+1013904223u; return roll_>>8; }
    Clip load(Library& lib,const std::string& name,bool keep=true);
    bool stream(Library& lib,const std::string& name,float gain,bool loop,bool music);
    void play(Clip clip,float gain,bool loop,bool speech,bool music,bool dialogue=false);
    static void mix(void* self,Uint8* out,int bytes);
};
}
