#include "InvadersSprite.hpp"

#include "engine/Scaling.hpp"

#include <algorithm>

namespace invaders {

namespace {
// Smallest box (relative to one frame) holding every visible pixel of every frame.
SDL_FRect findContent(SDL_Surface* rgba, float frameWidth) {
    const int fw = std::max(1, static_cast<int>(frameWidth));
    int minX = fw, minY = rgba->h, maxX = -1, maxY = -1;
    SDL_LockSurface(rgba);
    const auto* pixels = static_cast<const Uint8*>(rgba->pixels);
    for (int y = 0; y < rgba->h; ++y) {
        for (int x = 0; x < rgba->w; ++x) {
            if (pixels[y * rgba->pitch + x * 4 + 3] == 0) continue;   // fully transparent
            const int fx = x % fw;
            minX = std::min(minX, fx);
            maxX = std::max(maxX, fx);
            minY = std::min(minY, y);
            maxY = std::max(maxY, y);
        }
    }
    SDL_UnlockSurface(rgba);
    if (maxX < 0) return SDL_FRect{0.0f, 0.0f, frameWidth, static_cast<float>(rgba->h)};   // empty image
    return SDL_FRect{static_cast<float>(minX), static_cast<float>(minY), static_cast<float>(maxX - minX + 1),
                     static_cast<float>(maxY - minY + 1)};
}
} // namespace

void SpriteSheet::release() {
    if (texture_) SDL_DestroyTexture(texture_);
    texture_ = nullptr;
}

bool SpriteSheet::load(SDL_Renderer* renderer, SDL_Surface* image, int frames) {
    release();
    if (!renderer || !image) return false;
    SDL_Surface* rgba = SDL_ConvertSurface(image, SDL_PIXELFORMAT_RGBA32);   // bytes: R, G, B, A
    if (!rgba) return false;
    frames_ = std::max(1, frames);
    frameWidth_ = static_cast<float>(rgba->w) / static_cast<float>(frames_);
    content_ = findContent(rgba, frameWidth_);
    texture_ = SDL_CreateTextureFromSurface(renderer, rgba);
    SDL_DestroySurface(rgba);
    if (!texture_) return false;
    SDL_SetTextureScaleMode(texture_, SDL_SCALEMODE_NEAREST);   // keep pixel art crisp
    SDL_SetTextureBlendMode(texture_, SDL_BLENDMODE_BLEND);
    return true;
}

void SpriteSheet::draw(SDL_Renderer* renderer, const SDL_FRect& box, int frame, bool flip, SDL_Color tint,
                       int windowWidth, int windowHeight, bool additive) const {
    if (!texture_ || content_.w <= 0 || content_.h <= 0) return;
    const float scale = std::min(box.w / content_.w, box.h / content_.h);
    const float w = content_.w * scale, h = content_.h * scale;
    const SDL_FRect world{box.x + (box.w - w) * 0.5f, box.y + box.h - h, w, h};
    const SDL_FRect screen = engine::Scaling::toScreenRect(world, windowWidth, windowHeight);
    const int f = ((frame % frames_) + frames_) % frames_;
    const SDL_FRect source{frameWidth_ * static_cast<float>(f) + content_.x, content_.y, content_.w, content_.h};
    SDL_SetTextureColorMod(texture_, tint.r, tint.g, tint.b);
    SDL_SetTextureAlphaMod(texture_, tint.a);
    SDL_SetTextureBlendMode(texture_, additive ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
    SDL_RenderTextureRotated(renderer, texture_, &source, &screen, 0.0, nullptr,
                             flip ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE);
}

} // namespace invaders
