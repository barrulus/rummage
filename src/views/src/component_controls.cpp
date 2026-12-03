#include "rummage/views/component_controls.hpp"

#include <array>
#include <string_view>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace rummage::views {
namespace {

struct Control {
    std::string_view command;
    std::string_view chord;
};

constexpr std::array kNavigation{
    Control{"move_up", "Up"},       Control{"move_down", "Down"},      Control{"move_left", "Left"},
    Control{"move_right", "Right"}, Control{"first_entry", "Home"},    Control{"last_entry", "End"},
    Control{"page_up", "Page_Up"},  Control{"page_down", "Page_Down"}, Control{"cancel", "Escape"}};
constexpr std::array kInput{Control{"move_left", "Left"},
                            Control{"move_right", "Right"},
                            Control{"first_entry", "Home"},
                            Control{"last_entry", "End"},
                            Control{"first_entry", "Up"},
                            Control{"last_entry", "Down"},
                            Control{"input_word_left", "Ctrl+Left"},
                            Control{"input_word_right", "Ctrl+Right"},
                            Control{"input_select_left", "Shift+Left"},
                            Control{"input_select_right", "Shift+Right"},
                            Control{"input_select_word_left", "Ctrl+Shift+Left"},
                            Control{"input_select_word_right", "Ctrl+Shift+Right"},
                            Control{"input_select_start", "Shift+Home"},
                            Control{"input_select_end", "Shift+End"},
                            Control{"input_select_start", "Shift+Up"},
                            Control{"input_select_end", "Shift+Down"},
                            Control{"input_delete_backward", "BackSpace"},
                            Control{"input_delete_forward", "Delete"},
                            Control{"input_delete_word_backward", "Ctrl+BackSpace"},
                            Control{"input_delete_word_forward", "Ctrl+Delete"},
                            Control{"select_all", "Ctrl+a"},
                            Control{"copy", "Ctrl+c"},
                            Control{"cut", "Ctrl+x"},
                            Control{"paste", "Ctrl+v"},
                            Control{"undo", "Ctrl+z"},
                            Control{"redo", "Ctrl+Shift+z"},
                            Control{"accept", "Return"},
                            Control{"accept", "KP_Enter"},
                            Control{"cancel", "Escape"},
                            Control{"focus_next", "Tab"},
                            Control{"focus_previous", "Shift+Tab"}};
constexpr std::array kPreview{Control{"zoom_in", "plus"},
                              Control{"zoom_in", "Shift+plus"},
                              Control{"zoom_in", "equal"},
                              Control{"zoom_out", "minus"},
                              Control{"zoom_reset", "0"},
                              Control{"preview_toggle_playback", "p"},
                              Control{"preview_seek_backward", "j"},
                              Control{"preview_seek_forward", "l"},
                              Control{"preview_toggle_markdown", "m"},
                              Control{"preview_toggle_details", "i"},
                              Control{"select_all", "Ctrl+a"},
                              Control{"copy", "Ctrl+c"},
                              Control{"cancel", "space"}};
constexpr std::array kPicker{Control{"accept", "Ctrl+Return"}, Control{"accept", "Ctrl+KP_Enter"},
                             Control{"cancel", "Escape"}, Control{"focus_next", "Tab"},
                             Control{"focus_previous", "Shift+Tab"}};

std::string_view context_name(InputComponent component) {
    switch (component) {
        case InputComponent::menu:
            return "menu";
        case InputComponent::input:
            return "input";
        case InputComponent::preview:
            return "preview";
        case InputComponent::picker:
            return "picker";
        default:
            return {};
    }
}

std::optional<std::string_view> owner_chord(InputComponent component, std::string_view command) {
    const auto find = [command](const auto& controls) -> std::optional<std::string_view> {
        for (const auto& control : controls)
            if (control.command == command)
                return control.chord;
        return std::nullopt;
    };
    if (component == InputComponent::input) {
        if (const auto chord = find(kInput))
            return chord;
        return find(kNavigation);
    }
    if (component == InputComponent::picker)
        return find(kPicker);
    if (component == InputComponent::menu || component == InputComponent::preview) {
        if (const auto chord = find(kNavigation))
            return chord;
        if (component == InputComponent::menu && command == "accept")
            return "Return";
        if (component == InputComponent::preview)
            return find(kPreview);
    }
    return std::nullopt;
}
}  // namespace

std::optional<ui::KeyEvent> component_key_event(InputComponent component,
                                                const core::CommandInvocation& invocation,
                                                const ui::KeyEvent& original) {
    if (original.input_edit)
        return original;
    const auto chord = owner_chord(component, invocation.command);
    if (!chord)
        return std::nullopt;
    const auto stroke = parse_key_stroke(*chord);
    if (!stroke)
        return std::nullopt;
    auto event = original;
    event.keysym = stroke->symbol;
    event.modifiers = stroke->modifiers;
    event.text.clear();
    // Several owner keys are aliases only in a particular widget (Up/Home in a
    // single-line input, for example). Keep the exact inherited owner key so the
    // enclosing palette can still interpret Up as result navigation.
    const KeyStroke original_stroke{
        xkb_keysym_to_lower(original.keysym == XKB_KEY_ISO_Left_Tab ? XKB_KEY_Tab
                                                                    : original.keysym),
        original.modifiers};
    static const auto defaults = component_default_bindings();
    for (const auto& binding : defaults)
        if (binding.context == context_name(component) &&
            binding.invocation.command == invocation.command &&
            parse_key_stroke(binding.keys.front()) == original_stroke) {
            event.keysym = original.keysym;
            break;
        }
    return event;
}

std::vector<core::BindingSpec> component_default_bindings() {
    std::vector<core::BindingSpec> result;
    const auto append = [&](std::string_view context, const auto& controls) {
        for (const auto& control : controls) {
            core::BindingSpec spec;
            spec.id = std::string{context} + "." + std::string{control.command} + "." +
                      std::string{control.chord};
            spec.context = context;
            spec.keys = {std::string{control.chord}};
            spec.invocation.command = control.command;
            result.push_back(std::move(spec));
        }
    };
    append("menu", kNavigation);
    append("menu", std::array{Control{"accept", "Return"}, Control{"accept", "KP_Enter"}});
    append("input", kInput);
    append("preview", kNavigation);
    append("preview", kPreview);
    append("picker", kPicker);
    return result;
}

bool managed_component_key(InputComponent component, const ui::KeyEvent& event) {
    if (event.input_edit)
        return false;
    const auto context = context_name(component);
    if (context.empty())
        return false;
    const KeyStroke stroke{
        xkb_keysym_to_lower(event.keysym == XKB_KEY_ISO_Left_Tab ? XKB_KEY_Tab : event.keysym),
        event.modifiers};
    static const auto defaults = component_default_bindings();
    for (const auto& binding : defaults)
        if (binding.context == context && parse_key_stroke(binding.keys.front()) == stroke)
            return true;
    return false;
}
}  // namespace rummage::views
