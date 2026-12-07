#include "rummage/platform/code_stats.hpp"

#include <algorithm>

#include "rummage/core/i18n.hpp"

namespace rummage::platform {
CodeAnalysis::CodeAnalysis(core::EventLoop&, core::WorkerPool& pool) : pool_{pool} {}

CodeAnalysis::~CodeAnalysis() { cancel(); }

void CodeAnalysis::cancel() {
    stop_.cancel();
    job_.cancel();
    running_ = false;
}

void CodeAnalysis::stop() { stop_.cancel(); }

void CodeAnalysis::start(const std::filesystem::path& root, bool recursive, bool hidden,
                         Done done) {
    cancel();
    stop_ = core::CancelToken{};
    running_ = true;
    // Leave capacity for visible browsing work even on small application pools.
    const auto workers =
        std::min(std::size_t{4}, std::max(std::size_t{1}, pool_.thread_count() - 1));
    job_ = pool_.submit(
        core::Priority::nearby,
        [root, recursive, hidden, workers, pool = &pool_,
         stop = stop_](const core::CancelToken& delivery) {
            return std::make_shared<const CodeReport>(
                scan_code(root, {.recursive = recursive, .hidden = hidden, .workers = workers},
                          stop, delivery, pool));
        },
        [this, done = std::move(done)](auto report) {
            running_ = false;
            if (done)
                done(std::move(report));
        });
}

std::string code_status(const CodeReport& report) {
    if (report.error == CodeError::invalid_root)
        return std::string{i18n::tr("Folder is unavailable")};
    if (report.error == CodeError::remote)
        return std::string{i18n::tr("Network folders are not scanned")};
    if (report.error == CodeError::failed)
        return std::string{i18n::tr("Source analysis failed")};
    if (!report.complete()) {
        std::string reasons;
        for (const auto reason :
             {CodeIssue::unreadable, CodeIssue::changed, CodeIssue::binary, CodeIssue::encoding,
              CodeIssue::long_line, CodeIssue::limit, CodeIssue::stopped, CodeIssue::syntax}) {
            bool present = false;
            for (const auto& diagnostic : report.diagnostics)
                present |= diagnostic.reason == reason;
            if (!present)
                continue;
            if (!reasons.empty())
                reasons += ", ";
            switch (reason) {
                case CodeIssue::unreadable:
                    reasons += i18n::tr("unreadable files or folders");
                    break;
                case CodeIssue::changed:
                    reasons += i18n::tr("files changed during analysis");
                    break;
                case CodeIssue::binary:
                    reasons += i18n::tr("binary source files");
                    break;
                case CodeIssue::encoding:
                    reasons += i18n::tr("unsupported encoding");
                    break;
                case CodeIssue::long_line:
                    reasons += i18n::tr("line exceeds 1 MiB");
                    break;
                case CodeIssue::limit:
                    reasons += i18n::tr("scan limit reached");
                    break;
                case CodeIssue::syntax:
                    reasons += i18n::tr("unsupported source syntax");
                    break;
                case CodeIssue::stopped:
                    reasons += i18n::tr("stopped");
                    break;
            }
        }
        return i18n::trf("Partial source analysis · {} issues · {}", report.issues, reasons);
    }
    return i18n::trf("Scan complete · {} unsupported files · Refresh to check for changes",
                     report.unsupported);
}
}  // namespace rummage::platform
