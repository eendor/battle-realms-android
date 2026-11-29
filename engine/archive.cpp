#include "archive.hpp"
#include <limits>

extern "C" int expand_member(unsigned char*, unsigned, unsigned char*, unsigned);
namespace br {
namespace {
constexpr size_t maxBlock = 256u << 20;

std::string utf8(View bytes) {
    require(bytes.size() % 2 == 0, "Odd UTF-16 byte count");
    std::string out;
    Reader r(bytes);
    while (r.left()) {
        uint32_t cp = r.get<uint16_t>();
        if (cp >= 0xd800 && cp <= 0xdbff) {
            uint16_t trail = r.get<uint16_t>();
            require(trail >= 0xdc00 && trail <= 0xdfff, "Invalid UTF-16 surrogate");
            cp = 0x10000 + ((cp - 0xd800) << 10) + trail - 0xdc00;
        } else {
            require(cp < 0xdc00 || cp > 0xdfff, "Unpaired UTF-16 surrogate");
        }
        if (cp < 128) out.push_back(static_cast<char>(cp));
        else {
            unsigned groups = cp < 0x800 ? 1 : cp < 0x10000 ? 2 : 3;
            out.push_back(static_cast<char>((groups == 1 ? 0xc0 : groups == 2 ? 0xe0 : 0xf0) | (cp >> (6 * groups))));
            while (groups) out.push_back(static_cast<char>(0x80 | ((cp >> (6 * --groups)) & 63)));
        }
    }
    return out;
}

uint32_t crcUpdate(uint32_t value,View bytes) {
    static const auto table = [] {
        std::array<uint32_t, 256> crc{};
        for (uint32_t i = 0; i < crc.size(); ++i) {
            uint32_t x = i;
            for (int j = 0; j < 8; ++j) x = (x >> 1) ^ (0xedb88320u & (0u - (x & 1u)));
            crc[i] = x;
        }
        return crc;
    }();
    for (auto byte : bytes) value = table[(value ^ byte) & 255] ^ (value >> 8);
    return value;
}
uint32_t checksum(View bytes) { return ~crcUpdate(~0u,bytes); }
}

std::string Reader::string() {
    auto tag = get<uint8_t>();
    if (tag == 1) return {};
    require(tag == 0, "Unknown wide string tag");
    auto count = get<uint32_t>();
    if (!count) return {};
    auto raw = take(size_t(count) * 2);
    require(raw[raw.size()-2] == 0 && raw.back() == 0, "Missing wide string terminator");
    return utf8(raw.first(raw.size()-2));
}

std::string canonical(std::string path) {
    for (char& c : path) {
        if (c == '\\') c = '/';
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    }
    return path;
}

std::vector<std::string> stringTable(View bytes) {
    Reader r(bytes);
    auto count = r.get<uint32_t>();
    require(r.get<uint32_t>() == bytes.size() && count <= r.left()/2, "Invalid string table");
    std::vector<std::string> out;
    auto chars = r.take(r.left());
    size_t start = 0;
    for (size_t i = 0; i + 1 < chars.size(); i += 2) {
        if (!chars[i] && !chars[i+1]) {
            out.push_back(utf8(chars.subspan(start, i-start)));
            start = i+2;
        }
    }
    require(start == chars.size() && out.size() == count, "Invalid string table entries");
    return out;
}

Bytes decodeBlock(Reader& r) {
    uint32_t stored = r.get<uint32_t>(), raw = r.get<uint32_t>(), crc = r.get<uint32_t>();
    require(raw <= maxBlock && stored <= maxBlock, "Archive block exceeds memory limit");
    auto input = r.take(stored);
    Bytes result(raw);
    if (raw == stored) std::copy(input.begin(), input.end(), result.begin());
    else require(expand_member(const_cast<uint8_t*>(input.data()), stored, result.data(), raw), "Invalid DCL block");
    require(checksum(result) == crc, "Decoded block checksum mismatch");
    return result;
}

Bytes Archive::range(uint64_t offset, size_t n) {
    require(offset <= length_ && n <= length_-offset && n <= maxBlock + 12, "Invalid archive range");
#ifdef _WIN32
    require(_fseeki64(file_.get(), offset, SEEK_SET) == 0, "Archive seek failed");
#else
    require(fseeko(file_.get(), static_cast<off_t>(offset), SEEK_SET) == 0, "Archive seek failed");
#endif
    Bytes result(n);
    require(std::fread(result.data(), 1, n, file_.get()) == n, "Short archive read");
    return result;
}

Archive::Archive(File file) : file_(std::move(file)) {
    require(bool(file_), "Asset provider returned no file");
#ifdef _WIN32
    require(_fseeki64(file_.get(), 0, SEEK_END) == 0, "Archive must be seekable");
    auto length = _ftelli64(file_.get());
#else
    require(fseeko(file_.get(), 0, SEEK_END) == 0, "Archive must be seekable");
    auto length = ftello(file_.get());
#endif
    require(length >= 513, "Incomplete archive");
    length_ = length;
    auto header = range(0, 513);
    Reader h(header);
    auto banner = h.take(481);
    require(banner.back() == 26 && h.get<uint32_t>() == 7, "Expected an H2O v7 archive");
    auto count = h.get<uint32_t>();
    require(count <= 1000000, "Oversized archive index");
    auto records = range(513, size_t(count)*40);
    uint64_t pos = 513 + size_t(count)*80;
    auto nextTable = [&] {
        auto head = range(pos, 12);
        Reader len(head);
        size_t bytes = size_t(len.get<uint32_t>()) + 12;
        auto frame = range(pos, bytes);
        pos += bytes;
        Reader in(frame);
        return decodeBlock(in);
    };
    auto dirsData = nextTable();
    require(dirsData == nextTable(), "Inconsistent directory indexes");
    auto namesData = nextTable();
    require(namesData == nextTable(), "Inconsistent filename indexes");
    auto dirs = stringTable(dirsData), names = stringTable(namesData);
    auto dirCounts = range(pos, 8);
    Reader dc(dirCounts);
    require(dc.get<uint32_t>() == dirs.size() && dc.get<uint32_t>() == dirs.size(), "Invalid directory count");
    uint64_t dataStart = pos + 8 + dirs.size()*8;
    Reader r(records);
    for (uint32_t i = 0; i < count; ++i) {
        auto flag = r.get<uint32_t>();
        auto dir = r.get<int32_t>();
        auto name = r.get<uint32_t>();
        auto raw = r.get<uint32_t>(), stored = r.get<uint32_t>();
        r.take(4);
        auto offset = r.get<uint64_t>();
        auto crc = r.get<uint32_t>();
        r.take(4);
        require(flag <= 1 && dir >= -1 && (dir == -1 || size_t(dir) < dirs.size()) && name < names.size(), "Invalid H2O member");
        require(offset >= dataStart && offset <= length_ && uint64_t(stored)+12*flag <= length_-offset, "Member outside H2O file");
        auto path = dir < 0 ? names[name] : dirs[dir] + "/" + names[name];
        lookup_.emplace(canonical(path), entries_.size());
        entries_.push_back({std::move(path), offset, stored, raw, crc, flag != 0});
    }
}

const Member& Archive::member(const std::string& name) const {
    auto found = lookup_.find(canonical(name));
    require(found != lookup_.end(), "Missing archive member: " + name);
    require(found->second < entries_.size(), "Archive member index out of range: " + name);
    return entries_[found->second];
}

void Archive::verifyStream(const std::string& name) {
    auto key=canonical(name);
    if (verifiedStreams_.contains(key)) return;
    const auto& e=member(name);
    require(e.raw==e.stored,"Compressed archive member is not directly seekable");
    uint64_t base=e.offset+(e.framed ? 12 : 0);
    if (e.framed) {
        auto header=range(e.offset,12); Reader h(header);
        require(h.get<uint32_t>()==e.stored && h.get<uint32_t>()==e.raw && h.get<uint32_t>()==e.crc,
                "Inconsistent stream member header");
    }
    uint32_t crc=~0u;
    for (uint64_t at=0;at<e.raw;) {
        size_t n=size_t(std::min<uint64_t>(65536,e.raw-at));
        auto data=range(base+at,n); crc=crcUpdate(crc,data); at+=n;
    }
    require(~crc==e.crc,"Stream member checksum mismatch");
    verifiedStreams_.emplace(key,true);
}

Bytes Archive::readSlice(const std::string& name,uint64_t offset,size_t size) {
    const auto& e=member(name);
    require(offset<=e.raw && size<=e.raw-offset && size<=65536,"Invalid stream member slice");
    verifyStream(name);
    return range(e.offset+(e.framed ? 12 : 0)+offset,size);
}

Bytes Archive::read(const std::string& name) {
    const auto& e=member(name);
    auto bytes = range(e.offset, size_t(e.stored) + (e.framed ? 12 : 0));
    if (e.framed) {
        Reader h(bytes);
        uint32_t stored = h.get<uint32_t>(), raw = h.get<uint32_t>(), crc = h.get<uint32_t>();
        require(raw == e.raw, "Inconsistent member length");
        if (!raw && !e.stored) return {};
        require(stored == e.stored && crc == e.crc, "Inconsistent member header");
        Reader frame(bytes);
        return decodeBlock(frame);
    }
    require(e.raw == bytes.size() && e.crc == checksum(bytes), "Member checksum mismatch: " + name);
    return bytes;
}
}
