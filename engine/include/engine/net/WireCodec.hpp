#pragma once
#include "engine/net/Message.hpp"

namespace engine::net {
enum class WireFormat { Text, Binary };
const char* formatName(WireFormat format);
std::optional<WireFormat> parseFormat(const std::string& name);
std::string encodeWire(const Message& message, WireFormat format);
std::optional<Message> decodeWire(const std::string& bytes);
}
