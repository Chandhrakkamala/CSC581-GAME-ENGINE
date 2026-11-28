// Snake prototype client: keys -> InputEvents (through the engine's pattern
// system) and a rectangle renderer. All rules live in SnakeBoard.
//   snake                        play
//   snake --demo                 a simple autopilot steers toward the food
//   snake --frames N --capture shot.bmp
#include "SnakeBoard.hpp"

#include "../raghav_game/CaptureRun.hpp"
#include "engine/Engine.hpp"
#include "engine/Input.hpp"
#include "engine/event/CoreEvents.hpp"
#include "engine/input/InputPatterns.hpp"

#include <algorithm>
#include <cstdio>
#include <iostream>
#include <string>

namespace {

void text(SDL_Renderer* r, float scale, float x, float y, const char* s, float size = 2.0f) {
    SDL_SetRenderScale(r, scale * size, scale * size);
    SDL_RenderDebugText(r, x / size, y / size, s);
    SDL_SetRenderScale(r, scale, scale);
}

// Turns toward the food, avoiding an immediate wall or body hit when it can.
void autopilot(snake::SnakeBoard& b, engine::event::InputEventSystem& inputs) {
    const int hx = b.headX(), hy = b.headY();
    struct Option { const char* action; int dx, dy; };
    const Option options[] = {{"up", 0, -1}, {"down", 0, 1}, {"left", -1, 0}, {"right", 1, 0}};
    const Option* best = nullptr;
    int bestDistance = 1 << 30;
    for (const auto& o : options) {
        const int x = hx + o.dx, y = hy + o.dy;
        if (x < 0 || y < 0 || x >= b.config().width || y >= b.config().height || b.occupied(x, y)) continue;
        const int d = std::abs(b.foodX() - x) + std::abs(b.foodY() - y);
        if (d < bestDistance) { bestDistance = d; best = &o; }
    }
    if (best) inputs.trigger(b.events(), best->action);
}

} // namespace

int main(int argc, char** argv) {
    raghav_game::CaptureRun capture;
    bool demo = false;
    try {
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--frames" && i + 1 < argc) capture.setLimit(argv[++i]);
            else if (arg == "--capture" && i + 1 < argc) capture.path = argv[++i];
            else if (arg == "--demo") demo = true;
            else throw std::invalid_argument("Unknown option " + arg);
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\nUsage: snake [--demo] [--frames N] [--capture FILE.bmp]\n";
        return 1;
    }

    engine::Engine app("Snake (prototype)", 1100, 900);
    if (!app.initialize()) return 1;
    app.setMaxFrameRate(144);

    snake::SnakeBoard board({}, &app.gameTimeline());
    engine::event::InputEventSystem inputs(1);
    engine::input::InputPatternSystem patterns;
    // Each arrow turns; a double tap of an arrow is a dash (Section 2 sequence).
    const struct { SDL_Scancode key; const char* name; } arrows[] = {
        {SDL_SCANCODE_UP, "up"}, {SDL_SCANCODE_DOWN, "down"},
        {SDL_SCANCODE_LEFT, "left"}, {SDL_SCANCODE_RIGHT, "right"}};
    for (const auto& a : arrows) {
        patterns.bindTap(a.key, a.name);
        patterns.bindSequence({{a.key, a.key}, std::string("dash_") + a.name, 220'000});
    }

    const bool ok = app.run(
        [&](float dt) {
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_ESCAPE)) app.stop();
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_P)) app.togglePause();
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_R)) board.reset();
            if (demo) {
                if (board.status() != snake::Status::Playing) board.reset();
                autopilot(board, inputs);
            } else {
                patterns.update(inputs, board.events(), app.gameTimeline().getTime(), app.timeScale());
            }
            board.step(capture.limit ? 1.0f / 60 : dt);
        },
        [&](SDL_Renderer* r, int width, int height) {
            const auto& c = board.config();
            const float cell = 40, panel = 60;
            const float canvasW = c.width * cell + 40, canvasH = c.height * cell + panel + 40;
            const float scale = std::min(width / canvasW, height / canvasH);
            const float ox = (width / scale - canvasW) / 2 + 20, oy = (height / scale - canvasH) / 2 + panel + 20;
            SDL_SetRenderScale(r, scale, scale);
            SDL_SetRenderDrawColor(r, 14, 22, 18, 255);
            SDL_RenderClear(r);
            SDL_SetRenderDrawColor(r, 24, 38, 30, 255);
            const SDL_FRect field{ox, oy, c.width * cell, c.height * cell};
            SDL_RenderFillRect(r, &field);
            SDL_SetRenderDrawColor(r, 240, 90, 80, 255);
            const SDL_FRect food{ox + board.foodX() * cell + 8, oy + board.foodY() * cell + 8, cell - 16, cell - 16};
            SDL_RenderFillRect(r, &food);
            int i = 0;
            board.forEachSegment([&](const snake::Segment& s) {
                const bool head = s.x == board.headX() && s.y == board.headY();
                const Uint8 g = static_cast<Uint8>(150 + std::min(90, i++ * 4));
                SDL_SetRenderDrawColor(r, head ? 250 : 70, head ? 230 : g, head ? 120 : 110, 255);
                const SDL_FRect seg{ox + s.x * cell + 2, oy + s.y * cell + 2, cell - 4, cell - 4};
                SDL_RenderFillRect(r, &seg);
            });
            SDL_SetRenderDrawColor(r, 220, 236, 226, 255);
            const auto m = board.memory();
            char line[160];
            std::snprintf(line, sizeof line, "SNAKE  score %d  length %d   segment pool %zu/%zu  allocs %zu  frees %zu  heap %zu",
                          board.score(), board.length(), m.live, m.capacity, m.allocations, m.frees, m.heapAllocations);
            text(r, scale, ox, oy - panel + 8, line, 1.6f);
            text(r, scale, ox, oy - panel + 32, "ARROWS turn   double-tap = dash 3   P pause   R restart", 1.4f);
            if (board.status() != snake::Status::Playing) {
                SDL_SetRenderDrawColor(r, 250, 230, 120, 255);
                text(r, scale, ox + c.width * cell / 2 - 150, oy + c.height * cell / 2 - 20, "GAME OVER  (R)", 4.0f);
            }
            if (capture.rendered(r)) app.stop();
        });
    return ok && !capture.failed ? 0 : 1;
}
