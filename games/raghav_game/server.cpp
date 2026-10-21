#include "RelicRunNetworkConfig.hpp"
#include "engine/net/GameServer.hpp"

#include <csignal>
#include <iostream>
#include <string>

namespace {
engine::net::GameServer* activeServer = nullptr;

void stopServer(int) {
    if (activeServer) activeServer->stop();
}
}

int main(int argc, char** argv) {
    engine::net::ServerConfig config;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--p2p") {
            config.mode = engine::net::ServerMode::PeerToPeer;
        } else if (std::string(argv[i]) == "--format" && i+1<argc) {
            auto format=engine::net::parseFormat(argv[++i]);
            if (!format) { std::cerr<<"Format must be text or binary\n"; return 1; }
            config.format=*format;
        } else {
            std::cerr << "Usage: raghav_server [--p2p] [--format text|binary]\n";
            return 1;
        }
    }
    config.platforms.push_back(raghav_game::movingPlatformPath());
    config.platforms.push_back(raghav_game::liftPath());
    config.levelVersion=raghav_game::kLevelVersion;
    const auto patrol = raghav_game::patrolPath();
    try {
        engine::net::GameServer server(config);
        raghav_game::buildLevel(server.scene());
        server.setSimulation([patrol](float, int64_t timeUs,
                                      const std::vector<engine::net::EntityState>&) {
            auto enemy = patrol.stateAt(timeUs);
            enemy.kind = engine::net::EntityKind::Object;
            return std::vector<engine::net::EntityState>{enemy};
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
