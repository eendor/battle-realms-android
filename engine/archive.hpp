#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace br {
using Bytes = std::vector<uint8_t>;
using View = std::span<const uint8_t>;
using File = std::unique_ptr<std::FILE, decltype(&std::fclose)>;

inline void require(bool valid, const std::string& message) {
    if (!valid) throw std::runtime_error(message);
}

class Reader {
public:
    explicit Reader(View data) : data_(data) {}
    size_t left() const { return data_.size(); }
    View take(size_t n) {
        require(n <= left(), "Truncated asset field");
        auto value = data_.first(n);
        data_ = data_.subspan(n);
        return value;
    }
    template<class T> T get() {
        static_assert(std::endian::native == std::endian::little);
        T v;
        std::memcpy(&v, take(sizeof(T)).data(), sizeof(T));
        return v;
    }
    std::string string();
private:
    View data_;
};

struct Member {
    std::string path;
    uint64_t offset;
    uint32_t stored, raw, crc;
    bool framed;
};

std::string canonical(std::string path);
std::vector<std::string> stringTable(View bytes);
Bytes decodeBlock(Reader& r);

class Archive {
public:
    explicit Archive(File file);
    const std::vector<Member>& list() const { return entries_; }
    Bytes read(const std::string& name);
    const Member& member(const std::string& name) const;
    void verifyStream(const std::string& name);
    Bytes readSlice(const std::string& name,uint64_t offset,size_t size);
private:
    File file_;
    uint64_t length_;
    Bytes range(uint64_t offset, size_t n);
    std::vector<Member> entries_;
    std::unordered_map<std::string, size_t> lookup_;
    std::unordered_map<std::string,bool> verifiedStreams_;
};
}
