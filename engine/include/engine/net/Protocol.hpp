#pragma once
#include "engine/net/Message.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace engine::net {

// ---------------------------------------------------------------- ports
//
//   5555         REQ/REP  join socket: a new client/peer asks for an id
//   5556         PUB/SUB  server -> everyone: world snapshots (+ peer directory)
//   5600 + id    REQ/REP  one per client: that client's dedicated server thread
//   5700 + id    PUB/SUB  one per peer: that peer's player updates (Section 5)
//   5800 + id    REQ/REP  one per peer: clock-sync requests (Section 5, option 2)
struct Ports {
    int join = 5555;
    int publish = 5556;
    int clientBase = 5600;
    int peerBase = 5700;
    int timeBase = 5800;
};

// ---------------------------------------------------------------- messages
//
//   JOIN <advertiseHost>                        client -> join socket
//   WELCOME <id> <channelPort> <peerPort> <timePort> <mode>  (+ P lines)
//   STATE <id> <seq> <gameTimeUs>  (+ one E line)   client -> its channel
//   HEARTBEAT <id>                                  client -> its channel
//   BYE <id>                                        client -> its channel
//   OK <serverTimeUs> | UNKNOWN                     channel replies
//   WORLD <serverTimeUs> <tick> <mode>  (+ E lines, + P lines)   server PUB
//   PLAYER <id> <seq>  (+ one E line)               peer PUB (Section 5)
//   TIME -> TIME <worldTimeUs>                      peer time sync (option 2)
//   EVENT <source> <seq> <timestampUs> <name> <key=value>...   (Milestone 4)
//        client -> its channel (source must be the client's id), and
//        server -> everyone on the PUB socket. The payload is the
//        EventTypeRegistry's key=value tokens, one Message field each.
namespace msg {
inline constexpr const char* Join = "JOIN";
inline constexpr const char* Welcome = "WELCOME";
inline constexpr const char* State = "STATE";
inline constexpr const char* Heartbeat = "HEARTBEAT";
inline constexpr const char* Bye = "BYE";
inline constexpr const char* Ok = "OK";
inline constexpr const char* Unknown = "UNKNOWN";
inline constexpr const char* World = "WORLD";
inline constexpr const char* Player = "PLAYER";
inline constexpr const char* Time = "TIME";
inline constexpr const char* Event = "EVENT";  // Milestone 4
}

enum class ServerMode {
    ClientServer,  // Section 2/4: server relays players and owns platforms
    PeerToPeer,    // Section 5 option 1: peers exchange players, server owns platforms
    LobbyOnly      // Section 5 option 2: server only shares addresses
};

const char* modeName(ServerMode mode);
bool parseMode(const std::string& name, ServerMode& mode);

// A moving platform whose position is a pure function of time: it travels
// from start to end and back once every `periodUs` microseconds.
// Both the server (Section 4, option 1) and decentralized peers (option 2)
// compute platforms with this same function, so everyone who agrees on the
// time agrees on the position. Integer time keeps results identical on every
// machine.
struct PlatformPath {
    uint32_t id = 0;
    float startX = 0.0f, startY = 0.0f;
    float endX = 0.0f, endY = 0.0f;
    float width = 0.0f, height = 0.0f;
    int64_t periodUs = 1'000'000;
    uint32_t rgba = 0xFFFFFFFF;

    EntityState stateAt(int64_t timeUs) const;
};

std::vector<EntityState> platformStatesAt(const std::vector<PlatformPath>& paths, int64_t timeUs);

std::string endpoint(const std::string& host, int port);

} // namespace engine::net
