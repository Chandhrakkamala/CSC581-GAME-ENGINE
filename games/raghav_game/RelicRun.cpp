#include "RelicRun.hpp"
#include "engine/Input.hpp"
#include "engine/Scaling.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace raghav_game {
using namespace engine::object;
void RelicRun::update(float dt) {
    using engine::Input::isKeyJustPressed;
    using engine::Input::isKeyPressed;
    if (isKeyJustPressed(SDL_SCANCODE_ESCAPE)) app_.stop();
    if (isKeyJustPressed(SDL_SCANCODE_F2)) debug_=!debug_;
    Controls input;
    if (dt>0) {
        input.horizontal=static_cast<float>(isKeyPressed(SDL_SCANCODE_D)||isKeyPressed(SDL_SCANCODE_RIGHT))-
                         static_cast<float>(isKeyPressed(SDL_SCANCODE_A)||isKeyPressed(SDL_SCANCODE_LEFT));
        input.jump=isKeyJustPressed(SDL_SCANCODE_SPACE)||isKeyJustPressed(SDL_SCANCODE_W)||isKeyJustPressed(SDL_SCANCODE_UP);
    }
    input.restart=isKeyJustPressed(SDL_SCANCODE_R);
    reset_=world_.step(dt,input,app_.realTimeline().getTime()/1000,networked_)||reset_;
}

void RelicRun::setRemoteStates(const std::vector<std::pair<std::uint32_t,engine::Entity>>& players,
                               const std::vector<MovingPlatform>& platforms, const std::optional<engine::Entity>& patrol) {
    networked_=true;
    std::vector<std::uint32_t> ids;
    for (const auto& entry:players) { ids.push_back(entry.first); world_.applyRemote(entry.first,entry.second,true); }
    world_.retainRemotePlayers(ids);
    for (const auto& p:platforms) world_.applyRemote(p.id,p.entity,false);
    if (patrol) world_.applyRemote(kPatrolId,*patrol,false);
}

void RelicRun::render(SDL_Renderer* r, int width, int height) const {
    SDL_SetRenderDrawColor(r,0,0,0,255); SDL_RenderClear(r);
    const bool proportional=engine::Scaling::mode()==engine::Scaling::Mode::Proportional;
    Camera camera;
    const auto& scene=world_.scene();
    camera.follow(scene.get<Transform>(kLocalPlayer),kWorldWidth,kWorldHeight,
                  proportional?1920.0f:static_cast<float>(width),proportional?1080.0f:static_cast<float>(height));
    auto draw=[&](ObjectId id) {
        const auto& visual=scene.get<Renderable>(id);
        if (!visual.visible) return;
        auto rect=engine::Scaling::toScreenRect(camera.project(scene.get<Transform>(id)),width,height);
        SDL_SetRenderDrawColor(r,visual.color.r,visual.color.g,visual.color.b,visual.color.a);
        SDL_RenderFillRect(r,&rect);
    };
    for (auto id:scene.view<Transform,Renderable>()) if (id!=kLocalPlayer) draw(id);
    draw(kLocalPlayer);
    if (debug_) {
        SDL_SetRenderDrawColor(r,255,255,255,255);
        for (auto id:scene.view<Transform>()) if (!scene.find<Renderable>(id)) {
            auto rect=engine::Scaling::toScreenRect(camera.project(scene.get<Transform>(id)),width,height);
            SDL_RenderRect(r,&rect);
        }
    }
    SDL_FPoint factors=proportional?engine::Scaling::proportionalFactors(width,height):SDL_FPoint{1,1};
    SDL_SetRenderScale(r,factors.x,factors.y);
    SDL_FRect hud{0,0,1920,135};
    SDL_SetRenderDrawColor(r,16,18,20,255); SDL_RenderFillRect(r,&hud);
    SDL_SetRenderDrawColor(r,230,230,230,255);
    const char* objective = world_.progress().completed() ? "RUN COMPLETE" :
        (world_.progress().hasRelic() ? "RELIC FOUND - RETURN TO THE LEFT EXIT" : "FIND THE RELIC BEYOND THE PIT AND LIFT");
    SDL_RenderDebugText(r,35,25,objective);
    char status[160];
    std::snprintf(status,sizeof status,"JEWELS %d / 15   %s   CAMERA %.0f   %s",world_.progress().jewelsCollected(),
                  proportional?"PROPORTIONAL":"PIXEL",camera.x,world_.progress().completed()?"RUN COMPLETE - R TO RESTART":"");
    SDL_RenderDebugText(r,35,55,status);
    SDL_RenderDebugText(r,35,85,"A/D MOVE  SPACE JUMP  R RESTART  P PAUSE  1/2/3 SPEED  O SCALE  F2 HIDDEN OBJECTS");
    SDL_SetRenderScale(r,1,1);
    if (world_.progress().completed()) renderCompletionOverlay(r,width,height);
}

void RelicRun::renderCompletionOverlay(SDL_Renderer* r, int width, int height) const {
    // Screen UI follows the window size in either world-scaling mode, not the camera.
    const float scale = std::min(width / 960.0f, height / 540.0f);
    if (scale <= 0) return;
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
    std::snprintf(score, sizeof score, "JEWELS COLLECTED: %d / 15", world_.progress().jewelsCollected());
    centeredText(score, panel.y + 110, 1.5f, {220, 240, 225, 255});
    centeredText("R: RESTART     ESC: QUIT", panel.y + 165, 1.5f, {255, 255, 255, 255});
    SDL_SetRenderScale(r, 1, 1);
    SDL_SetRenderDrawBlendMode(r, previousBlend);
}
}
