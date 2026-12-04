#include "rummage/views/keymap.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <doctest/doctest.h>

#include "rummage/views/commands.hpp"

namespace {
using namespace rummage;
using namespace std::chrono_literals;

core::BindingSpec bind(std::string id, std::vector<std::string> keys, std::string command = "copy",
                       std::string context = "files") {
    return {.id = std::move(id),
            .context = std::move(context),
            .keys = std::move(keys),
            .invocation = {.command = std::move(command), .args = {}},
            .description = {},
            .disabled = false,
            .source = "test.toml:2:1"};
}

ui::KeyEvent key(xkb_keysym_t symbol, ui::Modifiers modifiers = {}, bool repeat = false) {
    return {
        .keysym = symbol, .text = {}, .modifiers = modifiers, .input_edit = {}, .repeat = repeat};
}

views::ResolveResult resolve(views::InputResolver& resolver,
                             const std::shared_ptr<const views::CompiledKeymap>& map,
                             xkb_keysym_t symbol, ui::Modifiers modifiers = {},
                             bool repeat = false) {
    return resolver.resolve(map, key(symbol, modifiers, repeat), {});
}

TEST_CASE("keymap: sequence resolves only explicit continuations and mismatch is consumed") {
    core::Config config;
    config.bindings = {bind("copy-sequence", {"g", "c"}),
                       bind("paste-sequence", {"g", "p"}, "paste")};
    const auto compiled = views::compile_keymap(config);
    REQUIRE(compiled.errors.empty());
    REQUIRE(compiled.keymap);
    views::InputResolver first;
    views::InputResolver second;
    CHECK(resolve(first, compiled.keymap, XKB_KEY_g).kind == views::ResolveKind::pending);
    CHECK(first.continuations().size() == 2);
    CHECK(resolve(second, compiled.keymap, XKB_KEY_c).kind == views::ResolveKind::unmatched);
    CHECK(resolve(first, compiled.keymap, XKB_KEY_g, {}, true).kind ==
          views::ResolveKind::consumed);
    CHECK(first.pending());
    const auto match = resolve(first, compiled.keymap, XKB_KEY_c);
    REQUIRE(match.invocation);
    CHECK(match.invocation->command == "copy");
    CHECK_FALSE(first.pending());
    CHECK(resolve(first, compiled.keymap, XKB_KEY_g).kind == views::ResolveKind::pending);
    CHECK(resolve(first, compiled.keymap, XKB_KEY_x).kind == views::ResolveKind::consumed);
    CHECK_FALSE(first.pending());
    CHECK(resolve(first, compiled.keymap, XKB_KEY_g).kind == views::ResolveKind::pending);
    CHECK(resolve(first, compiled.keymap, XKB_KEY_Escape).kind == views::ResolveKind::consumed);
    CHECK_FALSE(first.pending());
}

TEST_CASE("keymap: fake clock delays help without imposing a sequence timeout") {
    core::Config config;
    config.bindings = {bind("sequence", {"g", "c"})};
    const auto compiled = views::compile_keymap(config);
    REQUIRE(compiled.errors.empty());
    views::InputResolver resolver;
    const auto start = views::InputResolver::Clock::time_point{10s};
    CHECK(resolver.resolve(compiled.keymap, key(XKB_KEY_g), {}, start).kind ==
          views::ResolveKind::pending);
    CHECK_FALSE(resolver.help_visible(start + 349ms));
    CHECK(resolver.help_visible(start + 350ms));
    const auto match = resolver.resolve(compiled.keymap, key(XKB_KEY_c), {}, start + 48h);
    REQUIRE(match.invocation);
    CHECK(match.invocation->command == "copy");
    CHECK_FALSE(resolver.help_visible(start + 48h));
}

TEST_CASE("keymap: immutable snapshots reject collisions invalid arguments and duplicate ids") {
    core::Config config;
    config.bindings = {bind("sequence", {"g", "c"})};
    REQUIRE(views::configure_keymap(config).empty());
    const auto valid = views::active_keymap();
    SUBCASE("prefix") { config.bindings.push_back(bind("prefix", {"g"}, "paste")); }
    SUBCASE("exact") { config.bindings.push_back(bind("collision", {"g", "c"}, "paste")); }
    SUBCASE("duplicate id") { config.bindings.push_back(bind("sequence", {"z"}, "paste")); }
    SUBCASE("unknown command") { config.bindings.push_back(bind("bad", {"z"}, "not_a_command")); }
    SUBCASE("unknown context") { config.bindings.push_back(bind("bad", {"z"}, "copy", "unknown")); }
    SUBCASE("unknown argument") {
        config.bindings.front().invocation.args["path"] = std::string{"/tmp"};
    }
    SUBCASE("wrong argument type") {
        config.bindings.front().invocation = {.command = "select_tab",
                                              .args = {{"index", std::string{"2"}}}};
    }
    SUBCASE("unknown action") {
        config.bindings.front().invocation = {.command = "action",
                                              .args = {{"id", std::string{"missing"}}}};
    }
    REQUIRE_FALSE(views::configure_keymap(config).empty());
    CHECK(views::active_keymap() == valid);
    views::InputResolver resolver;
    CHECK(resolve(resolver, valid, XKB_KEY_g).kind == views::ResolveKind::pending);
    REQUIRE(resolve(resolver, valid, XKB_KEY_c).invocation);
    REQUIRE(views::configure_shortcuts({}).empty());
}

TEST_CASE("keymap: unrelated contexts reuse keys and specific context shadows file fallback") {
    core::Config config;
    config.bindings = {bind("files", {"g"}), bind("sidebar", {"g"}, "properties", "sidebar"),
                       bind("grid", {"g"}, "cut", "grid")};
    const auto compiled = views::compile_keymap(config);
    REQUIRE(compiled.errors.empty());
    views::InputResolver resolver;
    auto match = resolver.resolve(compiled.keymap, key(XKB_KEY_g), {});
    REQUIRE(match.invocation);
    CHECK(match.invocation->command == "copy");
    match = resolver.resolve(compiled.keymap, key(XKB_KEY_g),
                             {.component = views::InputComponent::sidebar});
    REQUIRE(match.invocation);
    CHECK(match.invocation->command == "properties");
    match = resolver.resolve(compiled.keymap, key(XKB_KEY_g), {.view = views::scope::kGrid});
    REQUIRE(match.invocation);
    CHECK(match.invocation->command == "cut");
    CHECK(resolver
              .resolve(compiled.keymap, key(XKB_KEY_g), {.component = views::InputComponent::input})
              .kind == views::ResolveKind::unmatched);
    config.bindings.back().keys = {"g", "g"};
    CHECK_FALSE(views::compile_keymap(config).errors.empty());
}

TEST_CASE("keymap: focus identity and generation changes cancel pending prefixes") {
    core::Config config;
    config.bindings = {bind("sequence", {"g", "c"})};
    const auto a = views::compile_keymap(config);
    const auto b = views::compile_keymap(config);
    REQUIRE(a.keymap);
    REQUIRE(b.keymap);
    views::InputResolver resolver;
    REQUIRE(resolve(resolver, a.keymap, XKB_KEY_g).kind == views::ResolveKind::pending);
    CHECK(resolver.resolve(a.keymap, key(XKB_KEY_c), {.identity = 1}).kind ==
          views::ResolveKind::unmatched);
    REQUIRE(resolve(resolver, a.keymap, XKB_KEY_g).kind == views::ResolveKind::pending);
    CHECK(resolve(resolver, b.keymap, XKB_KEY_c).kind == views::ResolveKind::unmatched);
    REQUIRE(resolve(resolver, a.keymap, XKB_KEY_g).kind == views::ResolveKind::pending);
    resolver.cancel();
    CHECK(resolve(resolver, a.keymap, XKB_KEY_c).kind == views::ResolveKind::unmatched);
}

TEST_CASE("keymap: held commands use catalogue repeat policy and never start prefixes") {
    core::Config config;
    config.bindings = {bind("sequence", {"g", "c"})};
    const auto compiled = views::compile_keymap(config);
    REQUIRE(compiled.keymap);
    views::InputResolver resolver;
    CHECK(resolve(resolver, compiled.keymap, XKB_KEY_g, {}, true).kind ==
          views::ResolveKind::consumed);
    CHECK_FALSE(resolver.pending());
    CHECK(resolve(resolver, compiled.keymap, XKB_KEY_c, {.ctrl = true}, true).kind ==
          views::ResolveKind::consumed);
    const auto movement = resolve(resolver, compiled.keymap, XKB_KEY_Down, {}, true);
    REQUIRE(movement.invocation);
    CHECK(movement.invocation->command == "move");
}

TEST_CASE(
    "keymap: desktop compatibility keeps selection variants explicit and legacy replacement") {
    core::Config config;
    config.keybindings = {{"move_down", "j"}, {"parent_folder", ""}};
    const auto compiled = views::compile_keymap(config);
    REQUIRE(compiled.errors.empty());
    views::InputResolver resolver;
    const auto selected = resolve(resolver, compiled.keymap, XKB_KEY_J, {.shift = true});
    REQUIRE(selected.invocation);
    CHECK(std::get<std::string>(selected.invocation->args.at("selection")) == "extend");
    const auto kept = resolve(resolver, compiled.keymap, XKB_KEY_j, {.ctrl = true});
    REQUIRE(kept.invocation);
    CHECK(std::get<std::string>(kept.invocation->args.at("selection")) == "keep");
    CHECK(resolve(resolver, compiled.keymap, XKB_KEY_Down).kind == views::ResolveKind::unmatched);
    CHECK(resolve(resolver, compiled.keymap, XKB_KEY_BackSpace).kind ==
          views::ResolveKind::unmatched);
    CHECK(resolve(resolver, compiled.keymap, XKB_KEY_Up, {.alt = true}).kind ==
          views::ResolveKind::unmatched);
    const auto tab = resolve(resolver, compiled.keymap, XKB_KEY_3, {.alt = true});
    REQUIRE(tab.invocation);
    CHECK(std::get<std::int64_t>(tab.invocation->args.at("index")) == 3);
}

TEST_CASE(
    "keymap: disabling a stable inherited id survives preset switches and reset restores it") {
    core::Config config;
    auto map = views::compile_keymap(config);
    REQUIRE(map.keymap);
    const auto binding = std::ranges::find_if(map.keymap->bindings, [](const auto& entry) {
        return entry.spec.context == "files" && entry.spec.invocation.command == "copy";
    });
    REQUIRE(binding != map.keymap->bindings.end());
    core::BindingSpec disabled;
    disabled.id = binding->spec.id;
    disabled.disabled = true;
    config.bindings = {disabled};
    for (const auto* preset : {"desktop", "yazi", "desktop"}) {
        config.keyboard.preset = preset;
        map = views::compile_keymap(config);
        REQUIRE(map.errors.empty());
        CHECK(std::ranges::none_of(
            map.keymap->bindings, [&](const auto& entry) { return entry.spec.id == disabled.id; }));
    }
    config.bindings.clear();
    map = views::compile_keymap(config);
    REQUIRE(map.keymap);
    CHECK(std::ranges::any_of(map.keymap->bindings,
                              [&](const auto& entry) { return entry.spec.id == disabled.id; }));
}

TEST_CASE("keymap: Space selects in Yazi file views and retains preview and input ownership") {
    for (const auto preset : {"desktop", "yazi"}) {
        core::Config config;
        config.keyboard.preset = preset;
        const auto compiled = views::compile_keymap(config);
        REQUIRE(compiled.errors.empty());
        for (const auto view :
             {views::scope::kColumns, views::scope::kGrid, views::scope::kDetails}) {
            views::InputResolver resolver;
            const auto match =
                resolver.resolve(compiled.keymap, key(XKB_KEY_space), {.view = view});
            REQUIRE(match.invocation);
            CHECK(match.invocation->command ==
                  (std::string_view{preset} == "yazi" ? "chain" : "quick_look"));
            CHECK(resolver.resolve(compiled.keymap, key(XKB_KEY_space, {}, true), {.view = view})
                      .kind == views::ResolveKind::consumed);
        }
        views::InputResolver resolver;
        const auto preview = resolver.resolve(compiled.keymap, key(XKB_KEY_space),
                                              {.component = views::InputComponent::preview});
        REQUIRE(preview.invocation);
        CHECK(preview.invocation->command != "toggle_selection_next");
        CHECK(resolver
                  .resolve(compiled.keymap, key(XKB_KEY_space),
                           {.component = views::InputComponent::input})
                  .kind == views::ResolveKind::unmatched);
    }
}

TEST_CASE("keymap: yazi preset has folder branches sorting and explicit directory navigation") {
    core::Config config;
    config.keyboard.preset = "yazi";
    const auto compiled = views::compile_keymap(config);
    for (const auto& error : compiled.errors)
        INFO(error);
    REQUIRE(compiled.errors.empty());
    views::InputResolver resolver;
    for (const auto& [symbol, path] : {std::pair{XKB_KEY_h, "~"}, {XKB_KEY_d, "~/Downloads"}}) {
        CHECK(resolve(resolver, compiled.keymap, XKB_KEY_g).kind == views::ResolveKind::pending);
        const auto match = resolve(resolver, compiled.keymap, static_cast<xkb_keysym_t>(symbol));
        REQUIRE(match.invocation);
        CHECK(std::get<std::string>(match.invocation->args.at("path")) == path);
    }
    CHECK(resolve(resolver, compiled.keymap, XKB_KEY_g).kind == views::ResolveKind::pending);
    const auto first = resolve(resolver, compiled.keymap, XKB_KEY_g);
    REQUIRE(first.invocation);
    CHECK(std::get<std::string>(first.invocation->args.at("target")) == "first");
    CHECK(resolve(resolver, compiled.keymap, XKB_KEY_comma).kind == views::ResolveKind::pending);
    const auto sort = resolve(resolver, compiled.keymap, XKB_KEY_m);
    REQUIRE(sort.invocation);
    CHECK(std::get<std::string>(sort.invocation->args.at("key")) == "modified");
    const auto enter = resolve(resolver, compiled.keymap, XKB_KEY_l);
    REQUIRE(enter.invocation);
    CHECK(enter.invocation->command == "enter_directory");
    CHECK(resolve(resolver, compiled.keymap, XKB_KEY_Right).invocation->command ==
          "enter_directory");
}

TEST_CASE(
    "keymap: structured chords require explicit Shift and do not reserve selection modifiers") {
    CHECK_FALSE(views::parse_key_stroke("G"));
    CHECK(views::parse_key_stroke("Shift+g"));
    CHECK_FALSE(views::parse_key_stroke("Ctrl+Ctrl+x"));
    CHECK(views::parse_key_stroke("+"));
    CHECK(views::parse_key_stroke("Shift+Tab"));
    core::Config config;
    config.bindings = {bind("down", {"j"}, "move")};
    const auto compiled = views::compile_keymap(config);
    REQUIRE(compiled.errors.empty());
    views::InputResolver resolver;
    CHECK(resolve(resolver, compiled.keymap, XKB_KEY_J).kind == views::ResolveKind::invocation);
    CHECK(resolve(resolver, compiled.keymap, XKB_KEY_J, {.shift = true}).kind ==
          views::ResolveKind::unmatched);
}

TEST_CASE("keymap: malformed programmatic bindings stay bounded") {
    core::Config config;
    auto binding = bind("bad", {"g"});
    SUBCASE("sequence length") { binding.keys.assign(9, "g"); }
    SUBCASE("chord length") { binding.keys = {std::string(129, 'g')}; }
    SUBCASE("empty id") { binding.id.clear(); }
    SUBCASE("empty sequence") { binding.keys.clear(); }
    SUBCASE("unreachable Escape continuation") { binding.keys = {"F12", "Escape"}; }
    SUBCASE("unreachable modified Escape continuation") { binding.keys = {"F12", "Ctrl+Escape"}; }
    config.bindings.push_back(binding);
    CHECK_FALSE(views::compile_keymap(config).errors.empty());
}

TEST_CASE("keymap: component commands cannot escape their focused input owner") {
    for (const auto& [context, command] : {std::pair{"input", "trash"},
                                           {"menu", "new_file"},
                                           {"terminal", "erase"},
                                           {"files", "input_delete_backward"},
                                           {"sidebar", "input_word_left"},
                                           {"grid", "preview_seek_forward"},
                                           {"files", "accept"},
                                           {"preview", "focus_next"},
                                           {"window", "trash"}}) {
        INFO(context, ": ", command);
        core::Config config;
        config.bindings = {bind("invalid-owner", {"F12"}, command, context)};
        const auto compiled = views::compile_keymap(config);
        REQUIRE_FALSE(compiled.errors.empty());
        CHECK(compiled.errors.front().find("unavailable in context") != std::string::npos);
        CHECK_FALSE(compiled.keymap);
    }
    for (const auto& [context, command] : {std::pair{"input", "input_word_left"},
                                           {"menu", "accept"},
                                           {"picker", "accept"},
                                           {"preview", "preview_seek_forward"},
                                           {"terminal", "focus_terminal"}}) {
        INFO(context, ": ", command);
        core::Config config;
        config.bindings = {bind("valid-owner", {"F12"}, command, context)};
        CHECK(views::compile_keymap(config).errors.empty());
    }
}

TEST_CASE("keymap: legacy and structured conflicts are diagnosed across view specificity") {
    core::Config config;
    config.keybindings = {{"copy", "F12"}};
    config.bindings = {bind("grid-custom", {"F12"}, "trash", "grid")};
    const auto compiled = views::compile_keymap(config);
    REQUIRE_FALSE(compiled.errors.empty());
    CHECK(compiled.errors.front().find("keybindings.copy") != std::string::npos);
    CHECK(compiled.errors.front().find("test.toml:2:1") != std::string::npos);
}

TEST_CASE("keymap: Unicode scalar notation and explicit Shift normalize consistently") {
    REQUIRE(views::parse_key_stroke("é"));
    CHECK(views::parse_key_stroke("é") == views::parse_key_stroke("eacute"));
    CHECK(views::parse_key_stroke("😀") == views::parse_key_stroke("U0001F600"));
    CHECK_FALSE(views::parse_key_stroke("ab"));
    CHECK_FALSE(views::parse_key_stroke(std::string{"\xc0\xaf", 2}));
    CHECK_FALSE(views::parse_key_stroke(std::string{"\xed\xa0\x80", 3}));
    CHECK_FALSE(views::parse_key_stroke(std::string{"a\0hidden", 8}));
    CHECK(views::parse_key_stroke("Ctrl+C") == views::parse_key_stroke("Ctrl+c"));
    CHECK(views::parse_key_stroke("Shift+G") == views::parse_key_stroke("Shift+g"));
}

TEST_CASE("keymap: picker controls isolate file actions and owner globals only dispatch quit") {
    const auto compiled = views::compile_keymap(core::Config{});
    REQUIRE(compiled.errors.empty());
    views::InputResolver resolver;
    const views::InputContext footer{
        .component = views::InputComponent::picker, .picker = true, .local_only = true};
    CHECK(resolver.resolve(compiled.keymap, key(XKB_KEY_c, {.ctrl = true}), footer).kind ==
          views::ResolveKind::unmatched);
    const auto accept =
        resolver.resolve(compiled.keymap, key(XKB_KEY_Return, {.ctrl = true}), footer);
    REQUIRE(accept.invocation);
    CHECK(accept.invocation->command == "accept");
    for (const auto component : {views::InputComponent::input, views::InputComponent::menu,
                                 views::InputComponent::terminal}) {
        const auto quit = resolver.resolve(compiled.keymap, key(XKB_KEY_q, {.ctrl = true}),
                                           {.component = component, .allow_global = true});
        REQUIRE(quit.invocation);
        CHECK(quit.invocation->command == "quit");
    }
}

TEST_CASE("keymap: terminal app controls preserve remapping without inheriting file commands") {
    core::Config config;
    config.keybindings = {{"focus_terminal", "Alt+F12"}, {"toggle_terminal", ""}};
    const auto compiled = views::compile_keymap(config);
    REQUIRE(compiled.errors.empty());
    views::InputResolver resolver;
    const views::InputContext context{.component = views::InputComponent::terminal};
    const auto focus = resolver.resolve(compiled.keymap, key(XKB_KEY_F12, {.alt = true}), context);
    REQUIRE(focus.invocation);
    CHECK(focus.invocation->command == "focus_terminal");
    CHECK(resolver.resolve(compiled.keymap, key(XKB_KEY_F4, {.shift = true}), context).kind ==
          views::ResolveKind::unmatched);
    CHECK(resolver.resolve(compiled.keymap, key(XKB_KEY_c, {.ctrl = true}), context).kind ==
          views::ResolveKind::unmatched);
}

TEST_CASE("keymap: file command hints do not advertise independent text editing controls") {
    core::Config config;
    config.keybindings = {{"copy", ""}};
    REQUIRE(views::configure_keymap(config).empty());
    CHECK(views::keys_for(views::Command::copy).empty());
    views::InputResolver resolver;
    const auto editing = resolver.resolve(views::active_keymap(), key(XKB_KEY_c, {.ctrl = true}),
                                          {.component = views::InputComponent::input});
    REQUIRE(editing.invocation);
    CHECK(editing.invocation->command == "copy");
    REQUIRE(views::configure_shortcuts({}).empty());
}

TEST_CASE("keymap: sidebar bookmark controls win inherited overlap and can be disabled") {
    core::Config config;
    auto compiled = views::compile_keymap(config);
    REQUIRE(compiled.errors.empty());
    views::InputResolver resolver;
    const views::InputContext context{.component = views::InputComponent::sidebar};
    const auto result =
        resolver.resolve(compiled.keymap, key(XKB_KEY_Down, {.alt = true}), context);
    REQUIRE(result.invocation);
    REQUIRE(result.binding);
    CHECK(result.invocation->command == "bookmark_down");
    core::BindingSpec disabled;
    disabled.id = result.binding->spec.id;
    disabled.disabled = true;
    config.bindings = {disabled};
    compiled = views::compile_keymap(config);
    REQUIRE(compiled.errors.empty());
    CHECK(resolver.resolve(compiled.keymap, key(XKB_KEY_Down, {.alt = true}), context).kind ==
          views::ResolveKind::unmatched);
    config.bindings = {bind("wrong-context", {"F12"}, "bookmark_up")};
    CHECK_FALSE(views::compile_keymap(config).errors.empty());
}

TEST_CASE("keymap: sidebar refuses operations targeting the hidden file-list selection") {
    for (const auto* command :
         {"trash", "erase", "rename", "cut", "copy", "paste", "new_file", "new_folder", "action"}) {
        INFO(command);
        core::Config config;
        auto binding = bind("sidebar-operation", {"F12"}, command, "sidebar");
        if (binding.invocation.command == "action")
            binding.invocation.args["id"] = std::string{"copy_name"};
        config.bindings = {binding};
        const auto compiled = views::compile_keymap(config);
        REQUIRE_FALSE(compiled.errors.empty());
        CHECK(compiled.errors.front().find("unavailable in context 'sidebar'") !=
              std::string::npos);
    }
    for (const auto* command :
         {"move_up", "open_selected", "open_selected_tab", "open_other_pane", "open_terminal",
          "copy_path", "properties", "new_tab", "back", "focus_files"}) {
        INFO(command);
        core::Config config;
        config.bindings = {bind("sidebar-safe", {"F12"}, command, "sidebar")};
        CHECK(views::compile_keymap(config).errors.empty());
    }
}

}  // namespace

TEST_CASE("keymap: every chain step is validated before publication") {
    core::Config config;
    config.bindings = {bind("chain", {"F12"}, "chain")};
    auto& command = config.bindings.front().invocation;
    command.steps = {
        {"toggle_selection", {{"persistent", true}}},
        {"move", {{"direction", std::string{"next"}}, {"selection", std::string{"keep"}}}}};
    REQUIRE(views::configure_keymap(config).empty());
    const auto good = views::active_keymap();
    SUBCASE("unknown second command") { command.steps[1].command = "nonexistent"; }
    SUBCASE("invalid later arguments") { command.steps[1].args["count"] = std::string{"bad"}; }
    SUBCASE("unknown later action") {
        command.steps[1] = {"action", {{"id", std::string{"missing"}}}};
    }
    SUBCASE("nested chain") { command.steps[1] = {"chain", {}, {{"copy", {}}}}; }
    SUBCASE("wrong owner") { config.bindings[0].context = "input"; }
    SUBCASE("empty chain") { command.steps.clear(); }
    SUBCASE("too many commands") { command.steps.resize(17, {"copy", {}}); }
    CHECK_FALSE(views::configure_keymap(config).empty());
    CHECK(views::active_keymap() == good);
    REQUIRE(views::configure_keymap({}).empty());
}

TEST_CASE("keymap: supported Yazi bindings resolve to the shared commands") {
    core::Config config;
    config.keyboard.preset = "yazi";
    const auto compiled = views::compile_keymap(config);
    REQUIRE(compiled.errors.empty());
    const std::vector<std::pair<std::vector<std::string>, std::string>> examples{
        {{"Shift+h"}, "back"},
        {{"Shift+l"}, "forward"},
        {{"Shift+j"}, "scroll_preview_down"},
        {{"Shift+k"}, "scroll_preview_up"},
        {{"period"}, "toggle_hidden"},
        {{"z"}, "fzf_navigate"},
        {{"Shift+z"}, "zoxide_jump"},
        {{"Ctrl+b"}, "move"},
        {{"Ctrl+f"}, "move"},
        {{"Ctrl+r"}, "invert_selection"},
        {{"Ctrl+c"}, "close_tab_or_quit"},
        {{"Shift+o"}, "open_with"},
        {{"minus"}, "paste_link"},
        {{"Shift+underscore"}, "paste_link"},
        {{"Ctrl+minus"}, "paste_link"},
        {{"Shift+y"}, "clear_yank"},
        {{"s"}, "find_files"},
        {{"Shift+question"}, "find_name"},
        {{"c", "c"}, "copy_value"},
        {{"c", "Shift+d"}, "copy_value"},
        {{"comma", "m"}, "sort"},
        {{"comma", "Shift+s"}, "sort"},
        {{"g", "c"}, "go_to"},
        {{"g", "Space"}, "go_to"},
        {{"g", "t"}, "open_trash"},
        {{"g", "f"}, "reveal_link_target"},
        {{"t", "t"}, "new_tab"},
        {{"9"}, "select_tab"}};
    for (const auto& [sequence, expected] : examples) {
        CAPTURE(sequence);
        for (const auto view :
             {views::scope::kColumns, views::scope::kGrid, views::scope::kDetails}) {
            views::InputResolver resolver;
            views::ResolveResult result;
            for (const auto& stroke : sequence) {
                const auto parsed = views::parse_key_stroke(stroke);
                REQUIRE(parsed);
                result = resolver.resolve(compiled.keymap, key(parsed->symbol, parsed->modifiers),
                                          {.view = view});
            }
            REQUIRE(result.invocation);
            CHECK(result.invocation->command == expected);
        }
    }
    for (const auto& binding : compiled.keymap->bindings)
        if (binding.spec.invocation.command != "_legacy") {
            CAPTURE(binding.spec.id);
            CHECK(views::validate_invocation(binding.spec.invocation).empty());
        }
}
