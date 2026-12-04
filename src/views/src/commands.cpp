#include "rummage/views/commands.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <variant>

#include "rummage/core/i18n.hpp"

namespace rummage::views {
namespace {

constexpr std::array kCommands{
    CommandDescriptor{"chain", i18n::mark("Command chain"), Command::none, false, true},
    CommandDescriptor{"close_tab_or_quit", i18n::mark("Close the tab"), Command::none, false,
                      false},
    CommandDescriptor{"find_content", i18n::mark("Find File Contents…"), Command::none, false,
                      false},
    CommandDescriptor{"cancel_search", i18n::mark("Close search"), Command::none, false, true},
    CommandDescriptor{"open_trash", i18n::mark("Trash"), Command::none, false, true},
    CommandDescriptor{"open_with", i18n::mark("Open With…"), Command::none, false, false},
    CommandDescriptor{"paste_link", i18n::mark("Paste Absolute Links"), Command::none, false,
                      false},
    CommandDescriptor{"create_link", i18n::mark("Create Absolute Link"), Command::none, false,
                      false},
    CommandDescriptor{"reveal_link_target", i18n::mark("Show Link Target"), Command::none, false,
                      false},
    CommandDescriptor{"clear_yank", i18n::mark("Cancel"), Command::none, false, true},
    CommandDescriptor{"clear_selection", i18n::mark("Select or unselect"), Command::none, false,
                      true},
    CommandDescriptor{"copy_value", i18n::mark("Copy file information"), Command::none, false,
                      true},
    CommandDescriptor{"columns_view", i18n::mark("Columns"), Command::columns_view, false, true},
    CommandDescriptor{"reset_column_root", i18n::mark("Make Focused Folder Column Root"),
                      Command::reset_column_root, false, true},
    CommandDescriptor{"grid_view", i18n::mark("Grid"), Command::grid_view, false, true},
    CommandDescriptor{"details_view", i18n::mark("Details"), Command::details_view, false, true},
    CommandDescriptor{"toggle_info", i18n::mark("Info pane"), Command::toggle_info, false, true},
    CommandDescriptor{"scroll_preview_up", i18n::mark("Scroll the info pane up"),
                      Command::scroll_preview_up, true, true},
    CommandDescriptor{"scroll_preview_down", i18n::mark("Scroll the info pane down"),
                      Command::scroll_preview_down, true, true},
    CommandDescriptor{"scroll_preview_page_up", i18n::mark("Scroll the info pane a page up"),
                      Command::scroll_preview_page_up, true, true},
    CommandDescriptor{"scroll_preview_page_down", i18n::mark("Scroll the info pane a page down"),
                      Command::scroll_preview_page_down, true, true},
    CommandDescriptor{"toggle_sidebar", i18n::mark("Sidebar"), Command::toggle_sidebar, false,
                      true},
    CommandDescriptor{"focus_sidebar", i18n::mark("Into the sidebar and out"),
                      Command::focus_sidebar, false, true},
    CommandDescriptor{"quick_look", i18n::mark("Quick Look"), Command::quick_look, false, true},
    CommandDescriptor{"show_shortcuts", i18n::mark("These shortcuts"), Command::show_shortcuts,
                      false, true},
    CommandDescriptor{"rename", i18n::mark("Rename"), Command::rename, false, true},
    CommandDescriptor{"new_folder", i18n::mark("New folder"), Command::new_folder, false, true},
    CommandDescriptor{"copy", i18n::mark("Copy"), Command::copy, false, true},
    CommandDescriptor{"copy_path", i18n::mark("Copy the folder's path"), Command::copy_path, false,
                      true},
    CommandDescriptor{"cut", i18n::mark("Cut (Escape: keep them)"), Command::cut, false, true},
    CommandDescriptor{"paste", i18n::mark("Paste: copy or move here"), Command::paste, false, true},
    CommandDescriptor{"trash", i18n::mark("Move to the trash"), Command::trash, false, true},
    CommandDescriptor{"erase", i18n::mark("Delete permanently"), Command::erase, false, true},
    CommandDescriptor{"undo", i18n::mark("Undo the last operation"), Command::undo, false, true},
    CommandDescriptor{"redo", i18n::mark("Redo it"), Command::redo, false, true},
    CommandDescriptor{"stop_transfer", i18n::mark("Stop the copy, move or delete"),
                      Command::stop_transfer, false, true},
    CommandDescriptor{"context_menu", i18n::mark("Context menu"), Command::context_menu, false,
                      true},
    CommandDescriptor{"properties", i18n::mark("Properties"), Command::properties, false, true},
    CommandDescriptor{"folder_insights", i18n::mark("Open Insights or its view menu"),
                      Command::folder_insights, false, true},
    CommandDescriptor{"back", i18n::mark("Back, forward (mouse too)"), Command::back, false, true},
    CommandDescriptor{"forward", i18n::mark("Forward"), Command::forward, false, true},
    CommandDescriptor{"toggle_hidden", i18n::mark("Hidden files"), Command::toggle_hidden, false,
                      true},
    CommandDescriptor{"toggle_thumbnails", i18n::mark("Thumbnails"), Command::toggle_thumbnails,
                      false, true},
    CommandDescriptor{"toggle_extensions", i18n::mark("File extensions"),
                      Command::toggle_extensions, false, true},
    CommandDescriptor{"add_bookmark", i18n::mark("Add the folder to the sidebar"),
                      Command::add_bookmark, false, true},
    CommandDescriptor{"open_terminal", i18n::mark("Open in a terminal"), Command::open_terminal,
                      false, true},
    CommandDescriptor{"toggle_terminal", i18n::mark("Toggle Terminal"), Command::toggle_terminal,
                      false, false},
    CommandDescriptor{"focus_terminal", i18n::mark("Focus Terminal or Files"),
                      Command::focus_terminal, false, false},
    CommandDescriptor{"fzf_navigate", i18n::mark("Navigate with fzf…"), Command::fzf_navigate,
                      false, false},
    CommandDescriptor{"zoxide_jump", i18n::mark("Jump with zoxide…"), Command::zoxide_jump, false,
                      false},
    CommandDescriptor{"shell_command", i18n::mark("Run Shell Command…"), Command::shell_command,
                      false, false},
    CommandDescriptor{"new_tab", i18n::mark("New tab"), Command::new_tab, false, false},
    CommandDescriptor{"new_window", i18n::mark("New Window"), Command::new_window, false, false},
    CommandDescriptor{"close_tab", i18n::mark("Close the tab"), Command::close_tab, false, false},
    CommandDescriptor{"reopen_tab", i18n::mark("Reopen the closed tab"), Command::reopen_tab, false,
                      false},
    CommandDescriptor{"next_tab", i18n::mark("Next tab, previous"), Command::next_tab, false,
                      false},
    CommandDescriptor{"previous_tab", i18n::mark("Previous tab"), Command::previous_tab, false,
                      false},
    CommandDescriptor{"select_tab", i18n::mark("Tab 1 to 9"), Command::select_tab, false, false},
    CommandDescriptor{"command_palette", i18n::mark("Command palette"), Command::command_palette,
                      false, true},
    CommandDescriptor{"find_files", i18n::mark("Find files in the folder"), Command::find_files,
                      false, true},
    CommandDescriptor{"select_pattern", i18n::mark("Select by name (*.ORF)"),
                      Command::select_pattern, false, true},
    CommandDescriptor{"reset_folder_view", i18n::mark("Use Default View for This Folder"),
                      Command::reset_folder_view, false, true},
    CommandDescriptor{"filter_names", i18n::mark("Filter names in the view"), Command::filter_names,
                      false, true},
    CommandDescriptor{"show_settings", i18n::mark("Settings"), Command::show_settings, false, true},
    CommandDescriptor{"edit_path", i18n::mark("Edit Path"), Command::edit_path, false, true},
    CommandDescriptor{"focus_files", i18n::mark("Focus Files"), Command::focus_files, false, true},
    CommandDescriptor{"focus_places", i18n::mark("Focus Places"), Command::focus_places, false,
                      true},
    CommandDescriptor{"open_selected", i18n::mark("Open (files in their app)"),
                      Command::open_selected, false, true},
    CommandDescriptor{"open_selected_tab", i18n::mark("Open in New Tab"),
                      Command::open_selected_tab, false, false},
    CommandDescriptor{"parent_folder", i18n::mark("Parent folder"), Command::parent_folder, false,
                      true},
    CommandDescriptor{"expand_folder", i18n::mark("Expand Folder"), Command::expand_folder, false,
                      true},
    CommandDescriptor{"collapse_folder", i18n::mark("Collapse Folder"), Command::collapse_folder,
                      false, true},
    CommandDescriptor{"toggle_split", i18n::mark("Show two panes / active pane only"),
                      Command::toggle_split, false, false},
    CommandDescriptor{"focus_first_pane", i18n::mark("Focus First Pane"), Command::focus_first_pane,
                      false, false},
    CommandDescriptor{"focus_second_pane", i18n::mark("Focus Second Pane"),
                      Command::focus_second_pane, false, false},
    CommandDescriptor{"switch_pane", i18n::mark("Switch pane"), Command::switch_pane, false, false},
    CommandDescriptor{"swap_panes", i18n::mark("Swap panes"), Command::swap_panes, false, false},
    CommandDescriptor{"orient_panes", i18n::mark("Change pane orientation"), Command::orient_panes,
                      false, false},
    CommandDescriptor{"open_other_pane", i18n::mark("Open folder in other pane"),
                      Command::open_other_pane, false, false},
    CommandDescriptor{"same_other_pane", i18n::mark("Show same folder in other pane"),
                      Command::same_other_pane, false, false},
    CommandDescriptor{"copy_other_pane", i18n::mark("Copy to other pane"), Command::copy_other_pane,
                      false, false},
    CommandDescriptor{"move_other_pane", i18n::mark("Move to other pane"), Command::move_other_pane,
                      false, false},
    CommandDescriptor{"go_to", i18n::mark("Go to a folder or a server"), Command::go_to, false,
                      true},
    CommandDescriptor{"move", i18n::mark("Move cursor"), Command::none, true, true},
    CommandDescriptor{"sort", i18n::mark("Sort entries"), Command::none, false, true},
    CommandDescriptor{"new_file", i18n::mark("New Empty File"), Command::none, false, true},
    CommandDescriptor{"enter_directory", i18n::mark("Enter directory"), Command::none, false, true},
    CommandDescriptor{"visual_select", i18n::mark("Visual selection"), Command::none, false, true},
    CommandDescriptor{"visual_deselect", i18n::mark("Visual deselection"), Command::none, false,
                      true},
    CommandDescriptor{"find_name", i18n::mark("Find filename"), Command::none, false, true},
    CommandDescriptor{"find_next", i18n::mark("Next filename match"), Command::none, true, true},
    CommandDescriptor{"find_previous", i18n::mark("Previous filename match"), Command::none, true,
                      true},
    CommandDescriptor{"action", i18n::mark("Custom action"), Command::none, false, true},
    CommandDescriptor{"copy_name", i18n::mark("Copy name"), Command::none, false, true},
    CommandDescriptor{"select_all", i18n::mark("Select all"), Command::none, false, true},
    CommandDescriptor{"invert_selection", i18n::mark("Invert the selection"), Command::none, false,
                      true},
    CommandDescriptor{"toggle_selection", i18n::mark("Select or unselect"), Command::none, false,
                      true},
    CommandDescriptor{"toggle_selection_next",
                      i18n::mark("Toggle selection and move to next entry"), Command::none, false,
                      true},
    CommandDescriptor{"move_up", i18n::mark("Move up"), Command::none, true, true},
    CommandDescriptor{"move_down", i18n::mark("Move down"), Command::none, true, true},
    CommandDescriptor{"move_left", i18n::mark("Move left"), Command::none, true, true},
    CommandDescriptor{"move_right", i18n::mark("Move right"), Command::none, true, true},
    CommandDescriptor{"page_up", i18n::mark("Page up"), Command::none, true, true},
    CommandDescriptor{"page_down", i18n::mark("Page down"), Command::none, true, true},
    CommandDescriptor{"first_entry", i18n::mark("First entry"), Command::none, true, true},
    CommandDescriptor{"last_entry", i18n::mark("Last entry"), Command::none, true, true},
    CommandDescriptor{"quit", i18n::mark("Quit"), Command::none, false, false},
    CommandDescriptor{"cancel", i18n::mark("Cancel"), Command::none, false, true},
    CommandDescriptor{"zoom_in", i18n::mark("Zoom in"), Command::none, true, true},
    CommandDescriptor{"zoom_out", i18n::mark("Zoom out"), Command::none, true, true},
    CommandDescriptor{"zoom_reset", i18n::mark("Reset zoom"), Command::none, false, true},
    CommandDescriptor{"accept", i18n::mark("Accept"), Command::none, false, true},
    CommandDescriptor{"focus_next", i18n::mark("Focus next"), Command::none, true, true},
    CommandDescriptor{"focus_previous", i18n::mark("Focus previous"), Command::none, true, true},
    CommandDescriptor{"input_word_left", i18n::mark("Input word left"), Command::none, true, true},
    CommandDescriptor{"input_word_right", i18n::mark("Input word right"), Command::none, true,
                      true},
    CommandDescriptor{"input_select_left", i18n::mark("Input select left"), Command::none, true,
                      true},
    CommandDescriptor{"input_select_right", i18n::mark("Input select right"), Command::none, true,
                      true},
    CommandDescriptor{"input_select_word_left", i18n::mark("Input select word left"), Command::none,
                      true, true},
    CommandDescriptor{"input_select_word_right", i18n::mark("Input select word right"),
                      Command::none, true, true},
    CommandDescriptor{"input_select_start", i18n::mark("Input select start"), Command::none, true,
                      true},
    CommandDescriptor{"input_select_end", i18n::mark("Input select end"), Command::none, true,
                      true},
    CommandDescriptor{"input_delete_backward", i18n::mark("Input delete backward"), Command::none,
                      true, true},
    CommandDescriptor{"input_delete_forward", i18n::mark("Input delete forward"), Command::none,
                      true, true},
    CommandDescriptor{"input_delete_word_backward", i18n::mark("Input delete word backward"),
                      Command::none, true, true},
    CommandDescriptor{"input_delete_word_forward", i18n::mark("Input delete word forward"),
                      Command::none, true, true},
    CommandDescriptor{"preview_toggle_playback", i18n::mark("Preview toggle playback"),
                      Command::none, false, true},
    CommandDescriptor{"preview_seek_backward", i18n::mark("Preview seek backward"), Command::none,
                      true, true},
    CommandDescriptor{"preview_seek_forward", i18n::mark("Preview seek forward"), Command::none,
                      true, true},
    CommandDescriptor{"preview_toggle_markdown", i18n::mark("Preview toggle markdown"),
                      Command::none, false, true},
    CommandDescriptor{"preview_toggle_details", i18n::mark("Preview toggle details"), Command::none,
                      false, true},
    CommandDescriptor{"rename_bookmark", i18n::mark("Rename bookmark"), Command::none, false, true},
    CommandDescriptor{"bookmark_up", i18n::mark("Move bookmark up"), Command::none, true, true},
    CommandDescriptor{"bookmark_down", i18n::mark("Move bookmark down"), Command::none, true, true},

};

std::string_view string_arg(const core::CommandInvocation& invocation, const std::string& name,
                            std::string_view fallback = {}) {
    const auto it = invocation.args.find(name);
    if (it == invocation.args.end())
        return fallback;
    const auto* value = std::get_if<std::string>(&it->second);
    return value ? std::string_view{*value} : fallback;
}

}  // namespace

std::span<const CommandDescriptor> command_catalogue() { return kCommands; }

const CommandDescriptor* command_descriptor(std::string_view id) {
    const auto found = std::ranges::find(kCommands, id, &CommandDescriptor::id);
    return found == kCommands.end() ? nullptr : &*found;
}

bool command_allows_picker(Command command) {
    if (command == Command::none)
        return true;
    const auto found = std::ranges::find(kCommands, command, &CommandDescriptor::legacy_command);
    return found != kCommands.end() && found->picker_allowed;
}

bool command_repeats(Command command) {
    if (command == Command::none)
        return false;
    const auto found = std::ranges::find(kCommands, command, &CommandDescriptor::legacy_command);
    return found != kCommands.end() && found->repeat;
}

bool command_requires_panes(Command command) {
    switch (command) {
        case Command::toggle_split:
        case Command::focus_first_pane:
        case Command::focus_second_pane:
        case Command::switch_pane:
        case Command::swap_panes:
        case Command::orient_panes:
        case Command::open_other_pane:
        case Command::same_other_pane:
        case Command::copy_other_pane:
        case Command::move_other_pane:
            return true;
        default:
            return false;
    }
}

bool command_scrolls_preview(Command command) {
    switch (command) {
        case Command::scroll_preview_up:
        case Command::scroll_preview_down:
        case Command::scroll_preview_page_up:
        case Command::scroll_preview_page_down:
            return true;
        default:
            return false;
    }
}

std::vector<std::string> validate_invocation(const core::CommandInvocation& invocation) {
    std::vector<std::string> errors;
    if (!command_descriptor(invocation.command)) {
        errors.push_back(std::format("unknown command '{}'", invocation.command));
        return errors;
    }
    if (invocation.command == "chain") {
        if (!invocation.args.empty() || invocation.steps.empty() ||
            invocation.steps.size() > core::kMaximumCommandSteps)
            errors.push_back("chain requires 1 to 16 commands and no args");
        for (const auto& step : invocation.steps) {
            if (step.command == "chain" || !step.steps.empty()) {
                errors.push_back("nested command chains are not supported");
                continue;
            }
            const auto problems = validate_invocation(step);
            errors.insert(errors.end(), problems.begin(), problems.end());
        }
        return errors;
    }
    if (!invocation.steps.empty())
        errors.push_back("only chains can contain commands");
    std::vector<std::string_view> allowed;
    const auto choice = [&](const char* name, std::initializer_list<std::string_view> choices,
                            bool required = false) {
        allowed.emplace_back(name);
        const auto found = invocation.args.find(name);
        if (found == invocation.args.end()) {
            if (required)
                errors.push_back(
                    std::format("command '{}' requires argument '{}'", invocation.command, name));
            return;
        }
        const auto* value = std::get_if<std::string>(&found->second);
        if (!value || std::ranges::find(choices, *value) == choices.end())
            errors.push_back(
                std::format("command '{}': invalid value for '{}'", invocation.command, name));
    };
    const auto text = [&](const char* name) {
        allowed.emplace_back(name);
        const auto found = invocation.args.find(name);
        const auto* value =
            found == invocation.args.end() ? nullptr : std::get_if<std::string>(&found->second);
        if (!value || value->empty() || value->find('\0') != std::string::npos)
            errors.push_back(std::format("command '{}' requires nonempty string '{}'",
                                         invocation.command, name));
    };
    const auto integer = [&](const char* name, std::int64_t low, std::int64_t high, bool required) {
        allowed.emplace_back(name);
        const auto found = invocation.args.find(name);
        if (found == invocation.args.end() && !required)
            return;
        const auto* value =
            found == invocation.args.end() ? nullptr : std::get_if<std::int64_t>(&found->second);
        if (!value || *value < low || *value > high)
            errors.push_back(std::format("command '{}': '{}' must be an integer from {} to {}",
                                         invocation.command, name, low, high));
    };
    const auto boolean = [&](const char* name) {
        allowed.emplace_back(name);
        const auto found = invocation.args.find(name);
        if (found != invocation.args.end() && !std::holds_alternative<bool>(found->second))
            errors.push_back(
                std::format("command '{}': '{}' must be a boolean", invocation.command, name));
    };
    if (invocation.command == "move") {
        choice("direction", {"up", "down", "left", "right", "next", "previous"});
        choice("amount", {"item", "page", "half_page"});
        choice("target",
               {"relative", "first", "last", "viewport_top", "viewport_middle", "viewport_bottom"});
        choice("selection", {"replace", "extend", "keep", "toggle"});
        integer("count", 1, 10000, false);
    } else if (invocation.command == "enter_directory") {
        boolean("hovered");
    } else if (invocation.command == "toggle_selection" || invocation.command == "select_all" ||
               invocation.command == "invert_selection") {
        boolean("persistent");
    } else if (invocation.command == "paste_link" || invocation.command == "create_link") {
        choice("kind", {"absolute", "relative", "hard"});
    } else if (invocation.command == "copy_value") {
        choice("kind", {"path", "url", "directory", "directory_url", "name", "stem"}, true);
    } else if (invocation.command == "go_to") {
        if (invocation.args.contains("path"))
            text("path");
        else
            allowed.emplace_back("path");
        const auto path = string_arg(invocation, "path");
        if (!path.empty() && !path.starts_with('/') && path != "~" && !path.starts_with("~/"))
            errors.push_back("command 'go_to': 'path' must be absolute or start with ~/");
    } else if (invocation.command == "sort") {
        choice("key",
               {"name", "size", "modified", "type", "created", "accessed", "owner", "group",
                "permissions", "location", "link_target", "dimensions", "duration", "bitrate",
                "video_codec", "audio_codec", "rating"},
               true);
        boolean("descending");
        boolean("directories_first");
    } else if (invocation.command == "select_tab") {
        integer("index", 1, 9, true);
    } else if (invocation.command == "find_name") {
        boolean("backwards");
        allowed.emplace_back("query");
        if (const auto found = invocation.args.find("query"); found != invocation.args.end()) {
            const auto* value = std::get_if<std::string>(&found->second);
            if (!value || value->find('\0') != std::string::npos)
                errors.push_back("command 'find_name': 'query' must be a string without NUL");
        }
    } else if (invocation.command == "action") {
        text("id");
    }
    for (const auto& [name, value] : invocation.args) {
        (void)value;
        if (std::ranges::find(allowed, name) == allowed.end())
            errors.push_back(
                std::format("command '{}': unknown argument '{}'", invocation.command, name));
    }
    return errors;
}

std::optional<NavigationRequest> navigation_request(const core::CommandInvocation& invocation) {
    if (!validate_invocation(invocation).empty())
        return std::nullopt;
    NavigationRequest request;
    using Direction = NavigationRequest::Direction;
    using Amount = NavigationRequest::Amount;
    using Target = NavigationRequest::Target;
    if (invocation.command == "move") {
        const auto direction = string_arg(invocation, "direction", "down");
        request.direction = direction == "next"       ? Direction::next
                            : direction == "previous" ? Direction::previous
                            : direction == "up"       ? Direction::up
                            : direction == "left"     ? Direction::left
                            : direction == "right"    ? Direction::right
                                                      : Direction::down;
        const auto amount = string_arg(invocation, "amount", "item");
        request.amount = amount == "half_page" ? Amount::half_page
                         : amount == "page"    ? Amount::page
                                               : Amount::item;
        const auto target = string_arg(invocation, "target", "relative");
        request.target = target == "first"             ? Target::first
                         : target == "last"            ? Target::last
                         : target == "viewport_top"    ? Target::viewport_top
                         : target == "viewport_middle" ? Target::viewport_middle
                         : target == "viewport_bottom" ? Target::viewport_bottom
                                                       : Target::relative;
        const auto selection = string_arg(invocation, "selection", "replace");
        request.selection = selection == "extend"   ? SelectMode::extend
                            : selection == "keep"   ? SelectMode::keep
                            : selection == "toggle" ? SelectMode::toggle
                                                    : SelectMode::replace;
        if (const auto found = invocation.args.find("count"); found != invocation.args.end())
            request.count = static_cast<std::size_t>(std::get<std::int64_t>(found->second));
    } else if (invocation.command == "move_up") {
        request.direction = Direction::up;
    } else if (invocation.command == "move_down") {
        request.direction = Direction::down;
    } else if (invocation.command == "move_left") {
        request.direction = Direction::left;
    } else if (invocation.command == "move_right") {
        request.direction = Direction::right;
    } else if (invocation.command == "page_up" || invocation.command == "page_down") {
        request.amount = Amount::page;
        request.direction = invocation.command == "page_up" ? Direction::up : Direction::down;
    } else if (invocation.command == "first_entry" || invocation.command == "last_entry") {
        request.target = invocation.command == "first_entry" ? Target::first : Target::last;
    } else {
        return std::nullopt;
    }
    return request;
}

}  // namespace rummage::views
