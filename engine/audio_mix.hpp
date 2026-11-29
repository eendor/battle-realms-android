#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

namespace br {
inline bool nextPcmSample(std::span<const int16_t> pcm,size_t& cursor,bool loop,int16_t& sample) noexcept {
    if (pcm.empty()) return false;
    if (cursor>=pcm.size()) {
        if (!loop) return false;
        cursor=0;
    }
    sample=pcm[cursor++];
    return true;
}
}
