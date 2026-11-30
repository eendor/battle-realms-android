#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <algorithm>
#include <cmath>
#include <string>

namespace br {
inline std::string audioCacheKey(const std::string& archive,const std::string& member) {
    return archive+"\n"+member;
}
// Stereo-linked peak limiter: preserve channel balance under crowded combat
// rather than independently hard-clipping left and right. Attack is immediate;
// slowly restore headroom to avoid discontinuities between samples.
inline void limitStereo(std::span<const float> input,std::span<int16_t> output,float& gain) {
    size_t n=std::min(input.size(),output.size());
    for (size_t i=0;i<n;i+=2) {
        float l=std::isfinite(input[i]) ? input[i] : 0.f;
        float r=i+1<n && std::isfinite(input[i+1]) ? input[i+1] : 0.f;
        float peak=std::max(std::abs(l),std::abs(r));
        float target=peak>31000.f ? 31000.f/peak : 1.f;
        gain=target<gain ? target : gain+(target-gain)*.002f;
        output[i]=int16_t(std::clamp(l*gain,-31000.f,31000.f));
        if (i+1<n) output[i+1]=int16_t(std::clamp(r*gain,-31000.f,31000.f));
    }
}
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
