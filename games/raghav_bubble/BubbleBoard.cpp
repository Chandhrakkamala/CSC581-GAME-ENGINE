#include "BubbleBoard.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace bubble {

using engine::event::CollisionEvent;
using engine::event::DeathEvent;
using engine::event::InputEvent;
using engine::event::Priority;
using engine::event::SpawnEvent;

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kPopSeconds = 0.22f;
constexpr float kGravity = 2200.0f;
constexpr float kSparkSeconds = 0.45f;
constexpr int kSparksPerPop = 6;

// Contact distance between two bubble centers. Less than a full diameter, so
// a shot can slip through a gap that looks open, as players expect.
constexpr float kContactFactor = 1.7f;
// A bomb clears every bubble whose center is within this many radii.
constexpr float kBlastFactor = 4.3f;

Color colorFromCode(char c) {
    switch (c) {
        case 'R': return Color::Red;
        case 'G': return Color::Green;
        case 'B': return Color::Blue;
        case 'Y': return Color::Yellow;
        case 'P': return Color::Purple;
        default: return Color::None;
    }
}

// Rolls a StackAllocator back to where it was when the scope began.
class ScratchScope {
public:
    explicit ScratchScope(engine::memory::StackAllocator& stack) : stack_(stack), marker_(stack.getMarker()) {}
    ~ScratchScope() { stack_.freeToMarker(marker_); }
    ScratchScope(const ScratchScope&) = delete;
    ScratchScope& operator=(const ScratchScope&) = delete;
private:
    engine::memory::StackAllocator& stack_;
    engine::memory::StackAllocator::Marker marker_;
};

template<class T>
T* scratchArray(engine::memory::StackAllocator& stack, std::size_t count) {
    T* out = stack.makeArray<T>(count);
    if (!out) throw std::length_error("Bubble scratch memory is too small for this grid");
    std::fill(out, out + count, T{});
    return out;
}

} // namespace

char colorCode(Color color) {
    switch (color) {
        case Color::Red: return 'R';
        case Color::Green: return 'G';
        case Color::Blue: return 'B';
        case Color::Yellow: return 'Y';
        case Color::Purple: return 'P';
        default: return '.';
    }
}

std::vector<std::string> levelOne() {
    // Even rows hold 10 cells, odd rows 9. Two stones sit where a careless
    // player will cut them loose for bonus points.
    return {
        "RRYYBBGGRR",
        "RYYBBGGRR",
        "BBGGSRRYYB",
        "BGGRRYYBB",
        "YYRRBBGGSY",
        "YRRBBGGYY",
    };
}

Board::Board(BoardConfig config, std::vector<std::string> layout, engine::time::Timeline* timeline)
    : config_(config),
      layout_(std::move(layout)),
      fallbackTime_(engine::time::systemClock(), 1000),
      events_(timeline ? *timeline : fallbackTime_),
      rng_(config.seed),
      fallingPool_(engine::memory::ObjectAllocator<FallingBubble>::Mode::Pool,
                   static_cast<std::size_t>(config.rows * config.columns)),
      sparkPool_(engine::memory::ObjectAllocator<Spark>::Mode::Pool, config.sparkCapacity),
      scratch_(config.scratchBytes) {
    if (config_.columns < 3 || config_.rows < 2 || config_.radius <= 0) {
        throw std::invalid_argument("Board needs at least 3 columns, 2 rows and a positive radius");
    }
    if (static_cast<int>(layout_.size()) > config_.rows) {
        throw std::invalid_argument("Layout has more rows than the board");
    }
    for (std::size_t r = 0; r < layout_.size(); ++r) {
        if (static_cast<int>(layout_[r].size()) > columnsIn(static_cast<int>(r))) {
            throw std::invalid_argument("Layout row " + std::to_string(r) + " is too wide");
        }
    }
    // The animation lists never grow past the pools, so reserve once and
    // never touch the heap again during play.
    fallingList_.reserve(static_cast<std::size_t>(config_.rows * config_.columns));
    sparkList_.reserve(config_.sparkCapacity);

    events_.subscribe<InputEvent>([this](const InputEvent& e) { onInput(e); });
    events_.subscribe<CollisionEvent>([this](const CollisionEvent& e) { onCollision(e); });
    events_.subscribe<DeathEvent>([this](const DeathEvent& e) { onDeath(e); });
    events_.subscribe<SpawnEvent>([this](const SpawnEvent& e) { onSpawn(e); });
    events_.subscribe<CeilingLowered>([this](const CeilingLowered& e) {
        drops_ = e.totalDrops;
        checkEnd();
    });
    reset();
}

Board::~Board() { clearEffects(); }

void Board::reset() {
    clearEffects();
    events_.discardIf([](const auto&, const auto&) { return true; });
    shot_.reset();
    status_ = Status::Playing;
    aim_ = aimInput_ = sinceLowered_ = 0;
    score_ = bombCharge_ = drops_ = loads_ = 0;
    rng_.seed(config_.seed);
    loadLayout();
    current_ = roll();
    next_ = roll();
}

void Board::loadLayout() {
    grid_.assign(static_cast<std::size_t>(config_.rows * config_.columns), Cell{});
    palette_.clear();
    for (std::size_t r = 0; r < layout_.size(); ++r) {
        for (std::size_t c = 0; c < layout_[r].size(); ++c) {
            const char code = layout_[r][c];
            Cell& cell = at(static_cast<int>(r), static_cast<int>(c));
            if (code == '.') continue;
            if (code == 'S') {
                cell = Cell{Kind::Stone, Color::None, nextId_++};
                continue;
            }
            const Color color = colorFromCode(code);
            if (color == Color::None) throw std::invalid_argument(std::string("Unknown layout code ") + code);
            cell = Cell{Kind::Normal, color, nextId_++};
            if (std::find(palette_.begin(), palette_.end(), color) == palette_.end()) palette_.push_back(color);
        }
    }
    if (palette_.empty()) palette_ = {Color::Red, Color::Blue};
}

void Board::clearEffects() {
    for (auto* f : fallingList_) fallingPool_.destroy(f);
    for (auto* s : sparkList_) sparkPool_.destroy(s);
    fallingList_.clear();
    sparkList_.clear();
}

// ---- geometry ------------------------------------------------------------------

bool Board::valid(int row, int col) const {
    return row >= 0 && row < config_.rows && col >= 0 && col < columnsIn(row);
}

const Cell& Board::cell(int row, int col) const {
    if (!valid(row, col)) throw std::out_of_range("No such cell");
    return grid_[static_cast<std::size_t>(index(row, col))];
}

int Board::bubbleCount() const {
    return static_cast<int>(std::count_if(grid_.begin(), grid_.end(), [](const Cell& c) { return c.occupied(); }));
}

Point Board::cellCenter(int row, int col) const {
    const float r = config_.radius;
    const float rowHeight = r * std::sqrt(3.0f);
    const float top = config_.top + static_cast<float>(drops_) * rowHeight;
    return {config_.left + r + static_cast<float>(col) * 2 * r + (row % 2 ? r : 0),
            top + r + static_cast<float>(row) * rowHeight};
}

float Board::deadlineY() const {
    const float r = config_.radius;
    return config_.top + 2 * r + static_cast<float>(config_.rows - 1) * r * std::sqrt(3.0f);
}

Point Board::gun() const {
    return {config_.left + width() / 2, deadlineY() + 2.4f * config_.radius};
}

void Board::setAimDegrees(float degrees) {
    aim_ = std::clamp(degrees, -config_.maxAimDeg, config_.maxAimDeg);
}

template<class Fn>
void Board::forNeighbors(int row, int col, Fn&& fn) const {
    // Offset hex rows: odd rows sit half a cell to the right, so the cells
    // above and below are (col-1, col) on even rows and (col, col+1) on odd rows.
    const int shift = row % 2 ? 0 : -1;
    const int candidates[6][2] = {
        {row, col - 1}, {row, col + 1},
        {row - 1, col + shift}, {row - 1, col + shift + 1},
        {row + 1, col + shift}, {row + 1, col + shift + 1},
    };
    for (const auto& n : candidates) {
        if (valid(n[0], n[1])) fn(n[0], n[1]);
    }
}

bool Board::attached(int row, int col) const {
    if (row == 0) return true;
    bool any = false;
    forNeighbors(row, col, [&](int r, int c) { any = any || cell(r, c).occupied(); });
    return any;
}

std::optional<std::uint64_t> Board::contactAt(float x, float y) const {
    const float r = config_.radius;
    if (y - r <= cellCenter(0, 0).y - r) return std::uint64_t{0};  // the ceiling
    const float reach = kContactFactor * r;
    for (int row = 0; row < config_.rows; ++row) {
        for (int col = 0; col < columnsIn(row); ++col) {
            const Cell& c = cell(row, col);
            if (!c.occupied()) continue;
            const Point p = cellCenter(row, col);
            const float dx = p.x - x, dy = p.y - y;
            if (dx * dx + dy * dy < reach * reach) return c.id;
        }
    }
    return std::nullopt;
}

int Board::snapIndex(float x, float y) const {
    // Nearest empty cell that would stay attached; fall back to the nearest
    // empty cell if the shot somehow reached a spot with no attached cell.
    int best = -1, fallback = -1;
    float bestD = 0, fallbackD = 0;
    for (int row = 0; row < config_.rows; ++row) {
        for (int col = 0; col < columnsIn(row); ++col) {
            if (cell(row, col).occupied()) continue;
            const Point p = cellCenter(row, col);
            const float d = (p.x - x) * (p.x - x) + (p.y - y) * (p.y - y);
            if (fallback < 0 || d < fallbackD) { fallback = index(row, col); fallbackD = d; }
            if (attached(row, col) && (best < 0 || d < bestD)) { best = index(row, col); bestD = d; }
        }
    }
    return best >= 0 ? best : fallback;
}

int Board::tracePath(Point* out, int max) const {
    if (max < 2) return 0;
    const float r = config_.radius;
    const float rad = aim_ * kPi / 180;
    float x = gun().x, y = gun().y, vx = std::sin(rad), vy = -std::cos(rad);
    int n = 0;
    out[n++] = {x, y};
    const float stepLength = r / 3;
    for (int i = 0; i < 4000 && n < max; ++i) {
        x += vx * stepLength;
        y += vy * stepLength;
        if (x < config_.left + r || x > config_.left + width() - r) {
            x = std::clamp(x, config_.left + r, config_.left + width() - r);
            vx = -vx;
            out[n++] = {x, y};
            continue;
        }
        if (contactAt(x, y)) break;
    }
    if (n < max) out[n++] = {x, y};
    return n;
}

// ---- simulation -----------------------------------------------------------------

void Board::step(float dt) {
    events_.dispatchDue();  // input raised since the last frame
    animate(dt);
    if (status_ != Status::Playing) return;

    aim_ = std::clamp(aim_ + aimInput_ * config_.aimSpeedDeg * dt, -config_.maxAimDeg, config_.maxAimDeg);
    moveShot(dt);

    sinceLowered_ += dt;
    if (config_.lowerEverySeconds > 0 && sinceLowered_ >= config_.lowerEverySeconds) {
        sinceLowered_ -= config_.lowerEverySeconds;
        events_.raise(CeilingLowered{drops_ + 1}, Priority::High);
    }
    events_.dispatchDue();
    checkEnd();
}

void Board::moveShot(float dt) {
    if (!shot_) return;
    Shot& s = *shot_;
    const float r = config_.radius;
    const float distance = std::hypot(s.vx, s.vy) * dt;
    const int steps = std::max(1, static_cast<int>(std::ceil(distance / (r / 3))));
    const float sub = dt / static_cast<float>(steps);
    const float minX = config_.left + r, maxX = config_.left + width() - r;
    for (int i = 0; i < steps; ++i) {
        s.x += s.vx * sub;
        s.y += s.vy * sub;
        if (s.x < minX) { s.x = 2 * minX - s.x; s.vx = -s.vx; }
        if (s.x > maxX) { s.x = 2 * maxX - s.x; s.vx = -s.vx; }
        if (const auto hit = contactAt(s.x, s.y)) {
            events_.raise(CollisionEvent{s.id, *hit}, Priority::High);
            return;
        }
    }
}

void Board::animate(float dt) {
    for (std::size_t i = 0; i < fallingList_.size();) {
        FallingBubble& f = *fallingList_[i];
        f.age += dt;
        bool done;
        if (f.popping) {
            done = f.age >= kPopSeconds;
        } else {
            f.vy += kGravity * dt;
            f.x += f.vx * dt;
            f.y += f.vy * dt;
            done = f.y > gun().y + 4 * config_.radius;
        }
        if (done) {
            fallingPool_.destroy(fallingList_[i]);
            fallingList_[i] = fallingList_.back();
            fallingList_.pop_back();
        } else {
            ++i;
        }
    }
    for (std::size_t i = 0; i < sparkList_.size();) {
        Spark& s = *sparkList_[i];
        s.life -= dt;
        s.x += s.vx * dt;
        s.y += s.vy * dt;
        s.vy += kGravity * 0.5f * dt;
        if (s.life <= 0) {
            sparkPool_.destroy(sparkList_[i]);
            sparkList_[i] = sparkList_.back();
            sparkList_.pop_back();
        } else {
            ++i;
        }
    }
}

void Board::checkEnd() {
    if (status_ != Status::Playing) return;
    const float deadline = deadlineY() + 0.5f;
    for (int row = 0; row < config_.rows; ++row) {
        for (int col = 0; col < columnsIn(row); ++col) {
            if (cell(row, col).occupied() && cellCenter(row, col).y + config_.radius > deadline) {
                status_ = Status::Lost;
                shot_.reset();
                return;
            }
        }
    }
    if (bubbleCount() == 0 && !shot_) status_ = Status::Won;
}

Board::Loaded Board::roll() {
    ++loads_;
    if (config_.rainbowEvery > 0 && loads_ % config_.rainbowEvery == 0) return {Kind::Rainbow, Color::None};
    // Prefer colors still on the board, so the player is never handed a
    // bubble that can no longer match anything.
    std::vector<Color> present;
    for (const auto& c : grid_) {
        if (c.occupied() && c.kind == Kind::Normal &&
            std::find(present.begin(), present.end(), c.color) == present.end()) {
            present.push_back(c.color);
        }
    }
    const auto& from = present.empty() ? palette_ : present;
    std::uniform_int_distribution<std::size_t> pick(0, from.size() - 1);
    return {Kind::Normal, from[pick(rng_)]};
}

void Board::loadCurrent(Kind kind, Color color) { current_ = {kind, color}; }

void Board::launch(Kind kind, Color color) {
    const float rad = aim_ * kPi / 180;
    const Point g = gun();
    shot_ = Shot{nextId_++, kind, color, g.x, g.y,
                 config_.shotSpeed * std::sin(rad), -config_.shotSpeed * std::cos(rad)};
}

// ---- event handlers -------------------------------------------------------------

void Board::onInput(const InputEvent& e) {
    if (e.action == "aim") {
        aimInput_ = std::clamp(e.value, -1.0f, 1.0f);
        return;
    }
    if (status_ != Status::Playing || shot_) return;  // one shot at a time
    if (e.action == "fire") {
        launch(current_.kind, current_.color);
        events_.raise(SpawnEvent{shot_->id, "next", 0, 0});
    } else if (e.action == "swap") {
        std::swap(current_, next_);
    } else if (e.action == "bomb" && bombReady()) {
        // The chord: fires a bomb now, without using up the loaded bubble.
        bombCharge_ = 0;
        launch(Kind::Bomb, Color::None);
    }
}

void Board::onSpawn(const SpawnEvent& e) {
    if (e.kind != "next") return;
    current_ = next_;
    next_ = roll();
}

void Board::onCollision(const CollisionEvent& e) {
    if (!shot_ || e.a != shot_->id) return;
    const Shot s = *shot_;
    shot_.reset();

    const int landed = snapIndex(s.x, s.y);
    if (landed < 0) {  // no empty cell left anywhere: the board is full
        status_ = Status::Lost;
        return;
    }
    const int row = landed / config_.columns, col = landed % config_.columns;

    Cell placed{s.kind, s.color, nextId_++};
    if (s.kind == Kind::Rainbow) {
        // Becomes the color of what it touched; on the ceiling or a stone,
        // the first colored neighbor decides.
        Color adopt = Color::None;
        for (const auto& c : grid_) {
            if (c.id == e.b && c.kind == Kind::Normal) adopt = c.color;
        }
        if (adopt == Color::None) {
            forNeighbors(row, col, [&](int r, int c) {
                const Cell& n = cell(r, c);
                if (adopt == Color::None && n.occupied() && n.kind == Kind::Normal) adopt = n.color;
            });
        }
        placed = Cell{Kind::Normal, adopt == Color::None ? palette_.front() : adopt, placed.id};
    }
    at(row, col) = placed;

    // Scratch arrays live only for this handler; the scope rolls the stack back.
    ScratchScope scope(scratch_);
    const auto cells = static_cast<std::size_t>(config_.rows * config_.columns);
    auto* removed = scratchArray<std::uint8_t>(scratch_, cells);
    auto* queue = scratchArray<int>(scratch_, cells);
    std::string cause;

    if (placed.kind == Kind::Bomb) {
        cause = "bomb";
        const Point center = cellCenter(row, col);
        const float reach = kBlastFactor * config_.radius;
        for (int r = 0; r < config_.rows; ++r) {
            for (int c = 0; c < columnsIn(r); ++c) {
                if (!cell(r, c).occupied()) continue;
                const Point p = cellCenter(r, c);
                if (std::hypot(p.x - center.x, p.y - center.y) <= reach) {
                    removed[index(r, c)] = 1;
                }
            }
        }
    } else if (placed.kind == Kind::Normal) {
        // Breadth-first flood fill over same-colored neighbors.
        std::size_t head = 0, tail = 0;
        queue[tail++] = landed;
        removed[landed] = 1;
        while (head < tail) {
            const int i = queue[head++];
            forNeighbors(i / config_.columns, i % config_.columns, [&](int r, int c) {
                const Cell& n = cell(r, c);
                if (!removed[index(r, c)] && n.occupied() && n.kind == Kind::Normal && n.color == placed.color) {
                    removed[index(r, c)] = 1;
                    queue[tail++] = index(r, c);
                }
            });
        }
        if (tail >= 3) {
            cause = "match";
            bombCharge_ = std::min(config_.bombCost, bombCharge_ + 1);
        } else {
            for (std::size_t k = 0; k < tail; ++k) removed[queue[k]] = 0;
        }
    }

    // Anything not connected to the top row through remaining bubbles falls.
    auto* anchored = scratchArray<std::uint8_t>(scratch_, cells);
    std::size_t head = 0, tail = 0;
    for (int c = 0; c < columnsIn(0); ++c) {
        if (cell(0, c).occupied() && !removed[index(0, c)]) {
            anchored[index(0, c)] = 1;
            queue[tail++] = index(0, c);
        }
    }
    while (head < tail) {
        const int i = queue[head++];
        forNeighbors(i / config_.columns, i % config_.columns, [&](int r, int c) {
            const int j = index(r, c);
            if (!anchored[j] && !removed[j] && cell(r, c).occupied()) {
                anchored[j] = 1;
                queue[tail++] = j;
            }
        });
    }

    for (int r = 0; r < config_.rows; ++r) {
        for (int c = 0; c < columnsIn(r); ++c) {
            const Cell& n = cell(r, c);
            if (!n.occupied()) continue;
            if (removed[index(r, c)]) {
                events_.raise(DeathEvent{n.id, s.id, cause}, Priority::High);
            } else if (!anchored[index(r, c)]) {
                events_.raise(DeathEvent{n.id, s.id, "drop"}, Priority::High);
            }
        }
    }
}

void Board::onDeath(const DeathEvent& e) {
    for (int row = 0; row < config_.rows; ++row) {
        for (int col = 0; col < columnsIn(row); ++col) {
            Cell& c = at(row, col);
            if (c.id != e.entity) continue;
            const Point p = cellCenter(row, col);
            const bool drop = e.cause == "drop";
            score_ += drop ? 20 : 10;
            std::uniform_real_distribution<float> spread(-120.0f, 120.0f);
            // A full pool only costs the animation, never the game rule.
            if (auto* f = fallingPool_.create(FallingBubble{p.x, p.y, drop ? spread(rng_) : 0.0f, drop ? -150.0f : 0.0f,
                                                            c.color, c.kind, !drop, 0.0f})) {
                fallingList_.push_back(f);
            }
            if (!drop) {
                for (int k = 0; k < kSparksPerPop; ++k) {
                    const float angle = 2 * kPi * static_cast<float>(k) / kSparksPerPop;
                    auto* spark = sparkPool_.create(Spark{p.x, p.y, 260 * std::cos(angle), 260 * std::sin(angle),
                                                          kSparkSeconds, c.color});
                    if (!spark) break;
                    sparkList_.push_back(spark);
                }
            }
            c = Cell{};
            return;
        }
    }
}

MemoryReport Board::memory() const {
    return {fallingPool_.stats(), sparkPool_.stats(), scratch_.stats()};
}

} // namespace bubble
