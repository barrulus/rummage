#include "rummage/views/settings_editors.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <doctest/doctest.h>

#include "rummage/core/config_edit.hpp"
#include "rummage/core/i18n.hpp"
#include "rummage/picture/png.hpp"
#include "rummage/theme/desktop.hpp"
#include "rummage/ui/offscreen.hpp"
#include "rummage/views/keymap.hpp"
#include "rummage/views/shortcuts.hpp"
#include "rummage/views/shortcuts_overlay.hpp"

using namespace rummage;

namespace {
struct EditorFixture {
    std::string text;
    int writes{0};
    views::SettingsEditors editor{
        [this](const std::vector<core::ConfigEdit>& edits, std::string_view append) {
            auto changed = core::edit_config_text(text, edits, append);
            if (!changed.error.empty())
                return changed.error;
            const auto result = core::parse_config(changed.text, "editor test");
            // Unknown keys deliberately survive the edit; the host chooses diagnostic policy.
            if (!result.actions_valid)
                return std::string{"invalid actions"};
            const auto problems = views::compile_keymap(result.config).errors;
            if (!problems.empty())
                return problems.front();
            text = std::move(changed.text);
            ++writes;
            return std::string{};
        },
        [] {}};

    explicit EditorFixture(std::string initial = {}) : text{std::move(initial)} {
        editor.reset(core::parse_config(text, "editor test").config, true);
    }
};
}  // namespace

TEST_CASE("settings editor records physical chords and rejects modifier-only events") {
    CHECK_FALSE(views::SettingsEditors::chord_for({.keysym = XKB_KEY_Control_L, .text = {}}));
    CHECK_FALSE(
        views::SettingsEditors::chord_for({.keysym = XKB_KEY_a, .text = {}, .repeat = true}));
    CHECK(views::SettingsEditors::chord_for(
              {.keysym = XKB_KEY_A, .text = {}, .modifiers = {.ctrl = true, .shift = true}}) ==
          "Ctrl+Shift+a");
    CHECK(views::SettingsEditors::chord_for({.keysym = XKB_KEY_ISO_Left_Tab,
                                             .text = {},
                                             .modifiers = {.ctrl = true, .shift = true}}) ==
          "Ctrl+Shift+Tab");
    EditorFixture fixture;
    fixture.editor.record_shortcut("copy");
    CHECK(fixture.editor.recording());
    CHECK(fixture.editor.key({.keysym = XKB_KEY_Escape, .text = {}}));
    CHECK_FALSE(fixture.editor.recording());
    CHECK(fixture.writes == 0);
}

TEST_CASE("settings editor searches commands and validates shortcut conflicts immediately") {
    EditorFixture fixture;
    const auto results = fixture.editor.commands("COPY_PATH");
    REQUIRE(results.size() == 1);
    CHECK(results.front().first == "copy_path");
    fixture.editor.record_shortcut("copy");
    fixture.editor.key({.keysym = XKB_KEY_v, .text = {}, .modifiers = {.ctrl = true}});
    CHECK_FALSE(fixture.editor.error().empty());
    CHECK(fixture.editor.has_drafts());
    CHECK(fixture.writes == 0);
    CHECK(fixture.editor.assign_shortcut("copy", "Super+F12"));
    CHECK_FALSE(fixture.editor.has_drafts());
    CHECK(fixture.writes == 1);
    CHECK(fixture.editor.assign_shortcut("copy", ""));
    CHECK(core::parse_config(fixture.text, "test").config.keybindings.at("copy").empty());
    CHECK(fixture.editor.assign_shortcut("copy", std::nullopt));
    CHECK_FALSE(core::parse_config(fixture.text, "test").config.keybindings.contains("copy"));
}

TEST_CASE("settings editor reports inherited shortcut problems without making a draft") {
    EditorFixture fixture{"[keybindings]\nnew_folder = 'Ctrl+n'\n"};
    REQUIRE(fixture.editor.shortcut_problems().size() == 1);
    CHECK(fixture.editor.shortcut_problems().front().find("New Window") != std::string::npos);
    CHECK(fixture.editor.error().empty());
    CHECK_FALSE(fixture.editor.has_drafts());
    CHECK(fixture.editor.commit());
    CHECK(fixture.writes == 0);
    auto accepted = core::parse_config(fixture.text, "test").config;
    accepted.appearance.background_opacity = 0.4F;
    fixture.editor.sync(accepted, true);
    CHECK(fixture.editor.shortcut_problems().size() == 1);
    CHECK(fixture.editor.error().empty());
    REQUIRE(fixture.editor.assign_shortcut("new_folder", "Ctrl+Alt+n"));
    CHECK(fixture.editor.shortcut_problems().empty());
    CHECK(fixture.editor.error().empty());
    CHECK_FALSE(fixture.editor.has_drafts());
    fixture.editor.sync(accepted, true);
    CHECK(fixture.editor.shortcut_problems().size() == 1);

    EditorFixture missing_action{"[keybindings]\n'action:hello' = 'Ctrl+Alt+h'\n"};
    REQUIRE(missing_action.editor.shortcut_problems().size() == 1);
    missing_action.editor.new_action();
    REQUIRE(missing_action.editor.update_action(
        {.id = "hello", .label = "Hello", .argv = {"echo", "hello"}, .mime = {}}));
    CHECK(missing_action.editor.shortcut_problems().empty());
}

TEST_CASE("settings editor translates built-in action shortcuts and searches Japanese labels") {
    struct RestoreLanguage {
        std::string previous{i18n::language()};

        ~RestoreLanguage() { i18n::set_language(previous); }
    } restore;

    i18n::set_language("ja");
    EditorFixture fixture;
    for (const auto& [id, label] : std::array{std::pair{"action:copy_location", "場所をコピー"},
                                              std::pair{"action:extract_here", "ここに展開"},
                                              std::pair{"action:extract_to", "展開先を選択…"}}) {
        const auto by_id = fixture.editor.commands(id);
        REQUIRE(by_id.size() == 1);
        CHECK(by_id.front().second == label);
        const auto by_label = fixture.editor.commands(label);
        REQUIRE(by_label.size() == 1);
        CHECK(by_label.front().first == id);
    }

    // A user's label stays literal even when it matches a bundled English message.
    EditorFixture custom{
        "[[actions]]\nid='extract_here'\nlabel='Extract Here'\nargv=['tool']\n"
        "[[actions]]\nid='extract_to'\nenabled=false\n"
        "[[actions]]\nid='custom'\nlabel='Copy Location'\nargv=['tool']\n"};
    const auto replaced = custom.editor.commands("action:extract_here");
    REQUIRE(replaced.size() == 1);
    CHECK(replaced.front().second == "Extract Here");
    const auto added = custom.editor.commands("action:custom");
    REQUIRE(added.size() == 1);
    CHECK(added.front().second == "Copy Location");
    const auto inherited = custom.editor.commands("action:extract_to");
    REQUIRE(inherited.size() == 1);
    CHECK(inherited.front().second == "展開先を選択…");

    for (const auto locale : {"de", "es", "fr", "ja", "pt_BR", "ru", "zh_CN"}) {
        CAPTURE(locale);
        i18n::set_language(locale);
        CHECK(i18n::tr("Remove") != "Remove");
        for (const auto& [id, english] :
             std::array{std::pair{"action:copy_location", "Copy Location"},
                        std::pair{"action:extract_here", "Extract Here"},
                        std::pair{"action:extract_to", "Extract To…"}}) {
            const auto commands = fixture.editor.commands(id);
            REQUIRE(commands.size() == 1);
            CHECK(commands.front().second != english);
            CHECK(commands.front().second == i18n::tr(english));
        }
    }
}

TEST_CASE("settings editor preserves action IDs metadata and literal argument values") {
    EditorFixture fixture{R"(
# keep this comment
[future]
value = "unknown"
[[actions]]
id = "inspect"
label = "Inspect"
argv = ["tool", "{file}"]
selection = "one"
mime = ["text/*"]
placement = "menu"
notify_on_completion = true
)"};
    REQUIRE(fixture.editor.select_action("inspect"));
    auto action = core::parse_config(fixture.text, "test").config.actions.front();
    action.label = "Inspect safely";
    action.argv = {"program with spaces", "$(touch /tmp/never-run)", "", "--file", "{file}"};
    REQUIRE(fixture.editor.update_action(action));
    const auto parsed = core::parse_config(fixture.text, "test");
    REQUIRE(parsed.actions_valid);
    CHECK(parsed.config.actions.front().argv == action.argv);
    CHECK(parsed.config.actions.front().mime == std::vector<std::string>{"text/*"});
    CHECK(parsed.config.actions.front().notify_on_completion);
    CHECK(parsed.config.actions.front().placement == core::Action::Placement::menu);
    CHECK(fixture.text.find("# keep this comment") != std::string::npos);
    CHECK(fixture.text.find("value = \"unknown\"") != std::string::npos);
    action.id = "changed";
    CHECK_FALSE(fixture.editor.update_action(action));
    CHECK(fixture.writes == 1);
}

TEST_CASE("settings editor keeps incomplete and duplicate actions as drafts") {
    EditorFixture fixture;
    fixture.editor.new_action();
    CHECK(fixture.editor.has_drafts());
    CHECK_FALSE(fixture.editor.commit());
    CHECK(fixture.writes == 0);
    core::Action action{.id = "open_custom",
                        .label = "Custom",
                        .argv = {"tool", "{files}"},
                        .mime = {},
                        .selection = core::Action::Selection::many};
    REQUIRE(fixture.editor.update_action(action));
    CHECK_FALSE(fixture.editor.has_drafts());
    CHECK(fixture.writes == 1);
    fixture.editor.new_action();
    CHECK_FALSE(fixture.editor.update_action(action));
    CHECK(fixture.writes == 1);
    fixture.editor.discard();
    CHECK_FALSE(fixture.editor.has_drafts());
    REQUIRE(fixture.editor.select_action("open_custom"));
    action.selection = core::Action::Selection::background;
    CHECK_FALSE(fixture.editor.update_action(action));
    CHECK(fixture.writes == 1);
}

TEST_CASE("settings editor disables mutation when configuration becomes read only") {
    EditorFixture fixture;
    fixture.editor.sync({}, false);
    fixture.editor.record_shortcut("copy");
    CHECK_FALSE(fixture.editor.recording());
    CHECK_FALSE(fixture.editor.assign_shortcut("copy", "Super+F12"));
    fixture.editor.new_action();
    CHECK_FALSE(fixture.editor.has_drafts());
    CHECK_FALSE(fixture.editor.update_action(
        {.id = "safe", .label = "Safe", .argv = {"tool"}, .mime = {}}));
    CHECK(fixture.writes == 0);
    CHECK_FALSE(fixture.editor.commands("copy").empty());
}

TEST_CASE(
    "settings editor retains drafts across redraw and makes narrow forms keyboard accessible") {
    ui::Offscreen surface{320, 260};
    ui::FontSystem fonts;
    ui::Renderer renderer{fonts};
    EditorFixture fixture{R"([[actions]]
id = "inspect"
label = "Inspect"
argv = ["tool", "{file}"]
)"};
    fixture.editor.set_page(views::SettingsEditors::Page::actions);
    REQUIRE(fixture.editor.select_action("inspect"));
    const auto draw = [&] {
        renderer.begin_frame(320, 260, 1, {});
        fixture.editor.draw(renderer, {0, 0, 320, 260}, {});
        renderer.end_frame();
    };
    const auto tab = [&](bool reverse = false) {
        const bool handled = fixture.editor.key(
            {.keysym = XKB_KEY_Tab, .text = {}, .modifiers = {.shift = reverse}});
        draw();
        return handled;
    };
    const auto all = [&] {
        fixture.editor.key({.keysym = XKB_KEY_a, .text = {}, .modifiers = {.ctrl = true}});
    };
    draw();
    fixture.editor.enter_focus();
    REQUIRE(tab());  // label
    all();
    CHECK(fixture.editor.copy_selection(true) == "Inspect");
    draw();
    CHECK(fixture.editor.has_drafts());
    REQUIRE(tab());  // program group, even though a new diagnostic/discard row appeared
    REQUIRE(tab());  // program
    all();
    CHECK(fixture.editor.copy_selection() == "tool");
    CHECK(fixture.writes == 0);
    REQUIRE(tab(true));  // program group
    REQUIRE(tab(true));  // label
    all();
    fixture.editor.paste("New label");
    draw();
    REQUIRE(tab());  // commit complete edit; retain focus when draft row disappears
    REQUIRE(tab());  // program
    all();
    CHECK(fixture.editor.copy_selection() == "tool");
    CHECK(fixture.writes == 1);
    CHECK_FALSE(fixture.editor.has_drafts());
    CHECK(core::parse_config(fixture.text, "test").config.actions.front().label == "New label");
    bool left = false;
    for (int i = 0; i < 30 && !left; ++i)
        left = !tab();
    CHECK(left);
    fixture.editor.sync(core::parse_config(fixture.text, "test").config, false);
    draw();
    fixture.editor.enter_focus();
    REQUIRE(tab());  // readonly label still selectable
    all();
    CHECK(fixture.editor.copy_selection(true) == "New label");
    fixture.editor.paste("No change");
    CHECK(fixture.editor.copy_selection() == "New label");
    CHECK_FALSE(fixture.editor.has_drafts());
    CHECK(fixture.writes == 1);
}

TEST_CASE("settings editor saves a new action only after its required fields are complete") {
    ui::Offscreen surface{320, 260};
    ui::FontSystem fonts;
    ui::Renderer renderer{fonts};
    EditorFixture fixture;
    fixture.editor.set_page(views::SettingsEditors::Page::actions);
    fixture.editor.new_action();
    const auto draw = [&] {
        renderer.begin_frame(320, 260, 1, {});
        fixture.editor.draw(renderer, {0, 0, 320, 260}, {});
        renderer.end_frame();
    };
    const auto tab = [&] {
        REQUIRE(fixture.editor.key({.keysym = XKB_KEY_Tab, .text = {}}));
        draw();
    };
    draw();
    fixture.editor.enter_focus();  // discard
    tab();                         // back
    tab();                         // ID
    fixture.editor.paste("new_action");
    draw();
    tab();  // label
    CHECK(fixture.writes == 0);
    fixture.editor.paste("New action");
    draw();
    tab();  // program group
    tab();  // program
    CHECK(fixture.writes == 0);
    fixture.editor.paste("literal-program");
    draw();
    tab();  // the completed action is now accepted by the host
    REQUIRE(fixture.writes == 1);
    const auto parsed = core::parse_config(fixture.text, "test");
    REQUIRE(parsed.config.actions.size() == 1);
    CHECK(parsed.config.actions.front().id == "new_action");
    CHECK(parsed.config.actions.front().label == "New action");
    CHECK(parsed.config.actions.front().argv == std::vector<std::string>{"literal-program"});
    CHECK_FALSE(fixture.editor.has_drafts());
}

TEST_CASE("settings editor back navigation cancels recording before command search") {
    ui::Offscreen surface{400, 500};
    ui::FontSystem fonts;
    ui::Renderer renderer{fonts};
    EditorFixture fixture;
    fixture.editor.focus_shortcut("copy");
    fixture.editor.record_shortcut("copy");
    ui::AccessibleFrame frame;
    renderer.begin_frame(400, 500, 1, {});
    fixture.editor.draw(renderer, {0, 0, 400, 500}, {});
    renderer.end_frame();
    const auto back =
        std::ranges::find(frame.nodes, "Back to commands", &core::AccessibleNode::name);
    REQUIRE(back != frame.nodes.end());
    fixture.editor.pointer({.kind = ui::PointerEvent::Kind::press,
                            .x = static_cast<float>(back->bounds.x + back->bounds.width / 2),
                            .y = static_cast<float>(back->bounds.y + back->bounds.height / 2),
                            .button = ui::PointerButton::left});
    CHECK_FALSE(fixture.editor.recording());
    CHECK(fixture.writes == 0);
    renderer.begin_frame(400, 500, 1, {});
    fixture.editor.draw(renderer, {0, 0, 400, 500}, {});
    renderer.end_frame();
    fixture.editor.enter_focus();
    fixture.editor.key({.keysym = XKB_KEY_a, .text = "a"});
    CHECK(fixture.writes == 0);
}

TEST_CASE("settings editor selected text retains contrast with explicit light accent roles") {
    ui::Offscreen surface{400, 500};
    ui::FontSystem fonts;
    ui::Renderer renderer{fonts};
    EditorFixture fixture;
    theme::Palette palette;
    palette.on_surface = palette.primary = palette.secondary_container = ui::Color::rgb(0xffffff);
    const auto draw = [&] {
        renderer.begin_frame(400, 500, 1, {});
        fixture.editor.draw(renderer, {0, 0, 400, 500}, palette);
        renderer.end_frame();
    };
    draw();
    fixture.editor.enter_focus();
    fixture.editor.paste("       ");  // No glyphs cover the selected background sample.
    fixture.editor.key({.keysym = XKB_KEY_a, .text = {}, .modifiers = {.ctrl = true}});
    draw();
    std::array<unsigned char, 4> pixel{};
    REQUIRE(fixture.editor.input_field() != nullptr);
    const auto bounds = fixture.editor.input_field()->bounds();
    glReadPixels(static_cast<int>(bounds.x + 7), 500 - static_cast<int>(bounds.y + 16), 1, 1,
                 GL_RGBA, GL_UNSIGNED_BYTE, pixel.data());
    const ui::Color selected{static_cast<float>(pixel[0]) / 255, static_cast<float>(pixel[1]) / 255,
                             static_cast<float>(pixel[2]) / 255, 1};
    CHECK(theme::contrast(selected, palette.on_surface) >= 4.45F);  // 8-bit rounding tolerance.
}

TEST_CASE("settings editor groups shortcuts without changing active bindings") {
    ui::Offscreen surface{900, 750};
    ui::FontSystem fonts;
    ui::Renderer renderer{fonts};
    REQUIRE(views::configure_shortcuts({}).empty());
    const auto original = views::keys_for(views::Command::copy);
    EditorFixture fixture{"[keybindings]\ncopy = \"Super+F12\"\n"};
    std::vector<core::AccessibleNode> nodes;
    const auto draw = [&] {
        ui::AccessibleFrame frame;
        renderer.begin_frame(900, 750, 1, {});
        fixture.editor.draw(renderer, {0, 0, 900, 750}, {});
        renderer.end_frame();
        nodes = frame.nodes;
    };
    const auto find = [&](std::string_view id) {
        return std::ranges::find(nodes, id, &core::AccessibleNode::id);
    };
    draw();
    CHECK(find("settings-row:copy") == nodes.end());
    auto files = find("settings-group:shortcuts:Files");
    REQUIRE(files != nodes.end());
    CHECK_FALSE(files->checked);
    fixture.editor.pointer({.kind = ui::PointerEvent::Kind::press,
                            .x = static_cast<float>(files->bounds.x + 40),
                            .y = static_cast<float>(files->bounds.y + 15),
                            .button = ui::PointerButton::left});
    draw();
    auto copy = find("settings-row:copy");
    REQUIRE(copy != nodes.end());
    CHECK(copy->description == "Super+F12");
    CHECK(views::keys_for(views::Command::copy) == original);
    CHECK(fixture.writes == 0);
    REQUIRE(fixture.editor.key({.keysym = XKB_KEY_Left, .text = {}}));
    draw();
    CHECK(find("settings-row:copy") == nodes.end());

    // Search temporarily opens matching groups, without replacing the saved expansion state.
    fixture.editor.enter_focus();
    fixture.editor.paste("copy");
    draw();
    REQUIRE(find("settings-row:copy") != nodes.end());
    fixture.editor.key({.keysym = XKB_KEY_a, .text = {}, .modifiers = {.ctrl = true}});
    CHECK(fixture.editor.copy_selection(true) == "copy");
    draw();
    CHECK(find("settings-row:copy") == nodes.end());
    CHECK(fixture.writes == 0);

    const auto general = find("settings-group:shortcuts:General");
    REQUIRE(general != nodes.end());
    fixture.editor.pointer({.kind = ui::PointerEvent::Kind::press,
                            .x = static_cast<float>(general->bounds.x + 40),
                            .y = static_cast<float>(general->bounds.y + 15),
                            .button = ui::PointerButton::left});
    draw();
    fixture.editor.pointer(
        {.kind = ui::PointerEvent::Kind::scroll, .x = 300, .y = 400, .wheel_y = 20});
    draw();
    CHECK(find("settings-group:shortcuts:General") == nodes.end());
    // Wheel scrolling must not jump back to the still-focused group header.
    draw();
    CHECK(find("settings-group:shortcuts:General") == nodes.end());
}

TEST_CASE("settings editor aligns action arguments and removes only the chosen argument") {
    ui::Offscreen surface{900, 750};
    ui::FontSystem fonts;
    ui::Renderer renderer{fonts};
    EditorFixture fixture{R"([[actions]]
id = "inspect"
label = "Inspect"
argv = ["tool", "{file}", "literal argument"]
)"};
    fixture.editor.set_page(views::SettingsEditors::Page::actions);
    std::vector<core::AccessibleNode> nodes;
    const auto draw = [&] {
        ui::AccessibleFrame frame;
        renderer.begin_frame(900, 750, 1, {});
        fixture.editor.draw(renderer, {0, 0, 900, 750}, {});
        renderer.end_frame();
        nodes = frame.nodes;
    };
    const auto find = [&](std::string_view id) {
        return std::ranges::find(nodes, id, &core::AccessibleNode::id);
    };
    draw();
    REQUIRE(find("settings-row:inspect") != nodes.end());
    CHECK(find("settings-row:inspect")->description == "Enabled · inspect");
    REQUIRE(fixture.editor.select_action("inspect"));
    draw();
    const auto argument = std::ranges::find_if(nodes, [](const auto& node) {
        return node.name == "Argument 1" && node.role == core::AccessibleRole::entry;
    });
    REQUIRE(argument != nodes.end());
    const auto remove = find("remove-argument:0");
    REQUIRE(remove != nodes.end());
    CHECK(argument->bounds.y == remove->bounds.y);
    CHECK(argument->bounds.x + argument->bounds.width < remove->bounds.x);
    CHECK(remove->bounds.x + remove->bounds.width <= 900);
    fixture.editor.pointer({.kind = ui::PointerEvent::Kind::press,
                            .x = static_cast<float>(remove->bounds.x + 15),
                            .y = static_cast<float>(remove->bounds.y + 15),
                            .button = ui::PointerButton::left});
    const auto saved = core::parse_config(fixture.text, "test");
    REQUIRE(saved.config.actions.size() == 1);
    CHECK(saved.config.actions.front().argv ==
          std::vector<std::string>{"tool", "literal argument"});
    CHECK(fixture.writes == 1);
}

TEST_CASE("settings editor narrow action form reveals complete shortcut buttons by keyboard") {
    ui::Offscreen surface{320, 260};
    ui::FontSystem fonts;
    ui::Renderer renderer{fonts};
    EditorFixture fixture{R"([[actions]]
id = "inspect"
label = "Inspect"
argv = ["tool", "{file}"]
)"};
    fixture.editor.set_page(views::SettingsEditors::Page::actions);
    REQUIRE(fixture.editor.select_action("inspect"));
    std::vector<core::AccessibleNode> nodes;
    const auto draw = [&] {
        ui::AccessibleFrame frame;
        renderer.begin_frame(320, 260, 1, {});
        fixture.editor.draw(renderer, {0, 0, 320, 260}, {});
        renderer.end_frame();
        nodes = frame.nodes;
    };
    draw();
    fixture.editor.enter_focus();
    bool reached = false;
    for (int step = 0; step < 30; ++step) {
        draw();
        draw();  // layout changes can request a second frame after adjusting the scroll extent
        const auto disable = std::ranges::find_if(nodes, [](const auto& node) {
            return node.name == "Disable shortcut" && node.focused;
        });
        if (disable != nodes.end()) {
            CHECK(disable->bounds.height == 32);
            CHECK(disable->bounds.y >= 0);
            CHECK(disable->bounds.y + disable->bounds.height <= 260);
            REQUIRE(fixture.editor.key({.keysym = XKB_KEY_Return, .text = {}}));
            reached = true;
            break;
        }
        REQUIRE(fixture.editor.key({.keysym = XKB_KEY_Tab, .text = {}}));
    }
    REQUIRE(reached);
    CHECK(fixture.writes == 1);
    CHECK(core::parse_config(fixture.text, "test").config.keybindings.at("action:inspect").empty());
}

TEST_CASE("settings sequence recording remains a draft until explicitly finished") {
    EditorFixture fixture;
    core::BindingSpec binding;
    binding.id = "copy-alternative";
    binding.invocation.command = "copy";
    fixture.editor.record_sequence(binding);
    fixture.editor.key({.keysym = XKB_KEY_F12, .text = {}, .modifiers = {.super = true}});
    fixture.editor.key({.keysym = XKB_KEY_c, .text = "c", .repeat = true});
    fixture.editor.key({.keysym = XKB_KEY_c, .text = "c"});
    CHECK(fixture.writes == 0);
    CHECK(fixture.editor.has_drafts());
    CHECK_FALSE(fixture.editor.commit());
    REQUIRE(fixture.editor.recorded_keys().size() == 2);
    REQUIRE(fixture.editor.finish_sequence());
    CHECK(fixture.writes == 1);
    CHECK_FALSE(fixture.editor.has_drafts());
    const auto parsed = core::parse_config(fixture.text, "test");
    REQUIRE(parsed.config.bindings.size() == 1);
    CHECK(parsed.config.bindings.front().keys == std::vector<std::string>{"Super+F12", "c"});
    CHECK(parsed.config.keybindings.empty());
    CHECK(views::compile_keymap(parsed.config).errors.empty());
}

TEST_CASE("settings invalid sequences never persist and can be cancelled") {
    EditorFixture fixture;
    core::BindingSpec binding;
    binding.id = "bad-copy";
    binding.invocation.command = "copy";
    fixture.editor.record_sequence(binding);
    fixture.editor.key({.keysym = XKB_KEY_v, .text = {}, .modifiers = {.ctrl = true}});
    CHECK_FALSE(fixture.editor.finish_sequence());
    CHECK_FALSE(fixture.editor.error().empty());
    CHECK(fixture.editor.recording());
    CHECK(fixture.writes == 0);
    fixture.editor.key({.keysym = XKB_KEY_Escape, .text = {}});
    CHECK_FALSE(fixture.editor.has_drafts());
    CHECK_FALSE(fixture.editor.recording());
    CHECK(fixture.text.empty());
}

TEST_CASE("settings can record Escape without cancelling the recording") {
    EditorFixture fixture;
    core::BindingSpec binding;
    binding.id = "escape-test";
    binding.invocation.command = "copy";
    fixture.editor.record_sequence(binding);
    fixture.editor.record_escape();
    CHECK(fixture.editor.recording());
    CHECK(fixture.editor.recorded_keys() == std::vector<std::string>{"Escape"});
    fixture.editor.key({.keysym = XKB_KEY_Escape, .text = {}, .modifiers = {.alt = true}});
    CHECK(fixture.editor.recorded_keys().size() == 2);
    CHECK(fixture.writes == 0);
    fixture.editor.cancel_sequence();
    CHECK_FALSE(fixture.editor.has_drafts());
}

TEST_CASE("settings alternatives can be removed independently and inherited bindings disabled") {
    EditorFixture fixture;
    core::BindingSpec first;
    first.id = "copy-one";
    first.keys = {"Super+F11"};
    first.invocation.command = "copy";
    auto second = first;
    second.id = "copy-two";
    second.keys = {"Super+F12"};
    REQUIRE(fixture.editor.assign_binding(first));
    REQUIRE(fixture.editor.assign_binding(second));
    REQUIRE(fixture.editor.reset_binding("copy-one"));
    auto parsed = core::parse_config(fixture.text, "test");
    REQUIRE(parsed.config.bindings.size() == 1);
    CHECK(parsed.config.bindings.front().id == "copy-two");
    const auto compiled = views::compile_keymap(parsed.config);
    REQUIRE(compiled.keymap);
    const auto inherited = std::ranges::find_if(compiled.keymap->bindings, [](const auto& binding) {
        return binding.source == views::BindingSource::preset &&
               binding.spec.invocation.command == "copy";
    });
    REQUIRE(inherited != compiled.keymap->bindings.end());
    const auto id = inherited->spec.id;
    REQUIRE(fixture.editor.disable_binding(id));
    parsed = core::parse_config(fixture.text, "test");
    CHECK(std::ranges::any_of(parsed.config.bindings, [&](const auto& binding) {
        return binding.id == id && binding.disabled;
    }));
    REQUIRE_MESSAGE(fixture.editor.reset_binding(id), fixture.editor.error());
    parsed = core::parse_config(fixture.text, "test");
    CHECK(parsed.config.bindings.size() == 1);
    CHECK(views::compile_keymap(parsed.config).errors.empty());
}

TEST_CASE("removing a structured binding retains adjacent tables and comments") {
    const std::string original = R"toml(# header
[keyboard]
preset = "desktop"
[[bindings]]
id = "one"
keys = ["Super+F11"]
command = "copy"
args = {}
# keep this comment
[[bindings]]
id = "two"
keys = ["Super+F12"]
command = "paste"
[font]
size = 15
)toml";
    const auto removed = core::edit_config_text(original, {{"bindings[0]", "", "", true}});
    REQUIRE(removed.error.empty());
    CHECK(removed.text.find("# header") != std::string::npos);
    CHECK(removed.text.find("# keep this comment") != std::string::npos);
    const auto parsed = core::parse_config(removed.text, "test");
    REQUIRE(parsed.validation_errors.empty());
    REQUIRE(parsed.config.bindings.size() == 1);
    CHECK(parsed.config.bindings.front().id == "two");
    CHECK(parsed.config.font.size == 15);
}

TEST_CASE("settings sequence controls capture keys without executing or saving early") {
    ui::Offscreen surface{760, 680};
    ui::FontSystem fonts;
    ui::Renderer renderer{fonts};
    EditorFixture fixture;
    fixture.editor.focus_shortcut("copy");
    std::vector<core::AccessibleNode> nodes;
    const auto draw = [&] {
        ui::AccessibleFrame frame;
        renderer.begin_frame(760, 680, 1, {});
        fixture.editor.draw(renderer, {0, 0, 760, 680}, theme::Palette{});
        renderer.end_frame();
        nodes = frame.nodes;
    };
    draw();
    const auto record =
        std::ranges::find(nodes, std::string{"Record shortcut"}, &core::AccessibleNode::name);
    REQUIRE(record != nodes.end());
    fixture.editor.pointer({.kind = ui::PointerEvent::Kind::press,
                            .x = static_cast<float>(record->bounds.x + 8),
                            .y = static_cast<float>(record->bounds.y + 8),
                            .button = ui::PointerButton::left});
    REQUIRE(fixture.editor.recording());
    fixture.editor.key({.keysym = XKB_KEY_F12, .text = {}, .modifiers = {.super = true}});
    fixture.editor.key({.keysym = XKB_KEY_c, .text = "c"});
    draw();
    CHECK(fixture.writes == 0);
    CHECK(std::ranges::any_of(nodes,
                              [](const auto& node) { return node.name == "Finish recording"; }));
    CHECK(std::ranges::any_of(nodes,
                              [](const auto& node) { return node.name == "Cancel recording"; }));
    fixture.editor.key({.keysym = XKB_KEY_Return, .text = {}, .modifiers = {.ctrl = true}});
    REQUIRE(fixture.writes == 1);
    const auto parsed = core::parse_config(fixture.text, "capture test");
    REQUIRE(parsed.config.bindings.size() == 1);
    const auto& binding = parsed.config.bindings.front();
    CHECK(binding.invocation.command == "copy");
    CHECK(binding.keys == std::vector<std::string>{"Super+F12", "c"});
    const auto compiled = views::compile_keymap(parsed.config);
    REQUIRE(compiled.errors.empty());
    views::InputResolver resolver;
    CHECK(resolver
              .resolve(compiled.keymap,
                       {.keysym = XKB_KEY_F12, .text = {}, .modifiers = {.super = true}}, {})
              .kind == views::ResolveKind::pending);
    const auto resolved = resolver.resolve(compiled.keymap, {.keysym = XKB_KEY_c, .text = "c"}, {});
    REQUIRE(resolved.invocation);
    CHECK(resolved.invocation->command == "copy");
    REQUIRE(fixture.editor.disable_binding(binding.id));
    REQUIRE(fixture.editor.reset_binding(binding.id));
    CHECK(core::parse_config(fixture.text, "capture test").config.bindings.empty());
}

TEST_CASE("keyboard discovery renders sequences and recording controls in small scaled windows") {
    const auto capture = [](const char* name, int width, int height, float scale,
                            const auto& render) {
        const auto pixel_width = static_cast<int>(static_cast<float>(width) * scale);
        const auto pixel_height = static_cast<int>(static_cast<float>(height) * scale);
        ui::Offscreen surface{pixel_width, pixel_height};
        ui::FontSystem fonts;
        ui::Renderer renderer{fonts};
        renderer.begin_frame(pixel_width, pixel_height, scale, {});
        render(renderer, ui::Rect{0, 0, static_cast<float>(width), static_cast<float>(height)});
        renderer.end_frame();
        if (const char* directory = std::getenv("RUMMAGE_KEYBOARD_SNAPSHOT_DIR")) {
            std::filesystem::create_directories(directory);
            std::vector<std::uint8_t> pixels(
                static_cast<std::size_t>(pixel_width * pixel_height * 4));
            glReadPixels(0, 0, pixel_width, pixel_height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            const auto stride = static_cast<std::size_t>(pixel_width * 4);
            for (int y = 0; y < pixel_height / 2; ++y)
                std::swap_ranges(
                    pixels.begin() +
                        static_cast<std::ptrdiff_t>(static_cast<std::size_t>(y) * stride),
                    pixels.begin() +
                        static_cast<std::ptrdiff_t>(static_cast<std::size_t>(y + 1) * stride),
                    pixels.begin() + static_cast<std::ptrdiff_t>(
                                         static_cast<std::size_t>(pixel_height - y - 1) * stride));
            const auto png =
                picture::encode_png({.width = static_cast<std::uint32_t>(pixel_width),
                                     .height = static_cast<std::uint32_t>(pixel_height),
                                     .rgba = std::move(pixels)});
            std::ofstream output{std::filesystem::path{directory} / name, std::ios::binary};
            output.write(reinterpret_cast<const char*>(png.data()),
                         static_cast<std::streamsize>(png.size()));
            REQUIRE(output.good());
        }
    };
    EditorFixture fixture;
    core::BindingSpec binding;
    binding.id = "long-description";
    binding.invocation.command = "copy";
    binding.description = "Copy the selected files and folders using this alternative sequence";
    fixture.editor.record_sequence(binding);
    fixture.editor.key({.keysym = XKB_KEY_F12, .text = {}, .modifiers = {.super = true}});
    fixture.editor.key({.keysym = XKB_KEY_c, .text = "c"});
    capture("recording-small.png", 360, 640, 1.5F, [&](auto& renderer, const auto& bounds) {
        fixture.editor.draw(renderer, bounds, theme::Palette{});
    });
    CHECK(fixture.writes == 0);
    REQUIRE(fixture.editor.finish_sequence());

    struct RestoreKeymap {
        ~RestoreKeymap() { static_cast<void>(views::configure_keymap({})); }
    } restore;

    const auto config = core::parse_config(fixture.text, "capture test").config;
    REQUIRE(views::configure_keymap(config).empty());
    views::ShortcutsOverlay overlay{[] {}};
    overlay.open();
    overlay.key({.keysym = XKB_KEY_F12, .text = "F12"});
    capture("bindings-small.png", 420, 640, 1.5F, [&](auto& renderer, const auto& bounds) {
        overlay.draw(renderer, bounds, theme::Palette{});
    });
    overlay.key({.keysym = XKB_KEY_f, .text = {}, .modifiers = {.ctrl = true}});
    overlay.key({.text = "Open in a terminal"});
    capture("bindings-contexts.png", 960, 800, 1.0F, [&](auto& renderer, const auto& bounds) {
        overlay.draw(renderer, bounds, theme::Palette{});
    });
    capture("bindings-contexts-small.png", 360, 640, 1.5F, [&](auto& renderer, const auto& bounds) {
        overlay.draw(renderer, bounds, theme::Palette{});
    });
    std::vector<std::pair<std::string, std::string>> continuations{
        {"c", "Copy the selected files and folders"},
        {"Shift+d", "Go to Downloads"},
        {"Alt+F12", "An intentionally long translated continuation description"}};
    capture("continuations-small.png", 360, 240, 1.5F, [&](auto& renderer, const auto& bounds) {
        views::ShortcutsOverlay::draw_continuations(renderer, bounds, theme::Palette{},
                                                    continuations);
    });
}

TEST_CASE("removing inline and nested structured records preserves the remaining configuration") {
    SUBCASE("inline array") {
        const auto removed = core::edit_config_text(
            "# keep\nbindings = [{id='one', keys=['Super+F11'], command='copy'}, "
            "{id='two', keys=['Super+F12'], command='paste'}]\n[font]\nsize=15\n",
            {{"bindings[0]", "", "", true}});
        REQUIRE_MESSAGE(removed.error.empty(), removed.error);
        CHECK(removed.text.starts_with("# keep\n"));
        const auto parsed = core::parse_config(removed.text, "test");
        REQUIRE(parsed.validation_errors.empty());
        REQUIRE(parsed.config.bindings.size() == 1);
        CHECK(parsed.config.bindings.front().id == "two");
        CHECK(parsed.config.font.size == 15);
    }
    SUBCASE("nested arguments") {
        const auto removed = core::edit_config_text(
            "[[bindings]]\nid='one'\nkeys=['Super+F11']\ncommand='go_to'\n"
            "[bindings.args]\npath='~/Downloads'\n"
            "[[bindings]]\nid='two'\nkeys=['Super+F12']\ncommand='copy'\n[font]\nsize=15\n",
            {{"bindings[0]", "", "", true}});
        REQUIRE_MESSAGE(removed.error.empty(), removed.error);
        const auto parsed = core::parse_config(removed.text, "test");
        REQUIRE(parsed.validation_errors.empty());
        REQUIRE(parsed.config.bindings.size() == 1);
        CHECK(parsed.config.bindings.front().id == "two");
        CHECK(parsed.config.font.size == 15);
    }
}

TEST_CASE("settings chains survive rebinding alternatives and conversion to single commands") {
    EditorFixture fixture;
    core::BindingSpec binding;
    binding.id = "mark-next";
    binding.keys = {"F12"};
    binding.invocation = {
        "chain",
        {},
        {{"toggle_selection", {{"persistent", true}}},
         {"move", {{"direction", std::string{"next"}}, {"selection", std::string{"keep"}}}}}};
    REQUIRE(fixture.editor.assign_binding(binding));
    auto parsed = core::parse_config(fixture.text, "chain test");
    REQUIRE(parsed.validation_errors.empty());
    REQUIRE(parsed.config.bindings.size() == 1);
    CHECK(parsed.config.bindings[0].invocation == binding.invocation);
    binding.keys = {"F12", "x"};
    REQUIRE(fixture.editor.assign_binding(binding));
    parsed = core::parse_config(fixture.text, "chain test");
    CHECK(parsed.config.bindings[0].keys == binding.keys);
    CHECK(parsed.config.bindings[0].invocation == binding.invocation);
    binding.invocation.steps[1].args["direction"] = std::string{"previous"};
    REQUIRE(fixture.editor.assign_binding(binding));
    CHECK(core::parse_config(fixture.text, "chain test").config.bindings[0].invocation ==
          binding.invocation);
    binding.invocation = {"copy", {}};
    REQUIRE(fixture.editor.assign_binding(binding));
    parsed = core::parse_config(fixture.text, "chain test");
    CHECK(parsed.validation_errors.empty());
    CHECK(parsed.config.bindings[0].invocation == binding.invocation);
    CHECK(fixture.text.find("commands =") == std::string::npos);
}
