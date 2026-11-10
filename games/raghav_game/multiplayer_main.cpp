#include "RelicRun.hpp"
#include "CaptureRun.hpp"
#include "RelicRunNetworkConfig.hpp"
#include "RelicRunNetwork.hpp"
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
    engine::net::WireFormat format = engine::net::WireFormat::Text;
    raghav_game::CaptureRun capture;
};

bool parseOptions(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--p2p") {
            options.p2p = true;
        } else if (arg == "--host" && i + 1 < argc) {
            options.host = argv[++i];
        } else if (arg == "--advertise" && i + 1 < argc) {
            options.advertise = argv[++i];
        } else if (arg == "--format" && i + 1 < argc) {
            auto format = engine::net::parseFormat(argv[++i]);
            if (!format) {
                return false;
            }
            options.format = *format;
        } else if (arg == "--frames" && i + 1 < argc) {
            try {
                options.capture.setLimit(argv[++i]);
            } catch (...) {
                return false;
            }
        } else if (arg == "--capture" && i + 1 < argc) {
            options.capture.path = argv[++i];
        } else {
            return false;
        }
    }
    return options.capture.path.empty() || options.capture.limit;
}

void drawText(SDL_Renderer* renderer, const std::string& text, float x, float y) {
    SDL_SetRenderDrawColor(renderer, 220, 230, 235, 255);
    SDL_RenderDebugText(renderer, x, y, text.c_str());
}
} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options)) {
        std::cerr << "Usage: raghav_multiplayer [--p2p] [--format text|binary] [--host SERVER_IP] "
                     "[--advertise THIS_IP] [--frames N] [--capture FILE.bmp]\n";
        return 1;
    }
    if (options.p2p) {
        std::cerr << "Relic Run M4 requires client-server event transport; run without --p2p.\n";
        return 1;
    }

    engine::Engine app("Relic Run Multiplayer", 1280, 720);
    if (!app.initialize()) {
        return 1;
    }
    engine::Scaling::setReferenceSize(1920, 1080);
    engine::Scaling::setMode(engine::Scaling::Mode::Proportional);
    app.setMaxFrameRate(144);
    raghav_game::RelicRun game(app);

    engine::net::SessionConfig config;
    config.serverHost = options.host;
    config.advertiseHost = options.advertise;
    config.format = options.format;
    config.levelVersion = raghav_game::kLevelVersion;
    std::unique_ptr<engine::net::NetworkSession> session =
        options.p2p ? engine::net::makePeerSession(config) : engine::net::makeClientSession(config);
    session->start(app.gameTimeline());
    game.setNetworked();
    engine::time::Timeline eventTime(app.realTimeline(), 1000);
    raghav_game::RelicRunNetwork events(
        game.world(), eventTime, [&](const engine::net::Message& m) { session->sendEvent(m); });

    std::vector<engine::net::EntityState> nextRemote;
    engine::thread::FrameScheduler scheduler;
    scheduler.addTask([&](float dt) {
        events.pump();
        game.update(dt);
        events.pump(); // a switch contact raised by this frame may send now
        const uint32_t id = session->localId();
        if (id != 0) {
            session->setLocalState(
                engine::net::toState(game.player(), id, engine::net::EntityKind::Player));
            if (game.takeReset()) {
                session->sendNow();
            }
        }
    });
    scheduler.addTask([&](float) { nextRemote = session->remoteEntities(); });
    scheduler.start();
    std::size_t maxPeers = 0;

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
            if (isKeyJustPressed(SDL_SCANCODE_1)) {
                app.setTimeScale(0.5);
            }
            if (isKeyJustPressed(SDL_SCANCODE_2)) {
                app.setTimeScale(1.0);
            }
            if (isKeyJustPressed(SDL_SCANCODE_3)) {
                app.setTimeScale(2.0);
            }

            const uint32_t id = session->localId();
            if (id != 0) {
                game.setPlayerId(id);
                events.assignPlayer(id);
            }
            for (const auto& message : session->drainEvents()) {
                events.receive(message);
            }
            scheduler.runFrame(dt);

            std::vector<std::pair<uint32_t, engine::Entity>> remotePlayers;
            std::vector<raghav_game::RelicRun::MovingPlatform> platforms;
            std::optional<engine::Entity> patrol;
            for (const auto& state : nextRemote) {
                events.applyBaseline(state);
                if (state.kind == engine::net::EntityKind::Player) {
                    remotePlayers.emplace_back(state.id, engine::net::toEntity(state));
                } else if (state.kind == engine::net::EntityKind::Platform) {
                    platforms.push_back({state.id, engine::net::toEntity(state)});
                } else if (state.kind == engine::net::EntityKind::Object &&
                           state.id == raghav_game::kPatrolNetworkId) {
                    patrol = engine::net::toEntity(state);
                }
            }
            game.setRemoteStates(remotePlayers, platforms, patrol);
        },
        [&](SDL_Renderer* renderer, int width, int height) {
            game.render(renderer, width, height);
            char speed[128];
            std::snprintf(speed, sizeof speed, "speed x%.1f%s", app.timeScale(),
                          app.isPaused() ? " | PAUSED" : "");
            drawText(renderer, session->statusText(), 70.0f, 166.0f);
            drawText(renderer, speed, 460.0f, 166.0f);
            std::size_t peers = 0;
            for (const auto& state : nextRemote) {
                if (state.kind == engine::net::EntityKind::Player) {
                    ++peers;
                }
            }
            if (peers > maxPeers) {
                maxPeers = peers;
            }
            if (options.capture.rendered(renderer)) {
                std::cout << "local_id=" << session->localId() << " remote_players=" << peers
                          << " max_remote_players=" << maxPeers << '\n';
                app.stop();
            }
        });

    scheduler.stop();
    session->stop();
    return ok && !options.capture.failed ? 0 : 1;
}
