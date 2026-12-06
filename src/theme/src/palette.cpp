#include "rummage/theme/palette.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <system_error>
#include <toml++/toml.hpp>
#include <utility>
#include <vector>

#include "rummage/core/config.hpp"
#include "rummage/core/config_edit.hpp"
#include "rummage/core/file.hpp"
#include "rummage/theme/desktop.hpp"

namespace rummage::theme {
namespace {

using Role = PaletteRole;

constexpr std::array kRoles{
    Role{"surface", &Palette::surface},
    Role{"surface_container_high", &Palette::surface_container_high},
    Role{"surface_container_highest", &Palette::surface_container_highest},
    Role{"on_surface", &Palette::on_surface},
    Role{"on_surface_variant", &Palette::on_surface_variant},
    Role{"primary", &Palette::primary},
    Role{"primary_container", &Palette::primary_container},
    Role{"error", &Palette::error},
    Role{"on_primary", &Palette::on_primary},
    Role{"on_primary_container", &Palette::on_primary_container},
    Role{"secondary", &Palette::secondary},
    Role{"on_secondary", &Palette::on_secondary},
    Role{"secondary_container", &Palette::secondary_container},
    Role{"on_secondary_container", &Palette::on_secondary_container},
    Role{"tertiary", &Palette::tertiary},
    Role{"on_tertiary", &Palette::on_tertiary},
    Role{"tertiary_container", &Palette::tertiary_container},
    Role{"on_tertiary_container", &Palette::on_tertiary_container},
    Role{"on_error", &Palette::on_error},
    Role{"error_container", &Palette::error_container},
    Role{"on_error_container", &Palette::on_error_container},
    Role{"surface_variant", &Palette::surface_variant},
    Role{"surface_dim", &Palette::surface_dim},
    Role{"surface_bright", &Palette::surface_bright},
    Role{"surface_container_lowest", &Palette::surface_container_lowest},
    Role{"surface_container_low", &Palette::surface_container_low},
    Role{"surface_container", &Palette::surface_container},
    Role{"outline", &Palette::outline},
    Role{"outline_variant", &Palette::outline_variant},
    Role{"shadow", &Palette::shadow},
    Role{"scrim", &Palette::scrim},
    Role{"hover", &Palette::hover},
    Role{"on_hover", &Palette::on_hover},
};

// "#rrggbb" or "#rrggbbaa", either case.
std::optional<Color> parse_hex(std::string_view text) {
    if ((text.size() != 7 && text.size() != 9) || text.front() != '#') {
        return std::nullopt;
    }
    const std::string_view digits = text.substr(1);
    std::uint32_t value = 0;
    const auto [end, error] =
        std::from_chars(digits.data(), digits.data() + digits.size(), value, 16);
    if (error != std::errc{} || end != digits.data() + digits.size()) {
        return std::nullopt;
    }
    return digits.size() == 6 ? Color::rgb(value) : Color::rgba(value);
}

// Problems with their position, printed in file order (toml++ tables iterate by key).
class Problems {
public:
    explicit Problems(std::string_view source) : source_{source} {}

    void report(const toml::source_region& where, std::string_view what) {
        problems_.push_back({where.begin, std::format("{}:{}:{}: {}", source_, where.begin.line,
                                                      where.begin.column, what)});
    }

    [[nodiscard]] std::vector<std::string> take() {
        std::ranges::stable_sort(problems_, [](const Problem& a, const Problem& b) {
            return std::pair{a.where.line, a.where.column} <
                   std::pair{b.where.line, b.where.column};
        });
        std::vector<std::string> out;
        out.reserve(problems_.size());
        for (Problem& problem : problems_) {
            out.push_back(std::move(problem.text));
        }
        problems_.clear();
        return out;
    }

private:
    struct Problem {
        toml::source_position where;
        std::string text;
    };

    std::string_view source_;
    std::vector<Problem> problems_;
};

bool read_colors(const toml::node& node, Problems& problems, Palette& palette) {
    const toml::table* table = node.as_table();
    if (table == nullptr) {
        problems.report(node.source(), "'colors' must be a section ([colors]); file ignored");
        return false;
    }
    bool valid = true;
    for (const Role& role : kRoles) {
        const toml::node* value = table->get(role.name);
        if (value == nullptr) {
            continue;
        }
        const auto* text = value->as_string();
        const std::optional<Color> color = text != nullptr ? parse_hex(text->get()) : std::nullopt;
        if (!color) {
            problems.report(value->source(),
                            std::format("'colors.{}' must be \"#rrggbb\" or \"#rrggbbaa\"; "
                                        "file ignored",
                                        role.name));
            valid = false;
            continue;
        }
        palette.*role.member = *color;
    }
    // Preserve every explicit role, including intentionally low-contrast foregrounds.
    // A background override invalidates its generated foreground, not the surface ladder.
    constexpr std::array pairs{
        std::pair{&Palette::primary, &Palette::on_primary},
        std::pair{&Palette::primary_container, &Palette::on_primary_container},
        std::pair{&Palette::secondary, &Palette::on_secondary},
        std::pair{&Palette::secondary_container, &Palette::on_secondary_container},
        std::pair{&Palette::tertiary, &Palette::on_tertiary},
        std::pair{&Palette::tertiary_container, &Palette::on_tertiary_container},
        std::pair{&Palette::error, &Palette::on_error},
        std::pair{&Palette::error_container, &Palette::on_error_container},
        std::pair{&Palette::surface, &Palette::on_surface},
        std::pair{&Palette::surface_variant, &Palette::on_surface_variant},
    };
    const auto supplied = [&](Color Palette::* member) {
        return std::ranges::any_of(kRoles, [&](const Role& role) {
            return role.member == member && table->contains(role.name);
        });
    };
    for (const auto& [background, foreground] : pairs) {
        if (supplied(background) && !supplied(foreground))
            palette.*foreground = readable_foreground(palette.*foreground, palette.*background);
    }
    if (!supplied(&Palette::hover))
        palette.hover = palette.primary;
    if (!supplied(&Palette::on_hover))
        palette.on_hover = readable_foreground(palette.on_primary, palette.hover);
    return valid;
}

}  // namespace

std::filesystem::path default_colors_path() {
    const std::filesystem::path config = core::default_config_path();
    return config.empty() ? config : config.parent_path() / "colors.toml";
}

PaletteResult parse_palette(std::string_view text, std::string_view source) {
    PaletteResult result;
    Problems problems{source};
    try {
        const toml::table root = toml::parse(text, source);
        bool valid = true;
        bool dark = true;
        if (const toml::node* node = root.get("mode")) {
            const auto mode = node->value<std::string_view>();
            if (mode == "dark" || mode == "light") {
                dark = mode == "dark";
            } else {
                problems.report(node->source(),
                                R"('mode' must be "dark" or "light"; file ignored)");
                valid = false;
            }
        }
        std::optional<Color> accent;
        if (const auto primary = root["colors"]["primary"].value<std::string_view>()) {
            accent = parse_hex(*primary);
        }
        Palette palette = desktop_palette({.dark = dark, .accent = accent});
        if (const toml::node* colors = root.get("colors")) {
            valid = read_colors(*colors, problems, palette) && valid;
        } else {
            problems.report(root.source(), "no [colors] section; file ignored");
            valid = false;
        }
        for (const auto& [key, node] : root) {
            if (key.str() != "colors" && key.str() != "mode") {
                problems.report(key.source(), std::format("unknown key '{}'; ignored", key.str()));
            }
        }
        if (valid) {
            result.palette = palette;
            result.from_file = true;
        }
    } catch (const toml::parse_error& e) {
        result.from_file = false;
        problems.report(e.source(), std::format("{}; the whole file is ignored", e.description()));
    }
    result.problems = problems.take();
    return result;
}

PaletteResult load_palette(const std::filesystem::path& path) {
    const core::TextFile file = core::read_text_file(path);
    if (!file.exists) {
        return {};
    }
    if (!file.error.empty()) {
        PaletteResult result;
        result.problems.push_back(std::format("{}: {}", path.string(), file.error));
        return result;
    }
    return parse_palette(file.text, path.string());
}

std::span<const PaletteRole> palette_roles() { return kRoles; }

std::string color_hex(Color c) {
    const auto byte = [](float v) {
        return static_cast<unsigned>(std::clamp(v, 0.0F, 1.0F) * 255 + 0.5F);
    };
    if (c.a < 1)
        return std::format("#{:02X}{:02X}{:02X}{:02X}", byte(c.r), byte(c.g), byte(c.b), byte(c.a));
    return std::format("#{:02X}{:02X}{:02X}", byte(c.r), byte(c.g), byte(c.b));
}

Palette colour_set_palette(const core::Config::ColourSet& set) {
    std::string text = std::string{"mode = "} + (set.dark ? "'dark'" : "'light'") + "\n[colors]\n";
    for (const auto& [key, value] : set.colors)
        text += core::quote_config_string(key) + " = " + core::quote_config_string(value) + "\n";
    return parse_palette(text, "colour set").palette;
}

core::Config::ColourSet capture_colour_set(const Palette& palette, float opacity) {
    core::Config::ColourSet set{.dark = palette.dark, .opacity = opacity};
    for (const auto& role : kRoles)
        set.colors[role.name] = color_hex(palette.*role.member);
    return set;
}

std::optional<core::Config::ColourSet> selected_colour_set(
    const core::Config::Appearance& appearance) {
    if (appearance.colour_set == "Dark" || appearance.colour_set == "Light")
        return core::Config::ColourSet{.dark = appearance.colour_set == "Dark"};
    const auto found = appearance.colour_sets.find(appearance.colour_set);
    return found == appearance.colour_sets.end() ? std::nullopt : std::optional{found->second};
}

std::string serialize_colour_sets(const std::map<std::string, core::Config::ColourSet>& sets) {
    std::string out = "{";
    for (const auto& [name, set] : sets) {
        if (out.size() > 1)
            out += ", ";
        out += core::quote_config_string(name) + " = { dark = " + (set.dark ? "true" : "false") +
               std::format(", opacity = {:g}, colors = {{", set.opacity);
        bool first = true;
        for (const auto& [key, value] : set.colors) {
            if (!first)
                out += ", ";
            first = false;
            out += core::quote_config_string(key) + " = " + core::quote_config_string(value);
        }
        out += "} }";
    }
    return out + "}";
}

}  // namespace rummage::theme
