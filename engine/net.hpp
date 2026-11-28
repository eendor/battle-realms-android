#pragma once
// LAN Multiplayer for Android (2-8 players):
//  - UDP broadcast discovery on port 27960 (automatic local Wi-Fi/hotspot game list)
//  - TCP Lobby & deterministic lockstep command synchronization on port 27961
#include "sim.hpp"
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace br::net {

constexpr uint16_t kDiscoveryPort = 27960;
constexpr uint16_t kGamePort = 27961;
constexpr int kLockstepInterval = 3; // 3 sim ticks = 150 ms per lockstep turn

struct LanGameInfo {
    std::string hostIp;
    std::string hostName;
    std::string mapFile;
    uint16_t port{kGamePort};
    uint8_t players{1};
    uint8_t maxPlayers{8};
    uint64_t lastSeenMs{0};
};

struct LobbySlot {
    enum class Kind : uint8_t { Closed, Open, Human, AI };
    Kind kind{Kind::Open};
    int clan{0};         // 0 Dragon, 2 Lotus, 3 Serpent, 5 Wolf
    int team{0};         // 0..7
    int color{0};        // 0..7
    bool ready{false};
    std::string name;
    std::string profile{"shinja"};
};

struct LobbyState {
    std::string hostName{"Commander"};
    std::string mapFile{"[ZE] Crescent Island.bre"};
    int town{1}, army{2};
    bool fogOfWar{true};
    uint32_t seed{1};
    std::vector<LobbySlot> slots;
    bool started{false};
};

class LanDiscovery {
public:
    LanDiscovery();
    ~LanDiscovery();
    void startListening();
    void stop();
    // Broadcast a LAN room announcement (host calls once per second while in lobby).
    void broadcast(const LobbyState& state, uint16_t tcpPort = kGamePort);
    // Poll incoming UDP beacons and prune expired hosts (>4 s old).
    void poll(uint64_t nowMs);
    const std::vector<LanGameInfo>& games() const { return games_; }
private:
    int sock_{-1};
    std::vector<LanGameInfo> games_;
};

class LanSession {
public:
    enum class Role { None, Host, Client };
    LanSession();
    ~LanSession();

    bool host(const LobbyState& initial, uint16_t port = kGamePort);
    bool join(const std::string& hostIp, const std::string& playerName, int clan, uint16_t port = kGamePort);
    void close();

    Role role() const { return role_; }
    bool active() const { return role_ != Role::None; }
    bool connected() const { return connected_; }
    int localSlot() const { return localSlot_; }
    const std::string& status() const { return status_; }
    const LobbyState& lobby() const { return lobby_; }
    LobbyState& mutableLobby() { return lobby_; }

    // Host updates lobby settings and broadcasts to all clients.
    void syncLobby();
    // Client sends updated clan/team/ready preference to host.
    void sendClientPref(int clan, int team, bool ready);
    // Host starts the match and broadcasts START + seed.
    void startMatch(uint32_t seed);

    // Poll sockets (accept clients, process lobby packets or lockstep turns).
    void poll();

    // Lockstep gameplay API:
    void queueLocalCommand(const sim::Command& cmd);
    // Called once per lockstep turn (every kLockstepInterval ticks): sends local commands for (turn + 2),
    // and returns true with merged commands for `turn` when every human peer has reported.
    bool stepTurn(uint32_t turn, uint64_t stateHash, std::vector<sim::Command>& outCommands);
    bool desyncDetected() const { return desync_; }

    static std::string localIpAddress();

private:
    struct Peer {
        int sock{-1};
        int slot{-1};
        std::vector<uint8_t> rxBuf;
        uint32_t lastTurn{0};
    };
    Role role_{Role::None};
    bool connected_{false};
    bool desync_{false};
    int listenSock_{-1};
    int hostSock_{-1};
    int localSlot_{0};
    std::string status_;
    LobbyState lobby_;
    std::vector<Peer> peers_;
    std::vector<uint8_t> clientRx_;

    // Lockstep turn buffers: turn -> (peer bitmask received, commands)
    std::vector<sim::Command> pendingLocal_;
    uint32_t lastSentTurn_{0};
    struct TurnBucket {
        uint32_t mask{0};
        std::vector<sim::Command> cmds;
        uint64_t refHash{0};
        bool hasRefHash{false};
    };
    std::map<uint32_t, TurnBucket> turns_;

    void sendPacket(int sock, uint8_t type, const std::vector<uint8_t>& payload);
    void broadcastPacket(uint8_t type, const std::vector<uint8_t>& payload);
    void handleHostPacket(Peer& peer, uint8_t type, const uint8_t* data, size_t len);
    void handleClientPacket(uint8_t type, const uint8_t* data, size_t len);
    uint32_t humanSlotMask() const;
    void flushRx(int sock, std::vector<uint8_t>& rx, bool isHost, Peer* peer);
};

}
