#include "rummage/views/component_controls.hpp"

#include <algorithm>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <doctest/doctest.h>

#include "rummage/ui/text_field.hpp"
#include "rummage/views/context_menu.hpp"

using namespace rummage;

namespace {
core::BindingSpec control(std::string id, std::string context, std::vector<std::string> keys,
                          std::string command) {
    core::BindingSpec binding;
    binding.id = std::move(id);
    binding.context = std::move(context);
    binding.keys = std::move(keys);
    binding.invocation.command = std::move(command);
    return binding;
}
}  // namespace

TEST_CASE("component controls navigate and activate a menu through custom bindings") {
    core::Config config;
    config.bindings = {control("menu-next", "menu", {"j"}, "move_down"),
                       control("menu-choose", "menu", {"x"}, "accept")};
    const auto compiled = views::compile_keymap(config);
    REQUIRE_MESSAGE(compiled.errors.empty(),
                    (compiled.errors.empty() ? "" : compiled.errors.front()));
    views::InputResolver resolver;
    int chosen = 0;
    views::MenuItem first, second;
    first.label = "First";
    first.action = [&] { chosen = 1; };
    second.label = "Second";
    second.action = [&] { chosen = 2; };
    views::ContextMenu menu{[] {}};
    menu.open(0, 0, {first, second}, true);
    for (const auto key : {XKB_KEY_j, XKB_KEY_x}) {
        const ui::KeyEvent original{.keysym = static_cast<xkb_keysym_t>(key), .text = {}};
        const auto result =
            resolver.resolve(compiled.keymap, original, {.component = views::InputComponent::menu});
        REQUIRE(result.invocation);
        const auto event =
            views::component_key_event(views::InputComponent::menu, *result.invocation, original);
        REQUIRE(event);
        menu.key(*event);
    }
    CHECK(chosen == 2);
    CHECK_FALSE(menu.is_open());
}

TEST_CASE("component input remapping retains Unicode boundaries and undo behavior") {
    ui::TextField field{"aéz"};
    field.key({.keysym = XKB_KEY_End, .text = {}});
    const auto left = views::component_key_event(views::InputComponent::input,
                                                 {.command = "move_left", .args = {}},
                                                 {.keysym = XKB_KEY_b, .text = "b"});
    REQUIRE(left);
    field.key(*left);
    const auto erase = views::component_key_event(views::InputComponent::input,
                                                  {.command = "input_delete_backward", .args = {}},
                                                  {.keysym = XKB_KEY_h, .text = "h"});
    REQUIRE(erase);
    field.key(*erase);
    CHECK(field.text() == "az");
    const auto undo =
        views::component_key_event(views::InputComponent::input, {.command = "undo", .args = {}},
                                   {.keysym = XKB_KEY_u, .text = "u"});
    REQUIRE(undo);
    field.key(*undo);
    CHECK(field.text() == "aéz");
    CHECK_FALSE(views::component_key_event(views::InputComponent::input,
                                           {.command = "trash", .args = {}},
                                           {.keysym = XKB_KEY_d, .text = "d"}));
}

TEST_CASE("disabled menu defaults are consumed without reaching the fixed-key handler") {
    core::Config config;
    const auto defaults = views::component_default_bindings();
    const auto accept = std::ranges::find_if(defaults, [](const auto& binding) {
        return binding.context == "menu" && binding.keys == std::vector<std::string>{"Return"};
    });
    REQUIRE(accept != defaults.end());
    core::BindingSpec disabled;
    disabled.id = accept->id;
    disabled.disabled = true;
    config.bindings.push_back(disabled);
    const auto compiled = views::compile_keymap(config);
    REQUIRE(compiled.errors.empty());
    views::InputResolver resolver;
    const ui::KeyEvent event{.keysym = XKB_KEY_Return, .text = {}};
    CHECK(
        resolver.resolve(compiled.keymap, event, {.component = views::InputComponent::menu}).kind ==
        views::ResolveKind::unmatched);
    CHECK(views::managed_component_key(views::InputComponent::menu, event));
    CHECK_FALSE(views::managed_component_key(views::InputComponent::input,
                                             {.keysym = XKB_KEY_eacute, .text = "é"}));
}

TEST_CASE("input sequence mismatches are consumed instead of inserting the continuation") {
    core::Config config;
    config.bindings = {control("input-sequence", "input", {"Ctrl+k", "x"}, "input_delete_forward")};
    const auto compiled = views::compile_keymap(config);
    REQUIRE(compiled.errors.empty());
    views::InputResolver resolver;
    CHECK(resolver
              .resolve(compiled.keymap,
                       {.keysym = XKB_KEY_k, .text = {}, .modifiers = {.ctrl = true}},
                       {.component = views::InputComponent::input})
              .kind == views::ResolveKind::pending);
    CHECK(resolver
              .resolve(compiled.keymap, {.keysym = XKB_KEY_a, .text = "a"},
                       {.component = views::InputComponent::input})
              .kind == views::ResolveKind::consumed);
    CHECK_FALSE(resolver.pending());
}
