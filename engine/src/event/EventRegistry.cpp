#include "engine/event/EventRegistry.hpp"

#include <charconv>
#include <cmath>

namespace engine::event {
namespace {

bool plain(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '.' || c == '_' || c == '-' || c == ':' || c == ',' || c == '/';
}
int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
bool validKey(const std::string& key) {
    if (key.empty()) return false;
    for (unsigned char c : key) if (!plain(c) || c == ':' || c == ',' || c == '/') return false;
    return true;
}
template<class T> T parseNumber(const std::string& text, const std::string& key) {
    T value{};
    const auto* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (text.empty() || result.ec != std::errc() || result.ptr != end) {
        throw std::invalid_argument("Malformed number for field '" + key + "'");
    }
    if constexpr (std::is_floating_point_v<T>) {
        if (!std::isfinite(value)) throw std::invalid_argument("Non-finite number for field '" + key + "'");
    }
    return value;
}
template<class T> std::string numberText(T value) {
    char buffer[64];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, value);
    return std::string(buffer, result.ptr);
}

} // namespace

std::string percentEncode(const std::string& text) {
    static const char* digits = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : text) {
        if (plain(c)) { out.push_back(static_cast<char>(c)); continue; }
        out.push_back('%');
        out.push_back(digits[c >> 4]);
        out.push_back(digits[c & 15]);
    }
    return out;
}

std::optional<std::string> percentDecode(const std::string& text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '%') { out.push_back(text[i]); continue; }
        if (i + 2 >= text.size()) return std::nullopt;  // needs two hex digits
        const int hi = hexValue(text[i + 1]), lo = hexValue(text[i + 2]);
        if (hi < 0 || lo < 0) return std::nullopt;
        out.push_back(static_cast<char>(hi * 16 + lo));
        i += 2;
    }
    return out;
}

// ---- FieldWriter -------------------------------------------------------------

FieldWriter& FieldWriter::put(const std::string& key, const std::string& value) {
    if (!validKey(key)) throw std::invalid_argument("Invalid event field name: " + key);
    tokens_.push_back(key + "=" + percentEncode(value));
    return *this;
}
FieldWriter& FieldWriter::put(const std::string& key, std::uint64_t value) { return put(key, numberText(value)); }
FieldWriter& FieldWriter::put(const std::string& key, std::int64_t value) { return put(key, numberText(value)); }
FieldWriter& FieldWriter::put(const std::string& key, float value) { return put(key, numberText(value)); }
FieldWriter& FieldWriter::put(const std::string& key, double value) { return put(key, numberText(value)); }
FieldWriter& FieldWriter::put(const std::string& key, bool value) { return put(key, std::string(value ? "1" : "0")); }

// ---- FieldReader -------------------------------------------------------------

FieldReader::FieldReader(const std::vector<std::string>& tokens) {
    for (const auto& token : tokens) {
        const auto eq = token.find('=');
        if (eq == std::string::npos || eq == 0) throw std::invalid_argument("Malformed event field: " + token);
        const auto decoded = percentDecode(token.substr(eq + 1));
        if (!decoded) throw std::invalid_argument("Malformed percent-encoding in: " + token);
        values_[token.substr(0, eq)] = *decoded;
    }
}
const std::string& FieldReader::raw(const std::string& key) const {
    const auto it = values_.find(key);
    if (it == values_.end()) throw std::invalid_argument("Missing event field '" + key + "'");
    return it->second;
}
std::string FieldReader::str(const std::string& key) const { return raw(key); }
std::string FieldReader::strOr(const std::string& key, const std::string& fallback) const {
    return has(key) ? raw(key) : fallback;
}
std::uint64_t FieldReader::u64(const std::string& key) const { return parseNumber<std::uint64_t>(raw(key), key); }
std::int64_t FieldReader::i64(const std::string& key) const { return parseNumber<std::int64_t>(raw(key), key); }
float FieldReader::f32(const std::string& key) const { return parseNumber<float>(raw(key), key); }
double FieldReader::f64(const std::string& key) const { return parseNumber<double>(raw(key), key); }
bool FieldReader::boolean(const std::string& key) const {
    const auto& value = raw(key);
    if (value == "1") return true;
    if (value == "0") return false;
    throw std::invalid_argument("Malformed boolean for field '" + key + "'");
}

// ---- EventTypeRegistry -------------------------------------------------------

void EventTypeRegistry::insert(EventTypeInfo info) {
    if (info.name.empty() || info.name.find_first_of(std::string(" \t\r\n\0", 5)) != std::string::npos) {
        throw std::invalid_argument("Invalid event type name");
    }
    if (byType_.count(info.type) || byName_.count(info.name)) {
        throw std::invalid_argument("Event type already registered: " + info.name);
    }
    byName_.emplace(info.name, info.type);
    const auto type = info.type;
    byType_.emplace(type, std::move(info));
}

const EventTypeInfo* EventTypeRegistry::find(const std::type_index& type) const {
    const auto it = byType_.find(type);
    return it == byType_.end() ? nullptr : &it->second;
}
const EventTypeInfo* EventTypeRegistry::find(const std::string& name) const {
    const auto it = byName_.find(name);
    return it == byName_.end() ? nullptr : find(it->second);
}

std::optional<std::vector<std::string>> EventTypeRegistry::serialize(const std::any& payload) const {
    const auto* info = find(std::type_index(payload.type()));
    if (!info) return std::nullopt;
    return info->serialize(payload);
}

std::optional<std::any> EventTypeRegistry::deserialize(const std::string& name,
                                                       const std::vector<std::string>& tokens) const {
    const auto* info = find(name);
    if (!info) return std::nullopt;
    try {
        return info->deserialize(FieldReader(tokens));
    } catch (const std::invalid_argument&) {
        return std::nullopt;
    }
}

} // namespace engine::event
