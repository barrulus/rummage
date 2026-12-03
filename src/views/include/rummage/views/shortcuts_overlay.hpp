#pragma once

#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rummage/core/keymap.hpp"
#include "rummage/theme/palette.hpp"
#include "rummage/ui/geometry.hpp"
#include "rummage/ui/renderer.hpp"
#include "rummage/ui/seat.hpp"
#include "rummage/ui/text_field.hpp"

namespace rummage::views {

// The groups shown in the overlay, in reading order.
[[nodiscard]] std::vector<std::string_view> overlay_groups();

// Every keyboard shortcut (shortcuts()), by group, on a card over the window. F1, "?", the
// status bar's "?" open it; those, Escape, the close button or a click outside close it.
//
// Loop thread only.
class ShortcutsOverlay {
public:
    explicit ShortcutsOverlay(std::function<void()> redraw);

    void open();
    void close();

    [[nodiscard]] bool is_open() const noexcept { return open_; }

    void layout(const ui::Rect& bounds);
    void pointer(const ui::PointerEvent& event);
    void key(const ui::KeyEvent& event);

    [[nodiscard]] float scroll_offset() const noexcept { return offset_; }

    [[nodiscard]] float max_scroll() const noexcept { return max_scroll_; }

    void draw(ui::Renderer& renderer, const ui::Rect& bounds, const theme::Palette& palette);

    // Paint-only continuation hint. Its owner supplies the independent help delay;
    // this card never opens the overlay or takes keyboard/pointer focus.
    static void draw_continuations(
        ui::Renderer& renderer, const ui::Rect& bounds, const theme::Palette& palette,
        std::span<const std::pair<std::string, std::string>> continuations);

private:
    std::function<void()> redraw_;
    void scroll_to(float offset);
    [[nodiscard]] ui::Rect thumb() const;
    bool open_{false};
    bool dragging_{false};
    float drag_y_{0.0F};
    float offset_{0.0F};
    float max_scroll_{0.0F};
    float content_{0.0F};
    ui::Rect card_;
    ui::Rect viewport_;
    ui::Rect close_button_;
    ui::Rect track_;

    struct Group {
        std::string_view name;
        bool expanded{false};
        ui::Rect header{};
    };

    std::vector<Group> groups_;
    ui::Rect bounds_;
    std::size_t focused_group_{0};
    bool keyboard_focus_{false};
    void set_expanded(bool expanded);
    void reveal_group();

    struct BindingRow {
        std::string id, group, keys, action, context, source;
        core::CommandInvocation invocation;
        std::vector<std::string> contexts, key_lines, action_lines, context_lines;
        float height{42};
    };

    std::vector<BindingRow> rows_;
    std::uint64_t generation_{0};
    ui::TextField search_;
    ui::Rect search_bounds_;
    bool search_focused_{true};
    float prepared_width_{-1};
    void refresh_bindings();
    [[nodiscard]] bool row_visible(const BindingRow& row) const;
    [[nodiscard]] float rows_height(std::string_view group) const;
};

}  // namespace rummage::views
