#include "audio.hpp"
#include "audio_mix.hpp"
#include "platform.hpp"
#include <limits>

namespace br {
namespace {
constexpr int rate=44100;
constexpr size_t cacheLimit=24u<<20;  // samples of decoded effects kept (about 48 MB)
}

Audio::Audio(const Rules& rules,const OpenAsset& open)
    : bank_(rules) {
    auto index=[&](const char* path) {
        Library lib;
        lib.id=canonical(path);
        try {
            lib.archive=std::make_shared<Archive>(open(path));
            for (auto& m : lib.archive->list()) {
                auto c=canonical(m.path);
                lib.names.emplace(c.substr(c.find_last_of('/')+1),m.path);
            }
        } catch (const std::exception& e) { warn(std::string("audio_archive path=")+path+" reason="+e.what()); }
        return lib;
    };
    sfx_=index("Sound/SFX.H2O"); speech_=index("Sound/SpeechFX.H2O"); music_=index("Sound/Music.H2O");
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)!=0) { warn(std::string("audio_init ")+SDL_GetError()); return; }
    SDL_AudioSpec want{}, have{};
    want.freq=rate; want.format=AUDIO_S16SYS; want.channels=2; want.samples=1024;
    want.callback=&Audio::mix; want.userdata=this;
    device_=SDL_OpenAudioDevice(nullptr,0,&want,&have,0);
    if (!device_) { warn(std::string("audio_device ")+SDL_GetError()); return; }
    voices_.reserve(24);
    SDL_PauseAudioDevice(device_,0);
}

Audio::~Audio() {
    if (device_) SDL_CloseAudioDevice(device_);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void Audio::warn(std::string message) {
    if (std::find(warnings_.begin(),warnings_.end(),message)==warnings_.end())
        warnings_.push_back(std::move(message));
}

Audio::Clip Audio::load(Library& lib,const std::string& name,bool keep) {
    if (name.empty() || !lib.archive) return {};
    auto key=audioCacheKey(lib.id,name);
    if (auto it=cache_.find(key); it!=cache_.end()) return it->second;
    auto member=lib.names.find(name);
    if (member==lib.names.end()) { warn("audio_missing "+name); return {}; }
    try {
        auto bytes=lib.archive->read(member->second);
        constexpr size_t maxLen=std::numeric_limits<int>::max();
        if (bytes.empty() || bytes.size()>maxLen) { warn("audio_clip_size "+name); return {}; }
        SDL_AudioSpec spec{};
        Uint8* raw=nullptr; Uint32 length=0;
        auto* rw=SDL_RWFromConstMem(bytes.data(),int(bytes.size()));
        if (!rw || !SDL_LoadWAV_RW(rw,1,&spec,&raw,&length)) {
            warn("audio_decode "+name+" "+SDL_GetError()); return {};
        }
        std::unique_ptr<Uint8,decltype(&SDL_FreeWAV)> wav(raw,SDL_FreeWAV);
        SDL_AudioCVT cvt{};
        if (!raw || !length || length>maxLen ||
            SDL_BuildAudioCVT(&cvt,spec.format,spec.channels,spec.freq,AUDIO_S16SYS,2,rate)<0 ||
            cvt.len_mult<1 || size_t(length)>maxLen/size_t(cvt.len_mult)) {
            warn("audio_convert_size "+name); return {};
        }
        std::vector<Uint8> work(size_t(length)*cvt.len_mult);
        std::memcpy(work.data(),raw,length);
        wav.reset();
        cvt.buf=work.data(); cvt.len=int(length);
        if (cvt.needed && SDL_ConvertAudio(&cvt)!=0) { warn("audio_convert "+name); return {}; }
        size_t out=cvt.needed ? size_t(cvt.len_cvt) : length;
        if (!out || out>work.size() || out%4) { warn("audio_pcm_size "+name); return {}; }
        auto pcm=std::make_shared<std::vector<int16_t>>(out/2);
        ++decoded_;
        std::memcpy(pcm->data(),work.data(),pcm->size()*2);
        if (keep && pcm->size()<=cacheLimit) {
            if (cachedSamples_+pcm->size()>cacheLimit) { cache_.clear(); cachedSamples_=0; }
            cache_.emplace(key,pcm); cachedSamples_+=pcm->size();
        }
        return pcm;
    } catch (const std::exception& e) { warn("audio_read "+name+" "+e.what()); return {}; }
}

void Audio::play(Clip clip,float gain,bool loop,bool speech,bool music,bool dialogue) {
    if (!clip || clip->empty() || !device_ || !std::isfinite(gain)) return;
    SDL_LockAudioDevice(device_);
    struct Unlock { SDL_AudioDeviceID device; ~Unlock() { SDL_UnlockAudioDevice(device); } } unlock{device_};
    if (speech) std::erase_if(voices_,[&](auto& v){ return v.speech && v.dialogue==dialogue; });  // one reply per bus
    if (music) { std::erase_if(voices_,[](auto& v){ return v.music; }); musicStream_.reset(); }
    if (voices_.size()>=24) voices_.erase(voices_.begin()+(voices_.front().music ? 1 : 0));
    voices_.push_back({std::move(clip),0,gain,loop,speech,music,dialogue});
    ++played_;
}

void Audio::mix(void* self,Uint8* out,int bytes) {
    if (!self || !out || bytes<=0) return;
    auto& a=*static_cast<Audio*>(self);
    auto* dst=reinterpret_cast<int16_t*>(out);
    size_t n=size_t(bytes)/2;
    std::array<float,2048> acc{};
    // SDL can request a different callback size. Mix in bounded chunks rather
    // than allocating or reading an empty looping clip on the audio thread.
    for (size_t offset=0;offset<n;) {
        size_t count=std::min(acc.size(),n-offset);
        std::fill_n(acc.begin(),count,0.f);
        bool speaking=(a.dialogueStream_ && a.dialogueStream_->count>0) ||
            std::any_of(a.voices_.begin(),a.voices_.end(),[](const auto& v){return v.dialogue && v.clip && v.at<v.clip->size();});
        for (auto& v : a.voices_) {
            if (!v.clip || v.clip->empty()) continue;
            int16_t sample{};
            for (size_t i=0;i<count && nextPcmSample(*v.clip,v.at,v.loop,sample);++i)
                acc[i]+=sample*v.gain*a.volume_[0]*a.volume_[v.music?2:v.dialogue?3:1]*(v.music && speaking ? .4f : 1.f);
        }
        auto streamMix=[&](auto& s,float duck,int bus,uint64_t& mixed) {
            if (!s) return;
            int16_t sample{};
            size_t i=0;
            for (;i<count && s->next(sample);++i) acc[i]+=sample*s->gain*duck*a.volume_[0]*a.volume_[bus];
            mixed+=i;
            if (i<count && !s->done) ++a.underruns_;
        };
        streamMix(a.musicStream_,speaking ? .4f : 1.f,2,a.musicSamples_);
        streamMix(a.dialogueStream_,1.f,3,a.dialogueSamples_);
        limitStereo(std::span<const float>(acc.data(),count),std::span<int16_t>(dst+offset,count),a.limiterGain_);
        offset+=count;
    }
    std::erase_if(a.voices_,[](auto& v){ return !v.clip || v.clip->empty() || (!v.loop && v.at>=v.clip->size()); });
    if (bytes%2) out[bytes-1]=0;
}

bool Audio::stream(Library& lib,const std::string& name,float gain,bool loop,bool music) {
    if (!device_ || !lib.archive || name.empty()) return false;
    auto it=lib.names.find(name);
    if (it==lib.names.end()) return false;
    try {
        auto archive=lib.archive; auto path=it->second;
        const auto& member=archive->member(path);
        WaveStream::Source source;
        if (member.raw==member.stored) {
            archive->verifyStream(path);
            source=[archive,path](uint64_t at,size_t n){return archive->readSlice(path,at,n);};
        } else {
            // A compressed H2O member must be expanded as an encoded WAV first;
            // PCM decoding still happens incrementally, never as a full track.
            auto encoded=std::make_shared<Bytes>(archive->read(path));
            source=[encoded](uint64_t at,size_t n) {
                require(at<=encoded->size() && n<=encoded->size()-at && n<=65536,"Invalid encoded audio slice");
                return Bytes(encoded->begin()+size_t(at),encoded->begin()+size_t(at)+n);
            };
        }
        auto v=std::make_unique<StreamVoice>();
        v->decoder=std::make_unique<WaveStream>(std::move(source),member.raw); v->gain=gain; v->loop=loop;
        auto initial=v->decoder->read(v->pcm.size(),loop);
        if (initial.empty()) { ++streamErrors_; warn("audio_stream_empty "+name); return false; }
        std::copy(initial.begin(),initial.end(),v->pcm.begin()); v->count=initial.size();
        v->done=!loop && v->decoder->eof();
        SDL_LockAudioDevice(device_);
        if (music) {
            std::erase_if(voices_,[](auto& voice){return voice.music;});
            musicStream_=std::move(v);
        } else {
            std::erase_if(voices_,[](auto& voice){return voice.speech;});
            dialogueStream_=std::move(v);
        }
        SDL_UnlockAudioDevice(device_);
        ++decoded_; ++played_;
        logInfo("audio_streamed kind=%s member=%s direct=%d",music ? "music" : "dialogue",name.c_str(),int(member.raw==member.stored));
        return true;
    } catch (const std::exception& e) { ++streamErrors_; warn("audio_stream "+name+" "+e.what()); return false; }
}

void Audio::pump() {
    if (!device_) return;
    // Disk IO/decoding stays on the game thread. The SDL callback only consumes
    // the fixed-capacity PCM queues. Hold the lock only while copying samples.
    auto fill=[&](std::unique_ptr<StreamVoice>& v) {
        if (!v || v->done) return;
        SDL_LockAudioDevice(device_);
        size_t space=v->pcm.size()-v->count;
        SDL_UnlockAudioDevice(device_);
        if (space<8192) return;
        try {
            auto pcm=v->decoder->read(std::min<size_t>(space,32768),v->loop);
            if (pcm.empty() && v->loop) { ++streamErrors_; warn("audio_stream_loop_empty"); }
            SDL_LockAudioDevice(device_);
            size_t tail=(v->head+v->count)%v->pcm.size();
            for (int16_t s:pcm) { v->pcm[tail]=s; tail=(tail+1)%v->pcm.size(); }
            v->count+=pcm.size();
            v->done=pcm.empty() || (!v->loop && v->decoder->eof());
            SDL_UnlockAudioDevice(device_);
        } catch (const std::exception& e) {
            ++streamErrors_; warn(std::string("audio_stream_decode ")+e.what());
            SDL_LockAudioDevice(device_); v->done=true; SDL_UnlockAudioDevice(device_);
        }
    };
    fill(musicStream_); fill(dialogueStream_);
}

void Audio::music(int clan,bool combat) {
    pump();
    auto tracks=bank_.music(clan);
    if (tracks.empty()) return;
    auto name=canonical(tracks[size_t(clan)%tracks.size()]+(combat ? "_Combat.wav" : "_Normal.wav"));
    if (name==track_) return;
    track_=name;
    if (!stream(music_,name,.45f,true,true)) play(load(music_,name,false),.45f,true,false,true);
}
void Audio::speech(int unitType,SoundBank::Voice voice,float volume) {
    play(load(speech_,bank_.speech(unitType,voice,next())),volume,false,true,false);
}
void Audio::impact(int weaponType,bool building,float volume) {
    play(load(sfx_,bank_.impact(weaponType,building,next())),volume*.6f,false,false,false);
}
bool Audio::effectEvent(int id,float volume) {
    if (!device_ || id<0) return false;
    auto clip=load(sfx_,bank_.event(id,next()));
    if (!clip || clip->empty()) return false;
    play(std::move(clip),volume,false,false,false);
    return true;
}
void Audio::clanEffect(int clan,const std::string& column) {
    play(load(sfx_,bank_.clanEffect(clan,column,next())),.8f,false,false,false);
}
void Audio::clanSpeech(int clan,const std::string& column) {
    play(load(speech_,bank_.clanSpeech(clan,column)),1,false,true,false);
}
void Audio::abilityCue(AbilityCue cue) {
    const size_t index=size_t(cue);
    if (!device_ || index>=abilityCues_.size()) return;
    if (!abilityCues_[index]) {
        // Original procedural UI/world cues; no recorded sound assets shipped.
        // Each class has its own frequency contour, length and texture.
        struct Shape { float low,high,length,noise; };
        static constexpr std::array<Shape,size_t(AbilityCue::Count)> shapes{{
            {330,520,.17f,.04f}, {440,880,.24f,0}, {670,1050,.20f,.02f},
            {1000,300,.18f,.18f}, {250,500,.30f,.01f}, {920,420,.24f,.06f},
            {140,45,.36f,.65f}, {90,440,.32f,.15f}, {160,75,.42f,.55f}, {550,105,.28f,.02f},
            {190,100,.28f,.25f}, {140,320,.34f,.16f}, {110,180,.32f,.48f}, {510,220,.19f,.34f}, {390,860,.38f,.01f}
            ,{820,420,.48f,.12f}
        }};
        const auto& shape=shapes[index];
        size_t count=size_t(rate*shape.length);
        auto pcm=std::make_shared<std::vector<int16_t>>(2*count);
        uint32_t seed=0x7a19u+uint32_t(index); float phase=0;
        for (size_t i=0;i<count;++i) {
            float f=float(i)/float(count), hz=shape.low+(shape.high-shape.low)*f;
            phase+=6.2831853f*hz/rate;
            seed=1664525u*seed+1013904223u;
            float noise=(float(seed>>16)/32767.5f-1.f)*shape.noise;
            float attack=std::min(1.f,f*25.f), envelope=attack*(1-f)*(1-f);
            float sample=(std::sin(phase)*.65f+std::sin(phase*1.5f)*.2f+noise)*envelope*10000.f;
            (*pcm)[2*i]=(*pcm)[2*i+1]=int16_t(std::clamp(sample,-32768.f,32767.f));
        }
        abilityCues_[index]=std::move(pcm);
    }
    play(abilityCues_[index],.55f,false,false,false);
}
void Audio::dialogue(const OpenAsset& open,const std::string& archivePath,const std::string& wavHint) {
    if (!device_ || archivePath.empty()) return;
    try {
        Library lib;
        lib.id=canonical(archivePath);
        lib.archive=std::make_shared<Archive>(open(archivePath));
        std::string hint=canonical(wavHint), pick;
        for (const auto& m : lib.archive->list()) {
            auto c=canonical(m.path);
            if (!c.ends_with(".wav")) continue;
            lib.names.emplace(c,m.path);
            if (hint.empty() && pick.empty()) pick=c;
            if (c==hint || (!hint.ends_with(".wav") && !hint.empty() && c.find(hint)!=c.npos)) { pick=c; break; }
        }
        if (pick.empty()) { warn("dialogue_member_missing "+wavHint); return; }
        if (!pick.empty() && !stream(lib,pick,1.f,false,false)) {
            SDL_LockAudioDevice(device_);
            dialogueStream_.reset();
            SDL_UnlockAudioDevice(device_);
            play(load(lib,pick,false),1.f,false,true,false,true);
        }
    } catch (const std::exception& e) {
        warn("dialogue_audio "+archivePath+" "+e.what());
    }
}
void Audio::stopDialogue() {
    if (!device_) return;
    SDL_LockAudioDevice(device_);
    dialogueStream_.reset(); std::erase_if(voices_,[](auto& v){return v.dialogue;});
    SDL_UnlockAudioDevice(device_);
}
void Audio::pause(bool paused) { if (device_) SDL_PauseAudioDevice(device_,paused ? 1 : 0); }
void Audio::setVolumes(const std::array<float,4>& volume) {
    if (device_) SDL_LockAudioDevice(device_);
    for (size_t i=0;i<volume_.size();++i)
        if (std::isfinite(volume[i])) volume_[i]=std::clamp(volume[i],0.f,1.f);
    if (device_) SDL_UnlockAudioDevice(device_);
}
void Audio::reportHealth() {
    if (!device_) return;
    SDL_LockAudioDevice(device_);
    auto music=musicSamples_, dialogue=dialogueSamples_, underruns=underruns_;
    SDL_UnlockAudioDevice(device_);
    logInfo("audio_health music_samples=%llu dialogue_samples=%llu underruns=%llu errors=%llu",
        (unsigned long long)music,(unsigned long long)dialogue,(unsigned long long)underruns,(unsigned long long)streamErrors_);
}
}
