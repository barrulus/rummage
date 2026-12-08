#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "rummage/core/event_loop.hpp"
#include "rummage/core/worker_pool.hpp"

namespace rummage::platform {
struct CodeCounts {
    std::uint64_t code{0}, comments{0}, blanks{0};

    [[nodiscard]] std::uint64_t lines() const { return code + comments + blanks; }

    bool operator==(const CodeCounts&) const = default;
};

struct CodeFile {
    std::filesystem::path relative;
    CodeCounts counts;
    bool operator==(const CodeFile&) const = default;
};

struct CodeLanguage {
    std::string name, key;
    std::size_t depth{0};
    CodeCounts counts;
    std::vector<CodeFile> files;
    bool operator==(const CodeLanguage&) const = default;
};
enum class CodeError { none, invalid_root, remote, failed };
enum class CodeIssue { unreadable, changed, binary, encoding, long_line, limit, stopped, syntax };

struct CodeDiagnostic {
    CodeIssue reason;
    std::filesystem::path relative;
    bool operator==(const CodeDiagnostic&) const = default;
};

// Full drill-down listing of issue files, grouped by reason. `diagnostics` stays
// a bounded sample used for the status text; this carries every offending path.
struct CodeIssueGroup {
    CodeIssue reason;
    std::vector<std::filesystem::path> files;
    bool operator==(const CodeIssueGroup&) const = default;
};

[[nodiscard]] std::string code_issue_label(CodeIssue reason);

struct CodeReport {
    std::filesystem::path root;
    std::vector<CodeLanguage> languages;
    CodeCounts total;
    std::uint64_t files{0};  // Physical files, including empty recognized files, counted once.
    std::uint64_t unsupported{0}, issues{0};
    std::vector<CodeDiagnostic> diagnostics;   // First 64 examples; issues counts all occurrences.
    std::vector<CodeIssueGroup> issue_groups;  // Offending files grouped by reason.
    CodeError error{CodeError::none};

    [[nodiscard]] bool complete() const { return error == CodeError::none && issues == 0; }

    bool operator==(const CodeReport&) const = default;
};

struct CodeOptions {
    bool recursive{true}, hidden{false};
    std::size_t max_entries{1'000'000}, max_memory{128 * 1024 * 1024}, max_depth{128};
    std::size_t workers{4};      // Total file parsers including the caller; clamped to 1–8.
    bool respect_ignores{true};  // Disable only repository ignore rules, not hidden/symlink policy.
};

// Streaming, native analysis. Call on a worker. Stop returns completed files with a partial
// marker; cancelling the delivery token suppresses callbacks even after work has finished.
// With a pool, a bounded file queue shares its workers. Without one, the caller scans serially.
[[nodiscard]] CodeReport scan_code(const std::filesystem::path& root, CodeOptions options = {},
                                   const core::CancelToken& stop = {},
                                   const core::CancelToken& delivery = {},
                                   core::WorkerPool* pool = nullptr);
[[nodiscard]] std::string code_status(const CodeReport& report);

class CodeAnalysis {
public:
    using Done = std::function<void(std::shared_ptr<const CodeReport>)>;
    CodeAnalysis(core::EventLoop& loop, core::WorkerPool& pool);
    ~CodeAnalysis();
    void start(const std::filesystem::path& root, bool recursive, bool hidden, Done done);
    void cancel();
    void stop();

    [[nodiscard]] bool running() const { return running_; }

private:
    core::WorkerPool& pool_;
    core::CancelToken job_, stop_;
    bool running_{false};
};
}  // namespace rummage::platform
