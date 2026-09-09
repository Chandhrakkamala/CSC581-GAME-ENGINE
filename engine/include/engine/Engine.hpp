#pragma once
#include <SDL3/SDL.h>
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
    bool run(const std::function<void(float)>& update,
             const std::function<void(SDL_Renderer*, int, int)>& render);
    void stop();
    void shutdown();

    bool isInitialized() const noexcept;
    const std::string& lastError() const noexcept;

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
};
}
