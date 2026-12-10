#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <deque>
#include <dirent.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <map>
#include <optional>
#include <sys/stat.h>
#include <unistd.h>

#include "rummage/fs/measure.hpp"
#include "rummage/platform/code_stats.hpp"
#include "rummage/source/lexer.hpp"

namespace rummage::platform {
namespace {
class Fd {
public:
    explicit Fd(int value = -1) : value_{value} {}

    ~Fd() {
        if (value_ >= 0)
            ::close(value_);
    }

    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;

    int get() const { return value_; }

private:
    int value_;
};

void add(CodeCounts& a, CodeCounts b) {
    a.code += b.code;
    a.comments += b.comments;
    a.blanks += b.blanks;
}

constexpr std::size_t max_line = 1024 * 1024;
constexpr std::size_t issue_file_cap = 10000;

struct Rule {
    std::string base, pattern;
    bool negate{false}, directory{false}, anchored{false}, local_ignore{false};
};

std::vector<std::string> components(std::string_view path) {
    std::vector<std::string> result;
    while (!path.empty()) {
        auto n = path.find('/');
        result.emplace_back(path.substr(0, n));
        if (n == path.npos)
            break;
        path.remove_prefix(n + 1);
    }
    return result;
}

// Segment DP implements ** without exponential backtracking; fnmatch handles the ordinary
// *, ?, bracket and backslash syntax within each component.
bool glob(std::string_view pattern, std::string_view path) {
    const auto patterns = components(pattern), parts = components(path);
    std::vector<bool> previous(parts.size() + 1), next(parts.size() + 1);
    previous[0] = true;
    for (const auto& p : patterns) {
        std::fill(next.begin(), next.end(), false);
        if (p == "**") {
            next[0] = previous[0];
            for (std::size_t j = 1; j <= parts.size(); ++j)
                next[j] = previous[j] || next[j - 1];
        } else {
            for (std::size_t j = 1; j <= parts.size(); ++j)
                next[j] = previous[j - 1] && fnmatch(p.c_str(), parts[j - 1].c_str(), 0) == 0;
        }
        previous.swap(next);
    }
    return previous.back();
}

bool ignored(const std::vector<Rule>& rules, std::string_view path, bool directory,
             const core::CancelToken& stop, const core::CancelToken& delivery) {
    bool excluded = false;
    // .ignore has precedence over .gitignore, then deepest/last rule wins.
    for (bool local : {false, true})
        for (const auto& rule : rules) {
            if (stop.cancelled() || delivery.cancelled())
                return false;
            if (rule.local_ignore != local || (rule.directory && !directory))
                continue;
            if (!path.starts_with(rule.base))
                continue;
            auto relative = path.substr(rule.base.size());
            if (relative.empty())
                continue;
            if (!rule.anchored) {
                auto slash = relative.rfind('/');
                if (slash != relative.npos)
                    relative.remove_prefix(slash + 1);
            }
            if (rule.pattern.ends_with("/**") &&
                relative == std::string_view{rule.pattern}.substr(0, rule.pattern.size() - 3))
                continue;
            if (glob(rule.pattern, relative))
                excluded = !rule.negate;
        }
    return excluded;
}

struct Scan {
    Scan(CodeOptions value, core::CancelToken stop_token, core::CancelToken delivery_token,
         core::WorkerPool* workers)
        : options{value},
          stop{std::move(stop_token)},
          delivery{std::move(delivery_token)},
          pool{workers} {}

    CodeReport report;
    CodeOptions options;
    core::CancelToken stop, delivery;
    core::WorkerPool* pool;

    struct Directory {
        Directory(int source, const struct stat& initial)
            : fd{fcntl(source, F_DUPFD_CLOEXEC, 0)}, before{initial} {}

        Fd fd;
        struct stat before;
    };

    struct PendingFile {
        std::shared_ptr<const Directory> directory;
        std::string name;
        std::filesystem::path relative;
        std::size_t reserved;
        const source::Language* language;
    };

    struct FileResult {
        const source::Language* language{nullptr};
        std::map<std::string, CodeCounts> counts;
        std::optional<CodeIssue> error;
        bool unsupported{false};
    };

    struct Job {
        PendingFile input;
        FileResult result;
        std::atomic<bool> done{false};

        explicit Job(PendingFile file) : input{std::move(file)} {}
    };

    // A fixed sliding window bounds descriptors/results, independent of worker count.
    // Only the coordinator owns pending/report/accounting. Workers take from ready
    // and publish individual immutable results with release/acquire synchronization.
    static constexpr std::size_t window_size = 256;
    std::deque<std::shared_ptr<Job>> pending, ready;
    std::mutex ready_mutex;
    std::condition_variable available, completed;
    bool closed{false};  // Protected by ready_mutex.

    std::size_t entries{0}, memory{0};
    bool limited{false};
    dev_t device{};
    std::vector<Rule> rules;
    std::map<std::string, std::size_t> groups;

    bool cancelled() const { return stop.cancelled() || delivery.cancelled(); }

    void issue(CodeIssue reason, const std::filesystem::path& path = {}) {
        ++report.issues;
        // Keep at least one example of every reason, even when many files failed first.
        if (report.diagnostics.size() < 64)
            report.diagnostics.push_back({reason, path});
        else if (std::ranges::none_of(report.diagnostics,
                                      [reason](const auto& d) { return d.reason == reason; }))
            report.diagnostics.push_back({reason, path});
        // Full drill-down listing, grouped by reason and bounded per group.
        if (path.empty())
            return;
        auto group = std::ranges::find_if(report.issue_groups,
                                          [reason](const auto& g) { return g.reason == reason; });
        if (group == report.issue_groups.end()) {
            report.issue_groups.push_back({reason, {}});
            group = report.issue_groups.end() - 1;
        }
        if (group->files.size() < issue_file_cap)
            group->files.push_back(path);
    }

    bool budget(std::size_t bytes) {
        if (bytes > options.max_memory - std::min(memory, options.max_memory)) {
            if (!limited)
                issue(CodeIssue::limit);
            limited = true;
            return false;
        }
        memory += bytes;
        return true;
    }

    // Incremental UTF-8 validator rejects NUL, overlong sequences, surrogates
    // and incomplete encodings. Counts are committed only after the entire file validates.
    struct Encoding {
        unsigned remaining{0};
        std::uint32_t value{0}, minimum{0};

        std::optional<CodeIssue> byte(unsigned char c) {
            if (c == 0)
                return CodeIssue::binary;
            if (remaining) {
                if ((c & 0xc0U) != 0x80U)
                    return CodeIssue::encoding;
                value = (value << 6U) | (c & 0x3fU);
                if (--remaining == 0 &&
                    (value < minimum || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)))
                    return CodeIssue::encoding;
            } else if (c >= 0x80) {
                if (c >= 0xc2 && c <= 0xdf) {
                    remaining = 1;
                    value = c & 0x1fU;
                    minimum = 0x80;
                } else if (c >= 0xe0 && c <= 0xef) {
                    remaining = 2;
                    value = c & 0xfU;
                    minimum = 0x800;
                } else if (c >= 0xf0 && c <= 0xf4) {
                    remaining = 3;
                    value = c & 7U;
                    minimum = 0x10000;
                } else
                    return CodeIssue::encoding;
            }
            return {};
        }

        std::optional<CodeIssue> span(std::string_view text) {
            // ASCII controls other than NUL are valid UTF-8 and may occur literally
            // in source strings. Do not mistake them for evidence of a binary file.
            constexpr std::uint64_t high = 0x8080808080808080ULL;
            constexpr std::uint64_t ones = 0x0101010101010101ULL;
            while (!text.empty()) {
                if (!remaining && text.size() >= sizeof(std::uint64_t)) {
                    std::uint64_t word;
                    std::memcpy(&word, text.data(), sizeof(word));
                    if (!(word & high) && !((word - ones) & ~word & high)) {
                        text.remove_prefix(sizeof(word));
                        continue;
                    }
                }
                if (auto error = byte(static_cast<unsigned char>(text.front())))
                    return error;
                text.remove_prefix(1);
            }
            return {};
        }
    };

    template <class Line>
    std::optional<CodeIssue> read_lines(int fd, Line line, bool validate = true,
                                        const core::CancelToken* group = nullptr) const {
        std::array<char, 64 * 1024> buffer;
        std::string carry;
        Encoding encoding;
        bool first = true;
        const auto emit = [&](std::string_view physical, bool eof = false) {
            if (first && physical.starts_with("\xef\xbb\xbf"))
                physical.remove_prefix(3);
            first = false;
            if (eof && physical.empty())
                return true;  // A BOM without a physical line is an empty file.
            if (physical.ends_with('\r'))
                physical.remove_suffix(1);
            return line(physical);
        };
        for (;;) {
            if (cancelled() || (group && group->cancelled()))
                return CodeIssue::stopped;
            auto n = ::read(fd, buffer.data(), buffer.size());
            if (n < 0) {
                if (errno == EINTR)
                    continue;
                return CodeIssue::unreadable;
            }
            if (n == 0)
                break;
            std::string_view remaining{buffer.data(), static_cast<std::size_t>(n)};
            while (!remaining.empty()) {
                const auto end = remaining.find('\n');
                const auto length = end == remaining.npos ? remaining.size() : end;
                const auto room = max_line - carry.size();
                // Preserve the first failure's ordering, including an invalid byte at
                // the line limit. Never validate beyond the part we would consume.
                const auto consumed = length > room ? room + 1 : length + (end != remaining.npos);
                if (validate)
                    if (auto error = encoding.span(remaining.substr(0, consumed)))
                        return error;
                if (length > room)
                    return CodeIssue::long_line;
                if (end == remaining.npos) {
                    carry.append(remaining);
                    break;
                }
                const auto segment = remaining.substr(0, length);
                if (carry.empty()) {
                    if (!emit(segment))
                        return {};
                } else {
                    carry.append(segment);
                    if (!emit(carry))
                        return {};
                    carry.clear();
                }
                remaining.remove_prefix(length + 1);
            }
        }
        if (encoding.remaining)
            return CodeIssue::encoding;
        if (!carry.empty())
            emit(carry, true);
        return {};
    }

    void load_rules(int dir, const std::string& base, const std::filesystem::path& relative) {
        if (!options.respect_ignores)
            return;
        for (const char* name : {".gitignore", ".ignore"}) {
            Fd fd{openat(dir, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK)};
            if (fd.get() < 0) {
                if (errno != ENOENT)
                    issue(CodeIssue::unreadable, relative / name);
                continue;
            }
            struct stat info{};
            if (fstat(fd.get(), &info) != 0 || !S_ISREG(info.st_mode)) {
                issue(CodeIssue::unreadable, relative / name);
                continue;
            }
            auto error = read_lines(fd.get(), [&](std::string_view text) {
                if (!text.empty() && text.back() == '\r')
                    text.remove_suffix(1);
                while (!text.empty() && text.back() == ' ') {
                    std::size_t escapes = 0, i = text.size() - 1;
                    while (i > 0 && text[--i] == '\\')
                        ++escapes;
                    if (escapes % 2)
                        break;
                    text.remove_suffix(1);
                }
                if (text.empty() || text.front() == '#')
                    return true;
                if (text.size() > 4096 || !budget(sizeof(Rule) + base.size() + text.size() + 128)) {
                    if (!limited)
                        issue(CodeIssue::limit, relative / name);
                    limited = true;
                    return false;
                }
                Rule rule;
                rule.base = base;
                rule.local_ignore = std::string_view{name} == ".ignore";
                if (text.front() == '!') {
                    rule.negate = true;
                    text.remove_prefix(1);
                }
                if (text.ends_with('/')) {
                    rule.directory = true;
                    text.remove_suffix(1);
                }
                if (text.starts_with('/')) {
                    rule.anchored = true;
                    text.remove_prefix(1);
                }
                rule.anchored |= text.find('/') != text.npos;
                rule.pattern = text;
                rules.push_back(std::move(rule));
                return !cancelled();
            });
            if (error && *error != CodeIssue::stopped)
                issue(*error, relative / name);
        }
    }

    FileResult parse_file(const PendingFile& input, const core::CancelToken* group) const {
        const auto stopped = [&] { return cancelled() || (group && group->cancelled()); };
        FileResult result;
        if (stopped())
            return result;
        const int dir = input.directory->fd.get();
        const auto& name = input.name;
        Fd fd{openat(dir, name.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK)};
        if (fd.get() < 0) {
            result.error = CodeIssue::unreadable;
            return result;
        }
        struct stat before{}, after{}, current{};
        if (fstat(fd.get(), &before) != 0 || !S_ISREG(before.st_mode)) {
            result.error = CodeIssue::changed;
            return result;
        }
        const auto* language = input.language;
        if (!language) {
            // A shebang (with optional UTF-8 BOM) must start at byte zero. Avoid
            // reading a whole chunk or constructing a line for ordinary assets.
            std::array<char, 5> prefix;
            ssize_t size;
            do {
                size = pread(fd.get(), prefix.data(), prefix.size(), 0);
            } while (size < 0 && errno == EINTR && !stopped());
            if (stopped())
                return result;
            if (size < 0) {
                result.error = CodeIssue::unreadable;
                return result;
            }
            const std::string_view start{prefix.data(), static_cast<std::size_t>(size)};
            if (!start.starts_with("#!") && !start.starts_with("\xef\xbb\xbf#!")) {
                result.unsupported = true;
                return result;
            }
        }
        std::unique_ptr<source::FileLexer> lexer;
        if (language)
            lexer = std::make_unique<source::FileLexer>(language, name);
        bool first = true, unsupported = false, lexical_limit = false, lexical_syntax = false;
        auto error = read_lines(
            fd.get(),
            [&](std::string_view line) {
                if (first && !language) {
                    language = source::detect(name, line);
                    if (!language) {
                        unsupported = true;
                        return false;
                    }
                    lexer = std::make_unique<source::FileLexer>(language, name);
                }
                first = false;
                lexer->line(line);
                lexical_limit = lexer->parent.limited || (lexer->child && lexer->child->limited);
                lexical_syntax = lexer->unsupported || lexer->parent.unsupported ||
                                 (lexer->child && lexer->child->unsupported);
                return !lexical_limit && !lexical_syntax && !stopped();
            },
            true, group);
        if (stopped())
            return result;
        if (!language || unsupported) {
            result.unsupported = true;
            return result;
        }
        if (lexical_limit) {
            result.error = CodeIssue::limit;
            return result;
        }
        if (lexical_syntax) {
            result.error = CodeIssue::syntax;
            return result;
        }
        if (error) {
            result.error = *error;
            return result;
        }
        if (fstat(fd.get(), &after) != 0 ||
            fstatat(dir, name.c_str(), &current, AT_SYMLINK_NOFOLLOW) != 0 ||
            before.st_dev != current.st_dev || before.st_ino != current.st_ino ||
            before.st_size != after.st_size || before.st_mtim.tv_sec != after.st_mtim.tv_sec ||
            before.st_mtim.tv_nsec != after.st_mtim.tv_nsec ||
            before.st_ctim.tv_sec != after.st_ctim.tv_sec ||
            before.st_ctim.tv_nsec != after.st_ctim.tv_nsec || current.st_size != after.st_size ||
            current.st_mtim.tv_sec != after.st_mtim.tv_sec ||
            current.st_mtim.tv_nsec != after.st_mtim.tv_nsec ||
            current.st_ctim.tv_sec != after.st_ctim.tv_sec ||
            current.st_ctim.tv_nsec != after.st_ctim.tv_nsec) {
            result.error = CodeIssue::changed;
            return result;
        }
        // A queued file may outlive traversal of its directory. Validate the retained
        // parent descriptor too, so replacement/renaming while queued is not hidden.
        const auto& initial = input.directory->before;
        if (fstat(dir, &after) != 0 || initial.st_mtim.tv_sec != after.st_mtim.tv_sec ||
            initial.st_mtim.tv_nsec != after.st_mtim.tv_nsec ||
            initial.st_ctim.tv_sec != after.st_ctim.tv_sec ||
            initial.st_ctim.tv_nsec != after.st_ctim.tv_nsec) {
            result.error = CodeIssue::changed;
            return result;
        }
        result.language = language;
        result.counts = std::move(lexer->counts);
        return result;
    }

    void collect(const FileResult& result, const std::filesystem::path& relative) {
        if (result.error) {
            issue(*result.error, relative);
            return;
        }
        if (result.unsupported) {
            ++report.unsupported;
            return;
        }
        if (!result.language)
            return;  // Cancelled before a complete, validated file.
        if (!budget(result.counts.size() * (sizeof(CodeFile) + relative.native().size() * 2 + 256)))
            return;
        ++report.files;
        for (const auto& [child, counts] : result.counts) {
            auto key = std::string{"\x1f"} + std::string{result.language->name};
            if (!child.empty())
                key += '\x1f' + child;
            const auto [it, inserted] = groups.try_emplace(key, report.languages.size());
            if (inserted)
                report.languages.push_back(
                    {child.empty() ? std::string{result.language->name} : child,
                     key,
                     child.empty() ? 0U : 1U,
                     {},
                     {}});
            auto& group = report.languages[it->second];
            group.files.push_back({relative, counts});
            add(group.counts, counts);
            add(report.total, counts);
        }
    }

    std::shared_ptr<Job> take() {
        const std::scoped_lock lock{ready_mutex};
        if (ready.empty())
            return {};
        auto job = std::move(ready.front());
        ready.pop_front();
        return job;
    }

    void run(const std::shared_ptr<Job>& job, const core::CancelToken* group = nullptr) {
        try {
            job->result = parse_file(job->input, group);
        } catch (...) {
            job->result.error = CodeIssue::limit;
        }
        {
            const std::scoped_lock lock{ready_mutex};
            job->done.store(true, std::memory_order_release);
        }
        completed.notify_one();
    }

    void help(const core::CancelToken& group) {
        while (!group.cancelled() && !cancelled()) {
            if (auto job = take()) {
                run(job, &group);
            } else {
                std::unique_lock lock{ready_mutex};
                // The pool also cancels this token during exception unwinding.
                available.wait_for(lock, std::chrono::milliseconds{5}, [&] {
                    return closed || !ready.empty() || group.cancelled() || cancelled();
                });
                if (closed)
                    return;
            }
        }
    }

    void collect_front() {
        const auto job = pending.front();
        while (!job->done.load(std::memory_order_acquire)) {
            // Participating rather than waiting for queued helpers makes progress
            // even when simultaneous scans occupy every pool worker.
            if (auto other = take()) {
                run(other);
            } else {
                std::unique_lock lock{ready_mutex};
                completed.wait_for(lock, std::chrono::milliseconds{5}, [&] {
                    return job->done.load(std::memory_order_acquire) || !ready.empty();
                });
            }
        }
        memory -= job->input.reserved;
        collect(job->result, job->input.relative);
        pending.pop_front();
    }

    void flush() {
        while (!pending.empty())
            collect_front();
        {
            const std::scoped_lock lock{ready_mutex};
            closed = true;
        }
        available.notify_all();
    }

    void queue_file(const std::shared_ptr<const Directory>& directory, const std::string& name,
                    const std::filesystem::path& relative, const source::Language* language) {
        // Merge at fixed submission positions, not according to completion timing.
        // This also keeps entry/memory-limit decisions identical at every worker count.
        if (pending.size() == window_size)
            collect_front();
        if (limited)
            return;
        const auto reserved = 16 * 1024 + relative.native().size() * 2 + name.size();
        if (!budget(reserved))
            return;
        auto job =
            std::make_shared<Job>(PendingFile{directory, name, relative, reserved, language});
        pending.push_back(job);
        {
            const std::scoped_lock lock{ready_mutex};
            ready.push_back(std::move(job));
        }
        available.notify_one();
    }

    void walk(int dir, const std::string& scoped, const std::filesystem::path& relative,
              std::size_t depth) {
        if (cancelled() || limited)
            return;
        struct stat before{};
        if (fstat(dir, &before) != 0) {
            issue(CodeIssue::unreadable, relative);
            return;
        }
        auto rule_count = rules.size();
        auto initial_memory = memory;
        load_rules(dir, scoped.empty() ? "" : scoped + "/", relative);
        auto rule_memory = memory - initial_memory;
        DIR* stream = fdopendir(dup(dir));
        if (!stream) {
            issue(CodeIssue::unreadable, relative);
            return;
        }
        std::vector<std::string> names;
        std::size_t name_memory = 0;
        errno = 0;
        while (auto* entry = readdir(stream)) {
            std::string_view name{entry->d_name};
            if (name == "." || name == "..")
                continue;
            if (cancelled() || limited)
                break;
            if (++entries > options.max_entries) {
                issue(CodeIssue::limit, relative);
                limited = true;
                break;
            }
            if (name == ".git" || name == ".hg" || name == ".svn" ||
                (!options.hidden && name.starts_with('.')))
                continue;
            const auto bytes = name.size() + sizeof(std::string) * 2 + 64;
            if (!budget(bytes))
                break;
            name_memory += bytes;
            names.emplace_back(name);
            errno = 0;
        }
        if (errno)
            issue(CodeIssue::unreadable, relative);
        closedir(stream);
        std::ranges::sort(names);
        std::shared_ptr<const Directory> pending_directory;
        for (const auto& name : names) {
            if (cancelled() || limited)
                break;
            auto path = relative / name;
            auto scope = scoped.empty() ? name : scoped + "/" + name;
            struct stat info{};
            if (fstatat(dir, name.c_str(), &info, AT_SYMLINK_NOFOLLOW) != 0) {
                issue(CodeIssue::unreadable, path);
                continue;
            }
            const bool directory = S_ISDIR(info.st_mode);
            if (ignored(rules, scope, directory, stop, delivery))
                continue;
            if (directory && options.recursive) {
                if (depth >= options.max_depth || info.st_dev != device) {
                    issue(CodeIssue::limit, path);
                    continue;
                }
                Fd child{
                    openat(dir, name.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW)};
                if (child.get() < 0) {
                    issue(CodeIssue::unreadable, path);
                    continue;
                }
                struct stat opened{};
                if (fstat(child.get(), &opened) != 0 || opened.st_dev != device ||
                    opened.st_ino != info.st_ino) {
                    issue(CodeIssue::changed, path);
                    continue;
                }
                walk(child.get(), scope, path, depth + 1);
            } else if (S_ISREG(info.st_mode)) {
                const auto* language = source::detect(name, {});
                if (!language && !(info.st_mode & (S_IXUSR | S_IXGRP | S_IXOTH)) &&
                    source::binary_extension(name)) {
                    ++report.unsupported;
                    continue;
                }
                if (!pending_directory)
                    pending_directory = std::make_shared<Directory>(dir, before);
                if (pending_directory->fd.get() < 0) {
                    issue(CodeIssue::unreadable, path);
                    continue;
                }
                queue_file(pending_directory, name, path, language);
            }
        }
        struct stat after{};
        if (fstat(dir, &after) != 0 || before.st_mtim.tv_sec != after.st_mtim.tv_sec ||
            before.st_mtim.tv_nsec != after.st_mtim.tv_nsec ||
            before.st_ctim.tv_sec != after.st_ctim.tv_sec ||
            before.st_ctim.tv_nsec != after.st_ctim.tv_nsec)
            issue(CodeIssue::changed, relative);
        rules.resize(rule_count);
        memory -= rule_memory + name_memory;
    }
};
}  // namespace

CodeReport scan_code(const std::filesystem::path& root, CodeOptions options,
                     const core::CancelToken& stop, const core::CancelToken& delivery,
                     core::WorkerPool* pool) {
    Scan scan{options, stop, delivery, pool};
    scan.report.root = root;
    try {
        auto path = std::filesystem::absolute(root).lexically_normal();
        while (path != path.root_path() && path.filename().empty())
            path = path.parent_path();
        Fd fd{open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW)};
        struct stat info{};
        if (fd.get() < 0 || fstat(fd.get(), &info) != 0) {
            scan.report.error = CodeError::invalid_root;
            return scan.report;
        }
        if (fs::is_remote(path)) {
            scan.report.error = CodeError::remote;
            return scan.report;
        }
        scan.device = info.st_dev;
        // Inherit rules only up to the nearest repository root (or the selected root when
        // outside a repository). No global user configuration or subprocess is consulted.
        std::vector<std::filesystem::path> ancestors;
        auto ancestor = path;
        bool repository = false;
        for (std::size_t depth = 0; options.respect_ignores && depth < 128; ++depth) {
            struct stat marker{};
            if (lstat((ancestor / ".git").c_str(), &marker) == 0) {
                repository = true;
                break;
            }
            auto parent = ancestor.parent_path();
            if (parent == ancestor)
                break;
            ancestors.push_back(parent);
            ancestor = parent;
        }
        std::string scoped;
        if (repository && ancestor != path) {
            std::reverse(ancestors.begin(), ancestors.end());
            for (const auto& parent : ancestors) {
                if (scan.cancelled() || scan.limited)
                    break;
                Fd parent_fd{open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW)};
                if (parent_fd.get() < 0) {
                    scan.issue(CodeIssue::unreadable);
                    continue;
                }
                auto prefix = parent.lexically_relative(ancestor).generic_string();
                scan.load_rules(parent_fd.get(), prefix == "." ? "" : prefix + "/",
                                parent.lexically_relative(path));
            }
            scoped = path.lexically_relative(ancestor).generic_string();
        }
        bool excluded_root = false;
        std::string prefix;
        for (const auto& part : components(scoped)) {
            if (!prefix.empty())
                prefix += '/';
            prefix += part;
            if (ignored(scan.rules, prefix, true, stop, delivery)) {
                excluded_root = true;
                break;
            }
        }
        const auto traverse = [&](const core::CancelToken&) {
            if (!excluded_root)
                scan.walk(fd.get(), scoped, {}, 0);
            scan.flush();
        };
        if (pool)
            pool->with_helpers(
                core::Priority::nearby, std::clamp(options.workers, std::size_t{1}, std::size_t{8}),
                [&](const core::CancelToken& group) { scan.help(group); }, traverse);
        else
            traverse({});
        if (scan.cancelled())
            scan.issue(CodeIssue::stopped);
        std::ranges::sort(scan.report.languages, {}, &CodeLanguage::key);
        for (auto& lang : scan.report.languages)
            std::ranges::sort(lang.files, {}, &CodeFile::relative);
    } catch (const std::exception&) {
        scan.issue(CodeIssue::limit);
    }
    return std::move(scan.report);
}
}  // namespace rummage::platform
