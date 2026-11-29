#pragma once
// Small drawing kit shared by Bubble Burst and Snake. SDL has no circle
// primitive, so discs are triangle fans sent to SDL_RenderGeometry. Every
// function draws in "canvas" units; View maps the canvas onto the window,
// keeping its aspect ratio and centering it.
#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace arcade {

constexpr float kPi = 3.14159265358979f;

struct View {
    float scale = 1, ox = 0, oy = 0;  // canvas units -> render units

    // Fits a canvas of the given size into the window and sets the render scale.
    static View fit(SDL_Renderer* r, int width, int height, float canvasW, float canvasH) {
        View v;
        v.scale = std::min(static_cast<float>(width) / canvasW, static_cast<float>(height) / canvasH);
        v.ox = (static_cast<float>(width) / v.scale - canvasW) / 2;
        v.oy = (static_cast<float>(height) / v.scale - canvasH) / 2;
        SDL_SetRenderScale(r, v.scale, v.scale);
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        return v;
    }
};

inline SDL_FColor rgb(int r, int g, int b, float a = 1.0f) {
    return {r / 255.0f, g / 255.0f, b / 255.0f, a};
}

inline SDL_FColor lighter(SDL_FColor c, float k) {
    return {c.r + (1 - c.r) * k, c.g + (1 - c.g) * k, c.b + (1 - c.b) * k, c.a};
}

inline SDL_FColor darker(SDL_FColor c, float k) {
    return {c.r * (1 - k), c.g * (1 - k), c.b * (1 - k), c.a};
}

inline SDL_FColor withAlpha(SDL_FColor c, float a) {
    c.a = a;
    return c;
}

inline void setColor(SDL_Renderer* r, SDL_FColor c) {
    SDL_SetRenderDrawColorFloat(r, c.r, c.g, c.b, c.a);
}

inline void clear(SDL_Renderer* r, SDL_FColor c) {
    setColor(r, c);
    SDL_RenderClear(r);
}

// Filled circle as a triangle fan. `rim` (optional) gives the rim vertices
// their own colors, cycling (used for the rainbow bubble).
inline void disc(SDL_Renderer* r, const View& v, float x, float y, float radius, SDL_FColor center,
                 const std::vector<SDL_FColor>* rim = nullptr) {
    constexpr int kSegments = 28;
    std::array<SDL_Vertex, kSegments + 1> verts{};
    std::array<int, kSegments * 3> indices{};
    verts[0] = {{x + v.ox, y + v.oy}, center, {0, 0}};
    for (int i = 0; i < kSegments; ++i) {
        const float a = 2 * kPi * static_cast<float>(i) / kSegments;
        const SDL_FColor c = rim ? (*rim)[static_cast<std::size_t>(i) % rim->size()] : center;
        verts[static_cast<std::size_t>(i + 1)] = {{x + v.ox + radius * std::cos(a), y + v.oy + radius * std::sin(a)}, c, {0, 0}};
        indices[static_cast<std::size_t>(i * 3)] = 0;
        indices[static_cast<std::size_t>(i * 3 + 1)] = i + 1;
        indices[static_cast<std::size_t>(i * 3 + 2)] = (i + 1) % kSegments + 1;
    }
    SDL_RenderGeometry(r, nullptr, verts.data(), static_cast<int>(verts.size()), indices.data(),
                       static_cast<int>(indices.size()));
}

inline void fillRect(SDL_Renderer* r, const View& v, float x, float y, float w, float h, SDL_FColor c) {
    setColor(r, c);
    const SDL_FRect rect{x + v.ox, y + v.oy, w, h};
    SDL_RenderFillRect(r, &rect);
}

// Rectangle with round ends: two discs joined by a rectangle. Draws a thick
// line from (x1, y1) to (x2, y2) when the points share an axis.
inline void capsule(SDL_Renderer* r, const View& v, float x1, float y1, float x2, float y2, float radius,
                    SDL_FColor c) {
    disc(r, v, x1, y1, radius, c);
    disc(r, v, x2, y2, radius, c);
    if (std::abs(x1 - x2) > std::abs(y1 - y2)) {
        fillRect(r, v, std::min(x1, x2), y1 - radius, std::abs(x2 - x1), radius * 2, c);
    } else {
        fillRect(r, v, x1 - radius, std::min(y1, y2), radius * 2, std::abs(y2 - y1), c);
    }
}

// Debug-font text (8 px glyphs); `size` multiplies the glyph size.
inline void text(SDL_Renderer* r, const View& v, float x, float y, const std::string& s, SDL_FColor c,
                 float size = 1.5f) {
    setColor(r, c);
    SDL_SetRenderScale(r, v.scale * size, v.scale * size);
    SDL_RenderDebugText(r, (x + v.ox) / size, (y + v.oy) / size, s.c_str());
    SDL_SetRenderScale(r, v.scale, v.scale);
}

// Width in canvas units of `s` drawn with text(..., size).
inline float textWidth(const std::string& s, float size = 1.5f) {
    return static_cast<float>(s.size()) * 8.0f * size;
}

inline void textCentered(SDL_Renderer* r, const View& v, float cx, float y, const std::string& s, SDL_FColor c,
                         float size = 1.5f) {
    text(r, v, cx - textWidth(s, size) / 2, y, s, c, size);
}

// Centered text on a translucent dark band across [x, x + w], so the text
// stays readable over a busy playfield (pause, game over).
inline void banner(SDL_Renderer* r, const View& v, float x, float w, float centerY, const std::string& s,
                   SDL_FColor ink, float size = 4.0f) {
    const float h = 8.0f * size + 28.0f;
    fillRect(r, v, x, centerY - h / 2, w, h, rgb(8, 10, 18, 0.82f));
    textCentered(r, v, x + w / 2, centerY - 4.0f * size, s, ink, size);
}

} // namespace arcade
