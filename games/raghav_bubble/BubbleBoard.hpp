#pragma once
// Bubble Burst: the rules of a hex-grid bubble shooter (Milestone 5, Section 3).
//
// Board owns every piece of game state and has no SDL dependency, so tests
// drive it through the same path the game uses:
//
//     bubble::Board board(config, bubble::levelOne());
//     board.events().raise(InputEvent{1, "fire"});   // what the Space key produces
//     board.step(1.0f / 60);
//
// Memory (Section 1):
//   * the grid is a fixed array sized at construction: it never allocates;
//   * popping/falling bubbles and sparks come from engine pools
//     (ObjectAllocator): they are created and destroyed on every match;
//   * flood fills borrow scratch arrays from a StackAllocator and roll it back
//     when the handler returns.
//
// Events (Milestone 4 manager, engine core event types):
//   InputEvent "aim"(-1..1) "fire" "swap" "bomb" -> gun
//   CollisionEvent{shot, target}  shot touched a bubble (target id) or the ceiling (0)
//   DeathEvent{bubble, shot, cause} cause = "match" | "drop" | "bomb"
//   SpawnEvent{shot, "next"}      load the next bubble after a launch
//   CeilingLowered                the grid moves down one row (game event)
#include "engine/event/CoreEvents.hpp"
#include "engine/event/EventManager.hpp"
#include "engine/memory/ObjectAllocator.hpp"
#include "engine/memory/StackAllocator.hpp"
#include "engine/time/Timeline.hpp"

#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace bubble {

enum class Color : std::uint8_t { None = 0, Red, Green, Blue, Yellow, Purple };
enum class Kind : std::uint8_t { Normal, Rainbow, Stone, Bomb };
enum class Status { Playing, Won, Lost };

struct Point { float x = 0, y = 0; };

struct Cell {
    Kind kind = Kind::Normal;
    Color color = Color::None;
    std::uint64_t id = 0;  // 0 = empty
    bool occupied() const { return id != 0; }
};

struct BoardConfig {
    int columns = 10;            // cells in even rows; odd rows hold columns - 1
    int rows = 13;               // grid rows down to the deadline
    float radius = 24;
    float left = 0, top = 64;    // playfield origin in pixels
    float shotSpeed = 1100;      // pixels per second
    float aimSpeedDeg = 100;     // degrees per second while a key is held
    float maxAimDeg = 78;        // 0 = straight up
    float lowerEverySeconds = 14;
    int bombCost = 3;            // matches needed to charge one bomb
    int rainbowEvery = 9;        // every Nth loaded bubble is a rainbow; 0 = never
    std::uint32_t seed = 581;
    std::size_t sparkCapacity = 192;
    std::size_t scratchBytes = 16 * 1024;
};

struct Shot {
    std::uint64_t id = 0;
    Kind kind = Kind::Normal;
    Color color = Color::None;
    float x = 0, y = 0, vx = 0, vy = 0;
};

// A bubble that left the grid: shrinking (popped) or falling (cut loose).
struct FallingBubble {
    float x = 0, y = 0, vx = 0, vy = 0;
    Color color = Color::None;
    Kind kind = Kind::Normal;
    bool popping = false;
    float age = 0;
};

struct Spark {
    float x = 0, y = 0, vx = 0, vy = 0, life = 0;
    Color color = Color::None;
};

struct CeilingLowered { int totalDrops = 0; };

struct MemoryReport {
    engine::memory::MemoryStats falling, sparks, scratch;
};

class Board {
public:
    // layout: one string per row, top first. 'R' 'G' 'B' 'Y' 'P' colors,
    // 'S' stone, '.' empty. Odd rows use columns - 1 characters.
    // Throws std::invalid_argument for a layout that does not fit the config.
    Board(BoardConfig config, std::vector<std::string> layout,
          engine::time::Timeline* timeline = nullptr);
    ~Board();
    Board(const Board&) = delete;
    Board& operator=(const Board&) = delete;

    // Applies queued input, advances the shot, animations and the ceiling
    // timer, then checks for a win or a loss.
    void step(float dt);
    // Reloads the layout and clears score, meter, shot and animations.
    void reset();

    engine::event::EventManager& events() { return events_; }

    // ---- state ------------------------------------------------------------
    Status status() const { return status_; }
    int score() const { return score_; }
    int bombCharge() const { return bombCharge_; }
    bool bombReady() const { return bombCharge_ >= config_.bombCost; }
    int ceilingDrops() const { return drops_; }
    float secondsUntilLowering() const { return config_.lowerEverySeconds - sinceLowered_; }
    float aimDegrees() const { return aim_; }
    void setAimDegrees(float degrees);
    Kind currentKind() const { return current_.kind; }
    Color currentColor() const { return current_.color; }
    Kind nextKind() const { return next_.kind; }
    Color nextColor() const { return next_.color; }
    const std::optional<Shot>& shot() const { return shot_; }
    const std::vector<FallingBubble*>& falling() const { return fallingList_; }
    const std::vector<Spark*>& sparks() const { return sparkList_; }
    MemoryReport memory() const;
    const BoardConfig& config() const { return config_; }

    // ---- grid ---------------------------------------------------------------
    int rows() const { return config_.rows; }
    int columnsIn(int row) const { return row % 2 ? config_.columns - 1 : config_.columns; }
    bool valid(int row, int col) const;
    const Cell& cell(int row, int col) const;
    int bubbleCount() const;
    Point cellCenter(int row, int col) const;
    float width() const { return config_.columns * 2 * config_.radius; }
    float deadlineY() const;
    Point gun() const;

    // Aim preview: writes up to `max` points of the shot's path (gun, wall
    // bounces, first contact). Returns the number written.
    int tracePath(Point* out, int max) const;

    // Puts a specific bubble in the gun (levels, tests).
    void loadCurrent(Kind kind, Color color);

private:
    struct Loaded { Kind kind = Kind::Normal; Color color = Color::None; };

    int index(int row, int col) const { return row * config_.columns + col; }
    Cell& at(int row, int col) { return grid_[static_cast<std::size_t>(index(row, col))]; }
    template<class Fn> void forNeighbors(int row, int col, Fn&& fn) const;
    bool attached(int row, int col) const;
    // Contact test for a ball at (x, y): returns the id hit, 0 for the
    // ceiling, or nullopt for no contact.
    std::optional<std::uint64_t> contactAt(float x, float y) const;
    int snapIndex(float x, float y) const;

    void onInput(const engine::event::InputEvent& e);
    void onCollision(const engine::event::CollisionEvent& e);
    void onDeath(const engine::event::DeathEvent& e);
    void onSpawn(const engine::event::SpawnEvent& e);
    void launch(Kind kind, Color color);
    void moveShot(float dt);
    void animate(float dt);
    void checkEnd();
    Loaded roll();
    void loadLayout();
    void clearEffects();

    BoardConfig config_;
    std::vector<std::string> layout_;
    engine::time::Timeline fallbackTime_;
    engine::event::EventManager events_;

    std::vector<Cell> grid_;
    std::optional<Shot> shot_;
    Loaded current_, next_;
    std::vector<Color> palette_;  // colors in the starting layout
    std::mt19937 rng_;

    engine::memory::ObjectAllocator<FallingBubble> fallingPool_;
    engine::memory::ObjectAllocator<Spark> sparkPool_;
    engine::memory::StackAllocator scratch_;
    std::vector<FallingBubble*> fallingList_;  // capacity reserved up front
    std::vector<Spark*> sparkList_;

    Status status_ = Status::Playing;
    float aim_ = 0, aimInput_ = 0, sinceLowered_ = 0;
    int score_ = 0, bombCharge_ = 0, drops_ = 0, loads_ = 0;
    std::uint64_t nextId_ = 1;
};

// The level shipped with the game: 6 rows, 4 colors, a few stones.
std::vector<std::string> levelOne();
char colorCode(Color color);

} // namespace bubble
