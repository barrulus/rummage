#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "rummage/core/i18n.hpp"
#include "rummage/fs/trash.hpp"
#include "rummage/views/browser.hpp"
#include "rummage/views/commands.hpp"
#include "rummage/views/component_controls.hpp"

namespace rummage::views {
namespace {
template <class T>
T argument(const core::CommandInvocation& invocation, const char* name, T fallback = {}) {
    const auto it = invocation.args.find(name);
    if (it != invocation.args.end())
        if (const auto* value = std::get_if<T>(&it->second))
            return *value;
    return fallback;
}
}  // namespace

std::string Browser::binding_hint(std::string_view id, bool action) const {
    const auto snapshot = active_keymap();
    if (!snapshot)
        return {};
    const InputContext context{.component = sidebar_.focused()      ? InputComponent::sidebar
                                            : quick_look_.is_open() ? InputComponent::preview
                                            : picker_mode_          ? InputComponent::picker
                                                                    : InputComponent::files,
                               .view = pane().mode == Mode::columns ? scope::kColumns
                                       : pane().mode == Mode::grid  ? scope::kGrid
                                                                    : scope::kDetails,
                               .allow_global = true,
                               .picker = picker_mode_};
    std::string result;
    std::vector<std::string> seen;
    for (const auto& binding : snapshot->bindings) {
        const auto& invocation = binding.spec.invocation;
        if (!binding_active(binding, context))
            continue;
        if (action) {
            if (invocation.command != "action" || argument<std::string>(invocation, "id") != id)
                continue;
        } else {
            const bool legacy_id =
                binding.spec.id.starts_with(binding.spec.context + "." + std::string{id} + ".");
            if (invocation.command != id && !legacy_id)
                continue;
            if (id == "go_to" && invocation.args.contains("path"))
                continue;
        }
        if (binding.legacy_selection_modifiers &&
            (binding.view_modifiers.ctrl || binding.view_modifiers.shift))
            continue;
        // A more local binding can shadow an inherited stroke. Advertise only the
        // invocation that this window would actually resolve in its current view.
        InputResolver resolver;
        ResolveResult resolved;
        for (const auto& stroke : binding.sequence)
            resolved = resolver.resolve(
                snapshot, {.keysym = stroke.symbol, .text = {}, .modifiers = stroke.modifiers},
                context);
        if (!resolved.binding || resolved.binding->spec.id != binding.spec.id)
            continue;
        // The desktop table includes keypad equivalents as runtime aliases.
        // Keep hints concise while retaining explicitly configured keypad bindings.
        if (binding.spec.source == "preset.desktop" && binding.sequence.size() == 1 &&
            binding.sequence.front().symbol >= XKB_KEY_KP_Space &&
            binding.sequence.front().symbol <= XKB_KEY_KP_Equal)
            continue;
        const auto keys = format_key_sequence(binding.spec.keys);
        if (std::ranges::find(seen, keys) != seen.end())
            continue;
        seen.push_back(keys);
        if (!result.empty())
            result += "  ";
        result += keys;
    }
    return result;
}

std::string Browser::keys_for_binding(std::string_view id) const { return binding_hint(id); }

std::string Browser::keys_for_action(std::string_view id) const { return binding_hint(id, true); }

std::string Browser::keys_for(Command command) const {
    for (const auto& descriptor : command_catalogue())
        if (command != Command::none && descriptor.legacy_command == command)
            return binding_hint(descriptor.id);
    return {};
}

void Browser::cancel_key_sequence() {
    const bool visible = key_resolver_.pending() || key_help_timer_ != 0;
    key_resolver_.cancel();
    loop_.remove(key_help_timer_);
    key_help_timer_ = 0;
    if (visible)
        redraw_();
}

void Browser::sync_key_context() {
    const auto folder = current_folder();
    const auto find_folder = pane().mode == Mode::details ? pane().details.root_folder() : folder;
    const void* owner = input_field();
    if (!owner) {
        if (errors_.is_open())
            owner = &errors_;
        else if (extension_output_.is_open())
            owner = &extension_output_;
        else if (conflict_.is_open())
            owner = &conflict_;
        else if (confirm_.is_open())
            owner = &confirm_;
        else if (settings_.is_open())
            owner = &settings_;
        else if (properties_.is_open())
            owner = &properties_;
        else if (shortcuts_.is_open())
            owner = &shortcuts_;
    }
    InputComponent component = InputComponent::files;
    if (settings_.is_open())
        component = settings_.key_component();
    else if (input_field() || errors_.is_open() || extension_output_.is_open() ||
             conflict_.is_open() || confirm_.is_open() || properties_.is_open() ||
             shortcuts_.is_open())
        component = InputComponent::input;
    else if (menu_.is_open())
        component = InputComponent::menu;
    else if (quick_look_.is_open())
        component = InputComponent::preview;
    else if (terminal_focused())
        component = InputComponent::terminal;
    else if (sidebar_.focused())
        component = InputComponent::sidebar;
    else if (picker_mode_)
        component = InputComponent::picker;
    InputContext context{.component = component,
                         .view = pane().mode == Mode::columns ? scope::kColumns
                                 : pane().mode == Mode::grid  ? scope::kGrid
                                                              : scope::kDetails,
                         .allow_global = true,
                         .picker = picker_mode_,
                         .identity = key_identity_};
    const auto snapshot = active_keymap();
    const auto generation = snapshot ? snapshot->generation : 0;
    if (!key_context_ || *key_context_ != context || key_pane_ != &pane() ||
        key_folder_.lock() != folder || key_generation_ != generation || key_owner_ != owner) {
        if (const auto previous = key_folder_.lock();
            previous && (key_pane_ != &pane() || previous != folder)) {
            previous->end_visual();
        }
        if (const auto previous = key_find_folder_.lock();
            previous && find_folder && key_pane_ == &pane() &&
            previous->path() != find_folder->path()) {
            previous->set_find_query({});
            find_folder->set_find_query({});
        }
        cancel_key_sequence();
        context.identity = ++key_identity_;
        key_context_ = context;
        key_pane_ = &pane();
        key_folder_ = folder;
        key_find_folder_ = find_folder;
        key_owner_ = owner;
        key_generation_ = generation;
    }
}

std::optional<ui::KeyEvent> Browser::resolve_component_key(const ui::KeyEvent& event,
                                                           InputComponent component,
                                                           Clock::time_point now) {
    if (event.input_edit || event.keysym == XKB_KEY_NoSymbol ||
        (event.modifiers.ctrl && event.modifiers.alt && !event.text.empty())) {
        cancel_key_sequence();
        return event;
    }
    sync_key_context();
    auto context = *key_context_;
    context.component = component;
    context.allow_global = true;
    context.local_only = component == InputComponent::picker;
    const auto result = key_resolver_.resolve(active_keymap(), event, context, now);
    if (result.kind == ResolveKind::pending) {
        if (!key_help_timer_)
            key_help_timer_ = loop_.add_timer(std::chrono::milliseconds{350}, {}, [this] {
                key_help_timer_ = 0;
                redraw_();
            });
        return std::nullopt;
    }
    loop_.remove(key_help_timer_);
    key_help_timer_ = 0;
    if (result.kind == ResolveKind::consumed)
        return std::nullopt;
    if (result.invocation) {
        if (result.invocation->command == "quit") {
            if (close_window_)
                close_window_();
            return std::nullopt;
        }
        return component_key_event(component, *result.invocation, event);
    }
    return managed_component_key(component, event) ? std::nullopt : std::optional{event};
}

bool Browser::terminal_binding_key(const ui::KeyEvent& event, Clock::time_point now) {
    sync_key_context();
    auto context = *key_context_;
    context.component = InputComponent::terminal;
    context.allow_global = true;
    const auto result = key_resolver_.resolve(active_keymap(), event, context, now);
    if (result.kind == ResolveKind::unmatched)
        return false;
    if (result.kind == ResolveKind::pending && !key_help_timer_)
        key_help_timer_ = loop_.add_timer(std::chrono::milliseconds{350}, {}, [this] {
            key_help_timer_ = 0;
            redraw_();
        });
    if (result.invocation)
        execute_command(*result.invocation, now);
    return true;
}

Command Browser::owner_command(const ui::KeyEvent& event) const {
    // Existing application controls in text owners remain available. Bare printable keys
    // always belong to the editor, even when a browsing preset uses them as commands.
    if (!event.modifiers.ctrl && !event.modifiers.alt && !event.modifiers.super &&
        !(event.keysym >= XKB_KEY_F1 && event.keysym <= XKB_KEY_F35))
        return Command::none;
    InputResolver lookup;
    const auto result = lookup.resolve(active_keymap(), event,
                                       {.component = InputComponent::files,
                                        .view = pane().mode == Mode::columns ? scope::kColumns
                                                : pane().mode == Mode::grid  ? scope::kGrid
                                                                             : scope::kDetails});
    if (!result.invocation)
        return Command::none;
    const auto* descriptor = command_descriptor(result.invocation->command);
    return descriptor ? descriptor->legacy_command : Command::none;
}

bool Browser::binding_key(const ui::KeyEvent& event, Clock::time_point now) {
    sync_key_context();
    const auto result = key_resolver_.resolve(active_keymap(), event, *key_context_, now);
    if (result.kind == ResolveKind::pending) {
        clear_type_jump();
        if (key_help_timer_ == 0)
            key_help_timer_ = loop_.add_timer(std::chrono::milliseconds{350}, {}, [this] {
                key_help_timer_ = 0;
                redraw_();
            });
        return true;
    }
    loop_.remove(key_help_timer_);
    key_help_timer_ = 0;
    if (result.kind == ResolveKind::consumed)
        return true;
    if (result.invocation && result.invocation->command == "quit" && !close_window_)
        return false;
    const auto command = result.binding ? result.binding->legacy_command : Command::none;
    if (!quick_look_.is_open() && !sidebar_.focused() && !type_jump_prefix_.empty() &&
        event.modifiers == ui::Modifiers{} &&
        (event.keysym == XKB_KEY_BackSpace || event.keysym == XKB_KEY_Escape) &&
        (command == Command::none || command == Command::parent_folder) && type_jump(event, now))
        return true;
    if (event.keysym == XKB_KEY_Escape && event.modifiers == ui::Modifiers{}) {
        if (const auto folder = current_folder(); folder && folder->visual_active()) {
            folder->end_visual(true);
            redraw_();
            return true;
        }
        if (!sidebar_.focused() && (!clipboard_marks_.empty() || clipboard_.cut)) {
            clipboard_ = {};
            clipboard_marks_ = {};
            if (system_.owned && system_.owned() && system_.clear)
                system_.clear();
            redraw_();
        }
    }
    // These selection-aware owners interpret text selection before file operations.
    if (!quick_look_.is_open() && !sidebar_.focused() && info_pane_.text_key(event, now))
        return true;
    if (result.kind == ResolveKind::invocation && result.invocation && result.binding) {
        clear_type_jump();
        const auto& binding = *result.binding;
        if (quick_look_.is_open()) {
            if (const auto mapped =
                    component_key_event(InputComponent::preview, *result.invocation, event)) {
                if (result.invocation->command == "cancel") {
                    quick_look_.close();
                    return true;
                }
                if (result.invocation->command == "select_all" && quick_look_.shows_text()) {
                    quick_look_.select_all_text();
                    return true;
                }
                if (quick_look_.text_key(*mapped, now))
                    return true;
                if (result.invocation->command.starts_with("preview_") ||
                    result.invocation->command.starts_with("zoom_"))
                    return true;
            }
            if (command_requires_panes(command) || command_scrolls_preview(command))
                return true;
            if (command == Command::copy) {
                if (auto text = quick_look_.selected_text(); !text.empty()) {
                    copy_text(std::move(text));
                    return true;
                }
            }
        }
        const auto* descriptor = command_descriptor(result.invocation->command);
        if (picker_mode_ && descriptor && !descriptor->picker_allowed) {
            show_message(std::string{i18n::tr("This command is unavailable in a file picker")},
                         false);
            return true;
        }
        if (picker_mode_ && picker_control_ &&
            (result.invocation->command == "accept" || result.invocation->command == "cancel" ||
             result.invocation->command == "focus_next" ||
             result.invocation->command == "focus_previous")) {
            picker_control_(*result.invocation);
        } else if (result.invocation->command == "_legacy") {
            auto mapped = event;
            mapped.keysym = binding.view_symbol;
            mapped.modifiers = binding.view_modifiers;
            mapped.text.clear();
            if (sidebar_.focused()) {
                if (!sidebar_.edit_key(mapped))
                    sidebar_.key(mapped);
            } else
                browse_key(mapped, now);
        } else if (sidebar_.focused() && result.invocation->command == "cancel") {
            sidebar_.key({.keysym = XKB_KEY_Escape, .text = {}});
        } else if (sidebar_.focused() && (result.invocation->command == "rename_bookmark" ||
                                          result.invocation->command == "bookmark_up" ||
                                          result.invocation->command == "bookmark_down")) {
            const auto symbol = result.invocation->command == "rename_bookmark" ? XKB_KEY_F2
                                : result.invocation->command == "bookmark_up"   ? XKB_KEY_Up
                                                                                : XKB_KEY_Down;
            sidebar_.edit_key(
                {.keysym = static_cast<xkb_keysym_t>(symbol),
                 .text = {},
                 .modifiers = {.alt = result.invocation->command != "rename_bookmark"}});
        } else if (sidebar_.focused() && navigation_request(*result.invocation)) {
            sidebar_.navigate(*navigation_request(*result.invocation));
        } else {
            execute_command(*result.invocation, now);
        }
        if (quick_look_.is_open())
            quick_look_.follow(current_folder());
        return true;
    }
    if (quick_look_.is_open() || sidebar_.focused())
        return false;
    return type_jump(event, now);
}

CommandAvailability Browser::command_availability(const core::CommandInvocation& invocation) const {
    const auto* descriptor = command_descriptor(invocation.command);
    const auto unavailable = [](std::string_view reason) {
        return CommandAvailability{false, std::string{i18n::tr(reason)}};
    };
    if (!descriptor)
        return unavailable(i18n::mark("Unknown command"));
    if (invocation.command == "chain") {
        if (const auto problems = validate_invocation(invocation); !problems.empty())
            return {false, problems.front()};
        for (const auto& step : invocation.steps) {
            const auto state = command_availability(step);
            if (!state.enabled)
                return state;
        }
        return {};
    }
    if (picker_mode_ && !descriptor->picker_allowed)
        return unavailable(i18n::mark("This command is unavailable in a file picker"));
    if (batch_rename_preparing_ || batch_rename_running_)
        return unavailable(i18n::mark("Wait for Batch Rename to finish"));
    if (!panes_enabled_ && command_requires_panes(descriptor->legacy_command))
        return unavailable(i18n::mark("This command needs browser panes"));
    if (pane().insights.is_open() &&
        (invocation.command == "enter_directory" || invocation.command == "sort" ||
         invocation.command == "visual_select" || invocation.command == "visual_deselect" ||
         invocation.command == "toggle_selection_next" ||
         (argument<bool>(invocation, "persistent") &&
          (invocation.command == "toggle_selection" || invocation.command == "select_all" ||
           invocation.command == "invert_selection")) ||
         invocation.command == "clear_selection" || invocation.command == "open_with" ||
         invocation.command == "paste_link" || invocation.command == "create_link" ||
         invocation.command == "copy_value" || invocation.command == "reveal_link_target" ||
         invocation.command == "find_name" || invocation.command == "find_next" ||
         invocation.command == "find_previous"))
        return unavailable(i18n::mark("Use Show in Folder for file actions"));
    const auto folder = current_folder();
    if (invocation.command == "enter_directory") {
        const auto* entry = !folder                                 ? nullptr
                            : argument<bool>(invocation, "hovered") ? folder->cursor_entry()
                                                                    : folder->single_selection();
        if (!entry || !entry->is_directory() || folder->is_external_collection())
            return unavailable(i18n::mark("Select a folder first"));
    }
    if (invocation.command == "open_with" &&
        (!folder || !folder->cursor_entry() || !choices_ || !open_with_))
        return unavailable(i18n::mark("No installed program supports this action and selection"));
    if ((invocation.command == "paste_link" || invocation.command == "create_link") &&
        (!folder || folder->is_collection()))
        return unavailable(i18n::mark("Use Show in Folder for file actions"));
    const bool writing = invocation.command == "paste_link" ||
                         invocation.command == "create_link" || invocation.command == "new_file" ||
                         invocation.command == "new_folder" || invocation.command == "rename" ||
                         invocation.command == "cut" || invocation.command == "paste" ||
                         invocation.command == "trash" || invocation.command == "erase" ||
                         invocation.command == "move_other_pane";
    if (sidebar_.focused() && (writing || invocation.command == "copy" ||
                               invocation.command == "copy_name" || invocation.command == "action"))
        return unavailable(i18n::mark("Use Show in Folder for file actions"));
    if (writing) {
        if (!folder)
            return unavailable(i18n::mark("No folder is open"));
        if (folder->is_archive())
            return unavailable(
                i18n::mark("Archive contents are read-only; extract the archive first"));
        if (folder->is_trash() && invocation.command != "erase" && invocation.command != "trash")
            return unavailable(i18n::mark("The trash only gives back: right click, Restore"));
        if (folder->is_collection() &&
            (invocation.command == "new_file" || invocation.command == "new_folder" ||
             invocation.command == "paste"))
            return unavailable(i18n::mark("Use Show in Folder for file actions"));
    }
    if (invocation.command == "action") {
        const auto found =
            std::ranges::find(actions_, argument<std::string>(invocation, "id"), &core::Action::id);
        const auto context = action_context(folder);
        if (found == actions_.end() || !core::action_matches(*found, context) ||
            (found->kind == core::Action::Kind::external && action_available_ &&
             !action_available_(*found, context)))
            return unavailable(
                i18n::mark("No installed program supports this action and selection"));
    }
    return {};
}

void Browser::execute_command(const core::CommandInvocation& invocation, Clock::time_point now) {
    const auto availability = command_availability(invocation);
    if (!availability.enabled) {
        show_message(availability.reason, false);
        return;
    }
    if (invocation.command == "chain") {
        sync_key_context();
        const auto context = key_context_;
        const auto operations = operations_;
        const auto navigation = path_navigation_generation_;
        for (const auto& step : invocation.steps) {
            if (!command_availability(step).enabled)
                break;
            execute_command(step, now);
            if (step.command == "quit" || step.command == "close_tab_or_quit")
                return;
            sync_key_context();
            if (key_context_ != context || operations_ != operations ||
                path_navigation_generation_ != navigation)
                break;
        }
        return;
    }
    const auto* descriptor = command_descriptor(invocation.command);
    if (auto request = navigation_request(invocation)) {
        if (pane().insights.is_open()) {
            // Insights owns its result rows and native controls; never move the
            // covered file view when a browsing motion reaches this page.
            using Direction = NavigationRequest::Direction;
            using NavigationTarget = NavigationRequest::Target;
            using Amount = NavigationRequest::Amount;
            ui::KeyEvent mapped;
            mapped.modifiers.ctrl = request->selection == SelectMode::keep;
            mapped.modifiers.shift = request->selection == SelectMode::extend;
            auto count = request->count;
            if (request->target == NavigationTarget::first ||
                request->target == NavigationTarget::last) {
                mapped.keysym =
                    request->target == NavigationTarget::first ? XKB_KEY_Home : XKB_KEY_End;
                count = 1;
            } else if (request->target != NavigationTarget::relative) {
                return;
            } else if (request->amount == Amount::page) {
                mapped.keysym =
                    request->direction == Direction::up ? XKB_KEY_Page_Up : XKB_KEY_Page_Down;
            } else {
                mapped.keysym =
                    request->direction == Direction::up || request->direction == Direction::previous
                        ? XKB_KEY_Up
                    : request->direction == Direction::down || request->direction == Direction::next
                        ? XKB_KEY_Down
                    : request->direction == Direction::left ? XKB_KEY_Left
                                                            : XKB_KEY_Right;
                if (request->amount == Amount::half_page) {
                    const auto distance =
                        navigation_distance(*request, pane().insights.list_bounds().height, 44);
                    count = static_cast<std::size_t>(distance < 0 ? -distance : distance);
                }
            }
            for (std::size_t i = 0; i < count; ++i)
                pane().insights.key(mapped);
            return;
        }
        if (const auto folder = current_folder())
            request->selection = folder->navigation_selection(request->selection);
        pane().columns.set_wrap_navigation(keyboard_config_.wrap);
        pane().grid.set_wrap_navigation(keyboard_config_.wrap);
        pane().details.set_wrap_navigation(keyboard_config_.wrap);
        switch (pane().mode) {
            case Mode::columns:
                pane().columns.navigate(*request);
                break;
            case Mode::grid:
                pane().grid.navigate(*request);
                break;
            case Mode::details:
                pane().details.navigate(*request);
                break;
        }
        info_pane_.clear_text_focus();
        redraw_();
        return;
    }
    if (invocation.command == "go_to" && invocation.args.contains("path")) {
        quick_look_.close();
        sidebar_.set_focused(false);
        open(core::expand_folder_path(argument<std::string>(invocation, "path")));
    } else if (invocation.command == "select_tab") {
        select_tab(static_cast<std::size_t>(argument<std::int64_t>(invocation, "index", 1) - 1));
    } else if (invocation.command == "enter_directory") {
        if (argument<bool>(invocation, "hovered")) {
            if (const auto folder = current_folder(); folder && folder->cursor_entry()) {
                if (keep_parent_column_ && pane().mode == Mode::columns) {
                    // The hovered folder can differ from persistent selection marks.
                    // Select it to unfold the child within the existing column tree.
                    folder->end_visual();
                    folder->set_cursor(folder->cursor(), SelectMode::replace);
                    pane().columns.enter_directory();
                } else {
                    open(folder->path_of(*folder->cursor_entry()));
                }
            }
            return;
        }
        switch (pane().mode) {
            case Mode::columns:
                pane().columns.enter_directory();
                break;
            case Mode::grid:
                pane().grid.enter_directory();
                break;
            case Mode::details:
                pane().details.enter_directory();
                break;
        }
    } else if (invocation.command == "new_file") {
        new_file(std::string{i18n::tr("New File")}, {});
    } else if (invocation.command == "sort") {
        const auto key = argument<std::string>(invocation, "key", "name");
        constexpr std::array names{
            "name",     "size",    "modified",    "type",        "created",     "accessed",
            "owner",    "group",   "permissions", "location",    "link_target", "dimensions",
            "duration", "bitrate", "video_codec", "audio_codec", "rating"};
        const auto found = std::ranges::find(names, key);
        if (invocation.args.contains("directories_first"))
            pane().details.set_directories_first(argument<bool>(invocation, "directories_first"));
        if (found != names.end())
            set_sort(static_cast<fs::SortKey>(std::distance(names.begin(), found)),
                     argument<bool>(invocation, "descending", sort_order().descending));
    } else if (invocation.command == "visual_select" || invocation.command == "visual_deselect") {
        if (const auto folder = current_folder()) {
            if (folder->visual_active())
                folder->end_visual(true);
            else
                folder->begin_visual(invocation.command == "visual_deselect");
            show_message(
                std::string{folder->visual_active()
                                ? (folder->visual_deselecting() ? i18n::tr("Visual deselect")
                                                                : i18n::tr("Visual select"))
                                : i18n::tr("Visual selection finished")},
                true);
        }
    } else if (invocation.command == "close_tab_or_quit") {
        if (area().tabs.size() > 1)
            close_tab(area().active);
        else if (close_window_)
            close_window_();
        else if (quit_)
            quit_();
    } else if (invocation.command == "find_content") {
        open_search_results({}, "content:");
    } else if (invocation.command == "cancel_search") {
        if (searching_results())
            search_action(SearchResults::Action::close);
    } else if (invocation.command == "open_trash") {
        open(fs::trash_path());
    } else if (invocation.command == "open_with") {
        open_with_palette();
    } else if (invocation.command == "paste_link" || invocation.command == "create_link") {
        const auto kind = argument<std::string>(invocation, "kind", "absolute");
        const auto link = kind == "relative" ? fs::LinkKind::relative
                          : kind == "hard"   ? fs::LinkKind::hard
                                             : fs::LinkKind::absolute;
        if (invocation.command == "paste_link")
            paste_links(link);
        else
            create_links(link);
    } else if (invocation.command == "reveal_link_target") {
        reveal_link_target();
    } else if (invocation.command == "clear_yank") {
        clipboard_ = {};
        clipboard_marks_ = {};
        if (system_.owned && system_.owned() && system_.clear)
            system_.clear();
        redraw_();
    } else if (invocation.command == "copy_value") {
        const auto folder = current_folder();
        if (!folder)
            return;
        const auto kind = argument<std::string>(invocation, "kind");
        std::vector<std::filesystem::path> paths;
        if (kind == "directory" || kind == "directory_url")
            paths.push_back(folder->path());
        else {
            const auto names = folder->selected_names();
            if (names.empty()) {
                if (const auto* entry = folder->cursor_entry())
                    paths.push_back(folder->path_of(*entry));
            } else
                for (const auto& entry : folder->entries())
                    if (std::ranges::find(names, entry.key()) != names.end())
                        paths.push_back(folder->path_of(entry));
        }
        std::string text;
        if (kind == "url" || kind == "directory_url")
            text = uri_list(paths);
        else
            for (const auto& path : paths) {
                if (!text.empty())
                    text += '\n';
                text += kind == "name"   ? path.filename().string()
                        : kind == "stem" ? path.stem().string()
                                         : path.string();
            }
        copy_text(std::move(text));
    } else if (invocation.command == "clear_selection") {
        if (const auto folder = current_folder()) {
            if (folder->visual_active())
                folder->end_visual(true);
            else
                folder->clear_marks();
        }
    } else if (argument<bool>(invocation, "persistent") &&
               (invocation.command == "toggle_selection" || invocation.command == "select_all" ||
                invocation.command == "invert_selection")) {
        if (const auto folder = current_folder()) {
            if (invocation.command == "toggle_selection")
                folder->toggle_mark();
            else if (invocation.command == "select_all")
                folder->select_all(true);
            else
                folder->invert_selection(true);
        }
        redraw_();
    } else if (invocation.command == "toggle_selection_next") {
        if (const auto folder = current_folder())
            folder->toggle_selection_next();
        redraw_();
    } else if (invocation.command == "find_name") {
        if (invocation.args.contains("query")) {
            const auto folder =
                pane().mode == Mode::details ? pane().details.root_folder() : current_folder();
            if (folder) {
                folder->set_find_query(argument<std::string>(invocation, "query"));
                find_name(argument<bool>(invocation, "backwards"), true);
            }
        } else
            open_name_find(argument<bool>(invocation, "backwards"));
    } else if (invocation.command == "find_next" || invocation.command == "find_previous") {
        find_name(invocation.command == "find_previous");
    } else if (invocation.command == "action") {
        run_action(argument<std::string>(invocation, "id"));
    } else if (invocation.command == "copy_name") {
        run_action("copy_name");
    } else if (invocation.command == "quit") {
        if (close_window_)
            close_window_();
        else if (quit_)
            quit_();
    } else if (descriptor->legacy_command == Command::none) {
        // These established view operations retain their existing geometry/selection behavior.
        ui::KeyEvent mapped;
        if (invocation.command == "select_all") {
            mapped.keysym = XKB_KEY_a;
            mapped.modifiers.ctrl = true;
        } else if (invocation.command == "invert_selection") {
            mapped.keysym = XKB_KEY_i;
            mapped.modifiers = {.ctrl = true, .shift = true};
        } else if (invocation.command == "toggle_selection") {
            mapped.keysym = XKB_KEY_space;
            mapped.modifiers.ctrl = true;
        } else if (invocation.command == "cancel") {
            mapped.keysym = XKB_KEY_Escape;
        } else if (invocation.command == "zoom_in") {
            mapped.keysym = XKB_KEY_plus;
            mapped.modifiers.ctrl = true;
        } else if (invocation.command == "zoom_out") {
            mapped.keysym = XKB_KEY_minus;
            mapped.modifiers.ctrl = true;
        } else if (invocation.command == "zoom_reset") {
            mapped.keysym = XKB_KEY_0;
            mapped.modifiers.ctrl = true;
        }
        if (mapped.keysym != XKB_KEY_NoSymbol) {
            if (sidebar_.focused() && invocation.command.starts_with("zoom_"))
                sidebar_.key(mapped);
            else
                browse_key(mapped, now);
        }
    } else {
        run(descriptor->legacy_command, now);
    }
}

void Browser::find_name(bool backwards, bool include_current) {
    const auto folder =
        pane().mode == Mode::details ? pane().details.root_folder() : current_folder();
    if (!folder)
        return;
    const bool found =
        pane().mode == Mode::details
            ? pane().details.find_next(folder->find_query(), backwards, include_current)
            : folder->find_next(backwards, include_current);
    if (!found)
        show_message(std::string{i18n::tr("No matching filename")}, false);
    else
        show_message(i18n::trf("Find: {}", folder->find_query()), true);
    redraw_();
}

void Browser::open_name_find(bool backwards) {
    const auto folder =
        pane().mode == Mode::details ? pane().details.root_folder() : current_folder();
    if (!folder)
        return;
    quick_look_.close();
    menu_.close();
    palette_.close();
    palette_use_ = PaletteUse::names;
    palette_.open_external(
        std::string{i18n::tr("Find a filename in this folder")},
        [this, weak = std::weak_ptr{folder}, backwards](const std::string& query) {
            const auto shown = weak.lock();
            if (!shown)
                return;
            shown->set_find_query(query);
            const auto count = pane().mode == Mode::details ? pane().details.find_match_count(query)
                                                            : shown->find_matches().size();
            std::vector<PaletteItem> items;
            if (count != 0)
                items.push_back({.id = "find:next",
                                 .label = std::string{i18n::tr("Find next filename")},
                                 .keys = {},
                                 .remember = false,
                                 .action = [this, backwards] { find_name(backwards, true); },
                                 .path = false,
                                 .quick_look = {},
                                 .open = {}});
            palette_.set_results(std::move(items),
                                 count == 0 ? std::string{i18n::tr("No matching filename")}
                                            : i18n::trf("{} matching filenames", count));
        });
    palette_.set_query(folder->find_query());
}
}  // namespace rummage::views
