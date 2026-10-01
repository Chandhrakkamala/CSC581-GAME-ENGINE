// Headless demo server (Project 2, Sections 2, 4, 5). No SDL window.
//
//   net_demo_server                 client-server (Sections 2 and 4)
//   net_demo_server --p2p           hybrid peer-to-peer (Section 5, option 1)
//   net_demo_server --lobby-only    address book only (Section 5, option 2)
//
// Press Ctrl+C to stop.
#include "DemoWorld.hpp"
#include "engine/net/GameServer.hpp"

#include <csignal>
#include <cstring>
#include <iostream>

namespace {
engine::net::GameServer* g_server = nullptr;

void onSignal(int) {
    if (g_server) g_server->stop();  // only sets atomic flags: signal-safe
}
}

int main(int argc, char** argv) {
    engine::net::ServerConfig config;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--p2p") == 0) {
            config.mode = engine::net::ServerMode::PeerToPeer;
        } else if (std::strcmp(argv[i], "--lobby-only") == 0) {
            config.mode = engine::net::ServerMode::LobbyOnly;
        } else if (std::strcmp(argv[i], "--quiet") == 0) {
            config.verbose = false;
        } else {
            std::cout << "Usage: net_demo_server [--p2p | --lobby-only] [--quiet]\n";
            return 1;
        }
    }
    config.platforms = demo::movingPlatforms();

    try {
        engine::net::GameServer server(config);
        g_server = &server;
        std::signal(SIGINT, onSignal);
        std::signal(SIGTERM, onSignal);
        server.run();
        g_server = nullptr;
    } catch (const std::exception& error) {
        std::cerr << "Server failed: " << error.what()
                  << "\n(Is another server already using these ports?)\n";
        return 1;
    }
    return 0;
}
