#pragma once

#include <cstdint>

namespace rummage::source {
struct Counts {
    std::uint64_t code{0}, comments{0}, blanks{0};

    [[nodiscard]] std::uint64_t lines() const { return code + comments + blanks; }

    bool operator==(const Counts&) const = default;
};

}  // namespace rummage::source
