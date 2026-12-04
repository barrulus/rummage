#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "rummage/views/folder.hpp"

namespace rummage::views {

// A command describes intent; each view supplies its visible rows and geometry.
struct NavigationRequest {
    enum class Direction : std::uint8_t { up, down, left, right, next, previous };
    enum class Amount : std::uint8_t { item, page, half_page };
    enum class Target : std::uint8_t {
        relative,
        first,
        last,
        viewport_top,
        viewport_middle,
        viewport_bottom
    };
    Direction direction{Direction::down};
    Amount amount{Amount::item};
    Target target{Target::relative};
    std::size_t count{1};
    SelectMode selection{SelectMode::replace};
};

// Fully visible rows are preferred. A viewport shorter than one row still has one target.
// Padding is removed by the caller; partially visible first/last rows do not skew H/M/L.
inline std::size_t viewport_row(NavigationRequest::Target target, float offset, float height,
                                float row_height, std::size_t count) {
    if (count == 0 || row_height <= 0)
        return 0;
    const float start = std::max(0.0F, offset);
    auto first = static_cast<std::size_t>(std::ceil(start / row_height));
    const auto end =
        static_cast<std::size_t>(std::floor(std::max(start, offset + height) / row_height));
    auto last = end > first ? end - 1 : first;
    if (end <= first) {
        // With no complete row, use the partial rows actually touching the viewport.
        first = static_cast<std::size_t>(std::floor(start / row_height));
        const auto touched_end =
            static_cast<std::size_t>(std::ceil(std::max(start, offset + height) / row_height));
        last = touched_end > first ? touched_end - 1 : first;
    }
    first = std::min(count - 1, first);
    last = std::max(first, std::min(count - 1, last));
    if (target == NavigationRequest::Target::viewport_bottom)
        return last;
    if (target == NavigationRequest::Target::viewport_middle)
        return first + (last - first) / 2;
    return first;
}

inline std::ptrdiff_t navigation_distance(const NavigationRequest& request, float height,
                                          float row_height) {
    const auto visible =
        static_cast<std::ptrdiff_t>(std::max(0.0F, height) / std::max(1.0F, row_height));
    std::ptrdiff_t amount = 1;
    if (request.amount == NavigationRequest::Amount::page)
        amount = std::max<std::ptrdiff_t>(1, visible - 1);
    else if (request.amount == NavigationRequest::Amount::half_page)
        amount = std::max<std::ptrdiff_t>(1, visible / 2);
    amount *= static_cast<std::ptrdiff_t>(std::clamp<std::size_t>(request.count, 1, 10000));
    return request.direction == NavigationRequest::Direction::up ||
                   request.direction == NavigationRequest::Direction::left ||
                   request.direction == NavigationRequest::Direction::previous
               ? -amount
               : amount;
}

}  // namespace rummage::views
