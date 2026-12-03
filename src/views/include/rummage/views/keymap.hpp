#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "rummage/core/config.hpp"
#include "rummage/views/shortcuts.hpp"

namespace rummage::views {

enum class InputComponent { files, sidebar, preview, menu, picker, input, terminal, window };

struct InputContext {
    InputComponent component{InputComponent::files};
    std::uint16_t view{scope::kColumns};
    bool allow_global{false};
    bool picker{false};
    // Caller changes identity for a tab, pane, location or focus-owner transition.
    std::uint64_t identity{0};
    // A picker footer/control owns input without inheriting file-view bindings.
    bool local_only{false};
    bool operator==(const InputContext&) const = default;
};

struct KeyStroke {
    xkb_keysym_t symbol{XKB_KEY_NoSymbol};
    ui::Modifiers modifiers{};
    bool operator==(const KeyStroke&) const = default;
};

enum class BindingSource { preset, legacy, custom };

struct CompiledBinding {
    core::BindingSpec spec;
    std::vector<KeyStroke> sequence;
    BindingSource source{BindingSource::preset};
    bool repeatable{false};
    // Compatibility bridge for existing handlers. Structured commands use invocation.
    Command legacy_command{Command::none};
    xkb_keysym_t view_symbol{XKB_KEY_NoSymbol};
    ui::Modifiers view_modifiers{};
    bool legacy_selection_modifiers{false};
};

struct KeymapNode {
    std::vector<std::pair<KeyStroke, std::size_t>> children;
    std::vector<std::size_t> bindings;
};

struct CompiledKeymap {
    std::uint64_t generation{0};
    std::string preset;
    std::vector<CompiledBinding> bindings;
    std::vector<core::BindingSpec> disabled;
    // One tree per context; indices are local to each tree.
    std::map<std::string, std::vector<KeymapNode>> contexts;
};

struct KeymapCompilation {
    std::shared_ptr<const CompiledKeymap> keymap;
    std::vector<std::string> errors;
};

[[nodiscard]] KeymapCompilation compile_keymap(const core::Config& config);
// Atomic publication of both compatibility metadata and the compiled snapshot.
[[nodiscard]] std::vector<std::string> configure_keymap(const core::Config& config,
                                                        bool apply = true);
[[nodiscard]] std::shared_ptr<const CompiledKeymap> active_keymap();
[[nodiscard]] std::optional<KeyStroke> parse_key_stroke(std::string_view chord);
[[nodiscard]] std::string format_key_stroke(const KeyStroke& stroke);
[[nodiscard]] std::string format_key_sequence(const std::vector<std::string>& sequence);
[[nodiscard]] bool binding_active(const CompiledBinding& binding, const InputContext& context);

struct BindingContinuation {
    std::string id;
    std::string keys;
    std::string description;
};

enum class ResolveKind { unmatched, consumed, pending, invocation };

struct ResolveResult {
    ResolveKind kind{ResolveKind::unmatched};
    std::optional<core::CommandInvocation> invocation;
    std::optional<CompiledBinding> binding;
    std::vector<BindingContinuation> continuations;
};

class InputResolver {
public:
    using Clock = std::chrono::steady_clock;
    [[nodiscard]] ResolveResult resolve(std::shared_ptr<const CompiledKeymap> keymap,
                                        const ui::KeyEvent& event, const InputContext& context,
                                        Clock::time_point now = Clock::now());
    void cancel();

    [[nodiscard]] bool pending() const { return !prefix_.empty(); }

    [[nodiscard]] std::vector<BindingContinuation> continuations() const;
    [[nodiscard]] bool help_visible(Clock::time_point now = Clock::now()) const;

private:
    std::shared_ptr<const CompiledKeymap> keymap_;
    InputContext context_;
    std::vector<KeyStroke> prefix_;
    std::vector<std::size_t> candidates_;
    Clock::time_point pending_since_{};
};

}  // namespace rummage::views
