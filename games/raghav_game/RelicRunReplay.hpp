#pragma once
#include "RelicRunWorld.hpp"
#include "engine/event/CoreEvents.hpp"
#include <memory>
#include <string>

namespace raghav_game {
// Playback restores recorded state into a separate world on a real-time clock.
class RelicRunReplay {
public:
    enum class Mode { Empty, Recording, Ready, Playing, Paused };
    explicit RelicRunReplay(engine::time::Timeline& realMicroseconds);

    engine::event::EventManager& controls() { return events_; }

    void update(const RelicRunWorld& live);
    void captureFrame(const RelicRunWorld& live);

    bool playing() const { return mode_ == Mode::Playing || mode_ == Mode::Paused; }

    bool recording() const { return mode_ == Mode::Recording; }

    bool paused() const { return mode_ == Mode::Paused; }

    Mode mode() const { return mode_; }

    const RelicRunWorld& playback() const { return playback_; }

    std::size_t frameCount() const { return frames_.size(); }

    const std::string& status() const { return status_; }

private:
    struct Frame {
        std::int64_t time;
        std::shared_ptr<const RunSnapshot> state;
    };

    struct RestoreFrame {
        std::shared_ptr<const RunSnapshot> state;
    };

    void startRecording();
    void stopRecording();
    void startPlayback();
    void stopPlayback();
    engine::time::Timeline& time_;
    engine::event::EventManager events_;
    RelicRunWorld playback_;
    std::vector<Frame> frames_;
    Mode mode_ = Mode::Empty;
    std::int64_t started_ = 0, lastTick_ = 0;
    double elapsed_ = 0, speed_ = 1;
    std::size_t next_ = 0, bytes_ = 0;
    const RelicRunWorld* live_ = nullptr; // borrowed only during update()
    std::string status_ = "F5 RECORD  F6 END  F7 PLAY  F8 PAUSE  F9 STOP";
};
} // namespace raghav_game
