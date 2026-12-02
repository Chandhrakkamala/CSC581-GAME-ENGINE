#include "SnakeBoard.hpp"

#include "../arcade_kit/Scratch.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace snake {

using engine::event::CollisionEvent;
using engine::event::DeathEvent;
using engine::event::InputEvent;
using engine::event::Priority;
using engine::event::SpawnEvent;

namespace {
bool opposite(Dir a, Dir b) {
    return (a == Dir::Up && b == Dir::Down) || (a == Dir::Down && b == Dir::Up) ||
           (a == Dir::Left && b == Dir::Right) || (a == Dir::Right && b == Dir::Left);
}

bool parseDir(const std::string& s, Dir& out) {
    if (s == "up") out = Dir::Up;
    else if (s == "down") out = Dir::Down;
    else if (s == "left") out = Dir::Left;
    else if (s == "right") out = Dir::Right;
    else return false;
    return true;
}
} // namespace

SnakeBoard::SnakeBoard(SnakeConfig config, engine::time::Timeline* timeline)
    : config_(config),
      fallbackTime_(engine::time::systemClock(), 1000),
      events_(timeline ? *timeline : fallbackTime_),
      // The longest possible snake fills the grid, so that is the pool size.
      pool_(static_cast<std::size_t>(config.width * config.height)),
      scratch_(config.scratchBytes),
      rng_(config.seed) {
    if (config_.width < 6 || config_.height < 4 || config_.startLength < 2 ||
        config_.startLength > config_.width / 2) {
        throw std::invalid_argument("Snake grid is too small for the starting length");
    }
    events_.subscribe<InputEvent>([this](const InputEvent& e) { onInput(e); });
    events_.subscribe<CollisionEvent>([this](const CollisionEvent& e) { onCollision(e); });
    events_.subscribe<DeathEvent>([this](const DeathEvent&) { status_ = Status::Lost; });
    events_.subscribe<SpawnEvent>([this](const SpawnEvent& e) {
        if (e.kind != "food") return;
        foodId_ = e.entity;
        foodX_ = static_cast<int>(e.x);
        foodY_ = static_cast<int>(e.y);
    });
    reset();
}

SnakeBoard::~SnakeBoard() { clearBody(); }

void SnakeBoard::clearBody() {
    while (tail_) {
        Segment* next = tail_->next;
        pool_.destroy(tail_);
        tail_ = next;
    }
    head_ = nullptr;
}

void SnakeBoard::reset() {
    clearBody();
    events_.discardIf([](const auto&, const auto&) { return true; });
    body_.assign(static_cast<std::size_t>(config_.width * config_.height), 0);
    turnCount_ = 0;
    heading_ = Dir::Right;
    status_ = Status::Playing;
    length_ = config_.startLength;
    grow_ = score_ = 0;
    sinceMove_ = 0;
    dashLeft_ = 0;
    dashCooldown_ = 0;
    dashes_ = 0;
    rng_.seed(config_.seed);
    const int y = config_.height / 2, headX = config_.width / 2;
    for (int x = headX - config_.startLength + 1; x <= headX; ++x) {
        Segment* s = pool_.create(Segment{x, y, nullptr});
        if (head_) head_->next = s; else tail_ = s;
        head_ = s;
        body_[static_cast<std::size_t>(y * config_.width + x)] = 1;
    }
    spawnFood();
    events_.dispatchDue();
}

bool SnakeBoard::occupied(int x, int y) const {
    if (x < 0 || y < 0 || x >= config_.width || y >= config_.height) return false;
    return body_[static_cast<std::size_t>(y * config_.width + x)] != 0;
}

void SnakeBoard::placeFood(int x, int y) {
    foodX_ = x;
    foodY_ = y;
}

float SnakeBoard::interval() const {
    // Geometric speed-up: early food changes the pace a little, so the game
    // starts calm and grows faster as the snake grows.
    const float pace = config_.secondsPerMove * std::pow(1.0f - config_.speedUpPerFood, static_cast<float>(score_));
    return std::max(config_.fastestSecondsPerMove, pace);
}

float SnakeBoard::moveProgress() const {
    return std::clamp(sinceMove_ / interval(), 0.0f, 1.0f);
}

void SnakeBoard::spawnFood() {
    // The free-cell list lives only for this call: borrow it from the stack
    // allocator instead of building a heap vector on every food.
    arcade::ScratchScope scope(scratch_);
    const auto cells = static_cast<std::size_t>(config_.width * config_.height);
    int* free = arcade::scratchArray<int>(scratch_, cells);
    std::size_t count = 0;
    for (std::size_t i = 0; i < cells; ++i) if (!body_[i]) free[count++] = static_cast<int>(i);
    if (count == 0) {
        status_ = Status::Won;
        return;
    }
    const int cell = free[std::uniform_int_distribution<std::size_t>(0, count - 1)(rng_)];
    events_.raise(SpawnEvent{foodId_ + 1, "food", static_cast<float>(cell % config_.width),
                             static_cast<float>(cell / config_.width)});
}

void SnakeBoard::onInput(const InputEvent& e) {
    if (status_ != Status::Playing) return;
    const Dir facing = turnCount_ ? turns_[turnCount_ - 1] : heading_;
    Dir d;
    if (e.action.rfind("dash_", 0) == 0) {
        // Section 2 sequence: a double tap of the direction already held
        // launches the snake forward instead of being two ignored turns.
        // A cooldown keeps it a tactical move rather than a speed hack.
        if (parseDir(e.action.substr(5), d) && d == facing && dashCooldown_ <= 0) {
            dashLeft_ = config_.dashCells;
            dashCooldown_ = config_.dashCooldownSeconds;
            ++dashes_;
        }
        return;
    }
    if (!parseDir(e.action, d)) return;
    if (d == facing || opposite(d, facing) || turnCount_ >= 2) return;
    turns_[turnCount_++] = d;
}

void SnakeBoard::step(float dt) {
    events_.dispatchDue();
    if (status_ != Status::Playing) return;
    // Each move is followed by a dispatch, so a collision ends the game
    // before the next move happens (a dash cannot pass through a wall).
    while (dashLeft_ > 0 && status_ == Status::Playing) {
        --dashLeft_;
        move();
        events_.dispatchDue();
    }
    dashCooldown_ = std::max(0.0f, dashCooldown_ - dt);
    sinceMove_ += dt;
    while (sinceMove_ >= interval() && status_ == Status::Playing) {
        sinceMove_ -= interval();
        move();
        events_.dispatchDue();
    }
}

void SnakeBoard::move() {
    if (turnCount_) {
        heading_ = turns_[0];
        turns_[0] = turns_[1];
        --turnCount_;
    }
    int nx = head_->x, ny = head_->y;
    switch (heading_) {
        case Dir::Up: --ny; break;
        case Dir::Down: ++ny; break;
        case Dir::Left: --nx; break;
        case Dir::Right: ++nx; break;
    }
    if (nx < 0 || ny < 0 || nx >= config_.width || ny >= config_.height) {
        events_.raise(CollisionEvent{kSnake, kWall}, Priority::High);
        return;
    }
    // The tail leaves its cell on this move unless the snake is growing, so
    // following your own tail closely is legal.
    const bool tailMoves = grow_ == 0;
    if (occupied(nx, ny) && !(tailMoves && nx == tail_->x && ny == tail_->y)) {
        events_.raise(CollisionEvent{kSnake, kSelf}, Priority::High);
        return;
    }
    if (tailMoves) {
        Segment* old = tail_;
        tail_ = old->next;
        body_[static_cast<std::size_t>(old->y * config_.width + old->x)] = 0;
        pool_.destroy(old);
    } else {
        --grow_;
        ++length_;
    }
    Segment* fresh = pool_.create(Segment{nx, ny, nullptr});
    if (!fresh) {  // cannot happen: the pool holds the whole grid
        status_ = Status::Won;
        return;
    }
    head_->next = fresh;
    head_ = fresh;
    if (!tail_) tail_ = fresh;
    body_[static_cast<std::size_t>(ny * config_.width + nx)] = 1;
    if (nx == foodX_ && ny == foodY_) events_.raise(CollisionEvent{kSnake, foodId_});
}

void SnakeBoard::onCollision(const CollisionEvent& e) {
    if (e.a != kSnake || status_ != Status::Playing) return;
    if (e.b == kWall || e.b == kSelf) {
        events_.raise(DeathEvent{kSnake, 0, e.b == kWall ? "wall" : "self"}, Priority::High);
        return;
    }
    if (e.b == foodId_) {
        ++score_;
        ++grow_;
        spawnFood();
    }
}

} // namespace snake
