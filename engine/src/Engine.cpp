#include "engine/Engine.hpp"
#include "engine/Input.hpp"
#include <utility>

namespace engine {
Engine::Engine(std::string title, int width, int height)
    : title_(std::move(title)), width_(width), height_(height) {}
Engine::~Engine() { shutdown(); }

bool Engine::initialize() {
    if (!SDL_Init(SDL_INIT_VIDEO)) return false;
    window_ = SDL_CreateWindow(title_.c_str(), width_, height_, SDL_WINDOW_RESIZABLE);
    if (!window_) { shutdown(); return false; }
    renderer_ = SDL_CreateRenderer(window_, nullptr);
    if (!renderer_) { shutdown(); return false; }
    running_ = true;
    return true;
}

void Engine::run(const std::function<void(float)>& update,
                 const std::function<void(SDL_Renderer*, int, int)>& render) {
    Uint64 previous = SDL_GetTicksNS();
    while (running_) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) if (event.type == SDL_EVENT_QUIT) running_ = false;
        Input::update();
        const Uint64 now = SDL_GetTicksNS();
        float dt = static_cast<float>(now - previous) / 1'000'000'000.0f;
        previous = now;
        if (dt > 0.1f) dt = 0.1f;
        update(dt);
        int width = width_, height = height_;
        SDL_GetWindowSize(window_, &width, &height);
        SDL_SetRenderDrawColor(renderer_, 35, 105, 190, 255);
        SDL_RenderClear(renderer_);
        render(renderer_, width, height);
        SDL_RenderPresent(renderer_);
    }
}
void Engine::stop() { running_ = false; }
void Engine::shutdown() {
    running_ = false;
    if (renderer_) { SDL_DestroyRenderer(renderer_); renderer_ = nullptr; }
    if (window_) { SDL_DestroyWindow(window_); window_ = nullptr; }
    SDL_Quit();
}
}
