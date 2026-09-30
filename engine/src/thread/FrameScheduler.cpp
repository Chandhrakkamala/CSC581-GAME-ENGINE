#include "engine/thread/FrameScheduler.hpp"

#include <stdexcept>

namespace engine::thread {

FrameScheduler::~FrameScheduler() { stop(); }

void FrameScheduler::addTask(Task task) {
    if (started_) throw std::logic_error("Add tasks before FrameScheduler::start().");
    if (!task) throw std::invalid_argument("FrameScheduler task must be callable.");
    tasks_.push_back(std::move(task));
}

void FrameScheduler::start() {
    if (started_) return;
    started_ = true;
    stopping_ = false;
    // Task 0 runs on the main thread; tasks 1..n each get a worker. Workers
    // are told the current frame number so a restarted scheduler never
    // mistakes an old frame for a new one.
    for (std::size_t i = 1; i < tasks_.size(); ++i) {
        workers_.emplace_back(&FrameScheduler::workerLoop, this, i, frameNumber_);
    }
}

void FrameScheduler::stop() {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (!started_) return;
        stopping_ = true;
    }
    frameStart_.notify_all();
    for (std::thread& worker : workers_) {
        if (worker.joinable()) worker.join();
    }
    workers_.clear();
    started_ = false;
}

void FrameScheduler::runFrame(float dt) {
    if (!started_) throw std::logic_error("Call FrameScheduler::start() before runFrame().");

    // Fork: publish the frame, then wake the workers.
    {
        std::lock_guard<std::mutex> lock(m_);
        dt_ = dt;
        remaining_ = workers_.size();
        error_ = nullptr;
        ++frameNumber_;
    }
    frameStart_.notify_all();

    // Do useful work on this thread instead of only waiting.
    std::exception_ptr mainError;
    if (!tasks_.empty()) {
        try {
            tasks_[0](dt);
        } catch (...) {
            mainError = std::current_exception();
        }
    }

    // Join: wait until every worker has finished this frame.
    std::exception_ptr workerError;
    {
        std::unique_lock<std::mutex> lock(m_);
        frameDone_.wait(lock, [this] { return remaining_ == 0; });
        workerError = error_;
    }

    if (mainError) std::rethrow_exception(mainError);
    if (workerError) std::rethrow_exception(workerError);
}

void FrameScheduler::workerLoop(std::size_t taskIndex, uint64_t lastFrameSeen) {
    for (;;) {
        float dt = 0.0f;
        {
            std::unique_lock<std::mutex> lock(m_);
            frameStart_.wait(lock, [&] { return stopping_ || frameNumber_ != lastFrameSeen; });
            if (stopping_) return;
            lastFrameSeen = frameNumber_;
            dt = dt_;
        }

        std::exception_ptr error;
        try {
            tasks_[taskIndex](dt);
        } catch (...) {
            error = std::current_exception();
        }

        {
            std::lock_guard<std::mutex> lock(m_);
            if (error && !error_) error_ = error;
            if (--remaining_ == 0) frameDone_.notify_one();
        }
    }
}

} // namespace engine::thread
