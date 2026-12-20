#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace irrcry::jobs {

/** A completion counter shared by a batch of jobs. Jobs may add child jobs before completing. */
class JobGroup final {
public:
    JobGroup() = default;
    JobGroup(const JobGroup&) = delete;
    JobGroup& operator=(const JobGroup&) = delete;
    [[nodiscard]] std::size_t pending() const noexcept { return pending_.load(std::memory_order_acquire); }
    void rethrowIfFailed() const;
private:
    friend class JobSystem;
    alignas(64) std::atomic<std::size_t> pending_{0};
    mutable std::mutex mutex_;
    std::condition_variable done_;
    std::exception_ptr exception_;
};

/**
 * Small CPU work-stealing scheduler.
 * External submissions enter a bounded-by-backpressure injection queue; worker submissions
 * enter the current worker's deque and are consumed LIFO locally / FIFO by thieves.
 */
class JobSystem final {
public:
    explicit JobSystem(std::size_t workerCount = 0);
    ~JobSystem();
    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;

    [[nodiscard]] std::size_t workerCount() const noexcept { return workers_.size(); }
    void submit(JobGroup& group, std::function<void()> job);
    void wait(JobGroup& group);
    void parallelFor(std::size_t count, std::size_t grain,
                     const std::function<void(std::size_t, std::size_t)>& function);
    void shutdown() noexcept;

private:
    struct Task { JobGroup* group{}; std::function<void()> function; };
    struct WorkerQueueStorage { std::mutex mutex; std::deque<Task> tasks; };
    struct alignas(64) WorkerQueue final : WorkerQueueStorage {
        // Make the complete object size a multiple of its cache-line alignment.
        // This retains one cache-line-aligned allocation per worker without C4324.
        std::byte cacheLinePadding[64 - (sizeof(WorkerQueueStorage) % 64)];
    };
    std::vector<std::unique_ptr<WorkerQueue>> queues_;
    std::vector<std::thread> workers_;
    std::deque<Task> injection_;
    std::mutex injectionMutex_;
    std::condition_variable wake_;
    std::atomic<bool> stopping_{false};
    std::atomic<std::size_t> nextQueue_{0};

    bool takeTask(std::size_t workerIndex, Task& task);
    void workerLoop(std::size_t workerIndex) noexcept;
    void execute(Task& task) noexcept;
};

} // namespace irrcry::jobs
