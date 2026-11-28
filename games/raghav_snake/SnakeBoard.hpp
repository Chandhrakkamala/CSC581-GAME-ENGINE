#pragma once
// Snake prototype (Milestone 5, Section 4). Rules only; no SDL.
//
// Memory: the body is a linked list of Segments from a fixed engine pool
// sized to the whole grid (the longest possible snake). Every move creates a
// new head and, unless the snake is growing, destroys the tail, so the pool
// sees one allocation and one free per move without ever touching the heap.
//
// Events (engine core types):
//   InputEvent "up" "down" "left" "right"          turn (queued, max 2)
//   InputEvent "dash_up" ... "dash_right"          double-tap: jump 3 cells ahead
//   CollisionEvent{head, food id | kWall | kSelf}  the head entered something
//   DeathEvent{kSnake, 0, "wall" | "self"}         game over
//   SpawnEvent{food id, "food", x, y}              food placed on a free cell
#include "engine/event/CoreEvents.hpp"
#include "engine/event/EventManager.hpp"
#include "engine/memory/ObjectAllocator.hpp"
#include "engine/time/Timeline.hpp"

#include <cstdint>
#include <deque>
#include <random>
#include <vector>

namespace snake {

enum class Dir { Up, Down, Left, Right };
enum class Status { Playing, Lost, Won };

struct Segment {
    int x = 0, y = 0;
    Segment* next = nullptr;  // toward the head
};

struct SnakeConfig {
    int width = 24, height = 18;
    int startLength = 4;
    float secondsPerMove = 0.12f;
    float fastestSecondsPerMove = 0.06f;
    int dashCells = 3;
    std::uint32_t seed = 481;
};

inline constexpr std::uint64_t kSnake = 1, kWall = 2, kSelf = 3;

class SnakeBoard {
public:
    explicit SnakeBoard(SnakeConfig config = {}, engine::time::Timeline* timeline = nullptr);
    ~SnakeBoard();
    SnakeBoard(const SnakeBoard&) = delete;
    SnakeBoard& operator=(const SnakeBoard&) = delete;

    void step(float dt);
    void reset();
    engine::event::EventManager& events() { return events_; }

    Status status() const { return status_; }
    int score() const { return score_; }
    int length() const { return length_; }
    Dir heading() const { return heading_; }
    int headX() const { return head_->x; }
    int headY() const { return head_->y; }
    int foodX() const { return foodX_; }
    int foodY() const { return foodY_; }
    bool occupied(int x, int y) const;
    const SnakeConfig& config() const { return config_; }
    engine::memory::MemoryStats memory() const { return pool_.stats(); }
    // Visits segments from tail to head.
    template<class Fn> void forEachSegment(Fn&& fn) const {
        for (const Segment* s = tail_; s; s = s->next) fn(*s);
    }
    // Places the food somewhere specific (tests, scripted demos).
    void placeFood(int x, int y);

private:
    void onInput(const engine::event::InputEvent& e);
    void onCollision(const engine::event::CollisionEvent& e);
    void move();
    void spawnFood();
    void clearBody();

    SnakeConfig config_;
    engine::time::Timeline fallbackTime_;
    engine::event::EventManager events_;
    engine::memory::ObjectAllocator<Segment> pool_;
    std::vector<std::uint8_t> body_;  // occupancy, width x height
    std::deque<Dir> turns_;
    std::mt19937 rng_;

    Segment* head_ = nullptr;
    Segment* tail_ = nullptr;
    Dir heading_ = Dir::Right;
    Status status_ = Status::Playing;
    int length_ = 0, grow_ = 0, score_ = 0, foodX_ = 0, foodY_ = 0;
    float sinceMove_ = 0;
    int dashLeft_ = 0;  // cells still to jump from a dash
    std::uint64_t foodId_ = 100;
};

} // namespace snake
