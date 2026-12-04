#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <variant>
#include <vector>

namespace rummage::core {

using CommandArgument = std::variant<std::string, std::int64_t, bool>;

// Configuration values remain independent of XKB and the UI. The command catalogue
// validates argument names and types before a compiled keymap can be published.
struct CommandInvocation {
    std::string command;
    std::map<std::string, CommandArgument> args;
    std::vector<CommandInvocation> steps{};  // Flat, bounded command chain.
    bool operator==(const CommandInvocation&) const = default;
};

struct BindingSpec {
    std::string id;
    std::string context{"files"};
    std::vector<std::string> keys;
    CommandInvocation invocation;
    std::string description;
    bool disabled{false};
    std::string source;
    bool operator==(const BindingSpec&) const = default;
};

inline constexpr std::size_t kMaximumBindings = 4096;
inline constexpr std::size_t kMaximumSequenceLength = 8;
inline constexpr std::size_t kMaximumCommandSteps = 16;

}  // namespace rummage::core
