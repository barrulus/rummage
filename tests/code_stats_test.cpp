#include "rummage/platform/code_stats.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <functional>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

#include <doctest/doctest.h>

#include "temp_dir.hpp"

namespace {
using namespace rummage::platform;
using namespace std::chrono_literals;

bool until(rummage::core::EventLoop& loop, const std::function<bool()>& done) {
    bool success = false;
    auto poll = loop.add_timer(1ms, 1ms, [&] {
        if (done()) {
            success = true;
            loop.quit(0);
        }
    });
    auto timeout = loop.add_timer(5s, 0ms, [&] { loop.quit(1); });
    loop.run();
    loop.remove(poll);
    loop.remove(timeout);
    return success;
}
}  // namespace

TEST_CASE("source stats: worker scope refresh stop cancellation and obsolete delivery") {
    rummage::test::TempDir dir, second;
    std::filesystem::create_directory(dir.path / "sub");
    dir.write("a.cpp", "int x;\n");
    dir.write(".hidden.py", "pass\n");
    dir.write("sub/a.rs", "fn main() {}\n");
    second.write("b.py", "pass\n");
    rummage::core::EventLoop loop;
    rummage::core::WorkerPool pool{loop, 1};
    CodeAnalysis analysis{loop, pool};
    std::shared_ptr<const CodeReport> result;
    auto run = [&](bool recursive = true, bool hidden = false) {
        result.reset();
        analysis.start(dir.path, recursive, hidden, [&](auto r) { result = std::move(r); });
        REQUIRE(until(loop, [&] { return result != nullptr; }));
        CHECK_FALSE(analysis.running());
    };
    run();
    REQUIRE(result->complete());
    CHECK(result->files == 2);
    run(false, true);
    CHECK(result->files == 2);
    dir.write("new.cpp", "int y;\n");
    run();
    CHECK(result->files == 3);
    result.reset();
    analysis.start(dir.path, true, false, [&](auto r) { result = std::move(r); });
    analysis.stop();
    REQUIRE(until(loop, [&] { return result != nullptr; }));
    CHECK_FALSE(result->complete());
    CHECK(result->diagnostics.back().reason == CodeIssue::stopped);
    bool stale = false;
    analysis.start(dir.path, true, false, [&](auto) { stale = true; });
    // Let the result queue on the event loop, then replace it before dispatch.
    std::this_thread::sleep_for(30ms);
    result.reset();
    analysis.start(second.path, true, false, [&](auto r) { result = std::move(r); });
    REQUIRE(until(loop, [&] { return result != nullptr; }));
    CHECK_FALSE(stale);
    CHECK(result->root == second.path);
    analysis.start(dir.path, true, false, [&](auto) { stale = true; });
    analysis.cancel();
    CHECK_FALSE(analysis.running());
    bool tick = false;
    auto timer = loop.add_timer(30ms, 0ms, [&] { tick = true; });
    REQUIRE(until(loop, [&] { return tick; }));
    loop.remove(timer);
    CHECK_FALSE(stale);
    analysis.start(dir.path / "missing", true, false, [&](auto r) { result = std::move(r); });
    REQUIRE(until(loop, [&] { return !analysis.running(); }));
    CHECK(result->error == CodeError::invalid_root);
}

TEST_CASE("source stats: large-file cancellation and concurrent mutation discard the file") {
    rummage::test::TempDir dir;
    {
        std::ofstream file{dir.path / "large.cpp"};
        const std::string block(65535, ' ');
        for (int i = 0; i < 4096; ++i)
            file << block << '\n';
    }
    rummage::core::CancelToken stop;
    auto start = std::chrono::steady_clock::now();
    std::thread cancel{[stop] {
        std::this_thread::sleep_for(10ms);
        stop.cancel();
    }};
    auto report = scan_code(dir.path, {}, stop);
    cancel.join();
    CHECK_FALSE(report.complete());
    CHECK(report.files == 0);
    CHECK(std::chrono::steady_clock::now() - start < 1s);
    dir.write("vanishing.py", "pass\n");
    std::atomic<bool> finished{false};
    std::thread mutate{[&] {
        std::this_thread::sleep_for(10ms);
        std::filesystem::remove(dir.path / "vanishing.py");
        while (!finished.load()) {
            std::ofstream{dir.path / "large.cpp", std::ios::app} << "// added\n";
            std::this_thread::sleep_for(1ms);
        }
    }};
    report = scan_code(dir.path);
    finished = true;
    mutate.join();
    CHECK_FALSE(report.complete());
    CHECK(report.files == 0);
    REQUIRE_FALSE(report.diagnostics.empty());
    CHECK(report.diagnostics[0].reason == CodeIssue::changed);
    CHECK(std::ranges::any_of(report.diagnostics, [](const auto& diagnostic) {
        return diagnostic.relative == "vanishing.py" && diagnostic.reason == CodeIssue::unreadable;
    }));
}

TEST_CASE("source stats: unreadable files folders ignore files and disappearing entries") {
    if (geteuid() == 0)
        return;
    rummage::test::TempDir dir;
    dir.write("bad.py", "pass\n");
    std::filesystem::create_directory(dir.path / "closed");
    dir.write("closed/a.cpp", "int x;\n");
    dir.write(".ignore", "ignored.py\n");
    chmod((dir.path / "bad.py").c_str(), 0);
    chmod((dir.path / "closed").c_str(), 0);
    chmod((dir.path / ".ignore").c_str(), 0);
    auto report = scan_code(dir.path);
    chmod((dir.path / "bad.py").c_str(), 0600);
    chmod((dir.path / "closed").c_str(), 0700);
    chmod((dir.path / ".ignore").c_str(), 0600);
    CHECK_FALSE(report.complete());
    CHECK(report.issues == 3);
    CHECK(report.files == 0);
    // Deleted paths are reported unavailable, not a successful empty repository.
    auto removed = dir.write("gone.cpp", "int x;\n");
    std::filesystem::remove(removed);
    CHECK(scan_code(removed).error == CodeError::invalid_root);
}

TEST_CASE("source stats: disabling ignores includes nested and inherited exclusions only") {
    rummage::test::TempDir dir;
    std::filesystem::create_directories(dir.path / "repo/.git");
    std::filesystem::create_directory(dir.path / "repo/generated");
    dir.write("repo/.gitignore", "generated/\nignored.py\n");
    dir.write("repo/.ignore", "other.py\n");
    dir.write("repo/plain.py", "pass\n");
    dir.write("repo/ignored.py", "pass\n");
    dir.write("repo/other.py", "pass\n");
    dir.write("repo/generated/a.py", "pass\n");
    dir.write("repo/generated/.ignore", "a.py\n");
    dir.write("repo/.hidden.py", "pass\n");
    dir.write("repo/.git/internal.py", "pass\n");
    std::filesystem::create_symlink("plain.py", dir.path / "repo/linked.py");
    CHECK(scan_code(dir.path).files == 1);
    const auto all = scan_code(dir.path, {.respect_ignores = false});
    REQUIRE(all.complete());
    CHECK(all.files == 4);
    CHECK(all.total.lines() == 4);
    CHECK(scan_code(dir.path / "repo", {.respect_ignores = false}).files == 4);
    CHECK(scan_code(dir.path / "repo/generated").files == 0);
    CHECK(scan_code(dir.path / "repo/generated", {.respect_ignores = false}).files == 1);
    CHECK(scan_code(dir.path, {.hidden = true, .respect_ignores = false}).files == 5);
    CHECK(scan_code(dir.path / "repo", {.recursive = false, .respect_ignores = false}).files == 3);
    // Disabled rules must not be read, including inaccessible rules in ancestors.
    chmod((dir.path / "repo/.gitignore").c_str(), 0);
    const auto without_rules = scan_code(dir.path / "repo/generated", {.respect_ignores = false});
    chmod((dir.path / "repo/.gitignore").c_str(), 0600);
    CHECK(without_rules.complete());
    CHECK(without_rules.files == 1);
}

TEST_CASE("source stats: worker counts preserve complete and limited reports exactly") {
    rummage::test::TempDir dir;
    std::filesystem::create_directory(dir.path / ".git");
    dir.write(".gitignore", "*.skip.cpp\n");
    dir.write("bad.py", std::string{"x\0y", 3});
    dir.write(".hidden.cpp", "// hidden\n");
    for (int i = 0; i < 384; ++i) {
        auto folder = "part-" + std::to_string(i);
        std::filesystem::create_directory(dir.path / folder);
        dir.write(folder + "/a.cpp", "// comment\nint x;\n\n");
        dir.write(folder + "/b.md", "# title\n```python\n# child\nprint('x')\n```\n");
        dir.write(folder + "/c.skip.cpp", "ignored\n");
        if (i % 3 == 0)
            dir.write(folder + "/.ignore", "a.cpp\n");
    }
    rummage::core::EventLoop loop;
    rummage::core::WorkerPool pool{loop, 8};
    for (const auto options :
         {CodeOptions{}, CodeOptions{.hidden = true}, CodeOptions{.recursive = false},
          CodeOptions{.max_entries = 80}, CodeOptions{.max_memory = 256 * 1024},
          CodeOptions{.respect_ignores = false}}) {
        const auto serial = scan_code(dir.path, options);
        for (const std::size_t workers : {1U, 2U, 4U, 8U}) {
            INFO(workers);
            auto parallel_options = options;
            parallel_options.workers = workers;
            const auto parallel = scan_code(dir.path, parallel_options, {}, {}, &pool);
            CHECK(parallel == serial);
        }
    }
}

TEST_CASE(
    "source stats: parallel cancellation replacement and destruction suppress stale results") {
    rummage::test::TempDir dir, replacement;
    {
        std::ofstream file{dir.path / "large.cpp"};
        const std::string line(65535, ' ');
        for (int i = 0; i < 1024; ++i)
            file << line << '\n';
    }
    for (int i = 0; i < 7; ++i)
        std::filesystem::create_hard_link(dir.path / "large.cpp",
                                          dir.path / (std::to_string(i) + ".cpp"));
    replacement.write("small.py", "print('ready')\n");
    rummage::core::EventLoop loop;
    rummage::core::WorkerPool pool{loop, 8};
    rummage::core::CancelToken stop;
    std::thread cancel{[stop] {
        std::this_thread::sleep_for(10ms);
        stop.cancel();
    }};
    const auto start = std::chrono::steady_clock::now();
    const auto report = scan_code(dir.path, {.workers = 4}, stop, {}, &pool);
    cancel.join();
    CHECK(std::chrono::steady_clock::now() - start < 1s);
    CHECK_FALSE(report.complete());
    REQUIRE_FALSE(report.diagnostics.empty());
    CHECK(report.diagnostics.back().reason == CodeIssue::stopped);
    bool stale = false;
    std::shared_ptr<const CodeReport> result;
    {
        CodeAnalysis analysis{loop, pool};
        analysis.start(dir.path, true, false, [&](auto) { stale = true; });
        std::this_thread::sleep_for(10ms);
        analysis.start(replacement.path, true, false, [&](auto r) { result = std::move(r); });
        REQUIRE(until(loop, [&] { return result != nullptr; }));
        REQUIRE(result->complete());
        CHECK(result->root == replacement.path);
        CHECK_FALSE(stale);
        analysis.start(dir.path, true, false, [&](auto) { stale = true; });
        std::this_thread::sleep_for(10ms);
    }
    bool tick = false;
    auto timer = loop.add_timer(40ms, 0ms, [&] { tick = true; });
    REQUIRE(until(loop, [&] { return tick; }));
    loop.remove(timer);
    CHECK_FALSE(stale);
}
