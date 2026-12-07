#include "rummage/core/worker_pool.hpp"

#include <algorithm>
#include <exception>

#include "rummage/core/log.hpp"
#include "rummage/core/memory.hpp"

namespace rummage::core {

WorkerPool::WorkerPool(EventLoop& loop, unsigned threads) : WorkerPool(loop, threads, false) {}

WorkerPool::WorkerPool(EventLoop& loop, unsigned threads, bool reclaim_on_idle)
    : loop_{loop}, reclaim_on_idle_{reclaim_on_idle} {
    if (threads == 0) {
        threads = std::max(2U, std::thread::hardware_concurrency() / 2);
    }
    threads_.reserve(threads);
    sleepers_.reserve(threads);
    idle_.reserve(threads);
    for (unsigned i = 0; i < threads; ++i) {
        auto& sleeper = *sleepers_.emplace_back(std::make_unique<Sleeper>());
        threads_.emplace_back([this, &sleeper] { worker_main(sleeper); });
    }
    log::debug("worker pool: {} threads", threads);
}

WorkerPool::~WorkerPool() {
    alive_->store(false);
    {
        const std::scoped_lock lock{mutex_};
        stopping_ = true;
        for (auto& queue : queues_) {
            for (const Job& job : queue) {
                job.token.cancel();
            }
            queue.clear();
        }
    }
    for (const auto& sleeper : sleepers_) {
        sleeper->wake.notify_one();
    }
    for (std::thread& thread : threads_) {
        thread.join();
    }
}

WorkerPool& WorkerPool::catalog_lane() {
    if (!catalog_lane_)
        catalog_lane_ = std::unique_ptr<WorkerPool>(new WorkerPool(loop_, 1, true));
    return *catalog_lane_;
}

WorkerPool& WorkerPool::preview_lane() {
    if (!preview_lane_)
        preview_lane_ = std::make_unique<WorkerPool>(loop_, 2);
    return *preview_lane_;
}

WorkerPool& WorkerPool::thumbnail_cache_lane() {
    if (!thumbnail_cache_lane_)
        thumbnail_cache_lane_ = std::make_unique<WorkerPool>(loop_, 1);
    return *thumbnail_cache_lane_;
}

void WorkerPool::parallel_for(Priority priority, std::size_t count, std::size_t concurrency,
                              const CancelToken& token, std::function<void(std::size_t)> work) {
    concurrency = std::min({std::max(std::size_t{1}, concurrency), count, thread_count()});
    if (concurrency <= 1) {
        for (std::size_t i = 0; i < count && !token.cancelled(); ++i)
            work(i);
        return;
    }
    std::atomic<std::size_t> next{0};
    const auto run = [&](const CancelToken& group) {
        while (!group.cancelled() && !token.cancelled()) {
            const auto i = next.fetch_add(1);
            if (i >= count)
                break;
            work(i);
        }
    };
    with_helpers(priority, concurrency, run, run);
}

void WorkerPool::with_helpers(Priority priority, std::size_t concurrency,
                              std::function<void(const CancelToken&)> helper,
                              std::function<void(const CancelToken&)> caller) {
    struct Group {
        CancelToken stop;
        std::mutex mutex;
        std::condition_variable idle;
        std::size_t active{0};
        bool finished{false};
        std::exception_ptr error;
        std::function<void(const CancelToken&)> helper;
    };

    auto group = std::make_shared<Group>();
    group->helper = std::move(helper);
    const auto fail = [group] {
        group->stop.cancel();
        const std::scoped_lock lock{group->mutex};
        if (!group->error)
            group->error = std::current_exception();
    };
    try {
        concurrency = std::clamp(concurrency, std::size_t{1}, thread_count());
        for (std::size_t i = 1; i < concurrency; ++i)
            enqueue(priority, group->stop, [group, fail] {
                {
                    const std::scoped_lock lock{group->mutex};
                    if (group->finished)
                        return;
                    ++group->active;
                }
                try {
                    group->helper(group->stop);
                } catch (...) {
                    fail();
                }
                const std::scoped_lock lock{group->mutex};
                --group->active;
                group->idle.notify_all();
            });
        caller(group->stop);
    } catch (...) {
        fail();
    }
    {
        std::unique_lock lock{group->mutex};
        group->finished = true;  // Close the gate before waiting; late helpers do nothing.
        group->stop.cancel();
        group->idle.wait(lock, [&] { return group->active == 0; });
        group->helper = {};
    }
    if (group->error)
        std::rethrow_exception(group->error);
}

void WorkerPool::enqueue(Priority priority, CancelToken token, std::function<void()> run) {
    Sleeper* next = nullptr;
    {
        const std::scoped_lock lock{mutex_};
        // Replaced searches and offscreen thumbnails must not retain closures behind
        // a slow filesystem operation. Running work remains cooperatively cancelled.
        for (auto& queue : queues_)
            std::erase_if(queue, [](const Job& job) { return job.token.cancelled(); });
        queues_.at(static_cast<std::size_t>(priority))
            .push_back({.token = std::move(token), .run = std::move(run)});
        if (!idle_.empty()) {
            next = idle_.back();
            idle_.pop_back();
            next->notified = true;
        }
    }
    if (next != nullptr) {
        next->wake.notify_one();
    }
}

void WorkerPool::worker_main(Sleeper& sleeper) {
    bool reclaim_pending = false;
    while (true) {
        Job job;
        {
            std::unique_lock lock{mutex_};
            while (!stopping_ &&
                   std::ranges::all_of(queues_, [](const auto& queue) { return queue.empty(); })) {
                idle_.push_back(&sleeper);
                const auto ready = [this, &sleeper] { return stopping_ || sleeper.notified; };
                if (reclaim_on_idle_ && reclaim_pending) {
                    // One shared catalog lane owns large JSON bursts. Reuse its arena during
                    // activity, then trim once after three uninterrupted idle seconds. This
                    // includes cancelled queries and survives their originating view closing.
                    if (!sleeper.wake.wait_for(lock, std::chrono::seconds{3}, ready)) {
                        std::erase(idle_, &sleeper);
                        reclaim_pending = false;
                        lock.unlock();
                        (void)give_back_free_memory_if_needed();
                        lock.lock();
                        continue;
                    }
                } else {
                    sleeper.wake.wait(lock, ready);
                }
                sleeper.notified = false;
            }
            if (stopping_) {
                return;
            }
            for (auto& queue : queues_) {  // highest priority first
                if (!queue.empty()) {
                    job = std::move(queue.front());
                    queue.pop_front();
                    break;
                }
            }
        }
        job.run();
        reclaim_pending = true;
    }
}

}  // namespace rummage::core
