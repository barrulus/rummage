#include "rummage/views/colour_editor.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "draw_helpers.hpp"
#include "rummage/core/i18n.hpp"
#include "rummage/views/dialog_chrome.hpp"

namespace rummage::views {
namespace {
constexpr float kControlsHeight = 178;

std::string role_label(std::string_view key) {
    if (key == "surface")
        return std::string{i18n::tr("Background")};
    if (key == "surface_container_high")
        return std::string{i18n::tr("Panels")};
    if (key == "surface_container_highest")
        return std::string{i18n::tr("Controls")};
    if (key == "primary_container")
        return std::string{i18n::tr("Selection")};
    if (key == "error")
        return std::string{i18n::tr("Errors")};
    if (key == "primary")
        return std::string{i18n::tr("Accent")};
    if (key == "on_surface")
        return std::string{i18n::tr("Text")};
    if (key == "on_surface_variant")
        return std::string{i18n::tr("Secondary text")};
    std::string result{key};
    std::ranges::replace(result, '_', ' ');
    if (!result.empty())
        result[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(result[0])));
    return result;
}

bool valid_hex(std::string_view value) {
    return (value.size() == 7 || value.size() == 9) && value.front() == '#' &&
           value.find_first_not_of("0123456789abcdefABCDEF", 1) == std::string_view::npos;
}
}  // namespace

ColourEditor::ColourEditor(std::function<void()> redraw, Apply apply)
    : redraw_{std::move(redraw)}, apply_{std::move(apply)}, choices_{redraw_} {}

void ColourEditor::open(const core::Config::Appearance& appearance, const theme::Palette& palette) {
    draft_ = appearance;
    source_palette_ = palette;
    open_ = true;
    focus_ = "choose";
    select(appearance.colour_set);
    working_.opacity = appearance.background_opacity;
}

void ColourEditor::cancel() {
    choices_.close();
    open_ = dragging_ = false;
    redraw_();
}

void ColourEditor::select(std::string name) {
    selected_ = std::move(name);
    draft_.colour_set = selected_;
    working_ = theme::selected_colour_set(draft_).value_or(
        theme::capture_colour_set(source_palette_, draft_.background_opacity));
    // The global opacity remains independently editable after selecting a set.
    if (selected_ == "Dark" || selected_ == "Light")
        working_.opacity = 1;
    const auto palette = theme::colour_set_palette(working_);
    colors_.clear();
    for (const auto& role : theme::palette_roles()) {
        colors_.emplace_back(theme::color_hex(palette.*role.member));
        colors_.back().set_accessible_name(role_label(role.name));
    }
    name_.set_text(draft_.colour_sets.contains(selected_) ? selected_ : "");
    modified_ = false;
    error_.clear();
    scroller_.jump_to(0);
    redraw_();
}

void ColourEditor::set_color(std::string_view role, std::string value) {
    const auto roles = theme::palette_roles();
    for (std::size_t i = 0; i < roles.size(); ++i)
        if (role == roles[i].name)
            colors_[i].set_text(std::move(value));
    redraw_();
}

void ColourEditor::set_opacity(float value) {
    if (!std::isfinite(value))
        return;
    working_.opacity = std::clamp(value, 0.0F, 1.0F);
    redraw_();
}

void ColourEditor::save_as(std::string name) {
    name_.set_text(std::move(name));
    redraw_();
}

bool ColourEditor::collect() {
    auto next = working_;
    const auto roles = theme::palette_roles();
    const auto palette = theme::colour_set_palette(working_);
    for (std::size_t i = 0; i < roles.size(); ++i) {
        const auto& value = colors_[i].text();
        if (!valid_hex(value)) {
            error_ = role_label(roles[i].name) + ": " +
                     std::string{i18n::tr("Use #RRGGBB or #RRGGBBAA")};
            focus_ = "color" + std::to_string(i);
            reveal_focus();
            return false;
        }
        if (value != theme::color_hex(palette.*roles[i].member)) {
            next.colors[roles[i].name] = value;
            modified_ = true;
        }
    }
    working_ = std::move(next);
    error_.clear();
    return true;
}

theme::Palette ColourEditor::preview() const {
    auto set = working_;
    const auto roles = theme::palette_roles();
    for (std::size_t i = 0; i < colors_.size(); ++i)
        if (valid_hex(colors_[i].text()))
            set.colors[roles[i].name] = colors_[i].text();
    return theme::colour_set_palette(set);
}

bool ColourEditor::save() {
    if (!collect()) {
        redraw_();
        return false;
    }
    auto candidate = draft_;
    const auto name = name_.text();
    if (!name.empty()) {
        if (name == "Dark" || name == "Light" || name.size() > 80 || name.front() == ' ' ||
            name.back() == ' ' ||
            std::ranges::any_of(name, [](unsigned char c) { return c < 32 || c == 127; }))
            error_ = i18n::tr(
                "Choose a non-reserved name of 1–80 characters without surrounding spaces.");
        else if (name != selected_ && draft_.colour_sets.contains(name))
            error_ = i18n::tr("A colour set with that name already exists.");
        if (!error_.empty()) {
            focus_ = "name";
            redraw_();
            return false;
        }
        // Capture every displayed colour so a source-derived set is independent of future source
        // changes.
        auto saved = working_;
        const auto snapshot = theme::capture_colour_set(preview(), working_.opacity);
        for (const auto& [role, color] : snapshot.colors)
            saved.colors[role] = color;
        candidate.colour_sets[name] = std::move(saved);
        candidate.colour_set = name;
    } else if (modified_) {
        error_ = i18n::tr("Enter a name to save these colours as a new set.");
        focus_ = "name";
        redraw_();
        return false;
    }
    error_ =
        apply_({{"appearance", "colour_sets", theme::serialize_colour_sets(candidate.colour_sets)},
                {"appearance", "colour_set", core::quote_config_string(candidate.colour_set)},
                {"appearance", "background_opacity", std::format("{:g}", working_.opacity)}});
    if (error_.empty())
        cancel();
    else
        redraw_();
    return error_.empty();
}

void ColourEditor::erase() {
    if (!draft_.colour_sets.erase(selected_))
        return;
    select("");
}

void ColourEditor::reset() {
    const bool dark = working_.dark;
    working_ = {.dark = dark};
    const auto p = theme::colour_set_palette(working_);
    const auto roles = theme::palette_roles();
    for (std::size_t i = 0; i < roles.size(); ++i)
        colors_[i].set_text(theme::color_hex(p.*roles[i].member));
    modified_ = true;
    error_.clear();
    redraw_();
}

ui::CursorShape ColourEditor::cursor_at(float x, float y) const {
    if (!choices_.is_open() && list_.contains(x, y) &&
        (name_.bounds().contains(x, y) ||
         (list_.contains(x, y) && std::ranges::any_of(colors_, [&](const auto& field) {
              return field.bounds().contains(x, y);
          }))))
        return ui::CursorShape::text;
    return ui::CursorShape::standard;
}

ui::TextField* ColourEditor::input_field() {
    if (!open_ || choices_.is_open())
        return nullptr;
    if (focus_ == "name")
        return &name_;
    for (std::size_t i = 0; i < colors_.size(); ++i)
        if (focus_ == "color" + std::to_string(i))
            return &colors_[i];
    return nullptr;
}

void ColourEditor::paste(std::string_view text) {
    if (auto* field = input_field())
        field->insert(text.substr(0, text.find_first_of("\r\n")));
    redraw_();
}

std::string ColourEditor::copy_selection(bool cut) {
    auto* field = input_field();
    if (!field)
        return {};
    const auto text = field->selected_text();
    if (cut) {
        field->insert("");
        redraw_();
    }
    return text;
}

void ColourEditor::reveal_focus() {
    for (std::size_t i = 0; i < colors_.size(); ++i)
        if (focus_ == "color" + std::to_string(i)) {
            const float top = kControlsHeight + static_cast<float>(i) * 40;
            if (top < scroller_.offset() || top + 40 > scroller_.offset() + list_.height)
                scroller_.jump_to(top - std::max(0.0F, (list_.height - 40) / 2));
            return;
        }
    if (focus_ == "choose" || focus_ == "name" || focus_ == "delete" || focus_ == "minus" ||
        focus_ == "slider" || focus_ == "plus")
        scroller_.jump_to(0);
}

void ColourEditor::activate(std::string_view id) {
    if (id == "cancel")
        cancel();
    else if (id == "save")
        save();
    else if (id == "reset")
        reset();
    else if (id == "delete")
        erase();
    else if (id == "minus")
        set_opacity(working_.opacity - .05F);
    else if (id == "plus")
        set_opacity(working_.opacity + .05F);
    else if (id == "choose") {
        std::vector<MenuItem> items;
        const auto add = [&](std::string name, std::string label) {
            items.push_back({.id = name,
                             .label = std::move(label),
                             .keys = {},
                             .radio = true,
                             .checked = selected_ == name,
                             .empty_text = {},
                             .children = {},
                             .action = [this, name] { select(name); }});
        };
        add("", std::string{i18n::tr("Follow palette source")});
        add("Dark", std::string{i18n::tr("Dark")});
        add("Light", std::string{i18n::tr("Light")});
        for (const auto& [name, set] : draft_.colour_sets)
            add(name, name);
        const auto found =
            std::ranges::find_if(buttons_, [](const Button& b) { return b.id == "choose"; });
        if (found != buttons_.end())
            choices_.open(found->bounds.x, found->bounds.bottom(), std::move(items), true);
    }
    redraw_();
}

bool ColourEditor::key(const ui::KeyEvent& event) {
    if (!open_)
        return false;
    if (choices_.key(event))
        return true;
    if (event.keysym == XKB_KEY_Escape) {
        cancel();
        return true;
    }
    if (event.modifiers.ctrl && (event.keysym == XKB_KEY_s || event.keysym == XKB_KEY_Return)) {
        save();
        return true;
    }
    if (event.keysym == XKB_KEY_Tab || event.keysym == XKB_KEY_ISO_Left_Tab) {
        std::vector<std::string> order{"choose", "name", "delete", "minus", "slider", "plus"};
        for (std::size_t i = 0; i < colors_.size(); ++i)
            order.push_back("color" + std::to_string(i));
        order.insert(order.end(), {"reset", "save", "cancel"});
        auto it = std::ranges::find(order, focus_);
        auto index = it == order.end() ? 0 : static_cast<int>(it - order.begin());
        const auto count = static_cast<int>(order.size());
        index = (index +
                 (event.modifiers.shift || event.keysym == XKB_KEY_ISO_Left_Tab ? count - 1 : 1)) %
                count;
        focus_ = order[static_cast<std::size_t>(index)];
        reveal_focus();
    } else if (focus_ == "slider" &&
               (event.keysym == XKB_KEY_Left || event.keysym == XKB_KEY_Right))
        set_opacity(working_.opacity + (event.keysym == XKB_KEY_Left ? -.01F : .01F));
    else if (auto* field = input_field())
        field->key(event);
    else if (event.keysym == XKB_KEY_Return || event.keysym == XKB_KEY_space)
        activate(focus_);
    redraw_();
    return true;
}

void ColourEditor::pointer(const ui::PointerEvent& event) {
    if (!open_ || choices_.pointer(event))
        return;
    if (event.kind == ui::PointerEvent::Kind::release)
        dragging_ = false;
    if ((event.kind == ui::PointerEvent::Kind::press && event.button == ui::PointerButton::left &&
         list_.contains(event.x, event.y) && slider_.contains(event.x, event.y)) ||
        (dragging_ && event.kind == ui::PointerEvent::Kind::motion)) {
        dragging_ = true;
        focus_ = "slider";
        set_opacity((event.x - slider_.x) / std::max(1.0F, slider_.width));
        return;
    }
    if (scrollbar_.pointer(event, scroller_)) {
        redraw_();
        return;
    }
    if (event.kind == ui::PointerEvent::Kind::scroll && list_.contains(event.x, event.y)) {
        scroller_.jump_to(scroller_.offset() +
                          (event.wheel_y != 0 ? event.wheel_y * 40 : event.scroll_y));
        redraw_();
        return;
    }
    if (event.kind == ui::PointerEvent::Kind::press && event.button == ui::PointerButton::left) {
        for (const auto& b : buttons_)
            if (b.bounds.contains(event.x, event.y)) {
                const auto id = b.id;
                focus_ = id;
                activate(id);
                return;
            }
        if (list_.contains(event.x, event.y) && name_.bounds().contains(event.x, event.y))
            focus_ = "name";
        else if (list_.contains(event.x, event.y))
            for (std::size_t i = 0; i < colors_.size(); ++i)
                if (colors_[i].bounds().contains(event.x, event.y))
                    focus_ = "color" + std::to_string(i);
    }
    if (auto* field = input_field())
        field->pointer(event);
    redraw_();
}

void ColourEditor::draw(ui::Renderer& r, const ui::Rect& bounds) {
    if (!open_)
        return;
    const auto palette = preview();
    const auto frame = DialogFrame::fit(bounds, 620, 700, 100);
    frame.draw(r, bounds, palette, i18n::tr("Colours and transparency"));
    buttons_.clear();
    auto hit_clip = frame.body;
    const auto button = [&](std::string id, std::string label, ui::Rect rect,
                            DialogButton style = DialogButton::normal) {
        draw_dialog_button(r, rect, palette, label, focus_ == id, style);
        buttons_.push_back({std::move(id), rect.intersect(hit_clip)});
    };
    const float x = frame.body.x + 16, w = std::max(1.0F, frame.body.width - 46);
    list_ = {x, frame.body.y, w + 14, frame.body.height};
    scroller_.set_extent(kControlsHeight + static_cast<float>(colors_.size()) * 40 + 8,
                         list_.height);
    scrollbar_.layout(list_);
    float y = frame.body.y + 8 - scroller_.offset();
    r.push_clip(frame.body);
    button("choose",
           std::string{i18n::tr("Colour set")} + ": " +
               (selected_.empty() ? std::string{i18n::tr("Follow palette source")} : selected_),
           {x, y, w, 30});
    y += 40;
    r.draw_text(i18n::tr("Save as"), x, y + 8, 12, palette.on_surface, 62);
    const auto field_colors = [&](bool focused) {
        return ui::FieldColors{.background = palette.surface_container_highest,
                               .border = focused ? palette.primary : palette.outline,
                               .text = palette.on_surface,
                               .selection = palette.primary_container,
                               .caret = palette.on_surface.with_alpha(focused ? 1 : 0)};
    };
    name_.set_accessible_name(std::string{i18n::tr("Colour set name")});
    name_.draw(r, {x + 68, y, std::max(1.0F, w - 208), 30}, 13, field_colors(focus_ == "name"));
    button("delete", std::string{i18n::tr("Delete set")}, {x + w - 130, y, 130, 30});
    y += 42;
    r.draw_text(
        i18n::trf("Background opacity: {}%", static_cast<int>(working_.opacity * 100 + .5F)), x, y,
        13, palette.on_surface, w);
    y += 24;
    button("minus", "−", {x, y, 36, 28});
    button("plus", "+", {x + w - 36, y, 36, 28});
    slider_ = {x + 42, y, std::max(1.0F, w - 84), 28};
    core::AccessibleNode slider;
    slider.id = "colour-opacity";
    slider.name =
        i18n::trf("Background opacity: {}%", static_cast<int>(working_.opacity * 100 + .5F));
    slider.role = core::AccessibleRole::button;
    slider.focused = focus_ == "slider";
    r.accessible(std::move(slider), slider_);
    r.draw_box({slider_.x, y + 12, slider_.width, 4},
               {.fill = palette.outline_variant, .radius = ui::Corners::all(2)});
    r.fill_rect({slider_.x, y + 12, slider_.width * working_.opacity, 4}, palette.primary);
    r.draw_box({slider_.x + slider_.width * working_.opacity - 5, y + 6, 10, 16},
               {.fill = palette.primary,
                .radius = ui::Corners::all(4),
                .border_width = focus_ == "slider" ? 1.0F : 0.0F,
                .border = palette.on_surface});
    y += 38;
    r.draw_text(i18n::tr("Preview colours here, then Save to apply. Escape cancels."), x, y, 11,
                palette.on_surface_variant, w);
    y += 26;
    r.push_clip(list_);
    const auto roles = theme::palette_roles();
    for (std::size_t i = 0; i < colors_.size(); ++i) {
        const float row_y = y + static_cast<float>(i) * 40;
        const ui::Rect row{x, row_y, w, 34};
        draw_glass_control(r, row, palette);
        r.draw_text(role_label(roles[i].name), x + 10, row_y + 9, 12, palette.on_surface,
                    std::max(1.0F, row.width - 160));
        colors_[i].draw(r, {row.right() - 146, row_y + 3, 112, 28}, 12,
                        field_colors(focus_ == "color" + std::to_string(i)));
        r.draw_box({row.right() - 26, row_y + 7, 20, 20}, {.fill = palette.*roles[i].member,
                                                           .radius = ui::Corners::all(3),
                                                           .border_width = 1,
                                                           .border = palette.on_surface_variant});
    }
    r.fill_rect(scrollbar_.thumb(scroller_), palette.outline);
    r.pop_clip();
    r.pop_clip();
    hit_clip = frame.footer;
    r.push_clip(frame.footer);
    r.draw_text(
        error_.empty() ? i18n::tr("Name a set to keep your colours and opacity together.") : error_,
        x, frame.footer.y + 12, 12, error_.empty() ? palette.on_surface_variant : palette.error, w);
    const float bottom = frame.footer.bottom() - 44;
    button("reset", std::string{i18n::tr("Reset")}, {x, bottom, 84, 30});
    button("save", std::string{i18n::tr("Save")}, {x + w - 176, bottom, 80, 30},
           DialogButton::primary);
    button("cancel", std::string{i18n::tr("Cancel")}, {x + w - 88, bottom, 88, 30});
    r.pop_clip();
    choices_.draw(r, bounds, palette);
}
}  // namespace rummage::views
