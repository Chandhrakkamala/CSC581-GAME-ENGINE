// Vampire Survivors: multiplayer client (Project 2, all sections).
//
//   chandhra_game               client-server (start chandhra_server first)
//   chandhra_game --p2p         hybrid peer-to-peer (start chandhra_server --p2p first)
//   chandhra_game --offline     single player, no server (bats run locally)
//     options: --host <server IP>   --advertise <this laptop's IP, peer mode>
//
// Controls (all through the Homework 1 input system):
//   WASD / arrows  move          Space  hop
//   P  pause / un-pause          1 / 2 / 3  speed 0.5x / 1x / 2x
//   O  pixel / proportional scaling                    Esc  quit
//
// How the project sections appear in this game:
//   Section 1  Survivor, hop, and wing animation move by game-time dt, so P
//              and 1/2/3 affect them without changing any object. Local
//              timelines: the survival timer (anchored to real time, paused
//              with the game) and the caught-screen pulse (anchored to game
//              time, starting at the moment of death).
//   Section 2  Every client is one player; the server owns the two bats.
//   Section 3  Two frame tasks run in parallel (FrameScheduler): the world
//              task on the main thread, keyboard input + survivor on a worker.
//   Section 4  This client's messages follow its own game time; the bats
//              follow the server's timeline, the same for every player.
//   Section 5  With --p2p, survivors go directly between peers.
#include "VampireEntities.hpp"
#include "VampireWorld.hpp"

#include "engine/Engine.hpp"
#include "engine/Input.hpp"
#include "engine/Physics.hpp"
#include "engine/Scaling.hpp"
#include "engine/net/NetworkSession.hpp"
#include "engine/thread/FrameScheduler.hpp"
#include "engine/time/Timeline.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace {

using engine::net::EntityState;
using engine::time::Timeline;

struct Options {
    bool p2p = false;
    bool offline = false;
    std::string host = "localhost";
    std::string advertise = "localhost";
};

bool parseOptions(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const bool hasValue = i + 1 < argc;
        if (arg == "--p2p") options.p2p = true;
        else if (arg == "--offline") options.offline = true;
        else if (arg == "--host" && hasValue) options.host = argv[++i];
        else if (arg == "--advertise" && hasValue) options.advertise = argv[++i];
        else return false;
    }
    return !(options.p2p && options.offline);
}

// Keyboard state read on the main thread (SDL is main-thread only) and handed
// to the survivor task on the worker thread.
struct InputSnapshot {
    float moveX = 0.0f;
    float moveY = 0.0f;
    bool hop = false;
};

} // namespace

int main(int argc, char** argv) {
    using namespace vampire;

    Options options;
    if (!parseOptions(argc, argv, options)) {
        std::cout << "Usage: chandhra_game [--p2p | --offline] [--host <server IP>] [--advertise <my IP>]\n";
        return 1;
    }

    engine::Engine app("Vampire Survivors", static_cast<int>(kWorldWidth), static_cast<int>(kWorldHeight));
    if (!app.initialize()) return 1;
    app.setMaxFrameRate(144);
    engine::Physics::setGravity(kHopGravity);

    // ---- networking (Sections 2, 4, 5) -------------------------------------------
    // The game talks to one NetworkSession; only this choice differs between
    // client-server and peer-to-peer.
    std::unique_ptr<engine::net::NetworkSession> session;
    if (!options.offline) {
        engine::net::SessionConfig netConfig;
        netConfig.serverHost = options.host;
        netConfig.advertiseHost = options.advertise;
        session = options.p2p ? engine::net::makePeerSession(netConfig)
                              : engine::net::makeClientSession(netConfig);
        session->start(app.gameTimeline());  // send rate follows OUR game time
    }
    auto myId = [&]() -> uint32_t { return session ? session->localId() : 1u; };
    auto paused = [&]() { return app.isPaused(); };

    // Sprite sheets for the survivors (Nyx) and bats (Bigfella), from assets/.
    // Loaded on the first frame, since that is when the renderer exists.
    Sprite nyx;
    Sprite bigfella;
    bool spritesLoaded = false;

    // ---- world -----------------------------------------------------------------------
    const Graveyard graveyard = makeGraveyard();
    const SDL_FRect field = fieldRect();

    SurvivorEntity player(0.0f, 0.0f, kSurvivorSize, kSurvivorSize, playerColor(1));
    engine::Entity hop(0.0f, 0.0f, 1.0f, 1.0f, SDL_Color{0, 0, 0, 0});  // hop height, via engine gravity
    hop.affectedByGravity = true;
    const std::vector<engine::Entity*> gravityEntities{&hop};
    bool grounded = true;
    bool spawned = false;  // placed at our spawn point once our id is known

    // Current run. Local timelines (Section 1):
    //   survival: anchored to REAL time (milliseconds) and paused together with
    //     the game. Real time, not game time, because the bats are shared and
    //     move on the server's time: a 2x player must not earn time twice as
    //     fast. Pausing stops it, so pausing cannot pad a score.
    //   caught: anchored to GAME time (milliseconds), zero at the moment of
    //     death; drives the caught-screen pulse, so the pulse pauses and
    //     changes speed with the game (replacing the old SDL_GetTicksNS()).
    bool alive = true;
    double finalSeconds = 0.0;
    std::unique_ptr<Timeline> survival = std::make_unique<Timeline>(app.realTimeline(), 1'000'000);
    std::unique_ptr<Timeline> caught;
    auto currentSeconds = [&]() {
        return alive ? static_cast<double>(survival->getTime()) / 1000.0 : finalSeconds;
    };

    auto spawn = [&]() {
        const SDL_FPoint p = spawnPoint(myId());
        player.x = p.x;
        player.y = p.y;
        player.velocityX = player.velocityY = 0.0f;
        player.hopOffset = 0.0f;
        player.color = playerColor(myId());
        hop.y = 0.0f;
        hop.velocityY = 0.0f;
        grounded = true;
    };

    auto startRun = [&]() {
        spawn();
        alive = true;
        finalSeconds = 0.0;
        survival = std::make_unique<Timeline>(app.realTimeline(), 1'000'000);
        caught.reset();
    };

    // Offline only: the bats run here instead of on a server.
    BatSwarm localBats;

    // ---- data passed between the frame tasks -------------------------------------------
    // Written by the world task, read by the survivor task on the NEXT frame
    // (a stable copy made before the frame starts) and by rendering after the
    // join, so nothing is ever read while it is being written.
    std::vector<EntityState> bats;            // world task output
    std::vector<EntityState> batsForFrame;    // survivor task input
    std::vector<EntityState> otherPlayers;    // world task output
    std::map<uint32_t, VampireBatEntity> batVisuals;  // wing animation per bat
    EntityState me;                           // survivor task output
    EntityState meForFrame;                   // world task input
    InputSnapshot input;                      // main thread -> survivor task
    // Set when our state changes in a way others must see at once (paused,
    // un-paused, caught). After the frame, the main thread calls
    // sendNow(): a paused game sends nothing on its game-time schedule.
    bool announce = false;

    // ---- Section 3: two tasks per frame ---------------------------------------------------
    engine::thread::FrameScheduler scheduler;

    // Task 0 (main thread): the world. Bats and other players.
    scheduler.addTask([&](float dt) {
        std::vector<EntityState> nextBats;
        std::vector<EntityState> players;
        if (session) {
            for (const EntityState& state : session->remoteEntities()) {
                if (isBat(state)) nextBats.push_back(state);
                else if (state.kind == engine::net::EntityKind::Player) players.push_back(state);
            }
        } else {
            // Offline: bats chase us, on OUR game time (so they pause with us).
            localBats.update(dt, {meForFrame});
            nextBats = localBats.states();
        }

        // Positions come from the server; the animation runs locally, in game time.
        std::map<uint32_t, VampireBatEntity> nextVisuals;
        for (const EntityState& state : nextBats) {
            auto it = batVisuals.find(state.id);
            // New bat: start its animation at the offset the server gave it ("seed=1.7"),
            // so the two bats do not animate in step.
            float seed = 0.0f;
            if (const auto pos = state.extra.find("seed="); pos != std::string::npos) {
                seed = std::strtof(state.extra.c_str() + pos + 5, nullptr);
            }
            VampireBatEntity visual = it != batVisuals.end() ? it->second
                                                             : VampireBatEntity(0, 0, 0, 0, SDL_Color{}, seed);
            visual.x = state.x;
            visual.y = state.y;
            visual.width = state.width;
            visual.height = state.height;
            visual.color = engine::net::unpackColor(state.rgba);
            visual.velocityX = state.velocityX;  // faces the way it flies
            visual.sprite = &bigfella;
            visual.advanceWings(dt);
            nextVisuals.emplace(state.id, visual);
        }

        bats = std::move(nextBats);
        batVisuals = std::move(nextVisuals);
        otherPlayers = std::move(players);
    });

    // Task 1 (worker thread): keyboard input -> survivor changes.
    scheduler.addTask([&](float dt) {
        if (!spawned && (options.offline || session->localId() != 0)) {
            // Joined: appear, and start the run's timer now rather than while
            // we were still connecting.
            spawn();
            spawned = true;
            survival = std::make_unique<Timeline>(app.realTimeline(), 1'000'000);
            if (paused()) survival->pause();
        }

        const bool isPaused = app.isPaused();
        if (alive && !isPaused) {
            // Movement (the original single-player code).
            float moveX = input.moveX;
            float moveY = input.moveY;
            const float moveLen = std::sqrt(moveX * moveX + moveY * moveY);
            if (moveLen > 0.0001f) {
                moveX /= moveLen;
                moveY /= moveLen;
                player.facingX = moveX;
                player.facingY = moveY;
            }
            player.velocityX = moveX * kMoveSpeed;
            player.velocityY = moveY * kMoveSpeed;

            if (input.hop && grounded) {
                hop.velocityY = kHopVelocity;
                grounded = false;
            }
            engine::Physics::step(gravityEntities, dt);
            hop.update(dt);
            if (hop.y >= 0.0f) {
                hop.y = 0.0f;
                hop.velocityY = 0.0f;
                grounded = true;
            }
            player.hopOffset = -hop.y;
            player.update(dt);

            if (player.x < field.x) player.x = field.x;
            if (player.y < field.y) player.y = field.y;
            if (player.x + player.width > field.x + field.w) player.x = field.x + field.w - player.width;
            if (player.y + player.height > field.y + field.h) player.y = field.y + field.h - player.height;
            for (const engine::Entity& stone : graveyard.tombstones) resolveBlocking(player, stone);

            // Caught? This client decides for its own run.
            for (const EntityState& bat : batsForFrame) {
                if (touches(player, bat)) {
                    finalSeconds = currentSeconds();
                    alive = false;
                    caught = std::make_unique<Timeline>(app.gameTimeline(), 1000);
                    // Caught: this player's game is over. The survivor stays
                    // exactly here (tinted red for everyone) and no longer
                    // responds to input; only this client's screen turns red.
                    player.velocityX = player.velocityY = 0.0f;
                    player.hopOffset = 0.0f;
                    hop.y = 0.0f;
                    hop.velocityY = 0.0f;
                    announce = true;
                    std::cout << "Caught! You survived " << finalSeconds << " seconds.\n";
                    break;
                }
            }
        } else {
            player.velocityX = player.velocityY = 0.0f;
        }

        PlayerStatus status;
        status.facingX = player.facingX;
        status.facingY = player.facingY;
        status.hop = player.hopOffset;
        status.alive = alive;
        status.paused = isPaused;
        status.survivalSeconds = currentSeconds();
        status.speed = app.timeScale();
        me = engine::net::toState(player, myId(), engine::net::EntityKind::Player, encodeStatus(status));
        if (session) session->setLocalState(me);
    });

    scheduler.start();
    startRun();

    // ---- game loop ------------------------------------------------------------------------
    const bool ranOk = app.run(
        [&](float dt) {
            using engine::Input::isKeyJustPressed;
            using engine::Input::isKeyPressed;

            // Section 1.4: pause and time scale through the Homework 1 input system.
            if (isKeyJustPressed(SDL_SCANCODE_ESCAPE)) {
                app.stop();
                return;
            }
            if (isKeyJustPressed(SDL_SCANCODE_P)) {
                app.togglePause();
                // The survival timer (anchored to real time) pauses with the game.
                if (app.isPaused()) survival->pause();
                else survival->unpause();
                announce = true;  // the bats must learn at once to ignore / chase us
            }
            if (isKeyJustPressed(SDL_SCANCODE_1)) app.setTimeScale(0.5);
            if (isKeyJustPressed(SDL_SCANCODE_2)) app.setTimeScale(1.0);
            if (isKeyJustPressed(SDL_SCANCODE_3)) app.setTimeScale(2.0);
            if (isKeyJustPressed(SDL_SCANCODE_O)) engine::Scaling::toggleMode();  // was P before Project 2

            const bool paused = app.isPaused();
            // Gameplay keys are ignored while paused, so a hop pressed during
            // a pause does not fire on un-pause.
            input = {};
            if (!paused && alive) {
                if (isKeyPressed(SDL_SCANCODE_A) || isKeyPressed(SDL_SCANCODE_LEFT)) input.moveX -= 1.0f;
                if (isKeyPressed(SDL_SCANCODE_D) || isKeyPressed(SDL_SCANCODE_RIGHT)) input.moveX += 1.0f;
                if (isKeyPressed(SDL_SCANCODE_W) || isKeyPressed(SDL_SCANCODE_UP)) input.moveY -= 1.0f;
                if (isKeyPressed(SDL_SCANCODE_S) || isKeyPressed(SDL_SCANCODE_DOWN)) input.moveY += 1.0f;
                input.hop = isKeyJustPressed(SDL_SCANCODE_SPACE);
            }

            // Stable copies of last frame's results for this frame's tasks.
            batsForFrame = bats;
            meForFrame = me;

            scheduler.runFrame(dt);  // fork: both tasks in parallel; join: both done

            // The frame has produced our new state (with the new paused /
            // caught flag); push it now instead of waiting for the schedule.
            if (announce && session) session->sendNow();
            announce = false;
        },
        [&](SDL_Renderer* renderer, int width, int height) {
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            const SDL_FRect fullWorld{0.0f, 0.0f, kWorldWidth, kWorldHeight};

            // ---- sprites: loaded once, when the renderer first exists ----
            if (!spritesLoaded) {
                nyx.load(renderer, kNyxSheet, kNyxFrames);
                bigfella.load(renderer, kBigfellaSheet, kBigfellaFrames);
                spritesLoaded = true;
            }

            // ---- background: a single color, and the tombstones ----
            drawWorldRect(renderer, fullWorld, SDL_Color{34, 110, 44, 255}, width, height);
            for (const engine::Entity& stone : graveyard.tombstones) {
                stone.render(renderer, width, height);
                const SDL_FRect top{stone.x + stone.width * 0.15f, stone.y - stone.height * 0.12f,
                                    stone.width * 0.7f, stone.height * 0.16f};
                drawWorldRect(renderer, top, SDL_Color{120, 124, 132, 255}, width, height);
            }

            // Idle animation from GAME time: it freezes while paused and
            // follows the speed keys. Everyone's frame is offset by their id
            // so players do not animate in step. A caught survivor stops.
            const int64_t animMs = app.gameTimeline().getTime() / 1000;
            auto nyxFrame = [&](uint32_t id) {
                return static_cast<int>((animMs * static_cast<int64_t>(kNyxFramesPerSecond)) / 1000 + id * 3);
            };

            // ---- other players (tinted red if caught) ----
            for (const EntityState& state : otherPlayers) {
                const PlayerStatus s = decodeStatus(state.extra);
                SurvivorEntity other(state.x, state.y, state.width, state.height, engine::net::unpackColor(state.rgba));
                other.facingX = s.facingX;
                other.facingY = s.facingY;
                other.hopOffset = s.hop;
                other.caught = !s.alive;
                other.sprite = &nyx;
                other.frame = s.alive ? nyxFrame(state.id) : 0;
                other.render(renderer, width, height);
            }

            // ---- us ----
            player.caught = !alive;
            player.sprite = &nyx;
            player.frame = alive ? nyxFrame(myId()) : 0;
            player.render(renderer, width, height);

            // ---- bats ----
            for (const auto& [id, visual] : batVisuals) visual.render(renderer, width, height);

            // ---- game over: this client's screen goes red (other players are unaffected) ----
            // The red fades in over half a second of GAME time, measured by
            // the caught timeline (a local timeline starting at the moment of
            // death), so it also pauses and changes speed with the game.
            if (!alive) {
                const double ms = caught ? static_cast<double>(caught->getTime()) : 500.0;
                const float fade = static_cast<float>(std::min(ms / 500.0, 1.0));
                drawWorldRect(renderer, fullWorld, SDL_Color{190, 0, 0, static_cast<Uint8>(fade * 230.0f)}, width,
                              height);
            }

            // ---- paused: dim the screen ----
            if (app.isPaused()) {
                drawWorldRect(renderer, fullWorld, SDL_Color{0, 0, 0, 120}, width, height);
            }
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
        });

    scheduler.stop();
    if (session) session->stop();
    return ranOk ? 0 : 1;
}
