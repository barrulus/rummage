#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "rummage/core/event_loop.hpp"
#include "rummage/core/worker_pool.hpp"
#include "rummage/fs/directory_model.hpp"
#include "rummage/fs/directory_watcher.hpp"
#include "rummage/fs/mime.hpp"
#include "rummage/fs/places.hpp"
#include "rummage/fs/transfer_queue.hpp"
#include "rummage/platform/extensions.hpp"
#include "rummage/theme/palette.hpp"
#include "rummage/ui/clipboard.hpp"
#include "rummage/ui/geometry.hpp"
#include "rummage/ui/icons.hpp"
#include "rummage/ui/renderer.hpp"
#include "rummage/ui/scroller.hpp"
#include "rummage/ui/seat.hpp"
#include "rummage/views/batch_rename_dialog.hpp"
#include "rummage/views/breadcrumb.hpp"
#include "rummage/views/clipboard_marks.hpp"
#include "rummage/views/column_view.hpp"
#include "rummage/views/command_palette.hpp"
#include "rummage/views/confirm_dialog.hpp"
#include "rummage/views/conflict_dialog.hpp"
#include "rummage/views/context_menu.hpp"
#include "rummage/views/details_view.hpp"
#include "rummage/views/drop_mark.hpp"
#include "rummage/views/error_dialog.hpp"
#include "rummage/views/file_clipboard.hpp"
#include "rummage/views/file_finder.hpp"
#include "rummage/views/grid_view.hpp"
#include "rummage/views/info_pane.hpp"
#include "rummage/views/insights_view.hpp"
#include "rummage/views/keymap.hpp"
#include "rummage/views/location_dialog.hpp"
#include "rummage/views/name_editor.hpp"
#include "rummage/views/pane.hpp"
#include "rummage/views/password_dialog.hpp"
#include "rummage/views/properties_dialog.hpp"
#include "rummage/views/quick_look.hpp"
#include "rummage/views/search_results.hpp"
#include "rummage/views/settings_dialog.hpp"
#include "rummage/views/shortcuts.hpp"
#include "rummage/views/shortcuts_overlay.hpp"
#include "rummage/views/sidebar.hpp"
#include "rummage/views/state.hpp"
#include "rummage/views/status_bar.hpp"
#include "rummage/views/tab_bar.hpp"
#include "rummage/views/terminal_panel.hpp"
#include "rummage/views/thumbnails.hpp"
#include "rummage/views/undo.hpp"

namespace rummage::views {

struct CommandAvailability;

// The window's content: the column view, the grid or the details table, one at a time, and Quick
// Look over them (Space opens it on the entry under the cursor; Space, Escape or a click close it;
// the other keys move the view underneath). Ctrl+1 shows the columns, Ctrl+2 the grid, Ctrl+3
// the details. The info pane shows what is selected in all three: after the last column, at the
// right of the grid and the details, where Ctrl+I shows or hides it. The grid and the details show
// the folder of the focused column, and the columns come back with that folder focused: the same
// folder object passes between them, so the cursor, the selection and the types sniffed so far
// stay. Above the view, the breadcrumb shows the folder's path, every step a way up. The sidebar at
// the left lists the places (set_places); Ctrl+B shows or hides it, F6 moves the keyboard into it
// and back, and a place chosen there opens in the view shown. Enter or a double click on a file
// hands the selected files to the open handler (their default applications); on a folder, the
// view goes into it. F2 renames the entry under the cursor in place, Ctrl+Shift+N makes a new
// folder and edits its name; both on a worker, never replacing anything. Ctrl+C and Ctrl+X take
// the selection (cut entries fade until pasted; Escape keeps them), Ctrl+V copies or moves it
// into the folder shown, on the transfer thread, with progress in the status bar and a question
// on a card for every name taken. Delete moves the selection to the trash (freedesktop), on the
// same thread; the cursor goes on to the entry after it. Shift+Delete (Delete in the trash folder)
// deletes it for good and "Empty Trash" empties every trash, after a card that says how much goes.
// A right click (or the Menu key, Shift+F10)
// opens a context menu with the same actions, "Open With" and "New File". Alt+Left and Alt+Right
// (the mouse's back and forward buttons) go through the folders opened, Ctrl+H shows the hidden
// files. Entries are dragged out of any view (to rummage or another program, which only copies
// them) and dropped onto a folder, a view, a step of the breadcrumb or a place of the sidebar.
//
// Drag and drop as the app connects it (Wayland's wl_data_device); tests give a fake. Without it
// nothing is dragged out and nothing dropped in.
struct DragAndDrop {
    using Format = SystemClipboard::Format;
    using Done = SystemClipboard::Done;

    // Starts dragging these formats from the button press still held; the app shows
    // Browser::draw_drag_icon() under the pointer.
    std::function<void(std::vector<Format> formats)> start;
    // Ends rummage's drag without a drop (Escape).
    std::function<void()> cancel;
    // The drag over the window: its types, the actions its source allows (ui::kDndCopy,
    // ui::kDndMove) and the one agreed for the drop.
    std::function<std::vector<std::string>()> types;
    std::function<std::uint32_t()> source_actions;
    std::function<std::uint32_t()> action;
    // Where the pointer is: type taken (nullopt: nothing), with actions, preferred first.
    std::function<void(std::optional<std::string> type, std::uint32_t actions,
                       std::uint32_t preferred)>
        accept;
    // After a drop: reads one type of it, then it is done.
    std::function<void(std::string type, Done done)> read;
    // After a drop of rummage's own drag: done with it unread.
    std::function<void()> finish;
    // The modifiers held now (Ctrl copies, Shift moves).
    std::function<ui::Modifiers()> modifiers;
};

// Disks as the app connects them (udisks2); tests give a fake. Without it nothing is mounted,
// unmounted or ejected from rummage.
struct Devices {
    using Done = std::function<void(const std::string& error)>;  // empty: it worked
    using Mounted =
        std::function<void(const std::filesystem::path& where, const std::string& error)>;

    std::function<void(const std::string& volume, Mounted done)> mount;
    std::function<void(const std::string& volume, Done done)> unmount;
    // Every file system on the volume's drive unmounted, then the drive powered off.
    std::function<void(const std::string& volume, Done done)> eject;
    std::function<void(const std::string& volume, std::string password, Mounted done)> unlock{};
    std::function<void(const std::string& encrypted, Done done)> lock{};
};

// Network folders as the app connects them (gvfs): remote bookmarks mounted by their URI; tests
// give a fake. Without it a remote bookmark says it cannot be mounted.
struct Remotes {
    using Done = Devices::Done;
    using Mounted = Devices::Mounted;

    // What a mount asks the person; the Browser answers on its cards.
    struct Prompts {
        std::function<void(const LoginRequest& request,
                           std::function<void(std::optional<Login> login)> answer)>
            login;
        // choices[0] goes on; nullopt gives up.
        std::function<void(const std::string& message, const std::vector<std::string>& choices,
                           std::function<void(std::optional<std::size_t> choice)> answer)>
            question;
        std::function<void()> cancel;  // the server stopped waiting: the cards close
    };

    // An error of "cancelled": the person gave up, nothing to report.
    std::function<void(const std::string& uri, Prompts prompts, Mounted done)> mount;
    std::function<void(const std::string& uri, Done done)> unmount;
};

// Loop thread only. Must not outlive the loop, pool or watcher.
class Browser {
    friend class FilePicker;  // Picker validation uses the browser’s cancellable I/O pool.
public:
    using Clock = ui::Scroller::Clock;

    using Mode = ViewMode;

    // thumbnails: the cache all file views take their thumbnails from; nullptr shows icons only.
    Browser(core::EventLoop& loop, core::WorkerPool& pool, fs::DirectoryWatcher& watcher,
            std::shared_ptr<const fs::MimeDatabase> mime, std::function<void()> redraw,
            std::function<void(ui::CursorShape)> set_cursor,
            std::shared_ptr<const thumbs::Cache> thumbnails = nullptr);
    ~Browser();
    void toggle_terminal();
    void focus_terminal();

    [[nodiscard]] bool terminal_focused() const {
        return embedded_terminal_.visible() && embedded_terminal_.focused();
    }

    [[nodiscard]] TerminalPanel& terminal_panel() { return embedded_terminal_; }

    void terminal_workflow(int kind);
    static bool terminal_workflow_available(int kind);

    Browser(const Browser&) = delete;
    Browser& operator=(const Browser&) = delete;
    Browser(Browser&&) = delete;
    Browser& operator=(Browser&&) = delete;

    // directory, no cursor, in the current mode.
    void open(const std::filesystem::path& directory);

    // folder in the current mode with the cursor on child (a name; empty: none), as when going
    // up: the columns focus the column showing folder when there is one.
    void go_to(const std::filesystem::path& folder, const std::string& child);

    // The columns from root down to target (see ColumnView::reveal); switches to the columns.
    void reveal(const std::filesystem::path& root, const std::filesystem::path& target);

    // Show each existing item selected in its parent, grouped into tabs on the active pane.
    // Checks paths on workers. Keep the first requested folder focused. details opens
    // independent Properties windows when a host is installed, otherwise the expanded info pane.
    void show_items(const std::vector<std::filesystem::path>& items, bool details);

    void set_mode(Mode mode);

    using Step = HistoryStep;

    static constexpr std::size_t kHistorySize = 100;

    // Alt+Left, Alt+Right and the mouse's side buttons: the folder opened before this one, or
    // after it, with the cursor where it was. Every folder the keyboard goes into is a step
    // (in the columns, the focused column's); opening one after going back drops the steps
    // ahead. A folder that no longer exists is left out of the history, with a message.
    void back();
    void forward();

    [[nodiscard]] const std::vector<Step>& history() const noexcept { return pane().history; }

    // Where history() is now.
    [[nodiscard]] std::size_t history_index() const noexcept { return pane().here; }

    // Ctrl+H: dotfiles listed in every view of the active tab, or left out (at start). Left out,
    // they leave the selection, so nothing acts on what is not seen, and the cursor moves off them;
    // the hidden folders on the way to the one shown stay.
    void set_show_hidden(bool show, bool announce = true);

    void set_vertical_columns(bool vertical) {
        vertical_columns_ = vertical;
        redraw_();
    }

    void set_gallery(bool gallery) {
        gallery_ = gallery;
        redraw_();
    }

    [[nodiscard]] bool gallery() const { return gallery_; }

    void set_show_extensions(bool show) {
        show_extensions_ = show;
        redraw_();
    }

    [[nodiscard]] bool shows_extensions() const { return show_extensions_; }

    void set_show_thumbnails(bool show) {
        show_thumbnails_ = show;
        redraw_();
    }

    [[nodiscard]] bool shows_thumbnails() const { return show_thumbnails_; }

    void set_entry_filter(fs::Listing::Predicate filter);
    // Live filename substring filter, combined with the picker's type restrictions.
    void set_name_filter(std::string text);

    [[nodiscard]] const std::string& name_filter() const { return pane().filter_field.text(); }

    [[nodiscard]] bool filtering() const { return filter_focused_; }

    void blur_filter() {
        filter_focused_ = false;
        redraw_();
    }

    [[nodiscard]] const ui::Rect& filter_bounds() const { return filter_bounds_; }

    [[nodiscard]] const ui::Rect& search_button_bounds() const { return search_button_bounds_; }

    [[nodiscard]] const ui::Rect& new_folder_bounds() const { return new_folder_bounds_; }

    [[nodiscard]] bool has_overlay() const {
        return errors_.is_open() || extension_output_.is_open() || password_.is_open() ||
               mount_password_.is_open() || location_.is_open() || conflict_.is_open() ||
               confirm_.is_open() || palette_.is_open() || menu_.is_open() || editor_.active() ||
               shortcuts_.is_open() || quick_look_.is_open() || properties_.is_open();
    }

    [[nodiscard]] std::shared_ptr<Folder> picker_folder() const { return current_folder(); }

    [[nodiscard]] bool shows_hidden() const noexcept { return pane().show_hidden; }

    // The active tab's order, the same in its views and folders: from the context
    // menu's "Sort By", or a click on a title of the details.
    void set_sort(fs::SortKey key, bool descending);

    // The tab shown's lists' rows (columns and details) and grid cells: Ctrl+plus/minus/0,
    // Ctrl+wheel (ROADMAP 8.1), each tab its own; a new tab takes the one it comes from. Indexes
    // into kListSizes and kGridIconSizes.
    void set_list_size(std::size_t index);
    void set_grid_size(std::size_t index);
    // The index of a grid icon size in pixels (the usual one when it is not one of them).
    [[nodiscard]] static std::size_t grid_index(std::int32_t pixels);

    [[nodiscard]] const fs::SortOrder& sort_order() const noexcept {
        return pane().details.order();
    }

    [[nodiscard]] Mode mode() const noexcept { return pane().mode; }

    // Preview visibility shared by all views. Explicit Show overrides automatic hiding.
    void set_info_visible(bool visible);

    [[nodiscard]] bool info_visible() const noexcept { return info_visible_; }

    void set_info_auto_hide(bool enabled);

    [[nodiscard]] bool info_auto_hide() const noexcept { return info_auto_hide_; }

    [[nodiscard]] bool info_shown() const;

    [[nodiscard]] ui::Rect selection_count_bounds() const { return area().selection_count; }

    // The sidebar (shown at start; left out when the window is too narrow for it).
    void set_sidebar_visible(bool visible);

    // Apply per-window runtime flags after publishing the complete keymap configuration.
    void set_keyboard_config(const core::Config::Keyboard& config) {
        const bool type_jump =
            config.preset == "yazi" && !config.type_to_jump_explicit ? false : config.type_to_jump;
        if (keyboard_config_.preset != config.preset || keyboard_config_.vim != config.vim ||
            keyboard_config_.wrap != config.wrap || keyboard_config_.type_to_jump != type_jump ||
            keyboard_config_.type_to_jump_explicit != config.type_to_jump_explicit)
            cancel_key_sequence();
        keyboard_config_ = config;
        keyboard_config_.type_to_jump = type_jump;
        clear_type_jump();
    }

    [[nodiscard]] const std::string& type_jump_prefix() const { return type_jump_prefix_; }

    void set_sidebar_config(const core::Config::Sidebar& config) {
        sidebar_.set_expand_folders(config.expand_folders);
        sidebar_.set_organization(config.order.value_or(sidebar_.order()),
                                  config.hidden.value_or(sidebar_.hidden()), sidebar_.collapsed());
    }

    std::vector<MenuItem> sidebar_menu();
    std::vector<MenuItem> sidebar_organization_items(const fs::Place& place);

    // The pointer's shape over a window point, as last drawn: a hand over what a click acts on
    // (buttons, the path's crumbs, an eject icon, "More details"), the text cursor over a name
    // being edited, the arrow elsewhere. The resize arrows are the views' own.
    [[nodiscard]] ui::CursorShape cursor_at(float x, float y) const;

    // What is remembered from one start to the next (ROADMAP 7.5a); the window's part is main's.
    [[nodiscard]] State state();
    // Before open(): the view comes up in the remembered mode; afterwards, as if chosen.
    void apply(const State& state);
    // At a start without a folder, after apply() and instead of open(): the tabs as they were
    // left (State::tabs), the one shown then shown again; folders gone meanwhile are left out.
    // false when none is left: open() the start folder then.
    bool restore_session(const State& state);
    void toggle_split();

    void set_keep_parent_column(bool enabled) {
        keep_parent_column_ = enabled;
        redraw_();
    }

    void set_preview_in_sidebar(bool enabled) {
        preview_in_sidebar_ = enabled;
        redraw_();
    }

    bool preview_in_sidebar() const { return preview_in_sidebar_; }

    void set_settings_handler(std::filesystem::path path, std::function<void()> open_file,
                              std::function<void(const core::ConfigResult&)> applied) {
        config_path_ = std::move(path);
        open_config_ = std::move(open_file);
        settings_applied_ = std::move(applied);
    }

    void open_settings();

    SettingsDialog& settings_dialog() { return settings_; }

    void open_view_menu(float x, float y, bool keyboard = false);
    void focus_pane(std::size_t index);
    void switch_pane();
    void swap_panes();
    void set_stacked(bool stacked);
    void set_split_ratio(float ratio);
    void open_in_other_pane(const std::filesystem::path& directory);
    void transfer_to_other_pane(bool move);

    void set_panes_enabled(bool enabled) {
        panes_enabled_ = enabled;
        if (!enabled)
            split_visible_ = false;
    }

    [[nodiscard]] bool split_visible() const { return split_visible_; }

    [[nodiscard]] bool stacked() const { return stacked_; }

    [[nodiscard]] float split_ratio() const { return split_ratio_; }

    [[nodiscard]] std::size_t active_pane() const { return active_area_; }

    [[nodiscard]] ui::Rect pane_bounds(std::size_t index) const {
        return index < areas_.size() && areas_[index] ? areas_[index]->bounds : ui::Rect{};
    }

    [[nodiscard]] ui::Rect divider_bounds() const { return divider_; }

    [[nodiscard]] ui::Rect shared_preview_bounds() const { return shared_info_bounds_; }

    [[nodiscard]] ui::Rect sidebar_preview_divider_bounds() const {
        return sidebar_preview_divider_;
    }

    [[nodiscard]] ui::Rect sort_bounds() const { return sort_bounds_; }

    [[nodiscard]] ui::Rect view_menu_bounds() const { return view_menu_bounds_; }

    [[nodiscard]] ui::Rect settings_bounds() const { return status_bar_.settings_bounds(); }

    [[nodiscard]] ui::Rect insights_bounds() const { return insights_bounds_; }

    bool restore_tabs(const std::vector<State::Tab>& tabs, std::size_t shown);

    [[nodiscard]] ui::Rect sidebar_toggle_bounds() const { return sidebar_toggle_bounds_; }

    [[nodiscard]] bool sidebar_visible() const noexcept { return sidebar_visible_; }

    // What the sidebar lists.
    void set_places(std::vector<fs::Place> places);

    // Opens files (directory's entries, never folders, types filled in where known). Without
    // one, Enter on a file does nothing.
    using OpenHandler =
        std::function<void(const std::filesystem::path& directory, std::vector<fs::Entry> files)>;

    void set_open_handler(OpenHandler open) { open_ = std::move(open); }

    // An application "Open With" offers.
    struct AppChoice {
        std::string id;
        std::string name;
        bool is_default{false};
    };

    // The applications for entry, handed to done later on the loop thread; and opening files
    // with one of them. Without them the menu has no "Open With".
    using ChoicesHandler =
        std::function<void(const std::filesystem::path& directory, fs::Entry entry,
                           std::function<void(std::vector<AppChoice>)> done)>;
    using OpenWithHandler = std::function<void(const std::filesystem::path& directory,
                                               std::vector<fs::Entry> files, std::string app_id)>;

    void set_open_with_handlers(ChoicesHandler choices, OpenWithHandler open_with) {
        choices_ = std::move(choices);
        open_with_ = std::move(open_with);
    }

    void set_application_chooser_handlers(ChoicesHandler all, OpenWithHandler make_default) {
        all_choices_ = std::move(all);
        make_default_ = std::move(make_default);
    }

    // Opens a terminal in a folder (F4, "Open in Terminal"). Without one, neither is there.
    using TerminalHandler = std::function<void(const std::filesystem::path& directory)>;

    void set_terminal_handler(TerminalHandler terminal) { terminal_ = std::move(terminal); }

    // Lets the user choose a folder, starting in start (Rummage's own folder chooser, a process
    // of its own): chosen(folder) when one was chosen, nothing when cancelled. Without one, a
    // bookmark's "Choose Folder…" is not there.
    using FolderChooser = std::function<void(const std::filesystem::path& start,
                                             std::function<void(std::filesystem::path)> chosen)>;

    void set_folder_chooser(FolderChooser chooser) { folder_chooser_ = std::move(chooser); }

    // A program the user opened may not run yet (no execute bit): the card asks, and
    // allow_and_run() is called on "Allow and Run" (issue #17).
    void ask_to_run(const std::filesystem::path& program, std::function<void()> allow_and_run);

    void set_picker_mode(bool picker) {
        picker_mode_ = picker;
        if (picker)
            info_pane_.set_insights_handler({});
        else
            info_pane_.set_insights_handler(
                [this](const std::filesystem::path& path) { show_insights(path); });
    }

    using ActionHandoff = std::function<void(const core::Action&, const core::ActionContext&)>;

    void set_action_handoff(
        ActionHandoff handoff,
        std::function<bool(const core::Action&, const core::ActionContext&)> available) {
        action_handoff_ = std::move(handoff);
        action_available_ = std::move(available);
    }

    void show_action_result(std::string message, bool error) {
        show_message(message.substr(0, message.find('\n')), error);
        if (error)
            errors_.push(std::move(message));
    }

    [[nodiscard]] ErrorDialog& action_errors() { return errors_; }

    void set_actions(std::span<const core::Action> custom);
    void set_extensions(const core::Config::Extensions& config);

    [[nodiscard]] ErrorDialog& extension_output() { return extension_output_; }

    void set_context_menu(core::MenuLayout layout);

    // Where "New File" takes its templates from: fs::templates_dir() unless set (tests).
    void set_templates_dir(std::filesystem::path directory) {
        templates_dir_ = std::move(directory);
    }

    // A line in the status bar for a few seconds (what opening a file did).
    void show_message(std::string text, bool error) {
        if (searching_results())
            pane().search_results->message(text);
        if (error)
            start_motion(core::MotionEvent::invalid_operation);
        status_bar_.show_message(std::move(text), error);
    }

    void set_motion_config(const core::MotionConfig& config) {
        motion_.configure(config);
        redraw_();
    }

    void set_reduced_motion(bool reduced) {
        motion_.set_system_reduced(reduced);
        settings_.set_system_reduced(reduced);
        redraw_();
    }

    [[nodiscard]] const ui::Motion& motion() const noexcept { return motion_; }

    void draw(ui::Renderer& renderer, const ui::Rect& bounds, const theme::Palette& palette,
              ui::IconSet& icons, Clock::time_point now);

    [[nodiscard]] bool animating() const;
    // Persistent effects use a separate, capped timer; transient input motion remains frame paced.
    [[nodiscard]] std::optional<std::chrono::milliseconds> ambient_interval() const;

    void set_effects_active(bool active) {
        if (!active)
            cancel_key_sequence();
        if (effects_active_ != active)
            ambient_tick_ = {};
        effects_active_ = active;
    }

    void pointer(const ui::PointerEvent& event, Clock::time_point now);
    // false when event did nothing: no shortcut (shortcuts()) where the keyboard is.
    bool key(const ui::KeyEvent& event, Clock::time_point now);
    void cancel_key_sequence();
    // Explicit application controls which remain available to a focused input owner.
    [[nodiscard]] Command owner_command(const ui::KeyEvent& event) const;
    [[nodiscard]] std::optional<ui::KeyEvent> resolve_component_key(const ui::KeyEvent& event,
                                                                    InputComponent component,
                                                                    Clock::time_point now);

    void set_close_window(std::function<void()> close) { close_window_ = std::move(close); }

    void set_picker_control_handler(std::function<void(const core::CommandInvocation&)> handler) {
        picker_control_ = std::move(handler);
    }

    [[nodiscard]] bool key_sequence_pending() const { return key_resolver_.pending(); }

    // Shared validated command path for bindings and command presentation.
    void execute_command(const core::CommandInvocation& invocation, Clock::time_point now);
    [[nodiscard]] CommandAvailability command_availability(
        const core::CommandInvocation& invocation) const;

    // The view shown is still loading, its thumbnails are being made, or a new folder or a rename
    // is on its way (snapshots, tests).
    [[nodiscard]] bool loading() const;

    // Tabs within the active browsing area; the bar above the path shows them while there are two
    // or more. Ctrl+T: a new tab on the folder shown, in the same view, shown at once.
    void new_tab();
    // A new tab on directory, right after the one shown; shown, or left behind it (a middle
    // click on a folder).
    void open_tab(const std::filesystem::path& directory, bool show);
    // "Open in New Tab(s)": folders behind the tab shown, in their order.
    void open_tabs(const std::vector<std::filesystem::path>& folders);
    // Ctrl+W, a tab's ×, a middle click on it: the tab closes; the last one stays.
    void close_tab(std::size_t index);
    void reopen_tab();
    static constexpr std::size_t kMaxClosedTabs = 16;
    [[nodiscard]] std::size_t closed_tab_count() const;
    // A click on a tab, Ctrl+Tab, Ctrl+Shift+Tab, Alt+1…9.
    void select_tab(std::size_t index);

    [[nodiscard]] std::size_t tab_count() const noexcept { return area().tabs.size(); }

    [[nodiscard]] std::size_t active_tab() const noexcept { return area().active; }

    // Each tab's name: its folder's (Home, Trash, / for the root).
    [[nodiscard]] std::vector<std::string> tab_titles() const;

    [[nodiscard]] TabBar& tab_bar() noexcept { return area().tab_bar; }

    // The pane shown (a tab, ROADMAP 9.1): its views, mode and history.
    [[nodiscard]] Pane& pane() noexcept { return *area().tabs[area().active]; }

    [[nodiscard]] const Pane& pane() const noexcept { return *area().tabs[area().active]; }

    [[nodiscard]] ColumnView& columns() noexcept { return pane().columns; }

    [[nodiscard]] GridView& grid() noexcept { return pane().grid; }

    [[nodiscard]] DetailsView& details() noexcept { return pane().details; }

    [[nodiscard]] QuickLook& quick_look() noexcept { return quick_look_; }

    [[nodiscard]] InfoPane& info_pane() noexcept { return info_pane_; }

    [[nodiscard]] Sidebar& sidebar() noexcept { return sidebar_; }

    [[nodiscard]] Breadcrumb& breadcrumb() noexcept { return area().breadcrumb; }

    [[nodiscard]] StatusBar& status_bar() noexcept { return status_bar_; }

    [[nodiscard]] ShortcutsOverlay& shortcuts_overlay() noexcept { return shortcuts_; }

    [[nodiscard]] NameEditor& name_editor() noexcept { return editor_; }

    // F2: edits the name of the entry under the cursor (nothing without one).
    void start_rename();

    [[nodiscard]] BatchRenameDialog& batch_rename_dialog() noexcept { return batch_rename_; }

    // Ctrl+Shift+N: makes "New Folder" (or "New Folder 2"...) in the folder shown, puts the cursor
    // on it and edits its name.
    void new_folder();

    // Ctrl+C, Ctrl+X: the selection (or the entry under the cursor) is what Ctrl+V will copy or
    // move.
    void take_selection(bool cut);

    // Ctrl+C on Quick Look's text page: text on the clipboard (no files any more). message:
    // what the status bar says; empty: how many characters or lines.
    void copy_text(std::string text, std::string message = {});

    // Ctrl+Shift+C: the path of the folder shown, as text on the clipboard.
    void copy_path();

    // Ctrl+V: copies or moves what was taken into the folder shown; when another program holds
    // the clipboard, the files it offers (x-special/gnome-copied-files, else text/uri-list).
    void paste();

    // The system clipboard: Ctrl+C and Ctrl+X offer the files there too, Ctrl+V reads it, and
    // Ctrl+V in a name's field pastes its text.
    void set_system_clipboard(SystemClipboard clipboard) { system_ = std::move(clipboard); }

    // Another program took ownership: future pastes must read the system offer.
    void clipboard_lost();
    // A replacement offer arrived: retain source marks only for the same files and operation.
    void clipboard_changed();

    // Drag and drop: a press on an entry moved this far starts a drag of it (of the selection,
    // when it is selected).
    static constexpr float kDragThreshold = 6.0F;
    // The image under the pointer while dragging, in logical pixels.
    static constexpr std::int32_t kDragIconWidth = 220;
    static constexpr std::int32_t kDragIconHeight = 40;
    // How close to the top or bottom of a view a drag scrolls it.
    static constexpr float kAutoScrollEdge = 40.0F;

    void set_drag_and_drop(DragAndDrop dnd) { dnd_ = std::move(dnd); }

    // Another window of this process keeps the drag's local operation choices.
    void adopt_drag(const Browser& source) { drag_ = source.drag_; }

    // A drag over the window, from rummage or another program.
    void drop_event(const ui::DropEvent& event);

    // rummage's drag ended (dropped somewhere or not).
    void drag_ended();

    // rummage is dragging entries.
    [[nodiscard]] bool dragging() const noexcept { return drag_.has_value(); }

    // A press on empty space (or on an entry's row away from its icon and name) moved past
    // kDragThreshold draws a rubber band: what it touches is selected, with Ctrl added to what
    // was selected. Beyond the top or bottom of its list the list scrolls under it.
    [[nodiscard]] bool banding() const noexcept { return band_.has_value(); }

    // The image under the pointer: the first entry's icon and name, or how many there are.
    void draw_drag_icon(ui::Renderer& renderer, const ui::Rect& bounds,
                        const theme::Palette& palette, ui::IconSet& icons) const;

    // Ctrl+D, "Add to Sidebar" and folders dropped by the bookmarks: added to the GTK bookmarks
    // (the sidebar's, and other programs' file choosers), on a worker, one change at a time.
    // Folders already there and anything not a folder are left out, with a message.
    void add_to_sidebar(std::vector<std::filesystem::path> folders);

    // "Remove from Sidebar" on a bookmark.
    void remove_from_sidebar(const std::filesystem::path& folder);
    // A bookmark renamed (an empty label: the folder's own name), pointed to another folder
    // (keeping its label and place; refused when that folder has one already), moved among the
    // shown bookmarks (-1 up, +1 down). Through the same queue as add_to_sidebar().
    void rename_bookmark(const std::filesystem::path& folder, std::string label);
    void repoint_bookmark(const std::filesystem::path& from, std::filesystem::path to);
    void move_bookmark(const std::filesystem::path& folder, int step);

    // A remote bookmark's line goes from the bookmarks file; label names it in the message.
    void remove_remote_from_sidebar(const std::string& uri, const std::string& label);

    // The bookmarks file: fs::bookmarks_file() unless set (tests).
    void set_bookmarks_file(std::filesystem::path file) { bookmarks_file_ = std::move(file); }

    // Runs once the bookmarks file was written: the app reads the places again.
    void set_places_reload(std::function<void()> reload) { places_reload_ = std::move(reload); }

    void set_devices(Devices devices) { devices_ = std::move(devices); }

    void set_remotes(Remotes remotes) { remotes_ = std::move(remotes); }

    // A place chosen in the sidebar: opened, after mounting a disk or a network folder that is
    // not mounted.
    enum class PlaceDestination { current, tab, window };
    void open_place(const fs::Place& place,
                    PlaceDestination destination = PlaceDestination::current);

    void set_new_window_handler(std::function<void(const std::filesystem::path&)> handler) {
        new_window_ = std::move(handler);
    }

    // A disk's place: mounted (then opened, when open), unmounted, or ejected (unmounted and
    // powered off, the view going home first when it shows that disk), with a message.
    void mount_place(const fs::Place& place, bool open,
                     std::function<void(const std::filesystem::path&)> ready = {});
    void unmount_place(const fs::Place& place);
    void eject_place(const fs::Place& place);

    // A remote bookmark's place: mounted through gvfs (asking for a password on a card when the
    // server wants one; then opened, when open), or unmounted, the view leaving it first.
    void mount_remote(const fs::Place& place, bool open,
                      std::function<void(const std::filesystem::path&)> ready = {});
    void unmount_remote(const fs::Place& place);
    void open_mounted_folder(const std::shared_ptr<Folder>& origin,
                             const std::filesystem::path& where);

    // Ctrl+L: the card that goes to a folder or a server, the folder shown in it to start with.
    void open_location();
    std::string navigate_path(const std::string& text);

    // Goes where text leads (fs::parse_location): opens a folder, or mounts and opens a server,
    // adding it to the sidebar first when add. Returns what is wrong with text; empty when it went.
    std::string go_to(std::string_view text, bool add);

    // Where a drop would go now, as the views mark it.
    [[nodiscard]] const DropMark& drop_mark() const noexcept { return drop_mark_; }

    // Delete: moves the selection (or the entry under the cursor) to the trash, and the cursor to
    // the entry after it.
    void trash();

    // Where Delete puts what is on the home trash's disk: fs::home_trash() unless set (tests).
    void set_home_trash(std::filesystem::path trash) { home_trash_ = std::move(trash); }

    // The context menu at (x, y): the selection's when there is one, else the folder's. From the
    // keyboard (Menu, Shift+F10), by the cursor's entry.
    void open_menu(float x, float y, bool keyboard);
    void open_menu_from_keyboard();

    [[nodiscard]] ContextMenu& context_menu() noexcept { return menu_; }

    // Ctrl+K (ROADMAP 8a): the command palette with palette_items(), the recently used first.
    void open_palette();

    // What the palette offers now: every command that can be used here (the shortcuts' and the
    // menus'), each going the way its key or menu item goes; the sidebar's places ("Go to …");
    // the other tabs ("Tab 2: …").
    [[nodiscard]] std::vector<PaletteItem> palette_items();

    [[nodiscard]] CommandPalette& command_palette() noexcept { return palette_; }

    // The palette's recently used items, most recent first (state.toml).
    [[nodiscard]] const std::vector<std::string>& palette_recent() const noexcept {
        return palette_recent_;
    }

    // Optional quick finder: a palette for jumping to a result. Ctrl+F opens Search Results.
    void open_finder();
    void open_search_results(std::filesystem::path root = {}, std::string query = {},
                             std::optional<bool> hidden = {});
    void open_saved_searches(bool remove = false);
    void search_action(SearchResults::Action action);

    [[nodiscard]] SearchResults* search_results() const { return pane().search_results.get(); }

    [[nodiscard]] bool searching_results() const {
        return pane().search_results && pane().search_results->is_open();
    }

    void settle_search_preview();
    void sync_search_results(Pane& target);
    void show_search_folder();
    SearchResults::Snapshot search_snapshot() const;
    void open_pattern();
    void create_links(fs::LinkKind kind = fs::LinkKind::absolute);
    void paste_links(fs::LinkKind kind);
    void reveal_link_target();
    using PropertiesHandler =
        std::function<void(const std::filesystem::path&, bool, bool, const std::string&)>;

    void set_auxiliary_windows(std::function<void()> settings, PropertiesHandler properties) {
        settings_window_ = std::move(settings);
        properties_window_ = std::move(properties);
    }

    void open_properties(const std::filesystem::path& path, bool editable = true,
                         bool drive = false, std::string label = {});
    void properties_changed(const std::filesystem::path& path);

    [[nodiscard]] bool file_operations_pending() const {
        return operations_ > 0 || transfers_.pending() > 0 || batch_rename_running_ ||
               properties_.saving() || settings_.busy();
    }

    void move_into_new_folder();
    void group_paths(const std::filesystem::path& destination,
                     std::vector<std::filesystem::path> paths);
    void extract_dropped_archive(const std::filesystem::path& archive,
                                 const std::filesystem::path& destination);
    void reset_folder_view();
    [[nodiscard]] bool has_custom_folder_view() const;

    void set_pattern_selection_enabled(bool enabled) { pattern_selection_enabled_ = enabled; }

    // While finding files: the finder (tests); nullptr otherwise.
    [[nodiscard]] FileFinder* file_finder() noexcept { return finder_.get(); }

    // What happens once a file found is shown: nothing more, Quick Look, or its application.
    enum class FoundAction : std::uint8_t { show, quick_look, open };

    // Shows root/relative in the view: the columns unfold down to it (from their first folder
    // when it is inside it), the grid and the details open its folder; the cursor on it. Then
    // after, once it is there (settle_found()).
    void show_found(const std::filesystem::path& root, const std::string& relative,
                    FoundAction after);

    // Runs show_found()'s action once its folder is shown with the cursor on the file; draw()
    // calls it, tests too. A key or a click meanwhile forgets it.
    void settle_found(Clock::time_point now);

    // Quits rummage (the palette's "Quit"; Ctrl+Q is the app's). Without one, no "Quit".
    void set_quit_handler(std::function<void()> quit) { quit_ = std::move(quit); }

    // "New File": makes name (from a template when from is set) in the folder shown, puts the
    // cursor on it and edits its name.
    void new_file(const std::string& name, const std::filesystem::path& from);

    // Shift+Delete, and Delete in the trash folder: asks on a card (how many items, how many MB),
    // then deletes the selection (or the entry under the cursor) for good with its darktable
    // sidecars, on the transfer thread; the cursor goes on to the entry after it.
    void erase();

    // "Empty Trash": asks on a card, then deletes everything in every trash for good.
    void empty_trash();

    [[nodiscard]] ConfirmDialog& confirm_dialog() noexcept { return confirm_; }

    [[nodiscard]] ConfirmDialog& password_dialog() noexcept { return password_; }

    [[nodiscard]] PasswordDialog& mount_password_dialog() noexcept { return mount_password_; }

    [[nodiscard]] LocationDialog& location_dialog() noexcept { return location_; }

    void show_properties();
    void show_insights(std::filesystem::path path = {},
                       std::optional<InsightsView::View> initial = {});

    [[nodiscard]] InsightsView& insights_view() noexcept { return pane().insights; }

    [[nodiscard]] PropertiesDialog& properties_dialog() noexcept { return properties_; }

    // In the trash folder: puts the selection (or the entry under the cursor) back where it was,
    // with its darktable sidecars, and the cursor on the entry after it.
    void restore();

    // Ctrl+Z: undoes the last operation on files (a rename, a new folder or file, a copy, a move,
    // a trashing, a restore) by doing its inverse: copies and new entries go to the trash, never
    // deleted. Ctrl+Shift+Z: undoes the undo. Only the last one, while rummage runs.
    void undo();
    void redo();

    // What Ctrl+Z would undo, and Ctrl+Shift+Z redo.
    [[nodiscard]] const std::optional<FileOperation>& last_operation() const noexcept {
        return undo_;
    }

    [[nodiscard]] const std::optional<FileOperation>& undone_operation() const noexcept {
        return redo_;
    }

    // Stops the transfer running (the status bar's ×).
    void cancel_transfer();
    void open_transfers();
    void open_transfer_task(std::uint64_t id);
    void cancel_transfer_task(std::uint64_t id);

    [[nodiscard]] std::vector<fs::TransferTask> transfer_tasks() const {
        return transfers_.tasks();
    }

    void set_verify_transfers(bool enabled) {
        verify_transfers_ = enabled;
        redraw_();
    }

    [[nodiscard]] bool verifies_transfers() const { return verify_transfers_; }

    [[nodiscard]] ConflictDialog& conflict_dialog() noexcept { return conflict_; }

    [[nodiscard]] const ClipboardMarks& clipboard_marks() const noexcept {
        return clipboard_marks_;
    }

    [[nodiscard]] std::size_t transfers_pending() const noexcept { return transfers_.pending(); }

    // What the views hold, as lines for the memory report (ROADMAP 6.3b).
    [[nodiscard]] std::vector<std::string> memory_lines() const;

    [[nodiscard]] ui::TextField* input_field();

private:
    std::uint64_t path_navigation_generation_{0};

    // Where a drop at (x, y) goes: a folder, and how it is marked.
    struct DropTarget {
        std::filesystem::path folder;
        DropMark mark;                               // in a view
        std::optional<std::filesystem::path> place;  // in the sidebar
        std::optional<std::filesystem::path> crumb;  // in the breadcrumb
        bool bookmark{false};  // the sidebar's bookmarks: added there, nothing moves
    };

    // A change to the bookmarks file, waiting its turn.
    struct BookmarkChange {
        std::vector<std::filesystem::path> add;
        std::optional<std::filesystem::path> remove;
        std::optional<std::pair<std::filesystem::path, std::string>> rename{};  // folder, label
        std::optional<std::pair<std::filesystem::path, std::filesystem::path>>
            repoint{};                                                // from, to
        std::optional<std::pair<std::filesystem::path, int>> move{};  // folder, step

        std::optional<std::string> add_uri{};  // a remote bookmark, and its name
        std::string add_label{};
        std::optional<std::string> remove_uri{};  // a remote bookmark
        std::string remove_label{};               // its name, for the message
    };

    void next_bookmark_change();

    [[nodiscard]] std::optional<DropTarget> drop_target_at(float x, float y) const;
    // What the view shown has at (x, y).
    [[nodiscard]] std::optional<ViewHit> view_hit(float x, float y) const;
    // Why paths cannot go into folder; empty when they can (into the trash, always).
    [[nodiscard]] static std::string refusal(const std::filesystem::path& folder,
                                             const std::vector<std::filesystem::path>& paths);
    void show_drop_target(const std::optional<DropTarget>& target);
    struct Press;
    // Starts rummage's drag from press.
    void extract_dragged_members(const std::filesystem::path& destination,
                                 std::vector<std::filesystem::path> paths);
    void start_drag(Press press);
    // Drops paths into folder: own (rummage's drag: Ctrl copies, Shift moves, else the same disk
    // moves), or another program's with the action agreed.
    void drop_paths(const std::filesystem::path& folder, std::vector<std::filesystem::path> paths,
                    bool own, bool move, bool choose = false);
    // Copies or moves paths into destination as one operation.
    void transfer_paths(const std::filesystem::path& destination,
                        const std::vector<std::filesystem::path>& paths, bool move,
                        std::optional<std::uint64_t> empty_clipboard);
    void link_paths(const std::filesystem::path& destination,
                    const std::vector<std::filesystem::path>& paths, fs::LinkKind kind);
    std::vector<MenuItem> link_menu(bool paste);
    void scroll_near_edge();
    // The rubber band: where it runs in the view shown, the selection it makes, the list
    // scrolled under it (on a timer, while the pointer is beyond an edge), the band drawn.
    [[nodiscard]] std::optional<BandLane> band_lane(const Folder& folder) const;
    void start_band(float x, float y);
    void update_band();
    void end_band();
    void scroll_band();
    void draw_band(ui::Renderer& renderer, const theme::Palette& palette) const;
    void stop_auto_scroll();
    // The folder shown into the history: a new step when it changed, else its cursor.
    void note_location();
    void remember_folder(Pane& pane);
    void restore_folder(const std::filesystem::path& path, bool opened = false);
    [[nodiscard]] static State::FolderSettings folder_settings(const Pane& pane);

    // Goes through the history by direction (-1 back, 1 forward).
    void travel(int direction);
    void trash_done(const fs::TransferResult& result);
    void restore_done(const fs::TransferResult& result);
    // Pastes files read from the system clipboard (at generation) into destination.
    void paste_contents(const std::shared_ptr<Folder>& folder, std::string type);
    void create_contents(const std::filesystem::path& directory, std::string type,
                         std::string bytes, bool dropped, const std::shared_ptr<Folder>& reveal);
    void clear_type_jump();
    bool type_jump(const ui::KeyEvent& event, Clock::time_point now);
    bool match_type_jump();
    core::Config::Keyboard keyboard_config_;
    InputResolver key_resolver_;
    std::function<void()> close_window_;
    std::function<void(const core::CommandInvocation&)> picker_control_;
    core::EventLoop::SourceId key_help_timer_{};
    std::optional<InputContext> key_context_;
    const Pane* key_pane_{};
    std::weak_ptr<Folder> key_folder_;
    std::weak_ptr<Folder> key_find_folder_;
    const void* key_owner_{};
    std::uint64_t key_identity_{};
    std::uint64_t key_generation_{};

    std::string type_jump_prefix_;
    std::weak_ptr<Folder> type_jump_folder_;
    Mode type_jump_mode_{Mode::columns};
    Clock::time_point type_jump_until_{};
    core::EventLoop::SourceId type_jump_timer_{0};

    void paste_files(const std::filesystem::path& destination, const ClipboardFiles& files,
                     std::uint64_t generation);
    // Why an operation runs: the user's, or an undo or redo of one.
    enum class Purpose : std::uint8_t { user, undo, redo };

    // A new batch: the transfers of one operation, recorded as one when the last is done.
    std::uint64_t open_batch(Purpose purpose, FileOperation::Kind kind);
    // Every transfer goes through here; batch 0: not recorded (a permanent delete).
    // empty_clipboard: another program's cut, read from the clipboard at that generation:
    // emptied once something arrived, unless it changed meanwhile.
    void submit(fs::TransferRequest request, std::uint64_t batch,
                std::optional<std::uint64_t> empty_clipboard = std::nullopt);
    // An operation done: what Ctrl+Z undoes now (or, for an undo, what Ctrl+Shift+Z redoes).
    void record(FileOperation operation, Purpose purpose, bool failed);
    // Starts the inverse of operation, for an undo or a redo.
    void start_inverse(const FileOperation& operation, Purpose purpose);
    void start_batch_rename(const std::shared_ptr<Folder>& folder, std::vector<std::string> names);
    void apply_batch_rename(const std::filesystem::path& directory,
                            std::vector<fs::RenameChange> changes, Purpose purpose);
    // Moves paths to the trash as one operation of purpose.
    void trash_paths(const std::vector<std::filesystem::path>& paths, Purpose purpose);

    // The regular files among the targets (what "Allow Running as Program" changes), and
    // whether every one of them may run already. Offered (files not empty) only when it means
    // something: one of them may run already, or each is of a type that runs (a program, an
    // AppImage, a script: application/x-executable and its kin) or not known yet; never with a
    // folder among them, in the trash or in the file chooser.
    struct RunningTargets {
        std::vector<std::filesystem::path> files;
        bool all_run{false};
    };

    [[nodiscard]] RunningTargets running_targets(const Folder& folder) const;
    // Lets the targeted files run as programs (u+x), or no longer (a-x), on a worker.
    void set_running(bool allow);
    // A change of permissions done (the user's, an undo or a redo): recorded and said.
    void modes_done(const fs::ModeResult& result, Purpose purpose);
    void report_done(const fs::TransferRequest& request, const fs::TransferResult& result);
    // Ctrl+C, Ctrl+X and Ctrl+V for the text field that has the keyboard, found in take_key()'s
    // order: dialogs, the palette, a filename, a bookmark label or the path field. With
    // nothing selected Ctrl+C and Ctrl+X do nothing but are still the field's, never the files'.
    // false for other keys.
    bool text_field_key(const ui::KeyEvent& event);
    // Ctrl+V in a text field: the clipboard's text, into the field that has the keyboard.
    void paste_text();
    // "Open With…" in the palette: the palette again, with the applications for the cursor's entry.
    void open_with_palette();
    // The palette's list from the finder's results.
    void refresh_found();
    void refresh_pattern(const std::string& typed);
    void refresh_transfer_tasks();
    void select_pattern(const std::string& pattern, bool add);
    void erase_done(const fs::TransferRequest& request, const fs::TransferResult& result);
    void append_trash_actions(std::vector<MenuItem>& items, bool enabled);
    void delete_old_trash();
    // Opens the card for request (erase or empty_trash), adds up what it removes on a worker and
    // submits it once confirmed and added up; after runs when it is confirmed.
    void ask_erase(fs::TransferRequest request, std::string title, std::function<void()> after);
    // The delete confirmed and added up goes to the transfer thread.
    void submit_erase();
    // The sidebar's menu on a place: the trash's has "Empty Trash".
    std::vector<MenuItem> place_navigation_items(const fs::Place& place);
    void drop_actions(const std::filesystem::path& folder, std::vector<std::filesystem::path> paths,
                      bool own, bool move_allowed = false);
    void place_menu(const fs::Place& place, float x, float y, bool keyboard = false);
    // The sidebar's places, the trash's icon full or empty.
    void show_places();
    // Puts the cursor on the entry after the last one of going that stays (else the one before).
    static void cursor_after(Folder& folder, const std::unordered_set<std::string>& going);
    // The folder the keyboard is in: the focused column's, or the grid's.
    [[nodiscard]] std::shared_ptr<Folder> current_folder() const;
    void run(Command command, Clock::time_point now);
    // Opens the selected files when the cursor is on a file (only the cursor's when it is not
    // selected); false when the cursor is on a folder or nowhere.
    [[nodiscard]] bool opens_as_folder(const fs::Entry& file) const;
    void open_archive_members(const std::filesystem::path& source, std::vector<fs::Entry> files);
    void compress(bool tar_gz);
    MenuItem advanced_archive_menu();
    void advanced_archive(bool test_only);
    int archive_level_{5};
    std::uint64_t archive_volume_{0};
    bool archive_encrypt_{false};
    bool archive_encrypt_names_{true};
    bool archive_verify_{true};
    void links_done(const fs::TransferRequest& request, const fs::TransferResult& result);
    void compress_done(const fs::TransferRequest& request, const fs::TransferResult& result);
    bool open_selection();
    // F4: a terminal in the cursor's folder, else in the folder shown.
    void open_terminal();
    void rename(const std::shared_ptr<Folder>& folder, const std::string& from,
                const std::string& to);
    void transfer_progress(const fs::TransferRequest& request,
                           const fs::TransferProgress& progress);
    void transfer_done(const fs::TransferRequest& request, const fs::TransferResult& result);
    void ask(const fs::Conflict& conflict, std::function<void(fs::Resolution)> answer);
    bool take_key(const ui::KeyEvent& event, Clock::time_point now);
    [[nodiscard]] std::string keys_for(Command command) const;
    [[nodiscard]] std::string keys_for_binding(std::string_view id) const;
    [[nodiscard]] std::string keys_for_action(std::string_view id) const;
    [[nodiscard]] std::string binding_hint(std::string_view id, bool action = false) const;
    bool binding_key(const ui::KeyEvent& event, Clock::time_point now);
    bool terminal_binding_key(const ui::KeyEvent& event, Clock::time_point now);
    void sync_key_context();
    void open_name_find(bool backwards = false);
    void find_name(bool backwards, bool include_current = false);

    void take_pointer(const ui::PointerEvent& event, Clock::time_point now);
    bool browse_key(const ui::KeyEvent& event, Clock::time_point now);
    void focus_files();
    void edit_path();
    void open_selected_tab();
    void dispatch_area_pointer(const ui::PointerEvent& event, Clock::time_point now);
    void dispatch_pointer(const ui::PointerEvent& event, Clock::time_point now);
    // The callback the views and the sidebar set their resize arrows through.
    [[nodiscard]] std::function<void(ui::CursorShape)> resize_cursor();
    void update_cursor();
    void view_pointer(const ui::PointerEvent& event, Clock::time_point now);

    // Who gets the pointer: the view, the sidebar or the breadcrumb above the view.
    enum class Target : std::uint8_t {
        view,
        sidebar,
        breadcrumb,
        status_bar,
        tabs,
        toolbar,
        navigation
    };

    void navigation_pointer(const ui::PointerEvent& event);
    [[nodiscard]] bool can_travel(int direction) const;
    void send_pointer(Target target, const ui::PointerEvent& event, Clock::time_point now);
    void draw_view(ui::Renderer& renderer, const ui::Rect& bounds, const theme::Palette& palette,
                   ui::IconSet& icons, Clock::time_point now);

    // The names a command acts on: the selection, else the cursor's entry.
    [[nodiscard]] static std::vector<std::string> targets(const Folder& folder);
    [[nodiscard]] std::vector<MenuItem> entry_menu(const std::shared_ptr<Folder>& folder);
    [[nodiscard]] std::vector<MenuItem> configured_menu(
        std::vector<MenuItem> items,
        const std::optional<std::vector<core::MenuNode>>& specific) const;
    [[nodiscard]] std::vector<MenuItem> folder_menu();
    [[nodiscard]] core::ActionContext action_context(const std::shared_ptr<Folder>& folder,
                                                     bool background = false) const;
    [[nodiscard]] std::vector<MenuItem> action_items(const core::ActionContext& context);
    void invoke_action(const core::Action& action, const core::ActionContext& context);
    void run_action(std::string_view id);
    [[nodiscard]] MenuItem sort_menu();
    [[nodiscard]] std::vector<MenuItem> insights_menu();
    [[nodiscard]] MenuItem name_filter_menu();
    [[nodiscard]] MenuItem details_columns_menu();
    // A new tab at index at, inheriting view settings from this area's active tab.
    Pane& add_pane(std::size_t at);
    // A new tab on directory right after the one shown, which stays shown.
    void open_tab_behind(const std::filesystem::path& directory);
    // Before another pane is shown: what belongs to the one shown (Quick Look, a menu, a name
    // being edited, a press, a band, the pointer's hover) is let go.
    void leave_pane();
    // After: the view shown finds the pointer where it is.
    void enter_pane();
    // The folder a pane's view shows (the focused column's).
    [[nodiscard]] static std::shared_ptr<Folder> folder_of(const Pane& pane);

    core::EventLoop& loop_;
    core::WorkerPool& pool_;
    std::function<void()> redraw_;
    std::function<void(ui::CursorShape)> set_cursor_;
    OpenHandler open_;
    ChoicesHandler choices_, all_choices_;
    OpenWithHandler make_default_;
    OpenWithHandler open_with_;
    TerminalHandler terminal_;
    FolderChooser folder_chooser_;
    bool picker_mode_{false};
    std::optional<std::filesystem::path> templates_dir_;
    fs::PlaceSources place_sources_{
        fs::PlaceSources::from_environment()};  // read at start: where the templates folder is
                                                // found
    std::unique_ptr<Thumbnails> thumbnails_;    // before the views that draw them
    InfoPane info_pane_;                        // the same: every view draws it
    fs::DirectoryWatcher& watcher_;
    std::shared_ptr<const fs::MimeDatabase> mime_;

    // Here, before the window's parts and the transfers: destroyed after them, as the views were.
    struct ClosedTab {
        State::Tab tab;
        std::vector<HistoryStep> history;
        std::size_t here{}, index{};
    };

    [[nodiscard]] static State::Tab tab_of(const Pane& pane, std::size_t side);
    void restore_tab(const State::Tab& tab, std::size_t window_list, std::size_t window_grid);

    struct BrowsingArea {
        explicit BrowsingArea(Browser& browser);
        std::vector<std::unique_ptr<Pane>> tabs;
        std::size_t active{0};
        std::vector<ClosedTab> closed_tabs;
        Breadcrumb breadcrumb;
        TabBar tab_bar;
        ui::Rect bounds{}, view_area{};
        ui::Rect back{}, forward{}, selection_count{};
        int navigation_pressed{};
        std::filesystem::path motion_folder;
        const Pane* motion_tab{nullptr};
        Mode motion_mode{Mode::columns};
        std::string motion_cursor;
        std::uint64_t motion_selection{0};
        bool motion_pending{false};
        bool motion_back{false};
        ui::Rect motion_origin{};
        ui::Rect motion_view_bounds{};
    };

    // Shared controls address the active pane; each tab retains its own filter and view state.
    ui::Rect toolbar_bounds_{}, filter_bounds_{}, clear_filter_bounds_{}, new_folder_bounds_{};
    ui::Rect search_button_bounds_{};
    ui::Rect view_menu_bounds_{}, insights_bounds_{}, sort_bounds_{}, sidebar_toggle_bounds_{};
    State::Folders folder_settings_;
    core::CancelToken drive_hover_job_;
    std::filesystem::path drive_hover_path_;
    std::string drive_hover_text_;
    void draw_drive_tooltip(ui::Renderer& renderer, const theme::Palette& palette,
                            const ui::Rect& bounds);
    std::filesystem::path last_folder_;
    std::array<std::unique_ptr<BrowsingArea>, 2> areas_;
    std::size_t active_area_{0};
    // Rendering and pointer dispatch may address an inactive area without changing focus.
    std::size_t context_area_{0};
    ui::Motion motion_;
    bool effects_active_{true}, ambient_drawn_{false};
    Clock::time_point ambient_tick_{};
    double ambient_seconds_{0};

    std::uint64_t motion_epoch_{0};
    ui::Rect motion_bounds_{};
    bool motion_quick_look_{false}, motion_palette_{false};
    void start_motion(core::MotionEvent event);
    void observe_motion(Clock::time_point now);
    [[nodiscard]] ItemBounds motion_item_bounds() const;
    void leave_motion();
    void cancel_operation_motion();
    void cancel_layout_motion();
    void begin_motion_frame(ui::Renderer&, const ui::Rect&, Clock::time_point);
    void layout_motion_area(const ui::Rect&);
    void draw_view_with_motion(ui::Renderer&, const theme::Palette&, ui::IconSet&,
                               Clock::time_point);
    [[nodiscard]] std::optional<ui::Motion::Frame> begin_overlay_motion(
        ui::Renderer&, const ui::Rect&, const theme::Palette&, ui::IconSet&, Clock::time_point);
    void end_overlay_motion(ui::Renderer&, const std::optional<ui::Motion::Frame>&, const ui::Rect&,
                            const theme::Palette&);

    struct OperationMotion {
        std::size_t area{0};
        std::uint64_t epoch{0};
        ItemVisual visual;
    };

    [[nodiscard]] OperationMotion capture_operation_motion(const fs::TransferRequest&) const;
    void complete_operation_motion(const OperationMotion&, const fs::TransferRequest&,
                                   const fs::TransferResult&);
    void draw_motion_sprite(ui::Renderer&, const theme::Palette&, ui::IconSet&, Clock::time_point);
    ItemVisual motion_sprite_;

    BrowsingArea& area() { return *areas_[context_area_]; }

    const BrowsingArea& area() const { return *areas_[context_area_]; }

    bool split_visible_{false};
    bool stacked_{false};
    bool panes_enabled_{true};
    float split_ratio_{0.5F};
    ui::Rect split_bounds_{}, divider_{};
    bool keep_parent_column_{false};
    bool preview_in_sidebar_{false}, preview_below_places_{false}, resizing_sidebar_preview_{false};
    float sidebar_preview_ratio_{0.55F};
    ui::Rect sidebar_preview_divider_{}, sidebar_bounds_{};
    ui::Rect shared_info_bounds_{};
    bool resizing_split_{false};
    bool resizing_info_{false};
    float info_resize_x_{0}, info_resize_width_{0};
    std::size_t pointer_area_{0};
    void draw_area(ui::Renderer&, const ui::Rect&, const theme::Palette&, ui::IconSet&,
                   Clock::time_point);
    std::vector<MenuItem> pane_items();
    std::optional<std::size_t> area_at(float x, float y) const;
    std::shared_ptr<Folder> other_folder() const;
    QuickLook quick_look_;
    TerminalPanel embedded_terminal_;
    core::EventLoop::SourceId terminal_timer_{};
    std::filesystem::path terminal_browser_path_, terminal_seen_path_, terminal_result_,
        terminal_result_root_, terminal_sync_target_;
    bool terminal_result_zero_{false}, terminal_result_reading_{false};
    std::uint64_t terminal_generation_{};
    std::string terminal_script_;
    bool start_terminal();
    void terminal_tick();
    void terminal_paste();

    Sidebar sidebar_;
    std::function<void(const std::filesystem::path&)> new_window_;
    std::function<void()> settings_window_;
    PropertiesHandler properties_window_;
    StatusBar status_bar_;
    ShortcutsOverlay shortcuts_;
    bool vertical_columns_{false};
    bool gallery_{false};
    bool show_extensions_{true};
    bool show_thumbnails_{true};
    NameEditor editor_;
    ConflictDialog conflict_;
    ConfirmDialog confirm_;
    ConfirmDialog password_;
    PasswordDialog mount_password_;
    LocationDialog location_;
    BatchRenameDialog batch_rename_;
    bool batch_rename_preparing_{false};
    bool batch_rename_running_{false};
    std::uint64_t batch_rename_generation_{0};
    ErrorDialog errors_;
    ErrorDialog extension_output_;
    PropertiesDialog properties_;
    SettingsDialog settings_;
    std::filesystem::path config_path_;
    std::function<void()> open_config_;
    std::function<void(const core::ConfigResult&)> settings_applied_;
    ContextMenu menu_;
    enum class PaletteUse : std::uint8_t { commands, files, pattern, transfers, names };
    PaletteUse palette_use_{PaletteUse::commands};
    std::optional<std::uint64_t> transfer_task_id_;
    bool pattern_selection_enabled_{true};
    CommandPalette palette_;
    std::vector<std::string> palette_recent_;

    std::vector<State::SavedSearch> saved_searches_;
    std::shared_ptr<Folder> search_preview_;
    bool search_preview_pending_{false};
    std::uint64_t search_generation_{0};
    std::unique_ptr<FileFinder> finder_;  // while finding files

    struct FoundAfter {
        std::filesystem::path folder;
        std::string name;
        FoundAction action{FoundAction::show};
    };

    std::optional<FoundAfter> found_after_;
    std::function<void()> quit_;
    std::uint64_t menu_generation_{0};  // a submenu found late fills only the menu it was for
    std::size_t menu_loads_{0};         // applications and templates being looked for
    std::vector<std::function<void()>> menu_loaders_;  // started once the menu is open
    bool info_visible_{true};
    bool info_auto_hide_{false};
    bool sidebar_visible_{true};
    fs::Listing::Predicate picker_filter_;
    bool filter_focused_{false};
    bool keyboard_focus_visible_{false};
    void apply_filters(const std::filesystem::path& target = {});
    void restore_name_filter(const std::filesystem::path& path);
    void toolbar_pointer(const ui::PointerEvent& event);
    void draw_toolbar(ui::Renderer& renderer, const ui::Rect& bounds, const theme::Palette& palette,
                      ui::IconSet& icons);
    [[nodiscard]] std::pair<ui::Rect, std::string> control_hint_at(float x, float y) const;
    void clear_control_hint();
    void draw_control_hint(ui::Renderer&, const ui::Rect&, const theme::Palette&);
    core::EventLoop::SourceId control_hint_timer_{0};
    std::string control_hint_text_;
    ui::Rect control_hint_anchor_{};
    bool control_hint_ready_{false};
    bool sidebar_drawn_{false};  // in the last draw: the window had room for it
    Target pointer_target_{Target::view};
    bool button_held_{false};  // since a press: the pointer stays with its target
    // The pointer's shape: a view's or the sidebar's resize arrow wins, otherwise what is under
    // the pointer (cursor_at); sent only when it changes.
    ui::CursorShape resize_cursor_{ui::CursorShape::standard};
    ui::CursorShape hover_cursor_{ui::CursorShape::standard};
    std::optional<ui::CursorShape> shown_cursor_;

    // The last pointer position, handed to the view that comes on screen.
    float pointer_x_{0.0F};
    float pointer_y_{0.0F};
    bool pointer_inside_{false};
    // False once destroyed: renames and new folders still on their way find out here.
    std::size_t show_items_pending_{0};
    std::shared_ptr<bool> alive_{std::make_shared<bool>(true)};
    std::vector<core::Action> actions_{core::action_registry()};
    core::CancelToken extension_job_;
    bool extension_running_{false};
    std::vector<MenuItem> extension_items(const core::ActionContext&);
    void invoke_extension(platform::extensions::Extension, platform::extensions::Command,
                          core::ActionContext);
    void show_git_diff(core::ActionContext, bool staged);
    core::MenuLayout menu_layout_;
    ActionHandoff action_handoff_;
    std::function<bool(const core::Action&, const core::ActionContext&)> action_available_;
    std::size_t operations_{0};  // new folders and renames on workers
    std::uint64_t content_job_id_{0};
    std::map<std::uint64_t, core::CancelToken> content_jobs_;

    // What Ctrl+C or Ctrl+X took.
    struct Clipboard {
        std::filesystem::path directory;
        std::vector<std::string> names;
        bool cut{false};
        std::vector<std::filesystem::path> paths{};
    };

    Clipboard clipboard_;
    SystemClipboard system_;

    DragAndDrop dnd_;
    Devices devices_;
    Remotes remotes_;
    core::CancelToken network_job_;
    void discover_network();
    // Leaves a folder on the disk at mount point before it goes: the view goes home.
    void leave_disk(const std::filesystem::path& mount_point);
    std::optional<std::filesystem::path> bookmarks_file_;
    std::function<void()> places_reload_;
    std::deque<BookmarkChange> bookmark_changes_;
    bool bookmark_busy_{false};

    // A press on an entry, which may become a drag.
    struct Press {
        float x{0.0F};
        float y{0.0F};
        ViewHit hit;
        bool choose{false};
    };

    std::optional<Press> press_;

    // A press where a rubber band may start.
    struct BandPress {
        float x{0.0F};
        float y{0.0F};
        std::shared_ptr<Folder> folder;
        bool add{false};  // Ctrl: keep what is selected
    };

    std::optional<BandPress> band_press_;

    struct Band {
        std::shared_ptr<Folder> folder;
        float anchor_x{0.0F};  // where it started, in content points (BandLane)
        float anchor_y{0.0F};
        std::vector<std::string> base;  // selected before, kept (Ctrl)
        float x{0.0F};                  // the pointer, in the window
        float y{0.0F};
    };

    std::optional<Band> band_;
    core::EventLoop::SourceId band_timer_{0};

    // rummage's drag.
    struct Drag {
        std::filesystem::path directory;
        std::vector<std::string> names;
        std::string icon;  // the first entry's
        bool archive{false};
        bool folders_only{false};  // every entry is a folder
        bool choose{false};
    };

    std::optional<Drag> drag_;
    DropMark drop_mark_;
    float drop_x_{0.0F};  // the drag over the window, last seen
    float drop_y_{0.0F};
    float auto_scroll_{0.0F};  // wheel notches per tick near an edge; 0: none
    core::EventLoop::SourceId auto_scroll_timer_{0};

    // For each transfer submitted and not done, in order (the queue's): its batch and the
    // clipboard generation to empty after it (submit()).
    struct Submitted {
        std::uint64_t id{0};
        std::uint64_t batch{0};
        std::optional<std::uint64_t> empty_clipboard;
        OperationMotion motion;
    };

    std::deque<Submitted> submitted_;

    struct Batch {
        Purpose purpose{Purpose::user};
        FileOperation::Kind kind{FileOperation::Kind::copy};
        std::size_t pending{0};
        std::vector<fs::PlacedItem> items;
        std::size_t undo_excluded{0};
        fs::GroupFolder group_folder{};
        bool grouped{false};
        bool failed{false};  // something could not be done, or it was stopped
    };

    std::map<std::uint64_t, Batch> batches_;
    std::uint64_t batch_ids_{0};
    std::optional<FileOperation> undo_;  // what Ctrl+Z undoes
    std::optional<FileOperation> redo_;  // what Ctrl+Shift+Z undoes again
    bool undoing_{false};                // an undo or redo on its way
    std::size_t undo_excluded_{0};       // items excluded from the undo on its way
    std::filesystem::path home_trash_;
    std::vector<fs::Place> places_;
    core::CancelToken bookmark_icons_job_;
    fs::DirectoryModel trash_model_;  // every trash, for the sidebar's icon
    bool trash_full_{false};
    ClipboardMarks clipboard_marks_;
    std::optional<std::uint64_t> clipboard_marks_generation_;  // verified external offer
    void cancel_yank();
    std::optional<fs::Resolution> for_the_rest_;
    // A folder merge for the rest never authorizes replacing files met inside it.
    bool for_the_rest_folder_{false};

    // The delete the card asks about.
    struct PendingErase {
        std::uint64_t id{0};
        fs::TransferRequest request;
        bool planned{false};    // added up: request is complete (empty_trash: its trashes)
        bool confirmed{false};  // submitted once planned
    };

    std::optional<PendingErase> erase_;
    std::uint64_t erase_ids_{0};  // the running transfer's "the same for the rest"

    // Where the rate is measured from: a time and the bytes copied by then (after a question the
    // rate starts again).
    struct RateStart {
        std::chrono::steady_clock::time_point time;
        std::uint64_t bytes{0};
    };

    std::optional<RateStart> copy_started_;
    // Last: its thread stops first, while everything its callbacks touch is still there.
    fs::TransferQueue transfers_;
    bool verify_transfers_{false};
};

}  // namespace rummage::views
