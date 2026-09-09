#include "engine/Engine.hpp"
#include "engine/Input.hpp"
#include "engine/Scaling.hpp"
#include <iostream>
#include <utility>

namespace engine {
Engine::Engine(std::string title, int width, int height)
    : title_(std::move(title)), width_(width), height_(height) {}
Engine::~Engine() { shutdown(); }

bool Engine::initialize() {
    if (isInitialized()) return true;

    lastError_.clear();
    if (width_ <= 0 || height_ <= 0) {
        lastError_ = "Engine initialization requires positive window dimensions.";
        std::cerr << lastError_ << '\n';
        return false;
    }

    if (!SDL_Init(SDL_INIT_VIDEO)) return fail("SDL video initialization");
    sdlVideoInitialized_ = true;

    window_ = SDL_CreateWindow(title_.c_str(), width_, height_, SDL_WINDOW_RESIZABLE);
    if (!window_) {
        fail("Window creation");
        shutdown();
        return false;
    }

    renderer_ = SDL_CreateRenderer(window_, nullptr);
    if (!renderer_) {
        fail("Renderer creation");
        shutdown();
        return false;
    }

    Input::reset();
    Scaling::setMode(Scaling::Mode::Pixel);
    Scaling::setReferenceSize(static_cast<float>(width_), static_cast<float>(height_));
    return true;
}

bool Engine::run(const std::function<void(float)>& update,
                 const std::function<void(SDL_Renderer*, int, int)>& render) {
    lastError_.clear();
    if (!isInitialized()) {
        lastError_ = "The engine must be initialized before run() is called.";
        std::cerr << lastError_ << '\n';
        return false;
    }
    if (!update || !render) {
        lastError_ = "The game loop requires both update and render callbacks.";
        std::cerr << lastError_ << '\n';
        return false;
    }

    running_ = true;
    Uint64 previous = SDL_GetTicksNS();
    while (running_) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) running_ = false;
        }
        if (!running_) break;

        Input::update();
        const Uint64 now = SDL_GetTicksNS();
        float dt = static_cast<float>(now - previous) / 1'000'000'000.0f;
        previous = now;
        if (dt > 0.1f) dt = 0.1f;

        update(dt);
        if (!running_) break;

        int width = width_, height = height_;
        if (!SDL_GetWindowSize(window_, &width, &height)) return fail("Window size query");
        if (!SDL_SetRenderDrawColor(renderer_, 35, 105, 190, 255)) {
            return fail("Setting the frame clear color");
        }
        if (!SDL_RenderClear(renderer_)) return fail("Clearing the renderer");

        render(renderer_, width, height);
        if (!SDL_RenderPresent(renderer_)) return fail("Presenting the rendered frame");
    }

    return lastError_.empty();
}

void Engine::stop() { running_ = false; }

void Engine::shutdown() {
    running_ = false;
    Input::reset();
    if (renderer_) { SDL_DestroyRenderer(renderer_); renderer_ = nullptr; }
    if (window_) { SDL_DestroyWindow(window_); window_ = nullptr; }
    if (sdlVideoInitialized_) {
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        sdlVideoInitialized_ = false;
    }
}

bool Engine::isInitialized() const noexcept {
    return sdlVideoInitialized_ && window_ != nullptr && renderer_ != nullptr;
}

const std::string& Engine::lastError() const noexcept { return lastError_; }

bool Engine::fail(const std::string& operation) {
    running_ = false;
    const char* detail = SDL_GetError();
    lastError_ = operation + " failed";
    if (detail && *detail) lastError_ += ": " + std::string(detail);
    std::cerr << lastError_ << '\n';
    return false;
}
}
