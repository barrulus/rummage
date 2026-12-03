#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "rummage/core/keymap.hpp"
#include "rummage/views/navigation.hpp"
#include "rummage/views/shortcuts.hpp"

namespace rummage::views {

struct CommandDescriptor {
    std::string_view id;
    std::string_view label;
    Command legacy_command{Command::none};
    bool repeat{false};
    bool picker_allowed{true};
};

struct CommandAvailability {
    bool enabled{true};
    std::string reason;
};

[[nodiscard]] std::span<const CommandDescriptor> command_catalogue();
[[nodiscard]] const CommandDescriptor* command_descriptor(std::string_view id);
[[nodiscard]] std::vector<std::string> validate_invocation(
    const core::CommandInvocation& invocation);
[[nodiscard]] std::optional<NavigationRequest> navigation_request(
    const core::CommandInvocation& invocation);
[[nodiscard]] bool command_allows_picker(Command command);
[[nodiscard]] bool command_repeats(Command command);
[[nodiscard]] bool command_requires_panes(Command command);
[[nodiscard]] bool command_scrolls_preview(Command command);

}  // namespace rummage::views
