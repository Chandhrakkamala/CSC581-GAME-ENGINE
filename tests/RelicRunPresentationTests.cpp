#include "RelicRun.hpp"
#include "engine/Input.hpp"
#include "engine/Scaling.hpp"
#include <array>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
using namespace engine::object;
using namespace raghav_game;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(std::string(message) + ": " + SDL_GetError());
}

struct Frame {
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface;
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer;
    Frame(int width, int height)
        : surface(SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface),
          renderer(surface ? SDL_CreateSoftwareRenderer(surface.get()) : nullptr, SDL_DestroyRenderer) {
        check(surface && renderer, "Software render target must initialize");
    }
    SDL_Color pixel(int x, int y) {
        check(SDL_FlushRenderer(renderer.get()), "Rendering must flush before observation");
        SDL_Color result;
        check(SDL_ReadSurfacePixel(surface.get(), x, y, &result.r, &result.g, &result.b, &result.a),
              "Rendered pixels must be readable");
        return result;
    }
    void save(const std::filesystem::path& path) {
        check(SDL_FlushRenderer(renderer.get()), "Capture must flush");
        check(SDL_SaveBMP(surface.get(), path.string().c_str()), "Frame capture must succeed");
    }
};

int brightness(SDL_Color color) { return color.r + color.g + color.b; }

void completionAndRestart(int width, int height, engine::Scaling::Mode mode,
                          const std::filesystem::path& captures) {
    engine::Engine app("completion rendering test");
    RelicRun game(app);
    auto& world = game.world();
    auto& player = world.scene().get<Transform>(kLocalPlayer);
    engine::Scaling::setReferenceSize(1920, 1080);
    engine::Scaling::setMode(mode);
    Frame frame(width, height);

    player.x = 3300;
    player.y = 202;
    world.step(1.0f / 120, {}, 0);
    check(world.progress().hasRelic(), "Completion fixture must obtain the relic through collision");
    player.x = 1680;
    player.y = 916;
    game.render(frame.renderer.get(), width, height);
    const auto normalFloor = frame.pixel(width / 10, height * 95 / 100);
    const auto normalCenter = frame.pixel(width / 2, height / 2);
    check(brightness(normalFloor) > 0, "Observer must detect the visible floor before completion");

    player.x = 1750;
    world.step(1.0f / 120, {}, 0);
    check(world.progress().completed(), "Unlocked exit contact must complete the run");
    const auto finishedPlayer = world.player();
    for (int i = 0; i < 6; ++i) world.step(1.0f / 30, {1, true, false}, 100'000 * (i + 1));
    check(world.player().x == finishedPlayer.x && world.player().y == finishedPlayer.y,
          "Finished player must remain stopped despite movement/jump input");
    game.render(frame.renderer.get(), width, height);
    const auto completedFloor = frame.pixel(width / 10, height * 95 / 100);
    const auto completedCenter = frame.pixel(width / 2, height / 2);
    const std::string label = std::string(mode == engine::Scaling::Mode::Pixel ? "pixel" : "proportional") +
                              "-" + std::to_string(width) + "x" + std::to_string(height);
    if (!captures.empty()) frame.save(captures / (label + ".bmp"));
    check(brightness(completedFloor) < brightness(normalFloor),
          "Completion screen must visibly dim the game behind it");
    check(brightness(completedCenter) != brightness(normalCenter),
          "Completion screen must have a visible panel at the window center");

    std::array<bool, SDL_SCANCODE_COUNT> keys{};
    keys[SDL_SCANCODE_R] = true;
    engine::Input::reset();
    engine::Input::update(keys.data(), static_cast<int>(keys.size()));
    game.update(0); // Restart must remain available even when local game time is paused.
    check(!world.progress().completed() && !world.progress().hasRelic(), "R must start a fresh run");
    check(world.player().x == 100 && game.takeReset(), "Restart must respawn and request state publication");
    game.render(frame.renderer.get(), width, height);
    const auto restartedFloor = frame.pixel(width / 10, height * 95 / 100);
    check(brightness(restartedFloor) == brightness(normalFloor), "Restart must dismiss the completion dimming");
    std::cout << label << ": completion screen, stopped player, and paused restart passed\n";
}
}

int main(int argc, char** argv) {
    try {
        check(SDL_Init(0), "SDL initialization must succeed");
        const std::filesystem::path captures = argc > 1 ? argv[1] : "";
        if (!captures.empty()) std::filesystem::create_directories(captures);
        for (auto mode : {engine::Scaling::Mode::Pixel, engine::Scaling::Mode::Proportional}) {
            completionAndRestart(1920, 1080, mode, captures);
            completionAndRestart(960, 540, mode, captures);
            completionAndRestart(640, 360, mode, captures);
        }
        SDL_Quit();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        SDL_Quit();
        return 1;
    }
}
