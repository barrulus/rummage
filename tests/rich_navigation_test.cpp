#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <doctest/doctest.h>

#include "rummage/core/event_loop.hpp"
#include "rummage/core/worker_pool.hpp"
#include "rummage/fs/directory_watcher.hpp"
#include "rummage/fs/mime.hpp"
#include "rummage/theme/palette.hpp"
#include "rummage/ui/icons.hpp"
#include "rummage/ui/offscreen.hpp"
#include "rummage/ui/renderer.hpp"
#include "rummage/views/column_view.hpp"
#include "rummage/views/commands.hpp"
#include "rummage/views/details_view.hpp"
#include "rummage/views/folder.hpp"
#include "rummage/views/fuzzy.hpp"
#include "rummage/views/grid_view.hpp"
#include "rummage/views/sidebar.hpp"
#include "temp_dir.hpp"

namespace {
using namespace rummage;
using views::NavigationRequest;
using views::SelectMode;
using Target = NavigationRequest::Target;
using Direction = NavigationRequest::Direction;
using Amount = NavigationRequest::Amount;
using namespace std::chrono_literals;

struct Fixture {
    core::EventLoop loop;
    core::WorkerPool pool{loop, 1};
    fs::DirectoryWatcher watcher{loop};
    std::shared_ptr<const fs::MimeDatabase> mime{fs::MimeDatabase::load()};
    std::shared_ptr<views::Folder> folder{
        std::make_shared<views::Folder>(loop, pool, watcher, mime, [] {})};

    Fixture() { replace({"a", "b", "c", "d", "e", "f"}); }

    void replace(const std::vector<std::string>& names) {
        std::vector<fs::Entry> rows;
        for (const auto& name : names) {
            fs::Entry entry;
            entry.name = name;
            entry.kind = fs::EntryKind::file;
            entry.mime = mime->by_name(name).mime;
            rows.push_back(std::move(entry));
        }
        folder->replace_collection(std::move(rows), "Test", names.size());
    }

    bool settle(const std::function<bool()>& done) {
        bool okay = false;
        const auto poll = loop.add_timer(1ms, 1ms, [&] {
            if (done()) {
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
};
}  // namespace

TEST_CASE("rich navigation: visual reversal restores the stable selection baseline") {
    Fixture f;
    f.folder->set_cursor(5);
    f.folder->set_cursor(1, SelectMode::keep);
    REQUIRE(f.folder->begin_visual());
    f.folder->move_cursor(3);
    CHECK(f.folder->selected_names() == std::vector<std::string>{"b", "c", "d", "e", "f"});
    f.folder->move_cursor(-2);
    CHECK(f.folder->selected_names() == std::vector<std::string>{"b", "c", "f"});
    f.folder->move_cursor(-2);
    CHECK(f.folder->selected_names() == std::vector<std::string>{"a", "b", "f"});
    f.folder->collapse_selection();
    CHECK_FALSE(f.folder->visual_active());
    CHECK(f.folder->selected_names() == std::vector<std::string>{"a", "b", "f"});
    f.folder->collapse_selection();
    CHECK(f.folder->selected_names() == std::vector<std::string>{"a"});
}

TEST_CASE("rich navigation: visual deselection restores reversed ranges and survives updates") {
    Fixture f;
    f.folder->select_all();
    f.folder->set_cursor(1, SelectMode::keep);
    REQUIRE(f.folder->begin_visual(true));
    f.folder->move_cursor(3);
    CHECK(f.folder->selected_names() == std::vector<std::string>{"a", "f"});
    f.folder->move_cursor(-2);
    CHECK(f.folder->selected_names() == std::vector<std::string>{"a", "d", "e", "f"});
    f.replace({"a", "b", "c", "d", "f", "new"});
    CHECK(f.folder->visual_active());
    f.folder->move_cursor(-1);
    CHECK(f.folder->selected_names() == std::vector<std::string>{"a", "c", "d", "f"});
    f.replace({"a", "c", "d", "f"});
    CHECK_FALSE(f.folder->visual_active());
    CHECK(f.folder->selected_names() == std::vector<std::string>{"a", "c", "d", "f"});
}

TEST_CASE("rich navigation: sorting filtering and pointer gestures end visual mode") {
    Fixture f;
    f.folder->set_cursor(1);
    REQUIRE(f.folder->begin_visual());
    f.folder->move_cursor(2);
    f.folder->set_order({.descending = true});
    CHECK_FALSE(f.folder->visual_active());
    CHECK(f.folder->selected_count() == 3);
    REQUIRE(f.folder->begin_visual());
    f.folder->set_entry_filter({});
    CHECK_FALSE(f.folder->visual_active());
    REQUIRE(f.folder->begin_visual());
    f.folder->press(2, SelectMode::replace);
    CHECK_FALSE(f.folder->visual_active());
    f.replace({});
    CHECK_FALSE(f.folder->begin_visual());
}

TEST_CASE("rich navigation: find uses Unicode substrings and stable refreshed identities") {
    Fixture f;
    f.replace({"one-éClair.txt", "two-ÉCLAIR.png", "café", "東京.txt"});
    f.folder->set_cursor(2);
    f.folder->set_find_query("Écl");
    CHECK(f.folder->find_matches() == std::vector<std::size_t>{0, 1});
    REQUIRE(f.folder->find_next());
    CHECK(f.folder->cursor() == 0);
    REQUIRE(f.folder->find_next());
    CHECK(f.folder->cursor() == 1);
    REQUIRE(f.folder->find_next(true));
    CHECK(f.folder->cursor() == 0);
    REQUIRE(f.folder->find_next(true));
    CHECK(f.folder->cursor() == 1);
    f.replace({"café", "two-ÉCLAIR.png", "third-éclair"});
    CHECK(f.folder->cursor() == 1);
    CHECK(f.folder->find_matches() == std::vector<std::size_t>{1, 2});
    REQUIRE(f.folder->find_next());
    CHECK(f.folder->cursor() == 2);
    f.folder->set_find_query("nothing");
    CHECK_FALSE(f.folder->find_next());
    CHECK(f.folder->cursor() == 2);
    CHECK(views::filename_contains("prefix-Αθήνα", "αθ"));
    CHECK_FALSE(views::filename_contains("café", "cafe"));
    CHECK_FALSE(views::filename_contains("abc", "\xc0\xaf"));
    f.folder->set_find_query("");
    CHECK(f.folder->find_matches().empty());
}

TEST_CASE("rich navigation: catalogue validates typed arguments and explicit capabilities") {
    using core::CommandInvocation;
    CHECK(views::validate_invocation({"missing", {}}).size() == 1);
    CHECK_FALSE(views::validate_invocation({"copy", {{"unused", true}}}).empty());
    CHECK_FALSE(views::validate_invocation({"go_to", {{"path", std::string{"relative"}}}}).empty());
    CHECK(views::validate_invocation({"go_to", {{"path", std::string{"~/Downloads"}}}}).empty());
    CHECK_FALSE(views::validate_invocation({"select_tab", {{"index", std::int64_t{0}}}}).empty());
    CHECK_FALSE(views::validate_invocation(
                    {"sort", {{"key", std::string{"size"}}, {"descending", std::int64_t{1}}}})
                    .empty());
    const CommandInvocation move{"move",
                                 {{"direction", std::string{"up"}},
                                  {"amount", std::string{"half_page"}},
                                  {"selection", std::string{"extend"}},
                                  {"count", std::int64_t{2}}}};
    const auto request = views::navigation_request(move);
    REQUIRE(request.has_value());
    CHECK(request->direction == Direction::up);
    CHECK(request->amount == Amount::half_page);
    CHECK(request->selection == SelectMode::extend);
    CHECK(request->count == 2);
    CHECK_FALSE(views::command_allows_picker(views::Command::toggle_split));
    CHECK(views::command_allows_picker(views::Command::parent_folder));
    CHECK_FALSE(views::command_requires_panes(views::Command::go_to));
    CHECK(views::command_scrolls_preview(views::Command::scroll_preview_down));
    CHECK_FALSE(views::command_repeats(views::Command::trash));
}

TEST_CASE("rich navigation: viewport targets exclude partial rows and tolerate tiny layouts") {
    CHECK(views::viewport_row(Target::viewport_top, 5, 100, 20, 100) == 1);
    CHECK(views::viewport_row(Target::viewport_middle, 5, 100, 20, 100) == 2);
    CHECK(views::viewport_row(Target::viewport_bottom, 5, 100, 20, 100) == 4);
    CHECK(views::viewport_row(Target::viewport_bottom, 5, 1, 20, 100) == 0);
    CHECK(views::viewport_row(Target::viewport_top, 500, 100, 20, 0) == 0);
    CHECK(views::navigation_distance({.amount = Amount::half_page}, 5, 20) == 1);
    CHECK(views::navigation_distance(
              {.direction = Direction::up, .amount = Amount::half_page, .count = 3}, 120, 20) ==
          -9);
}

TEST_CASE(
    "rich navigation: each view applies half-page viewport and visual movement to real layout") {
    ui::Offscreen gl{640, 480};
    ui::FontSystem fonts;
    ui::Renderer renderer{fonts};
    ui::IconSet icons{fonts};
    for (int mode = 0; mode < 3; ++mode) {
        CAPTURE(mode);
        Fixture f;
        std::vector<std::string> names;
        for (int i = 0; i < 101; ++i)
            names.push_back("file" + std::to_string(i));
        f.replace(names);
        views::ColumnView columns{f.loop, f.pool, f.watcher, f.mime, [] {}, [](ui::CursorShape) {}};
        views::GridView grid{f.loop, f.pool, f.watcher, f.mime, [] {}, [](ui::CursorShape) {}};
        views::DetailsView details{f.loop, f.pool, f.watcher,
                                   f.mime, [] {},  [](ui::CursorShape) {}};
        if (mode == 0)
            columns.show(f.folder);
        if (mode == 1)
            grid.show(f.folder);
        if (mode == 2)
            details.show(f.folder);
        f.folder->set_cursor(0);
        renderer.begin_frame(640, 480, 1, {});
        if (mode == 0)
            columns.draw(renderer, {0, 0, 640, 480}, theme::Palette{}, icons,
                         views::ColumnView::Clock::now());
        if (mode == 1)
            grid.draw(renderer, {0, 0, 640, 480}, theme::Palette{}, icons,
                      views::GridView::Clock::now());
        if (mode == 2)
            details.draw(renderer, {0, 0, 640, 480}, theme::Palette{}, icons,
                         views::DetailsView::Clock::now());
        renderer.end_frame();
        const auto navigate = [&](const NavigationRequest& request) {
            return mode == 0   ? columns.navigate(request)
                   : mode == 1 ? grid.navigate(request)
                               : details.navigate(request);
        };
        REQUIRE(navigate({.amount = Amount::half_page}));
        REQUIRE(f.folder->cursor().has_value());
        const auto half = *f.folder->cursor();
        CHECK(half > 0);
        CHECK(half < 50);
        REQUIRE(navigate({.direction = Direction::up, .amount = Amount::half_page}));
        CHECK(f.folder->cursor() == 0);
        REQUIRE(navigate({.target = Target::viewport_bottom}));
        const auto bottom = *f.folder->cursor();
        CHECK(bottom >= half);
        REQUIRE(navigate({.target = Target::viewport_middle}));
        CHECK(*f.folder->cursor() <= bottom);
        REQUIRE(navigate({.target = Target::viewport_top}));
        CHECK(f.folder->cursor() == 0);
        REQUIRE(f.folder->begin_visual());
        REQUIRE(navigate({.amount = Amount::half_page}));
        CHECK(f.folder->selected_count() == half + 1);
        REQUIRE(navigate({.direction = Direction::up, .amount = Amount::half_page}));
        CHECK(f.folder->selected_count() == 1);
        f.folder->end_visual();
        REQUIRE(navigate({.target = Target::last}));
        CHECK(f.folder->cursor() == 100);  // Grid's last row is deliberately incomplete.
        f.replace({});
        REQUIRE(navigate({.amount = Amount::half_page}));
        REQUIRE(navigate({.target = Target::viewport_bottom}));
        CHECK_FALSE(f.folder->cursor().has_value());
        CHECK(f.folder->selected_count() == 0);
    }
}

TEST_CASE("rich navigation: Details find traverses expanded children without spanning selections") {
    test::TempDir directory;
    std::filesystem::create_directories(directory.path / "folder");
    std::ofstream{directory.path / "folder" / "inside-match.txt"} << "x";
    std::ofstream{directory.path / "outside-match.txt"} << "x";
    Fixture f;
    views::DetailsView details{f.loop, f.pool, f.watcher, f.mime, [] {}, [](ui::CursorShape) {}};
    details.open(directory.path);
    REQUIRE(f.settle([&] { return !details.loading(); }));
    details.folder()->set_cursor(0);
    REQUIRE(details.navigate({.direction = Direction::right}));
    REQUIRE(f.settle([&] { return !details.loading(); }));
    CHECK(details.find_match_count("MATCH") == 2);
    REQUIRE(details.folder()->begin_visual());
    REQUIRE(details.find_next("match"));
    CHECK(details.folder()->path() == directory.path / "folder");
    CHECK(details.folder()->cursor_entry()->name == "inside-match.txt");
    CHECK_FALSE(details.root_folder()->visual_active());
    CHECK(details.root_folder()->selected_count() == 0);
    REQUIRE(details.find_next("match"));
    CHECK(details.folder() == details.root_folder());
    CHECK(details.folder()->cursor_entry()->name == "outside-match.txt");
    REQUIRE(details.find_next("match", true));
    CHECK(details.folder()->cursor_entry()->name == "inside-match.txt");
}

TEST_CASE("rich navigation: watched anchor removal and filtering recompute visible find matches") {
    test::TempDir directory;
    for (const auto name : {"a-match.txt", "b-match.txt", "c-other.txt", ".hidden-match.txt"})
        std::ofstream{directory.path / name} << "x";
    Fixture f;
    f.folder = std::make_shared<views::Folder>(
        f.loop, f.pool, f.watcher, f.mime, directory.path, [] {}, false);
    REQUIRE(f.settle([&] { return !f.folder->loading(); }));
    f.folder->set_find_query("MATCH");
    CHECK(f.folder->find_matches().size() == 2);
    f.folder->select_name("b-match.txt");
    REQUIRE(f.folder->begin_visual());
    f.folder->move_cursor(1);
    std::filesystem::remove(directory.path / "b-match.txt");
    REQUIRE(f.settle([&] {
        return std::ranges::none_of(f.folder->entries(),
                                    [](const auto& entry) { return entry.name == "b-match.txt"; });
    }));
    CHECK_FALSE(f.folder->visual_active());
    CHECK(f.folder->find_matches().size() == 1);
    CHECK(f.folder->selected_names() == std::vector<std::string>{"c-other.txt"});
    f.folder->set_show_hidden(true);
    CHECK(f.folder->find_matches().size() == 2);
    REQUIRE(f.folder->begin_visual());
    f.folder->set_entry_filter([](const fs::Entry& entry) { return !entry.hidden(); });
    CHECK_FALSE(f.folder->visual_active());
    CHECK(f.folder->find_matches().size() == 1);
    f.folder->set_order({.descending = true});
    REQUIRE(f.folder->find_next());
    CHECK(f.folder->cursor_entry()->name == "a-match.txt");
}

TEST_CASE("rich navigation: sidebar geometry accounts for section headings and scaled rows") {
    ui::Offscreen gl{300, 200};
    ui::FontSystem fonts;
    ui::Renderer renderer{fonts};
    ui::IconSet icons{fonts};
    views::Sidebar sidebar{[] {}, [](ui::CursorShape) {}, [](const fs::Place&) {}};
    std::vector<fs::Place> places;
    for (int i = 0; i < 20; ++i)
        places.push_back({.label = "Place " + std::to_string(i),
                          .path = "/tmp/place" + std::to_string(i),
                          .icon = "folder"});
    sidebar.set_places(std::move(places));
    sidebar.set_focused(true);
    const auto draw = [&] {
        renderer.begin_frame(300, 200, 1, {});
        sidebar.draw(renderer, {0, 0, 300, 200}, theme::Palette{}, icons, {},
                     views::Sidebar::Clock::now());
        renderer.end_frame();
    };
    draw();
    REQUIRE(sidebar.navigate({.target = Target::first}));
    REQUIRE(sidebar.navigate({.amount = Amount::half_page, .count = 2}));
    CHECK(sidebar.cursor() == 6);
    REQUIRE(sidebar.navigate({.target = Target::viewport_bottom}));
    CHECK(sidebar.cursor() == 4);
    REQUIRE(sidebar.navigate({.target = Target::viewport_middle}));
    CHECK(sidebar.cursor() == 2);
    REQUIRE(sidebar.navigate({.target = Target::viewport_top}));
    CHECK(sidebar.cursor() == 0);
    sidebar.set_list_size(4);
    draw();
    REQUIRE(sidebar.navigate({.amount = Amount::half_page}));
    CHECK(sidebar.cursor() == 1);
    REQUIRE(sidebar.navigate({.target = Target::viewport_bottom}));
    CHECK(sidebar.cursor() == 1);
}
