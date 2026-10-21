#pragma once
#include <SDL3/SDL.h>
#include <iostream>
#include <stdexcept>
#include <string>

namespace raghav_game {
// Optional bounded runs make renderer/process checks reproducible without changing normal play.
struct CaptureRun {
    int limit = 0;
    int frames = 0;
    std::string path;
    bool failed = false;

    void setLimit(const std::string& value) {
        std::size_t used = 0;
        limit = std::stoi(value, &used);
        if (used != value.size() || limit < 1) throw std::invalid_argument("Invalid frame limit");
    }
    bool rendered(SDL_Renderer* renderer) {
        if (!limit || ++frames < limit) return false;
        if (!path.empty()) {
            SDL_Surface* surface = SDL_RenderReadPixels(renderer, nullptr);
            failed = !surface;
            if (surface) {
                failed = !SDL_SaveBMP(surface, path.c_str());
                SDL_DestroySurface(surface);
            }
            if (failed) std::cerr << "Capture failed: " << SDL_GetError() << '\n';
        }
        return true;
    }
};
}
