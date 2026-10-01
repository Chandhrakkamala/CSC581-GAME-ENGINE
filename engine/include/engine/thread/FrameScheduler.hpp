#pragma once
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace engine::thread {

// Fork-join parallelism for the game loop (Project 2, Section 3), with tasks
// divided by subsystem (for example: world objects on one thread, keyboard
// input and character changes on another).
//
// Each frame, runFrame(dt):
//   fork - wakes every worker to run its task for this frame,
//   runs task 0 on the calling (main) thread instead of letting it sit idle,
//   join - waits until every task has finished, then returns.
// Rendering after runFrame() therefore never sees data mid-update.
//
// Built on the ThreadExample pattern (mutex + condition variable), with one
// fix: threads wait on a frame counter using the predicate form of wait(), so
// a notification sent before a thread starts waiting is never missed, and
// spurious wakeups are ignored.
//
// Tasks must not call SDL: SDL events, input polling, and rendering stay on
// the main thread. Pass tasks the data they need (e.g. an input snapshot).
class FrameScheduler {
public:
    using Task = std::function<void(float dt)>;

    FrameScheduler() = default;
    ~FrameScheduler();
    FrameScheduler(const FrameScheduler&) = delete;
    FrameScheduler& operator=(const FrameScheduler&) = delete;

    // Add tasks before start(). The first task runs on the main thread;
    // each additional task gets its own worker thread.
    void addTask(Task task);
    void start();
    void stop();

    // Runs one frame of every task in parallel and waits for all of them.
    // Rethrows the first exception thrown by any task.
    void runFrame(float dt);

    std::size_t workerCount() const noexcept { return workers_.size(); }

private:
    void workerLoop(std::size_t taskIndex, uint64_t lastFrameSeen);

    std::vector<Task> tasks_;
    std::vector<std::thread> workers_;

    std::mutex m_;
    std::condition_variable frameStart_;
    std::condition_variable frameDone_;
    uint64_t frameNumber_ = 0;   // incremented to start a frame (the "fork")
    std::size_t remaining_ = 0;  // workers still running this frame
    float dt_ = 0.0f;
    bool stopping_ = false;
    bool started_ = false;
    std::exception_ptr error_;
};

} // namespace engine::thread
