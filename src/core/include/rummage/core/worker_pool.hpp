#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "rummage/core/event_loop.hpp"

namespace rummage::core {

// Order in which queued work is picked: what is on screen first.
enum class Priority : std::uint8_t { visible, nearby, prefetch };

// Shared cancellation flag. Cheap to copy; cancel() from any thread. Work should poll
// cancelled() between expensive steps; a cancelled job's result is never delivered.
class CancelToken {
public:
    CancelToken() : flag_{std::make_shared<std::atomic<bool>>(false)} {}

    void cancel() const noexcept { flag_->store(true, std::memory_order_relaxed); }

    [[nodiscard]] bool cancelled() const noexcept { return flag_->load(std::memory_order_relaxed); }

private:
    std::shared_ptr<std::atomic<bool>> flag_;
};

// Fixed pool of worker threads for blocking work (directory reads, decoding, thumbnails).
// Sequential jobs prefer the most recently idle worker, reusing its allocator arena and
// caches instead of retaining the same temporary allocation footprint on every thread.
//
// submit() queues work with a priority; a worker runs it, and its result is handed to done() on
// the EventLoop thread. done() is not called if the job was cancelled, or if the pool was
// destroyed, before delivery. Queued jobs are dropped on destruction; running ones finish (they
// should check their token) and the destructor joins them.
//
// The value returned by work is moved to done(); it must be copyable (it travels inside a
// std::function), so wrap move-only results in a shared_ptr.
//
// Must not outlive the EventLoop. submit() and the destructor run on the loop thread.
class WorkerPool {
public:
    // threads == 0: half the hardware threads, at least 2.
    explicit WorkerPool(EventLoop& loop, unsigned threads = 0);
    ~WorkerPool();

    WorkerPool(const WorkerPool&) = delete;
    WorkerPool& operator=(const WorkerPool&) = delete;
    WorkerPool(WorkerPool&&) = delete;
    WorkerPool& operator=(WorkerPool&&) = delete;

    template <class Work, class Done>
    CancelToken submit(Priority priority, Work work, Done done) {
        CancelToken token;
        enqueue(priority, token,
                [this, token, alive = alive_, work = std::move(work),
                 done = std::move(done)]() mutable {
                    if (token.cancelled()) {
                        return;
                    }
                    deliver(token, alive, std::move(done), work(token));
                });
        return token;
    }

    // Like submit(), for work that produces results in pieces: work(token, emit) may call
    // emit(value) any number of times, and each value reaches partial(value) on the loop thread,
    // in emission order and before done(). Same rules as done(): nothing is delivered after
    // cancellation or once the pool is gone.
    template <class Work, class Partial, class Done>
    CancelToken submit_streaming(Priority priority, Work work, Partial partial, Done done) {
        CancelToken token;
        enqueue(priority, token,
                [this, token, alive = alive_, work = std::move(work),
                 partial = std::make_shared<Partial>(std::move(partial)),
                 done = std::move(done)]() mutable {
                    if (token.cancelled()) {
                        return;
                    }
                    auto emit = [this, &token, &alive, &partial](auto value) {
                        this->deliver(
                            token, alive, [partial](auto v) { (*partial)(std::move(v)); },
                            std::move(value));
                    };
                    deliver(token, alive, std::move(done), work(token, emit));
                });
        return token;
    }

    // Lazy application-lifetime lanes: catalog queries reuse one allocator arena, while
    // previews retain capacity even when general workers are blocked on filesystem I/O.
    // Call on the EventLoop thread. Destroying a view never joins these workers.
    WorkerPool& catalog_lane();
    WorkerPool& preview_lane();
    // Local cache probes must remain responsive while previews wait on remote originals.
    WorkerPool& thumbnail_cache_lane();

    [[nodiscard]] std::size_t thread_count() const noexcept { return threads_.size(); }

    // Synchronous bounded work sharing, for callers already doing background work.
    // The caller participates; it never waits for a queued helper to start. Thus two
    // scans can share even a saturated pool without deadlocking. At most concurrency
    // participants run work at once (including the caller), capped by thread_count().
    // Cancellation stops new items; started work must cooperate with the token.
    // All started calls finish before return, including on exceptions. Never call on
    // the UI thread. Unlike submit(), this method may be called from a worker.
    void parallel_for(Priority priority, std::size_t count, std::size_t concurrency,
                      const CancelToken& token, std::function<void(std::size_t)> work);

    // Run caller on the current background thread while up to concurrency-1
    // helpers share this pool. Helpers must poll their token, including while
    // waiting for work; it is cancelled when caller returns or any participant
    // throws. Caller must make progress even if no helper starts (saturated pool).
    // Joins all started helpers before returning/rethrowing; queued helpers never
    // access caller data afterwards. Never call on the UI thread.
    void with_helpers(Priority priority, std::size_t concurrency,
                      std::function<void(const CancelToken&)> helper,
                      std::function<void(const CancelToken&)> caller);

private:
    WorkerPool(EventLoop& loop, unsigned threads, bool reclaim_on_idle);

    struct Job {
        CancelToken token;
        std::function<void()> run;
    };

    // Hands value to fn on the loop thread unless the job is cancelled or the pool is gone by then.
    template <class Fn, class Value>
    void deliver(const CancelToken& token, const std::shared_ptr<std::atomic<bool>>& alive, Fn fn,
                 Value value) {
        loop_.post([token, alive, fn = std::move(fn), value = std::move(value)]() mutable {
            if (alive->load() && !token.cancelled()) {
                fn(std::move(value));
            }
        });
    }

    void enqueue(Priority priority, CancelToken token, std::function<void()> run);

    struct Sleeper {
        std::condition_variable wake;
        bool notified{false};  // protected by mutex_; distinguishes a wake from a spurious one
    };

    void worker_main(Sleeper& sleeper);

    EventLoop& loop_;
    const bool reclaim_on_idle_;
    // Shared with posted deliveries so they can tell the pool (and its owner) are gone.
    std::shared_ptr<std::atomic<bool>> alive_{std::make_shared<std::atomic<bool>>(true)};

    std::mutex mutex_;
    // Pointees stay stable while threads start. idle_ is a stack: a notified worker is
    // removed before it wakes, so a burst of jobs wakes distinct workers.
    std::vector<std::unique_ptr<Sleeper>> sleepers_;
    std::vector<Sleeper*> idle_;
    std::array<std::deque<Job>, 3> queues_;  // indexed by Priority
    bool stopping_{false};
    std::vector<std::thread> threads_;
    std::unique_ptr<WorkerPool> catalog_lane_, preview_lane_, thumbnail_cache_lane_;
};

}  // namespace rummage::core
