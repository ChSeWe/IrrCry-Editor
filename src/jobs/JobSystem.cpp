#include "jobs/JobSystem.h"

#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace irrcry::jobs {
namespace { thread_local JobSystem* tlsSystem = nullptr; thread_local std::size_t tlsWorker = static_cast<std::size_t>(-1); }

void JobGroup::rethrowIfFailed() const {
    std::lock_guard lock(mutex_);
    if (exception_) std::rethrow_exception(exception_);
}

JobSystem::JobSystem(std::size_t workerCount) {
    if (workerCount == 0) {
        const auto hw = std::thread::hardware_concurrency();
        workerCount = hw > 1 ? static_cast<std::size_t>(hw - 1) : 1;
    }
    workerCount = std::clamp<std::size_t>(workerCount, 1, 64);
    queues_.reserve(workerCount);
    for (std::size_t i = 0; i < workerCount; ++i) queues_.push_back(std::make_unique<WorkerQueue>());
    workers_.reserve(workerCount);
    for (std::size_t i = 0; i < workerCount; ++i) workers_.emplace_back([this, i] { workerLoop(i); });
}

JobSystem::~JobSystem() { shutdown(); }

void JobSystem::submit(JobGroup& group, std::function<void()> job) {
    if (!job) throw std::invalid_argument("JobSystem::submit received an empty job");
    if (stopping_.load(std::memory_order_acquire)) throw std::runtime_error("JobSystem is stopping");
    group.pending_.fetch_add(1, std::memory_order_acq_rel);
    Task task{&group, std::move(job)};
    if (tlsSystem == this && tlsWorker < queues_.size()) {
        auto& queue = *queues_[tlsWorker];
        std::lock_guard lock(queue.mutex);
        queue.tasks.emplace_back(std::move(task));
    } else {
        std::lock_guard lock(injectionMutex_);
        injection_.emplace_back(std::move(task));
    }
    wake_.notify_one();
}

bool JobSystem::takeTask(std::size_t workerIndex, Task& task) {
    if (workerIndex < queues_.size()) {
        auto& own = *queues_[workerIndex];
        { std::lock_guard lock(own.mutex); if (!own.tasks.empty()) { task = std::move(own.tasks.back()); own.tasks.pop_back(); return true; } }
    }
    { std::lock_guard lock(injectionMutex_); if (!injection_.empty()) { task = std::move(injection_.front()); injection_.pop_front(); return true; } }
    const auto count = queues_.size();
    for (std::size_t offset = 1; offset < count; ++offset) {
        const auto victimIndex = (workerIndex + offset) % count;
        auto& victim = *queues_[victimIndex];
        std::lock_guard lock(victim.mutex);
        if (!victim.tasks.empty()) { task = std::move(victim.tasks.front()); victim.tasks.pop_front(); return true; }
    }
    return false;
}

void JobSystem::execute(Task& task) noexcept {
    try { task.function(); }
    catch (...) {
        std::lock_guard lock(task.group->mutex_);
        if (!task.group->exception_) task.group->exception_ = std::current_exception();
    }
    if (task.group->pending_.fetch_sub(1, std::memory_order_acq_rel) == 1) task.group->done_.notify_all();
}

void JobSystem::workerLoop(std::size_t workerIndex) noexcept {
    tlsSystem = this; tlsWorker = workerIndex;
    while (true) {
        Task task;
        if (takeTask(workerIndex, task)) { execute(task); continue; }
        if (stopping_.load(std::memory_order_acquire)) break;
        std::unique_lock lock(injectionMutex_);
        wake_.wait_for(lock, std::chrono::milliseconds(2), [this] {
            if (stopping_.load(std::memory_order_acquire) || !injection_.empty()) return true;
            for (const auto& queue : queues_) { std::lock_guard qlock(queue->mutex); if (!queue->tasks.empty()) return true; }
            return false;
        });
    }
    tlsSystem = nullptr; tlsWorker = static_cast<std::size_t>(-1);
}

void JobSystem::wait(JobGroup& group) {
    while (group.pending_.load(std::memory_order_acquire) != 0) {
        Task task;
        if (takeTask(static_cast<std::size_t>(-1), task)) { execute(task); continue; }
        std::unique_lock lock(group.mutex_);
        group.done_.wait_for(lock, std::chrono::milliseconds(1), [&] { return group.pending_.load(std::memory_order_acquire) == 0; });
    }
    group.rethrowIfFailed();
}

void JobSystem::parallelFor(std::size_t count, std::size_t grain,
                            const std::function<void(std::size_t, std::size_t)>& function) {
    if (count == 0) return;
    grain = std::max<std::size_t>(grain, 1);
    JobGroup group;
    for (std::size_t begin = 0; begin < count; begin += grain) {
        const auto end = std::min(count, begin + grain);
        submit(group, [=, &function] { function(begin, end); });
    }
    wait(group);
}

void JobSystem::shutdown() noexcept {
    if (stopping_.exchange(true, std::memory_order_acq_rel)) return;
    wake_.notify_all();
    for (auto& worker : workers_) if (worker.joinable()) worker.join();
    workers_.clear();
    // Normally all clients wait for groups before destruction; drain any tasks defensively.
    Task task;
    while (takeTask(static_cast<std::size_t>(-1), task)) execute(task);
}

} // namespace irrcry::jobs
