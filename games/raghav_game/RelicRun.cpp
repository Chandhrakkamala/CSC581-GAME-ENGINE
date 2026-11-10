#include "RelicRun.hpp"
#include "engine/Input.hpp"
#include "engine/Scaling.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace raghav_game {
using namespace engine::object;

RelicRun::RelicRun(engine::Engine& app)
    : app_(app), world_(true, &app.gameTimeline()), replayTime_(app.realTimeline(), 1000),
      replay_(replayTime_) {
    world_.events().subscribe<RunInput>([this](const auto&) { ++inputEvents_; });
    world_.events().subscribe<RunCollision>([this](const auto&) { ++contacts_; });
    world_.events().subscribe<RunDeath>([this](const auto&) { ++deaths_; });
    world_.events().subscribe<RunSpawn>([this](const auto&) { ++spawns_; });
}

void RelicRun::update(float dt) {
    using engine::Input::isKeyJustPressed;
    using engine::Input::isKeyPressed;
    if (isKeyJustPressed(SDL_SCANCODE_ESCAPE)) {
        app_.stop();
    }
    if (isKeyJustPressed(SDL_SCANCODE_F2)) {
        debug_ = !debug_;
    }
    using namespace engine::event;
    auto& controls = replay_.controls();
    if (isKeyJustPressed(SDL_SCANCODE_F5)) {
        controls.raise(StartRecordingEvent{});
    }
    if (isKeyJustPressed(SDL_SCANCODE_F6)) {
        controls.raise(StopRecordingEvent{});
    }
    if (isKeyJustPressed(SDL_SCANCODE_F7)) {
        controls.raise(StartPlaybackEvent{});
    }
    if (isKeyJustPressed(SDL_SCANCODE_F8)) {
        controls.raise(PlaybackControlEvent{1.0, !replay_.paused()});
    }
    if (isKeyJustPressed(SDL_SCANCODE_F9)) {
        controls.raise(StopPlaybackEvent{});
    }
    replay_.update(world_);
    if (replay_.playing()) {
        return; // historical state never enters the live model
    }
    Controls input;
    if (dt > 0) {
        input.horizontal =
            static_cast<float>(isKeyPressed(SDL_SCANCODE_D) || isKeyPressed(SDL_SCANCODE_RIGHT)) -
            static_cast<float>(isKeyPressed(SDL_SCANCODE_A) || isKeyPressed(SDL_SCANCODE_LEFT));
        input.jump = isKeyJustPressed(SDL_SCANCODE_SPACE) || isKeyJustPressed(SDL_SCANCODE_W) ||
                     isKeyJustPressed(SDL_SCANCODE_UP);
    }
    input.restart = isKeyJustPressed(SDL_SCANCODE_R);
    reset_ = world_.step(dt, input, app_.realTimeline().getTime() / 1000, networked_) || reset_;
    if (!networked_) {
        replay_.captureFrame(world_);
    }
}

void RelicRun::setRemoteStates(const std::vector<std::pair<std::uint32_t, engine::Entity>>& players,
                               const std::vector<MovingPlatform>& platforms,
                               const std::optional<engine::Entity>& patrol) {
    networked_ = true;
    std::vector<std::uint32_t> ids;
    for (const auto& entry : players) {
        ids.push_back(entry.first);
        world_.applyRemote(entry.first, entry.second, true);
    }
    world_.retainRemotePlayers(ids);
    for (const auto& p : platforms) {
        world_.applyRemote(p.id, p.entity, false);
    }
    if (patrol) {
        world_.applyRemote(kPatrolId, *patrol, false);
    }
    // Capture after merging remote state so the recording matches this frame.
    replay_.captureFrame(world_);
}

void RelicRun::render(SDL_Renderer* r, int width, int height) const {
    SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
    SDL_RenderClear(r);
    const bool proportional = engine::Scaling::mode() == engine::Scaling::Mode::Proportional;
    Camera camera;
    const auto& shown = displayedWorld();
    const auto& scene = shown.scene();
    camera.follow(scene.get<Transform>(kLocalPlayer), kWorldWidth, kWorldHeight,
                  proportional ? 1920.0f : static_cast<float>(width),
                  proportional ? 1080.0f : static_cast<float>(height));
    auto draw = [&](ObjectId id) {
        const auto& visual = scene.get<Renderable>(id);
        if (!visual.visible) {
            return;
        }
        auto rect =
            engine::Scaling::toScreenRect(camera.project(scene.get<Transform>(id)), width, height);
        SDL_SetRenderDrawColor(r, visual.color.r, visual.color.g, visual.color.b, visual.color.a);
        SDL_RenderFillRect(r, &rect);
        if (id == kLocalPlayer) {
            SDL_SetRenderDrawColor(r, 15, 40, 50, 255);
            SDL_RenderRect(r, &rect);
            SDL_FRect eyes{rect.x + rect.w * .22f, rect.y + rect.h * .22f, rect.w * .14f,
                           rect.h * .12f};
            SDL_RenderFillRect(r, &eyes);
            eyes.x = rect.x + rect.w * .64f;
            SDL_RenderFillRect(r, &eyes);
        }
        if (id == kSwitch) {
            SDL_SetRenderDrawColor(r, 15, 40, 50, 255);
            SDL_RenderRect(r, &rect);
            SDL_RenderLine(r, rect.x + rect.w * .25f, rect.y + rect.h * .5f, rect.x + rect.w * .75f,
                           rect.y + rect.h * .5f);
        }
    };
    for (auto id : scene.view<Transform, Renderable>()) {
        if (id != kLocalPlayer) {
            draw(id);
        }
    }
    draw(kLocalPlayer);
    if (debug_) {
        SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
        for (auto id : scene.view<Transform>()) {
            if (!scene.find<Renderable>(id)) {
                auto rect = engine::Scaling::toScreenRect(camera.project(scene.get<Transform>(id)),
                                                          width, height);
                SDL_RenderRect(r, &rect);
            }
        }
    }
    const float hudScale = std::clamp(width / 1280.0f, .75f, 1.25f);
    SDL_SetRenderScale(r, hudScale, hudScale);
    SDL_FRect hud{0, 0, width / hudScale, 126};
    SDL_SetRenderDrawColor(r, 16, 18, 20, 255);
    SDL_RenderFillRect(r, &hud);
    SDL_SetRenderDrawColor(r, 230, 230, 230, 255);
    const char* objective =
        shown.progress().completed()
            ? "RUN COMPLETE"
            : (shown.progress().hasRelic() ? "RELIC FOUND - RETURN TO THE LEFT EXIT"
                                           : "FIND THE RELIC BEYOND THE PIT AND LIFT");
    SDL_RenderDebugText(r, 20, 16, objective);
    char status[160];
    std::snprintf(status, sizeof status, "JEWELS %d / 15   %s   CAMERA %.0f   BRIDGE %s",
                  shown.progress().jewelsCollected(), proportional ? "PROPORTIONAL" : "PIXEL",
                  camera.x, shown.gateOpen() ? "OPEN FOR EVERYONE" : "REACH FAR-BANK BLUE RELAY");
    SDL_RenderDebugText(r, 20, 38, status);
    SDL_RenderDebugText(
        r, 20, 60,
        "A/D MOVE  SPACE JUMP  R RESTART  P PAUSE  1/2/3 SPEED  O SCALE  F2 HIDDEN OBJECTS");
    SDL_RenderDebugText(r, 20, 82, replay_.status().c_str());
    std::snprintf(
        status, sizeof status, "EVENTS INPUT %llu  CONTACT %llu  DEATH %llu  SPAWN %llu%s",
        static_cast<unsigned long long>(inputEvents_), static_cast<unsigned long long>(contacts_),
        static_cast<unsigned long long>(deaths_), static_cast<unsigned long long>(spawns_),
        replay_.playing() ? "   HISTORICAL VIEW" : "");
    SDL_RenderDebugText(r, 20, 104, status);
    SDL_SetRenderScale(r, 1, 1);
    if (shown.progress().completed()) {
        renderCompletionOverlay(r, width, height);
    }
}

void RelicRun::renderCompletionOverlay(SDL_Renderer* r, int width, int height) const {
    const float scale = std::min(width / 960.0f, height / 540.0f);
    if (scale <= 0) {
        return;
    }
    SDL_BlendMode previousBlend = SDL_BLENDMODE_NONE;
    SDL_GetRenderDrawBlendMode(r, &previousBlend);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 185);
    SDL_FRect screen{0, 0, static_cast<float>(width), static_cast<float>(height)};
    SDL_RenderFillRect(r, &screen);

    SDL_SetRenderScale(r, scale, scale);
    const float viewWidth = width / scale;
    const float viewHeight = height / scale;
    SDL_FRect panel{(viewWidth - 600) / 2, (viewHeight - 230) / 2, 600, 230};
    SDL_SetRenderDrawColor(r, 24, 54, 41, 255);
    SDL_RenderFillRect(r, &panel);
    SDL_SetRenderDrawColor(r, 98, 208, 140, 255);
    SDL_RenderRect(r, &panel);
    auto centeredText = [&](const char* text, float y, float textScale, SDL_Color color) {
        SDL_SetRenderScale(r, scale * textScale, scale * textScale);
        SDL_SetRenderDrawColor(r, color.r, color.g, color.b, color.a);
        const float textWidth = static_cast<float>(std::strlen(text)) * 8 * textScale;
        SDL_RenderDebugText(r, (viewWidth - textWidth) / (2 * textScale), y / textScale, text);
    };
    centeredText("RELIC RUN COMPLETE", panel.y + 35, 2, {255, 239, 151, 255});
    centeredText("RELIC RECOVERED", panel.y + 80, 1.5f, {220, 240, 225, 255});
    char score[64];
    std::snprintf(score, sizeof score, "JEWELS COLLECTED: %d / 15",
                  displayedWorld().progress().jewelsCollected());
    centeredText(score, panel.y + 110, 1.5f, {220, 240, 225, 255});
    centeredText("R: RESTART     ESC: QUIT", panel.y + 165, 1.5f, {255, 255, 255, 255});
    SDL_SetRenderScale(r, 1, 1);
    SDL_SetRenderDrawBlendMode(r, previousBlend);
}
} // namespace raghav_game
