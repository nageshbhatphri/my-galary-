#include "fg/thread_pool.hpp"
#include "fg/logger.hpp"

#include <algorithm>

namespace fg {

ThreadPool::ThreadPool(size_t workerCount) {
    if (workerCount == 0) {
        const unsigned hw = std::thread::hardware_concurrency();
        workerCount = std::clamp<size_t>(hw > 2 ? hw / 2 : 2, 2, 6);
    }
    workers_.reserve(workerCount);
    for (size_t i = 0; i < workerCount; ++i) {
        workers_.emplace_back(&ThreadPool::workerLoop, this);
    }
}

ThreadPool::~ThreadPool() {
    shutdown();
}

void ThreadPool::enqueue(TaskPriority priority, std::function<void()> task) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_) {
            return;
        }
        queue_.push(PrioritizedTask{priority, nextSequence_++, std::move(task)});
    }
    cv_.notify_one();
}

void ThreadPool::waitIdle() {
    std::unique_lock<std::mutex> lock(mutex_);
    idleCv_.wait(lock, [this]() {
        return queue_.empty() && activeTasks_ == 0;
    });
}

void ThreadPool::shutdown() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_) {
            return;
        }
        stopping_ = true;
    }
    cv_.notify_all();
    for (auto& t : workers_) {
        if (t.joinable()) {
            t.join();
        }
    }
    workers_.clear();
}

size_t ThreadPool::pendingCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return queue_.size();
}

void ThreadPool::workerLoop() {
    while (true) {
        PrioritizedTask task{TaskPriority::Low, 0, nullptr};
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this]() {
                return stopping_ || !queue_.empty();
            });
            if (stopping_ && queue_.empty()) {
                return;
            }
            task = std::move(const_cast<PrioritizedTask&>(queue_.top()));
            queue_.pop();
            ++activeTasks_;
        }

        try {
            if (task.fn) {
                task.fn();
            }
        } catch (const std::exception& ex) {
            FG_LOG_ERROR("thread_pool", std::string("Unhandled task exception: ") + ex.what());
        } catch (...) {
            FG_LOG_ERROR("thread_pool", "Unhandled unknown task exception");
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            --activeTasks_;
            if (queue_.empty() && activeTasks_ == 0) {
                idleCv_.notify_all();
            }
        }
    }
}

} // namespace fg
