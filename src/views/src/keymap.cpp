#include "rummage/views/keymap.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <format>
#include <set>
#include <string_view>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "rummage/core/i18n.hpp"
#include "rummage/views/commands.hpp"
#include "rummage/views/component_controls.hpp"

namespace rummage::views {
namespace {

std::shared_ptr<const CompiledKeymap> published;
std::atomic<std::uint64_t> next_generation{1};

xkb_keysym_t normalize_symbol(xkb_keysym_t symbol) {
    if (symbol == XKB_KEY_ISO_Left_Tab)
        return XKB_KEY_Tab;
    return xkb_keysym_to_lower(symbol);
}

std::optional<std::uint32_t> single_scalar(std::string_view text) {
    if (text.empty())
        return std::nullopt;
    const auto first = static_cast<unsigned char>(text.front());
    const std::size_t length = first < 0x80                     ? 1
                               : first >= 0xc2 && first <= 0xdf ? 2
                               : first >= 0xe0 && first <= 0xef ? 3
                               : first >= 0xf0 && first <= 0xf4 ? 4
                                                                : 0;
    if (length == 0 || text.size() != length)
        return std::nullopt;
    std::uint32_t value = first & (length == 1   ? 0x7fU
                                   : length == 2 ? 0x1fU
                                   : length == 3 ? 0x0fU
                                                 : 0x07U);
    for (std::size_t i = 1; i < length; ++i) {
        const auto byte = static_cast<unsigned char>(text[i]);
        if ((byte & 0xc0U) != 0x80U)
            return std::nullopt;
        value = (value << 6U) | (byte & 0x3fU);
    }
    if ((length == 2 && value < 0x80U) || (length == 3 && value < 0x800U) ||
        (length == 4 && value < 0x10000U) || value > 0x10ffffU ||
        (value >= 0xd800U && value <= 0xdfffU))
        return std::nullopt;
    return value;
}

std::string argument(const core::CommandInvocation& invocation, const char* name) {
    const auto found = invocation.args.find(name);
    if (found != invocation.args.end()) {
        if (const auto* text = std::get_if<std::string>(&found->second))
            return *text;
    }
    return {};
}

bool known_context(std::string_view context) {
    constexpr std::array names{"files", "columns", "grid",  "details",  "sidebar", "preview",
                               "menu",  "picker",  "input", "terminal", "window"};
    return std::ranges::find(names, context) != names.end();
}

bool command_in_context(const core::BindingSpec& binding) {
    const auto& context = binding.context;
    const auto& command = binding.invocation.command;
    if (command == "chain") {
        if (context != "files" && context != "columns" && context != "grid" &&
            context != "details" && context != "picker")
            return false;
        return std::ranges::all_of(binding.invocation.steps, [&](const auto& step) {
            auto child = binding;
            child.invocation = step;
            return command_in_context(child);
        });
    }
    if (context == "window")
        return command == "quit";
    if (context == "input" || context == "menu")
        return component_key_event(
                   context == "input" ? InputComponent::input : InputComponent::menu,
                   binding.invocation, {})
            .has_value();
    if (context == "terminal")
        return command == "focus_terminal" || command == "toggle_terminal";
    if (command == "rename_bookmark" || command == "bookmark_up" || command == "bookmark_down")
        return context == "sidebar";
    if (context == "sidebar") {
        if (navigation_request(binding.invocation))
            return true;
        constexpr std::array supported{"open_selected",
                                       "open_selected_tab",
                                       "open_other_pane",
                                       "open_terminal",
                                       "copy_path",
                                       "properties",
                                       "columns_view",
                                       "grid_view",
                                       "details_view",
                                       "toggle_info",
                                       "toggle_sidebar",
                                       "toggle_hidden",
                                       "toggle_thumbnails",
                                       "toggle_extensions",
                                       "show_shortcuts",
                                       "show_settings",
                                       "focus_sidebar",
                                       "focus_files",
                                       "focus_places",
                                       "focus_first_pane",
                                       "focus_second_pane",
                                       "switch_pane",
                                       "toggle_split",
                                       "swap_panes",
                                       "orient_panes",
                                       "edit_path",
                                       "go_to",
                                       "back",
                                       "forward",
                                       "new_window",
                                       "new_tab",
                                       "close_tab",
                                       "reopen_tab",
                                       "next_tab",
                                       "previous_tab",
                                       "select_tab",
                                       "command_palette",
                                       "find_files",
                                       "filter_names",
                                       "toggle_terminal",
                                       "focus_terminal",
                                       "stop_transfer",
                                       "quit",
                                       "cancel",
                                       "sort",
                                       "zoom_in",
                                       "zoom_out",
                                       "zoom_reset"};
        return std::ranges::find(supported, command) != supported.end();
    }
    if (command.starts_with("input_"))
        return false;
    if (command.starts_with("preview_"))
        return context == "preview";
    if (command == "accept" || command == "focus_next" || command == "focus_previous")
        return context == "picker" &&
               component_key_event(InputComponent::picker, binding.invocation, {}).has_value();
    return true;
}

bool file_context(std::string_view context) {
    return context == "files" || context == "columns" || context == "grid" ||
           context == "details" || context == "picker";
}

bool contexts_overlap(std::string_view a, std::string_view b) {
    if (a == b || a == "window" || b == "window")
        return true;
    if (a == "files")
        return file_context(b);
    if (b == "files")
        return file_context(a);
    return (a == "picker" && file_context(b)) || (b == "picker" && file_context(a));
}

int context_priority(std::string_view context) {
    if (context == "window")
        return 0;
    if (context == "files")
        return 1;
    if (context == "picker")
        return 3;
    return 2;
}

std::vector<std::string> legacy_contexts(std::uint16_t scopes) {
    std::vector<std::string> contexts;
    if ((scopes & scope::kViews) == scope::kViews) {
        contexts.emplace_back("files");
    } else {
        if ((scopes & scope::kColumns) != 0)
            contexts.emplace_back("columns");
        if ((scopes & scope::kGrid) != 0)
            contexts.emplace_back("grid");
        if ((scopes & scope::kDetails) != 0)
            contexts.emplace_back("details");
    }
    if ((scopes & scope::kSidebar) != 0)
        contexts.emplace_back("sidebar");
    if ((scopes & scope::kQuickLook) != 0)
        contexts.emplace_back("preview");
    if ((scopes & scope::kWindow) != 0)
        contexts.emplace_back("window");
    // Editors and dialogs already own text/acceptance input. Their fixed help rows
    // must never enter the browsing fallback map.
    return contexts;
}

std::string legacy_target(const Shortcut& entry) {
    if (!entry.folder_path.empty())
        return std::string{entry.action_id};
    if (!entry.action_id.empty())
        return "action:" + std::string{entry.action_id};
    if (!entry.binding_id.empty())
        return std::string{entry.binding_id};
    if (entry.command != Command::none) {
        for (const auto& descriptor : command_catalogue()) {
            if (descriptor.legacy_command == entry.command)
                return std::string{descriptor.id};
        }
    }
    return {};
}

std::string fixed_target(const Shortcut& entry, xkb_keysym_t symbol) {
    if (entry.scope == scope::kSidebar) {
        if (symbol == XKB_KEY_F2 && entry.modifiers == ui::Modifiers{})
            return "rename_bookmark";
        if (symbol == XKB_KEY_Up && entry.modifiers == ui::Modifiers{.alt = true})
            return "bookmark_up";
        if (symbol == XKB_KEY_Down && entry.modifiers == ui::Modifiers{.alt = true})
            return "bookmark_down";
    }
    if ((entry.scope & scope::kWindow) != 0 && symbol == XKB_KEY_q)
        return "quit";
    if ((entry.scope & scope::kViews) != 0 && symbol == XKB_KEY_Escape)
        return "cancel";
    if ((entry.scope & scope::kViews) != 0 && entry.modifiers.ctrl) {
        if (symbol == XKB_KEY_plus || symbol == XKB_KEY_equal || symbol == XKB_KEY_KP_Add)
            return "zoom_in";
        if (symbol == XKB_KEY_minus || symbol == XKB_KEY_KP_Subtract)
            return "zoom_out";
        if (symbol == XKB_KEY_0 || symbol == XKB_KEY_KP_0)
            return "zoom_reset";
    }
    return "_legacy";
}

bool legacy_overridden(const std::map<std::string, std::string>& overrides,
                       std::string_view target) {
    if (overrides.contains(std::string{target}))
        return true;
    if (target.starts_with("action:"))
        return overrides.contains(std::string{target.substr(7)});
    return false;
}

core::CommandInvocation legacy_invocation(const Shortcut& entry, std::string_view target,
                                          const KeyStroke& stroke) {
    core::CommandInvocation invocation{.command = std::string{target}, .args = {}};
    if (!entry.folder_path.empty()) {
        invocation.command = "go_to";
        invocation.args["path"] = std::string{entry.folder_path};
    } else if (!entry.action_id.empty()) {
        invocation.command = "action";
        invocation.args["id"] = std::string{entry.action_id};
    } else if (entry.movement) {
        invocation.command = "move";
        invocation.args["selection"] = std::string{stroke.modifiers.shift  ? "extend"
                                                   : stroke.modifiers.ctrl ? "keep"
                                                                           : "replace"};
        const auto symbol = entry.view_symbol;
        invocation.args["direction"] =
            std::string{symbol == XKB_KEY_Up || symbol == XKB_KEY_Page_Up ? "up"
                        : symbol == XKB_KEY_Left                          ? "left"
                        : symbol == XKB_KEY_Right                         ? "right"
                                                                          : "down"};
        if (symbol == XKB_KEY_Page_Up || symbol == XKB_KEY_Page_Down)
            invocation.args["amount"] = std::string{"page"};
        if (symbol == XKB_KEY_Home || symbol == XKB_KEY_End)
            invocation.args["target"] = std::string{symbol == XKB_KEY_Home ? "first" : "last"};
    } else if (entry.command == Command::select_tab) {
        const auto symbol = stroke.symbol;
        const auto index = symbol >= XKB_KEY_KP_1 && symbol <= XKB_KEY_KP_9
                               ? symbol - XKB_KEY_KP_1 + 1
                               : symbol - XKB_KEY_1 + 1;
        invocation.args["index"] = static_cast<std::int64_t>(index);
    }
    return invocation;
}

std::vector<CompiledBinding> adapt_legacy(const LegacyShortcuts& legacy,
                                          const core::Config& config) {
    std::vector<CompiledBinding> result;
    for (const auto& entry : legacy.entries) {
        for (const auto symbol : entry.keysyms) {
            if (symbol == XKB_KEY_NoSymbol)
                continue;
            const auto normalized = normalize_symbol(symbol);
            auto target = legacy_target(entry);
            if (target.empty())
                target = fixed_target(entry, normalized);
            for (unsigned int variant = 0; variant < (entry.movement    ? 4U
                                                      : entry.any_shift ? 2U
                                                                        : 1U);
                 ++variant) {
                KeyStroke stroke{normalized, entry.modifiers};
                if (entry.movement) {
                    stroke.modifiers.ctrl = (variant & 2U) != 0;
                    stroke.modifiers.shift = (variant & 1U) != 0;
                } else if (entry.any_shift) {
                    stroke.modifiers.shift = variant != 0;
                }
                const auto chord = format_key_stroke(stroke);
                auto contexts = legacy_contexts(entry.scope);
                if (entry.command == Command::toggle_terminal ||
                    entry.command == Command::focus_terminal)
                    contexts.emplace_back("terminal");
                for (const auto& context : contexts) {
                    const auto duplicate = std::ranges::find_if(result, [&](const auto& binding) {
                        return binding.spec.context == context && binding.sequence.size() == 1 &&
                               binding.sequence.front() == stroke;
                    });
                    // Some existing help rows describe the same physical shortcut twice.
                    // The command-bearing row is first, matching historical dispatch order.
                    if (duplicate != result.end()) {
                        // Sidebar bookmark controls historically precede browser commands
                        // (notably Alt+Down also listed as Open in Grid/Details).
                        const bool owner_control =
                            context == "sidebar" &&
                            (target == "rename_bookmark" || target == "bookmark_up" ||
                             target == "bookmark_down");
                        if (owner_control)
                            result.erase(duplicate);
                        else
                            continue;
                    }
                    CompiledBinding binding;
                    binding.spec.id = context + "." + target + "." + chord;
                    binding.spec.context = context;
                    binding.spec.keys = {chord};
                    if (const auto display = parse_key_stroke(entry.keys);
                        display && *display == stroke)
                        binding.spec.keys = {std::string{entry.keys}};
                    binding.spec.description = entry.action;
                    binding.spec.invocation = legacy_invocation(entry, target, stroke);
                    binding.source = legacy_overridden(config.keybindings, target)
                                         ? BindingSource::legacy
                                         : BindingSource::preset;
                    binding.spec.source = binding.source == BindingSource::legacy
                                              ? "keybindings." + target
                                              : "preset.desktop";
                    binding.sequence = {stroke};
                    binding.legacy_command = entry.command;
                    binding.view_symbol =
                        entry.view_symbol == XKB_KEY_NoSymbol ? symbol : entry.view_symbol;
                    binding.view_modifiers = entry.movement
                                                 ? ui::Modifiers{.ctrl = stroke.modifiers.ctrl,
                                                                 .shift = stroke.modifiers.shift}
                                                 : entry.modifiers;
                    // Selection bindings translate to their stable default event.
                    if (const auto defaults = default_shortcut(target);
                        defaults && !entry.movement) {
                        binding.view_symbol = defaults->keysyms.front();
                        binding.view_modifiers = defaults->modifiers;
                    }
                    binding.legacy_selection_modifiers = entry.movement;
                    const auto* descriptor = command_descriptor(binding.spec.invocation.command);
                    binding.repeatable = entry.movement || (descriptor && descriptor->repeat);
                    if (target == "_legacy")
                        binding.repeatable =
                            normalized == XKB_KEY_Up || normalized == XKB_KEY_Down ||
                            normalized == XKB_KEY_Left || normalized == XKB_KEY_Right ||
                            normalized == XKB_KEY_Page_Up || normalized == XKB_KEY_Page_Down ||
                            normalized == XKB_KEY_Home || normalized == XKB_KEY_End;
                    result.push_back(std::move(binding));
                }
            }
        }
    }
    return result;
}

std::string invocation_description(const core::CommandInvocation& invocation) {
    const auto kind = argument(invocation, "kind");
    if (invocation.command == "copy_value") {
        const auto label = kind == "url"             ? i18n::mark("Copy file URLs")
                           : kind == "directory_url" ? i18n::mark("Copy directory URL")
                           : kind == "directory"     ? i18n::mark("Copy the folder's path")
                           : kind == "name"          ? i18n::mark("Copy name")
                           : kind == "stem"          ? i18n::mark("Copy filename without extension")
                                                     : i18n::mark("Copy Location");
        return std::string{i18n::tr(label)};
    }
    if (invocation.command == "paste_link")
        return std::string{i18n::tr(kind == "relative" ? i18n::mark("Paste Relative Links")
                                    : kind == "hard"   ? i18n::mark("Paste Hard Links")
                                                       : i18n::mark("Paste Absolute Links"))};
    if (invocation.command == "create_link")
        return std::string{i18n::tr(kind == "relative" ? i18n::mark("Create Relative Link")
                                    : kind == "hard"   ? i18n::mark("Create Hard Link")
                                                       : i18n::mark("Create Absolute Link"))};
    const auto* descriptor = command_descriptor(invocation.command);
    return descriptor ? std::string{i18n::tr(descriptor->label)} : invocation.command;
}

void add_yazi(std::vector<CompiledBinding>& bindings, const core::Config& config) {
    const auto add = [&](std::string id, std::vector<std::string> keys,
                         core::CommandInvocation invocation, std::string_view legacy_name = {}) {
        if (legacy_overridden(config.keybindings,
                              legacy_name.empty() ? invocation.command : legacy_name))
            return;
        CompiledBinding binding;
        binding.spec.id = "yazi." + id;
        binding.spec.context = "files";
        binding.spec.keys = std::move(keys);
        binding.spec.invocation = std::move(invocation);
        binding.spec.source = "preset.yazi";
        const auto* descriptor = command_descriptor(binding.spec.invocation.command);
        if (descriptor) {
            binding.spec.description = descriptor->label;
            binding.repeatable = descriptor->repeat;
            binding.legacy_command = descriptor->legacy_command;
        }
        if (const auto* specific = command_descriptor(id))
            binding.spec.description = specific->label;
        else if (id == "half_page_down")
            binding.spec.description = i18n::mark("Move down half a page");
        else if (id == "half_page_up")
            binding.spec.description = i18n::mark("Move up half a page");
        else if (id == "viewport_top")
            binding.spec.description = i18n::mark("Move to the top of the viewport");
        else if (id == "viewport_middle")
            binding.spec.description = i18n::mark("Move to the middle of the viewport");
        else if (id == "viewport_bottom")
            binding.spec.description = i18n::mark("Move to the bottom of the viewport");
        else if (id == "home")
            binding.spec.description = i18n::trf("Go to {}", "~");
        else if (id == "downloads")
            binding.spec.description = i18n::trf("Go to {}", "~/Downloads");
        else if (id == "sort_name")
            binding.spec.description = i18n::trf("Sort by {}", i18n::tr("Name"));
        else if (id == "sort_size")
            binding.spec.description = i18n::trf("Sort by {}", i18n::tr("Size"));
        else if (id == "sort_modified")
            binding.spec.description = i18n::trf("Sort by {}", i18n::tr("Modified"));
        else if (id == "sort_type")
            binding.spec.description = i18n::trf("Sort by {}", i18n::tr("Type"));
        if (binding.spec.invocation.command == "copy_value" ||
            binding.spec.invocation.command == "paste_link")
            binding.spec.description = invocation_description(binding.spec.invocation);
        for (const auto& key : binding.spec.keys) {
            if (const auto stroke = parse_key_stroke(key))
                binding.sequence.push_back(*stroke);
        }
        if (binding.sequence.size() != binding.spec.keys.size())
            return;
        // A preset may change inherited desktop keys. User assignments remain for
        // validation; an incompatible override is diagnosed rather than discarded.
        std::erase_if(bindings, [&](const auto& existing) {
            return existing.source == BindingSource::preset &&
                   existing.spec.source == "preset.desktop" &&
                   file_context(existing.spec.context) && !existing.sequence.empty() &&
                   existing.sequence.front() == binding.sequence.front();
        });
        bindings.push_back(std::move(binding));
    };
    const auto plain = [&](const char* key, const char* command) {
        add(command, {key}, {.command = command, .args = {}});
    };
    add("move_down", {"j"}, {"move", {{"direction", std::string{"next"}}}}, "move_down");
    add("move_up", {"k"}, {"move", {{"direction", std::string{"previous"}}}}, "move_up");
    add("up_arrow", {"Up"}, {"move", {{"direction", std::string{"previous"}}}});
    add("down_arrow", {"Down"}, {"move", {{"direction", std::string{"next"}}}});
    plain("h", "parent_folder");
    add("enter_directory", {"l"}, {"enter_directory", {{"hovered", true}}});
    add("parent_arrow", {"Left"}, {"parent_folder", {}});
    add("enter_arrow", {"Right"}, {"enter_directory", {{"hovered", true}}});
    plain("Shift+h", "back");
    plain("Shift+l", "forward");
    plain("q", "quit");
    add("quit_without_cwd", {"Shift+q"}, {"quit", {}});
    plain("Ctrl+c", "close_tab_or_quit");
    plain("Escape", "clear_selection");
    add("escape_alias", {"Ctrl+bracketleft"}, {"clear_selection", {}});
    plain("o", "open_selected");
    plain("Shift+o", "open_with");
    add("open_with_enter", {"Shift+Return"}, {"open_with", {}});
    plain("Tab", "quick_look");
    plain("y", "copy");
    plain("x", "cut");
    plain("p", "paste");
    plain("Shift+y", "clear_yank");
    add("clear_cut", {"Shift+x"}, {"clear_yank", {}});
    add("link_absolute", {"minus"}, {"paste_link", {{"kind", std::string{"absolute"}}}});
    add("link_relative", {"Shift+underscore"}, {"paste_link", {{"kind", std::string{"relative"}}}});
    add("link_hard", {"Ctrl+minus"}, {"paste_link", {{"kind", std::string{"hard"}}}});
    plain("r", "rename");
    plain("d", "trash");
    plain("Shift+d", "erase");
    plain("a", "new_file");
    plain("Shift+a", "new_folder");
    plain("u", "undo");
    plain("/", "find_name");
    add("find_backwards", {"Shift+question"}, {"find_name", {{"backwards", true}}});
    plain("n", "find_next");
    plain("Shift+n", "find_previous");
    plain("f", "filter_names");
    plain("s", "find_files");
    plain("Shift+s", "find_content");
    plain("Ctrl+s", "cancel_search");
    plain("z", "fzf_navigate");
    plain("Shift+z", "zoxide_jump");
    plain("semicolon", "shell_command");
    plain("period", "toggle_hidden");
    plain("Shift+j", "scroll_preview_down");
    plain("Shift+k", "scroll_preview_up");
    plain("v", "visual_select");
    plain("Shift+v", "visual_deselect");
    add("toggle_selection_next", {"Space"},
        {.command = "chain",
         .args = {},
         .steps = {
             {"toggle_selection", {{"persistent", true}}},
             {"move", {{"direction", std::string{"next"}}, {"selection", std::string{"keep"}}}}}});
    add("select_all", {"Ctrl+a"}, {"select_all", {{"persistent", true}}});
    add("invert_selection", {"Ctrl+r"}, {"invert_selection", {{"persistent", true}}});
    add("new_tab", {"t", "t"}, {"new_tab", {}});
    for (std::int64_t i = 1; i <= 9; ++i)
        add("tab_" + std::to_string(i), {std::to_string(i)}, {"select_tab", {{"index", i}}});
    plain("[", "previous_tab");
    plain("]", "next_tab");
    add("first_entry", {"g", "g"}, {"move", {{"target", std::string{"first"}}}}, "first_entry");
    add("last_entry", {"Shift+g"}, {"move", {{"target", std::string{"last"}}}}, "last_entry");
    for (const auto& [id, key, direction, amount] :
         {std::tuple{"half_page_down", "Ctrl+d", "down", "half_page"},
          std::tuple{"half_page_up", "Ctrl+u", "up", "half_page"},
          std::tuple{"page_down", "Ctrl+f", "down", "page"},
          std::tuple{"page_up", "Ctrl+b", "up", "page"},
          std::tuple{"half_page_down_alt", "Shift+Page_Down", "down", "half_page"},
          std::tuple{"half_page_up_alt", "Shift+Page_Up", "up", "half_page"}})
        add(id, {key},
            {"move", {{"direction", std::string{direction}}, {"amount", std::string{amount}}}});
    add("viewport_middle", {"Shift+m"}, {"move", {{"target", std::string{"viewport_middle"}}}});
    add("home", {"g", "h"}, {"go_to", {{"path", std::string{"~"}}}});
    add("config", {"g", "c"}, {"go_to", {{"path", std::string{"~/.config"}}}});
    add("downloads", {"g", "d"}, {"go_to", {{"path", std::string{"~/Downloads"}}}});
    add("location", {"g", "Space"}, {"go_to", {}});
    add("trash_location", {"g", "t"}, {"open_trash", {}});
    add("follow_link", {"g", "f"}, {"reveal_link_target", {}});
    for (const auto& [key, kind] : {std::pair{"c", "path"},
                                    {"Shift+c", "url"},
                                    {"d", "directory"},
                                    {"Shift+d", "directory_url"},
                                    {"f", "name"},
                                    {"n", "stem"}})
        add("copy_" + std::string{kind}, {"c", key}, {"copy_value", {{"kind", std::string{kind}}}});
    for (const auto& [key, sort] :
         {std::pair{"n", "name"}, {"s", "size"}, {"m", "modified"}, {"b", "created"}}) {
        add("sort_" + std::string{sort}, {"comma", key},
            {"sort", {{"key", std::string{sort}}, {"descending", false}}});
        add("sort_" + std::string{sort} + "_reverse", {"comma", "Shift+" + std::string{key}},
            {"sort", {{"key", std::string{sort}}, {"descending", true}}});
    }
    add("help", {"Shift+asciitilde"}, {"show_shortcuts", {}});
}

void add_vim_compatibility(std::vector<CompiledBinding>& bindings, const core::Config& config) {
    if (!config.keyboard.vim || config.keyboard.preset != "desktop")
        return;
    for (const auto& [key, direction] :
         {std::pair{"h", "left"}, {"j", "down"}, {"k", "up"}, {"l", "right"}}) {
        for (unsigned int variant = 0; variant < 4; ++variant) {
            CompiledBinding binding;
            binding.spec.id = std::format("vim.{}.{}", direction, variant);
            binding.spec.context = "files";
            binding.spec.source = "keyboard.vim";
            const KeyStroke stroke{static_cast<xkb_keysym_t>(key[0]),
                                   {.ctrl = (variant & 2U) != 0, .shift = (variant & 1U) != 0}};
            binding.spec.keys = {format_key_stroke(stroke)};
            binding.spec.invocation = {
                .command = "move",
                .args = {{"direction", std::string{direction}},
                         {"selection", std::string{stroke.modifiers.shift  ? "extend"
                                                   : stroke.modifiers.ctrl ? "keep"
                                                                           : "replace"}}}};
            binding.spec.description = "Vim navigation";
            binding.sequence = {stroke};
            binding.repeatable = true;
            // Historically Ctrl+J/K/L/etc command bindings win before Vim movement.
            const bool occupied = std::ranges::any_of(bindings, [&](const auto& existing) {
                return file_context(existing.spec.context) && existing.sequence.size() == 1 &&
                       existing.sequence.front() == stroke;
            });
            if (!occupied)
                bindings.push_back(std::move(binding));
        }
    }
}

void add_component_defaults(std::vector<CompiledBinding>& bindings) {
    for (auto spec : component_default_bindings()) {
        CompiledBinding binding;
        binding.spec = std::move(spec);
        binding.spec.source = "preset.components";
        const auto* descriptor = command_descriptor(binding.spec.invocation.command);
        if (!descriptor)
            continue;
        binding.spec.description = descriptor->label;
        binding.repeatable = descriptor->repeat;
        binding.legacy_command = descriptor->legacy_command;
        const auto stroke = parse_key_stroke(binding.spec.keys.front());
        if (!stroke)
            continue;
        binding.sequence = {*stroke};
        const auto same_key = [&](const auto& existing) {
            return existing.spec.context == binding.spec.context &&
                   existing.sequence == binding.sequence;
        };
        // Preserve a legacy user assignment already occupying this owner control.
        // The component defaults predate structured editing and are inherited.
        if (std::ranges::any_of(bindings, [&](const auto& existing) {
                return existing.source == BindingSource::legacy && same_key(existing);
            }))
            continue;
        std::erase_if(bindings, same_key);
        bindings.push_back(std::move(binding));
    }
}

std::string diagnostic_source(const core::BindingSpec& spec) {
    return (spec.source.empty() ? "bindings" : spec.source) + " [" + spec.id + "]";
}

bool prefix_of(const std::vector<KeyStroke>& prefix, const std::vector<KeyStroke>& sequence) {
    return prefix.size() <= sequence.size() &&
           std::equal(prefix.begin(), prefix.end(), sequence.begin());
}

void build_trees(CompiledKeymap& keymap) {
    for (std::size_t index = 0; index < keymap.bindings.size(); ++index) {
        const auto& binding = keymap.bindings[index];
        auto& tree = keymap.contexts[binding.spec.context];
        if (tree.empty())
            tree.emplace_back();
        std::size_t node = 0;
        for (const auto& stroke : binding.sequence) {
            const auto found = std::ranges::find_if(
                tree[node].children, [&](const auto& edge) { return edge.first == stroke; });
            if (found != tree[node].children.end()) {
                node = found->second;
            } else {
                const auto child = tree.size();
                tree[node].children.emplace_back(stroke, child);
                tree.emplace_back();
                node = child;
            }
        }
        tree[node].bindings.push_back(index);
    }
}

}  // namespace

std::optional<KeyStroke> parse_key_stroke(std::string_view chord) {
    if (chord.empty() || chord.size() > 128 || chord.find('\0') != std::string_view::npos)
        return std::nullopt;
    KeyStroke stroke;
    while (chord.size() > 1 && chord.find('+') != std::string_view::npos) {
        const auto split = chord.find('+');
        const auto modifier = chord.substr(0, split);
        bool* flag = nullptr;
        if (modifier == "Ctrl")
            flag = &stroke.modifiers.ctrl;
        if (modifier == "Alt")
            flag = &stroke.modifiers.alt;
        if (modifier == "Shift")
            flag = &stroke.modifiers.shift;
        if (modifier == "Super")
            flag = &stroke.modifiers.super;
        if (!flag || *flag)
            return std::nullopt;
        *flag = true;
        chord.remove_prefix(split + 1);
    }
    if (chord == "Enter")
        chord = "Return";
    if (chord == "Space")
        chord = "space";
    if (chord == "Backspace")
        chord = "BackSpace";
    if (chord == "PgUp")
        chord = "Page_Up";
    if (chord == "PgDn")
        chord = "Page_Down";
    if (chord == "Esc")
        chord = "Escape";
    auto symbol = xkb_keysym_from_name(std::string{chord}.c_str(), XKB_KEYSYM_NO_FLAGS);
    if (symbol == XKB_KEY_NoSymbol) {
        if (const auto scalar = single_scalar(chord))
            symbol = xkb_utf32_to_keysym(*scalar);
    }
    // Bare uppercase notation is deliberately not inherited from legacy parsing.
    // Caps Lock on an event does not alter the explicit Shift modifier contract.
    if (symbol == XKB_KEY_NoSymbol ||
        (!stroke.modifiers.shift && !stroke.modifiers.ctrl && !stroke.modifiers.alt &&
         !stroke.modifiers.super && xkb_keysym_to_lower(symbol) != symbol))
        return std::nullopt;
    stroke.symbol = normalize_symbol(symbol);
    return stroke;
}

std::string format_key_stroke(const KeyStroke& stroke) {
    std::string result;
    if (stroke.modifiers.ctrl)
        result += "Ctrl+";
    if (stroke.modifiers.alt)
        result += "Alt+";
    if (stroke.modifiers.shift)
        result += "Shift+";
    if (stroke.modifiers.super)
        result += "Super+";
    std::array<char, 128> name{};
    xkb_keysym_get_name(stroke.symbol, name.data(), name.size());
    result += name.data();
    return result;
}

std::string format_key_sequence(const std::vector<std::string>& sequence) {
    std::string result;
    for (const auto& key : sequence) {
        if (!result.empty())
            result += " ";
        result += key;
    }
    return result;
}

bool binding_active(const CompiledBinding& binding, const InputContext& context) {
    const auto& name = binding.spec.context;
    if (name == "window")
        return context.allow_global || context.component == InputComponent::window;
    switch (context.component) {
        case InputComponent::files:
        case InputComponent::picker:
            if (name == "picker")
                return context.picker || context.component == InputComponent::picker;
            if (context.local_only)
                return false;
            if (name == "files")
                return true;
            if (name == "columns")
                return (context.view & scope::kColumns) != 0;
            if (name == "grid")
                return (context.view & scope::kGrid) != 0;
            if (name == "details")
                return (context.view & scope::kDetails) != 0;
            return false;
        case InputComponent::sidebar:
            return name == "sidebar";
        case InputComponent::preview:
            return name == "preview";
        case InputComponent::menu:
            return name == "menu";
        case InputComponent::input:
            return name == "input";
        case InputComponent::terminal:
            return name == "terminal";
        case InputComponent::window:
            return false;
    }
    return false;
}

KeymapCompilation compile_keymap(const core::Config& config) {
    KeymapCompilation result;
    if (config.keyboard.preset != "desktop" && config.keyboard.preset != "yazi") {
        result.errors.push_back("keyboard.preset must be desktop or yazi");
        return result;
    }
    const auto legacy = compile_legacy_shortcuts(config.keybindings, config.actions);
    if (!legacy.errors.empty()) {
        result.errors = legacy.errors;
        return result;
    }
    auto keymap = std::make_shared<CompiledKeymap>();
    keymap->preset = config.keyboard.preset;
    keymap->bindings = adapt_legacy(*legacy.shortcuts, config);
    add_component_defaults(keymap->bindings);
    if (config.keyboard.preset == "yazi")
        add_yazi(keymap->bindings, config);
    add_vim_compatibility(keymap->bindings, config);
    if (config.bindings.size() > core::kMaximumBindings) {
        result.errors.push_back("bindings exceeds the limit of 4096 records");
        return result;
    }
    std::unordered_set<std::string> ids;
    const auto actions = core::action_registry(config.actions);
    for (const auto& spec : config.bindings) {
        const auto source = diagnostic_source(spec);
        const auto fail = [&](const std::string& message) {
            result.errors.push_back(source + ": " + message);
        };
        if (spec.id.empty() || spec.id.size() > 4096 || spec.id.find('\0') != std::string::npos) {
            fail("id must contain from 1 to 4096 bytes without NUL characters");
            continue;
        }
        if (!ids.insert(spec.id).second) {
            fail("duplicate binding id");
            continue;
        }
        const auto replaced = std::ranges::find_if(
            keymap->bindings, [&](const auto& binding) { return binding.spec.id == spec.id; });
        if (replaced != keymap->bindings.end() && replaced->source == BindingSource::legacy) {
            fail("also assigned by " + replaced->spec.source +
                 "; remove the legacy override first");
            continue;
        }
        if (spec.disabled) {
            std::erase_if(keymap->bindings,
                          [&](const auto& binding) { return binding.spec.id == spec.id; });
            keymap->disabled.push_back(spec);
            continue;
        }
        if (!known_context(spec.context)) {
            fail("unknown context '" + spec.context + "'");
            continue;
        }
        if (spec.keys.empty() || spec.keys.size() > core::kMaximumSequenceLength) {
            fail("keys must contain from 1 to 8 chord strings");
            continue;
        }
        const auto invocation_errors = validate_invocation(spec.invocation);
        for (const auto& error : invocation_errors)
            fail(error);
        if (!invocation_errors.empty())
            continue;
        if (!command_in_context(spec)) {
            fail("command '" + spec.invocation.command + "' is unavailable in context '" +
                 spec.context + "'");
            continue;
        }
        bool missing_action = false;
        const auto check_action = [&](const core::CommandInvocation& invocation) {
            if (invocation.command == "action" &&
                std::ranges::none_of(actions, [&](const auto& action) {
                    return action.id == argument(invocation, "id");
                })) {
                fail("unknown action '" + argument(invocation, "id") + "'");
                missing_action = true;
            }
        };
        check_action(spec.invocation);
        for (const auto& step : spec.invocation.steps)
            check_action(step);
        if (missing_action)
            continue;
        CompiledBinding binding;
        binding.spec = spec;
        binding.source = BindingSource::custom;
        const auto* descriptor = command_descriptor(spec.invocation.command);
        if (descriptor) {
            binding.repeatable = descriptor->repeat;
            binding.legacy_command = descriptor->legacy_command;
            if (binding.spec.description.empty())
                binding.spec.description = invocation_description(spec.invocation);
        }
        if (spec.invocation.command == "chain" && spec.description.empty()) {
            binding.spec.description.clear();
            for (const auto& step : spec.invocation.steps) {
                if (!binding.spec.description.empty())
                    binding.spec.description += " → ";
                binding.spec.description += invocation_description(step);
            }
        }
        for (const auto& chord : spec.keys) {
            if (const auto stroke = parse_key_stroke(chord))
                binding.sequence.push_back(*stroke);
            else
                fail("invalid chord '" + chord +
                     "'; uppercase commands require explicit Shift (for example Shift+g)");
        }
        if (binding.sequence.size() != spec.keys.size())
            continue;
        if (std::ranges::any_of(
                binding.sequence.begin() + 1, binding.sequence.end(),
                [](const auto& stroke) { return stroke.symbol == XKB_KEY_Escape; })) {
            fail(
                "Escape cancels a pending sequence and cannot be a continuation; bind Escape as a "
                "single key instead");
            continue;
        }
        std::erase_if(keymap->bindings,
                      [&](const auto& existing) { return existing.spec.id == spec.id; });
        keymap->bindings.push_back(std::move(binding));
    }
    for (std::size_t i = 0; i < keymap->bindings.size(); ++i) {
        const auto& a = keymap->bindings[i];
        for (std::size_t j = i + 1; j < keymap->bindings.size(); ++j) {
            const auto& b = keymap->bindings[j];
            if (!contexts_overlap(a.spec.context, b.spec.context))
                continue;
            if (!prefix_of(a.sequence, b.sequence) && !prefix_of(b.sequence, a.sequence))
                continue;
            const bool mixed_user_sources =
                (a.source == BindingSource::legacy && b.source == BindingSource::custom) ||
                (b.source == BindingSource::legacy && a.source == BindingSource::custom);
            if (a.sequence == b.sequence && !mixed_user_sources &&
                context_priority(a.spec.context) != context_priority(b.spec.context))
                continue;
            // Existing desktop widget mappings intentionally overlap; only new
            // assignments introduce a new ambiguity requiring user correction.
            if (a.source == BindingSource::preset && b.source == BindingSource::preset &&
                a.spec.source == "preset.desktop" && b.spec.source == "preset.desktop")
                continue;
            result.errors.push_back(diagnostic_source(b.spec) + ": " +
                                    (a.sequence == b.sequence ? "key collision with "
                                                              : "ambiguous sequence prefix with ") +
                                    diagnostic_source(a.spec) + " (" +
                                    format_key_sequence(a.spec.keys) + ")");
        }
    }
    if (!result.errors.empty())
        return result;
    keymap->generation = next_generation.fetch_add(1);
    build_trees(*keymap);
    result.keymap = std::move(keymap);
    return result;
}

std::vector<std::string> configure_keymap(const core::Config& config, bool apply) {
    auto result = compile_keymap(config);
    if (!result.errors.empty() || !apply)
        return result.errors;
    auto legacy = compile_legacy_shortcuts(config.keybindings, config.actions);
    if (!legacy.errors.empty())
        return legacy.errors;
    publish_legacy_shortcuts(std::move(legacy.shortcuts));
    published = std::move(result.keymap);
    return {};
}

std::shared_ptr<const CompiledKeymap> active_keymap() {
    if (!published) {
        const auto result = compile_keymap(core::Config{});
        published = result.keymap;
    }
    return published;
}

void InputResolver::cancel() {
    prefix_.clear();
    candidates_.clear();
    pending_since_ = {};
}

bool InputResolver::help_visible(Clock::time_point now) const {
    return pending() && now - pending_since_ >= std::chrono::milliseconds{350};
}

std::vector<BindingContinuation> InputResolver::continuations() const {
    std::vector<BindingContinuation> result;
    if (!keymap_)
        return result;
    for (const auto index : candidates_) {
        const auto& binding = keymap_->bindings[index];
        std::vector<std::string> tail(
            binding.spec.keys.begin() + static_cast<std::ptrdiff_t>(prefix_.size()),
            binding.spec.keys.end());
        result.push_back({binding.spec.id, format_key_sequence(tail), binding.spec.description});
    }
    return result;
}

ResolveResult InputResolver::resolve(std::shared_ptr<const CompiledKeymap> keymap,
                                     const ui::KeyEvent& event, const InputContext& context,
                                     Clock::time_point now) {
    if (!keymap || !keymap_ || keymap->generation != keymap_->generation || !(context == context_))
        cancel();
    keymap_ = std::move(keymap);
    context_ = context;
    if (!keymap_)
        return {};
    // Composition belongs exclusively to the input owner, including preedit updates.
    if (event.input_edit || event.keysym == XKB_KEY_NoSymbol) {
        cancel();
        return {};
    }
    if (pending() && event.keysym == XKB_KEY_Escape && !event.repeat) {
        cancel();
        return {
            .kind = ResolveKind::consumed, .invocation = {}, .binding = {}, .continuations = {}};
    }
    if (pending() && event.repeat)
        return {.kind = ResolveKind::consumed,
                .invocation = {},
                .binding = {},
                .continuations = continuations()};
    const bool was_pending = pending();
    const KeyStroke stroke{normalize_symbol(event.keysym), event.modifiers};
    prefix_.push_back(stroke);
    std::vector<std::size_t> candidates;
    // Context trees provide the same normalized representation to compile and resolve.
    for (const auto& [name, tree] : keymap_->contexts) {
        CompiledBinding probe;
        probe.spec.context = name;
        if (!binding_active(probe, context))
            continue;
        std::size_t node = 0;
        bool found = true;
        for (const auto& part : prefix_) {
            const auto edge = std::ranges::find_if(
                tree[node].children, [&](const auto& child) { return child.first == part; });
            if (edge == tree[node].children.end()) {
                found = false;
                break;
            }
            node = edge->second;
        }
        if (!found)
            continue;
        std::vector<std::size_t> nodes{node};
        while (!nodes.empty()) {
            const auto next = nodes.back();
            nodes.pop_back();
            candidates.insert(candidates.end(), tree[next].bindings.begin(),
                              tree[next].bindings.end());
            for (const auto& child : tree[next].children)
                nodes.push_back(child.second);
        }
    }
    candidates_ = std::move(candidates);
    if (candidates_.empty()) {
        cancel();
        return {.kind = was_pending ? ResolveKind::consumed : ResolveKind::unmatched,
                .invocation = {},
                .binding = {},
                .continuations = {}};
    }
    const CompiledBinding* exact = nullptr;
    for (const auto index : candidates_) {
        const auto& binding = keymap_->bindings[index];
        if (binding.sequence.size() == prefix_.size() &&
            (!exact ||
             context_priority(binding.spec.context) > context_priority(exact->spec.context)))
            exact = &binding;
    }
    if (exact) {
        auto result = ResolveResult{.kind = ResolveKind::invocation,
                                    .invocation = exact->spec.invocation,
                                    .binding = *exact,
                                    .continuations = {}};
        if (event.repeat && (!exact->repeatable || exact->sequence.size() != 1)) {
            result.kind = ResolveKind::consumed;
            result.invocation.reset();
            result.binding.reset();
        }
        cancel();
        return result;
    }
    if (event.repeat) {
        cancel();
        return {
            .kind = ResolveKind::consumed, .invocation = {}, .binding = {}, .continuations = {}};
    }
    if (!was_pending)
        pending_since_ = now;
    return {.kind = ResolveKind::pending,
            .invocation = {},
            .binding = {},
            .continuations = continuations()};
}

}  // namespace rummage::views
