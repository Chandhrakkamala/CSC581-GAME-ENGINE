#include "engine/net/Message.hpp"

#include <array>
#include <charconv>
#include <sstream>
#include <type_traits>

namespace engine::net {

namespace {

void appendFloat(std::string& out, float value) {
    std::array<char, 32> buffer{};
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    out.append(buffer.data(), result.ptr);
}

template <typename Int>
void appendInt(std::string& out, Int value, int base = 10) {
    std::array<char, 32> buffer{};
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value, base);
    out.append(buffer.data(), result.ptr);
}

template <typename Number>
bool parseNumber(const std::string& text, Number& out, int base = 10) {
    const char* begin = text.data();
    const char* end = begin + text.size();
    std::from_chars_result result;
    if constexpr (std::is_floating_point_v<Number>) {
        (void)base;
        result = std::from_chars(begin, end, out);
    } else {
        result = std::from_chars(begin, end, out, base);
    }
    return result.ec == std::errc() && result.ptr == end;
}

std::vector<std::string> splitSpaces(const std::string& line) {
    std::vector<std::string> tokens;
    std::istringstream stream(line);
    std::string token;
    while (stream >> token) tokens.push_back(token);
    return tokens;
}

// Returns the text after the first `count` space-separated tokens.
std::string restAfterTokens(const std::string& line, std::size_t count) {
    std::size_t pos = 0;
    for (std::size_t i = 0; i < count; ++i) {
        pos = line.find_first_not_of(' ', pos);
        if (pos == std::string::npos) return {};
        pos = line.find(' ', pos);
        if (pos == std::string::npos) return {};
    }
    pos = line.find_first_not_of(' ', pos);
    return pos == std::string::npos ? std::string{} : line.substr(pos);
}

std::string sanitize(const std::string& text) {
    std::string clean = text;
    for (char& c : clean) {
        if (c == '\n' || c == '\r') c = ' ';
    }
    return clean;
}

bool decodeEntity(const std::string& line, EntityState& state) {
    const std::vector<std::string> t = splitSpaces(line);
    if (t.size() < 10) return false;
    int kind = 0;
    if (!parseNumber(t[1], state.id) || !parseNumber(t[2], kind) ||
        !parseNumber(t[3], state.x) || !parseNumber(t[4], state.y) ||
        !parseNumber(t[5], state.width) || !parseNumber(t[6], state.height) ||
        !parseNumber(t[7], state.velocityX) || !parseNumber(t[8], state.velocityY) ||
        !parseNumber(t[9], state.rgba, 16)) {
        return false;
    }
    if (kind < 0 || kind > 2) return false;
    state.kind = static_cast<EntityKind>(kind);
    state.extra = restAfterTokens(line, 10);
    return true;
}

bool decodePeer(const std::string& line, PeerInfo& peer) {
    const std::vector<std::string> t = splitSpaces(line);
    if (t.size() < 5) return false;
    peer.host = t[2];
    return parseNumber(t[1], peer.id) && parseNumber(t[3], peer.peerPort) &&
           parseNumber(t[4], peer.timePort);
}

} // namespace

int64_t Message::fieldInt(std::size_t index, int64_t fallback) const {
    if (index >= fields.size()) return fallback;
    int64_t value = 0;
    return parseNumber(fields[index], value) ? value : fallback;
}

std::string Message::field(std::size_t index, const std::string& fallback) const {
    return index < fields.size() ? fields[index] : fallback;
}

std::string encode(const Message& message) {
    std::string out = message.type;
    for (const std::string& f : message.fields) {
        out += ' ';
        out += f;
    }
    for (const EntityState& e : message.entities) {
        out += "\nE ";
        appendInt(out, e.id);
        out += ' ';
        appendInt(out, static_cast<int>(e.kind));
        for (float value : {e.x, e.y, e.width, e.height, e.velocityX, e.velocityY}) {
            out += ' ';
            appendFloat(out, value);
        }
        out += ' ';
        appendInt(out, e.rgba, 16);
        if (!e.extra.empty()) {
            out += ' ';
            out += sanitize(e.extra);
        }
    }
    for (const PeerInfo& p : message.peers) {
        out += "\nP ";
        appendInt(out, p.id);
        out += ' ';
        out += p.host.empty() ? "localhost" : p.host;
        out += ' ';
        appendInt(out, p.peerPort);
        out += ' ';
        appendInt(out, p.timePort);
    }
    return out;
}

std::optional<Message> decode(const std::string& text) {
    std::istringstream stream(text);
    std::string line;
    if (!std::getline(stream, line)) return std::nullopt;

    Message message;
    std::vector<std::string> header = splitSpaces(line);
    if (header.empty()) return std::nullopt;
    message.type = header.front();
    message.fields.assign(header.begin() + 1, header.end());

    while (std::getline(stream, line)) {
        if (line.rfind("E ", 0) == 0) {
            EntityState state;
            if (!decodeEntity(line, state)) return std::nullopt;
            message.entities.push_back(std::move(state));
        } else if (line.rfind("P ", 0) == 0) {
            PeerInfo peer;
            if (!decodePeer(line, peer)) return std::nullopt;
            message.peers.push_back(std::move(peer));
        } else if (!line.empty()) {
            return std::nullopt;
        }
    }
    return message;
}

// ---------------------------------------------------------------- conversions

uint32_t packColor(SDL_Color c) {
    return (static_cast<uint32_t>(c.r) << 24) | (static_cast<uint32_t>(c.g) << 16) |
           (static_cast<uint32_t>(c.b) << 8) | static_cast<uint32_t>(c.a);
}

SDL_Color unpackColor(uint32_t rgba) {
    return SDL_Color{static_cast<Uint8>(rgba >> 24), static_cast<Uint8>(rgba >> 16),
                     static_cast<Uint8>(rgba >> 8), static_cast<Uint8>(rgba)};
}

EntityState toState(const Entity& entity, uint32_t id, EntityKind kind, std::string extra) {
    EntityState state;
    state.id = id;
    state.kind = kind;
    state.x = entity.x;
    state.y = entity.y;
    state.width = entity.width;
    state.height = entity.height;
    state.velocityX = entity.velocityX;
    state.velocityY = entity.velocityY;
    state.rgba = packColor(entity.color);
    state.extra = std::move(extra);
    return state;
}

void applyState(const EntityState& state, Entity& entity) {
    entity.x = state.x;
    entity.y = state.y;
    entity.width = state.width;
    entity.height = state.height;
    entity.velocityX = state.velocityX;
    entity.velocityY = state.velocityY;
    entity.color = unpackColor(state.rgba);
}

Entity toEntity(const EntityState& state) {
    Entity entity(state.x, state.y, state.width, state.height, unpackColor(state.rgba));
    entity.velocityX = state.velocityX;
    entity.velocityY = state.velocityY;
    return entity;
}

} // namespace engine::net
