#pragma once
#include "rules.hpp"

namespace br {
// Resolves workbook sound tables to WAV basenames inside Sound/*.H2O.
//   speech:  Data_UnitSpeechFXEvents -> Data_SpeechFXEvents -> Data_SpeechFX (SpeechFX.H2O)
//   effects: Data_WeaponSFX / Data_ClanSFX -> Data_SoundEvents -> Data_Sounds (SFX.H2O)
//   music:   Data_Music clan columns -> "<MusicName>_Normal.wav" / "_Combat.wav" (Music.H2O)
class SoundBank {
public:
    enum class Voice { Selected, Walk, Attack, Death };
    explicit SoundBank(const Rules& rules) : rules_(rules) {}
    std::string speech(int unitType,Voice voice,uint32_t roll) const;
    std::string impact(int weaponType,bool building,uint32_t roll) const;
    std::string event(int soundEvent,uint32_t roll) const;
    std::string clanEffect(int clan,const std::string& column,uint32_t roll) const;
    std::string clanSpeech(int clan,const std::string& column) const;
    std::vector<std::string> music(int clan) const;
private:
    const Rules& rules_;
    std::string speechEvent(int id,uint32_t roll) const;
};
}
