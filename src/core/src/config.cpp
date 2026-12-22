#include "rummage/core/config.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <functional>
#include <initializer_list>
#include <string>
#include <toml++/toml.hpp>
#include <unordered_set>
#include <utility>
#include <vector>

#include "config_template.hpp"
#include "rummage/core/file.hpp"
#include "rummage/core/i18n.hpp"

namespace rummage::core {
namespace {

const char* type_name(const toml::node& node) {
    switch (node.type()) {
        case toml::node_type::string:
            return "a string";
        case toml::node_type::integer:
            return "an integer";
        case toml::node_type::floating_point:
            return "a number with decimals";
        case toml::node_type::boolean:
            return "a boolean";
        case toml::node_type::date:
            return "a date";
        case toml::node_type::time:
            return "a time";
        case toml::node_type::date_time:
            return "a date-time";
        case toml::node_type::array:
            return "an array";
        case toml::node_type::table:
            return "a table";
        case toml::node_type::none:
            break;
    }
    return "nothing";
}

// Walks the parsed document, filling the config and collecting problems.
class Reader {
public:
    // A key inside a section and how to read its value.
    struct Field {
        std::string_view name;
        std::function<void(const toml::node& node, const std::string& path)> read;
    };

    explicit Reader(std::string_view source) : source_{source} {}

    enum class Severity { ignored_unknown, validation_error };

    [[nodiscard]] std::string location(const toml::source_region& where) const {
        return std::format("{}:{}:{}", source_, where.begin.line, where.begin.column);
    }

    void report(const toml::source_region& where, std::string_view what,
                Severity severity = Severity::validation_error) {
        problems_.push_back(
            {where.begin,
             std::format("{}:{}:{}: {}", source_, where.begin.line, where.begin.column, what),
             severity});
    }

    // Both lists retain file order (toml++ tables iterate by key, not by position).
    void take_problems(ConfigResult& result) {
        std::ranges::stable_sort(problems_, [](const Problem& a, const Problem& b) {
            return std::pair{a.where.line, a.where.column} <
                   std::pair{b.where.line, b.where.column};
        });
        result.problems.reserve(problems_.size());
        for (Problem& problem : problems_) {
            if (problem.severity == Severity::validation_error)
                result.validation_errors.push_back(problem.text);
            result.problems.push_back(std::move(problem.text));
        }
        problems_.clear();
    }

    void read_section(const toml::node& node, std::string_view section,
                      std::initializer_list<Field> fields) {
        const toml::table* table = node.as_table();
        if (table == nullptr) {
            report(node.source(), std::format("'{}' must be a section ([{}]), got {}; ignored",
                                              section, section, type_name(node)));
            return;
        }
        for (const auto& [key, value] : *table) {
            const std::string path = std::format("{}.{}", section, key.str());
            bool known = false;
            for (const Field& field : fields) {
                if (key.str() == field.name) {
                    field.read(value, path);
                    known = true;
                    break;
                }
            }
            if (!known) {
                report(key.source(), std::format("unknown key '{}'; ignored", path),
                       Severity::ignored_unknown);
            }
        }
    }

    void read_string(const toml::node& node, const std::string& path, std::string& out) {
        const auto* value = node.as_string();
        if (value == nullptr) {
            report(node.source(), std::format("'{}' must be a string, got {}; using \"{}\"", path,
                                              type_name(node), out));
            return;
        }
        if (value->get().empty()) {
            report(node.source(), std::format("'{}' must not be empty; using \"{}\"", path, out));
            return;
        }
        out = value->get();
    }

    void read_float(const toml::node& node, const std::string& path, double minimum, double maximum,
                    float& out) {
        const auto number = node.value<double>();
        if (number && std::isfinite(*number) && *number >= minimum && *number <= maximum)
            out = static_cast<float>(*number);
        else
            report(node.source(),
                   std::format("{} must be a finite number from {} to {}", path, minimum, maximum));
    }

    // A list of strings; anything else keeps out.
    void read_strings(const toml::node& node, const std::string& path,
                      std::vector<std::string>& out) {
        const toml::array* array = node.as_array();
        if (array == nullptr) {
            report(node.source(), std::format("'{}' must be a list of strings, got {}; ignored",
                                              path, type_name(node)));
            return;
        }
        std::vector<std::string> strings;
        for (const toml::node& item : *array) {
            const auto* value = item.as_string();
            if (value == nullptr) {
                report(item.source(),
                       std::format("'{}' must be a list of strings, got {} in it; ignored", path,
                                   type_name(item)));
                return;
            }
            strings.push_back(value->get());
        }
        out = std::move(strings);
    }

    void read_bool(const toml::node& node, const std::string& path, bool& out) {
        const auto* value = node.as_boolean();
        if (value == nullptr) {
            report(node.source(), std::format("'{}' must be true or false, got {}; using {}", path,
                                              type_name(node), out));
            return;
        }
        out = value->get();
    }

    void read_opacity(const toml::node& node, const std::string& path, float& out) {
        const auto value = node.value<double>();
        if (!value || !std::isfinite(*value) || *value < 0.0 || *value > 1.0) {
            report(node.source(),
                   std::format("'{}' must be a number between 0 and 1; using {}", path, out));
            return;
        }
        out = static_cast<float>(*value);
    }

    // An integer or a decimal number between min and max.
    void read_number(const toml::node& node, const std::string& path, double min, double max,
                     float& out) {
        const auto value = node.value<double>();
        if (!value || !std::isfinite(*value)) {
            report(node.source(), std::format("'{}' must be a number, got {}; using {:g}", path,
                                              type_name(node), out));
            return;
        }
        if (*value < min || *value > max) {
            report(node.source(),
                   std::format("'{}' must be between {:g} and {:g}, got {:g}; using {:g}", path,
                               min, max, *value, out));
            return;
        }
        out = static_cast<float>(*value);
    }

    void read_int(const toml::node& node, const std::string& path, int min, int max, int& out) {
        const auto* value = node.as_integer();
        if (value == nullptr) {
            report(node.source(), std::format("'{}' must be an integer, got {}; using {}", path,
                                              type_name(node), out));
            return;
        }
        const std::int64_t number = value->get();
        if (number < min || number > max) {
            report(node.source(), std::format("'{}' must be between {} and {}, got {}; using {}",
                                              path, min, max, number, out));
            return;
        }
        out = static_cast<int>(number);
    }

    void read_text_size(const toml::node& node, const std::string& path, float& out) {
        const auto value = node.value<double>();
        if (!value || !std::isfinite(*value) || *value < 8.0 || *value > 32.0) {
            report(node.source(),
                   std::format("'{}' must be a number between 8 and 32; using {}", path, out));
            return;
        }
        out = static_cast<float>(*value);
    }

private:
    struct Problem {
        toml::source_position where;
        std::string text;
        Severity severity;
    };

    std::string_view source_;
    std::vector<Problem> problems_;
};

bool read_actions(const toml::node& node, Reader& reader, std::vector<Action>& actions) {
    const auto* array = node.as_array();
    if (array == nullptr) {
        reader.report(node.source(), "actions must be an array of tables ([[actions]])");
        return false;
    }
    bool valid = true;
    for (const auto& entry : *array) {
        const auto fail = [&](std::string_view message) {
            reader.report(entry.source(), std::format("actions: {}; action set ignored", message));
            valid = false;
        };
        const auto* table = entry.as_table();
        if (table == nullptr) {
            fail("each action must be a table");
            continue;
        }
        Action action;
        if (const auto id = (*table)["id"].value<std::string>()) {
            const auto defaults = action_registry();
            const auto preset = std::ranges::find(defaults, *id, &Action::id);
            if (preset != defaults.end() && preset->kind != Action::Kind::copy_location &&
                preset->kind != Action::Kind::copy_name) {
                action = *preset;
            }
        }
        for (const auto& [key, value] : *table) {
            const auto name = key.str();
            if (name == "id" || name == "label" || name == "selection" || name == "execution" ||
                name == "placement" || name == "destination" || name == "destination_name") {
                const auto text = value.value<std::string>();
                if (!text) {
                    fail(std::format("{} must be a string", name));
                } else if (name == "id") {
                    action.id = *text;
                } else if (name == "label") {
                    action.label = *text;
                    action.translate_label = false;
                } else if (name == "destination_name") {
                    action.destination_name = *text;
                } else if (name == "destination") {
                    if (*text == "none") {
                        action.destination = Action::Destination::none;
                    } else if (*text == "file") {
                        action.destination = Action::Destination::file;
                    } else if (*text == "directory") {
                        action.destination = Action::Destination::directory;
                    } else {
                        fail("destination must be none, file or directory");
                    }
                } else if (name == "placement") {
                    if (*text == "actions") {
                        action.placement = Action::Placement::actions;
                    } else if (*text == "menu") {
                        action.placement = Action::Placement::menu;
                    } else {
                        fail("placement must be actions or menu");
                    }
                } else if (name == "execution") {
                    if (*text != "handoff") {
                        fail("only execution = 'handoff' is currently supported");
                    }
                } else if (*text == "one") {
                    action.selection = Action::Selection::one;
                } else if (*text == "many") {
                    action.selection = Action::Selection::many;
                } else if (*text == "background") {
                    action.selection = Action::Selection::background;
                } else if (*text == "any") {
                    action.selection = Action::Selection::any;
                } else {
                    fail("selection must be one, many, background or any");
                }
            } else if (name == "argv" || name == "mime") {
                auto& output = name == "argv" ? action.argv : action.mime;
                output.clear();
                if (name == "argv") {
                    action.kind = Action::Kind::external;
                }
                if (const auto* values = value.as_array()) {
                    for (const auto& item : *values) {
                        if (const auto text = item.value<std::string>()) {
                            output.push_back(*text);
                        } else {
                            fail(std::format("{} must contain only strings", name));
                        }
                    }
                } else {
                    fail(std::format("{} must be an array", name));
                }
            } else if (name == "notify_on_completion") {
                if (const auto* enabled = value.as_boolean()) {
                    action.notify_on_completion = enabled->get();
                } else {
                    fail("notify_on_completion must be a boolean");
                }
            } else if (name == "enabled") {
                if (const auto enabled = value.value<bool>()) {
                    action.enabled = *enabled;
                } else {
                    fail("enabled must be a boolean");
                }
            } else {
                fail(std::format("unknown key '{}'", name));
            }
        }
        if (const auto problem = action_problem(action)) {
            fail(*problem);
        }
        if (std::ranges::find(actions, action.id, &Action::id) != actions.end()) {
            fail(std::format("duplicate id '{}'", action.id));
        }
        actions.push_back(std::move(action));
    }
    if (!valid) {
        actions.clear();
    }
    return valid;
}

bool read_bindings(const toml::node& node, Reader& reader, std::vector<BindingSpec>& bindings) {
    const auto* array = node.as_array();
    if (!array) {
        reader.report(node.source(), "bindings must be an array of [[bindings]] tables");
        return false;
    }
    if (array->size() > kMaximumBindings) {
        reader.report(node.source(), "bindings exceeds the limit of 4096 records");
        return false;
    }
    bool valid = true;
    std::unordered_set<std::string> ids;
    for (const auto& value : *array) {
        const auto fail = [&](const toml::node& at, std::string message) {
            valid = false;
            reader.report(at.source(), "bindings: " + message);
        };
        const auto* table = value.as_table();
        if (!table) {
            fail(value, "each record must be a table");
            continue;
        }
        BindingSpec binding;
        binding.source = reader.location(value.source());
        for (const auto& [key, field] : *table) {
            const auto name = key.str();
            if (name == "id" || name == "context" || name == "command" || name == "description") {
                const auto text = field.value<std::string>();
                if (!text || (text->empty() && name != "description") || text->size() > 4096) {
                    fail(field,
                         std::string{name} + " must be a nonempty string of at most 4096 bytes");
                    continue;
                }
                if (name == "id")
                    binding.id = *text;
                if (name == "context")
                    binding.context = *text;
                if (name == "command")
                    binding.invocation.command = *text;
                if (name == "description")
                    binding.description = *text;
            } else if (name == "commands") {
                const auto* steps = field.as_array();
                if (!steps || steps->empty() || steps->size() > kMaximumCommandSteps) {
                    fail(field, "commands must contain from 1 to 16 command tables");
                    continue;
                }
                if (table->contains("command") || table->contains("args"))
                    fail(field, "commands cannot be combined with command or args");
                binding.invocation.command = "chain";
                for (const auto& item : *steps) {
                    const auto* step = item.as_table();
                    if (!step) {
                        fail(item, "each command must be a table");
                        continue;
                    }
                    CommandInvocation invocation;
                    for (const auto& [step_key, step_value] : *step) {
                        if (step_key.str() == "command") {
                            const auto command = step_value.value<std::string>();
                            if (!command || command->empty() || command->size() > 4096)
                                fail(step_value,
                                     "command must be a nonempty string of at most 4096 bytes");
                            else
                                invocation.command = *command;
                        } else if (step_key.str() == "args") {
                            const auto* args = step_value.as_table();
                            if (!args || args->size() > 16) {
                                fail(step_value, "args must be a table with at most 16 arguments");
                                continue;
                            }
                            for (const auto& [arg, arg_value] : *args) {
                                if (const auto* text = arg_value.as_string();
                                    text && text->get().size() <= 4096)
                                    invocation.args.emplace(arg.str(), text->get());
                                else if (const auto* number = arg_value.as_integer())
                                    invocation.args.emplace(arg.str(), number->get());
                                else if (const auto* flag = arg_value.as_boolean())
                                    invocation.args.emplace(arg.str(), flag->get());
                                else
                                    fail(arg_value,
                                         "command arguments must be bounded strings, integers or "
                                         "booleans");
                            }
                        } else
                            fail(step_value,
                                 "unknown command field '" + std::string{step_key.str()} + "'");
                    }
                    if (invocation.command.empty() || invocation.command == "chain")
                        fail(item, "commands require a command name and cannot nest chains");
                    binding.invocation.steps.push_back(std::move(invocation));
                }
            } else if (name == "disabled") {
                if (const auto flag = field.value<bool>())
                    binding.disabled = *flag;
                else
                    fail(field, "disabled must be a boolean");
            } else if (name == "keys") {
                const auto* keys = field.as_array();
                if (!keys || keys->empty() || keys->size() > kMaximumSequenceLength) {
                    fail(field, "keys must contain from 1 to 8 chord strings (one sequence)");
                    continue;
                }
                for (const auto& key_value : *keys) {
                    const auto chord = key_value.value<std::string>();
                    if (!chord || chord->empty() || chord->size() > 128)
                        fail(key_value,
                             "each chord must be a nonempty string of at most 128 bytes");
                    else
                        binding.keys.push_back(*chord);
                }
            } else if (name == "args") {
                const auto* args = field.as_table();
                if (!args || args->size() > 16) {
                    fail(field, "args must be a table with at most 16 arguments");
                    continue;
                }
                for (const auto& [arg, item] : *args) {
                    if (const auto* text = item.as_string(); text && text->get().size() <= 4096)
                        binding.invocation.args.emplace(arg.str(), text->get());
                    else if (const auto* number = item.as_integer())
                        binding.invocation.args.emplace(arg.str(), number->get());
                    else if (const auto* flag = item.as_boolean())
                        binding.invocation.args.emplace(arg.str(), flag->get());
                    else
                        fail(item,
                             "argument values must be strings (at most 4096 bytes), integers or "
                             "booleans");
                }
            } else {
                fail(field, "unknown field '" + std::string{name} + "'");
            }
        }
        if (binding.id.empty())
            fail(value, "id is required");
        else if (!ids.insert(binding.id).second)
            fail(value, "duplicate id '" + binding.id + "'");
        if (!binding.disabled && (binding.keys.empty() || binding.invocation.command.empty()))
            fail(value, "enabled records require keys and command");
        bindings.push_back(std::move(binding));
    }
    return valid;
}

void read_document(const toml::table& root, Reader& reader, ConfigResult& result) {
    Config& config = result.config;
    for (const auto& [key, node] : root) {
        if (key.str() == "actions") {
            result.actions_valid = read_actions(node, reader, config.actions);
        } else if (key.str() == "animations") {
            auto& motion = config.animations;
            reader.read_section(
                node, "animations",
                {{"enabled",
                  [&](const toml::node& value, const std::string& path) {
                      reader.read_bool(value, path, motion.enabled);
                  }},
                 {"duration_scale",
                  [&](const toml::node& value, const std::string& path) {
                      const auto number = value.value<double>();
                      if (number && std::isfinite(*number) && *number >= 0 && *number <= 4)
                          motion.duration_scale = static_cast<float>(*number);
                      else
                          reader.report(value.source(),
                                        path + " must be a finite number from 0 to 4");
                  }},
                 {"reduce_motion",
                  [&](const toml::node& value, const std::string& path) {
                      const auto text = value.value<std::string_view>();
                      if (text == "system")
                          motion.reduce_motion = MotionConfig::Reduce::system;
                      else if (text == "always")
                          motion.reduce_motion = MotionConfig::Reduce::always;
                      else if (text == "never")
                          motion.reduce_motion = MotionConfig::Reduce::never;
                      else
                          reader.report(value.source(), path + " must be system, always or never");
                  }},
                 {"quality",
                  [&](const toml::node& value, const std::string& path) {
                      const auto text = value.value<std::string_view>();
                      if (text == "auto")
                          motion.quality = MotionConfig::Quality::automatic;
                      else if (text == "low")
                          motion.quality = MotionConfig::Quality::low;
                      else if (text == "high")
                          motion.quality = MotionConfig::Quality::high;
                      else
                          reader.report(value.source(), path + " must be auto, low or high");
                  }},
                 {"hologram_spread",
                  [&](const toml::node& value, const std::string& path) {
                      reader.read_float(value, path, 0, 12, motion.hologram_spread);
                  }},
                 {"portal_rotation",
                  [&](const toml::node& value, const std::string& path) {
                      reader.read_float(value, path, 0, 12, motion.portal_rotation);
                  }},
                 {"ambient",
                  [&](const toml::node& value, const std::string& path) {
                      auto& ambient = motion.ambient;
                      reader.read_section(
                          value, path,
                          {{"background",
                            [&](const toml::node& v, const std::string& p) {
                                reader.read_bool(v, p, ambient.background);
                            }},
                           {"selection_glow",
                            [&](const toml::node& v, const std::string& p) {
                                reader.read_bool(v, p, ambient.selection_glow);
                            }},
                           {"speed",
                            [&](const toml::node& v, const std::string& p) {
                                reader.read_float(v, p, 0, 4, ambient.speed);
                            }},
                           {"intensity",
                            [&](const toml::node& v, const std::string& p) {
                                reader.read_float(v, p, 0, 1, ambient.intensity);
                            }},
                           {"fps",
                            [&](const toml::node& v, const std::string& p) {
                                reader.read_int(v, p, 1, 60, ambient.fps);
                            }},
                           {"shader", [&](const toml::node& v, const std::string& p) {
                                const auto text = v.value<std::string>();
                                if (text &&
                                    (text->empty() || (std::filesystem::path{*text}.is_absolute() &&
                                                       text->find('\0') == std::string::npos)))
                                    ambient.shader = *text;
                                else
                                    reader.report(v.source(),
                                                  p + " must be empty or an absolute file path");
                            }}});
                  }},
                 {"events",
                  [&](const toml::node& value, const std::string& path) {
                      const auto* table = value.as_table();
                      if (!table) {
                          reader.report(value.source(), path + " must be a table");
                          return;
                      }
                      for (const auto& [name, entry] : *table) {
                          const auto event = motion_name<MotionEvent>(name.str(), kMotionEvents);
                          const auto text = entry.value<std::string_view>();
                          const auto effect = text
                                                  ? motion_name<MotionEffect>(*text, kMotionEffects)
                                                  : std::nullopt;
                          if (!event)
                              reader.report(name.source(), "unknown animation event '" +
                                                               std::string{name.str()} + "'");
                          else if (!effect)
                              reader.report(entry.source(),
                                            path + "." + std::string{name.str()} +
                                                " must name a built-in effect or none");
                          else
                              motion.events[static_cast<std::size_t>(*event)] = *effect;
                      }
                  }},
                 {"durations", [&](const toml::node& value, const std::string& path) {
                      const auto* table = value.as_table();
                      if (!table) {
                          reader.report(value.source(), path + " must be a table");
                          return;
                      }
                      for (const auto& [name, entry] : *table) {
                          const auto event = motion_name<MotionEvent>(name.str(), kMotionEvents);
                          if (!event)
                              reader.report(name.source(), "unknown animation event '" +
                                                               std::string{name.str()} + "'");
                          else
                              reader.read_int(
                                  entry, path + "." + std::string{name.str()}, 0, 2000,
                                  motion.durations_ms[static_cast<std::size_t>(*event)]);
                      }
                  }}});
        } else if (key.str() == "extensions") {
            reader.read_section(
                node, "extensions",
                {{"enabled",
                  [&](const toml::node& value, const std::string& path) {
                      reader.read_strings(value, path, config.extensions.enabled);
                  }},
                 {"git",
                  [&](const toml::node& value, const std::string& path) {
                      reader.read_bool(value, path, config.extensions.git);
                  }},
                 {"git_tool", [&](const toml::node& value, const std::string& path) {
                      reader.read_strings(value, path, config.extensions.git_tool);
                  }}});
        } else if (key.str() == "interface") {
            reader.read_section(
                node, "interface",
                {{"language", [&](const toml::node& value, const std::string& path) {
                      const auto code = value.value<std::string>();
                      const auto languages = i18n::languages();
                      if (code && (*code == "system" ||
                                   std::ranges::find(languages, *code) != languages.end()))
                          config.interface.language = *code;
                      else
                          reader.report(value.source(),
                                        path +
                                            " must be system or an available catalog code; "
                                            "using system");
                  }}});
        } else if (key.str() == "startup") {
            reader.read_section(
                node, "startup",
                {{"mode",
                  [&](const toml::node& value, const std::string& path) {
                      const auto mode = value.value<std::string_view>();
                      using Mode = Config::Startup::Mode;
                      if (mode == "home")
                          config.startup.mode = Mode::home;
                      else if (mode == "folder")
                          config.startup.mode = Mode::folder;
                      else if (mode == "last")
                          config.startup.mode = Mode::last;
                      else if (mode == "session")
                          config.startup.mode = Mode::session;
                      else
                          reader.report(
                              value.source(),
                              path + " must be home, folder, last or session; using session");
                  }},
                 {"folder", [&](const toml::node& value, const std::string& path) {
                      const auto folder = value.value<std::string_view>();
                      if (folder && !expand_folder_path(*folder).empty())
                          config.startup.folder = *folder;
                      else
                          reader.report(value.source(),
                                        path + " must be an absolute path or ~/ path; using Home");
                  }}});
        } else if (key.str() == "sidebar") {
            const auto read_list = [&](const toml::node& value, const std::string& path,
                                       std::optional<std::vector<std::string>>& out) {
                const auto* values = value.as_array();
                std::vector<std::string> parsed;
                if (!values || values->size() > 512) {
                    reader.report(value.source(), path + " must contain at most 512 strings");
                    return;
                }
                for (const auto& item : *values) {
                    const auto text = item.value<std::string>();
                    if (!text || text->empty() || text->size() > 4096 ||
                        text->find('\0') != std::string::npos) {
                        reader.report(item.source(), path + " must contain nonempty strings");
                        return;
                    }
                    if (std::ranges::find(parsed, *text) == parsed.end())
                        parsed.push_back(*text);
                }
                out = std::move(parsed);
            };
            reader.read_section(node, "sidebar",
                                {{"expand_folders",
                                  [&](const toml::node& value, const std::string& path) {
                                      reader.read_bool(value, path, config.sidebar.expand_folders);
                                  }},
                                 {"order",
                                  [&](const toml::node& value, const std::string& path) {
                                      read_list(value, path, config.sidebar.order);
                                  }},
                                 {"hidden", [&](const toml::node& value, const std::string& path) {
                                      read_list(value, path, config.sidebar.hidden);
                                  }}});
        } else if (key.str() == "appearance") {
            reader.read_section(
                node, "appearance",
                {{"colour_set",
                  [&](const toml::node& value, const std::string& path) {
                      if (const auto name = value.value<std::string>())
                          config.appearance.colour_set = *name;
                      else
                          reader.report(value.source(), path + " must be a string");
                  }},
                 {"colour_sets",
                  [&](const toml::node& value, const std::string& path) {
                      const auto* sets = value.as_table();
                      if (!sets) {
                          reader.report(value.source(), path + " must be a table");
                          return;
                      }
                      for (const auto& [name, data] : *sets) {
                          const std::string label{name.str()};
                          if (label.empty() || label.size() > 80 || label == "Dark" ||
                              label == "Light" || label.front() == ' ' || label.back() == ' ' ||
                              std::ranges::any_of(
                                  label, [](unsigned char c) { return c < 32 || c == 127; })) {
                              reader.report(data.source(), "Invalid or reserved colour set name");
                              continue;
                          }
                          Config::ColourSet set;
                          reader.read_section(
                              data, path + "." + label,
                              {{"dark",
                                [&](const toml::node& v, const std::string& p) {
                                    reader.read_bool(v, p, set.dark);
                                }},
                               {"opacity",
                                [&](const toml::node& v, const std::string& p) {
                                    reader.read_opacity(v, p, set.opacity);
                                }},
                               {"colors", [&](const toml::node& v, const std::string& p) {
                                    const auto* colors = v.as_table();
                                    if (!colors) {
                                        reader.report(v.source(), p + " must be a table");
                                        return;
                                    }
                                    for (const auto& [role, color] : *colors) {
                                        const auto hex = color.value<std::string>();
                                        if (!hex || (hex->size() != 7 && hex->size() != 9) ||
                                            hex->front() != '#' ||
                                            hex->find_first_not_of("0123456789abcdefABCDEF", 1) !=
                                                std::string::npos)
                                            reader.report(color.source(),
                                                          p + "." + std::string{role.str()} +
                                                              " must be #RRGGBB or #RRGGBBAA");
                                        else
                                            set.colors.emplace(role.str(), *hex);
                                    }
                                }}});
                          config.appearance.colour_sets.emplace(label, std::move(set));
                      }
                  }},
                 {"keep_parent_column",
                  [&](const toml::node& value, const std::string& path) {
                      reader.read_bool(value, path, config.appearance.keep_parent_column);
                  }},
                 {"transparent_settings",
                  [&](const toml::node& value, const std::string& path) {
                      reader.read_bool(value, path, config.appearance.transparent_settings);
                  }},
                 {"background_opacity",
                  [&](const toml::node& value, const std::string& path) {
                      reader.read_opacity(value, path, config.appearance.background_opacity);
                  }},
                 {"palette_source",
                  [&](const toml::node& value, const std::string& path) {
                      const auto selection = value.value<std::string>();
                      if (selection &&
                          (*selection == "auto" || *selection == "desktop" ||
                           *selection == "file" || *selection == "builtin" || *selection == "kde"))
                          config.appearance.palette_source = *selection;
                      else
                          reader.report(value.source(),
                                        path + " must be auto, desktop, file, builtin, or kde");
                  }},
                 {"color_scheme",
                  [&](const toml::node& value, const std::string& path) {
                      const auto scheme = value.value<std::string>();
                      if (scheme &&
                          (*scheme == "system" || *scheme == "light" || *scheme == "dark"))
                          config.appearance.color_scheme = *scheme;
                      else
                          reader.report(value.source(), path + " must be system, light, or dark");
                  }},
                 {"preview_position", [&](const toml::node& value, const std::string& path) {
                      const auto position = value.value<std::string>();
                      if (position && (*position == "right" || *position == "sidebar"))
                          config.appearance.preview_position = *position;
                      else
                          reader.report(value.source(), path + " must be right or sidebar");
                  }}});
        } else if (key.str() == "bindings") {
            result.bindings_valid = read_bindings(node, reader, config.bindings);
        } else if (key.str() == "keybindings") {
            if (const auto* table = node.as_table()) {
                for (const auto& [name, value] : *table) {
                    if (const auto* chord = value.as_string()) {
                        config.keybindings.emplace(name.str(), chord->get());
                    } else {
                        reader.report(
                            value.source(),
                            std::format("keybindings.{} must be a string; ignored", name.str()));
                    }
                }
            } else {
                reader.report(node.source(), "keybindings must be a section; ignored");
            }
        } else if (key.str() == "status_bar") {
            reader.read_section(
                node, "status_bar",
                {{"text_size", [&](const toml::node& value, const std::string& path) {
                      reader.read_text_size(value, path, config.status_bar.text_size);
                  }}});
        } else if (key.str() == "font") {
            reader.read_section(node, "font",
                                {{"family",
                                  [&](const toml::node& value, const std::string& path) {
                                      reader.read_string(value, path, config.font.family);
                                  }},
                                 {"monospace",
                                  [&](const toml::node& value, const std::string& path) {
                                      reader.read_string(value, path, config.font.monospace);
                                  }},
                                 {"size", [&](const toml::node& value, const std::string& path) {
                                      reader.read_number(value, path, 8.0, 32.0, config.font.size);
                                  }}});
        } else if (key.str() == "previews") {
            reader.read_section(node, "previews",
                                {{"media",
                                  [&](const toml::node& value, const std::string& path) {
                                      reader.read_bool(value, path, config.previews.media);
                                  }},
                                 {"pdf", [&](const toml::node& value, const std::string& path) {
                                      reader.read_bool(value, path, config.previews.pdf);
                                  }}});
        } else if (key.str() == "windows") {
            reader.read_section(
                node, "windows",
                {{"reuse",
                  [&](const toml::node& value, const std::string& path) {
                      reader.read_bool(value, path, config.windows.reuse);
                  }},
                 {"separate_settings", [&](const toml::node& value, const std::string& path) {
                      reader.read_bool(value, path, config.windows.separate_settings);
                  }}});
        } else if (key.str() == "keyboard") {
            reader.read_section(node, "keyboard",
                                {{"preset",
                                  [&](const toml::node& value, const std::string& path) {
                                      const auto preset = value.value<std::string>();
                                      if (preset && (*preset == "desktop" || *preset == "yazi"))
                                          config.keyboard.preset = *preset;
                                      else {
                                          result.bindings_valid = false;
                                          reader.report(value.source(),
                                                        path + " must be desktop or yazi");
                                      }
                                  }},
                                 {"type_to_jump",
                                  [&](const toml::node& value, const std::string& path) {
                                      reader.read_bool(value, path, config.keyboard.type_to_jump);
                                      config.keyboard.type_to_jump_explicit = value.is_boolean();
                                  }},
                                 {"vim",
                                  [&](const toml::node& value, const std::string& path) {
                                      reader.read_bool(value, path, config.keyboard.vim);
                                  }},
                                 {"wrap", [&](const toml::node& value, const std::string& path) {
                                      reader.read_bool(value, path, config.keyboard.wrap);
                                  }}});
        } else if (key.str() == "pointer") {
            reader.read_section(
                node, "pointer",
                {{"double_click_ms",
                  [&](const toml::node& value, const std::string& path) {
                      reader.read_int(value, path, 100, 2000, config.pointer.double_click_ms);
                  }},
                 {"double_click_distance", [&](const toml::node& value, const std::string& path) {
                      reader.read_int(value, path, 0, 50, config.pointer.double_click_distance);
                  }}});
        } else if (key.str() == "open") {
            reader.read_section(
                node, "open", {{"programs", [&](const toml::node& value, const std::string& path) {
                                    reader.read_bool(value, path, config.open.programs);
                                }}});
        } else if (key.str() == "terminal") {
            reader.read_section(node, "terminal",
                                {{"program",
                                  [&](const toml::node& value, const std::string& path) {
                                      if (const auto* text = value.as_string())
                                          config.terminal.program = text->get();
                                      else
                                          reader.read_string(value, path, config.terminal.program);
                                  }},
                                 {"args", [&](const toml::node& value, const std::string& path) {
                                      reader.read_strings(value, path, config.terminal.args);
                                  }}});
        } else if (key.str() == "icon") {
            reader.read_section(
                node, "icon",
                {{"theme",
                  [&](const toml::node& value, const std::string& path) {
                      reader.read_string(value, path, config.icon.theme);
                  }},
                 {"places",
                  [&](const toml::node& value, const std::string& path) {
                      const auto* table = value.as_table();
                      if (!table) {
                          reader.report(value.source(), path + " must be a section; ignored");
                          return;
                      }
                      for (const auto& [name, entry] : *table) {
                          static constexpr std::string_view keys[]{
                              "home",     "desktop", "documents",  "downloads", "music",
                              "pictures", "videos",  "filesystem", "trash",     "trash_full"};
                          const std::string entry_path = path + "." + std::string{name.str()};
                          if (std::ranges::find(keys, name.str()) == std::end(keys)) {
                              reader.report(name.source(),
                                            "unknown key '" + entry_path + "'; ignored",
                                            Reader::Severity::ignored_unknown);
                              continue;
                          }
                          std::string icon;
                          reader.read_string(entry, entry_path, icon);
                          if (!icon.empty()) {
                              config.icon.places.emplace(name.str(), std::move(icon));
                          }
                      }
                  }},
                 {"follow_accent", [&](const toml::node& value, const std::string& path) {
                      reader.read_bool(value, path, config.icon.follow_accent);
                  }}});
        } else if (key.str() == "context_menu") {
            // Read after actions so references are independent of TOML order.
        } else {
            reader.report(key.source(),
                          std::format("unknown section or key '{}'; ignored", key.str()),
                          Reader::Severity::ignored_unknown);
        }
    }
}

bool legacy_sidebar_menu(const std::vector<MenuNode>& nodes) {
    // Only migrate the two layouts shipped in older example configs. Explicitly
    // customised menus (including empty menus) must keep their filtering behavior.
    const auto matches = [&](std::initializer_list<std::pair<std::string_view, bool>> expected) {
        return nodes.size() == expected.size() &&
               std::equal(nodes.begin(), nodes.end(), expected.begin(),
                          [](const MenuNode& node, const auto& old) {
                              return node.id == old.first && node.separator == old.second &&
                                     node.label.empty() && node.items.empty() && !node.remaining;
                          });
    };
    return matches({{"mount", false},
                    {"unmount", false},
                    {"eject", true},
                    {"remove_bookmark", false},
                    {"empty_trash", false}}) ||
           matches({{"rename_bookmark", false},
                    {"choose_bookmark_folder", false},
                    {"move_bookmark_up", true},
                    {"move_bookmark_down", false},
                    {"mount", false},
                    {"unmount", false},
                    {"eject", true},
                    {"remove_bookmark", true},
                    {"empty_trash", false}});
}

bool read_menu_layout(const toml::node& source, Reader& reader, const std::vector<Action>& actions,
                      MenuLayout& layout) {
    bool valid = true;
    const auto fail = [&](const toml::node& node, std::string message) {
        reader.report(node.source(), "context_menu: " + message + "; layout ignored");
        valid = false;
    };
    const auto* table = source.as_table();
    if (!table) {
        fail(source, "must be a table");
        return false;
    }
    std::unordered_set<std::string> known{"open",
                                          "properties",
                                          "open_with",
                                          "open_tab",
                                          "open_window",
                                          "sidebar_move_up",
                                          "sidebar_move_down",
                                          "sidebar_separator",
                                          "sidebar_remove_separator",
                                          "sidebar_hide",
                                          "sidebar_options",
                                          "open_terminal",
                                          "running",
                                          "copy_path",
                                          "compress_zip",
                                          "compress_tar",
                                          "advanced_archive",
                                          "add_bookmark",
                                          "copy",
                                          "cut",
                                          "paste",
                                          "rename",
                                          "create_link",
                                          "create_relative_link",
                                          "create_hard_link",
                                          "paste_links",
                                          "paste_absolute_link",
                                          "paste_relative_link",
                                          "paste_hard_link",
                                          "reveal_link_target",
                                          "move_into_folder",
                                          "reset_folder_view",
                                          "trash",
                                          "erase",
                                          "restore",
                                          "empty_trash",
                                          "delete_old_trash",
                                          "new_folder",
                                          "new_file",
                                          "empty_file",
                                          "sort",
                                          "sort:name",
                                          "sort:size",
                                          "sort:modified",
                                          "sort:type",
                                          "sort:created",
                                          "sort:accessed",
                                          "sort:owner",
                                          "sort:group",
                                          "sort:permissions",
                                          "sort:location",
                                          "sort:link_target",
                                          "sort:dimensions",
                                          "sort:duration",
                                          "sort:bitrate",
                                          "sort:video_codec",
                                          "sort:audio_codec",
                                          "sort:rating",
                                          "sort:ascending",
                                          "sort:descending",
                                          "actions",
                                          "mount",
                                          "unmount",
                                          "eject",
                                          "remove_bookmark",
                                          "rename_bookmark",
                                          "choose_bookmark_folder",
                                          "move_bookmark_up",
                                          "move_bookmark_down",
                                          "panes",
                                          "toggle_split",
                                          "switch_pane",
                                          "swap_panes",
                                          "orient_panes",
                                          "open_other_pane",
                                          "same_other_pane",
                                          "copy_other_pane",
                                          "move_other_pane"};
    for (const auto& action : action_registry(actions)) {
        known.insert("action:" + action.id);
    }
    for (const auto& [key, value] : *table) {
        std::optional<std::vector<MenuNode>>* output = nullptr;
        if (key.str() == "items")
            output = &layout.items;
        else if (key.str() == "entry")
            output = &layout.entry;
        else if (key.str() == "background")
            output = &layout.background;
        else if (key.str() == "trash")
            output = &layout.trash;
        else if (key.str() == "sidebar")
            output = &layout.sidebar;
        else {
            fail(value, std::format("unknown layout '{}'", key.str()));
            continue;
        }
        std::unordered_set<std::string> used;
        bool remaining = false;
        const auto read = [&](const auto& self, const toml::node& node,
                              std::vector<MenuNode>& nodes) -> void {
            const auto* array = node.as_array();
            if (!array) {
                fail(node, "items must be an array of tables");
                return;
            }
            for (const auto& entry : *array) {
                const auto* fields = entry.as_table();
                if (!fields) {
                    fail(entry, "each item must be a table");
                    continue;
                }
                MenuNode item;
                bool has_items = false;
                for (const auto& [name, field] : *fields) {
                    if (name.str() == "id" || name.str() == "label") {
                        const auto text = field.value<std::string>();
                        if (!text || text->empty() || text->find('\0') != std::string::npos) {
                            fail(field, std::format("{} must be a nonempty string", name.str()));
                        } else if (name.str() == "id") {
                            item.id = *text;
                        } else {
                            item.label = *text;
                        }
                    } else if (name.str() == "items") {
                        has_items = true;
                        self(self, field, item.items);
                    } else if (name.str() == "separator" || name.str() == "remaining") {
                        if (const auto flag = field.value_exact<bool>()) {
                            (name.str() == "separator" ? item.separator : item.remaining) = *flag;
                        } else {
                            fail(field, std::format("{} must be a boolean", name.str()));
                        }
                    } else {
                        fail(field, std::format("unknown item key '{}'", name.str()));
                    }
                }
                if (!item.id.empty()) {
                    if (has_items || item.remaining) {
                        fail(entry, "id cannot be combined with items or remaining");
                    }
                    if (!known.contains(item.id)) {
                        fail(entry, "unknown item id '" + item.id + "'");
                    }
                    if (!used.insert(item.id).second) {
                        fail(entry, "duplicate item id '" + item.id + "'");
                    }
                } else if (item.remaining) {
                    if (has_items || !item.label.empty() || remaining) {
                        fail(entry, "remaining must stand alone and occur only once per layout");
                    }
                    remaining = true;
                } else if (has_items) {
                    if (item.label.empty())
                        fail(entry, "a group requires a label");
                } else if (!item.label.empty() || !item.separator) {
                    fail(entry, "expected an id, a labeled group with items, or a separator");
                }
                nodes.push_back(std::move(item));
            }
        };
        output->emplace();
        read(read, value, **output);
    }
    if (valid && layout.sidebar && legacy_sidebar_menu(*layout.sidebar)) {
        // Upgrade on load rather than rewriting personal or declaratively managed files.
        layout.sidebar->insert(layout.sidebar->begin(), MenuNode{.remaining = true});
    }
    if (!valid)
        layout = {};
    return valid;
}

}  // namespace

std::filesystem::path default_config_path() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");  // NOLINT(concurrency-mt-unsafe)
    // The XDG base directory spec ignores relative paths.
    if (xdg != nullptr && xdg[0] == '/') {
        return std::filesystem::path{xdg} / "rummage" / "config.toml";
    }
    const char* home = std::getenv("HOME");  // NOLINT(concurrency-mt-unsafe)
    if (home != nullptr && home[0] != '\0') {
        return std::filesystem::path{home} / ".config" / "rummage" / "config.toml";
    }
    return {};
}

std::error_code create_default_config(const std::filesystem::path& path) {
    if (path.empty()) {
        return {};
    }
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    if (status.type() != std::filesystem::file_type::not_found) {
        return error;
    }
    return write_file_atomically(path, kDefaultConfig, false);
}

std::filesystem::path expand_folder_path(std::string_view path) {
    if (path.empty() || path.find('\0') != std::string_view::npos)
        return {};
    std::filesystem::path folder;
    if (path.front() == '/') {
        folder = path;
    } else if (path == "~" || path.starts_with("~/")) {
        const char* home = std::getenv("HOME");  // NOLINT(concurrency-mt-unsafe)
        if (home && home[0] == '/') {
            folder = std::filesystem::path{home} / std::string{path.substr(path == "~" ? 1 : 2)};
        }
    }
    folder = folder.lexically_normal();
    // A trailing separator should not give Home (or any shortcut target) another settings key.
    return folder.has_relative_path() && folder.filename().empty() ? folder.parent_path() : folder;
}

ConfigResult parse_config(std::string_view text, std::string_view source) {
    ConfigResult result;
    Reader reader{source};
    toml::table root;
    try {
        root = toml::parse(text, source);
        result.from_file = true;
        read_document(root, reader, result);
        if (!result.config.keyboard.type_to_jump_explicit)
            result.config.keyboard.type_to_jump = result.config.keyboard.preset != "yazi";
        if (const auto* menu = root.get("context_menu")) {
            result.context_menu_valid =
                read_menu_layout(*menu, reader, result.config.actions, result.config.context_menu);
        }
    } catch (const toml::parse_error& e) {
        result.actions_valid = false;
        result.context_menu_valid = false;
        result.bindings_valid = false;
        reader.report(e.source(), std::format("{}; the whole file is ignored, using defaults",
                                              e.description()));
    }
    reader.take_problems(result);
    return result;
}

ConfigResult load_config(const std::filesystem::path& path) {
    const TextFile file = read_text_file(path);
    if (!file.exists) {
        return {};
    }
    if (!file.error.empty()) {
        ConfigResult result;
        result.problems.push_back(std::format("{}: {}; using defaults", path.string(), file.error));
        result.validation_errors = result.problems;
        return result;
    }
    return parse_config(file.text, path.string());
}

}  // namespace rummage::core
