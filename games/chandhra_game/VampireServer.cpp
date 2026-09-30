// Vampire Survivors headless server (Project 2, Sections 2, 4, and 5 option 1).
// No SDL window. The engine's GameServer does all the networking; this file
// only plugs in the game's shared objects: the two bats.
//
//   chandhra_server          client-server: players are relayed by the server
//   chandhra_server --p2p    hybrid peer-to-peer: players go directly between
//                            peers; the server still owns the bats
//
// Press Ctrl+C to stop.
#include "VampireWorld.hpp"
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
        } else if (std::strcmp(argv[i], "--quiet") == 0) {
            config.verbose = false;
        } else {
            std::cout << "Usage: chandhra_server [--p2p] [--quiet]\n";
            return 1;
        }
    }
    // This game has no moving platforms: its shared objects are the bats.

    // Only ever touched by the server's simulation thread (the hook below
    // always runs on that one thread), so it needs no mutex.
    vampire::BatSwarm bats;

    try {
        engine::net::GameServer server(config);
        // Runs every server tick on the SERVER's timeline, so the bats move
        // at the same speed for everyone, whatever speed each player runs at
        // (Section 4). `players` holds every connected player's state in both
        // client-server and hybrid mode.
        server.setSimulation([&bats](float dt, int64_t, const std::vector<engine::net::EntityState>& players) {
            bats.update(dt, players);
            return bats.states();
        });

        g_server = &server;
        std::signal(SIGINT, onSignal);
        std::signal(SIGTERM, onSignal);
        std::cout << "Vampire Survivors server ("
                  << (config.mode == engine::net::ServerMode::PeerToPeer ? "hybrid peer-to-peer" : "client-server")
                  << "). Ctrl+C to stop.\n";
        server.run();
        g_server = nullptr;
    } catch (const std::exception& error) {
        std::cerr << "Server failed: " << error.what()
                  << "\n(Is another server already using these ports?)\n";
        return 1;
    }
    return 0;
}
