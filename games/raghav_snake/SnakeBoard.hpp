#pragma once
// Snake rules (Milestone 5, Section 4). No SDL.
//
// Memory: the body is a linked list of Segments from a pool sized to the
// grid, so each move is one pool allocation (new head) and one free (tail).
// Food placement uses StackAllocator scratch; turns use a fixed buffer.
//
// Events:
//   InputEvent "up" "down" "left" "right"        turn (up to 2 queued)
//   InputEvent "dash_up" ... "dash_right"        jump 3 cells, then a cooldown
//   CollisionEvent{kSnake, food | kWall | kSelf}
//   DeathEvent{kSnake, 0, "wall" | "self"}
//   SpawnEvent{food, "food", x, y}
#include "engine/event/CoreEvents.hpp"
#include "engine/event/EventManager.hpp"
#include "engine/memory/PoolAllocator.hpp"
#include "../arcade_kit/StackAllocator.hpp"
#include "engine/time/Timeline.hpp"

#include <cstdint>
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
    float secondsPerMove = 0.17f;         // starting pace: about 5.9 moves per second
    float speedUpPerFood = 0.03f;         // each food makes moves 3% quicker
    float fastestSecondsPerMove = 0.07f;  // cap: about 14 moves per second
    int dashCells = 3;
    float dashCooldownSeconds = 1.5f;
    std::size_t scratchBytes = 4 * 1024;  // free-cell list for food placement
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
    // Direction of the next move (a queued turn, or the current heading).
    Dir nextHeading() const { return turnCount_ ? turns_[0] : heading_; }
    // 0 right after a move, approaching 1 just before the next one.
    float moveProgress() const;
    // True when the next move adds a segment instead of moving the tail.
    bool growing() const { return grow_ > 0; }
    bool dashReady() const { return dashCooldown_ <= 0; }
    float dashCooldownLeft() const { return dashCooldown_; }
    // Increases by one each time a dash starts (clients use it for effects).
    int dashes() const { return dashes_; }
    // Grid steps per second at the current score.
    float movesPerSecond() const { return 1.0f / interval(); }
    int headX() const { return head_->x; }
    int headY() const { return head_->y; }
    int foodX() const { return foodX_; }
    int foodY() const { return foodY_; }
    bool occupied(int x, int y) const;
    const SnakeConfig& config() const { return config_; }
    engine::memory::MemoryStats memory() const { return pool_.stats(); }
    engine::memory::MemoryStats scratchMemory() const { return scratch_.stats(); }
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
    float interval() const;

    SnakeConfig config_;
    engine::time::Timeline fallbackTime_;
    engine::event::EventManager events_;
    engine::memory::PoolAllocator<Segment> pool_;
    arcade::StackAllocator scratch_;
    std::vector<std::uint8_t> body_;  // occupancy, width x height, sized once
    Dir turns_[2] = {Dir::Right, Dir::Right};  // queued turns, oldest first
    int turnCount_ = 0;
    std::mt19937 rng_;

    Segment* head_ = nullptr;
    Segment* tail_ = nullptr;
    Dir heading_ = Dir::Right;
    Status status_ = Status::Playing;
    int length_ = 0, grow_ = 0, score_ = 0, foodX_ = 0, foodY_ = 0;
    float sinceMove_ = 0;
    int dashLeft_ = 0;  // cells still to jump from a dash
    float dashCooldown_ = 0;
    int dashes_ = 0;
    std::uint64_t foodId_ = 100;
};

} // namespace snake
