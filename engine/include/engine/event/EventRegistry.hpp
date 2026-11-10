#pragma once
// NEW (Milestone 4). Events are stored type-erased in a std::any, which cannot
// serialize itself. This registry captures serialize/deserialize functions at
// the one moment the compiler still knows the real type: registration.
//
//   registry.add<DeathEvent>("Death", Route::ToClients, Role::Effect,
//       [](FieldWriter& w, const DeathEvent& e) { w.put("entity", e.entity); },
//       [](const FieldReader& r) { return DeathEvent{ r.u64("entity") }; });
//
// Networking and replay both go through this one table, so there is a single
// event format. Payloads are lists of "key=value" tokens (values
// percent-encoded), which fit the existing Message codec's field rules: no
// spaces, tabs or newlines inside a field.
#include <any>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <typeindex>
#include <vector>

namespace engine::event {

// Who is allowed to put an event on the wire, and in which direction.
enum class Route : std::uint8_t {
    Local,      // never leaves this machine
    ToServer,   // clients raise it, the server receives it
    ToClients   // only the server raises it, clients receive it
};

// What an event means for replay.
enum class Role : std::uint8_t {
    Cause,      // something the simulation cannot derive itself (input). Recorded and replayed.
    Effect,     // derived by the simulation (collision, death, spawn). Regenerated and verified.
    Control     // recording/playback commands. Never recorded.
};

class FieldWriter {
public:
    FieldWriter& put(const std::string& key, const std::string& value);
    FieldWriter& put(const std::string& key, const char* value) { return put(key, std::string(value)); }
    FieldWriter& put(const std::string& key, std::uint64_t value);
    FieldWriter& put(const std::string& key, std::uint32_t value) { return put(key, std::uint64_t(value)); }
    FieldWriter& put(const std::string& key, std::int64_t value);
    FieldWriter& put(const std::string& key, int value) { return put(key, std::int64_t(value)); }
    FieldWriter& put(const std::string& key, float value);
    FieldWriter& put(const std::string& key, double value);
    FieldWriter& put(const std::string& key, bool value);
    std::vector<std::string> take() { return std::move(tokens_); }
private:
    std::vector<std::string> tokens_;
};

// Reading throws std::invalid_argument for a missing or malformed value;
// EventTypeRegistry::deserialize turns that into "event rejected".
class FieldReader {
public:
    explicit FieldReader(const std::vector<std::string>& tokens);
    bool has(const std::string& key) const { return values_.count(key) != 0; }
    std::string str(const std::string& key) const;
    std::string strOr(const std::string& key, const std::string& fallback) const;
    std::uint64_t u64(const std::string& key) const;
    std::int64_t i64(const std::string& key) const;
    float f32(const std::string& key) const;
    double f64(const std::string& key) const;
    bool boolean(const std::string& key) const;
    float f32Or(const std::string& key, float fallback) const { return has(key) ? f32(key) : fallback; }
    double f64Or(const std::string& key, double fallback) const { return has(key) ? f64(key) : fallback; }
private:
    const std::string& raw(const std::string& key) const;
    std::map<std::string, std::string> values_;
};

std::string percentEncode(const std::string& text);
std::optional<std::string> percentDecode(const std::string& text);

struct EventTypeInfo {
    std::string name;
    std::type_index type;
    Route route = Route::Local;
    Role role = Role::Effect;
    std::function<std::vector<std::string>(const std::any&)> serialize;
    std::function<std::any(const FieldReader&)> deserialize;
    // Optional. Run by a SERVER bridge on an event a client sent: the payload and
    // the authenticated sender id. Returning false rejects the event. This is how
    // a payload is bound to its sender (e.g. InputEvent.playerId == sender).
    std::function<bool(const std::any&, std::uint32_t)> authorize;
};

class EventTypeRegistry {
public:
    template<class E>
    void add(const std::string& name, Route route, Role role,
             std::function<void(FieldWriter&, const E&)> write,
             std::function<E(const FieldReader&)> read) {
        EventTypeInfo info{name, std::type_index(typeid(E)), route, role, {}, {}};
        info.serialize = [write = std::move(write)](const std::any& payload) {
            FieldWriter writer;
            write(writer, std::any_cast<const E&>(payload));
            return writer.take();
        };
        info.deserialize = [read = std::move(read)](const FieldReader& fields) {
            return std::any(std::in_place_type<E>, read(fields));
        };
        insert(std::move(info));
    }

    // Adds the sender check for an already registered event type.
    template<class E>
    void authorize(std::function<bool(const E&, std::uint32_t sender)> check) {
        const auto it = byType_.find(std::type_index(typeid(E)));
        if (it == byType_.end()) throw std::invalid_argument("authorize: event type is not registered");
        it->second.authorize = [check = std::move(check)](const std::any& payload, std::uint32_t sender) {
            return check(std::any_cast<const E&>(payload), sender);
        };
    }

    const EventTypeInfo* find(const std::type_index& type) const;
    const EventTypeInfo* find(const std::string& name) const;

    // nullopt when the type is not registered.
    std::optional<std::vector<std::string>> serialize(const std::any& payload) const;
    // nullopt when the name is unknown or the payload is malformed.
    std::optional<std::any> deserialize(const std::string& name,
                                        const std::vector<std::string>& tokens) const;

private:
    void insert(EventTypeInfo info);
    std::map<std::type_index, EventTypeInfo> byType_;
    std::map<std::string, std::type_index> byName_;
};

} // namespace engine::event
