#include "rummage/views/details_view.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "draw_helpers.hpp"
#include "item_style.hpp"
#include "rummage/core/i18n.hpp"
#include "rummage/fs/icon.hpp"
#include "rummage/ui/text_field.hpp"
#include "rummage/views/format.hpp"
#include "rummage/views/fuzzy.hpp"

namespace rummage::views {
namespace {

using Field = DetailsView::Field;

constexpr float kPadding = 8.0F;       // either side of the table
constexpr float kCellPadding = 10.0F;  // inside each column
constexpr float kRowInset = 2.0F;      // the highlight box, from the row's edges
constexpr float kIconGap = 10.0F;
constexpr float kTitleSize = 12.0F;
constexpr float kSortIcon = 12.0F;
constexpr float kDividerGrab = 4.0F;  // either side of a divider, for the pointer
constexpr float kItemSlack = 8.0F;    // past the end of a name, still the entry (a press drags it)

constexpr std::size_t index(Field field) { return static_cast<std::size_t>(field); }

constexpr fs::SortKey sort_key(Field field) { return field; }

bool same_order(const fs::SortOrder& a, const fs::SortOrder& b) {
    return a.key == b.key && a.descending == b.descending &&
           a.directories_first == b.directories_first && a.mime == b.mime;
}

}  // namespace

DetailsView::DetailsView(core::EventLoop& loop, core::WorkerPool& pool,
                         fs::DirectoryWatcher& watcher,
                         std::shared_ptr<const fs::MimeDatabase> mime, std::function<void()> redraw,
                         std::function<void(ui::CursorShape)> set_cursor, InfoPane* info_pane,
                         Thumbnails* thumbnails)
    : loop_{loop},
      pool_{pool},
      watcher_{watcher},
      subfolders_{pool, watcher, redraw},
      mime_{std::move(mime)},
      redraw_{std::move(redraw)},
      set_cursor_{std::move(set_cursor)},
      info_pane_{info_pane},
      thumbnails_{thumbnails} {
    order_.mime = mime_.get();
    std::copy(kDetailsWidths.begin(), kDetailsWidths.end() - 1, widths_.begin() + 1);
}

void DetailsView::show(std::shared_ptr<Folder> folder) {
    scrollbar_ = ui::Scrollbar{};
    horizontal_bar_ = ui::Scrollbar{ui::Scrollbar::Axis::horizontal};
    sideways_.jump_to(0);
    if (folder) {
        folder->set_entry_filter(entry_filter_);
    }
    expanded_.clear();
    subfolders_.retain({});
    tree_rows_.clear();
    row_revisions_.clear();
    root_ = folder;
    folder_ = std::move(folder);
    scroller_.jump_to(0.0F);
    hovered_.reset();
    drag_.reset();
    if (folder_) {
        apply_order();
        folder_->request_jump();
    }
    redraw_();
}

void DetailsView::refresh_entry(const std::filesystem::path& path) {
    if (root_ && root_->path() == path.parent_path())
        root_->refresh_entry(path.filename().string());
    if (const auto it = expanded_.find(path.parent_path()); it != expanded_.end())
        it->second->refresh_entry(path.filename().string());
}

void DetailsView::append_rows(const std::shared_ptr<Folder>& folder, std::size_t depth) {
    for (std::size_t i = 0; i < folder->entries().size(); ++i) {
        tree_rows_.push_back({folder, i, depth});
        const auto& entry = folder->entries()[i];
        if (entry.is_directory() && !expanded_.empty()) {
            const auto child = expanded_.find(folder->path_of(entry));
            if (child != expanded_.end())
                append_rows(child->second, depth + 1);
        }
    }
}

void DetailsView::rebuild_rows() {
    bool unchanged = root_ && row_revisions_.size() == expanded_.size() + 1 &&
                     row_revisions_.front() == std::pair{root_.get(), root_->revision()};
    std::size_t revision_index = 1;
    if (unchanged) {
        for (const auto& [path, folder] : expanded_) {
            (void)path;
            if (row_revisions_[revision_index++] != std::pair{folder.get(), folder->revision()}) {
                unchanged = false;
                break;
            }
        }
    }
    if (unchanged)
        return;
    tree_rows_.clear();
    row_revisions_.clear();
    if (!root_)
        return;
    append_rows(root_, 0);
    // A deleted, renamed or hidden ancestor releases its watched subtree.
    std::unordered_set<std::filesystem::path> visible;
    if (!expanded_.empty()) {
        for (const auto& row : tree_rows_) {
            const auto& entry = row.folder->entries()[row.entry];
            if (entry.is_directory())
                visible.insert(row.folder->path_of(entry));
        }
    }
    std::erase_if(expanded_, [&](const auto& item) { return !visible.contains(item.first); });
    if (folder_ != root_ && !expanded_.contains(folder_->path())) {
        folder_->set_cursor(std::nullopt);
        folder_ = root_;
    }
    row_revisions_.emplace_back(root_.get(), root_->revision());
    for (const auto& [path, folder] : expanded_) {
        (void)path;
        row_revisions_.emplace_back(folder.get(), folder->revision());
    }
}

std::optional<std::size_t> DetailsView::cursor_row() const {
    if (!folder_ || !folder_->cursor())
        return std::nullopt;
    if (expanded_.empty() && folder_ == root_)
        return folder_->cursor();
    for (std::size_t i = 0; i < tree_rows_.size(); ++i) {
        if (tree_rows_[i].folder == folder_ && tree_rows_[i].entry == *folder_->cursor())
            return i;
    }
    return std::nullopt;
}

void DetailsView::focus_row(std::size_t row, SelectMode mode, bool press) {
    if (row >= tree_rows_.size())
        return;
    const auto target = tree_rows_[row];
    if (folder_ != target.folder) {
        folder_->set_cursor(std::nullopt);
        folder_ = target.folder;
        // Folder selections cannot span different parent directories.
        mode = SelectMode::replace;
    }
    if (press)
        folder_->press(target.entry, mode);
    else
        folder_->set_cursor(target.entry, mode);
}

void DetailsView::move_row(std::ptrdiff_t delta, SelectMode mode, bool wrap) {
    if (tree_rows_.empty())
        return;
    const auto cursor = cursor_row();
    auto next = cursor ? std::clamp(static_cast<std::ptrdiff_t>(*cursor) + delta, std::ptrdiff_t{0},
                                    static_cast<std::ptrdiff_t>(tree_rows_.size() - 1))
                       : 0;
    if (wrap && cursor) {
        if (delta < 0 && *cursor == 0)
            next = static_cast<std::ptrdiff_t>(tree_rows_.size() - 1);
        else if (delta > 0 && *cursor + 1 == tree_rows_.size())
            next = 0;
    }
    focus_row(static_cast<std::size_t>(next), mode);
}

void DetailsView::toggle_row(std::size_t row) {
    if (row >= tree_rows_.size())
        return;
    const auto target = tree_rows_[row];
    const auto& entry = target.folder->entries()[target.entry];
    if (target.folder->is_external_collection() || !entry.is_directory() ||
        target.folder->is_trash() || target.depth >= 64)
        return;
    const auto path = target.folder->path_of(entry);
    if (expanded_.contains(path)) {
        focus_row(row, SelectMode::replace);
        std::erase_if(expanded_, [&](const auto& item) {
            const auto relative = item.first.lexically_relative(path);
            return !relative.empty() && *relative.begin() != "..";
        });
    } else {
        auto child =
            std::make_shared<Folder>(loop_, pool_, watcher_, mime_, path, redraw_, show_hidden_);
        child->set_order(order_);
        child->set_entry_filter(entry_filter_);
        expanded_.emplace(path, std::move(child));
    }
    rebuild_rows();
    redraw_();
}

bool DetailsView::expandable(std::size_t row) const {
    const auto& target = tree_rows_[row];
    const auto& entry = target.folder->entries()[target.entry];
    if (target.folder->is_external_collection() || !entry.is_directory() ||
        target.folder->is_trash() || target.depth >= 64)
        return false;
    const auto path = target.folder->path_of(entry);
    if (expanded_.contains(path))
        return true;  // Keep the collapse control for an open branch.
    const auto& model = target.folder->model();
    if (model.is_archive()) {
        const auto& inner = model.archive_location().inner;
        const auto* children =
            model.archive_tree()->folder(inner.empty() ? entry.name : inner + "/" + entry.name);
        return children && std::ranges::any_of(*children, [&](const auto& child) {
                   return child.is_directory() && (show_hidden_ || !child.hidden());
               });
    }
    return subfolders_.contains(path, show_hidden_).value_or(false);
}

bool DetailsView::disclosure_at(std::size_t row, float x) const {
    const auto& target = tree_rows_[row];
    const float left = layout_.left[0] + kCellPadding +
                       static_cast<float>(target.depth) * (size_.icon * 0.5F + 4.0F);
    return expandable(row) && x >= left && x < left + size_.icon * 0.5F + 4.0F &&
           x < layout_.left[0] + layout_.width[0];
}

void DetailsView::open(const std::filesystem::path& directory) {
    show(std::make_shared<Folder>(loop_, pool_, watcher_, mime_, directory, redraw_, show_hidden_));
}

std::optional<ViewHit> DetailsView::hit(float x, float y) const {
    if (scrollbar_.hit(scroller_, x, y) || horizontal_bar_.hit(sideways_, x, y))
        return std::nullopt;
    if (!folder_ || x < rows_.x || x >= rows_.right() || y < rows_.y || y >= rows_.bottom()) {
        return std::nullopt;
    }
    const std::optional<std::size_t> row = row_at(x, y);
    bool on_item = false;
    if (row && *row >= item_first_ && *row - item_first_ < item_right_.size()) {
        on_item = x >= layout_.left.at(index(Field::name)) && x < item_right_[*row - item_first_];
    }
    if (row) {
        if (disclosure_at(*row, x))
            return std::nullopt;
        const auto& target = tree_rows_[*row];
        return ViewHit{.folder = target.folder, .entry = target.entry, .on_item = on_item};
    }
    return ViewHit{.folder = root_, .entry = std::nullopt, .on_item = false};
}

std::optional<BandLane> DetailsView::band_lane(const Folder& folder) const {
    if (root_.get() != &folder && !expanded_.contains(folder.path())) {
        return std::nullopt;
    }
    return BandLane{.area = rows_, .offset = scroller_.offset()};
}

std::vector<std::size_t> DetailsView::band_entries(const Folder& folder,
                                                   const ui::Rect& content) const {
    if (root_.get() != &folder && !expanded_.contains(folder.path())) {
        return {};
    }
    std::vector<std::size_t> result;
    for (auto i : rows_touched(content.y, content.bottom(), size_.row, tree_rows_.size())) {
        if (tree_rows_[i].folder.get() == &folder)
            result.push_back(tree_rows_[i].entry);
    }
    return result;
}

void DetailsView::band_scroll(const Folder& folder, float pixels) {
    if (root_.get() == &folder || expanded_.contains(folder.path())) {
        scroller_.jump_to(scroller_.offset() + pixels);
        redraw_();
    }
}

void DetailsView::set_entry_filter(fs::Listing::Predicate filter, bool apply) {
    entry_filter_ = std::move(filter);
    if (!apply)
        return;
    if (root_) {
        root_->set_entry_filter(entry_filter_);
    }
    for (auto& [path, child] : expanded_) {
        child->set_entry_filter(entry_filter_);
    }
    rebuild_rows();
    redraw_();
}

void DetailsView::set_show_hidden(bool show) {
    show_hidden_ = show;
    if (root_)
        root_->set_show_hidden(show);
    for (auto& [path, child] : expanded_)
        child->set_show_hidden(show);
    rebuild_rows();
}

bool DetailsView::loading() const {
    if (subfolders_.loading())
        return true;
    if (root_ && (root_->loading() || root_->cursor_pending()))
        return true;
    for (const auto& [path, child] : expanded_) {
        if (child->loading() || child->cursor_pending())
            return true;
    }
    return false;
}

void DetailsView::sort_by(Field field) {
    const fs::SortKey key = sort_key(field);
    if (order_.key == key) {
        order_.descending = !order_.descending;
    } else {
        order_.key = key;
        order_.descending = false;
    }
    apply_order();
    redraw_();
    if (sorted_) {
        sorted_(order_);
    }
}

void DetailsView::set_directories_first(bool first) {
    if (order_.directories_first == first)
        return;
    order_.directories_first = first;
    apply_order();
    redraw_();
}

void DetailsView::set_sort(fs::SortKey key, bool descending) {
    order_.key = key;
    order_.descending = descending;
    apply_order();
    redraw_();
}

void DetailsView::set_list_size(std::size_t index) {
    list_size_ = std::min(index, kListSizes.size() - 1);
    const ListSize& size = kListSizes.at(list_size_);
    if (size == size_) {
        return;
    }
    // The cursor's row stays where it is on screen.
    const float offset = scroller_.offset();
    const float old_row = size_.row;
    const std::optional<std::size_t> cursor = cursor_row();
    size_ = size;
    if (cursor) {
        // The same height on screen, the whole row still in sight.
        const float screen = std::clamp((static_cast<float>(*cursor) * old_row) - offset, 0.0F,
                                        std::max(0.0F, rows_.height - size_.row));
        scroller_.jump_to(std::max(0.0F, (static_cast<float>(*cursor) * size_.row) - screen));
    } else {
        scroller_.jump_to(offset * size_.row / old_row);
    }
    redraw_();
}

void DetailsView::zoom(std::size_t index) {
    index = std::min(index, kListSizes.size() - 1);
    if (index == list_size_) {
        return;
    }
    set_list_size(index);
    if (zoomed_) {
        zoomed_(index);
    }
}

void DetailsView::set_widths(const DetailsWidths& widths) {
    for (std::size_t i = 0; i + 1 < widths.size(); ++i) {
        widths_.at(i + 1) =
            std::isfinite(widths.at(i))
                ? std::clamp(widths.at(i), kDetailsColumns.at(i + 1).minimum, kMaxDetailsWidth)
                : kDetailsColumns.at(i + 1).width;
    }
    widths_[0] = std::isfinite(widths.back()) && widths.back() > 0
                     ? std::clamp(widths.back(), kDetailsColumns[0].minimum, kMaxDetailsWidth)
                     : 0;
    redraw_();
}

bool DetailsView::column_visible(Field field) const {
    return std::ranges::find(columns_, field) != columns_.end();
}

void DetailsView::set_columns(std::vector<Field> columns) {
    columns_ = {Field::name};
    for (const auto field : columns) {
        if (index(field) < kDetailsColumnCount && !column_visible(field))
            columns_.push_back(field);
    }
    drag_.reset();
    lay_out();
    update_hover();
    redraw_();
}

void DetailsView::set_column_visible(Field field, bool visible) {
    auto columns = columns_;
    if (visible)
        columns.push_back(field);
    else
        std::erase(columns, field);
    set_columns(columns);
}

void DetailsView::move_column(Field field, int direction) {
    auto columns = columns_;
    const auto at = std::ranges::find(columns, field);
    if (at == columns.end() || at == columns.begin())
        return;
    if (direction < 0 && at > columns.begin() + 1)
        std::iter_swap(at, at - 1);
    if (direction > 0 && at + 1 < columns.end())
        std::iter_swap(at, at + 1);
    set_columns(columns);
}

void DetailsView::apply_order() {
    if (root_ && !same_order(root_->order(), order_))
        root_->set_order(order_);
    for (auto& [path, child] : expanded_) {
        if (!same_order(child->order(), order_))
            child->set_order(order_);
        child->set_entry_filter(entry_filter_);
    }
    rebuild_rows();
}

float DetailsView::width(Field field) const {
    return field == Field::name ? layout_.width.at(index(Field::name)) : shown_width(index(field));
}

void DetailsView::set_info_visible(bool visible) {
    info_visible_ = visible;
    redraw_();
}

float DetailsView::width_scale() const {
    return size_.detail / kListSizes.at(kUsualListSize).detail;
}

float DetailsView::shown_width(std::size_t column) const {
    return widths_.at(column) * width_scale();
}

void DetailsView::lay_out() {
    layout_ = {};
    float fixed = 0.0F;
    for (const auto field : columns_) {
        layout_.shown.at(index(field)) = true;
        if (field != Field::name)
            fixed += shown_width(index(field));
    }
    const float table = std::max(0.0F, rows_.width - 2 * kPadding);
    const float name = widths_[0] > 0
                           ? shown_width(0)
                           : std::max(kDetailsColumns[0].minimum * width_scale(), table - fixed);
    sideways_.set_extent(name + fixed + 2 * kPadding, rows_.width);
    float left = rows_.x + kPadding - sideways_.offset();
    for (const auto field : columns_) {
        const auto i = index(field);
        layout_.left.at(i) = left;
        layout_.width.at(i) = field == Field::name ? name : shown_width(i);
        left += layout_.width.at(i);
    }
}

void DetailsView::enter() {
    if (folder_->is_external_collection())
        return;
    const fs::Entry* const entry = folder_->single_selection();
    if (entry == nullptr || !entry->is_directory()) {
        return;
    }
    open(folder_->path_of(*entry));
}

void DetailsView::go_up() {
    if (root_->is_collection())
        return;
    const std::filesystem::path current = root_->path();
    const std::filesystem::path parent = current.parent_path();
    if (parent == current || current.filename().empty()) {
        return;  // at the root
    }
    open(parent);
    folder_->select_name(current.filename().string());
}

void DetailsView::reveal_cursor(Folder::Reveal reveal, Clock::time_point now) {
    const std::optional<std::size_t> cursor = cursor_row();
    const float viewport = rows_.height;
    if (reveal == Folder::Reveal::none || !cursor) {
        return;
    }
    if (viewport <= 0.0F) {
        folder_->request_jump();  // nowhere to show it yet
        return;
    }
    reveal_row(scroller_, *cursor, size_.row, viewport, reveal == Folder::Reveal::jump, now);
}

void DetailsView::draw(ui::Renderer& renderer, const ui::Rect& bounds,
                       const theme::Palette& palette, ui::IconSet& icons, Clock::time_point now) {
    motion_bounds_ = {};
    if (!folder_) {
        return;
    }
    const float top = bounds.y;
    const float pane_width =
        info_visible_ && info_pane_ != nullptr ? info_pane_->width_in(bounds.width) : 0.0F;
    const bool pane = pane_width > 0.0F;
    const float view_width = bounds.width - pane_width;
    pane_edge_ = pane ? bounds.x + view_width : -1.0F;
    header_ = {bounds.x, top, view_width, kHeaderHeight};
    rows_ = {bounds.x, header_.bottom(), view_width,
             std::max(0.0F, bounds.bottom() - header_.bottom())};
    table_bounds_ = rows_;
    lay_out();
    sideways_.advance(now);
    lay_out();
    if (sideways_.max_offset() > 0)
        rows_.height = std::max(0.0F, rows_.height - 20);
    horizontal_bar_.layout(table_bounds_);

    // The header: titles, the sort direction, the dividers.
    renderer.push_clip(header_);
    renderer.fill_rect({header_.x, header_.bottom() - 1.0F, header_.width, 1.0F},
                       palette.outline_variant);
    const fs::SortOrder& order = folder_->order();
    for (const Field field : columns_) {
        const std::size_t i = index(field);
        if (!layout_.shown.at(i)) {
            continue;
        }
        const float left = layout_.left.at(i);
        const float width = layout_.width.at(i);
        const bool sorted = sort_key(field) == order.key;
        const ui::Color color = sorted ? palette.on_surface : palette.on_surface_variant;
        const std::string_view title = i18n::tr(kDetailsColumns.at(i).title);
        const float title_width = text_width(renderer, title, kTitleSize);
        const float text_y = header_.y + ((kHeaderHeight - kTitleSize) / 2.0F) - 2.0F;
        // Sizes are numbers: right-aligned, title included.
        const float title_x =
            field == Field::size ? left + width - kCellPadding - title_width : left + kCellPadding;
        renderer.draw_text(title, title_x, text_y, kTitleSize, color);
        if (sorted) {
            const float icon_x =
                field == Field::size ? title_x - 4.0F - kSortIcon : title_x + title_width + 4.0F;
            icons.draw(renderer, order.descending ? "chevron-down" : "chevron-up", icon_x,
                       header_.y + ((kHeaderHeight - kSortIcon) / 2.0F), kSortIcon, color);
        }
        {
            const bool active = drag_ && drag_->field == field;
            renderer.fill_rect({left + width, header_.y + 8.0F, 1.0F, kHeaderHeight - 16.0F},
                               active ? palette.primary : palette.outline_variant);
        }
    }

    renderer.pop_clip();

    // The rows.
    rebuild_rows();
    const auto& entries = tree_rows_;
    const float content = static_cast<float>(entries.size()) * size_.row;
    scroller_.set_extent(content, rows_.height);
    reveal_cursor(folder_->take_reveal(), now);
    scroller_.advance(now);
    const float offset = scroller_.offset();
    const RowRange range = visible_rows(entries.size(), size_.row, offset, rows_.height);
    const bool media_columns = std::ranges::any_of(columns_, [](Field field) {
        return field >= Field::dimensions && field <= Field::audio_codec;
    });
    if (order_.key >= Field::dimensions && order_.key <= Field::audio_codec) {
        root_->request_media(0, root_->entries().size());
        for (const auto& [path, folder] : expanded_) {
            (void)path;
            folder->request_media(0, folder->entries().size());
        }
    } else if (media_columns) {
        for (std::size_t i = range.first; i < range.last; ++i)
            entries[i].folder->request_media(entries[i].entry, entries[i].entry + 1);
    }

    std::vector<std::filesystem::path> visible;
    for (std::size_t i = range.first; i < range.last; ++i) {
        const auto& row = tree_rows_[i];
        const auto& entry = row.folder->entries()[row.entry];
        if (entry.is_directory() && !row.folder->is_external_collection() &&
            !row.folder->model().is_archive() && !row.folder->is_trash())
            visible.push_back(row.folder->path_of(entry));
    }
    subfolders_.retain(visible);
    renderer.push_clip(rows_);
    const std::optional<std::size_t> cursor = cursor_row();
    const bool cursor_ring = folder_->single_selection() == nullptr;
    const float table_left = rows_.x + kPadding;
    const float table_width = rows_.width - (2.0F * kPadding);
    item_first_ = range.first;
    item_right_.clear();
    for (std::size_t i = range.first; i < range.last; ++i) {
        const auto& row = tree_rows_[i];
        const auto& owner = row.folder;
        const fs::Entry& entry = owner->entries()[row.entry];
        const float y = rows_.y + (static_cast<float>(i) * size_.row) - offset;
        motion_bounds_.include(
            ui::Rect{table_left, y + kRowInset, table_width, size_.row - 2.0F * kRowInset}, rows_,
            cursor == i, owner->is_selected(entry.key()));
        const bool selected = owner->is_selected(entry.key());
        const auto operation = clipboard_marks_ ? clipboard_marks_->operation(owner->path(), entry)
                                                : ClipboardOperation::none;
        const ItemStyle style =
            item_style(palette, entry,
                       {.selected = selected,
                        .cursor = cursor == i,
                        .ring = cursor_ring,
                        .focused = true,
                        .hovered = hovered_ == i,
                        .operation = operation,
                        .drop = drop_ != nullptr && drop_->holds(owner->path(), entry)});
        if (style.fill || style.ring) {
            renderer.draw_box(
                {table_left, y + kRowInset, table_width, size_.row - (2.0F * kRowInset)},
                {.fill = style.fill.value_or(kTransparent),
                 .radius = {},
                 .border_width = style.ring ? 1.5F : 0.0F,
                 .border = style.ring.value_or(kTransparent)});
        }
        // Keep every field readable on selection and clipboard backgrounds.
        const ui::Color detail = selected || operation != ClipboardOperation::none
                                     ? style.text
                                     : palette.on_surface_variant;
        fs::Entry typed = entry;
        typed.mime = owner->mime_of(entry);

        const float arrow_left = layout_.left[0] + kCellPadding +
                                 static_cast<float>(row.depth) * (size_.icon * 0.5F + 4.0F);
        renderer.push_clip({layout_.left[0], y, layout_.width[0], size_.row});
        if (expandable(i)) {
            const auto child = expanded_.find(owner->path_of(entry));
            icons.draw(renderer, child != expanded_.end() ? "chevron-down" : "chevron-right",
                       arrow_left + 2.0F, y + ((size_.row - size_.icon * 0.5F) / 2.0F),
                       size_.icon * 0.5F,
                       child != expanded_.end() && child->second->model().error() ? palette.error
                                                                                  : detail);
        }
        const float name_left = arrow_left + size_.icon * 0.5F + 4.0F;
        if (name_left + size_.icon > rows_.x && name_left < rows_.right() &&
            name_left < layout_.left[0] + layout_.width[0])
            draw_entry_icon(
                renderer, icons, palette, *owner, entry, style,
                show_thumbnails_ ? thumbnails_ : nullptr,
                {name_left, y + ((size_.row - size_.icon) / 2.0F), size_.icon, size_.icon},
                operation == ClipboardOperation::cut,
                cursor == i ? &motion_bounds_.visual : nullptr);
        if (cursor == i)
            motion_bounds_.visual.clip = motion_bounds_.visual.bounds.intersect(rows_).intersect(
                {layout_.left[0], y, layout_.width[0], size_.row});
        const float name_x = name_left + size_.icon + kIconGap;
        const float name_right = layout_.left.at(index(Field::name)) +
                                 layout_.width.at(index(Field::name)) - kCellPadding;
        const bool status = entry.decoration && name_right - name_x >= kStatusWidth + 16;
        if (status)
            draw_entry_status(renderer, palette, entry,
                              {name_right - kStatusWidth, y, kStatusWidth, size_.row});
        const float name_room = name_right - name_x - (status ? kStatusWidth : 0);
        if (edit_ != nullptr && edit_->holds(*owner, entry)) {
            const auto room = ui::Rect{name_x - ui::TextField::kPadding, y + 3.0F,
                                       std::max(1.0F, name_room) + (2.0F * ui::TextField::kPadding),
                                       size_.row - 6.0F}
                                  .intersect(rows_);
            if (!room.empty())
                edit_->place(room, size_.text);
            item_right_.push_back(name_x + name_room);
        } else {
            const float drawn = renderer.draw_text(
                display_name(entry.label(), entry.is_directory(), show_extensions_), name_x,
                y + ((size_.row - size_.text) / 2.0F) - 2.0F, size_.text, style.text,
                std::max(1.0F, name_room), ui::Ellipsis::end);
            item_right_.push_back(name_x + drawn + kItemSlack);
        }

        renderer.pop_clip();
        const float detail_y = y + ((size_.row - size_.detail) / 2.0F) - 2.0F;
        const auto cell = [&](Field field, const std::string& text, bool right) {
            if (!layout_.shown.at(index(field))) {
                return;
            }
            const float left = layout_.left.at(index(field)) + kCellPadding;
            const float room =
                std::max(1.0F, layout_.width.at(index(field)) - (2.0F * kCellPadding));
            if (right) {
                const float width = std::min(text_width(renderer, text, size_.detail), room);
                renderer.draw_text(text, left + room - width, detail_y, size_.detail, detail, room);
            } else {
                renderer.draw_text(text, left, detail_y, size_.detail, detail, room);
            }
        };
        const auto child =
            entry.is_directory() ? expanded_.find(owner->path_of(entry)) : expanded_.end();
        std::string size_text = entry.is_directory() ? std::string{"—"} : format_size(entry.size);
        if (child != expanded_.end()) {
            if (child->second->loading())
                size_text = i18n::tr("Loading…");
            else if (!child->second->model().error()) {
                const auto count = child->second->entries().size();
                size_text = i18n::trn("{} item", "{} items", count);
            }
        }
        cell(Field::size, size_text, true);
        cell(Field::modified, entry.modified_known ? format_time(entry.modified_ns) : "—", false);
        if (layout_.shown.at(index(Field::created)))
            cell(Field::created, entry.created_ns ? format_time(*entry.created_ns) : "—", false);
        if (layout_.shown.at(index(Field::accessed)))
            cell(Field::accessed, entry.accessed_ns ? format_time(*entry.accessed_ns) : "—", false);
        cell(Field::owner, entry.owner, false);
        cell(Field::group, entry.group, false);
        cell(Field::permissions, entry.permissions, false);
        if (layout_.shown.at(index(Field::location)))
            cell(Field::location,
                 (owner->is_collection() ? owner->path_of(entry).parent_path() : owner->path())
                     .string(),
                 false);
        cell(Field::link_target, entry.link_target, false);
        const auto* media = entry.media.get();
        const auto mime_name = mime_->name(typed.mime);
        const std::string missing =
            !media && !owner->is_archive() &&
                    (mime_name.starts_with("image/") || mime_name.starts_with("video/") ||
                     mime_name.starts_with("audio/"))
                ? "…"
                : "—";
        cell(Field::dimensions,
             media && media->width && media->height
                 ? std::format("{} × {}", media->width, media->height)
                 : missing,
             false);
        cell(Field::duration,
             media && media->duration_ms
                 ? std::format("{}:{:02}:{:02}.{:03}", media->duration_ms / 3600000,
                               media->duration_ms / 60000 % 60, media->duration_ms / 1000 % 60,
                               media->duration_ms % 1000)
                 : missing,
             false);
        cell(Field::bitrate,
             media && media->bitrate_bps ? std::format("{} kbit/s", media->bitrate_bps / 1000)
                                         : missing,
             false);
        cell(Field::video_codec,
             media && !media->video_codec.empty() ? media->video_codec : missing, false);
        cell(Field::audio_codec,
             media && !media->audio_codec.empty() ? media->audio_codec : missing, false);
        if (layout_.shown.at(index(Field::rating)))
            cell(Field::rating, entry.rating ? std::to_string(*entry.rating) : "—", true);
        cell(Field::type,
             child != expanded_.end() && child->second->model().error()
                 ? child->second->model().error().message()
             : typed.mime == fs::kUnknownMime ? std::string{"…"}
                                              : std::string{mime_->name(typed.mime)},
             false);
    }

    const fs::DirectoryModel& model = root_->model();
    if (model.error()) {
        draw_centered(renderer, model.error().message(), rows_, rows_.y + 24.0F, size_.text,
                      palette.error);
    } else if (entries.empty() && !root_->loading()) {
        draw_centered(renderer,
                      root_->is_external_collection()
                          ? i18n::tr("No results")
                          : i18n::tr(root_->is_search() ? "Find Files…" : "Empty folder"),
                      rows_, rows_.y + 24.0F, size_.text, palette.on_surface_variant);
    }

    scrollbar_.layout(rows_);
    if (const ui::Rect thumb = scrollbar_.thumb(scroller_); !thumb.empty()) {
        renderer.draw_box(
            thumb,
            {.fill = palette.on_surface_variant.with_alpha(scrollbar_.dragging() ? 0.75F : 0.45F),
             .radius = {}});
    }
    if (drop_ != nullptr && drop_->covers(root_->path())) {
        renderer.draw_box(
            {rows_.x + 2.0F, rows_.y + 2.0F, rows_.width - 4.0F, rows_.height - 4.0F},
            {.fill = kTransparent, .radius = {}, .border_width = 2.0F, .border = palette.primary});
    }
    renderer.pop_clip();
    if (const auto thumb = horizontal_bar_.thumb(sideways_); !thumb.empty()) {
        renderer.fill_rect({table_bounds_.x, rows_.bottom(), table_bounds_.width, 20},
                           palette.surface_container);
        renderer.draw_box(thumb, {.fill = palette.on_surface_variant.with_alpha(
                                      horizontal_bar_.dragging() ? 0.75F : 0.45F),
                                  .radius = {}});
    }
    if (pane) {
        const float pane_top = header_.y;
        const float pane_height = bounds.bottom() - pane_top;
        info_pane_->draw(renderer, {header_.right(), pane_top, pane_width, pane_height}, palette,
                         icons, *folder_, now);
        const bool grabbed = pane_drag_ || (over_divider_ && on_pane_edge(pointer_x_, pointer_y_));
        const float line = grabbed ? 2.0F : 1.0F / renderer.scale();
        renderer.fill_rect({header_.right() - (grabbed ? 1.0F : 0.0F), pane_top, line, pane_height},
                           grabbed ? palette.primary : palette.outline_variant);
    }

    // Batch contiguous sibling rows for MIME sniffing, as in the flat list.
    for (std::size_t i = range.first; i < range.last;) {
        const auto& first = tree_rows_[i];
        std::size_t last = i + 1;
        while (last < range.last && tree_rows_[last].folder == first.folder &&
               tree_rows_[last].entry == first.entry + last - i)
            ++last;
        first.folder->sniff(first.entry, first.entry + last - i);
        i = last;
    }
    update_hover();  // content may have moved under a still pointer
    // Collection rows are flat and preserve the controller's entry order.
    const auto shown = root_;
    if (shown)
        shown->notify_visible_range(range.first, range.last);
}

std::optional<std::size_t> DetailsView::row_at(float x, float y) const {
    if (!folder_ || x < rows_.x || x >= rows_.right() || y < rows_.y || y >= rows_.bottom()) {
        return std::nullopt;
    }
    const auto row = static_cast<std::size_t>((y - rows_.y + scroller_.offset()) / size_.row);
    if (row >= tree_rows_.size()) {
        return std::nullopt;
    }
    return row;
}

std::optional<Field> DetailsView::divider_at(float x, float y) const {
    if (!header_.contains(x, y)) {
        return std::nullopt;
    }
    for (const Field field : columns_) {
        if (layout_.shown.at(index(field)) &&
            std::abs(x - (layout_.left.at(index(field)) + layout_.width.at(index(field)))) <=
                kDividerGrab) {
            return field;
        }
    }
    return std::nullopt;
}

std::optional<Field> DetailsView::title_at(float x, float y) const {
    if (!header_.contains(x, y)) {
        return std::nullopt;
    }
    for (const Field field : columns_) {
        const float left = layout_.left.at(index(field));
        if (layout_.shown.at(index(field)) && x >= left &&
            x < left + layout_.width.at(index(field))) {
            return field;
        }
    }
    return std::nullopt;
}

bool DetailsView::on_pane_edge(float x, float y) const {
    return pane_edge_ >= 0.0F && std::abs(x - pane_edge_) <= InfoPane::kEdgeGrab &&
           y >= header_.y && y < rows_.bottom();
}

void DetailsView::update_hover() {
    const bool dragging = drag_ || pane_drag_;
    const std::optional<std::size_t> row =
        pointer_inside_ && !dragging && !scrollbar_.hit(scroller_, pointer_x_, pointer_y_)
            ? row_at(pointer_x_, pointer_y_)
            : std::nullopt;
    if (row != hovered_) {
        hovered_ = row;
        redraw_();
    }
    const bool over = dragging || (pointer_inside_ && (divider_at(pointer_x_, pointer_y_) ||
                                                       on_pane_edge(pointer_x_, pointer_y_)));
    if (over != over_divider_) {
        over_divider_ = over;
        set_cursor_(over ? ui::CursorShape::ew_resize : ui::CursorShape::standard);
        redraw_();
    }
}

void DetailsView::pointer(const ui::PointerEvent& event, Clock::time_point now) {
    if (!folder_) {
        return;
    }
    rebuild_rows();
    if (!pane_drag_ && !drag_ &&
        (horizontal_bar_.pointer(event, sideways_) || scrollbar_.pointer(event, scroller_))) {
        pointer_inside_ = false;
        update_hover();
        redraw_();
        return;
    }
    using Kind = ui::PointerEvent::Kind;
    switch (event.kind) {
        case Kind::enter:
        case Kind::motion:
            pointer_inside_ = true;
            pointer_x_ = event.x;
            pointer_y_ = event.y;
            if (pane_drag_ && info_pane_ != nullptr) {
                info_pane_->set_width(pane_drag_->start_width + (pane_drag_->start_x - event.x));
            }
            if (drag_) {
                const std::size_t i = index(drag_->field);
                widths_.at(i) =
                    std::clamp((drag_->start_width + event.x - drag_->start_x) / width_scale(),
                               kDetailsColumns.at(i).minimum, kMaxDetailsWidth);
                redraw_();
            }
            update_hover();
            break;
        case Kind::leave:
            pointer_inside_ = false;
            update_hover();
            break;
        case Kind::scroll: {
            if (event.x >= header_.right() && info_pane_ != nullptr &&
                info_pane_->scroll(event, now)) {
                break;
            }
            if (event.modifiers.ctrl && event.wheel_y != 0.0F) {
                // Ctrl+wheel: up makes the rows bigger, one size per notch.
                zoom_wheel_ += event.wheel_y;
                while (zoom_wheel_ <= -1.0F) {
                    zoom_wheel_ += 1.0F;
                    zoom(list_size_ + 1);
                }
                while (zoom_wheel_ >= 1.0F) {
                    zoom_wheel_ -= 1.0F;
                    zoom(list_size_ > 0 ? list_size_ - 1 : 0);
                }
                break;
            }

            const float horizontal = event.wheel_x + (event.modifiers.shift ? event.wheel_y : 0);
            if (horizontal != 0)
                sideways_.wheel(horizontal, now);
            if (event.scroll_x != 0)
                sideways_.finger(event.scroll_x, now);
            if (!event.modifiers.shift && event.wheel_y != 0)
                scroller_.wheel(event.wheel_y, now);
            else if (event.scroll_y != 0)
                scroller_.finger(event.scroll_y, now);
            if (event.scroll_finger && event.scroll_stop) {
                sideways_.release(now);
                scroller_.release(now);
            }
            redraw_();
            break;
        }
        case Kind::press: {
            if (event.button == ui::PointerButton::right) {
                right_click(event.x, event.y);
                break;
            }
            if (event.button != ui::PointerButton::left) {
                break;
            }
            if (info_pane_ != nullptr && on_pane_edge(event.x, event.y)) {
                if (event.click_count == 2) {
                    info_pane_->set_width(InfoPane::kWidth);  // double click: the default
                } else {
                    pane_drag_ = PaneDrag{.start_x = event.x, .start_width = info_pane_->width()};
                }
                update_hover();
                break;
            }
            if (event.x >= header_.right()) {
                if (info_pane_ != nullptr) {
                    static_cast<void>(info_pane_->click(event.x, event.y));
                }
                break;  // the pane, not a row
            }
            if (const std::optional<Field> divider = divider_at(event.x, event.y)) {
                // Freeze the automatic Name width so resizing another column pushes later
                // columns instead of stealing space from Name.
                if (widths_[0] == 0)
                    widths_[0] = width(Field::name) / width_scale();
                drag_ = Drag{.field = *divider, .start_x = event.x, .start_width = width(*divider)};
                redraw_();
                break;
            }
            if (const std::optional<Field> title = title_at(event.x, event.y)) {
                sort_by(*title);
                break;
            }
            if (event.y < rows_.y || event.y >= rows_.bottom()) {
                break;
            }
            const std::optional<std::size_t> row = row_at(event.x, event.y);
            const SelectMode mode = select_mode(event.modifiers, SelectMode::toggle);
            if (row && disclosure_at(*row, event.x)) {
                if (event.click_count == 1)
                    toggle_row(*row);
                break;
            }
            if (event.click_count == 2 && row && mode == SelectMode::replace) {
                focus_row(*row, mode);
                const fs::Entry* const entry = folder_->cursor_entry();
                if (entry != nullptr && !entry->is_directory() && open_) {
                    open_();  // a double click opens a file with its application
                } else {
                    enter();  // ... and a folder in the view
                }
                break;
            }
            if (row || mode == SelectMode::replace) {
                if (row)
                    focus_row(*row, mode, true);
                else {
                    folder_->set_cursor(std::nullopt);
                    folder_ = root_;
                    folder_->press(std::nullopt, mode);
                }
            }
            break;
        }
        case Kind::release:
            if ((drag_ || pane_drag_) && event.button == ui::PointerButton::left) {
                drag_.reset();
                pane_drag_.reset();
                update_hover();
                redraw_();
            }
            break;
    }
}

bool DetailsView::jump_to_prefix(std::string_view prefix) {
    rebuild_rows();
    for (std::size_t i = 0; i < tree_rows_.size(); ++i) {
        const auto& row = tree_rows_[i];
        if (filename_prefix_matches(row.folder->entries()[row.entry].label(), prefix)) {
            focus_row(i, SelectMode::replace);
            redraw_();
            return true;
        }
    }
    return false;
}

bool DetailsView::enter_directory() {
    if (!folder_ || folder_->is_external_collection())
        return false;
    const auto* entry = folder_->single_selection();
    if (!entry || !entry->is_directory())
        return false;
    enter();
    return true;
}

bool DetailsView::parent_directory() {
    if (!root_ || root_->is_collection())
        return false;
    const auto& path = root_->path();
    if (path.filename().empty() || path == path.parent_path())
        return false;
    go_up();
    return true;
}

bool DetailsView::navigate(const NavigationRequest& request) {
    if (!folder_)
        return false;
    rebuild_rows();
    using Target = NavigationRequest::Target;
    if (tree_rows_.empty())
        return true;
    if (request.target == Target::relative &&
        (request.direction == NavigationRequest::Direction::next ||
         request.direction == NavigationRequest::Direction::previous)) {
        (*folder_).move_cursor(navigation_distance(request, 0, 1), request.selection, false);
    } else if (request.target == Target::first)
        focus_row(0, request.selection);
    else if (request.target == Target::last)
        focus_row(tree_rows_.size() - 1, request.selection);
    else if (request.target != Target::relative)
        focus_row(viewport_row(request.target, scroller_.offset(), rows_.height, size_.row,
                               tree_rows_.size()),
                  request.selection);
    else if (request.direction == NavigationRequest::Direction::left ||
             request.direction == NavigationRequest::Direction::right) {
        const auto row = cursor_row();
        if (!row)
            return true;
        const auto target = tree_rows_[*row];
        const auto& entry = target.folder->entries()[target.entry];
        const bool expanded = expanded_.contains(target.folder->path_of(entry));
        if (request.direction == NavigationRequest::Direction::right) {
            if (!expanded)
                toggle_row(*row);
            else if (*row + 1 < tree_rows_.size() && tree_rows_[*row + 1].depth > target.depth)
                focus_row(*row + 1, request.selection);
        } else if (expanded) {
            toggle_row(*row);
        } else if (target.depth > 0) {
            for (auto i = *row; i > 0; --i) {
                if (tree_rows_[i - 1].depth < target.depth) {
                    focus_row(i - 1, request.selection);
                    break;
                }
            }
        }
    } else {
        move_row(navigation_distance(request, rows_.height, size_.row), request.selection,
                 request.amount == NavigationRequest::Amount::item && wrap_navigation_);
    }
    redraw_();
    return true;
}

std::size_t DetailsView::find_match_count(std::string_view query) {
    if (query.empty())
        return 0;
    rebuild_rows();
    return static_cast<std::size_t>(std::ranges::count_if(tree_rows_, [&](const auto& row) {
        return filename_contains(row.folder->entries()[row.entry].label(), query);
    }));
}

bool DetailsView::find_next(std::string_view query, bool backwards, bool include_current) {
    if (query.empty())
        return false;
    rebuild_rows();
    const auto count = tree_rows_.size();
    if (count == 0)
        return false;
    const auto cursor = cursor_row();
    const auto first = cursor.value_or(backwards ? count - 1 : 0);
    for (std::size_t step = cursor && !include_current ? 1 : 0, end = step + count; step < end;
         ++step) {
        const auto index =
            backwards ? (first + count - step % count) % count : (first + step) % count;
        const auto& row = tree_rows_[index];
        if (filename_contains(row.folder->entries()[row.entry].label(), query)) {
            focus_row(index, folder_->navigation_selection(SelectMode::replace));
            redraw_();
            return true;
        }
    }
    return false;
}

bool DetailsView::key(const ui::KeyEvent& event, Clock::time_point /*now*/) {
    if (!folder_) {
        return false;
    }
    rebuild_rows();
    Folder& folder = *folder_;
    const auto visible = static_cast<std::ptrdiff_t>(rows_.height / size_.row);
    const std::ptrdiff_t page = std::max<std::ptrdiff_t>(1, visible > 1 ? visible - 1 : visible);
    const std::optional<std::size_t> cursor = folder.cursor();
    const SelectMode mode = select_mode(event.modifiers, SelectMode::keep);
    const bool ctrl = event.modifiers.ctrl;
    switch (event.keysym) {
        case XKB_KEY_plus:
        case XKB_KEY_equal:
        case XKB_KEY_KP_Add:
            if (!ctrl) {
                return false;
            }
            zoom(list_size_ + 1);
            break;
        case XKB_KEY_minus:
        case XKB_KEY_KP_Subtract:
            if (!ctrl) {
                return false;
            }
            zoom(list_size_ > 0 ? list_size_ - 1 : 0);
            break;
        case XKB_KEY_0:
        case XKB_KEY_KP_0:
            if (!ctrl) {
                return false;
            }
            zoom(kUsualListSize);
            break;
        case XKB_KEY_Up:
            if (event.modifiers.alt) {
                go_up();
            } else {
                move_row(-1, mode, wrap_navigation_);
            }
            break;
        case XKB_KEY_Down:
            if (event.modifiers.alt) {
                enter();
            } else {
                move_row(1, mode, wrap_navigation_);
            }
            break;
        case XKB_KEY_Left: {
            const auto row = cursor_row();
            if (!row)
                break;
            const auto& target = tree_rows_[*row];
            const auto& entry = target.folder->entries()[target.entry];
            if (expanded_.contains(target.folder->path_of(entry)))
                toggle_row(*row);
            else if (target.depth > 0) {
                for (std::size_t i = *row; i > 0; --i) {
                    if (tree_rows_[i - 1].depth < target.depth) {
                        focus_row(i - 1, mode);
                        break;
                    }
                }
            }
            break;
        }
        case XKB_KEY_Right: {
            const auto row = cursor_row();
            if (!row)
                break;
            const auto& target = tree_rows_[*row];
            const auto& entry = target.folder->entries()[target.entry];
            if (!expanded_.contains(target.folder->path_of(entry)))
                toggle_row(*row);
            else if (*row + 1 < tree_rows_.size() && tree_rows_[*row + 1].depth > target.depth)
                focus_row(*row + 1, mode);
            break;
        }
        case XKB_KEY_Page_Down:
            move_row(page, mode);
            break;
        case XKB_KEY_Page_Up:
            move_row(-page, mode);
            break;
        case XKB_KEY_Home:
            focus_row(0, mode);
            break;
        case XKB_KEY_End:
            focus_row(tree_rows_.empty() ? 0 : tree_rows_.size() - 1, mode);
            break;
        case XKB_KEY_space:
            if (!ctrl || !cursor) {
                return false;  // plain Space is for Quick Look
            }
            folder.set_cursor(cursor, SelectMode::toggle);
            break;
        case XKB_KEY_a:
        case XKB_KEY_A:
            if (!ctrl) {
                return false;
            }
            folder.select_all();
            break;
        case XKB_KEY_i:
        case XKB_KEY_I:
            if (!ctrl || !event.modifiers.shift) {
                return false;
            }
            folder.invert_selection();
            break;
        case XKB_KEY_Escape:
            folder.collapse_selection();
            break;
        case XKB_KEY_Return:
        case XKB_KEY_KP_Enter:
            enter();
            break;
        case XKB_KEY_BackSpace:
            go_up();
            break;
        default:
            return false;
    }
    redraw_();
    return true;
}

void DetailsView::right_click(float x, float y) {
    if (!folder_) {
        return;
    }
    if (header_.contains(x, y)) {
        if (header_menu_)
            header_menu_(x, y, title_at(x, y));
        return;
    }
    if (x < header_.right()) {  // the pane keeps the selection it shows
        if (y < rows_.y || y >= rows_.bottom()) {
            return;  // the titles
        }
        const std::optional<std::size_t> row = row_at(x, y);
        if (!row) {
            folder_->set_cursor(std::nullopt);
            folder_ = root_;  // empty space: the root folder's own menu
        } else {
            const auto& target = tree_rows_[*row];
            focus_row(*row, target.folder->is_selected(target.folder->entries()[target.entry].key())
                                ? SelectMode::keep
                                : SelectMode::replace);
        }
    }
    if (menu_) {
        menu_(x, y);
    }
}

std::optional<std::pair<float, float>> DetailsView::cursor_anchor() const {
    const std::optional<std::size_t> cursor = cursor_row();
    if (!cursor) {
        return std::nullopt;
    }
    const float bottom =
        rows_.y + (static_cast<float>(*cursor + 1) * size_.row) - scroller_.offset();
    if (bottom - size_.row < rows_.y || bottom > rows_.bottom()) {
        return std::nullopt;
    }
    return std::pair{rows_.x + 48.0F, bottom};
}

}  // namespace rummage::views
