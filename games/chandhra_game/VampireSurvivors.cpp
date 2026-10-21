// Vampire Survivors client (Milestone 3).
//
//   chandhra_game                   client-server (default)
//   chandhra_game --p2p             hybrid peer-to-peer
//   chandhra_game --offline         single player, no server
//   --host <ip> --advertise <ip>    across laptops
//   --format text|binary            wire format; must match the server
//
// The whole game world is an engine::object::Scene inside VampireWorld. Each
// frame the latest network snapshot is copied into that scene, the local
// survivor is stepped, and everything is drawn from the scene through the
// engine Camera. Hidden boundary objects at the sides of the view make the
// camera scroll the 3840-wide world sideways when the survivor touches them.
//
// Controls: WASD/arrows move, Space hops (clears narrow gaps), P pause,
// 1/2/3 speed 0.5x/1x/2x, O scaling mode, F2 show hidden objects, Esc quit.
#include "VampireEntities.hpp"
#include "VampireWorld.hpp"

#include "engine/Engine.hpp"
#include "engine/Input.hpp"
#include "engine/Scaling.hpp"
#include "engine/net/NetworkSession.hpp"
#include "engine/object/Components.hpp"
#include "engine/thread/FrameScheduler.hpp"
#include "engine/time/Timeline.hpp"

#include <algorithm>
#include <cstdio>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {

using engine::net::EntityState;
using engine::object::Collider;
using engine::object::Renderable;
using engine::time::Timeline;

struct Options {
    bool p2p = false, offline = false, autoWalk = false, showHidden = false;
    std::string host = "localhost", advertise = "localhost", capture;
    engine::net::WireFormat format = engine::net::WireFormat::Text;
    long frames = 0;                   // > 0: quit after this many frames (scripted runs)
    float startX = -1.0f, startY = -1.0f;  // debug: start somewhere else (screenshots)
};

bool parseOptions(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const bool hasValue = i + 1 < argc;
        if (arg == "--p2p") o.p2p = true;
        else if (arg == "--offline") o.offline = true;
        else if (arg == "--auto-walk") o.autoWalk = true;
        else if (arg == "--show-hidden") o.showHidden = true;
        else if (arg == "--host" && hasValue) o.host = argv[++i];
        else if (arg == "--advertise" && hasValue) o.advertise = argv[++i];
        else if (arg == "--capture" && hasValue) o.capture = argv[++i];
        else if (arg == "--frames" && hasValue) o.frames = std::stol(argv[++i]);
        else if (arg == "--start" && hasValue) {
            if (std::sscanf(argv[++i], "%f,%f", &o.startX, &o.startY) != 2) return false;
        } else if (arg == "--format" && hasValue) {
            const auto f = engine::net::parseFormat(argv[++i]);
            if (!f) return false;
            o.format = *f;
        } else return false;
    }
    return !(o.p2p && o.offline);
}

bool visible(const SDL_FRect& r) {
    return r.x + r.w >= 0 && r.y + r.h >= 0 && r.x <= vampire::kViewWidth && r.y <= vampire::kViewHeight;
}

void outline(SDL_Renderer* renderer, const SDL_FRect& view, SDL_Color c, int w, int h) {
    const SDL_FRect r = engine::Scaling::toScreenRect(view, w, h);
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
    SDL_RenderRect(renderer, &r);
}

bool saveScreenshot(SDL_Renderer* renderer, const std::string& path) {
    SDL_Surface* shot = SDL_RenderReadPixels(renderer, nullptr);
    if (!shot) return false;
    const bool ok = SDL_SaveBMP(shot, path.c_str());
    SDL_DestroySurface(shot);
    return ok;
}

} // namespace

int main(int argc, char** argv) {
    using namespace vampire;

    Options options;
    if (!parseOptions(argc, argv, options)) {
        std::cout << "Usage: chandhra_game [--p2p | --offline] [--host <server IP>] [--advertise <my IP>]"
                     " [--format text|binary]\n";
        return 1;
    }

    engine::Engine app("Vampire Survivors", static_cast<int>(kViewWidth), static_cast<int>(kViewHeight));
    if (!app.initialize()) return 1;
    app.setMaxFrameRate(144);

    std::unique_ptr<engine::net::NetworkSession> session;
    if (!options.offline) {
        engine::net::SessionConfig net;
        net.serverHost = options.host;
        net.advertiseHost = options.advertise;
        net.format = options.format;
        net.levelVersion = kLevelVersion;  // the server must have built the same level
        session = options.p2p ? engine::net::makePeerSession(net) : engine::net::makeClientSession(net);
        session->start(app.gameTimeline());  // send rate follows OUR game time
    }

    // Offline, this client is the authority: it moves the platforms and bats.
    VampireWorld world(/*authority=*/options.offline, /*withLocalPlayer=*/true);
    if (options.offline) world.assignPlayer(1);

    Sprite nyx, bigfella;
    bool spritesLoaded = false, showHidden = options.showHidden;

    // Survival timer: anchored to real time and paused with the game, so a
    // player at 2x cannot earn time faster against the shared bats. A run
    // starts when the survivor (re)spawns: on joining (once the server has
    // assigned our ID) and after every death. A restarted timer keeps the
    // game's paused state, so pausing still stops the clock.
    auto survival = std::make_unique<Timeline>(app.realTimeline(), 1'000'000);  // ms
    auto restartSurvival = [&] {
        survival = std::make_unique<Timeline>(app.realTimeline(), 1'000'000);
        if (app.isPaused()) survival->pause();
    };
    std::unique_ptr<Timeline> flash;  // red flash after a death, on GAME time
    auto survivalSeconds = [&] { return static_cast<double>(survival->getTime()) / 1000.0; };

    std::vector<EntityState> fetched;  // worker task output: newest snapshot
    Controls input;                    // main thread -> gameplay task
    bool announce = false;             // send our state now (pause, death)
    long frameCount = 0;
    std::size_t maxRemote = 0;  // most other players seen at once (scripted runs)

    engine::thread::FrameScheduler scheduler;
    // Task 1 (main thread): the local survivor. Only this task touches the
    // scene while the frame runs; the snapshot was applied before the fork.
    scheduler.addTask([&](float dt) {
        const bool paused = app.isPaused();
        if (options.offline)
            world.simulateShared(dt, app.gameTimeline().getTime(), {world.localState(survivalSeconds(), app.timeScale())});
        const Event event = world.step(dt, input, paused);
        world.updateScroll();  // side-scrolling boundaries -> camera
        if (event != Event::None) {
            const double lasted = survivalSeconds();
            std::cout << (event == Event::Caught ? "Caught by a bat" : event == Event::Hit ? "Hit by the spinning stick" : "Fell in")
                      << " after " << lasted << " s - back to a spawn point.\n";
            restartSurvival();
            flash = std::make_unique<Timeline>(app.gameTimeline(), 1000);  // ms of game time
            announce = true;
        }
        if (session && world.networkId() != 0)
            session->setLocalState(world.localState(survivalSeconds(), app.timeScale()));
    });
    // Task 2 (worker): fetch the newest snapshot from the network thread.
    scheduler.addTask([&](float) {
        if (session) fetched = session->remoteEntities();
    });
    scheduler.start();

    const bool ranOk = app.run(
        [&](float dt) {
            using engine::Input::isKeyJustPressed;
            using engine::Input::isKeyPressed;
            if (isKeyJustPressed(SDL_SCANCODE_ESCAPE)) { app.stop(); return; }
            if (isKeyJustPressed(SDL_SCANCODE_P)) {
                app.togglePause();
                if (app.isPaused()) survival->pause(); else survival->unpause();
                announce = true;  // the bats must learn at once to ignore / chase us
            }
            if (isKeyJustPressed(SDL_SCANCODE_1)) app.setTimeScale(0.5);
            if (isKeyJustPressed(SDL_SCANCODE_2)) app.setTimeScale(1.0);
            if (isKeyJustPressed(SDL_SCANCODE_3)) app.setTimeScale(2.0);
            if (isKeyJustPressed(SDL_SCANCODE_F2)) showHidden = !showHidden;

            input = {};
            if (!app.isPaused()) {
                if (isKeyPressed(SDL_SCANCODE_A) || isKeyPressed(SDL_SCANCODE_LEFT)) input.moveX -= 1.0f;
                if (isKeyPressed(SDL_SCANCODE_D) || isKeyPressed(SDL_SCANCODE_RIGHT)) input.moveX += 1.0f;
                if (isKeyPressed(SDL_SCANCODE_W) || isKeyPressed(SDL_SCANCODE_UP)) input.moveY -= 1.0f;
                if (isKeyPressed(SDL_SCANCODE_S) || isKeyPressed(SDL_SCANCODE_DOWN)) input.moveY += 1.0f;
                input.hop = isKeyJustPressed(SDL_SCANCODE_SPACE);
                if (options.autoWalk) input.moveX = 1.0f;
            }

            if (session) {
                const uint32_t previousId = world.networkId();
                world.assignPlayer(session->localId());  // colour + start spawn, once known
                // Joining (or rejoining with a new ID) respawns the survivor, so
                // the run starts now: time spent waiting to connect is not counted.
                if (world.networkId() != previousId) restartSurvival();
                world.applySnapshot(fetched);            // replication: snapshot -> scene
            }
            if (frameCount == 0 && options.startX >= 0) {
                auto& t = world.scene().get<engine::object::Transform>(kLocalPlayer);
                t.x = options.startX;
                t.y = options.startY;
            }
            scheduler.runFrame(dt);  // fork: both tasks in parallel; join: both done
            if (announce && session) session->sendNow();
            announce = false;
        },
        [&](SDL_Renderer* renderer, int width, int height) {
            if (!spritesLoaded) {
                nyx.load(renderer, kNyxSheet, kNyxFrames);
                bigfella.load(renderer, kBigfellaSheet, kBigfellaFrames);
                spritesLoaded = true;
            }
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            const auto& scene = world.scene();
            using engine::object::Transform;

            // Side-scrolling: draw through this player's camera, which the hidden
            // boundaries moved during the frame.
            const engine::object::Camera& camera = world.camera();
            const SDL_FRect fullView{0, 0, kViewWidth, kViewHeight};
            drawWorldRect(renderer, fullView, SDL_Color{34, 110, 44, 255}, width, height);  // grass
            outline(renderer, camera.project({kWorldMargin, kWorldMargin, kWorldWidth - 2 * kWorldMargin,
                                              kWorldHeight - 2 * kWorldMargin}),
                    SDL_Color{60, 44, 30, 255}, width, height);  // fence

            auto drawRects = [&](const std::vector<ObjectId>& ids) {
                for (auto id : ids) {
                    const SDL_FRect r = camera.project(scene.get<Transform>(id));
                    if (!visible(r)) continue;
                    const auto* texture = scene.find<Texture>(id);
                    drawPatterned(renderer, r, scene.get<Renderable>(id).color,
                                  texture ? texture->pattern : Pattern::Plain, width, height);
                }
            };
            // Layers, each a view over the components that define it.
            for (auto id : scene.view<Ground, Transform, Renderable>()) {  // pits: flat colour, no texture
                const SDL_FRect r = camera.project(scene.get<Transform>(id));
                if (visible(r)) drawWorldRect(renderer, r, scene.get<Renderable>(id).color, width, height);
            }
            std::vector<ObjectId> solids;
            for (auto id : scene.view<Collider, Transform, Renderable>())
                if (!scene.get<Collider>(id).trigger && !scene.find<SpriteVisual>(id)) solids.push_back(id);
            drawRects(solids);
            for (auto id : scene.view<SpinningStick, Renderable>())
                drawStick(renderer, scene.get<SpinningStick>(id), scene.get<Renderable>(id).color, camera.x, camera.y,
                          width, height);

            // Characters (survivors and bats), back to front.
            std::vector<ObjectId> sprites = scene.view<SpriteVisual, Transform>();
            std::sort(sprites.begin(), sprites.end(), [&](ObjectId a, ObjectId b) {
                const auto& ta = scene.get<Transform>(a);
                const auto& tb = scene.get<Transform>(b);
                return ta.y + ta.height < tb.y + tb.height;
            });
            const int64_t gameMs = app.gameTimeline().getTime() / 1000;
            for (auto id : sprites) {
                const SDL_FRect r = camera.project(scene.get<Transform>(id));
                if (visible(r)) drawSpriteObject(renderer, scene, id, r, nyx, bigfella, gameMs, width, height);
            }

            // F2: outline the hidden objects (spawn points green, death zones red,
            // scroll boundaries blue).
            if (showHidden) {
                for (auto id : scene.view<SpawnPoint, Transform>())
                    outline(renderer, camera.project(scene.get<Transform>(id)), {80, 255, 120, 255}, width, height);
                for (auto id : scene.view<DeathZone, Transform>())
                    outline(renderer, camera.project(scene.get<Transform>(id)), {255, 60, 60, 255}, width, height);
                for (auto id : scene.view<ScrollBoundary, Transform>())  // inset so the edge lines show
                    outline(renderer, [&] { auto r = camera.project(scene.get<Transform>(id)); r.x += 2; r.y += 2;
                                            r.w -= 4; r.h -= 4; return r; }(), {90, 160, 255, 255}, width, height);
            }

            // A short red flash after dying, measured on game time.
            if (flash) {
                const double ms = static_cast<double>(flash->getTime());
                if (ms < 600.0)
                    drawWorldRect(renderer, fullView,
                                  SDL_Color{190, 0, 0, static_cast<Uint8>((1.0 - ms / 600.0) * 170.0)}, width, height);
                else flash.reset();
            }
            if (app.isPaused()) drawWorldRect(renderer, fullView, SDL_Color{0, 0, 0, 120}, width, height);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

            ++frameCount;
            maxRemote = std::max(maxRemote, world.remotePlayerCount());
            if (options.frames > 0 && frameCount >= options.frames) {
                if (!options.capture.empty()) saveScreenshot(renderer, options.capture);
                const auto& me = scene.get<Transform>(kLocalPlayer);
                std::cout << "local_id=" << world.networkId() << " remote_players=" << world.remotePlayerCount() << " max_remote_players=" << maxRemote
                          << " x=" << me.x << " camera_x=" << camera.x << '\n';
                app.stop();
            }
        });

    scheduler.stop();
    if (session) session->stop();
    return ranOk ? 0 : 1;
}
