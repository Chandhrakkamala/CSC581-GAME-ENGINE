#pragma once
// Space Invaders: sprite sheets.
//
// A sheet is one row of equal frames (an idle loop, for example). The engine
// trims the empty space around the character (the smallest box that holds
// every visible pixel of every frame), keeps pixel art crisp, and draws any
// frame scaled into a box with an optional tint and horizontal flip.
//
// The image is decoded by the caller (IMG_Load from SDL3_image) and handed
// over as a surface.
//
//   SDL_Surface* image = IMG_Load("assets/hero.png");
//   invaders::SpriteSheet hero;
//   hero.load(renderer, image, /*frames*/ 8);
//   SDL_DestroySurface(image);
//   hero.draw(renderer, box, frame, /*flip*/ false, SDL_Color{255, 255, 255, 255}, w, h);
//
// Vampire Survivors has the same kind of code in its own folder. It is kept
// per game rather than moved into the engine, so the engine did not change
// for this game; it is drawn through engine::Scaling like everything else.

#include <SDL3/SDL.h>

namespace invaders {

class SpriteSheet {
public:
    // The texture belongs to the renderer and is freed with it (the engine
    // destroys the renderer on shutdown), so the destructor does not touch it.
    SpriteSheet() = default;
    SpriteSheet(const SpriteSheet&) = delete;
    SpriteSheet& operator=(const SpriteSheet&) = delete;

    // Builds a texture from `image` (any pixel format), split into `frames`
    // equal columns. The caller still owns `image`. Returns false (and draws
    // nothing later) if the texture cannot be created.
    bool load(SDL_Renderer* renderer, SDL_Surface* image, int frames);
    // Frees the texture now; only while the renderer is still alive.
    void release();

    // Draws frame `frame` (wraps around) inside `box`, given in reference
    // (world) coordinates, keeping the character's proportions: centred
    // horizontally, standing on the bottom of the box. `tint` multiplies the
    // colours (white = unchanged); its alpha is the opacity. `additive` adds
    // the colours to what is already drawn (a glow) instead of covering it.
    void draw(SDL_Renderer* renderer, const SDL_FRect& box, int frame, bool flip, SDL_Color tint,
              int windowWidth, int windowHeight, bool additive = false) const;

    bool loaded() const noexcept { return texture_ != nullptr; }
    int frames() const noexcept { return frames_; }
    // Size of the trimmed character in source pixels (for aspect ratios).
    SDL_FRect content() const noexcept { return content_; }

private:
    SDL_Texture* texture_ = nullptr;
    int frames_ = 1;
    float frameWidth_ = 0.0f;
    SDL_FRect content_{};
};

} // namespace invaders
