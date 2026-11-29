#include "audio_stream.hpp"
#include <limits>

namespace br {
namespace {
uint16_t u16(View v,size_t p) {
    require(p+2<=v.size(),"Truncated WAV word");
    return uint16_t(v[p]) | uint16_t(v[p+1])<<8;
}
uint32_t u32(View v,size_t p) {
    return uint32_t(u16(v,p)) | uint32_t(u16(v,p+2))<<16;
}
bool tag(View v,const char* text) { return v.size()>=4 && std::memcmp(v.data(),text,4)==0; }
}

WaveStream::WaveStream(Source read,uint64_t size):source_(std::move(read)) {
    require(size>=12,"Truncated WAV file");
    auto header=source_(0,12);
    require(header.size()==12 && tag(header,"RIFF") && tag(View(header).subspan(8),"WAVE"),"Expected RIFF WAVE");
    uint64_t end=std::min<uint64_t>(size,uint64_t(u32(header,4))+8);
    for (uint64_t at=12;at+8<=end;) {
        auto chunk=source_(at,8);
        require(chunk.size()==8,"Truncated WAV chunk");
        uint32_t n=u32(chunk,4); require(n<=end-at-8,"WAV chunk exceeds file");
        if (tag(chunk,"fmt ")) {
            require(n>=16 && n<=4096,"Invalid WAV format size");
            auto fmt=source_(at+8,n);
            format_=u16(fmt,0); channels_=u16(fmt,2); uint32_t hz=u32(fmt,4);
            align_=u16(fmt,12); bits_=u16(fmt,14);
            require((channels_==1 || channels_==2) && hz==44100 && align_>0,"Unsupported streaming WAV rate/channels");
            if (format_==2) {
                require(bits_==4 && n>=22 && align_>=7*channels_,"Invalid MS ADPCM format");
                samplesPerBlock_=u16(fmt,18); uint16_t count=u16(fmt,20);
                require(count>0 && count<=32 && 22u+4u*count<=n,"Invalid ADPCM coefficients");
                require(samplesPerBlock_>=2 && samplesPerBlock_<=2+2*(align_-7*channels_)/channels_,"Invalid ADPCM block sample count");
                for (size_t i=0;i<count;++i) coeff_.push_back({int16_t(u16(fmt,22+4*i)),int16_t(u16(fmt,24+4*i))});
            } else require(format_==1 && bits_==16 && align_==channels_*2,"Unsupported streaming WAV encoding");
        } else if (tag(chunk,"fact") && n>=4) frameLimit_=u32(source_(at+8,4),0);
        else if (tag(chunk,"data")) { dataAt_=at+8; dataSize_=n; }
        at+=8+uint64_t(n)+(n&1);
    }
    require(format_ && align_ && dataAt_ && dataSize_>=align_,"Empty or incomplete WAV stream");
}

void WaveStream::block() {
    pending_.clear(); pendingAt_=0;
    if (cursor_>=dataSize_) return;
    if (frameLimit_ && framesDecoded_>=frameLimit_) { cursor_=dataSize_; return; }
    size_t n=size_t(std::min<uint64_t>(format_==1 ? 4096u : align_,dataSize_-cursor_));
    if (format_==1) n-=n%align_;
    if (!n) { cursor_=dataSize_; return; }
    auto bytes=source_(dataAt_+cursor_,n); cursor_+=n;
    require(bytes.size()==n,"Short WAV data read");
    auto emit=[&](int16_t left,int16_t right) {
        if (!frameLimit_ || framesDecoded_<frameLimit_) {
            pending_.push_back(left); pending_.push_back(right); ++framesDecoded_;
        }
    };
    if (format_==1) {
        for (size_t i=0;i+align_<=bytes.size();i+=align_) {
            auto left=int16_t(u16(bytes,i));
            emit(left,channels_==2 ? int16_t(u16(bytes,i+2)) : left);
        }
        return;
    }
    require(bytes.size()>=7u*channels_,"Truncated ADPCM block");
    struct Channel { int c1{},c2{},delta{},s1{},s2{}; };
    std::array<Channel,2> ch{};
    for (size_t i=0;i<channels_;++i) {
        int pred=bytes[i]; require(size_t(pred)<coeff_.size(),"Invalid ADPCM predictor");
        ch[i]={coeff_[pred][0],coeff_[pred][1],std::max(16,int(u16(bytes,channels_+2*i))),
               int16_t(u16(bytes,3*channels_+2*i)),int16_t(u16(bytes,5*channels_+2*i))};
    }
    auto frame=[&](int a,int b){ emit(int16_t(a),int16_t(channels_==2 ? b : a)); };
    frame(ch[0].s2,ch[1].s2); frame(ch[0].s1,ch[1].s1);
    static constexpr int adapt[16]={230,230,230,230,307,409,512,614,768,614,512,409,307,230,230,230};
    auto sample=[&](Channel& c,int code) {
        int nibble=code>=8 ? code-16 : code;
        int64_t estimate=(int64_t(c.s1)*c.c1+int64_t(c.s2)*c.c2)/256+int64_t(nibble)*c.delta;
        int value=int(std::clamp<int64_t>(estimate,-32768,32767));
        c.s2=c.s1; c.s1=value; c.delta=int(std::clamp<int64_t>(int64_t(c.delta)*adapt[code]/256,16,1<<20));
        return value;
    };
    size_t count=2;
    for (size_t i=7*channels_;i<bytes.size() && count<samplesPerBlock_;++i) {
        int a=sample(ch[0],bytes[i]>>4);
        if (channels_==2) { frame(a,sample(ch[1],bytes[i]&15)); ++count; }
        else { frame(a,a); ++count; if (count<samplesPerBlock_) { a=sample(ch[0],bytes[i]&15); frame(a,a); ++count; } }
    }
    if (frameLimit_ && framesDecoded_>=frameLimit_) cursor_=dataSize_;
}

std::vector<int16_t> WaveStream::read(size_t maxSamples,bool loop) {
    maxSamples=std::min<size_t>(maxSamples&~size_t(1),65536);
    std::vector<int16_t> out; out.reserve(maxSamples);
    while (out.size()<maxSamples) {
        if (pendingAt_>=pending_.size()) {
            if (cursor_>=dataSize_) {
                if (!loop) break;
                cursor_=0; framesDecoded_=0;
            }
            block();
            if (pending_.empty()) break;
        }
        size_t n=std::min(maxSamples-out.size(),pending_.size()-pendingAt_);
        out.insert(out.end(),pending_.begin()+pendingAt_,pending_.begin()+pendingAt_+n); pendingAt_+=n;
    }
    return out;
}
}
