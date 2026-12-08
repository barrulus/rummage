#include "rummage/core/worker_pool.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <future>
#include <mutex>
#include <numeric>
#include <optional>
#include <set>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "rummage/core/event_loop.hpp"

using rummage::core::CancelToken;
using rummage::core::EventLoop;
using rummage::core::Priority;
using rummage::core::WorkerPool;
using namespace std::chrono_literals;

namespace {

void add_watchdog(EventLoop& loop) {
    loop.add_timer(10s, 0ms, [&loop] {
        FAIL_CHECK("event loop watchdog fired");
        loop.quit(-1);
    });
}

// Occupies a worker until release(); started() returns once it is running.
class Blocker {
public:
    void submit(WorkerPool& pool) {
        pool.submit(
            Priority::visible,
            [this](const CancelToken& /*token*/) {
                started_.set_value();
                gate_.wait();
                return 0;
            },
            [](int /*result*/) {});
        started_future_.wait();
    }

    void release() { open_.set_value(); }

private:
    std::promise<void> started_;
    std::future<void> started_future_{started_.get_future()};
    std::promise<void> open_;
    std::shared_future<void> gate_{open_.get_future().share()};
};

}  // namespace

TEST_CASE("work runs on a worker, done runs on the loop thread with the result") {
    EventLoop loop;
    add_watchdog(loop);
    WorkerPool pool{loop, 2};
    std::thread::id worker_thread;
    std::thread::id done_thread;
    pool.submit(
        Priority::visible,
        [&](const CancelToken& /*token*/) {
            worker_thread = std::this_thread::get_id();
            return 41;
        },
        [&](int result) {
            done_thread = std::this_thread::get_id();
            CHECK(result == 41);
            loop.quit(0);
        });
    CHECK(loop.run() == 0);
    CHECK(worker_thread != std::this_thread::get_id());
    CHECK(done_thread == std::this_thread::get_id());
}

TEST_CASE("queued work runs by priority: visible, nearby, prefetch") {
    EventLoop loop;
    add_watchdog(loop);
    Blocker blocker;  // before the pool: it must outlive the job that waits on it
    WorkerPool pool{loop, 1};
    blocker.submit(pool);  // the only worker is busy: the next three stay queued

    std::mutex mutex;
    std::vector<Priority> order;
    int delivered = 0;
    for (const Priority priority : {Priority::prefetch, Priority::nearby, Priority::visible}) {
        pool.submit(
            priority,
            [&, priority](const CancelToken& /*token*/) {
                const std::scoped_lock lock{mutex};
                order.push_back(priority);
                return 0;
            },
            [&](int /*result*/) {
                if (++delivered == 3) {
                    loop.quit(0);
                }
            });
    }
    blocker.release();
    CHECK(loop.run() == 0);
    CHECK(order == std::vector{Priority::visible, Priority::nearby, Priority::prefetch});
}

TEST_CASE("a job cancelled while queued never runs and never delivers") {
    EventLoop loop;
    add_watchdog(loop);
    Blocker blocker;  // before the pool: it must outlive the job that waits on it
    WorkerPool pool{loop, 1};
    blocker.submit(pool);

    std::atomic<bool> ran{false};
    bool delivered = false;
    const CancelToken token = pool.submit(
        Priority::visible,
        [&](const CancelToken& /*token*/) {
            ran = true;
            return 0;
        },
        [&](int /*result*/) { delivered = true; });
    token.cancel();
    // Queued after the cancelled job: when this one delivers, the other had its turn.
    pool.submit(
        Priority::visible, [](const CancelToken& /*token*/) { return 0; },
        [&](int /*result*/) { loop.quit(0); });
    blocker.release();

    CHECK(loop.run() == 0);
    CHECK_FALSE(ran.load());
    CHECK_FALSE(delivered);
}

TEST_CASE("a job cancelled while running finishes but does not deliver") {
    EventLoop loop;
    add_watchdog(loop);
    WorkerPool pool{loop, 1};
    std::promise<void> running;
    std::promise<void> proceed;
    auto proceed_future = proceed.get_future().share();
    bool delivered = false;

    const CancelToken token = pool.submit(
        Priority::visible,
        [&](const CancelToken& job_token) {
            running.set_value();
            proceed_future.wait();
            CHECK(job_token.cancelled());  // the work can see it and stop early
            return 0;
        },
        [&](int /*result*/) { delivered = true; });
    running.get_future().wait();
    token.cancel();
    proceed.set_value();
    pool.submit(
        Priority::visible, [](const CancelToken& /*token*/) { return 0; },
        [&](int /*result*/) { loop.quit(0); });

    CHECK(loop.run() == 0);
    CHECK_FALSE(delivered);
}

TEST_CASE("destroying the pool drops queued work and suppresses pending deliveries") {
    EventLoop loop;
    add_watchdog(loop);
    std::atomic<int> ran{0};
    int delivered = 0;
    Blocker blocker;
    std::thread releaser;
    {
        WorkerPool pool{loop, 1};
        blocker.submit(pool);
        for (int i = 0; i < 100; ++i) {
            pool.submit(
                Priority::nearby,
                [&](const CancelToken& /*token*/) {
                    ++ran;
                    return 0;
                },
                [&](int /*result*/) { ++delivered; });
        }
        // The destructor joins the busy worker: release it from another thread meanwhile.
        releaser = std::thread{[&] {
            std::this_thread::sleep_for(20ms);
            blocker.release();
        }};
    }
    releaser.join();
    loop.post([&] { loop.quit(0); });
    CHECK(loop.run() == 0);
    CHECK(ran.load() == 0);
    CHECK(delivered == 0);
}

TEST_CASE("many jobs on many threads: every result delivered exactly once") {
    EventLoop loop;
    add_watchdog(loop);
    WorkerPool pool{loop};
    CHECK(pool.thread_count() >= 2);

    constexpr int jobs = 2000;
    std::vector<int> seen(jobs, 0);
    int delivered = 0;
    for (int i = 0; i < jobs; ++i) {
        const auto priority = static_cast<Priority>(i % 3);
        pool.submit(
            priority, [i](const CancelToken& /*token*/) { return i * 2; },
            [&, i](int result) {
                CHECK(result == i * 2);
                ++seen[static_cast<std::size_t>(i)];
                if (++delivered == jobs) {
                    loop.quit(0);
                }
            });
    }
    CHECK(loop.run() == 0);
    for (const int count : seen) {
        CHECK(count == 1);
    }
}

TEST_CASE("submit_streaming: partial results in order, then done; cancel stops them") {
    EventLoop loop;
    add_watchdog(loop);
    WorkerPool pool{loop, 2};

    std::vector<int> partials;
    bool done_seen_all = false;
    pool.submit_streaming(
        Priority::visible,
        [](const CancelToken& /*token*/, auto& emit) {
            for (int i = 0; i < 100; ++i) {
                emit(i);
            }
            return 100;
        },
        [&](int value) { partials.push_back(value); },
        [&](int total) {
            done_seen_all = std::cmp_equal(partials.size(), total);
            loop.quit(0);
        });
    loop.run();
    CHECK(done_seen_all);
    std::vector<int> expected(100);
    std::iota(expected.begin(), expected.end(), 0);
    CHECK(partials == expected);

    // Cancelled from the first partial: nothing else arrives, done included.
    int received = 0;
    bool done_called = false;
    CancelToken token;
    std::promise<void> emitted_all;
    token = pool.submit_streaming(
        Priority::visible,
        [&emitted_all](const CancelToken& /*token*/, auto& emit) {
            for (int i = 0; i < 10; ++i) {
                emit(i);
            }
            emitted_all.set_value();
            return 0;
        },
        [&](int /*value*/) {
            ++received;
            token.cancel();
        },
        [&](int /*total*/) { done_called = true; });
    emitted_all.get_future().wait();
    loop.add_timer(50ms, 0ms, [&loop] { loop.quit(0); });
    loop.run();
    CHECK(received == 1);
    CHECK_FALSE(done_called);
}

TEST_CASE(
    "worker pool: a burst uses every worker and spaced jobs reuse the most recently idle one") {
    EventLoop loop;
    add_watchdog(loop);
    constexpr int workers = 4;
    std::promise<void> all_running;
    auto running = all_running.get_future();
    std::promise<void> release;
    auto gate = release.get_future().share();
    std::atomic<int> started{0};
    int delivered = 0;
    std::set<std::thread::id> burst_threads;
    WorkerPool pool{loop, workers};  // joins before the work's captured state is destroyed
    for (int i = 0; i < workers; ++i) {
        pool.submit(
            Priority::visible,
            [&](const CancelToken& /*token*/) {
                if (++started == workers)
                    all_running.set_value();
                gate.wait();
                return std::this_thread::get_id();
            },
            [&](std::thread::id id) {
                burst_threads.insert(id);
                if (++delivered == workers)
                    loop.quit(0);
            });
    }
    const auto ready = running.wait_for(5s);
    release.set_value();  // also unblock the pool before an assertion fails
    REQUIRE(ready == std::future_status::ready);
    REQUIRE(loop.run() == 0);
    CHECK(burst_threads.size() == workers);

    // Like keyboard-paced previews: each result is delivered, then the workers can
    // sleep before the next job arrives. A shared condition variable rotates these
    // jobs through all workers, retaining an allocation footprint on each one.
    std::set<std::thread::id> sequential_threads;
    int completed = 0;
    std::function<void()> submit;
    submit = [&] {
        pool.submit(
            Priority::visible,
            [](const CancelToken& /*token*/) { return std::this_thread::get_id(); },
            [&](std::thread::id id) {
                sequential_threads.insert(id);
                if (++completed == 32)
                    loop.quit(0);
                else
                    loop.add_timer(2ms, 0ms, submit);
            });
    };
    loop.add_timer(10ms, 0ms, submit);
    REQUIRE(loop.run() == 0);
    CHECK(sequential_threads.size() == 1);
}

TEST_CASE("catalog lane reuses one worker while general and preview workers are occupied") {
    EventLoop loop;
    add_watchdog(loop);
    Blocker general, preview_a, preview_b;
    WorkerPool pool{loop, 1};
    general.submit(pool);
    preview_a.submit(pool.preview_lane());
    preview_b.submit(pool.preview_lane());
    std::set<std::thread::id> workers;
    int delivered = 0;
    for (int i = 0; i < 24; ++i)
        pool.catalog_lane().submit(
            Priority::visible, [](const CancelToken&) { return std::this_thread::get_id(); },
            [&](std::thread::id worker) {
                workers.insert(worker);
                if (++delivered == 24)
                    loop.quit(0);
            });
    const auto result = loop.run();
    general.release();
    preview_a.release();
    preview_b.release();
    CHECK(result == 0);
    CHECK(delivered == 24);
    CHECK(workers.size() == 1);
}

TEST_CASE("thumbnail cache lane reuses one worker while general and preview workers are occupied") {
    EventLoop loop;
    add_watchdog(loop);
    Blocker general, preview_a, preview_b;
    WorkerPool pool{loop, 1};
    general.submit(pool);
    preview_a.submit(pool.preview_lane());
    preview_b.submit(pool.preview_lane());
    std::set<std::thread::id> workers;
    int delivered = 0;
    for (int i = 0; i < 24; ++i)
        pool.thumbnail_cache_lane().submit(
            Priority::visible, [](const CancelToken&) { return std::this_thread::get_id(); },
            [&](std::thread::id worker) {
                workers.insert(worker);
                if (++delivered == 24)
                    loop.quit(0);
            });
    const auto result = loop.run();
    general.release();
    preview_a.release();
    preview_b.release();
    CHECK(result == 0);
    CHECK(delivered == 24);
    CHECK(workers.size() == 1);
}

TEST_CASE("replacing queued work releases cancelled captures without waiting for blocked I/O") {
    EventLoop loop;
    Blocker blocker;
    WorkerPool pool{loop, 1};
    blocker.submit(pool.catalog_lane());
    auto captured = std::make_shared<int>(42);
    const std::weak_ptr<int> retained = captured;
    auto token = pool.catalog_lane().submit(
        Priority::visible, [captured](const CancelToken&) { return *captured; }, [](int) {});
    captured.reset();
    CHECK_FALSE(retained.expired());
    token.cancel();
    pool.catalog_lane().submit(Priority::visible, [](const CancelToken&) { return 0; }, [](int) {});
    CHECK(retained.expired());
    blocker.release();
}

TEST_CASE("destroying the application pool suppresses pending lane deliveries") {
    EventLoop loop;
    bool delivered = false;
    {
        WorkerPool pool{loop, 1};
        std::promise<void> catalog_done, preview_done, cache_done;
        pool.catalog_lane().submit(
            Priority::visible,
            [&](const CancelToken&) {
                catalog_done.set_value();
                return 0;
            },
            [&](int) { delivered = true; });
        pool.preview_lane().submit(
            Priority::visible,
            [&](const CancelToken&) {
                preview_done.set_value();
                return 0;
            },
            [&](int) { delivered = true; });
        pool.thumbnail_cache_lane().submit(
            Priority::visible,
            [&](const CancelToken&) {
                cache_done.set_value();
                return 0;
            },
            [&](int) { delivered = true; });
        cache_done.get_future().wait();
        catalog_done.get_future().wait();
        preview_done.get_future().wait();
    }
    loop.post([&] { loop.quit(0); });
    CHECK(loop.run() == 0);
    CHECK_FALSE(delivered);
}

TEST_CASE("parallel batches are bounded and finish every started call before returning") {
    EventLoop loop;
    WorkerPool pool{loop, 4};
    std::array<std::atomic<unsigned>, 100> calls{};
    std::atomic<unsigned> active{0}, peak{0};
    pool.parallel_for(Priority::nearby, calls.size(), 3, {}, [&](std::size_t i) {
        const auto current = ++active;
        auto highest = peak.load();
        while (highest < current && !peak.compare_exchange_weak(highest, current)) {
        }
        std::this_thread::sleep_for(1ms);
        ++calls[i];
        --active;
    });
    CHECK(active.load() == 0);
    CHECK(peak.load() <= 3);
    CHECK(peak.load() > 1);
    for (const auto& count : calls)
        CHECK(count.load() == 1);
    CancelToken token;
    std::atomic<unsigned> ran{0};
    pool.parallel_for(Priority::nearby, 1000, 4, token, [&](std::size_t) {
        ++ran;
        token.cancel();
    });
    CHECK(ran.load() >= 1);
    CHECK(ran.load() <= 4);
    // An exception on any participant must not leave helpers accessing caller data.
    CHECK_THROWS_AS(pool.parallel_for(Priority::nearby, 100, 4, {},
                                      [&](std::size_t i) {
                                          if (i == 0)
                                              throw std::runtime_error{"fixture"};
                                          ++active;
                                          std::this_thread::sleep_for(1ms);
                                          --active;
                                      }),
                    std::runtime_error);
    CHECK(active.load() == 0);
}

TEST_CASE("parallel batches make progress when every pool worker coordinates a batch") {
    EventLoop loop;
    add_watchdog(loop);
    WorkerPool pool{loop, 2};
    std::atomic<unsigned> ready{0}, calls{0};
    unsigned done = 0;
    for (int scan = 0; scan < 2; ++scan)
        pool.submit(
            Priority::nearby,
            [&](const CancelToken& token) {
                ++ready;
                while (ready.load() < 2)
                    std::this_thread::yield();
                pool.parallel_for(Priority::nearby, 100, 2, token, [&](std::size_t) { ++calls; });
                return true;
            },
            [&](bool) {
                if (++done == 2)
                    loop.quit(0);
            });
    REQUIRE(loop.run() == 0);
    CHECK(calls.load() == 200);
}

TEST_CASE("worker helpers join before caller exceptions escape and propagate helper failures") {
    EventLoop loop;
    WorkerPool pool{loop, 2};
    std::atomic<bool> started{false}, finished{false};
    CHECK_THROWS_AS(pool.with_helpers(
                        Priority::nearby, 2,
                        [&](const CancelToken& stop) {
                            started = true;
                            while (!stop.cancelled())
                                std::this_thread::yield();
                            finished = true;
                        },
                        [&](const CancelToken&) {
                            while (!started.load())
                                std::this_thread::yield();
                            throw std::runtime_error{"caller"};
                        }),
                    std::runtime_error);
    CHECK(finished.load());
    CHECK_THROWS_AS(
        pool.with_helpers(
            Priority::nearby, 2, [](const CancelToken&) { throw std::runtime_error{"helper"}; },
            [](const CancelToken& stop) {
                while (!stop.cancelled())
                    std::this_thread::yield();
            }),
        std::runtime_error);
}
