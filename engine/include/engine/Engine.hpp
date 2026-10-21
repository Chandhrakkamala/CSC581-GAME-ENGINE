#pragma once
#include "engine/time/FrameTiming.hpp"
#include "engine/time/Timeline.hpp"

#include <SDL3/SDL.h>
#include <cstddef>
#include <functional>
#include <string>

namespace engine {
class Engine {
public:
    Engine(std::string title, int width = 1920, int height = 1080);
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    Engine(Engine&&) = delete;
    Engine& operator=(Engine&&) = delete;

    bool initialize();
    void setScalingKey(SDL_Scancode key) { scalingKey_ = key; }
    // Called after Input::update, including while game time is paused.
    void processControls();

    // Runs the game loop. `update` receives the frame delta in seconds of
    // GAME time: it is 0 while paused and scaled by the time scale, so any
    // object moving by velocity * dt pauses and changes speed automatically.
    bool run(const std::function<void(float)>& update,
             const std::function<void(SDL_Renderer*, int, int)>& render);
    void stop();
    void shutdown();

    bool isInitialized() const noexcept;
    const std::string& lastError() const noexcept;

    // ---- Time (Project 2, Section 1) ----
    // Real time: nanoseconds from the high-resolution system clock.
    // Game time: microseconds, anchored to real time; pausable and scalable.
    // Games may anchor their own local timelines to gameTimeline().
    time::Timeline& realTimeline() noexcept { return realTime_; }
    time::Timeline& gameTimeline() noexcept { return gameTime_; }

    void pause();
    void unpause();
    void togglePause();
    bool isPaused();

    // Speed multiplier for game time, e.g. 0.5, 1.0, 2.0 (0.25 to 4.0 allowed).
    bool setTimeScale(double scale);
    double timeScale();

    // Largest frame delta passed to update(), in seconds (spike protection).
    void setMaxDelta(float seconds) noexcept { maxDeltaSeconds_ = seconds; }
    // Moving-average window for frame deltas; 1 disables smoothing.
    void setDeltaSmoothing(std::size_t window) { smoother_.setWindow(window); }
    // "Do not exceed" frame rate; 0 disables governing.
    void setMaxFrameRate(int hz) { governor_.setTargetHz(hz); }

private:
    bool fail(const std::string& operation);

    std::string title_;
    int width_;
    int height_;
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    bool sdlVideoInitialized_ = false;
    bool running_ = false;
    std::string lastError_;

    time::Timeline realTime_;
    time::Timeline gameTime_;
    time::DeltaSmoother smoother_{1};
    time::FrameGovernor governor_;
    float maxDeltaSeconds_ = 0.1f;
    SDL_Scancode scalingKey_ = SDL_SCANCODE_O;
};
}
