#include "RelicRunNetworkConfig.hpp"
#include "RelicRunNetwork.hpp"
#include "engine/net/GameServer.hpp"

#include <csignal>
#include <iostream>
#include <memory>
#include <string>

namespace {
engine::net::GameServer* activeServer = nullptr;

void stopServer(int) {
    if (activeServer) {
        activeServer->stop();
    }
}
} // namespace

int main(int argc, char** argv) {
    engine::net::ServerConfig config;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--p2p") {
            std::cerr
                << "Relic Run M4 requires client-server event transport; run without --p2p.\n";
            return 1;
        } else if (std::string(argv[i]) == "--format" && i + 1 < argc) {
            auto format = engine::net::parseFormat(argv[++i]);
            if (!format) {
                std::cerr << "Format must be text or binary\n";
                return 1;
            }
            config.format = *format;
        } else {
            std::cerr << "Usage: raghav_server [--p2p] [--format text|binary]\n";
            return 1;
        }
    }
    config.platforms.push_back(raghav_game::movingPlatformPath());
    config.platforms.push_back(raghav_game::liftPath());
    config.levelVersion = raghav_game::kLevelVersion;
    const auto patrol = raghav_game::patrolPath();
    try {
        // The authority outlives the server, including network-thread cleanup
        // if run() exits through an exception.
        std::unique_ptr<raghav_game::RelicRunGateAuthority> gate;
        engine::net::GameServer server(config);
        gate = std::make_unique<raghav_game::RelicRunGateAuthority>(
            [&server](const engine::net::Message& m) { server.publishEvent(m); });
        server.setEventHandler(
            [&gate](std::uint32_t id, const engine::net::Message& m) { gate->receive(id, m); });
        raghav_game::buildLevel(server.scene());
        server.setSimulation([patrol, &gate](float, int64_t timeUs,
                                             const std::vector<engine::net::EntityState>& players) {
            auto enemy = patrol.stateAt(timeUs);
            enemy.kind = engine::net::EntityKind::Object;
            return std::vector<engine::net::EntityState>{enemy, gate->tick(players)};
        });
        activeServer = &server;
        std::signal(SIGINT, stopServer);
        std::signal(SIGTERM, stopServer);
        server.run();
        activeServer = nullptr;
    } catch (const std::exception& error) {
        std::cerr << "Relic Run server failed: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
