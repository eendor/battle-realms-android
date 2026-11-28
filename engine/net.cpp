#include "net.hpp"
#include <algorithm>
#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using SockLen = int;
namespace {
void initSockets() {
    static bool done = [] { WSADATA d{}; WSAStartup(MAKEWORD(2, 2), &d); return true; }();
    (void)done;
}
void closeSock(int s) { if (s >= 0) closesocket(SOCKET(s)); }
void setNonBlocking(int s) { u_long mode = 1; ioctlsocket(SOCKET(s), FIONBIO, &mode); }
bool wouldBlock() { int e = WSAGetLastError(); return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS; }
}
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
using SockLen = socklen_t;
namespace {
void initSockets() {}
void closeSock(int s) { if (s >= 0) close(s); }
void setNonBlocking(int s) { int f = fcntl(s, F_GETFL, 0); if (f >= 0) fcntl(s, F_SETFL, f | O_NONBLOCK); }
bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS; }
}
#endif

namespace br::net {
namespace {
enum Msg : uint8_t {
    MSG_HELLO = 1,
    MSG_ASSIGN = 2,
    MSG_LOBBY = 3,
    MSG_PREF = 4,
    MSG_START = 5,
    MSG_TURN_CLIENT = 6,
    MSG_TURN_AUTHORITATIVE = 7,
};

void putU8(std::vector<uint8_t>& b, uint8_t v) { b.push_back(v); }
void putU16(std::vector<uint8_t>& b, uint16_t v) { b.push_back(uint8_t(v)); b.push_back(uint8_t(v >> 8)); }
void putU32(std::vector<uint8_t>& b, uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i))); }
void putU64(std::vector<uint8_t>& b, uint64_t v) { for (int i = 0; i < 8; ++i) b.push_back(uint8_t(v >> (8 * i))); }
void putF32(std::vector<uint8_t>& b, float v) { uint32_t u; std::memcpy(&u, &v, 4); putU32(b, u); }
void putStr(std::vector<uint8_t>& b, const std::string& s) {
    uint16_t n = uint16_t(std::min<size_t>(s.size(), 1024));
    putU16(b, n);
    b.insert(b.end(), s.begin(), s.begin() + n);
}

struct BufReader {
    const uint8_t* p;
    size_t left;
    bool ok{true};
    uint8_t u8() { if (left < 1) { ok = false; return 0; } --left; return *p++; }
    uint16_t u16() { uint16_t a = u8(), b = u8(); return uint16_t(a | (b << 8)); }
    uint32_t u32() { uint32_t v = 0; for (int i = 0; i < 4; ++i) v |= uint32_t(u8()) << (8 * i); return v; }
    uint64_t u64() { uint64_t v = 0; for (int i = 0; i < 8; ++i) v |= uint64_t(u8()) << (8 * i); return v; }
    float f32() { uint32_t u = u32(); float v; std::memcpy(&v, &u, 4); return v; }
    std::string str() {
        uint16_t n = u16();
        if (!ok || left < n) { ok = false; return {}; }
        std::string s(reinterpret_cast<const char*>(p), n);
        p += n; left -= n;
        return s;
    }
};

void writeCmd(std::vector<uint8_t>& b, const sim::Command& c) {
    putU8(b, uint8_t(c.type));
    putU8(b, uint8_t(c.player));
    putU16(b, uint16_t(std::min<size_t>(c.units.size(), 512)));
    for (size_t i = 0; i < std::min<size_t>(c.units.size(), 512); ++i) putU32(b, uint32_t(c.units[i]));
    putF32(b, c.point.x); putF32(b, c.point.y);
    putU32(b, uint32_t(c.target)); putU32(b, uint32_t(c.value));
    putU8(b, uint8_t((c.force ? 1 : 0) | (c.flag ? 2 : 0)));
}

sim::Command readCmd(BufReader& r) {
    sim::Command c;
    c.type = sim::Command::Type(r.u8());
    c.player = int(r.u8());
    uint16_t n = r.u16();
    c.units.reserve(n);
    for (uint16_t i = 0; i < n && r.ok; ++i) c.units.push_back(int(r.u32()));
    c.point.x = r.f32(); c.point.y = r.f32();
    c.target = int(r.u32()); c.value = int(r.u32());
    uint8_t fl = r.u8();
    c.force = (fl & 1) != 0; c.flag = (fl & 2) != 0;
    return c;
}

std::vector<uint8_t> encodeLobby(const LobbyState& s) {
    std::vector<uint8_t> b;
    putStr(b, s.hostName);
    putStr(b, s.mapFile);
    putU8(b, uint8_t(s.town));
    putU8(b, uint8_t(s.army));
    putU8(b, uint8_t((s.fogOfWar ? 1 : 0) | (s.started ? 2 : 0)));
    putU32(b, s.seed);
    putU8(b, uint8_t(s.slots.size()));
    for (const auto& sl : s.slots) {
        putU8(b, uint8_t(sl.kind));
        putU8(b, uint8_t(sl.clan));
        putU8(b, uint8_t(sl.team));
        putU8(b, uint8_t(sl.color));
        putU8(b, uint8_t(sl.ready ? 1 : 0));
        putStr(b, sl.name);
        putStr(b, sl.profile);
    }
    return b;
}

bool decodeLobby(const uint8_t* data, size_t len, LobbyState& s) {
    BufReader r{data, len};
    LobbyState out;
    out.hostName = r.str();
    out.mapFile = r.str();
    out.town = int(r.u8());
    out.army = int(r.u8());
    uint8_t fl = r.u8();
    out.fogOfWar = (fl & 1) != 0;
    out.started = (fl & 2) != 0;
    out.seed = r.u32();
    uint8_t n = r.u8();
    out.slots.resize(n);
    for (uint8_t i = 0; i < n && r.ok; ++i) {
        out.slots[i].kind = LobbySlot::Kind(r.u8());
        out.slots[i].clan = int(r.u8());
        out.slots[i].team = int(r.u8());
        out.slots[i].color = int(r.u8());
        out.slots[i].ready = r.u8() != 0;
        out.slots[i].name = r.str();
        out.slots[i].profile = r.str();
    }
    if (!r.ok) return false;
    s = std::move(out);
    return true;
}
}

// ---------------------------------------------------------------- LanDiscovery
LanDiscovery::LanDiscovery() { initSockets(); }
LanDiscovery::~LanDiscovery() { stop(); }

void LanDiscovery::startListening() {
    if (sock_ >= 0) return;
    int s = int(socket(AF_INET, SOCK_DGRAM, 0));
    if (s < 0) return;
    int yes = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&yes), sizeof(yes));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(kDiscoveryPort);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        // Still allow sending broadcasts even if another instance owns the listen port.
    }
    setNonBlocking(s);
    sock_ = s;
}

void LanDiscovery::stop() {
    closeSock(sock_);
    sock_ = -1;
    games_.clear();
}

void LanDiscovery::broadcast(const LobbyState& state, uint16_t tcpPort) {
    if (sock_ < 0) startListening();
    if (sock_ < 0) return;
    std::vector<uint8_t> pkt{'B', 'R', 'L', 'N', 1};
    uint8_t humans = 0, active = 0;
    for (const auto& sl : state.slots) {
        if (sl.kind == LobbySlot::Kind::Human) ++humans;
        if (sl.kind != LobbySlot::Kind::Closed) ++active;
    }
    putU16(pkt, tcpPort);
    putU8(pkt, humans);
    putU8(pkt, std::max<uint8_t>(2, active));
    putStr(pkt, state.hostName);
    putStr(pkt, state.mapFile);
    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_port = htons(kDiscoveryPort);
    dst.sin_addr.s_addr = htonl(INADDR_BROADCAST);
    sendto(sock_, reinterpret_cast<const char*>(pkt.data()), int(pkt.size()), 0,
           reinterpret_cast<sockaddr*>(&dst), sizeof(dst));
}

void LanDiscovery::poll(uint64_t nowMs) {
    if (sock_ >= 0) {
        uint8_t buf[1024];
        while (true) {
            sockaddr_in from{};
            SockLen flen = sizeof(from);
            int got = recvfrom(sock_, reinterpret_cast<char*>(buf), sizeof(buf), 0,
                               reinterpret_cast<sockaddr*>(&from), &flen);
            if (got <= 0) break;
            if (got < 9 || buf[0] != 'B' || buf[1] != 'R' || buf[2] != 'L' || buf[3] != 'N' || buf[4] != 1) continue;
            BufReader r{buf + 5, size_t(got - 5)};
            LanGameInfo info;
            info.port = r.u16();
            info.players = r.u8();
            info.maxPlayers = r.u8();
            info.hostName = r.str();
            info.mapFile = r.str();
            if (!r.ok) continue;
            char ip[64]{};
            inet_ntop(AF_INET, &from.sin_addr, ip, sizeof(ip));
            info.hostIp = ip;
            info.lastSeenMs = nowMs;
            auto it = std::find_if(games_.begin(), games_.end(), [&](const auto& g) { return g.hostIp == info.hostIp && g.port == info.port; });
            if (it != games_.end()) *it = info; else games_.push_back(info);
        }
    }
    std::erase_if(games_, [&](const auto& g) { return nowMs > g.lastSeenMs + 4500; });
}

// ---------------------------------------------------------------- LanSession
LanSession::LanSession() { initSockets(); }
LanSession::~LanSession() { close(); }

void LanSession::close() {
    closeSock(listenSock_); listenSock_ = -1;
    closeSock(hostSock_); hostSock_ = -1;
    for (auto& p : peers_) closeSock(p.sock);
    peers_.clear();
    clientRx_.clear();
    pendingLocal_.clear();
    turns_.clear();
    role_ = Role::None;
    connected_ = false;
    desync_ = false;
    localSlot_ = 0;
    lastSentTurn_ = 0;
    status_.clear();
}

std::string LanSession::localIpAddress() {
#ifndef _WIN32
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) == 0 && list) {
        std::string found;
        for (auto* a = list; a; a = a->ifa_next) {
            if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET) continue;
            auto* sin = reinterpret_cast<sockaddr_in*>(a->ifa_addr);
            char buf[64]{};
            inet_ntop(AF_INET, &sin->sin_addr, buf, sizeof(buf));
            std::string ip(buf);
            if (ip.starts_with("127.")) continue;
            found = ip;
            if (ip.starts_with("192.168.") || ip.starts_with("10.")) break;
        }
        freeifaddrs(list);
        if (!found.empty()) return found;
    }
#endif
    return "127.0.0.1";
}

bool LanSession::host(const LobbyState& initial, uint16_t port) {
    close();
    int s = int(socket(AF_INET, SOCK_STREAM, 0));
    if (s < 0) { status_ = "Could not create host socket"; return false; }
    int yes = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(s, 8) != 0) {
        closeSock(s);
        status_ = "Port " + std::to_string(port) + " is busy";
        return false;
    }
    setNonBlocking(s);
    listenSock_ = s;
    lobby_ = initial;
    role_ = Role::Host;
    connected_ = true;
    localSlot_ = 0;
    status_ = "Hosting on " + localIpAddress() + ":" + std::to_string(port);
    return true;
}

bool LanSession::join(const std::string& hostIp, const std::string& playerName, int clan, uint16_t port) {
    close();
    int s = int(socket(AF_INET, SOCK_STREAM, 0));
    if (s < 0) { status_ = "Could not create client socket"; return false; }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (inet_pton(AF_INET, hostIp.c_str(), &addr.sin_addr) != 1) {
        closeSock(s);
        status_ = "Invalid IP address";
        return false;
    }
    if (connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 && !wouldBlock()) {
        closeSock(s);
        status_ = "Could not reach " + hostIp;
        return false;
    }
    int yes = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&yes), sizeof(yes));
    setNonBlocking(s);
    hostSock_ = s;
    role_ = Role::Client;
    connected_ = true;
    status_ = "Connected to " + hostIp;
    std::vector<uint8_t> hello;
    putStr(hello, playerName);
    putU8(hello, uint8_t(clan));
    sendPacket(hostSock_, MSG_HELLO, hello);
    return true;
}

void LanSession::sendPacket(int sock, uint8_t type, const std::vector<uint8_t>& payload) {
    if (sock < 0) return;
    std::vector<uint8_t> frame;
    frame.reserve(5 + payload.size());
    putU32(frame, uint32_t(payload.size() + 1));
    putU8(frame, type);
    frame.insert(frame.end(), payload.begin(), payload.end());
    size_t sent = 0;
    while (sent < frame.size()) {
        int n = send(sock, reinterpret_cast<const char*>(frame.data() + sent), int(frame.size() - sent), 0);
        if (n <= 0) { if (wouldBlock()) break; break; }
        sent += size_t(n);
    }
}

void LanSession::broadcastPacket(uint8_t type, const std::vector<uint8_t>& payload) {
    for (auto& p : peers_) sendPacket(p.sock, type, payload);
}

void LanSession::syncLobby() {
    if (role_ == Role::Host) broadcastPacket(MSG_LOBBY, encodeLobby(lobby_));
}

void LanSession::sendClientPref(int clan, int team, bool ready) {
    if (role_ != Role::Client || hostSock_ < 0) return;
    std::vector<uint8_t> b;
    putU8(b, uint8_t(clan)); putU8(b, uint8_t(team)); putU8(b, uint8_t(ready ? 1 : 0));
    sendPacket(hostSock_, MSG_PREF, b);
}

void LanSession::startMatch(uint32_t seed) {
    if (role_ != Role::Host) return;
    lobby_.seed = seed;
    lobby_.started = true;
    broadcastPacket(MSG_START, encodeLobby(lobby_));
}

void LanSession::flushRx(int sock, std::vector<uint8_t>& rx, bool isHost, Peer* peer) {
    if (sock < 0) return;
    uint8_t tmp[4096];
    while (true) {
        int got = recv(sock, reinterpret_cast<char*>(tmp), sizeof(tmp), 0);
        if (got > 0) { rx.insert(rx.end(), tmp, tmp + got); continue; }
        if (got == 0 || !wouldBlock()) {
            if (isHost && peer) {
                closeSock(peer->sock); peer->sock = -1;
                if (peer->slot >= 0 && size_t(peer->slot) < lobby_.slots.size()) {
                    lobby_.slots[size_t(peer->slot)].kind = LobbySlot::Kind::Open;
                    lobby_.slots[size_t(peer->slot)].name.clear();
                    syncLobby();
                }
            } else {
                connected_ = false;
                status_ = "Disconnected from host";
            }
        }
        break;
    }
    while (rx.size() >= 5) {
        uint32_t bodyLen = uint32_t(rx[0]) | (uint32_t(rx[1]) << 8) | (uint32_t(rx[2]) << 16) | (uint32_t(rx[3]) << 24);
        if (bodyLen == 0 || bodyLen > (1u << 20)) { rx.clear(); break; }
        if (rx.size() < 4 + bodyLen) break;
        uint8_t type = rx[4];
        const uint8_t* payload = rx.data() + 5;
        size_t plen = bodyLen - 1;
        if (isHost && peer) handleHostPacket(*peer, type, payload, plen);
        else handleClientPacket(type, payload, plen);
        rx.erase(rx.begin(), rx.begin() + 4 + bodyLen);
    }
}

void LanSession::handleHostPacket(Peer& peer, uint8_t type, const uint8_t* data, size_t len) {
    if (type == MSG_HELLO) {
        BufReader r{data, len};
        std::string name = r.str();
        int clan = int(r.u8());
        if (!r.ok) return;
        int assigned = -1;
        for (size_t i = 1; i < lobby_.slots.size(); ++i) {
            if (lobby_.slots[i].kind == LobbySlot::Kind::Open) { assigned = int(i); break; }
        }
        if (assigned < 0) { closeSock(peer.sock); peer.sock = -1; return; }
        peer.slot = assigned;
        auto& sl = lobby_.slots[size_t(assigned)];
        sl.kind = LobbySlot::Kind::Human;
        sl.name = name.empty() ? ("Player " + std::to_string(assigned + 1)) : name;
        sl.clan = clan;
        sl.ready = true;
        std::vector<uint8_t> ack{uint8_t(assigned)};
        sendPacket(peer.sock, MSG_ASSIGN, ack);
        syncLobby();
    } else if (type == MSG_PREF && peer.slot >= 0 && size_t(peer.slot) < lobby_.slots.size()) {
        BufReader r{data, len};
        auto& sl = lobby_.slots[size_t(peer.slot)];
        sl.clan = int(r.u8()); sl.team = int(r.u8()); sl.ready = r.u8() != 0;
        syncLobby();
    } else if (type == MSG_TURN_CLIENT && peer.slot >= 0) {
        BufReader r{data, len};
        uint32_t turn = r.u32();
        uint64_t hash = r.u64();
        uint16_t n = r.u16();
        auto& bucket = turns_[turn];
        for (uint16_t i = 0; i < n && r.ok; ++i) {
            auto cmd = readCmd(r);
            cmd.player = peer.slot;
            bucket.cmds.push_back(std::move(cmd));
        }
        if (bucket.hasRefHash && hash && bucket.refHash && bucket.refHash != hash) desync_ = true;
        bucket.mask |= (1u << peer.slot);
        peer.lastTurn = turn;
        // If all human slots have reported for `turn`, broadcast authoritative turn bundle!
        uint32_t need = humanSlotMask();
        if ((bucket.mask & need) == need) {
            std::vector<uint8_t> out;
            putU32(out, turn);
            putU64(out, bucket.refHash);
            putU16(out, uint16_t(bucket.cmds.size()));
            for (const auto& c : bucket.cmds) writeCmd(out, c);
            broadcastPacket(MSG_TURN_AUTHORITATIVE, out);
        }
    }
}

void LanSession::handleClientPacket(uint8_t type, const uint8_t* data, size_t len) {
    if (type == MSG_ASSIGN && len >= 1) {
        localSlot_ = int(data[0]);
    } else if (type == MSG_LOBBY) {
        decodeLobby(data, len, lobby_);
    } else if (type == MSG_START) {
        decodeLobby(data, len, lobby_);
        lobby_.started = true;
    } else if (type == MSG_TURN_AUTHORITATIVE) {
        BufReader r{data, len};
        uint32_t turn = r.u32();
        uint64_t hash = r.u64();
        uint16_t n = r.u16();
        auto& bucket = turns_[turn];
        bucket.cmds.clear();
        for (uint16_t i = 0; i < n && r.ok; ++i) bucket.cmds.push_back(readCmd(r));
        bucket.refHash = hash;
        bucket.hasRefHash = true;
        bucket.mask = 0xFFFFFFFFu;
    }
}

uint32_t LanSession::humanSlotMask() const {
    uint32_t mask = 0;
    for (size_t i = 0; i < lobby_.slots.size() && i < 8; ++i)
        if (lobby_.slots[i].kind == LobbySlot::Kind::Human) mask |= (1u << i);
    return mask ? mask : 1u;
}

void LanSession::poll() {
    if (role_ == Role::Host) {
        while (listenSock_ >= 0) {
            int cs = int(accept(listenSock_, nullptr, nullptr));
            if (cs < 0) break;
            int yes = 1;
            setsockopt(cs, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&yes), sizeof(yes));
            setNonBlocking(cs);
            peers_.push_back({cs, -1, {}, 0});
        }
        for (auto& p : peers_) if (p.sock >= 0) flushRx(p.sock, p.rxBuf, true, &p);
        std::erase_if(peers_, [](const auto& p) { return p.sock < 0; });
    } else if (role_ == Role::Client && hostSock_ >= 0) {
        flushRx(hostSock_, clientRx_, false, nullptr);
    }
}

void LanSession::queueLocalCommand(const sim::Command& cmd) {
    auto c = cmd;
    c.player = localSlot_;
    pendingLocal_.push_back(std::move(c));
}

bool LanSession::stepTurn(uint32_t turn, uint64_t stateHash, std::vector<sim::Command>& outCommands) {
    poll();
    // Send our local commands for future turn (turn + 2) once per turn.
    uint32_t sendTurn = turn + 2;
    if (sendTurn > lastSentTurn_) {
        lastSentTurn_ = sendTurn;
        if (role_ == Role::Host) {
            auto& bucket = turns_[sendTurn];
            for (auto& c : pendingLocal_) bucket.cmds.push_back(std::move(c));
            pendingLocal_.clear();
            bucket.refHash = stateHash;
            bucket.hasRefHash = true;
            bucket.mask |= (1u << localSlot_);
            uint32_t need = humanSlotMask();
            if ((bucket.mask & need) == need) {
                std::vector<uint8_t> out;
                putU32(out, sendTurn);
                putU64(out, stateHash);
                putU16(out, uint16_t(bucket.cmds.size()));
                for (const auto& c : bucket.cmds) writeCmd(out, c);
                broadcastPacket(MSG_TURN_AUTHORITATIVE, out);
            }
        } else if (role_ == Role::Client) {
            std::vector<uint8_t> out;
            putU32(out, sendTurn);
            putU64(out, stateHash);
            putU16(out, uint16_t(pendingLocal_.size()));
            for (const auto& c : pendingLocal_) writeCmd(out, c);
            pendingLocal_.clear();
            sendPacket(hostSock_, MSG_TURN_CLIENT, out);
        }
    }
    // Initial two turns have no remote commands yet.
    if (turn < 2) { outCommands.clear(); return true; }
    auto it = turns_.find(turn);
    uint32_t need = (role_ == Role::Host) ? humanSlotMask() : 0xFFFFFFFFu;
    if (it == turns_.end() || (it->second.mask & need) != need) return false;
    if (role_ == Role::Client && it->second.hasRefHash && stateHash && it->second.refHash && it->second.refHash != stateHash)
        desync_ = true;
    outCommands = std::move(it->second.cmds);
    std::stable_sort(outCommands.begin(), outCommands.end(), [](const auto& a, const auto& b) { return a.player < b.player; });
    turns_.erase(it);
    return true;
}

}
