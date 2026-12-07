// Manual benchmark: ROOT [1..8 workers] [--no-ignore] [--large-tree] [cancel].
// One process per RSS measurement.
#include <atomic>
#include <charconv>
#include <chrono>
#include <iostream>
#include <sys/resource.h>
#include <thread>

#include "rummage/platform/code_stats.hpp"

namespace {
std::uint64_t fingerprint(const rummage::platform::CodeReport& report) {
    std::uint64_t hash = 14695981039346656037ULL;
    const auto text = [&](std::string_view value) {
        for (const char c : value) {
            hash ^= static_cast<unsigned char>(c);
            hash *= 1099511628211ULL;
        }
        hash ^= 0xff;
        hash *= 1099511628211ULL;
    };
    const auto counts = [&](rummage::platform::CodeCounts value) {
        text(std::to_string(value.code));
        text(std::to_string(value.comments));
        text(std::to_string(value.blanks));
    };
    counts(report.total);
    text(std::to_string(report.files));
    text(std::to_string(report.unsupported));
    text(std::to_string(report.issues));
    text(std::to_string(static_cast<int>(report.error)));
    for (const auto& group : report.languages) {
        text(group.key);
        counts(group.counts);
        for (const auto& file : group.files) {
            text(file.relative.generic_string());
            counts(file.counts);
        }
    }
    for (const auto& diagnostic : report.diagnostics) {
        text(std::to_string(static_cast<int>(diagnostic.reason)));
        text(diagnostic.relative.generic_string());
    }
    return hash;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2)
        return 2;
    unsigned workers = 4;
    bool cancel_requested = false;
    bool respect_ignores = true;
    bool large_tree = false;
    for (int i = 2; i < argc; ++i) {
        const std::string_view option{argv[i]};
        if (option == "cancel")
            cancel_requested = true;
        else if (option == "--no-ignore")
            respect_ignores = false;
        else if (option == "--large-tree")
            large_tree = true;
        else {
            auto [end, error] =
                std::from_chars(option.data(), option.data() + option.size(), workers);
            if (error != std::errc{} || end != option.data() + option.size() || workers < 1 ||
                workers > 8)
                return 2;
        }
    }
    rummage::platform::CodeOptions options{.workers = workers, .respect_ignores = respect_ignores};
    if (large_tree) {
        options.max_entries = 10'000'000;
        options.max_memory = 512 * 1024 * 1024;
    }
    rummage::core::EventLoop loop;
    rummage::core::WorkerPool pool{loop, workers + 1};  // Same spare browsing capacity as the UI.
    rummage::core::CancelToken stop;
    std::thread cancel;
    std::atomic<std::int64_t> cancelled_at{0};
    std::shared_ptr<const rummage::platform::CodeReport> result;
    auto start = std::chrono::steady_clock::now();
    if (cancel_requested)
        cancel = std::thread{[stop, &cancelled_at] {
            std::this_thread::sleep_for(std::chrono::milliseconds{10});
            cancelled_at = std::chrono::duration_cast<std::chrono::nanoseconds>(
                               std::chrono::steady_clock::now().time_since_epoch())
                               .count();
            stop.cancel();
        }};
    pool.submit(
        rummage::core::Priority::nearby,
        [&](const rummage::core::CancelToken& delivery) {
            return std::make_shared<const rummage::platform::CodeReport>(
                rummage::platform::scan_code(argv[1], options, stop, delivery, &pool));
        },
        [&](auto report) {
            result = std::move(report);
            loop.quit(0);
        });
    loop.run();
    const auto finish = std::chrono::steady_clock::now();
    if (cancel.joinable())
        cancel.join();
    rusage usage{};
    if (!result || getrusage(RUSAGE_SELF, &usage) != 0)
        return 3;
    const auto& report = *result;
    std::cout << "workers=" << workers << " respect_ignores=" << respect_ignores
              << " max_entries=" << options.max_entries << " max_memory=" << options.max_memory
              << " complete=" << report.complete() << " files=" << report.files
              << " lines=" << report.total.lines() << " unsupported=" << report.unsupported
              << " issues=" << report.issues
              << " elapsed_ms=" << std::chrono::duration<double, std::milli>(finish - start).count()
              << " peak_kib=" << usage.ru_maxrss << " user_s="
              << static_cast<double>(usage.ru_utime.tv_sec) +
                     static_cast<double>(usage.ru_utime.tv_usec) / 1e6
              << " sys_s="
              << static_cast<double>(usage.ru_stime.tv_sec) +
                     static_cast<double>(usage.ru_stime.tv_usec) / 1e6
              << " fingerprint=" << fingerprint(report) << '\n';
    if (cancelled_at.load() != 0) {
        const auto finished_at =
            std::chrono::duration_cast<std::chrono::nanoseconds>(finish.time_since_epoch()).count();
        std::cout << "cancel_response_ms="
                  << static_cast<double>(finished_at - cancelled_at.load()) / 1e6 << '\n';
    }
    for (const auto& diagnostic : report.diagnostics)
        std::cout << "issue=" << static_cast<int>(diagnostic.reason) << ' ' << diagnostic.relative
                  << '\n';
    return report.error == rummage::platform::CodeError::none ? 0 : 1;
}
