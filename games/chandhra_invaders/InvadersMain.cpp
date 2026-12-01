// Space Invaders: Nyx vs the Bigfellas (Milestone 5, Section 3).
//
// Single player, built on the course engine:
//   engine::Engine            window, game loop, game timeline (pause, speed)
//   engine::Input             keyboard state + ordered key edges
//   engine::input::InputPatternSystem  taps, chords, sequences (Section 2)
//   engine::event::EventManager / InputEventSystem  input and game events
//   engine::memory::PoolAllocator       every game object (Section 1)
//
// The game opens on a start screen with these instructions; Enter or Space
// starts it (that press does not fire).
//
// Controls:
//   A/D or Left/Right   move            Space          fire (one shot at a time)
//   A + D               shield (chord)  A + D + Space  spread shot (chord)
//   A, A / D, D         dash (double tap, sequence)
//   P pause   1/2/3 speed 0.5x/1x/2x   R restart   F2 pool statistics   Esc quit
//
// Command line (for scripted runs and screenshots):
//   --seed <n>              alien fire pattern
//   --demo                  the game plays itself (no start screen; moves, fires, uses the special moves)
//   --show-pools            start with the F2 pool statistics panel open
//   --frames <n>            quit after n frames
//   --capture <file.bmp>    with --frames: save the last frame
#include "InvadersGame.hpp"
#include "InvadersRender.hpp"

#include "engine/Engine.hpp"
#include "engine/Input.hpp"
#include "engine/Scaling.hpp"
#include "engine/event/CoreEvents.hpp"
#include "engine/event/EventManager.hpp"
#include "engine/input/InputPatterns.hpp"

#include <SDL3_image/SDL_image.h>

#include <cmath>
#include <iostream>
#include <string>

namespace {

struct Options {
    std::uint32_t seed = 1;
    bool demo = false, showPools = false;
    long frames = 0;
    std::string capture;
};

bool parseOptions(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const bool hasValue = i + 1 < argc;
        if (arg == "--demo") o.demo = true;
        else if (arg == "--show-pools") o.showPools = true;
        else if (arg == "--seed" && hasValue) o.seed = static_cast<std::uint32_t>(std::stoul(argv[++i]));
        else if (arg == "--frames" && hasValue) o.frames = std::stol(argv[++i]);
        else if (arg == "--capture" && hasValue) o.capture = argv[++i];
        else return false;
    }
    return true;
}

bool loadSheet(SDL_Renderer* renderer, invaders::SpriteSheet& sheet, const char* file, int frames) {
    const char* base = SDL_GetBasePath();   // folder of the executable
    const std::string path = std::string(base ? base : "") + "assets/" + file;
    SDL_Surface* image = IMG_Load(path.c_str());
    if (!image) {
        std::cerr << "[invaders] Could not load " << path << ": " << SDL_GetError()
                  << "\n           Drawing plain shapes instead.\n";
        return false;
    }
    const bool ok = sheet.load(renderer, image, frames);
    SDL_DestroySurface(image);
    return ok;
}

bool saveScreenshot(SDL_Renderer* renderer, const std::string& path) {
    SDL_Surface* shot = SDL_RenderReadPixels(renderer, nullptr);
    if (!shot) return false;
    const bool ok = SDL_SaveBMP(shot, path.c_str());
    SDL_DestroySurface(shot);
    return ok;
}

// --demo: a simple autopilot that plays through the same InputEvents a
// player would cause, including every special move.
void autopilot(const invaders::InvadersGame& game, engine::event::InputEventSystem& inputs,
               engine::event::EventManager& events, double seconds) {
    using namespace invaders;
    float targetX = kViewWidth * 0.5f;
    float lowest = -1;
    game.aliens().forEach([&](const Alien& a) {   // aim under the lowest alien
        if (a.y > lowest) { lowest = a.y; targetX = a.x + kAlienWidth * 0.5f; }
    });
    const float me = game.player().x + kPlayerWidth * 0.5f;
    inputs.set(events, kMoveX, std::fabs(targetX - me) < 8 ? 0.0f : (targetX > me ? 1.0f : -1.0f));
    inputs.trigger(events, kFire);
    const int beat = static_cast<int>(seconds * 2.0);   // every half second, maybe a special move
    static int lastBeat = -1;
    if (beat == lastBeat) return;
    lastBeat = beat;
    if (beat % 12 == 4) inputs.trigger(events, kShield);
    if (beat % 12 == 8) inputs.trigger(events, kSpread);
    if (beat % 12 == 10) inputs.trigger(events, beat % 24 < 12 ? kDashRight : kDashLeft);
}

} // namespace

int main(int argc, char** argv) {
    using namespace invaders;
    Options options;
    if (!parseOptions(argc, argv, options)) {
        std::cout << "Usage: chandhra_invaders [--seed <n>] [--demo] [--show-pools] [--frames <n>] [--capture <file.bmp>]\n";
        return 1;
    }

    engine::Engine app("Space Invaders - Nyx vs the Bigfellas", 1280, 720);
    if (!app.initialize()) return 1;
    app.setMaxFrameRate(144);
    app.setScalingKey(SDL_SCANCODE_UNKNOWN);   // the view is letterboxed; no stretch mode

    engine::event::EventManager events(app.gameTimeline());
    engine::event::InputEventSystem inputs(/*playerId*/ 1);
    engine::input::InputPatternSystem patterns;
    bindControls(patterns);
    InvadersGame game(events, options.seed);

    Sprites sprites;
    bool spritesLoaded = false, showPools = options.showPools;
    bool started = options.demo;   // start screen until Enter or Space
    long frame = 0;

    const auto restartInput = [&] {   // after pause, restart: forget held keys
        patterns.reset();
        inputs.reset();
        inputs.set(events, kMoveX, 0.0f);
    };

    const bool ok = app.run(
        [&](float dt) {
            using engine::Input::isKeyJustPressed;
            using engine::Input::isKeyPressed;
            if (isKeyJustPressed(SDL_SCANCODE_ESCAPE)) app.stop();
            if (!started) {   // the start screen: nothing moves until Enter or Space
                if (isKeyJustPressed(SDL_SCANCODE_RETURN) || isKeyJustPressed(SDL_SCANCODE_KP_ENTER) ||
                    isKeyJustPressed(SDL_SCANCODE_SPACE)) {
                    started = true;
                    restartInput();   // the press that started the game is not a shot
                }
                return;
            }
            if (isKeyJustPressed(SDL_SCANCODE_P)) {
                app.togglePause();
                restartInput();
            }
            if (isKeyJustPressed(SDL_SCANCODE_1)) app.setTimeScale(0.5);
            if (isKeyJustPressed(SDL_SCANCODE_2)) app.setTimeScale(1.0);
            if (isKeyJustPressed(SDL_SCANCODE_3)) app.setTimeScale(2.0);
            if (isKeyJustPressed(SDL_SCANCODE_F2)) showPools = !showPools;
            if (isKeyJustPressed(SDL_SCANCODE_R)) {
                game.reset();
                restartInput();
            }

            if (!app.isPaused() && game.state() == State::Playing) {
                const std::int64_t now = app.gameTimeline().getTime();   // microseconds
                if (options.demo) {
                    autopilot(game, inputs, events, static_cast<double>(now) / 1e6);
                } else {
                    // Taps, chords and sequences -> InputEvents (Section 2).
                    patterns.update(inputs, events, now, app.timeScale());
                    const bool left = isKeyPressed(SDL_SCANCODE_A) || isKeyPressed(SDL_SCANCODE_LEFT);
                    const bool right = isKeyPressed(SDL_SCANCODE_D) || isKeyPressed(SDL_SCANCODE_RIGHT);
                    inputs.set(events, kMoveX, static_cast<float>(right) - static_cast<float>(left));
                }
            }
            events.dispatchDue();   // input reaches the rules before they step
            game.update(dt);
        },
        [&](SDL_Renderer* renderer, int width, int height) {
            SDL_SetRenderLogicalPresentation(renderer, static_cast<int>(kViewWidth), static_cast<int>(kViewHeight),
                                             SDL_LOGICAL_PRESENTATION_LETTERBOX);
            engine::Scaling::setMode(engine::Scaling::Mode::Pixel);
            if (!spritesLoaded) {
                loadSheet(renderer, sprites.cat, kCatSheet, kCatFrames);
                loadSheet(renderer, sprites.bigfella, kBigfellaSheet, kBigfellaFrames);
                spritesLoaded = true;
            }
            View view;
            view.seconds = static_cast<double>(app.gameTimeline().getTime()) / 1e6;
            view.paused = app.isPaused();
            view.showPools = showPools;
            view.speed = app.timeScale();
            view.title = !started;
            drawGame(renderer, game, sprites, view, width, height);

            ++frame;
            if (options.frames > 0 && frame >= options.frames) {
                if (!options.capture.empty() && !saveScreenshot(renderer, options.capture))
                    std::cerr << "[invaders] Could not save " << options.capture << ": " << SDL_GetError() << '\n';
                std::cout << "frames " << frame << "  score " << game.score() << "  lives " << game.lives()
                          << "  aliens " << game.aliens().size() << "  state "
                          << (game.state() == State::Playing ? "playing" : game.state() == State::Won ? "won" : "lost")
                          << '\n';
                app.stop();
            }
        });
    app.shutdown();
    return ok ? 0 : 1;
}
