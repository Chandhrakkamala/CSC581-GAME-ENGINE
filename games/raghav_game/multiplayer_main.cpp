#include "RelicRun.hpp"
#include "RelicRunNetworkConfig.hpp"
#include "engine/Engine.hpp"
#include "engine/Input.hpp"
#include "engine/Scaling.hpp"
#include "engine/net/NetworkSession.hpp"
#include "engine/thread/FrameScheduler.hpp"

#include <cstdio>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {
struct Options {
    bool p2p = false;
    std::string host = "localhost";
    std::string advertise = "localhost";
};

bool parseOptions(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--p2p") options.p2p = true;
        else if (arg == "--host" && i + 1 < argc) options.host = argv[++i];
        else if (arg == "--advertise" && i + 1 < argc) options.advertise = argv[++i];
        else return false;
    }
    return true;
}

void drawText(SDL_Renderer* renderer, const std::string& text, float x, float y) {
    SDL_SetRenderDrawColor(renderer, 220, 230, 235, 255);
    SDL_RenderDebugText(renderer, x, y, text.c_str());
}
}

int main(int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options)) {
        std::cerr << "Usage: raghav_multiplayer [--p2p] [--host SERVER_IP] [--advertise THIS_IP]\n";
        return 1;
    }

    engine::Engine app("Relic Run Multiplayer");
    if (!app.initialize()) return 1;
    app.setMaxFrameRate(144);
    raghav_game::RelicRun game(app);

    engine::net::SessionConfig config;
    config.serverHost = options.host;
    config.advertiseHost = options.advertise;
    std::unique_ptr<engine::net::NetworkSession> session =
        options.p2p ? engine::net::makePeerSession(config)
                    : engine::net::makeClientSession(config);
    session->start(app.gameTimeline());

    std::vector<engine::net::EntityState> nextRemote;
    engine::thread::FrameScheduler scheduler;
    scheduler.addTask([&](float dt) {
        if (!app.isPaused()) game.update(dt);
        const uint32_t id = session->localId();
        if (id != 0) {
            session->setLocalState(engine::net::toState(
                game.player(), id, engine::net::EntityKind::Player));
        }
    });
    scheduler.addTask([&](float) { nextRemote = session->remoteEntities(); });
    scheduler.start();

    const bool ok = app.run(
        [&](float dt) {
            using engine::Input::isKeyJustPressed;
            if (isKeyJustPressed(SDL_SCANCODE_ESCAPE)) {
                app.stop();
                return;
            }
            if (isKeyJustPressed(SDL_SCANCODE_P)) {
                app.togglePause();
                session->sendNow();
            }
            if (isKeyJustPressed(SDL_SCANCODE_1)) app.setTimeScale(0.5);
            if (isKeyJustPressed(SDL_SCANCODE_2)) app.setTimeScale(1.0);
            if (isKeyJustPressed(SDL_SCANCODE_3)) app.setTimeScale(2.0);
            if (isKeyJustPressed(SDL_SCANCODE_O)) engine::Scaling::toggleMode();

            const uint32_t id = session->localId();
            if (id != 0) game.setPlayerId(id);
            scheduler.runFrame(dt);

            std::vector<engine::Entity> remotePlayers;
            std::vector<raghav_game::RelicRun::MovingPlatform> platforms;
            std::optional<engine::Entity> patrol;
            for (const auto& state : nextRemote) {
                if (state.kind == engine::net::EntityKind::Player) {
                    remotePlayers.push_back(engine::net::toEntity(state));
                } else if (state.kind == engine::net::EntityKind::Platform) {
                    platforms.push_back({state.id, engine::net::toEntity(state)});
                } else if (state.kind == engine::net::EntityKind::Object &&
                           state.id == raghav_game::kPatrolNetworkId) {
                    patrol = engine::net::toEntity(state);
                }
            }
            game.setRemoteWorld(std::move(remotePlayers), std::move(platforms), std::move(patrol));
        },
        [&](SDL_Renderer* renderer, int width, int height) {
            game.render(renderer, width, height);
            char speed[128];
            std::snprintf(speed, sizeof speed, "speed x%.1f%s", app.timeScale(),
                          app.isPaused() ? " | PAUSED" : "");
            drawText(renderer, session->statusText(), 70.0f, 124.0f);
            drawText(renderer, speed, 460.0f, 124.0f);
        });

    scheduler.stop();
    session->stop();
    return ok ? 0 : 1;
}
