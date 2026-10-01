#pragma once
#include "engine/Entity.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace engine::net {

// What kind of object an entity state describes, so the receiver knows what
// to reconstruct.
enum class EntityKind : uint8_t { Player = 0, Platform = 1, Object = 2 };

// Everything needed to reconstruct an entity on another endpoint.
// `extra` carries game-specific data the engine does not interpret
// (for example "facing=1,0 hop=12"); it must not contain newlines.
struct EntityState {
    uint32_t id = 0;
    EntityKind kind = EntityKind::Object;
    float x = 0.0f, y = 0.0f;
    float width = 0.0f, height = 0.0f;
    float velocityX = 0.0f, velocityY = 0.0f;
    uint32_t rgba = 0xFFFFFFFF;
    std::string extra;
};

// How to reach a peer (Section 5).
struct PeerInfo {
    uint32_t id = 0;
    std::string host;
    int peerPort = 0;   // the peer's PUB socket (player updates)
    int timePort = 0;   // the peer's REP socket for clock sync (option 2)
};

// A text message: a header line, then one line per entity ("E ...") and per
// peer ("P ..."). Text keeps messages readable when debugging:
//
//   WORLD 1523000 91 cs
//   E 1 0 120.5 900 48 64 320 0 4ae1ffff
//   E 100 1 350 700 200 30 100 0 d9a441ff
//
// Numbers are written with std::to_chars, which ignores the system locale,
// so a machine using decimal commas still produces "120.5".
struct Message {
    std::string type;                 // JOIN, WELCOME, STATE, WORLD, ...
    std::vector<std::string> fields;  // rest of the header line, split on spaces
    std::vector<EntityState> entities;
    std::vector<PeerInfo> peers;

    int64_t fieldInt(std::size_t index, int64_t fallback = 0) const;
    std::string field(std::size_t index, const std::string& fallback = "") const;
};

std::string encode(const Message& message);
std::optional<Message> decode(const std::string& text);

// Conversions between engine entities and network state.
EntityState toState(const Entity& entity, uint32_t id, EntityKind kind, std::string extra = {});
void applyState(const EntityState& state, Entity& entity);
Entity toEntity(const EntityState& state);

uint32_t packColor(SDL_Color color);
SDL_Color unpackColor(uint32_t rgba);

} // namespace engine::net
