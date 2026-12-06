#include "rummage/core/config_edit.hpp"

#include <algorithm>
#include <charconv>
#include <sstream>
#include <stdexcept>
#include <toml++/toml.hpp>

namespace rummage::core {
namespace {
std::size_t offset(std::string_view text, toml::source_position pos) {
    std::size_t at = 0;
    for (std::uint32_t line = 1; line < pos.line; ++line) {
        const auto next = text.find('\n', at);
        if (next == std::string_view::npos)
            throw std::runtime_error("Cannot locate setting in configuration");
        at = next + 1;
    }
    for (std::uint32_t column = 1; column < pos.column && at < text.size(); ++column) {
        ++at;
        while (at < text.size() && (static_cast<unsigned char>(text[at]) & 0xc0U) == 0x80U)
            ++at;
    }
    return at;
}

std::size_t subtree_end(std::string_view text, const toml::node& node) {
    auto end = offset(text, node.source().end);
    if (const auto* table = node.as_table())
        for (const auto& [key, value] : *table) {
            static_cast<void>(key);
            end = std::max(end, subtree_end(text, value));
        }
    else if (const auto* array = node.as_array())
        for (const auto& value : *array)
            end = std::max(end, subtree_end(text, value));
    return end;
}

// A palette table may have child sections interleaved with unrelated settings.
// Remove its headers and assignments separately, never the span enclosing its subtree.
void table_ranges(std::string_view text, const toml::table& table,
                  std::vector<std::pair<std::size_t, std::size_t>>& ranges) {
    const auto line_range = [&](std::size_t start, std::size_t end) {
        const auto previous = start == 0 ? std::string_view::npos : text.rfind('\n', start - 1);
        const auto next = text.find('\n', end);
        ranges.emplace_back(previous == std::string_view::npos ? 0 : previous + 1,
                            next == std::string_view::npos ? text.size() : next + 1);
    };
    const auto start = offset(text, table.source().begin);
    if (start < text.size() && text[start] == '[')
        line_range(start, start);
    for (const auto& [key, node] : table) {
        if (const auto* child = node.as_table(); child && !child->is_inline())
            table_ranges(text, *child, ranges);
        else
            line_range(offset(text, key.source().begin), offset(text, node.source().end));
    }
}

void erase_table(std::string& text, const toml::table& table) {
    std::vector<std::pair<std::size_t, std::size_t>> ranges;
    table_ranges(text, table, ranges);
    std::ranges::sort(ranges);
    std::vector<std::pair<std::size_t, std::size_t>> merged;
    for (const auto& range : ranges) {
        if (!merged.empty() && range.first <= merged.back().second)
            merged.back().second = std::max(merged.back().second, range.second);
        else
            merged.push_back(range);
    }
    for (auto it = merged.rbegin(); it != merged.rend(); ++it)
        text.erase(it->first, it->second - it->first);
}
}  // namespace

std::string quote_config_string(std::string_view text) {
    std::ostringstream out;
    out << toml::toml_formatter{toml::value<std::string>{std::string{text}}};
    return out.str();
}

ConfigText edit_config_text(std::string text, const std::vector<ConfigEdit>& edits,
                            std::string_view append) {
    try {
        for (const auto& edit : edits) {
            auto doc = toml::parse(text);
            if (edit.remove) {
                auto* table = doc.at_path(edit.table).as_table();
                if (table && edit.key.empty()) {
                    if (table->is_inline()) {
                        const auto bracket = edit.table.rfind('[');
                        std::size_t index = 0;
                        if (bracket == std::string::npos || !edit.table.ends_with(']'))
                            throw std::runtime_error("Only array-table records can be removed");
                        const auto number = std::string_view{edit.table}.substr(
                            bracket + 1, edit.table.size() - bracket - 2);
                        const auto parsed =
                            std::from_chars(number.data(), number.data() + number.size(), index);
                        auto* array = doc.at_path(edit.table.substr(0, bracket)).as_array();
                        if (parsed.ec != std::errc{} ||
                            parsed.ptr != number.data() + number.size() || !array ||
                            index >= array->size())
                            throw std::runtime_error("Cannot locate array-table record");
                        const auto begin = offset(text, array->source().begin);
                        const auto end = offset(text, array->source().end);
                        array->erase(array->begin() + static_cast<std::ptrdiff_t>(index));
                        std::ostringstream out;
                        out << toml::toml_formatter{*array};
                        text.replace(begin, end - begin, out.str());
                        continue;
                    }
                    const auto begin = offset(text, table->source().begin);
                    const auto end = subtree_end(text, *table);
                    if (text.substr(begin, 2) != "[[")
                        throw std::runtime_error(
                            "Only explicit array-table records can be removed");
                    text.erase(begin, end - begin);
                    continue;
                }
                if (table && table->contains(edit.key)) {
                    if (table->is_inline()) {
                        const auto begin = offset(text, table->source().begin);
                        const auto end = offset(text, table->source().end);
                        table->erase(edit.key);
                        std::ostringstream out;
                        out << toml::toml_formatter{*table};
                        text.replace(begin, end - begin, out.str());
                    } else {
                        const auto key = table->find(edit.key);
                        const auto start = offset(text, key->first.source().begin);
                        const auto newline =
                            start == 0 ? std::string::npos : text.rfind('\n', start - 1);
                        const auto begin = newline == std::string::npos ? 0 : newline + 1;
                        const auto end = offset(text, key->second.source().end);
                        text.erase(begin, end - begin);
                    }
                }
                continue;
            }
            const auto value = toml::parse("value = " + edit.value);
            if (value.size() != 1 || !value.contains("value"))
                throw std::runtime_error("Enter one value for each setting");
            auto* table = doc.at_path(edit.table).as_table();
            if (edit.table == "appearance" && edit.key == "colour_sets" && table) {
                const auto* sets = table->get_as<toml::table>(edit.key);
                if (sets && !sets->is_inline()) {
                    erase_table(text, *sets);
                    doc = toml::parse(text);
                    table = doc.at_path(edit.table).as_table();
                }
            }
            const bool motion_table = edit.table == "animations.events" ||
                                      edit.table == "animations.durations" ||
                                      edit.table == "animations.ambient";
            const auto table_key = motion_table ? quote_config_string("animations") + "." +
                                                      quote_config_string(edit.table.substr(11))
                                                : quote_config_string(edit.table);
            // Inline parents cannot be extended by a later [table] declaration. Reformat
            // only that parent when adding a missing nested motion setting.
            if (motion_table && (!table || !table->contains(edit.key))) {
                auto* parent = doc.get_as<toml::table>("animations");
                if (parent && parent->is_inline()) {
                    const auto begin = offset(text, parent->source().begin);
                    const auto end = offset(text, parent->source().end);
                    const auto child_key = edit.table.substr(11);
                    if (!parent->contains(child_key))
                        parent->insert(child_key, toml::table{});
                    auto* child = parent->get_as<toml::table>(child_key);
                    if (!child)
                        throw std::runtime_error("Motion settings section must be a table");
                    child->insert(edit.key, *value.get("value"));
                    std::ostringstream out;
                    out << toml::toml_formatter{*parent};
                    text.replace(begin, end - begin, out.str());
                    continue;
                }
            }
            if (table) {
                if (const auto* node = table->get(edit.key)) {
                    const auto begin = offset(text, node->source().begin);
                    const auto end = offset(text, node->source().end);
                    text.replace(begin, end - begin, edit.value);
                } else if (table->is_inline()) {
                    const auto begin = offset(text, table->source().begin);
                    const auto end = offset(text, table->source().end);
                    table->insert(edit.key, *value.get("value"));
                    std::ostringstream out;
                    out << toml::toml_formatter{*table};
                    text.replace(begin, end - begin, out.str());
                } else {
                    const auto begin = offset(text, table->source().begin);
                    bool explicit_header = begin < text.size() && text[begin] == '[';
                    if (explicit_header && edit.table.find_first_of("[]") == std::string::npos) {
                        // An implicit parent inherits its child's source position. Inserting
                        // after [animations.events] would put enabled inside events instead.
                        const auto newline = text.find('\n', begin);
                        const auto header = toml::parse(text.substr(begin, newline - begin));
                        const auto* declared = header.at_path(edit.table).as_table();
                        explicit_header = declared && declared->empty();
                    }
                    if (!explicit_header) {
                        if (!motion_table && edit.table.find_first_of(".[]") != std::string::npos)
                            throw std::runtime_error("Cannot insert into an implicit action table");
                        text.insert(0, table_key + "." + quote_config_string(edit.key) + " = " +
                                           edit.value + "\n");
                        continue;
                    }
                    const auto newline = text.find('\n', begin);
                    const auto insertion =
                        quote_config_string(edit.key) + " = " + edit.value + "\n";
                    if (newline == std::string::npos)
                        text += "\n" + insertion;
                    else
                        text.insert(newline + 1, insertion);
                }
            } else {
                // New top-level sections and the supported nested motion sections.
                if ((!motion_table && edit.table.find_first_of(".[]") != std::string::npos) ||
                    doc.contains(edit.table))
                    throw std::runtime_error("Cannot create this settings section");
                text += "\n[" + table_key + "]\n" + quote_config_string(edit.key) + " = " +
                        edit.value + "\n";
            }
        }
        text += append;
        static_cast<void>(toml::parse(text));
        return {.text = std::move(text), .error = {}};
    } catch (const std::exception& error) {
        return {.text = {}, .error = error.what()};
    }
}
}  // namespace rummage::core
