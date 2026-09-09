#pragma once
#include <SDL3/SDL.h>
#include <functional>
#include <string>

namespace engine {
class Engine {
public:
    Engine(std::string title, int width = 1920, int height = 1080);
    ~Engine();
    bool initialize();
    void run(const std::function<void(float)>& update,
             const std::function<void(SDL_Renderer*, int, int)>& render);
    void stop();
    void shutdown();
private:
    std::string title_;
    int width_;
    int height_;
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    bool running_ = false;
};
}
