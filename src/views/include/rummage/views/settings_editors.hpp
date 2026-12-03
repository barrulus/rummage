#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "rummage/core/config.hpp"
#include "rummage/core/config_edit.hpp"
#include "rummage/theme/palette.hpp"
#include "rummage/ui/scrollbar.hpp"
#include "rummage/ui/text_field.hpp"
#include "rummage/views/keymap.hpp"

namespace rummage::views {

// Pages embedded in SettingsDialog. The host owns validation against the latest text, the
// serialized write queue and errors from disk. This component never writes or runs actions.
class SettingsEditors {
public:
    enum class Page { shortcuts, actions };
    using Commit =
        std::function<std::string(const std::vector<core::ConfigEdit>&, std::string_view)>;
    explicit SettingsEditors(Commit commit, std::function<void()> redraw);
    void reset(const core::Config& config, bool editable);
    // Update accepted data without replacing a form containing an unfinished edit.
    void sync(const core::Config& config, bool editable);
    void set_page(Page page);
    void draw(ui::Renderer& renderer, const ui::Rect& body, const theme::Palette& palette);
    bool key(const ui::KeyEvent& event);
    bool pointer(const ui::PointerEvent& event);
    [[nodiscard]] ui::CursorShape cursor_at(float x, float y) const;
    void paste(std::string_view text);
    [[nodiscard]] std::string copy_selection(bool cut = false);
    bool commit();
    void discard();
    [[nodiscard]] bool has_drafts() const;

    [[nodiscard]] const std::string& error() const noexcept { return error_; }

    // Problems already present in the accepted config are informational, not unsaved edits.
    [[nodiscard]] const std::vector<std::string>& shortcut_problems() const noexcept {
        return shortcut_problems_;
    }

    // Model operations are also used by keyboard, pointer and regression tests.
    [[nodiscard]] std::vector<std::pair<std::string, std::string>> commands(
        std::string_view query = {}) const;
    bool assign_shortcut(std::string_view target, std::optional<std::string> chord);
    void record_shortcut(std::string target);
    // Structured alternatives are drafts until Finish succeeds. Escape cancels;
    // Record Escape adds Escape as data without invoking the cancel action.
    void record_sequence(core::BindingSpec binding);
    bool finish_sequence();
    void cancel_sequence();
    void record_escape();
    bool assign_binding(core::BindingSpec binding);
    bool reset_binding(std::string_view id);
    bool disable_binding(std::string_view id);

    [[nodiscard]] const std::vector<std::string>& recorded_keys() const { return sequence_; }

    void focus_shortcut(std::string_view target);
    void dismiss();
    void enter_focus(bool reverse = false);
    void blur();

    [[nodiscard]] bool recording() const noexcept { return !recording_.empty(); }

    [[nodiscard]] static std::optional<std::string> chord_for(const ui::KeyEvent& event);
    bool select_action(std::string_view id);
    void new_action();
    bool update_action(const core::Action& action);

    [[nodiscard]] ui::TextField* input_field() {
        return !recording() && focus_ >= 0 && static_cast<std::size_t>(focus_) < controls_.size() &&
                       (!controls_[static_cast<std::size_t>(focus_)].editable || editable_)
                   ? controls_[static_cast<std::size_t>(focus_)].field
                   : nullptr;
    }

private:
    enum class Operation {
        field,
        toggle_group,
        select_command,
        record,
        reset,
        disable,
        select_action,
        add_action,
        back,
        add_argument,
        remove_argument,
        selection,
        destination,
        enabled,
        add_folder,
        discard,
        add_alternative,
        edit_binding,
        reset_binding,
        disable_binding,
        finish_sequence,
        cancel_sequence,
        record_escape,
        remove_stroke,
        binding_context
    };

    struct Control {
        ui::Rect bounds;
        Operation operation;
        ui::TextField* field{nullptr};
        std::string value;
        std::size_t index{0};
        bool editable{true};
    };

    void activate(Control control);
    void load_action(core::Action action, bool fresh);
    [[nodiscard]] core::Action form_action() const;
    void changed();
    void reveal_focus();
    bool commit_form();
    void clear_controls();
    void refresh_keymap();
    void add_alternative(std::string_view target);

    Commit commit_;
    std::function<void()> redraw_;
    core::Config config_;
    std::shared_ptr<const CompiledKeymap> keymap_;
    bool editable_{false};
    Page page_{Page::shortcuts};
    std::string target_;
    std::string recording_;
    std::string pending_chord_;
    std::optional<core::BindingSpec> sequence_binding_;
    std::vector<std::string> sequence_;
    bool restore_record_focus_{false};
    bool reveal_recording_{false};
    std::string error_;
    std::vector<std::string> shortcut_problems_;
    std::optional<core::Action> action_;
    bool fresh_{false};
    ui::TextField search_, folder_, id_, label_, program_;
    std::vector<ui::TextField> arguments_;
    std::vector<Control> controls_;
    std::map<std::string, bool> expanded_groups_;
    std::unordered_set<std::string> collapsed_search_groups_;
    std::string shown_query_;
    float layout_offset_{0};
    int focus_{-1};
    ui::Rect body_;
    ui::Scroller scroll_;
    ui::Scrollbar scrollbar_;
};

}  // namespace rummage::views
