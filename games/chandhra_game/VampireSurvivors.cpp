// Vampire Survivors: multiplayer client (Project 2, all sections).
//
//   chandhra_game               client-server (start chandhra_server first)
//   chandhra_game --p2p         hybrid peer-to-peer (start chandhra_server --p2p first)
//   chandhra_game --offline     single player, no server (bats run locally)
//     options: --host <server IP>   --advertise <this laptop's IP, peer mode>
//
// Controls (all through the Homework 1 input system):
//   WASD / arrows  move          Space  hop           R  restart after being caught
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

struct LeaderboardRow {
    uint32_t id = 0;
    double seconds = 0.0;
    bool alive = true;
    bool paused = false;
    double speed = 1.0;
    bool self = false;
};

// Text in screen pixels, scaled up so it stays readable at 1080p.
void drawText(SDL_Renderer* renderer, float x, float y, const std::string& text, float scale,
              SDL_Color color = {235, 235, 240, 255}) {
    SDL_SetRenderScale(renderer, scale, scale);
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderDebugText(renderer, x / scale, y / scale, text.c_str());
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
}

void drawTextAtWorld(SDL_Renderer* renderer, SDL_FPoint world, const std::string& text, float scale, int w, int h,
                     SDL_Color color = {235, 235, 240, 255}) {
    const SDL_FPoint screen = engine::Scaling::toScreenPoint(world, w, h);
    drawText(renderer, screen.x, screen.y, text, scale, color);
}

// A player's name, centered above their survivor, in two short lines so
// labels of players standing side by side do not run into each other.
void drawPlayerLabel(SDL_Renderer* renderer, const engine::Entity& survivor, const std::string& name,
                     const std::string& note, float scale, int w, int h, SDL_Color color) {
    const float labelScale = scale * 0.75f;
    const float charWidth = 8.0f * labelScale;  // SDL debug font: 8x8 pixels
    const SDL_FPoint top = engine::Scaling::toScreenPoint({survivor.x + survivor.width * 0.5f, survivor.y}, w, h);
    const float lineHeight = 10.0f * labelScale;
    const float nameY = top.y - lineHeight * (note.empty() ? 1.2f : 2.2f);
    drawText(renderer, top.x - charWidth * static_cast<float>(name.size()) * 0.5f, nameY, name, labelScale, color);
    if (!note.empty()) {
        drawText(renderer, top.x - charWidth * static_cast<float>(note.size()) * 0.5f, nameY + lineHeight, note,
                 labelScale, SDL_Color{200, 200, 205, 255});
    }
}

std::string formatSeconds(double seconds) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%.1fs", seconds);
    return buffer;
}

std::string formatSpeed(double speed) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "x%.1f", speed);
    return buffer;
}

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

    auto restartRun = [&]() {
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
    std::vector<LeaderboardRow> leaderboard;  // world task output
    std::map<uint32_t, VampireBatEntity> batVisuals;  // wing animation per bat
    EntityState me;                           // survivor task output
    EntityState meForFrame;                   // world task input
    InputSnapshot input;                      // main thread -> survivor task
    // Set when our state changes in a way others must see at once (paused,
    // un-paused, caught, restarted). After the frame, the main thread calls
    // sendNow(): a paused game sends nothing on its game-time schedule.
    bool announce = false;

    // ---- Section 3: two tasks per frame ---------------------------------------------------
    engine::thread::FrameScheduler scheduler;

    // Task 0 (main thread): the world. Bats, other players, leaderboard.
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

        // Positions come from the server; wings still flap locally, in game time.
        std::map<uint32_t, VampireBatEntity> nextVisuals;
        for (const EntityState& state : nextBats) {
            auto it = batVisuals.find(state.id);
            // New bat: start its wings at the phase the server gave it ("seed=1.7").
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
            visual.advanceWings(dt);
            nextVisuals.emplace(state.id, visual);
        }

        // Leaderboard: everyone's current run, longest first.
        std::vector<LeaderboardRow> rows;
        for (const EntityState& state : players) {
            const PlayerStatus s = decodeStatus(state.extra);
            rows.push_back({state.id, s.survivalSeconds, s.alive, s.paused, s.speed, false});
        }
        const PlayerStatus mine = decodeStatus(meForFrame.extra);
        rows.push_back({myId(), mine.survivalSeconds, mine.alive, mine.paused, mine.speed, true});
        std::sort(rows.begin(), rows.end(), [](const LeaderboardRow& a, const LeaderboardRow& b) {
            return a.seconds != b.seconds ? a.seconds > b.seconds : a.id < b.id;
        });

        bats = std::move(nextBats);
        batVisuals = std::move(nextVisuals);
        otherPlayers = std::move(players);
        leaderboard = std::move(rows);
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
            for (const engine::Entity& tree : graveyard.trees) resolveBlocking(player, tree);

            // Caught? This client decides for its own run.
            for (const EntityState& bat : batsForFrame) {
                if (touches(player, bat)) {
                    finalSeconds = currentSeconds();
                    alive = false;
                    caught = std::make_unique<Timeline>(app.gameTimeline(), 1000);
                    // Caught: stand still on the field (drawn red) until R.
                    player.velocityX = player.velocityY = 0.0f;
                    player.hopOffset = 0.0f;
                    hop.y = 0.0f;
                    hop.velocityY = 0.0f;
                    announce = true;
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
    restartRun();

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
            if (!alive && !paused && isKeyJustPressed(SDL_SCANCODE_R)) {
                restartRun();
                announce = true;
            }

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
            const float textScale = std::max(1.0f, static_cast<float>(height) / 540.0f);
            const SDL_FRect fullWorld{0.0f, 0.0f, kWorldWidth, kWorldHeight};

            // ---- graveyard (the original drawing) ----
            drawWorldRect(renderer, fullWorld, SDL_Color{0, 0, 0, 255}, width, height);
            constexpr int kStripeCount = 10;
            const float stripeWidth = field.w / static_cast<float>(kStripeCount);
            for (int i = 0; i < kStripeCount; ++i) {
                const SDL_FRect stripe{field.x + stripeWidth * static_cast<float>(i), field.y, stripeWidth, field.h};
                drawWorldRect(renderer, stripe, (i % 2 == 0) ? SDL_Color{24, 74, 30, 255} : SDL_Color{20, 66, 26, 255},
                              width, height);
            }
            constexpr float kFence = 14.0f;
            const SDL_Color fenceColor{70, 52, 34, 255};
            drawWorldRect(renderer, {field.x - kFence, field.y - kFence, field.w + 2.0f * kFence, kFence}, fenceColor, width, height);
            drawWorldRect(renderer, {field.x - kFence, field.y + field.h, field.w + 2.0f * kFence, kFence}, fenceColor, width, height);
            drawWorldRect(renderer, {field.x - kFence, field.y, kFence, field.h}, fenceColor, width, height);
            drawWorldRect(renderer, {field.x + field.w, field.y, kFence, field.h}, fenceColor, width, height);

            for (const engine::Entity& rock : graveyard.rocks) {
                drawWorldCircle(renderer, {rock.x + rock.width * 0.5f, rock.y + rock.height * 0.5f},
                                rock.width * 0.5f, rock.color, width, height, 10);
            }
            for (const engine::Entity& bush : graveyard.bushes) {
                drawWorldCircle(renderer, {bush.x + bush.width * 0.5f, bush.y + bush.height * 0.5f},
                                bush.width * 0.5f, bush.color, width, height, 12);
            }
            for (const engine::Entity& stone : graveyard.tombstones) {
                stone.render(renderer, width, height);
                const SDL_FRect top{stone.x + stone.width * 0.15f, stone.y - stone.height * 0.12f,
                                    stone.width * 0.7f, stone.height * 0.16f};
                drawWorldRect(renderer, top, SDL_Color{120, 124, 132, 255}, width, height);
            }
            for (const engine::Entity& tree : graveyard.trees) {
                const SDL_FRect trunk{tree.x + tree.width * 0.38f, tree.y + tree.height * 0.35f,
                                      tree.width * 0.24f, tree.height * 0.65f};
                drawWorldRect(renderer, trunk, SDL_Color{58, 40, 26, 255}, width, height);
                drawWorldCircle(renderer, {tree.x + tree.width * 0.5f, tree.y + tree.height * 0.32f},
                                tree.width * 0.55f, SDL_Color{26, 58, 30, 255}, width, height, 14);
            }

            // ---- other players (faded ghosts if caught) ----
            for (const EntityState& state : otherPlayers) {
                const PlayerStatus s = decodeStatus(state.extra);
                SurvivorEntity other(state.x, state.y, state.width, state.height, engine::net::unpackColor(state.rgba));
                other.facingX = s.facingX;
                other.facingY = s.facingY;
                other.hopOffset = s.hop;
                other.caught = !s.alive;
                other.render(renderer, width, height);
                const std::string note = !s.alive ? "caught" : s.paused ? "paused" : "";
                drawPlayerLabel(renderer, other, "P" + std::to_string(state.id), note, textScale, width, height,
                                SDL_Color{235, 235, 240, 255});
            }

            // ---- us ----
            player.caught = !alive;
            player.render(renderer, width, height);
            drawPlayerLabel(renderer, player, "P" + std::to_string(myId()), "you", textScale, width, height,
                            SDL_Color{255, 230, 120, 255});

            // ---- bats ----
            for (const auto& [id, visual] : batVisuals) visual.render(renderer, width, height);

            // ---- survival bar (the original, now driven by the survival timeline) ----
            const double seconds = currentSeconds();
            const float progress = static_cast<float>(std::min(seconds / kSurvivalBarMaxSeconds, 1.0));
            drawWorldRect(renderer, {40.0f, 40.0f, 420.0f, 22.0f}, SDL_Color{10, 10, 12, 210}, width, height);
            drawWorldRect(renderer, {44.0f, 44.0f, 412.0f * progress, 14.0f}, SDL_Color{176, 40, 58, 255}, width, height);
            drawTextAtWorld(renderer, {470.0f, 42.0f}, formatSeconds(seconds), textScale, width, height);

            // ---- HUD ----
            const std::string net = session ? session->statusText() : std::string("offline (single player)");
            drawTextAtWorld(renderer, {40.0f, 76.0f}, net, textScale, width, height);
            std::string timeLine = "speed " + formatSpeed(app.timeScale());
            if (app.isPaused()) timeLine += "  PAUSED";
            char gameTime[48];
            std::snprintf(gameTime, sizeof gameTime, "  game time %.1fs",
                          static_cast<double>(app.gameTimeline().getTime()) / 1e6);
            drawTextAtWorld(renderer, {40.0f, 100.0f}, timeLine + gameTime, textScale, width, height);
            drawTextAtWorld(renderer, {40.0f, 1052.0f},
                            "WASD move  Space hop  R restart  P pause  1/2/3 speed  O scaling  Esc quit",
                            textScale, width, height, SDL_Color{160, 160, 170, 255});

            // ---- leaderboard: current run, longest first ----
            const float panelX = 1450.0f, panelY = 30.0f, rowH = 30.0f;
            drawWorldRect(renderer, {panelX, panelY, 440.0f, 48.0f + rowH * static_cast<float>(leaderboard.size())},
                          SDL_Color{10, 10, 12, 190}, width, height);
            drawTextAtWorld(renderer, {panelX + 16.0f, panelY + 12.0f}, "LEADERBOARD (current run)", textScale,
                            width, height, SDL_Color{255, 210, 120, 255});
            for (std::size_t i = 0; i < leaderboard.size(); ++i) {
                const LeaderboardRow& row = leaderboard[i];
                std::string line = std::to_string(i + 1) + ". P" + std::to_string(row.id) + (row.self ? "*" : " ") +
                                   "  " + formatSeconds(row.seconds);
                if (!row.alive) line += "  caught";
                else if (row.paused) line += "  paused";
                if (row.speed < 0.99 || row.speed > 1.01) line += "  " + formatSpeed(row.speed);
                const SDL_Color c = row.self ? SDL_Color{255, 230, 120, 255}
                                  : row.alive ? SDL_Color{235, 235, 240, 255}
                                              : SDL_Color{140, 140, 150, 255};
                drawTextAtWorld(renderer, {panelX + 16.0f, panelY + 44.0f + rowH * static_cast<float>(i)}, line,
                                textScale, width, height, c);
            }

            // ---- caught banner (only on the caught player's own screen) ----
            // The field is not covered: other players keep playing, and our
            // survivor simply stays on the field, drawn red. The banner's pulse
            // follows the caught timeline (game time), so it pauses with us.
            if (!alive) {
                const double ms = caught ? static_cast<double>(caught->getTime()) : 0.0;
                const float pulse = 0.5f + 0.5f * static_cast<float>(std::sin(ms / 250.0));
                const SDL_FRect banner{kWorldWidth * 0.5f - 330.0f, 130.0f, 660.0f, 56.0f};
                drawWorldRect(renderer, banner, SDL_Color{120, 10, 10, static_cast<Uint8>(150 + pulse * 90)},
                              width, height);
                drawTextAtWorld(renderer, {banner.x + 24.0f, banner.y + 18.0f},
                                "CAUGHT! You survived " + formatSeconds(finalSeconds) + " - press R to restart",
                                textScale, width, height);
            }
            if (app.isPaused()) {
                drawWorldRect(renderer, fullWorld, SDL_Color{0, 0, 0, 120}, width, height);
                drawTextAtWorld(renderer, {kWorldWidth * 0.5f - 130.0f, kWorldHeight * 0.45f},
                                "PAUSED - press P", textScale * 1.5f, width, height);
            }
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
        });

    scheduler.stop();
    if (session) session->stop();
    return ranOk ? 0 : 1;
}
