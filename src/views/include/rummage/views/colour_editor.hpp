#pragma once

#include "rummage/core/config.hpp"
#include "rummage/core/config_edit.hpp"
#include "rummage/theme/palette.hpp"
#include "rummage/ui/scrollbar.hpp"
#include "rummage/ui/text_field.hpp"
#include "rummage/views/context_menu.hpp"

namespace rummage::views {

// A transaction: previews and deletions remain local until Save accepts the complete edit.
class ColourEditor {
public:
    using Apply = std::function<std::string(const std::vector<core::ConfigEdit>&)>;
    ColourEditor(std::function<void()> redraw, Apply apply);
    void open(const core::Config::Appearance&, const theme::Palette&);
    void cancel();

    bool is_open() const { return open_; }

    bool popup_open() const { return choices_.is_open(); }

    bool key(const ui::KeyEvent&);
    void pointer(const ui::PointerEvent&);
    void draw(ui::Renderer&, const ui::Rect&);
    ui::TextField* input_field();
    ui::CursorShape cursor_at(float x, float y) const;
    void paste(std::string_view);
    std::string copy_selection(bool cut);
    // Shared by pointer/keyboard controls and focused behavior tests.
    void select(std::string name);
    void set_color(std::string_view role, std::string value);
    void set_opacity(float value);
    void save_as(std::string name);
    bool save();
    void erase();
    void reset();

    const std::string& error() const { return error_; }

    theme::Palette preview() const;

private:
    void activate(std::string_view);
    bool collect();
    void reveal_focus();

    struct Button {
        std::string id;
        ui::Rect bounds;
    };

    std::function<void()> redraw_;
    Apply apply_;
    ContextMenu choices_;
    bool open_{false}, modified_{false}, dragging_{false};
    core::Config::Appearance draft_;
    core::Config::ColourSet working_;
    theme::Palette source_palette_;
    ui::TextField name_;
    std::vector<ui::TextField> colors_;
    std::vector<Button> buttons_;
    std::string selected_, focus_{"choose"}, error_;
    ui::Rect list_{}, slider_{};
    ui::Scroller scroller_;
    ui::Scrollbar scrollbar_;
};
}  // namespace rummage::views
