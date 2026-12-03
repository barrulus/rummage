#include "rummage/views/shortcuts_overlay.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <utility>
#include <vector>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "rummage/core/i18n.hpp"
#include "rummage/views/commands.hpp"
#include "rummage/views/dialog_chrome.hpp"
#include "rummage/views/keymap.hpp"
#include "rummage/views/shortcuts.hpp"

namespace rummage::views {
namespace {

constexpr float kMaxCardWidth = 960.0F;
constexpr float kMargin = 32.0F;   // around the card, at least
constexpr float kPadding = 28.0F;  // inside the card
constexpr float kTitleSize = 16.0F;
constexpr float kHeadHeight = 104.0F;
constexpr float kGroupSize = 13.0F;
constexpr float kGroupHeight = 36.0F;
constexpr float kGroupGap = 4.0F;  // between groups
constexpr float kRowHeight = 42.0F;
constexpr float kTextSize = 13.0F;

std::string lowercase(std::string value) {
    for (auto& c : value)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return value;
}

std::vector<std::string> wrap(ui::Renderer& renderer, const std::string& value, float width,
                              float size) {
    std::vector<std::string> result;
    std::string_view remaining{value};
    while (!remaining.empty()) {
        std::size_t end = 0, last_space = 0;
        while (end < remaining.size()) {
            auto next = end + 1;
            while (next < remaining.size() &&
                   (static_cast<unsigned char>(remaining[next]) & 0xc0U) == 0x80U)
                ++next;
            if (end != 0 &&
                renderer.fonts().layout(remaining.substr(0, next), size, renderer.scale()).width /
                        renderer.scale() >
                    width)
                break;
            if (remaining[end] == ' ')
                last_space = end;
            end = next;
        }
        if (end < remaining.size() && last_space != 0)
            end = last_space;
        result.emplace_back(remaining.substr(0, end));
        remaining.remove_prefix(end);
        while (remaining.starts_with(' '))
            remaining.remove_prefix(1);
    }
    return result;
}

}  // namespace

std::vector<std::string_view> overlay_groups() {
    return {"General", "Moving",  "Selecting", "Files",     "Tabs",
            "Panes",   "Sidebar", "Zoom",      "Quick Look"};
}

ShortcutsOverlay::ShortcutsOverlay(std::function<void()> redraw) : redraw_{std::move(redraw)} {
    for (const auto name : overlay_groups())
        groups_.push_back({.name = name});
}

void ShortcutsOverlay::refresh_bindings() {
    const auto keymap = active_keymap();
    if (!keymap || (!rows_.empty() && generation_ == keymap->generation))
        return;
    generation_ = keymap->generation;
    prepared_width_ = -1;
    rows_.clear();
    for (const auto& binding : keymap->bindings) {
        const auto& spec = binding.spec;
        const auto descriptor = command_descriptor(spec.invocation.command);
        const auto legacy = default_shortcut(spec.invocation.command);
        auto group = legacy ? std::string{legacy->group} : std::string{"General"};
        if (spec.invocation.command == "move")
            group = "Moving";
        if (std::ranges::none_of(groups_, [&](const auto& item) { return item.name == group; }))
            group = "General";
        auto action =
            spec.description.empty()
                ? (descriptor ? std::string{i18n::tr(descriptor->label)} : spec.invocation.command)
                : spec.description;
        const auto keys = format_key_sequence(spec.keys);
        const auto source =
            std::string{i18n::tr(binding.source == BindingSource::preset   ? "Preset"
                                 : binding.source == BindingSource::legacy ? "Legacy override"
                                                                           : "Custom")};
        const auto existing = std::ranges::find_if(rows_, [&](const auto& row) {
            // Labels alone do not identify parameterized commands. Keep different
            // arguments and provenance distinct. Opaque legacy adapters may only
            // deduplicate within their existing context.
            return (spec.invocation.command != "_legacy" || row.context == spec.context) &&
                   row.keys == keys && row.action == action && row.group == group &&
                   row.source == source && row.invocation == spec.invocation;
        });
        if (existing != rows_.end()) {
            existing->id += " " + spec.id;
            if (std::ranges::find(existing->contexts, spec.context) == existing->contexts.end()) {
                existing->contexts.push_back(spec.context);
                existing->context += ", " + spec.context;
            }
            continue;
        }
        BindingRow row;
        row.id = spec.id;
        row.group = std::move(group);
        row.keys = keys;
        row.action = std::move(action);
        row.context = spec.context;
        row.contexts = {spec.context};
        row.invocation = spec.invocation;
        row.source = source;
        rows_.push_back(std::move(row));
    }
}

bool ShortcutsOverlay::row_visible(const BindingRow& row) const {
    const auto query = lowercase(search_.text());
    return query.empty() ||
           lowercase(row.keys + " " + row.action + " " + row.context + " " + row.id).find(query) !=
               std::string::npos;
}

float ShortcutsOverlay::rows_height(std::string_view group) const {
    float height = 0;
    for (const auto& row : rows_)
        if (row.group == group && row_visible(row))
            height += row.height;
    return height;
}

void ShortcutsOverlay::open() {
    if (!open_) {
        open_ = true;
        offset_ = 0.0F;
        dragging_ = false;
        keyboard_focus_ = false;
        search_.set_text({});
        search_focused_ = true;
        refresh_bindings();
        redraw_();
    }
}

void ShortcutsOverlay::close() {
    if (open_) {
        open_ = false;
        dragging_ = false;
        keyboard_focus_ = false;
        redraw_();
    }
}

void ShortcutsOverlay::layout(const ui::Rect& bounds) {
    refresh_bindings();
    bounds_ = bounds;
    const float width = std::max(0.0F, std::min(kMaxCardWidth, bounds.width - 2.0F * kMargin));
    content_ = 0.0F;
    for (const auto& group : groups_) {
        if (!search_.text().empty() && rows_height(group.name) == 0)
            continue;
        content_ += kGroupHeight + kGroupGap +
                    ((group.expanded || !search_.text().empty()) ? rows_height(group.name) : 0.0F);
    }
    content_ -= kGroupGap;
    // Keep the card stable when a group opens or closes.
    const float height = std::max(0.0F, std::min(bounds.height - 2.0F * kMargin, 720.0F));
    card_ = {bounds.x + (bounds.width - width) / 2.0F, bounds.y + (bounds.height - height) / 2.0F,
             width, height};
    viewport_ = {card_.x + kPadding, card_.y + kPadding + kHeadHeight,
                 std::max(0.0F, width - 2.0F * kPadding - 16.0F),
                 std::max(0.0F, height - 2.0F * kPadding - kHeadHeight)};
    close_button_ = {card_.right() - kPadding - 32.0F, card_.y + 18.0F, 32.0F, 32.0F};
    search_bounds_ = {card_.x + kPadding, card_.y + kPadding + 56, viewport_.width, 32};
    track_ = {viewport_.right() + 8.0F, viewport_.y, 8.0F, viewport_.height};
    max_scroll_ = std::max(0.0F, content_ - viewport_.height);
    offset_ = std::clamp(offset_, 0.0F, max_scroll_);
    float y = viewport_.y - offset_;
    for (auto& group : groups_) {
        if (!search_.text().empty() && rows_height(group.name) == 0) {
            group.header = {};
            continue;
        }
        group.header = {viewport_.x, y, viewport_.width, kGroupHeight};
        y += kGroupHeight + kGroupGap +
             ((group.expanded || !search_.text().empty()) ? rows_height(group.name) : 0.0F);
    }
}

ui::Rect ShortcutsOverlay::thumb() const {
    const float height =
        content_ > 0.0F
            ? std::min(track_.height, std::max(28.0F, track_.height * viewport_.height / content_))
            : track_.height;
    const float y = max_scroll_ > 0.0F ? offset_ / max_scroll_ * (track_.height - height) : 0.0F;
    return {track_.x, track_.y + y, track_.width, height};
}

void ShortcutsOverlay::scroll_to(float offset) {
    offset_ = std::clamp(offset, 0.0F, max_scroll_);
    layout(bounds_);
    redraw_();
}

void ShortcutsOverlay::pointer(const ui::PointerEvent& event) {
    if (!open_) {
        return;
    }
    if (event.kind == ui::PointerEvent::Kind::release) {
        dragging_ = false;
    }
    if (event.kind == ui::PointerEvent::Kind::press && search_bounds_.contains(event.x, event.y)) {
        search_focused_ = true;
        keyboard_focus_ = false;
        search_.pointer(event);
        redraw_();
        return;
    }
    if (event.kind == ui::PointerEvent::Kind::scroll) {
        scroll_to(offset_ + (event.wheel_y != 0.0F ? event.wheel_y * 48.0F : event.scroll_y));
    } else if (event.kind == ui::PointerEvent::Kind::press &&
               event.button == ui::PointerButton::left) {
        if (!card_.contains(event.x, event.y) || close_button_.contains(event.x, event.y)) {
            close();
        } else if (max_scroll_ > 0.0F && track_.contains(event.x, event.y)) {
            const auto handle = thumb();
            if (handle.contains(event.x, event.y)) {
                dragging_ = true;
                drag_y_ = event.y - handle.y;
            } else {
                scroll_to(offset_ + (event.y < handle.y ? -viewport_.height : viewport_.height));
            }
        } else if (viewport_.contains(event.x, event.y)) {
            for (std::size_t i = 0; i < groups_.size(); ++i) {
                if (groups_[i].header.contains(event.x, event.y)) {
                    focused_group_ = i;
                    keyboard_focus_ = false;
                    search_focused_ = false;
                    set_expanded(!groups_[i].expanded);
                    break;
                }
            }
        }
    } else if (event.kind == ui::PointerEvent::Kind::motion && dragging_) {
        const float travel = track_.height - thumb().height;
        if (travel > 0.0F) {
            scroll_to((event.y - track_.y - drag_y_) / travel * max_scroll_);
        }
    }
}

void ShortcutsOverlay::key(const ui::KeyEvent& event) {
    if (!open_) {
        return;
    }
    if (event.modifiers.ctrl && (event.keysym == XKB_KEY_f || event.keysym == XKB_KEY_F)) {
        search_focused_ = true;
        keyboard_focus_ = false;
        search_.select_all();
        redraw_();
        return;
    }
    if ((event.keysym == XKB_KEY_Tab || event.keysym == XKB_KEY_ISO_Left_Tab) &&
        (event.modifiers == ui::Modifiers{} || event.modifiers == ui::Modifiers{.shift = true})) {
        const bool backwards = event.modifiers.shift || event.keysym == XKB_KEY_ISO_Left_Tab;
        focused_group_ = keyboard_focus_ ? (focused_group_ + (backwards ? groups_.size() - 1 : 1)) %
                                               groups_.size()
                                         : (backwards ? groups_.size() - 1 : 0);
        for (std::size_t attempt = 0;
             attempt < groups_.size() && groups_[focused_group_].header.empty(); ++attempt)
            focused_group_ =
                (focused_group_ + (backwards ? groups_.size() - 1 : 1)) % groups_.size();
        keyboard_focus_ = true;
        search_focused_ = false;
        reveal_group();
        return;
    }
    if (search_focused_ &&
        (!search_.text().empty() || !event.text.empty() || event.modifiers.ctrl ||
         event.keysym == XKB_KEY_BackSpace || event.keysym == XKB_KEY_Delete) &&
        search_.key(event)) {
        offset_ = 0;
        layout(bounds_);
        redraw_();
        return;
    }
    if (event.modifiers != ui::Modifiers{}) {
        return;
    }
    switch (event.keysym) {
        case XKB_KEY_Return:
        case XKB_KEY_KP_Enter:
        case XKB_KEY_space:
            keyboard_focus_ = true;
            set_expanded(!groups_[focused_group_].expanded);
            break;
        case XKB_KEY_Left:
        case XKB_KEY_Right:
            keyboard_focus_ = true;
            search_focused_ = false;
            set_expanded(event.keysym == XKB_KEY_Right);
            break;
        case XKB_KEY_Up:
            scroll_to(offset_ - kRowHeight);
            break;
        case XKB_KEY_Down:
            scroll_to(offset_ + kRowHeight);
            break;
        case XKB_KEY_Page_Up:
            scroll_to(offset_ - viewport_.height);
            break;
        case XKB_KEY_Page_Down:
            scroll_to(offset_ + viewport_.height);
            break;
        case XKB_KEY_Home:
            scroll_to(0.0F);
            break;
        case XKB_KEY_End:
            scroll_to(max_scroll_);
            break;
        default:
            break;
    }
}

void ShortcutsOverlay::set_expanded(bool expanded) {
    groups_[focused_group_].expanded = expanded;
    layout(bounds_);
    reveal_group();
}

void ShortcutsOverlay::reveal_group() {
    if (viewport_.empty()) {
        redraw_();
        return;
    }
    const auto header = groups_[focused_group_].header;
    if (header.y < viewport_.y) {
        scroll_to(offset_ + header.y - viewport_.y);
    } else if (header.bottom() > viewport_.bottom()) {
        scroll_to(offset_ + header.bottom() - viewport_.bottom());
    } else {
        redraw_();
    }
}

void ShortcutsOverlay::draw(ui::Renderer& renderer, const ui::Rect& bounds,
                            const theme::Palette& palette) {
    if (!open_) {
        return;
    }
    refresh_bindings();
    const float row_width =
        std::max(1.0F, std::min(kMaxCardWidth, bounds.width - 2 * kMargin) - 2 * kPadding - 16);
    const bool narrow = row_width < 480;
    if (prepared_width_ != row_width) {
        prepared_width_ = row_width;
        const float keys_width = std::min(240.0F, row_width * 0.38F);
        for (auto& row : rows_) {
            row.key_lines = wrap(renderer, i18n::keys(row.keys),
                                 std::max(1.0F, narrow ? row_width - 24 : keys_width - 36), 13);
            row.action_lines =
                wrap(renderer, std::string{i18n::tr(row.action)},
                     std::max(1.0F, narrow ? row_width - 24 : row_width - keys_width), 13);
            row.context_lines =
                wrap(renderer, row.context + " · " + row.source,
                     std::max(1.0F, narrow ? row_width - 24 : row_width - keys_width), 11);
            const auto key_height = 18 * static_cast<float>(row.key_lines.size());
            const auto action_height = 18 * static_cast<float>(row.action_lines.size()) +
                                       16 * static_cast<float>(row.context_lines.size());
            row.height =
                10 + (narrow ? key_height + action_height : std::max(key_height, action_height));
        }
    }
    layout(bounds);
    const auto& card = card_;
    draw_dialog_surface(renderer, bounds, card, palette);
    renderer.push_clip(card);
    renderer.draw_text(i18n::tr("Keyboard shortcuts"), card.x + kPadding, card.y + kPadding,
                       kTitleSize, palette.on_surface,
                       std::max(1.0F, close_button_.x - card.x - kPadding - 8.0F));
    renderer.draw_text("×", close_button_.x + 9.0F, close_button_.y + 4.0F, 20.0F,
                       palette.on_surface);
    renderer.draw_text(i18n::tr("Click a group to expand · Tab to select · Enter to toggle"),
                       card.x + kPadding, card.y + kPadding + 28.0F, 11.0F,
                       palette.on_surface_variant, std::max(1.0F, viewport_.width));
    search_.set_accessible_name(std::string{i18n::tr("Search active bindings")});
    search_.draw(renderer, search_bounds_, 13,
                 {palette.surface_container_low, palette.outline, palette.on_surface,
                  theme::readable_foreground(palette.secondary_container, palette.on_surface),
                  search_focused_ ? palette.on_surface : palette.on_surface.with_alpha(0)});
    renderer.push_clip(viewport_);

    const float keys_width = std::min(240.0F, viewport_.width * 0.38F);
    for (std::size_t i = 0; i < groups_.size(); ++i) {
        const auto& group = groups_[i];
        const auto& header = group.header;
        if (header.empty())
            continue;
        const bool focused = keyboard_focus_ && focused_group_ == i;
        renderer.draw_box(header, {.fill = palette.surface_container_high,
                                   .radius = {},
                                   .border_width = focused ? 1.0F : 0.0F,
                                   .border = palette.primary});
        renderer.fill_rect({header.x, header.bottom() - 1.0F, header.width, 1.0F},
                           palette.outline_variant);
        renderer.draw_text(
            group.expanded ? "▾" : "▸", header.x + 4.0F, header.y + 9.0F, kGroupSize,
            theme::readable_foreground(palette.primary, palette.surface_container_high));
        renderer.draw_text(i18n::tr(group.name), header.x + 24.0F, header.y + 9.0F, kGroupSize,
                           palette.on_surface);
        if (!group.expanded && search_.text().empty()) {
            continue;
        }
        float y = header.bottom();
        for (const auto& shortcut : rows_) {
            if (shortcut.group != group.name || !row_visible(shortcut)) {
                continue;
            }
            float key_y = y + 5;
            for (const auto& line : shortcut.key_lines) {
                renderer.draw_text(
                    line, header.x + 24, key_y, kTextSize,
                    theme::readable_foreground(palette.primary, palette.surface_container_high));
                key_y += 18;
            }
            float action_y = narrow ? key_y : y + 5;
            const float action_x = header.x + (narrow ? 24 : keys_width);
            for (const auto& line : shortcut.action_lines) {
                renderer.draw_text(line, action_x, action_y, kTextSize, palette.on_surface);
                action_y += 18;
            }
            for (const auto& line : shortcut.context_lines) {
                renderer.draw_text(line, action_x, action_y, 11, palette.on_surface_variant);
                action_y += 16;
            }
            y += shortcut.height;
        }
    }
    renderer.pop_clip();
    if (max_scroll_ > 0.0F) {
        renderer.draw_box(track_, {.fill = palette.outline_variant, .radius = {}});
        renderer.draw_box(thumb(), {.fill = palette.primary, .radius = {}});
    }
    renderer.pop_clip();
}

void ShortcutsOverlay::draw_continuations(
    ui::Renderer& renderer, const ui::Rect& bounds, const theme::Palette& palette,
    std::span<const std::pair<std::string, std::string>> continuations) {
    if (continuations.empty() || bounds.width < 64 || bounds.height < 64)
        return;
    const float width = std::min(560.0F, bounds.width - 24);
    const auto rows =
        std::min(continuations.size(),
                 static_cast<std::size_t>(std::max(0.0F, (bounds.height - 88) / kRowHeight)));
    const float height = 52 + kRowHeight * static_cast<float>(rows);
    const ui::Rect card{bounds.x + (bounds.width - width) / 2, bounds.bottom() - height - 12, width,
                        height};
    renderer.draw_box(card, {.fill = palette.surface_container_high,
                             .radius = ui::Corners::all(6),
                             .border_width = 1,
                             .border = palette.outline_variant});
    renderer.push_clip(card);
    renderer.draw_text(i18n::tr("Next key · Escape cancels"), card.x + 12, card.y + 12, 13,
                       palette.on_surface, width - 24);
    const float key_width = std::min(180.0F, width * 0.35F);
    for (std::size_t i = 0; i < rows; ++i) {
        const float y = card.y + 40 + static_cast<float>(i) * kRowHeight;
        const auto keys =
            wrap(renderer, i18n::keys(continuations[i].first), std::max(1.0F, key_width - 24), 13);
        const auto descriptions =
            wrap(renderer, continuations[i].second, std::max(1.0F, width - key_width - 12), 13);
        for (std::size_t line = 0; line < std::min(std::size_t{2}, keys.size()); ++line)
            renderer.draw_text(
                keys[line], card.x + 12, y + 18 * static_cast<float>(line), 13,
                theme::readable_foreground(palette.primary, palette.surface_container_high));
        for (std::size_t line = 0; line < std::min(std::size_t{2}, descriptions.size()); ++line)
            renderer.draw_text(descriptions[line], card.x + key_width,
                               y + 18 * static_cast<float>(line), 13, palette.on_surface);
    }
    renderer.pop_clip();
}

}  // namespace rummage::views
