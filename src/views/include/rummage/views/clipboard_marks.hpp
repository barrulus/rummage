#pragma once

#include <filesystem>
#include <string>
#include <unordered_set>

#include "rummage/fs/entry.hpp"

namespace rummage::views {

enum class ClipboardOperation { none, copy, cut };

// Clipboard sources stay marked independently of the current selection and view.
struct ClipboardMarks {
    std::filesystem::path directory;
    std::unordered_set<std::string> names;
    bool cut{false};
    std::unordered_set<std::filesystem::path> paths{};  // sources from search/recent collections

    [[nodiscard]] bool empty() const { return names.empty() && paths.empty(); }

    bool operator==(const ClipboardMarks&) const = default;

    [[nodiscard]] ClipboardOperation operation(const std::filesystem::path& folder,
                                               const fs::Entry& entry) const {
        if (empty())
            return ClipboardOperation::none;
        const bool listed = entry.location.empty()
                                ? folder == directory && names.contains(entry.key())
                                : entry.location.parent_path() == directory &&
                                      names.contains(entry.location.filename().string());
        const bool collected =
            !paths.empty() &&
            paths.contains(entry.location.empty() ? folder / entry.name : entry.location);
        return listed || collected ? (cut ? ClipboardOperation::cut : ClipboardOperation::copy)
                                   : ClipboardOperation::none;
    }
};

}  // namespace rummage::views
