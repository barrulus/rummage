#pragma once

#include <optional>
#include <vector>

#include "rummage/views/keymap.hpp"

namespace rummage::views {

// Semantic controls interpreted by the focused owner. No file operation is run here.
[[nodiscard]] std::optional<ui::KeyEvent> component_key_event(
    InputComponent component, const core::CommandInvocation& invocation,
    const ui::KeyEvent& original);
[[nodiscard]] std::vector<core::BindingSpec> component_default_bindings();
// When a managed default is disabled, do not fall through to a widget's fixed-key fallback.
// Printable text and composition that are not managed controls continue to the text owner.
[[nodiscard]] bool managed_component_key(InputComponent component, const ui::KeyEvent& event);

}  // namespace rummage::views
