// Demo client for Project 2 (all sections).
//
//   net_demo_client                    client-server (Sections 2 and 4)
//   net_demo_client --p2p              hybrid peer (Section 5, option 1)
//   net_demo_client --decentralized    peer with no authority (Section 5, option 2)
//     options: --host <server>  --advertise <my address>  --no-sync  --clock-skew-ms <n>
//
// Controls: A/D or arrows move, Space/W jump, P pause, 1/2/3 = 0.5x/1x/2x,
//           O toggle pixel/proportional scaling, Esc quit.
//
// Section 1: every moving thing uses dt from the engine's game timeline.
// Section 3: each frame runs two tasks in parallel with FrameScheduler:
//            world task (main thread): pull network state, prepare the world,
//            player task (worker):     keyboard input -> character changes.
// Sections 2/4/5: the NetworkSession sends our character and returns everyone
//            else; the same game code works in every architecture.
#include "DemoWorld.hpp"
#include "engine/Collision.hpp"
#include "engine/Engine.hpp"
#include "engine/Input.hpp"
#include "engine/Physics.hpp"
#include "engine/Scaling.hpp"
#include "engine/net/NetworkSession.hpp"
#include "engine/thread/FrameScheduler.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace {

constexpr float kMoveSpeed = 300.0f;
constexpr float kJumpVelocity = -720.0f;
constexpr float kGravity = 1600.0f;

struct Options {
    bool p2p = false;
    bool decentralized = false;
    std::string host = "localhost";
    std::string advertise = "localhost";
    bool clockSync = true;
    int64_t clockSkewMs = 0;
};

bool parseOptions(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const bool hasValue = i + 1 < argc;
        if (arg == "--p2p") options.p2p = true;
        else if (arg == "--decentralized") options.p2p = options.decentralized = true;
        else if (arg == "--no-sync") options.clockSync = false;
        else if (arg == "--host" && hasValue) options.host = argv[++i];
        else if (arg == "--advertise" && hasValue) options.advertise = argv[++i];
        else if (arg == "--clock-skew-ms" && hasValue) options.clockSkewMs = std::atoll(argv[++i]);
        else return false;
    }
    return true;
}

// Keyboard state captured on the main thread (SDL is main-thread only) and
// handed to the player task.
struct InputSnapshot {
    bool left = false;
    bool right = false;
    bool jump = false;
};

// A moving platform's position this frame and last frame, so a character
// standing on it can be carried along.
struct PlatformMotion {
    engine::Entity now{0.0f, 0.0f, 0.0f, 0.0f};
    float dx = 0.0f, dy = 0.0f;
};

void fillRect(SDL_Renderer* renderer, const engine::Entity& e, int w, int h) {
    e.render(renderer, w, h);
}

void text(SDL_Renderer* renderer, float x, float y, const std::string& line, SDL_Color color = {235, 235, 240, 255}) {
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderDebugText(renderer, x, y, line.c_str());
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options)) {
        std::cout << "Usage: net_demo_client [--p2p | --decentralized] [--host H] [--advertise H]\n"
                     "                       [--no-sync] [--clock-skew-ms N]\n";
        return 1;
    }

    engine::Engine app("Project 2 Demo", static_cast<int>(demo::kWorldWidth),
                       static_cast<int>(demo::kWorldHeight));
    if (!app.initialize()) return 1;
    app.setMaxFrameRate(144);
    engine::Physics::setGravity(kGravity);

    // ---- networking ----------------------------------------------------------
    engine::net::SessionConfig netConfig;
    netConfig.serverHost = options.host;
    netConfig.advertiseHost = options.advertise;
    netConfig.decentralized = options.decentralized;
    netConfig.platforms = demo::movingPlatforms();
    netConfig.clockSync = options.clockSync;
    netConfig.clockSkewUs = options.clockSkewMs * 1000;
    std::unique_ptr<engine::net::NetworkSession> session =
        options.p2p ? engine::net::makePeerSession(netConfig) : engine::net::makeClientSession(netConfig);
    session->start(app.gameTimeline());

    // ---- world state -----------------------------------------------------------
    const std::vector<engine::Entity> solids = demo::staticPlatforms();

    engine::Entity player(100.0f, 560.0f, 40.0f, 56.0f, SDL_Color{160, 160, 160, 255});
    player.affectedByGravity = true;
    bool grounded = false;
    uint32_t standingOn = 0;  // id of the moving platform under us, 0 = none
    bool spawned = false;

    // Written by the world task, read by the player task on the NEXT frame and
    // by rendering after the join: no data is read while being written.
    std::map<uint32_t, PlatformMotion> platforms;          // world task output
    std::map<uint32_t, PlatformMotion> platformsForFrame;  // player task input
    std::vector<engine::net::EntityState> remotePlayers;   // world task output
    InputSnapshot input;                                   // main -> player task

    // ---- Section 3: two tasks per frame -----------------------------------------
    engine::thread::FrameScheduler scheduler;

    // Task 0 runs on the main thread: world objects.
    scheduler.addTask([&](float) {
        std::map<uint32_t, PlatformMotion> next;
        std::vector<engine::net::EntityState> players;
        for (const engine::net::EntityState& state : session->remoteEntities()) {
            if (state.kind == engine::net::EntityKind::Platform) {
                PlatformMotion motion{engine::net::toEntity(state)};
                if (const auto it = platforms.find(state.id); it != platforms.end()) {
                    motion.dx = state.x - it->second.now.x;
                    motion.dy = state.y - it->second.now.y;
                }
                next[state.id] = motion;
            } else if (state.kind == engine::net::EntityKind::Player) {
                players.push_back(state);
            }
        }
        platforms = std::move(next);
        remotePlayers = std::move(players);
    });

    // Task 1 runs on a worker thread: keyboard input -> character changes.
    scheduler.addTask([&](float dt) {
        const uint32_t id = session->localId();
        if (id != 0 && !spawned) {
            player.color = demo::playerColor(id);
            player.x = 100.0f + static_cast<float>(id % 6) * 170.0f;
            player.y = 500.0f;
            spawned = true;
        }

        // Ride the moving platform we stood on last frame. Its motion comes
        // from the server/world timeline; our own movement from our timeline.
        if (standingOn != 0) {
            if (const auto it = platformsForFrame.find(standingOn); it != platformsForFrame.end()) {
                player.x += it->second.dx;
                player.y += it->second.dy;
            }
        }

        player.velocityX = 0.0f;
        if (input.left) player.velocityX -= kMoveSpeed;
        if (input.right) player.velocityX += kMoveSpeed;
        if (input.jump && grounded) {
            player.velocityY = kJumpVelocity;
            grounded = false;
        }

        const float previousBottom = player.y + player.height;
        engine::Physics::step({&player}, dt);
        player.update(dt);
        if (player.x < 0.0f) player.x = 0.0f;
        if (player.x + player.width > demo::kWorldWidth) player.x = demo::kWorldWidth - player.width;

        // Land on anything we fell onto from above.
        grounded = false;
        standingOn = 0;
        auto tryLand = [&](const engine::Entity& solid, uint32_t platformId) {
            const float top = solid.y;
            const float bottom = player.y + player.height;
            const bool overlapsX = player.x < solid.x + solid.width && player.x + player.width > solid.x;
            if (overlapsX && player.velocityY >= 0.0f && previousBottom <= top + 2.0f && bottom >= top) {
                player.y = top - player.height;
                player.velocityY = 0.0f;
                grounded = true;
                standingOn = platformId;
            }
        };
        for (const engine::Entity& solid : solids) tryLand(solid, 0);
        for (const auto& [platformId, motion] : platformsForFrame) tryLand(motion.now, platformId);

        if (player.y > demo::kWorldHeight) {  // fell off the world: respawn
            player.x = 100.0f;
            player.y = 500.0f;
            player.velocityY = 0.0f;
        }

        session->setLocalState(engine::net::toState(player, id, engine::net::EntityKind::Player));
    });

    scheduler.start();

    // ---- loop --------------------------------------------------------------------
    const bool ok = app.run(
        [&](float dt) {
            using engine::Input::isKeyJustPressed;
            using engine::Input::isKeyPressed;

            // Main thread: engine-level controls (Section 1.4).
            if (isKeyJustPressed(SDL_SCANCODE_ESCAPE)) {
                app.stop();
                return;
            }
            if (isKeyJustPressed(SDL_SCANCODE_P)) app.togglePause();
            if (isKeyJustPressed(SDL_SCANCODE_1)) app.setTimeScale(0.5);
            if (isKeyJustPressed(SDL_SCANCODE_2)) app.setTimeScale(1.0);
            if (isKeyJustPressed(SDL_SCANCODE_3)) app.setTimeScale(2.0);
            if (isKeyJustPressed(SDL_SCANCODE_O)) engine::Scaling::toggleMode();

            // Snapshot input for the player task; ignore gameplay keys while
            // paused so a jump pressed during a pause does not fire on unpause.
            input = {};
            if (!app.isPaused()) {
                input.left = isKeyPressed(SDL_SCANCODE_A) || isKeyPressed(SDL_SCANCODE_LEFT);
                input.right = isKeyPressed(SDL_SCANCODE_D) || isKeyPressed(SDL_SCANCODE_RIGHT);
                input.jump = isKeyJustPressed(SDL_SCANCODE_SPACE) || isKeyJustPressed(SDL_SCANCODE_W) ||
                             isKeyJustPressed(SDL_SCANCODE_UP);
            }
            platformsForFrame = platforms;  // last frame's world, stable during this frame

            scheduler.runFrame(dt);  // fork: both tasks in parallel; join: both done
        },
        [&](SDL_Renderer* renderer, int width, int height) {
            SDL_SetRenderDrawColor(renderer, 24, 26, 34, 255);
            SDL_RenderClear(renderer);

            for (const engine::Entity& solid : solids) fillRect(renderer, solid, width, height);
            for (const auto& [id, motion] : platforms) fillRect(renderer, motion.now, width, height);

            for (const engine::net::EntityState& state : remotePlayers) {
                const engine::Entity other = engine::net::toEntity(state);
                fillRect(renderer, other, width, height);
                const SDL_FPoint label = engine::Scaling::toScreenPoint({other.x, other.y - 12.0f}, width, height);
                text(renderer, label.x, label.y, "#" + std::to_string(state.id));
            }

            fillRect(renderer, player, width, height);
            const SDL_FPoint label = engine::Scaling::toScreenPoint({player.x, player.y - 12.0f}, width, height);
            text(renderer, label.x, label.y, session->localId() ? "you #" + std::to_string(session->localId()) : "you");

            char timeLine[128];
            std::snprintf(timeLine, sizeof timeLine, "speed x%.1f %s | game time %.2fs", app.timeScale(),
                          app.isPaused() ? "| PAUSED" : "",
                          static_cast<double>(app.gameTimeline().getTime()) / 1e6);
            text(renderer, 12.0f, 12.0f, session->statusText());
            text(renderer, 12.0f, 26.0f, timeLine);
            text(renderer, 12.0f, 40.0f, "A/D move  Space jump  P pause  1/2/3 speed  O scaling  Esc quit",
                 SDL_Color{150, 150, 160, 255});
        });

    scheduler.stop();
    session->stop();
    return ok ? 0 : 1;
}
