#pragma once

#include "rummage/core/file_picker.hpp"
#include "rummage/views/browser.hpp"

namespace rummage::views {

bool picker_matches(const core::PickerFilter& filter, const fs::Entry& entry,
                    const fs::MimeDatabase& mime);

struct PickerSelection {
    std::vector<std::string> paths;
    std::string error;
    bool overwrite{};
};

// Resolves and validates a choice without creating or modifying any file.
PickerSelection picker_selection(const core::PickerRequest& request,
                                 const std::filesystem::path& folder,
                                 const std::vector<std::string>& selected,
                                 const std::string& typed);

// Picker controls around an ordinary Browser. Browser and callback must outlive this object.
class FilePicker {
public:
    using Done = std::function<void(core::PickerResult)>;
    FilePicker(Browser& browser, core::PickerRequest request,
               std::shared_ptr<const fs::MimeDatabase> mime, std::function<void()> redraw,
               Done done);
    ~FilePicker();
    void accept();
    void cancel();
    bool key(const ui::KeyEvent& event);
    void pointer(const ui::PointerEvent& event);
    void draw(ui::Renderer& renderer, const ui::Rect& bounds, const theme::Palette& palette,
              ui::IconSet& icons);
    void paste(std::string_view text);
    std::string copy_name(bool cut);

    void set_text_clipboard_handler(std::function<bool(const ui::KeyEvent&)> handler) {
        text_clipboard_handler_ = std::move(handler);
    }

    [[nodiscard]] ui::CursorShape cursor_at(float x, float y) const;

    [[nodiscard]] bool editing_name() const {
        return focus_ == 1 && !browser_.has_overlay() && !browser_.breadcrumb().editing() &&
               !confirm_.is_open() && !menu_.is_open();
    }

    [[nodiscard]] const std::string& error() const { return error_; }

    [[nodiscard]] bool validating() const noexcept { return validating_; }

    void set_name(std::string name);

    [[nodiscard]] const char* name_label() const {
        return request_.mode == core::PickerRequest::Mode::save ? "Name"
               : request_.directory                             ? "Folder"
                                                                : "File";
    }

    void set_filter(std::uint32_t index);
    void set_terminal_navigation(std::function<void(const std::filesystem::path&)> launch,
                                 std::function<void()> cancel);
    void navigate_in_terminal();
    void return_from_terminal(const std::filesystem::path& directory);

    [[nodiscard]] ui::TextField* input_field() {
        name_.set_accessible_name(std::string{i18n::tr(name_label())});
        if (confirm_.is_open())
            return confirm_.input_field();
        if (menu_.is_open())
            return nullptr;
        return editing_name() ? &name_ : browser_.input_field();
    }

private:
    bool control_key(const ui::KeyEvent& event);
    void sync_selection();
    void cancel_validation();
    void finish(std::vector<std::string> paths);
    void filters_menu(bool keyboard);
    void choice_control(std::size_t index, bool keyboard);
    void activate(int control, bool keyboard);
    [[nodiscard]] bool focusable(int control) const;
    Browser& browser_;
    core::PickerRequest request_;
    std::shared_ptr<const fs::MimeDatabase> mime_;
    std::function<void()> redraw_;
    Done done_;
    std::function<bool(const ui::KeyEvent&)> text_clipboard_handler_;
    std::function<void(const std::filesystem::path&)> terminal_launch_;
    std::function<void()> terminal_cancel_;
    ui::TextField name_;
    ContextMenu menu_;
    ConfirmDialog confirm_;
    std::string error_;
    core::CancelToken validation_;
    bool validating_{};
    ui::Rect footer_;
    ui::Rect choices_viewport_;
    float choices_scroll_{};
    float choices_scroll_max_{};
    bool reveal_choice_{};
    std::vector<ui::Rect> controls_;
    int focus_{};  // browser, name, filter, cancel, accept, then application choices, then terminal
    bool browser_pressed_{};
    std::vector<std::string> last_selection_;
};
}  // namespace rummage::views
