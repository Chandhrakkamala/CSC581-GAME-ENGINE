#include "engine/Engine.hpp"
#include "engine/Input.hpp"
#include "engine/Scaling.hpp"
#include <iostream>
#include <stdexcept>
#include <utility>

namespace engine {
Engine::Engine(std::string title, int width, int height)
    : title_(std::move(title)),
      width_(width),
      height_(height),
      realTime_(time::systemClock()),
      gameTime_(realTime_, time::kGameTicAtNormalSpeed),
      governor_(realTime_, 0) {}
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
    smoother_.reset();
    int64_t previous = gameTime_.getTime();
    while (running_) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) running_ = false;
            Input::processEvent(event);
        }
        if (!running_) break;

        Input::update();
        processControls();

        // Frame delta in game time: 0 while paused, scaled by the tic.
        const int64_t now = gameTime_.getTime();
        const int64_t delta = smoother_.push(now - previous);
        previous = now;
        float dt = time::gameUnitsToSeconds(delta);
        if (dt > maxDeltaSeconds_) dt = maxDeltaSeconds_;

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
        governor_.waitForNextFrame();
    }

    return lastError_.empty();
}

void Engine::stop() { running_ = false; }

void Engine::processControls() {
    if (scalingKey_ != SDL_SCANCODE_UNKNOWN && Input::isKeyJustPressed(scalingKey_)) Scaling::toggleMode();
}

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

void Engine::pause() { gameTime_.pause(); }
void Engine::unpause() { gameTime_.unpause(); }
void Engine::togglePause() {
    if (gameTime_.isPaused()) gameTime_.unpause();
    else gameTime_.pause();
}
bool Engine::isPaused() { return gameTime_.isPaused(); }

bool Engine::setTimeScale(double scale) {
    try {
        gameTime_.changeTic(time::ticForScale(scale));
        return true;
    } catch (const std::invalid_argument&) {
        return false;
    }
}

double Engine::timeScale() { return time::scaleForTic(gameTime_.tic()); }

bool Engine::fail(const std::string& operation) {
    running_ = false;
    const char* detail = SDL_GetError();
    lastError_ = operation + " failed";
    if (detail && *detail) lastError_ += ": " + std::string(detail);
    std::cerr << lastError_ << '\n';
    return false;
}
}
