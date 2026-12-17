#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

namespace fg {

enum class TaskPriority : int {
    Low = 0,
    Normal = 1,
    High = 2
};

class ThreadPool {
public:
    explicit ThreadPool(size_t workerCount = 0);
    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    void enqueue(TaskPriority priority, std::function<void()> task);
    void waitIdle();
    void shutdown();

    size_t workerCount() const { return workers_.size(); }
    size_t pendingCount() const;

private:
    struct PrioritizedTask {
        TaskPriority priority;
        uint64_t sequence;
        std::function<void()> fn;

        bool operator<(const PrioritizedTask& other) const {
            if (priority != other.priority) {
                return static_cast<int>(priority) < static_cast<int>(other.priority);
            }
            return sequence > other.sequence; // FIFO within same priority
        }
    };

    void workerLoop();

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::condition_variable idleCv_;
    std::priority_queue<PrioritizedTask> queue_;
    std::vector<std::thread> workers_;
    uint64_t nextSequence_ = 0;
    size_t activeTasks_ = 0;
    bool stopping_ = false;
};

} // namespace fg
