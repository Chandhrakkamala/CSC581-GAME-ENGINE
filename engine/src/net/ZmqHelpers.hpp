#pragma once
// Internal to the engine's networking code; not part of the public API.
#include <zmq.hpp>

#include <chrono>
#include <optional>
#include <string>

namespace engine::net::detail {

// Every socket gets linger 0: on shutdown, unsent messages are dropped instead
// of blocking the context (and the program) from closing.
inline zmq::socket_t makeSocket(zmq::context_t& context, zmq::socket_type type) {
    zmq::socket_t socket(context, type);
    socket.set(zmq::sockopt::linger, 0);
    return socket;
}

inline bool sendText(zmq::socket_t& socket, const std::string& text,
                     zmq::send_flags flags = zmq::send_flags::none) {
    const auto result = socket.send(zmq::buffer(text), flags);
    return result.has_value();
}

// Receives without waiting; nullopt if nothing is queued.
inline std::optional<std::string> tryRecvText(zmq::socket_t& socket) {
    zmq::message_t message;
    const auto result = socket.recv(message, zmq::recv_flags::dontwait);
    if (!result) return std::nullopt;
    return message.to_string();
}

// Waits up to timeoutMs for a message; nullopt on timeout.
inline std::optional<std::string> recvText(zmq::socket_t& socket, int timeoutMs) {
    zmq::pollitem_t item{socket.handle(), 0, ZMQ_POLLIN, 0};
    zmq::poll(&item, 1, std::chrono::milliseconds(timeoutMs));
    if (!(item.revents & ZMQ_POLLIN)) return std::nullopt;
    return tryRecvText(socket);
}

} // namespace engine::net::detail
