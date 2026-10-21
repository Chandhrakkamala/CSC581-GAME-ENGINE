// Vampire Survivors headless server (Milestone 3). No SDL window.
//
//   chandhra_server                    client-server: the server relays players
//   chandhra_server --p2p              hybrid peer-to-peer: players go between
//                                      peers; the server still owns shared objects
//   chandhra_server --format binary    binary snapshots (clients must match)
//
// The engine's GameServer does the networking and keeps its own Scene. This
// file plugs in the game:
//   - the sliding block is handed to the engine as a server-owned platform
//     path (engine MovementPath, ticked by GameServer itself);
//   - the spinning stick and the bats run in this game's own
//     VampireWorld scene through the simulation hook, on the SERVER timeline,
//     so they are in the same place for every client.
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
        } else if (std::strcmp(argv[i], "--format") == 0 && i + 1 < argc) {
            const auto format = engine::net::parseFormat(argv[++i]);
            if (!format) { std::cout << "Unknown format\n"; return 1; }
            config.format = *format;
        } else {
            std::cout << "Usage: chandhra_server [--p2p] [--format text|binary] [--quiet]\n";
            return 1;
        }
    }

    // Only touched by the server's simulation thread (the hook below always
    // runs on that one thread), so it needs no mutex.
    vampire::VampireWorld world(/*authority=*/true, /*withLocalPlayer=*/false);
    config.levelVersion = vampire::kLevelVersion;
    config.platforms = vampire::linearPlatformPaths(world.scene());

    try {
        engine::net::GameServer server(config);
        // Every tick: `players` holds every connected player's latest state
        // (both modes), so the bats can chase the nearest eligible survivor.
        server.setSimulation([&world](float dt, int64_t serverTimeUs,
                                      const std::vector<engine::net::EntityState>& players) {
            world.simulateShared(dt, serverTimeUs, players);
            return world.sharedStates();  // spinning stick + bats
        });

        g_server = &server;
        std::signal(SIGINT, onSignal);
        std::signal(SIGTERM, onSignal);
        std::cout << "Vampire Survivors server ("
                  << (config.mode == engine::net::ServerMode::PeerToPeer ? "hybrid peer-to-peer" : "client-server")
                  << ", " << engine::net::formatName(config.format) << "). Ctrl+C to stop.\n";
        server.run();
        g_server = nullptr;
    } catch (const std::exception& error) {
        std::cerr << "Server failed: " << error.what() << "\n(Is another server already using these ports?)\n";
        return 1;
    }
    return 0;
}
