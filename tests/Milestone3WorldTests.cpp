#include "RelicRunWorld.hpp"
#include "engine/Input.hpp"
#include "engine/Scaling.hpp"
#include "engine/Engine.hpp"
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace engine::object;
using namespace raghav_game;
namespace {
void check(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }
void near(float a,float b,const char* msg) { check(std::abs(a-b)<0.05f,msg); }
void sceneLifecycle() {
    Scene scene;
    struct GameSpecific { int value; };
    scene.create(42); scene.emplace<GameSpecific>(42,7);
    check(scene.get<GameSpecific>(42).value==7,"game property is readable");
    scene.remove(42);
    check(scene.contains(42),"removal waits for frame boundary");
    scene.flushRemovals();
    check(!scene.contains(42)&&!scene.find<GameSpecific>(42),"removal erases properties");
    bool rejected=false;
    try { scene.create(42); } catch (const std::invalid_argument&) { rejected=true; }
    check(rejected,"stale IDs cannot alias new objects");
}
void inputBinding() {
    engine::Engine app("control test");
    engine::Input::reset(); engine::Scaling::setMode(engine::Scaling::Mode::Pixel);
    std::array<bool,SDL_SCANCODE_COUNT> keys{};
    keys[SDL_SCANCODE_O]=true;
    engine::Input::update(keys.data(),keys.size()); app.processControls();
    check(engine::Scaling::mode()==engine::Scaling::Mode::Proportional,"engine input toggles scaling");
    engine::Input::update(keys.data(),keys.size()); app.processControls();
    check(engine::Scaling::mode()==engine::Scaling::Mode::Proportional,"holding does not repeat");
    keys[SDL_SCANCODE_O]=false; engine::Input::update(keys.data(),keys.size()); app.processControls();
    keys[SDL_SCANCODE_O]=true; engine::Input::update(keys.data(),keys.size()); app.processControls();
    check(engine::Scaling::mode()==engine::Scaling::Mode::Pixel,"second press toggles back");
    app.setScalingKey(SDL_SCANCODE_UNKNOWN);
    engine::Input::reset(); engine::Input::update(keys.data(),keys.size()); app.processControls();
    check(engine::Scaling::mode()==engine::Scaling::Mode::Pixel,"binding can be disabled");
}
void hiddenDeathAndProgress() {
    RelicRunWorld world;
    auto& s=world.scene();
    check(s.view<SpawnPoint>().size()==4,"four actual spawn objects exist");
    for (auto id:s.view<SpawnPoint>()) check(!s.find<Renderable>(id),"spawn has no renderer");
    auto& t=s.get<Transform>(kLocalPlayer);
    t={3300,202,48,64}; world.step(1.0f/120,{},0);
    check(world.progress().hasRelic(),"overlap collects required relic");
    t={2000,1050,48,64};
    s.get<Body>(kLocalPlayer).velocityY=200;
    check(world.step(1.0f/120,{},0),"death trigger reports reset");
    near(world.player().x,100,"death uses designated spawn");
    near(world.player().velocityY,0,"death clears velocity");
    check(!world.progress().hasRelic()&&!world.progress().completed(),"death resets personal progression");
    for (auto id:s.view<DeathZone>()) check(!s.find<Renderable>(id),"death zone is hidden");
}
void jumpsAndPlatforms() {
    RelicRunWorld world;
    auto& s=world.scene();
    world.step(1.0f/120,{0,true,false},0);
    check(world.player().velocityY<0,"grounded jump launches");
    const float before=world.player().velocityY;
    world.step(1.0f/120,{0,true,false},0);
    check(world.player().velocityY>before,"midair jump does not relaunch");
    auto& p=s.get<Transform>(kLocalPlayer);
    p={2000,776,48,64}; s.get<Body>(kLocalPlayer)={0,0,true};
    world.step(1.0f/120,{},0);
    check(world.support()==kShuttleId,"lands on shuttle");
    world.step(1.0f/120,{},100'000);
    near(world.player().x,2012,"shuttle carries exactly once");
    world.step(1.0f/120,{},100'000);
    near(world.player().x,2012,"same platform time causes no duplicate carry");
    const auto h=s.get<MovementPath>(kShuttleId).at(1'000'000,160,30);
    const auto v=s.get<MovementPath>(kLiftId).at(1'000'000,160,30);
    check(h.x>1960&&h.y==840&&v.x==2600&&v.y<840,"two distinct movement axes");
}
void cameraAndRemoteMembership() {
    RelicRunWorld world;
    Camera camera;
    Transform player{3300,206,48,64};
    camera.follow(player,3840,1080,1920,1080);
    near(camera.x,1920,"camera clamps at far edge");
    near(camera.project(player).x,1380,"camera subtracts view without changing world");
    near(player.x,3300,"camera preserves world coordinates");
    world.applyRemote(77,engine::Entity(300,800,48,64),true);
    world.retainRemotePlayers({77});
    check(world.scene().contains(77),"remote player appears");
    world.retainRemotePlayers({});
    check(!world.scene().contains(77)&&world.scene().contains(kShuttleId),"disconnect preserves shared level");
    world.applyRemote(77,engine::Entity(500,700,48,64),true);
    world.retainRemotePlayers({77});
    check(world.scene().view<RemotePlayer>().size()==1,"reconnection with reused transport ID creates a fresh local identity");
}
void completeRoute(bool networked) {
    RelicRunWorld world;
    int frame = 0;
    std::int64_t time=0;
    auto tick=[&](Controls controls) {
        time+=8333;
        if (networked && ++frame % 2 == 0) {
            // Server snapshots at 60 Hz, local simulation at 120 Hz.
            for (auto id : world.scene().view<MovementPath>()) {
                const auto& current = world.scene().get<Transform>(id);
                const auto next = world.scene().get<MovementPath>(id).at(time,current.width,current.height);
                world.applyRemote(static_cast<std::uint32_t>(id),engine::Entity(next.x,next.y,next.width,next.height),false);
            }
        }
        check(!world.step(1.0f/120,controls,time,networked),"scripted route must avoid hazards/death");
    };
    auto reach=[&](float x,float top) {
        for(int i=0;i<1800;++i) {
            const auto p=world.player();
            if (world.progress().completed() || (world.grounded()&&std::abs(p.x-x)<8&&std::abs(p.y+p.height-top)<2)) return;
            tick({std::clamp((x-p.x)/20.0f,-1.0f,1.0f),world.grounded(),false});
        }
        throw std::runtime_error("Route waypoint unreachable: "+std::to_string(x)+","+std::to_string(top)+" actual "+std::to_string(world.player().x)+","+std::to_string(world.player().y));
    };
    for(auto goal:std::array<SDL_FPoint,10>{{{290,840},{540,840},{380,700},{500,570},{800,570},{1080,570},{1370,570},{1480,700},{1590,840},{1870,980}}}) reach(goal.x,goal.y);
    auto board=[&](ObjectId id) {
        const auto& motion=world.scene().get<MovementPath>(id);
        float target=0;
        bool ready=false;
        for(int i=0;i<2000;++i) {
            const auto predicted=motion.at(time+1'050'000,160,30);
            target=predicted.x+50;
            if (id==kShuttleId) ready=std::abs(target-world.player().x)<310;
            else ready=world.scene().get<Transform>(id).y>800;
            if(ready) break;
            tick({});
        }
        check(ready,"moving platform offers a boarding window");
        for(int i=0;i<600;++i) {
            if(world.support()==id) return;
            tick({std::clamp((target-world.player().x)/20.0f,-1.0f,1.0f),world.grounded(),false});
        }
        throw std::runtime_error("Failed to board moving platform");
    };
    board(kShuttleId);
    for(int i=0;world.scene().get<Transform>(kShuttleId).x<2180&&i<1000;++i) tick({});
    reach(2500,980);
    board(kLiftId);
    for(int i=0;world.scene().get<Transform>(kLiftId).y>590&&i<2000;++i) tick({});
    reach(2820,560); reach(3070,420); reach(3310,270);
    check(world.progress().hasRelic(),"script reaches relic beyond camera boundary");
    reach(3070,420); reach(2820,560); reach(2500,980);
    board(kShuttleId);
    for(int i=0;world.scene().get<Transform>(kShuttleId).x>2030&&i<1000;++i) tick({});
    reach(1850,980); reach(1750,980);
    check(world.progress().completed(),"script completes both-direction route through actual controls");
}
}
int main() {
    try {
        sceneLifecycle(); inputBinding(); hiddenDeathAndProgress(); jumpsAndPlatforms(); cameraAndRemoteMembership(); completeRoute(false); completeRoute(true);
        std::cout<<"Scene, controls, triggers, camera, membership, and complete offline/network-snapshot routes passed\n";
        return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
