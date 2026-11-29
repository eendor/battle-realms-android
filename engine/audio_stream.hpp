#pragma once
#include "archive.hpp"
#include <functional>

namespace br {
// Independent WAV block decoder. Reads at most one bounded compressed block
// at a time; produces interleaved stereo PCM at 44.1 kHz.
class WaveStream {
public:
    using Source=std::function<Bytes(uint64_t,size_t)>;
    WaveStream(Source read,uint64_t size);
    std::vector<int16_t> read(size_t maxSamples,bool loop=false);
    bool eof() const { return cursor_>=dataSize_ && pendingAt_>=pending_.size(); }
private:
    Source source_;
    uint64_t dataAt_{}, dataSize_{}, cursor_{};
    uint16_t format_{}, channels_{}, align_{}, bits_{}, samplesPerBlock_{};
    std::vector<std::array<int16_t,2>> coeff_;
    std::vector<int16_t> pending_;
    size_t pendingAt_{};
    uint64_t frameLimit_{}, framesDecoded_{};
    void block();
};
}
