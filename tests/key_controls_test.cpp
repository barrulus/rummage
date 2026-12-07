#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <doctest/doctest.h>

#include "rummage/core/config.hpp"
#include "rummage/core/event_loop.hpp"
#include "rummage/core/worker_pool.hpp"
#include "rummage/fs/directory_watcher.hpp"
#include "rummage/fs/mime.hpp"
#include "rummage/theme/desktop.hpp"
#include "rummage/ui/offscreen.hpp"
#include "rummage/views/browser.hpp"
#include "rummage/views/commands.hpp"
#include "rummage/views/keymap.hpp"
#include "temp_dir.hpp"

namespace {
using namespace rummage;
using namespace std::chrono_literals;
using views::Browser;

struct Fixture {
    test::TempDir directory;
    std::filesystem::path root{directory.path / "root"};
    core::EventLoop loop;
    core::WorkerPool pool{loop, 2};
    fs::DirectoryWatcher watcher{loop};
    Browser browser{loop, pool, watcher, fs::MimeDatabase::load(), [] {}, [](ui::CursorShape) {}};

    explicit Fixture(const std::vector<std::string>& extra_folders = {}) {
        std::filesystem::create_directories(root / "child");
        for (const auto& name : extra_folders)
            std::filesystem::create_directories(root / name);
        std::ofstream{root / "alpha.txt"} << "one";
        std::ofstream{root / "beta.txt"} << "longer than alpha";
        std::ofstream{root / "éClair.txt"} << "x";
        browser.open(root);
    }

    ~Fixture() { (void)views::configure_keymap({}); }

    bool settle() {
        bool okay = false;
        const auto poll = loop.add_timer(1ms, 1ms, [&] {
            if (!browser.loading()) {
                okay = true;
                loop.quit(0);
            }
        });
        const auto watchdog = loop.add_timer(5s, 0ms, [&] { loop.quit(1); });
        loop.run();
        loop.remove(poll);
        loop.remove(watchdog);
        return okay;
    }

    void configure(core::Config config) {
        const auto errors = views::configure_keymap(config);
        for (const auto& error : errors)
            INFO(error);
        REQUIRE(errors.empty());
        browser.set_keyboard_config(config.keyboard);
    }

    bool press(xkb_keysym_t symbol, std::string text = {}, ui::Modifiers modifiers = {},
               bool repeat = false) {
        return browser.key(
            {.keysym = symbol, .text = std::move(text), .modifiers = modifiers, .repeat = repeat},
            Browser::Clock::now());
    }

    std::shared_ptr<views::Folder> folder() {
        if (browser.mode() == Browser::Mode::grid)
            return browser.grid().folder();
        if (browser.mode() == Browser::Mode::details)
            return browser.details().folder();
        return browser.columns().focused_folder();
    }

    std::string cursor() {
        const auto* entry = folder()->cursor_entry();
        return entry ? entry->name : "";
    }
};

void add_binding(core::Config& config, std::string id, std::vector<std::string> keys,
                 core::CommandInvocation invocation) {
    config.bindings.push_back({.id = std::move(id),
                               .context = "files",
                               .keys = std::move(keys),
                               .invocation = std::move(invocation),
                               .description = {},
                               .disabled = false,
                               .source = {}});
}
}  // namespace

TEST_CASE("key controls: menu and palette hints use the active view and exact invocation") {
    Fixture f;
    REQUIRE(f.settle());
    core::Config config;
    config.keybindings["copy"] = "";
    add_binding(config, "grid-copy", {"Ctrl+Alt+j"}, {.command = "copy", .args = {}});
    config.bindings.back().context = "grid";
    add_binding(config, "jump-child", {"g", "d"},
                {.command = "go_to", .args = {{"path", (f.root / "child").string()}}});
    config.bindings.back().description = "Visit test child";
    f.configure(config);

    for (const auto mode : {Browser::Mode::columns, Browser::Mode::grid}) {
        f.browser.set_mode(mode);
        f.folder()->set_cursor(1, views::SelectMode::replace);
        const auto items = f.browser.palette_items();
        const auto copy = std::ranges::find(items, "command:copy", &views::PaletteItem::id);
        REQUIRE(copy != items.end());
        CHECK((copy->keys.find("Ctrl+Alt+j") != std::string::npos) ==
              (mode == Browser::Mode::grid));
        const auto location = std::ranges::find(items, "command:go_to", &views::PaletteItem::id);
        REQUIRE(location != items.end());
        CHECK(location->keys.find("g d") == std::string::npos);

        REQUIRE(f.press(XKB_KEY_Menu));
        const auto& menu = f.browser.context_menu().items();
        const auto menu_copy = std::ranges::find(menu, "copy", &views::MenuItem::id);
        REQUIRE(menu_copy != menu.end());
        CHECK((menu_copy->keys.find("Ctrl+Alt+j") != std::string::npos) ==
              (mode == Browser::Mode::grid));
        f.browser.context_menu().close();
    }
    const auto items = f.browser.palette_items();
    const auto jump = std::ranges::find(items, "binding:jump-child", &views::PaletteItem::id);
    REQUIRE(jump != items.end());
    CHECK(jump->label == "Visit test child");
    jump->action();
    REQUIRE(f.settle());
    CHECK(f.folder()->path() == f.root / "child");
}

TEST_CASE("key controls: unsupported Insights commands leave covered file views unchanged") {
    for (const auto mode : {Browser::Mode::columns, Browser::Mode::grid, Browser::Mode::details}) {
        Fixture f;
        f.browser.set_mode(mode);
        REQUIRE(f.settle());
        f.browser.show_insights(f.root);
        REQUIRE(f.settle());
        REQUIRE(f.browser.insights_view().is_open());
        const auto hidden = f.folder();
        REQUIRE(hidden);
        hidden->set_cursor(0, views::SelectMode::replace);
        const auto selected = hidden->selected_names();
        const auto sort = hidden->order();
        const auto path = hidden->path();
        const std::vector<core::CommandInvocation> unsupported{
            {"enter_directory", {}},
            {"sort", {{"key", std::string{"size"}}}},
            {"visual_select", {}},
            {"visual_deselect", {}},
            {"toggle_selection_next", {}},
            {"find_name", {{"query", std::string{"beta"}}}},
            {"find_next", {}},
            {"find_previous", {}}};
        for (const auto& invocation : unsupported) {
            CAPTURE(invocation.command);
            core::Config config;
            add_binding(config, "insights-unsupported", {"F12"}, invocation);
            f.configure(config);
            CHECK_FALSE(f.browser.command_availability(invocation).enabled);
            REQUIRE(f.press(XKB_KEY_F12));
            CHECK(f.browser.insights_view().is_open());
            CHECK(hidden->path() == path);
            CHECK(hidden->selected_names() == selected);
            CHECK(hidden->order().key == sort.key);
            CHECK_FALSE(hidden->visual_active());
            CHECK(hidden->find_query().empty());
            CHECK_FALSE(f.browser.command_palette().is_open());
        }
    }
}

TEST_CASE(
    "key controls: structured sequences execute and consume mismatches across presets and views") {
    for (const auto preset : {"desktop", "yazi"}) {
        for (const auto mode :
             {Browser::Mode::columns, Browser::Mode::grid, Browser::Mode::details}) {
            CAPTURE(preset);
            CAPTURE(static_cast<int>(mode));
            Fixture f;
            core::Config config;
            config.keyboard.preset = preset;
            add_binding(config, "test-jump", {"F12", "d"},
                        {"go_to", {{"path", (f.root / "child").string()}}});
            f.configure(config);
            f.browser.set_mode(mode);
            REQUIRE(f.settle());
            f.folder()->select_name("alpha.txt");
            REQUIRE(f.press(XKB_KEY_F12));
            CHECK(f.folder()->path() == f.root);
            REQUIRE(f.press(XKB_KEY_b, "b"));
            CHECK(f.cursor() == "alpha.txt");
            CHECK(f.browser.type_jump_prefix().empty());
            REQUIRE(f.press(XKB_KEY_F12));
            REQUIRE(f.press(XKB_KEY_Escape));
            CHECK(f.folder()->path() == f.root);
            REQUIRE(f.press(XKB_KEY_F12));
            REQUIRE(f.press(XKB_KEY_d, "d"));
            REQUIRE(f.settle());
            CHECK(f.folder()->path() == f.root / "child");
        }
    }
}

TEST_CASE("key controls: held prefixes do not advance and browser windows own separate sequences") {
    Fixture first;
    Fixture second;
    core::Config config;
    config.keyboard.type_to_jump = false;
    add_binding(config, "test-first", {"F12", "F12"}, {"move", {{"target", std::string{"last"}}}});
    first.configure(config);
    second.browser.set_keyboard_config(config.keyboard);
    REQUIRE(first.settle());
    REQUIRE(second.settle());
    first.folder()->select_name("alpha.txt");
    second.folder()->select_name("alpha.txt");
    REQUIRE(first.press(XKB_KEY_F12));
    REQUIRE(first.press(XKB_KEY_F12, {}, {}, true));
    CHECK(first.cursor() == "alpha.txt");
    REQUIRE(second.press(XKB_KEY_F12));
    CHECK(second.cursor() == "alpha.txt");
    REQUIRE(first.press(XKB_KEY_F12));
    CHECK(first.cursor() == "éClair.txt");
    CHECK(second.cursor() == "alpha.txt");
    REQUIRE(second.press(XKB_KEY_Escape));
}

TEST_CASE(
    "key controls: directory changes and configuration generations cancel a pending sequence") {
    Fixture f;
    core::Config config;
    config.keyboard.type_to_jump = false;
    add_binding(config, "test-last", {"F12", "d"}, {"move", {{"target", std::string{"last"}}}});
    f.configure(config);
    REQUIRE(f.settle());
    f.folder()->select_name("alpha.txt");
    REQUIRE(f.press(XKB_KEY_F12));
    f.browser.open(f.root / "child");
    REQUIRE(f.settle());
    f.browser.open(f.root);
    REQUIRE(f.settle());
    f.folder()->select_name("alpha.txt");
    f.press(XKB_KEY_d, "d");
    CHECK(f.cursor() == "alpha.txt");
    REQUIRE(f.press(XKB_KEY_F12));
    REQUIRE(views::configure_keymap(config).empty());
    f.press(XKB_KEY_d, "d");
    CHECK(f.cursor() == "alpha.txt");
}

TEST_CASE("key controls: text owners receive printable sequence prefixes") {
    Fixture f;
    core::Config config;
    add_binding(config, "test-jump", {"g", "d"},
                {"go_to", {{"path", (f.root / "child").string()}}});
    f.configure(config);
    REQUIRE(f.settle());
    REQUIRE(f.press(XKB_KEY_d, {}, {.alt = true}));
    REQUIRE(f.browser.breadcrumb().editing());
    REQUIRE(f.press(XKB_KEY_g, "g"));
    REQUIRE(f.press(XKB_KEY_d, "d"));
    CHECK(f.browser.breadcrumb().text() == "gd");
    CHECK(f.folder()->path() == f.root);
    REQUIRE(f.press(XKB_KEY_Escape));
    f.folder()->select_name("alpha.txt");
    REQUIRE(f.press(XKB_KEY_F2));
    REQUIRE(f.browser.name_editor().active());
    REQUIRE(f.press(XKB_KEY_g, "g"));
    REQUIRE(f.press(XKB_KEY_d, "d"));
    CHECK(f.folder()->path() == f.root);
    REQUIRE(f.press(XKB_KEY_Escape));
}

TEST_CASE(
    "key controls: visual selection and in-place find run as structured commands in every view") {
    for (const auto mode : {Browser::Mode::columns, Browser::Mode::grid, Browser::Mode::details}) {
        CAPTURE(static_cast<int>(mode));
        Fixture f;
        core::Config config;
        add_binding(config, "test-visual", {"F12", "v"}, {"visual_select", {}});
        add_binding(config, "test-next", {"F12", "j"},
                    {"move", {{"direction", std::string{"down"}}}});
        add_binding(config, "test-find", {"F12", "f"},
                    {"find_name", {{"query", std::string{"ÉCL"}}}});
        f.configure(config);
        f.browser.set_mode(mode);
        REQUIRE(f.settle());
        f.folder()->select_name("alpha.txt");
        REQUIRE(f.press(XKB_KEY_F12));
        REQUIRE(f.press(XKB_KEY_v, "v"));
        REQUIRE(f.folder()->visual_active());
        REQUIRE(f.press(XKB_KEY_F12));
        REQUIRE(f.press(XKB_KEY_j, "j"));
        CHECK(f.cursor() == "beta.txt");
        CHECK(f.folder()->selected_count() == 2);
        REQUIRE(f.press(XKB_KEY_Escape));
        CHECK_FALSE(f.folder()->visual_active());
        CHECK(f.folder()->selected_count() == 2);
        REQUIRE(f.press(XKB_KEY_F12));
        REQUIRE(f.press(XKB_KEY_f, "f"));
        CHECK(f.cursor() == "éClair.txt");
        CHECK(f.folder()->find_query() == "ÉCL");
        CHECK(f.folder()->entries().size() == 4);
    }
}

TEST_CASE("key controls: parameterized sort and multiple alternatives share handlers") {
    Fixture f;
    core::Config config;
    add_binding(
        config, "test-sort", {"F12", "s"},
        {"sort",
         {{"key", std::string{"size"}}, {"descending", true}, {"directories_first", false}}});
    add_binding(
        config, "test-sort-alternative", {"F12", "t"},
        {"sort",
         {{"key", std::string{"size"}}, {"descending", true}, {"directories_first", false}}});
    f.configure(config);
    REQUIRE(f.settle());
    REQUIRE(f.press(XKB_KEY_F12));
    REQUIRE(f.press(XKB_KEY_s, "s"));
    CHECK(f.folder()->order().key == fs::SortKey::size);
    CHECK(f.folder()->order().descending);
    CHECK_FALSE(f.folder()->order().directories_first);
    REQUIRE(f.press(XKB_KEY_F12));
    REQUIRE(f.press(XKB_KEY_t, "t"));
    CHECK(f.folder()->order().key == fs::SortKey::size);
}

TEST_CASE("key controls: Yazi browsing keys separate directory entry from grid movement") {
    for (const auto mode : {Browser::Mode::columns, Browser::Mode::grid, Browser::Mode::details}) {
        CAPTURE(static_cast<int>(mode));
        Fixture f;
        core::Config config;
        config.keyboard.preset = "yazi";
        config.keyboard.type_to_jump = false;
        f.configure(config);
        f.browser.set_mode(mode);
        REQUIRE(f.settle());
        f.folder()->select_name("child");
        REQUIRE(f.press(XKB_KEY_j, "j"));
        CHECK(f.cursor() == "alpha.txt");
        REQUIRE(f.press(XKB_KEY_l, "l"));
        CHECK(f.folder()->path() == f.root);
        REQUIRE(f.press(XKB_KEY_k, "k"));
        CHECK(f.cursor() == "child");
        REQUIRE(f.press(XKB_KEY_l, "l"));
        REQUIRE(f.settle());
        CHECK(f.folder()->path() == f.root / "child");
        REQUIRE(f.press(XKB_KEY_h, "h"));
        REQUIRE(f.settle());
        CHECK(f.folder()->path() == f.root);
        REQUIRE(f.press(XKB_KEY_G, "G", {.shift = true}));
        CHECK(f.cursor() == "éClair.txt");
        REQUIRE(f.press(XKB_KEY_g, "g"));
        REQUIRE(f.press(XKB_KEY_g, "g"));
        CHECK(f.cursor() == "child");
        REQUIRE(f.press(XKB_KEY_j, "j"));
        REQUIRE(f.press(XKB_KEY_v, "v"));
        REQUIRE(f.folder()->visual_active());
        REQUIRE(f.press(XKB_KEY_j, "j"));
        CHECK(f.folder()->selected_names() == std::vector<std::string>{"alpha.txt", "beta.txt"});
        REQUIRE(f.press(XKB_KEY_Escape));
        CHECK_FALSE(f.folder()->visual_active());
        CHECK(f.folder()->selected_count() == 2);
        REQUIRE(f.press(XKB_KEY_slash, "/"));
        REQUIRE(f.browser.command_palette().is_open());
        f.browser.command_palette().set_query("Écl");
        REQUIRE(f.press(XKB_KEY_Return));
        CHECK(f.cursor() == "éClair.txt");
        CHECK(f.folder()->find_query() == "Écl");
    }
}

TEST_CASE("key controls: rejected reload preserves the active snapshot and pending sequence") {
    Fixture f;
    core::Config config;
    add_binding(config, "test-last", {"F12", "d"}, {"move", {{"target", std::string{"last"}}}});
    f.configure(config);
    REQUIRE(f.settle());
    f.folder()->select_name("alpha.txt");
    const auto snapshot = views::active_keymap();
    REQUIRE(snapshot != nullptr);
    REQUIRE(f.press(XKB_KEY_F12));
    auto invalid = config;
    add_binding(invalid, "test-ambiguous", {"F12"}, {"copy", {}});
    CHECK_FALSE(views::configure_keymap(invalid).empty());
    CHECK(views::active_keymap() == snapshot);
    REQUIRE(f.press(XKB_KEY_d, "d"));
    CHECK(f.cursor() == "éClair.txt");
}

TEST_CASE("key controls: returning to a retained directory clears its old filename query") {
    for (const auto mode : {Browser::Mode::columns, Browser::Mode::grid, Browser::Mode::details}) {
        CAPTURE(static_cast<int>(mode));
        Fixture f;
        std::ofstream{f.root / "child" / "needle.txt"} << "x";
        core::Config config;
        add_binding(config, "test-find", {"F12", "f"},
                    {"find_name", {{"query", std::string{"needle"}}}});
        f.configure(config);
        f.browser.set_mode(mode);
        REQUIRE(f.settle());
        f.folder()->select_name("child");
        REQUIRE(f.press(XKB_KEY_Return));
        REQUIRE(f.settle());
        CHECK(f.folder()->path() == f.root / "child");
        REQUIRE(f.press(XKB_KEY_F12));
        REQUIRE(f.press(XKB_KEY_f, "f"));
        CHECK(f.folder()->find_query() == "needle");
        REQUIRE(f.press(XKB_KEY_BackSpace));
        REQUIRE(f.settle());
        CHECK(f.folder()->path() == f.root);
        CHECK(f.folder()->find_query().empty());
        f.folder()->select_name("child");
        REQUIRE(f.press(XKB_KEY_Return));
        REQUIRE(f.settle());
        CHECK(f.folder()->path() == f.root / "child");
        CHECK(f.folder()->find_query().empty());
    }
}

TEST_CASE("key controls: sidebar preserves Home End and parameterized motion semantics") {
    Fixture f;
    core::Config config;
    add_binding(config, "test-sidebar-last", {"F12", "l"},
                {"move", {{"target", std::string{"last"}}}});
    config.bindings.back().context = "sidebar";
    add_binding(config, "test-sidebar-two", {"F12", "j"},
                {"move", {{"direction", std::string{"down"}}, {"count", std::int64_t{2}}}});
    config.bindings.back().context = "sidebar";
    f.configure(config);
    REQUIRE(f.settle());
    f.browser.set_places({{.label = "a", .path = f.root, .icon = "folder"},
                          {.label = "b", .path = f.root / "b", .icon = "folder"},
                          {.label = "c", .path = f.root / "c", .icon = "folder"},
                          {.label = "d", .path = f.root / "d", .icon = "folder"}});
    f.browser.sidebar().set_focused(true);
    REQUIRE(f.press(XKB_KEY_End));
    CHECK(f.browser.sidebar().cursor() == 3);
    REQUIRE(f.press(XKB_KEY_Home));
    CHECK(f.browser.sidebar().cursor() == 0);
    REQUIRE(f.press(XKB_KEY_F12));
    REQUIRE(f.press(XKB_KEY_j, "j"));
    CHECK(f.browser.sidebar().cursor() == 2);
    REQUIRE(f.press(XKB_KEY_F12));
    REQUIRE(f.press(XKB_KEY_l, "l"));
    CHECK(f.browser.sidebar().cursor() == 3);
}

TEST_CASE(
    "key controls: unavailable picker command consumes its printable binding and explains why") {
    Fixture f;
    core::Config config;
    add_binding(config, "test-picker-unavailable", {"z"}, {"new_window", {}});
    f.configure(config);
    f.browser.set_picker_mode(true);
    REQUIRE(f.settle());
    f.folder()->select_name("alpha.txt");
    int opened = 0;
    f.browser.set_new_window_handler([&](const std::filesystem::path&) { ++opened; });
    const auto availability = f.browser.command_availability({"new_window", {}});
    CHECK_FALSE(availability.enabled);
    REQUIRE_FALSE(availability.reason.empty());
    REQUIRE(f.press(XKB_KEY_z, "z"));
    CHECK(opened == 0);
    CHECK(f.cursor() == "alpha.txt");
    CHECK(f.browser.type_jump_prefix().empty());
    CHECK(f.browser.status_bar().message() == availability.reason);
}

TEST_CASE("key controls: Columns visual folder ranges survive preview column changes") {
    bool filtered = false;
    SUBCASE("without a name filter") {}
    SUBCASE("with a name filter") { filtered = true; }
    Fixture f{{"child-b", "child-c"}};
    core::Config config;
    config.keyboard.preset = "yazi";
    f.configure(config);
    f.browser.set_mode(Browser::Mode::columns);
    REQUIRE(f.settle());
    if (filtered)
        f.browser.set_name_filter("child*");
    const auto folder = f.folder();
    folder->select_name("child");
    REQUIRE(f.settle());
    REQUIRE(f.browser.columns().column_count() == 2);

    REQUIRE(f.press(XKB_KEY_v, "v"));
    REQUIRE(folder->visual_active());
    REQUIRE(f.press(XKB_KEY_j, "j"));
    CHECK(folder->visual_active());
    CHECK(folder->selected_names() == std::vector<std::string>{"child", "child-b"});
    CHECK(f.browser.columns().column_count() == 1);
    REQUIRE(f.press(XKB_KEY_j, "j"));
    CHECK(folder->visual_active());
    CHECK(folder->selected_names() == std::vector<std::string>{"child", "child-b", "child-c"});
    REQUIRE(f.press(XKB_KEY_k, "k"));
    REQUIRE(f.press(XKB_KEY_k, "k"));
    REQUIRE(f.settle());
    CHECK(folder->visual_active());
    CHECK(folder->selected_names() == std::vector<std::string>{"child"});
    CHECK(f.browser.columns().column_count() == 2);
    CHECK(f.folder() == folder);
    REQUIRE(f.press(XKB_KEY_j, "j"));
    CHECK(folder->visual_active());
    CHECK(folder->selected_names() == std::vector<std::string>{"child", "child-b"});
    REQUIRE(f.press(XKB_KEY_Escape));
    CHECK_FALSE(folder->visual_active());
    CHECK(folder->selected_names() == std::vector<std::string>{"child", "child-b"});

    // An actual filter edit still ends the range; only preview churn is ignored.
    REQUIRE(f.press(XKB_KEY_v, "v"));
    REQUIRE(folder->visual_active());
    f.browser.set_name_filter("child-b");
    CHECK_FALSE(folder->visual_active());
}

TEST_CASE("key controls: Columns can start visual deselection on a folder") {
    Fixture f{{"child-b", "child-c"}};
    core::Config config;
    config.keyboard.preset = "yazi";
    f.configure(config);
    f.browser.set_mode(Browser::Mode::columns);
    REQUIRE(f.settle());
    const auto folder = f.folder();
    folder->select_name("child");
    REQUIRE(f.settle());
    REQUIRE(f.browser.columns().column_count() == 2);

    REQUIRE(f.press(XKB_KEY_V, "V", {.shift = true}));
    CHECK(folder->visual_active());
    CHECK(folder->visual_deselecting());
    CHECK(folder->selected_count() == 0);
    CHECK(f.browser.columns().column_count() == 1);
    REQUIRE(f.press(XKB_KEY_j, "j"));
    CHECK(folder->visual_active());
    CHECK(folder->selected_count() == 0);
    REQUIRE(f.press(XKB_KEY_k, "k"));
    CHECK(folder->visual_active());
    CHECK(folder->selected_count() == 0);
    CHECK(f.folder() == folder);
    REQUIRE(f.press(XKB_KEY_Escape));
    CHECK_FALSE(folder->visual_active());
    CHECK(folder->selected_count() == 0);
}

TEST_CASE("key controls: finished visual selections survive subsequent cursor movement") {
    for (const auto mode : {Browser::Mode::columns, Browser::Mode::grid, Browser::Mode::details}) {
        CAPTURE(static_cast<int>(mode));
        Fixture f;
        core::Config config;
        config.keyboard.preset = "yazi";
        f.configure(config);
        f.browser.set_mode(mode);
        REQUIRE(f.settle());
        const auto folder = f.folder();
        folder->select_name("alpha.txt");
        REQUIRE(f.press(XKB_KEY_v, "v"));
        REQUIRE(f.press(XKB_KEY_j, "j"));
        const std::vector<std::string> chosen{"alpha.txt", "beta.txt"};
        REQUIRE(folder->selected_names() == chosen);
        SUBCASE("finish with Escape") { REQUIRE(f.press(XKB_KEY_Escape)); }
        SUBCASE("finish with v") { REQUIRE(f.press(XKB_KEY_v, "v")); }
        CHECK_FALSE(folder->visual_active());
        REQUIRE(f.press(XKB_KEY_j, "j"));
        CHECK(f.cursor() == "éClair.txt");
        CHECK(folder->selected_names() == chosen);
        REQUIRE(f.press(XKB_KEY_g, "g"));
        REQUIRE(f.press(XKB_KEY_g, "g"));
        CHECK(f.cursor() == "child");
        CHECK(folder->selected_names() == chosen);
        folder->set_find_query("Écl");
        REQUIRE(folder->find_next());
        CHECK(f.cursor() == "éClair.txt");
        CHECK(folder->selected_names() == chosen);

        // A second visual range adds to the completed selection; a second Escape clears marks.
        REQUIRE(f.press(XKB_KEY_v, "v"));
        CHECK(folder->selected_count() == 3);
        REQUIRE(f.press(XKB_KEY_Escape));
        REQUIRE(f.press(XKB_KEY_Escape));
        CHECK(folder->selected_count() == 0);
        REQUIRE(f.press(XKB_KEY_k, "k"));
        CHECK(folder->selected_count() == 0);

        // A plain mouse selection restores ordinary desktop selection semantics.
        REQUIRE(f.press(XKB_KEY_v, "v"));
        REQUIRE(f.press(XKB_KEY_k, "k"));
        REQUIRE(f.press(XKB_KEY_Escape));
        folder->press(2, views::SelectMode::replace);
        folder->release_press();
        REQUIRE(f.press(XKB_KEY_j, "j"));
        CHECK(folder->selected_names() == std::vector<std::string>{"éClair.txt"});
    }
}

TEST_CASE("key controls: Yazi Space marks individual entries and preserves earlier marks") {
    for (const auto mode : {Browser::Mode::columns, Browser::Mode::grid, Browser::Mode::details}) {
        CAPTURE(static_cast<int>(mode));
        Fixture f{{"child-b", "child-c"}};
        core::Config config;
        config.keyboard.preset = "yazi";
        config.keyboard.wrap = true;
        add_binding(config, "find-marked", {"F12"}, {"find_name", {{"query", std::string{"éCl"}}}});
        f.configure(config);
        f.browser.set_mode(mode);
        REQUIRE(f.settle());
        const auto folder = f.folder();
        folder->select_name("child");
        REQUIRE(f.settle());
        REQUIRE(f.press(XKB_KEY_space, " "));
        CHECK_FALSE(f.browser.quick_look().is_open());
        CHECK_FALSE(folder->visual_active());
        CHECK(f.folder() == folder);
        CHECK(f.cursor() == "child-b");
        CHECK(folder->selected_names() == std::vector<std::string>{"child"});
        REQUIRE(f.press(XKB_KEY_j, "j"));
        CHECK(f.cursor() == "child-c");
        REQUIRE(f.press(XKB_KEY_space, " "));
        CHECK(f.cursor() == "alpha.txt");
        CHECK(folder->selected_names() == std::vector<std::string>{"child", "child-c"});
        REQUIRE(f.press(XKB_KEY_space, " "));
        CHECK(f.cursor() == "beta.txt");
        CHECK(folder->selected_names() ==
              std::vector<std::string>{"child", "child-c", "alpha.txt"});
        REQUIRE(f.press(XKB_KEY_k, "k"));
        REQUIRE(f.press(XKB_KEY_space, " "));
        CHECK(f.cursor() == "beta.txt");
        CHECK(folder->selected_names() == std::vector<std::string>{"child", "child-c"});
        REQUIRE(f.press(XKB_KEY_G, "G", {.shift = true}));
        REQUIRE(f.press(XKB_KEY_space, " "));
        // Advancing at the last entry clamps even when ordinary movement wraps.
        CHECK(f.cursor() == "éClair.txt");
        CHECK(folder->selected_names() ==
              std::vector<std::string>{"child", "child-c", "éClair.txt"});
        REQUIRE(f.press(XKB_KEY_space, " "));
        CHECK(folder->selected_names() == std::vector<std::string>{"child", "child-c"});
        REQUIRE(f.press(XKB_KEY_F12));
        CHECK(f.cursor() == "éClair.txt");
        CHECK(folder->selected_names() == std::vector<std::string>{"child", "child-c"});
        REQUIRE(f.press(XKB_KEY_v, "v"));
        CHECK(folder->selected_count() == 3);
        REQUIRE(f.press(XKB_KEY_Escape));
        REQUIRE(f.press(XKB_KEY_space, " "));
        CHECK(folder->selected_names() == std::vector<std::string>{"child", "child-c"});
        REQUIRE(f.press(XKB_KEY_Escape));
        CHECK(folder->selected_count() == 0);
        REQUIRE(f.press(XKB_KEY_k, "k"));
        CHECK(folder->selected_count() == 0);
    }
}

TEST_CASE("key controls: Yazi Space can clear its final mark without reselecting on movement") {
    Fixture f;
    core::Config config;
    config.keyboard.preset = "yazi";
    f.configure(config);
    REQUIRE(f.settle());
    const auto folder = f.folder();
    folder->select_name("alpha.txt");
    REQUIRE(f.press(XKB_KEY_space, " "));
    REQUIRE(f.press(XKB_KEY_k, "k"));
    REQUIRE(f.press(XKB_KEY_space, " "));
    CHECK(folder->selected_count() == 0);
    REQUIRE(f.press(XKB_KEY_j, "j"));
    CHECK(folder->selected_count() == 0);
}

TEST_CASE("key controls: finished visual selection also retains single and empty results") {
    for (const auto mode : {Browser::Mode::columns, Browser::Mode::grid, Browser::Mode::details}) {
        CAPTURE(static_cast<int>(mode));
        Fixture f;
        core::Config config;
        config.keyboard.preset = "yazi";
        f.configure(config);
        f.browser.set_mode(mode);
        REQUIRE(f.settle());
        const auto folder = f.folder();
        folder->select_name("alpha.txt");
        SUBCASE("single selected file") { REQUIRE(f.press(XKB_KEY_v, "v")); }
        SUBCASE("empty deselected range") { REQUIRE(f.press(XKB_KEY_V, "V", {.shift = true})); }
        const auto chosen = folder->selected_names();
        REQUIRE(f.press(XKB_KEY_Escape));
        REQUIRE(f.press(XKB_KEY_j, "j"));
        CHECK(f.cursor() == "beta.txt");
        CHECK(folder->selected_names() == chosen);
        REQUIRE(f.press(XKB_KEY_Escape));
        CHECK(folder->selected_count() == 0);
        REQUIRE(f.press(XKB_KEY_j, "j"));
        CHECK(folder->selected_count() == 0);
    }
}

TEST_CASE("key controls: Yazi select all invert and clearing share persistent marks") {
    for (const auto mode : {Browser::Mode::columns, Browser::Mode::grid, Browser::Mode::details}) {
        Fixture f;
        core::Config config;
        config.keyboard.preset = "yazi";
        f.configure(config);
        f.browser.set_mode(mode);
        REQUIRE(f.settle());
        const auto folder = f.folder();
        folder->select_name("alpha.txt");
        REQUIRE(f.press(XKB_KEY_a, "", {.ctrl = true}));
        CHECK(folder->selected_count() == 4);
        REQUIRE(f.press(XKB_KEY_j, "j"));
        CHECK(folder->selected_count() == 4);
        REQUIRE(f.press(XKB_KEY_r, "", {.ctrl = true}));
        CHECK(folder->selected_count() == 0);
        REQUIRE(f.press(XKB_KEY_j, "j"));
        CHECK(folder->selected_count() == 0);
        REQUIRE(f.press(XKB_KEY_r, "", {.ctrl = true}));
        CHECK(folder->selected_count() == 4);
        REQUIRE(f.press(XKB_KEY_Escape));
        CHECK(folder->selected_count() == 0);
        REQUIRE(f.press(XKB_KEY_k, "k"));
        CHECK(folder->selected_count() == 0);
        REQUIRE(f.press(XKB_KEY_space, " "));
        CHECK(folder->selected_names() == std::vector<std::string>{"beta.txt"});
    }
}

TEST_CASE("key controls: chains execute in order and stop when their input owner changes") {
    Fixture f;
    REQUIRE(f.settle());
    core::Config config;
    add_binding(
        config, "ordered", {"F12"},
        {"chain",
         {},
         {{"select_all", {{"persistent", true}}},
          {"invert_selection", {{"persistent", true}}},
          {"move", {{"direction", std::string{"next"}}, {"selection", std::string{"keep"}}}},
          {"toggle_selection", {{"persistent", true}}}}});
    f.configure(config);
    f.folder()->select_name("alpha.txt");
    REQUIRE(f.press(XKB_KEY_F12));
    CHECK(f.cursor() == "beta.txt");
    CHECK(f.folder()->selected_names() == std::vector<std::string>{"beta.txt"});
    config.bindings[0].invocation.steps = {{"rename", {}}, {"select_all", {}}};
    f.configure(config);
    REQUIRE(f.press(XKB_KEY_F12));
    CHECK(f.browser.name_editor().active());
    CHECK(f.folder()->selected_count() == 1);
    REQUIRE(f.press(XKB_KEY_Escape));
    config.bindings[0].invocation.steps = {{"go_to", {{"path", (f.root / "child").string()}}},
                                           {"new_file", {}}};
    f.configure(config);
    REQUIRE(f.press(XKB_KEY_F12));
    REQUIRE(f.settle());
    CHECK(f.folder()->path() == f.root / "child");
    CHECK_FALSE(f.browser.name_editor().active());
}

TEST_CASE("key controls: Yazi history sorting and tab sequences execute their advertised actions") {
    Fixture f;
    core::Config config;
    config.keyboard.preset = "yazi";
    f.configure(config);
    REQUIRE(f.settle());
    f.folder()->select_name("child");
    REQUIRE(f.press(XKB_KEY_l, "l"));
    REQUIRE(f.settle());
    REQUIRE(f.press(XKB_KEY_H, "H", {.shift = true}));
    REQUIRE(f.settle());
    CHECK(f.folder()->path() == f.root);
    REQUIRE(f.press(XKB_KEY_L, "L", {.shift = true}));
    REQUIRE(f.settle());
    CHECK(f.folder()->path() == f.root / "child");
    REQUIRE(f.press(XKB_KEY_h, "h"));
    REQUIRE(f.settle());
    REQUIRE(f.press(XKB_KEY_comma, ","));
    REQUIRE(f.press(XKB_KEY_S, "S", {.shift = true}));
    CHECK(f.folder()->order().key == fs::SortKey::size);
    CHECK(f.folder()->order().descending);
    REQUIRE(f.press(XKB_KEY_t, "t"));
    CHECK(f.browser.tab_count() == 1);
    REQUIRE(f.press(XKB_KEY_t, "t"));
    REQUIRE(f.settle());
    CHECK(f.browser.tab_count() == 2);
    REQUIRE(f.press(XKB_KEY_1, "1"));
    CHECK(f.browser.active_tab() == 0);
    REQUIRE(f.press(XKB_KEY_c, "", {.ctrl = true}));
    CHECK(f.browser.tab_count() == 1);
}

TEST_CASE("key controls: Yazi copy-value sequences and yank cancellation use the clipboard") {
    Fixture f;
    core::Config config;
    config.keyboard.preset = "yazi";
    f.configure(config);
    REQUIRE(f.settle());
    std::vector<views::SystemClipboard::Format> offered;
    bool cleared = false;
    f.browser.set_system_clipboard({.offer = [&](auto formats) { offered = std::move(formats); },
                                    .clear = [&] { cleared = true; },
                                    .owned = [] { return true; },
                                    .generation = {},
                                    .types = {},
                                    .read = {}});
    f.folder()->select_name("alpha.txt");
    REQUIRE(f.press(XKB_KEY_c, "c"));
    REQUIRE(f.press(XKB_KEY_f, "f"));
    REQUIRE_FALSE(offered.empty());
    CHECK(offered.front().second == "alpha.txt");
    REQUIRE(f.press(XKB_KEY_c, "c"));
    REQUIRE(f.press(XKB_KEY_n, "n"));
    CHECK(offered.front().second == "alpha");
    REQUIRE(f.press(XKB_KEY_c, "c"));
    REQUIRE(f.press(XKB_KEY_c, "c"));
    CHECK(offered.front().second == (f.root / "alpha.txt").string());
    REQUIRE(f.press(XKB_KEY_y, "y"));
    REQUIRE(f.press(XKB_KEY_Y, "Y", {.shift = true}));
    CHECK(cleared);
}

TEST_CASE("key controls: Yazi copy path uses the unmarked collection cursor's original path") {
    Fixture f;
    core::Config config;
    config.keyboard.preset = "yazi";
    f.configure(config);
    REQUIRE(f.settle());
    f.browser.set_mode(Browser::Mode::grid);
    auto folder =
        std::make_shared<views::Folder>(f.loop, f.pool, f.watcher, fs::MimeDatabase::load(), [] {});
    folder->replace_collection({fs::Entry{.name = "alpha.txt",
                                          .kind = fs::EntryKind::file,
                                          .identity = "result:1",
                                          .location = f.root / "alpha.txt"}},
                               "Results", 1);
    f.browser.grid().show(folder);
    folder->set_cursor(0, views::SelectMode::replace);
    folder->clear_marks();
    REQUIRE(folder->selected_names().empty());
    std::vector<views::SystemClipboard::Format> offered;
    views::SystemClipboard clipboard{};
    clipboard.offer = [&](auto formats) { offered = std::move(formats); };
    f.browser.set_system_clipboard(std::move(clipboard));
    REQUIRE(f.press(XKB_KEY_c, "c"));
    REQUIRE(f.press(XKB_KEY_c, "c"));
    REQUIRE_FALSE(offered.empty());
    CHECK(offered.front().second == (f.root / "alpha.txt").string());
}

TEST_CASE("key controls: Yazi link bindings create the requested link type") {
    Fixture f;
    core::Config config;
    config.keyboard.preset = "yazi";
    f.configure(config);
    REQUIRE(f.settle());
    f.folder()->select_name("alpha.txt");
    REQUIRE(f.press(XKB_KEY_y, "y"));
    f.browser.open(f.root / "child");
    REQUIRE(f.settle());
    std::string kind;
    SUBCASE("absolute") {
        kind = "absolute";
        REQUIRE(f.press(XKB_KEY_minus, "-"));
    }
    SUBCASE("relative") {
        kind = "relative";
        REQUIRE(f.press(XKB_KEY_underscore, "_", {.shift = true}));
    }
    SUBCASE("hard") {
        kind = "hard";
        REQUIRE(f.press(XKB_KEY_minus, "", {.ctrl = true}));
    }
    REQUIRE(f.settle());
    const auto link = f.root / "child" / "alpha.txt";
    REQUIRE(std::filesystem::exists(link));
    CHECK(std::filesystem::equivalent(link, f.root / "alpha.txt"));
    CHECK(std::filesystem::is_symlink(link) == (kind != "hard"));
    if (kind == "relative")
        CHECK(std::filesystem::read_symlink(link) == "../alpha.txt");
    if (kind == "absolute")
        CHECK(std::filesystem::read_symlink(link) == f.root / "alpha.txt");
}

TEST_CASE("key controls: clipboard colours follow copy and cut in every view and preset") {
    ui::Offscreen gl{800, 600};
    ui::FontSystem fonts;
    ui::Renderer renderer{fonts};
    ui::IconSet icons{fonts};
    theme::Palette palette;
    SUBCASE("default dark palette") {}
    SUBCASE("generated light palette") { palette = theme::desktop_palette({}); }
    for (const auto preset : {"desktop", "yazi"}) {
        for (const auto mode :
             {Browser::Mode::columns, Browser::Mode::grid, Browser::Mode::details}) {
            CAPTURE(preset);
            CAPTURE(static_cast<int>(mode));
            Fixture f;
            core::Config config;
            config.keyboard.preset = preset;
            f.configure(config);
            f.browser.set_mode(mode);
            REQUIRE(f.settle());
            const auto folder = f.folder();
            folder->select_all();
            const auto selected = folder->selected_names();
            REQUIRE(selected.size() > 1);
            const bool yazi = std::string_view{preset} == "yazi";
            const auto draw_count = [&](ui::Color colour) {
                renderer.begin_frame(800, 600, 1, palette.surface);
                f.browser.draw(renderer, {0, 0, 800, 600}, palette, icons, Browser::Clock::now());
                renderer.end_frame();
                std::vector<unsigned char> pixels(800 * 600 * 4);
                glReadPixels(0, 0, 800, 600, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
                std::size_t count = 0;
                for (std::size_t i = 0; i < pixels.size(); i += 4) {
                    if (std::abs(static_cast<float>(pixels[i]) - colour.r * 255) < 2 &&
                        std::abs(static_cast<float>(pixels[i + 1]) - colour.g * 255) < 2 &&
                        std::abs(static_cast<float>(pixels[i + 2]) - colour.b * 255) < 2)
                        ++count;
                }
                return count;
            };
            const auto before_copy = draw_count(palette.tertiary);
            REQUIRE(f.press(yazi ? XKB_KEY_y : XKB_KEY_c, yazi ? "y" : "", {.ctrl = !yazi}));
            CHECK(folder->selected_names() == selected);
            CHECK(draw_count(palette.tertiary) > before_copy + 1000);
            for (const auto& entry : folder->entries())
                CHECK(f.browser.clipboard_marks().operation(folder->path(), entry) ==
                      views::ClipboardOperation::copy);

            const auto before_cut = draw_count(palette.error);
            REQUIRE(f.press(XKB_KEY_x, yazi ? "x" : "", {.ctrl = !yazi}));
            CHECK(draw_count(palette.error) > before_cut + 1000);
            CHECK(folder->selected_names() == selected);
            for (const auto& entry : folder->entries())
                CHECK(f.browser.clipboard_marks().operation(folder->path(), entry) ==
                      views::ClipboardOperation::cut);

            folder->select_name("alpha.txt");
            CHECK(draw_count(palette.error_container) > 1000);
            // The marks are clipboard state, not selection or view state.
            f.browser.open(f.root / "child");
            REQUIRE(f.settle());
            f.browser.open(f.root);
            REQUIRE(f.settle());
            for (const auto& entry : f.folder()->entries())
                CHECK(f.browser.clipboard_marks().operation(f.root, entry) ==
                      views::ClipboardOperation::cut);
            REQUIRE(f.press(XKB_KEY_Escape));
            CHECK(f.browser.clipboard_marks().empty());
            CHECK(draw_count(palette.error) <= before_cut);

            f.folder()->select_all();
            REQUIRE(f.press(yazi ? XKB_KEY_y : XKB_KEY_c, yazi ? "y" : "", {.ctrl = !yazi}));
            REQUIRE_FALSE(f.browser.clipboard_marks().empty());
            if (yazi)
                REQUIRE(f.press(XKB_KEY_Y, "Y", {.shift = true}));
            else
                REQUIRE(f.press(XKB_KEY_Escape));
            CHECK(f.browser.clipboard_marks().empty());
        }
    }
}

TEST_CASE("key controls: copying or cutting finishes a visual range and retains its result") {
    bool deselect = false;
    SUBCASE("visual selection") {}
    SUBCASE("visual deselection") { deselect = true; }
    for (const auto preset : {"desktop", "yazi"}) {
        for (const auto mode :
             {Browser::Mode::columns, Browser::Mode::grid, Browser::Mode::details}) {
            for (const bool cut : {false, true}) {
                CAPTURE(preset);
                CAPTURE(static_cast<int>(mode));
                CAPTURE(cut);
                Fixture f;
                core::Config config;
                config.keyboard.preset = preset;
                add_binding(config, "test-visual", {"F12"},
                            {deselect ? "visual_deselect" : "visual_select", {}});
                f.configure(config);
                f.browser.set_mode(mode);
                REQUIRE(f.settle());
                const auto folder = f.folder();
                folder->select_name("alpha.txt");
                if (deselect)
                    folder->select_all();
                REQUIRE(f.press(XKB_KEY_F12));
                REQUIRE(folder->visual_active());
                folder->set_cursor(2, views::SelectMode::keep);
                REQUIRE(f.cursor() == "beta.txt");
                const auto selected = folder->selected_names();
                REQUIRE(selected.size() == 2);
                const bool yazi = std::string_view{preset} == "yazi";
                const auto take = [&] {
                    return f.press(cut ? XKB_KEY_x : (yazi ? XKB_KEY_y : XKB_KEY_c),
                                   yazi ? (cut ? "x" : "y") : "", {.ctrl = !yazi});
                };
                REQUIRE(take());
                CHECK_FALSE(folder->visual_active());
                CHECK(folder->selected_names() == selected);
                CHECK(f.browser.clipboard_marks().cut == cut);
                for (const auto& name : selected)
                    CHECK(f.browser.clipboard_marks().names.contains(name));
                // Repeating the operation outside visual mode must preserve the completed range.
                REQUIRE(take());
                REQUIRE(f.press(XKB_KEY_Up));
                CHECK(f.cursor() == "alpha.txt");
                CHECK(folder->selected_names() == selected);
                CHECK_FALSE(folder->visual_active());
            }
        }
    }
}
