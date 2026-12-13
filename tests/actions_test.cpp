#include "rummage/core/actions.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <future>
#include <iterator>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "rummage/core/config.hpp"
#include "rummage/formats/image/load.hpp"
#include "rummage/picture/png.hpp"
#include "rummage/platform/action_handoff.hpp"
#include "rummage/platform/metadata_cleaner.hpp"
#include "temp_dir.hpp"

using namespace std::chrono_literals;
using rummage::core::Action;
using rummage::core::action_arguments;
using rummage::core::action_matches;
using rummage::core::action_registry;
using rummage::core::ActionContext;

TEST_CASE("actions: arguments preserve filename bytes and selection boundaries") {
    Action action{.id = "convert",
                  .label = "Convert",
                  .argv = {"tool", "{files}", "{directory}"},
                  .mime = {"image/*"},
                  .selection = Action::Selection::many};
    ActionContext context{.directory = "/photos",
                          .targets = {{"/photos/a b.png", "image/png"},
                                      {"/photos/$(touch bad);'\n.png", "image/png"}}};
    REQUIRE(action_matches(action, context));
    CHECK(action_arguments(action, context) ==
          std::vector<std::string>{"tool", "/photos/a b.png", "/photos/$(touch bad);'\n.png",
                                   "/photos"});
    context.targets.push_back({"/photos/readme", "text/plain"});
    CHECK_FALSE(action_matches(action, context));
    CHECK(action_arguments(action, context).empty());
    context.targets.clear();
    CHECK_FALSE(action_matches(action, context));
    action.selection = Action::Selection::background;
    action.argv = {"tool", "{directory}"};
    action.mime = {"inode/directory"};
    CHECK(action_matches(action, context));
    context.trash = true;
    CHECK_FALSE(action_matches(action, context));
}

TEST_CASE("actions: copy name requires targets and remains available in Trash") {
    const auto actions = action_registry();
    const auto name = std::ranges::find(actions, "copy_name", &Action::id);
    REQUIRE(name != actions.end());
    CHECK(name->kind == Action::Kind::copy_name);
    CHECK(name->placement == Action::Placement::menu);
    ActionContext context{.directory = "/tmp", .targets = {}};
    CHECK_FALSE(action_matches(*name, context));
    context.targets = {{"/tmp/Photo.ORF", "image/x-dcraw"}, {"/tmp/sub", "inode/directory"}};
    CHECK(action_matches(*name, context));
    context.trash = true;
    CHECK(action_matches(*name, context));
    CHECK_FALSE(action_matches(actions.front(), context));
    auto replacement = *name;
    replacement.label = "Wrong";
    replacement.enabled = false;
    const auto registry = action_registry(std::vector{replacement});
    CHECK(registry[1].label == "Copy Name");
    CHECK(registry[1].enabled);
}

TEST_CASE("actions: bundled extraction requires only supported archive types") {
    const auto actions = action_registry();
    REQUIRE(actions.size() == 5);
    ActionContext context{.directory = "/tmp", .targets = {{"/tmp/a.zip", "application/zip"}}};
    CHECK(action_matches(actions[2], context));
    CHECK(actions[2].kind == Action::Kind::extract_here);
    CHECK(actions[3].kind == Action::Kind::extract_to);
    context.targets.push_back({"/tmp/b", "inode/directory"});
    CHECK_FALSE(action_matches(actions[2], context));
    CHECK(action_matches(actions[0], context));
    auto replacement = actions[2];
    replacement.enabled = false;
    CHECK_FALSE(action_matches(action_registry(std::vector{replacement})[2], context));
}

TEST_CASE("actions: bzip2 tar canonical MIME and legacy alias both expose extraction") {
    for (const auto* mime :
         {"application/x-bzip2-compressed-tar", "application/x-bzip-compressed-tar"}) {
        for (const auto* name : {"archive.tar.bz2", "archive.tbz2"}) {
            const ActionContext context{.directory = "/tmp", .targets = {{name, mime}}};
            CHECK(action_matches(action_registry()[2], context));
            CHECK(action_matches(action_registry()[3], context));
        }
    }
}

TEST_CASE("actions: config validates the entire action set") {
    const std::string valid = R"(
[[actions]]
id = "upscale"
label = "Upscale Image"
argv = ["upscaler", "{file}"]
mime = ["image/*"]
selection = "one"
execution = "handoff"
[keybindings]
"action:upscale" = "Ctrl+Alt+u"
)";
    const auto result = rummage::core::parse_config(valid, "actions.toml");
    REQUIRE(result.problems.empty());
    REQUIRE(result.config.actions.size() == 1);
    CHECK(result.config.actions.front().placement == Action::Placement::actions);
    CHECK(result.config.keybindings.at("action:upscale") == "Ctrl+Alt+u");
    for (const auto* invalid :
         {"actions = 1", "[[actions]]\nid = 'incomplete'",
          "[[actions]]\nid='bad'\nlabel='Bad'\nargv=['tool','{unknown}']",
          "[[actions]]\nid='bad'\nlabel='Bad'\nargv=['tool','prefix{files}']",
          "[[actions]]\nid='bad'\nlabel='Bad'\nargv=['tool','{file}']\nselection='many'",
          "[[actions]]\nid='bad'\nlabel='Bad'\nargv=['tool','{files}']\nselection='background'",
          "[[actions]]\nid='bad'\nlabel='Bad'\nargv=['tool']\nexecution='job'",
          "[[actions]]\nid='bad'\nlabel='Bad'\nargv=['tool']\nplacement='toolbar'",
          "[[actions]]\nid='bad'\nlabel='Bad'\nargv=['tool']\nplacement=true",
          "[[actions]]\nid='bad'\nlabel='Bad'\nargv=['tool']\nconfirm=true",
          "[[actions]]\nid='copy_location'\nlabel='Bad'\nargv=['tool']",
          "[[actions]]\nid='copy_name'\nlabel='Bad'\nargv=['tool']",
          "[[actions]]\nid='bad'\nlabel='Bad'\nargv=['tool',7]",
          "[[actions]]\nid='bad'\nlabel='Bad'\nargv=['tool']\nmime=['*/*']"}) {
        CAPTURE(invalid);
        const auto bad = rummage::core::parse_config(invalid, "actions.toml");
        CHECK_FALSE(bad.problems.empty());
        CHECK_FALSE(bad.actions_valid);
        CHECK(bad.config.actions.empty());
    }
    const auto preset = rummage::core::parse_config(
        "[[actions]]\nid='extract_here'\nenabled=false\n"
        "[[actions]]\nid='extract_to'\nargv=['other-archiver','{files}']",
        "actions.toml");
    REQUIRE(preset.problems.empty());
    const auto registry = action_registry(preset.config.actions);
    CHECK_FALSE(registry[2].enabled);
    CHECK(registry[3].label == "Extract To…");
    CHECK(registry[3].argv == std::vector<std::string>{"other-archiver", "{files}"});
    CHECK(registry[3].selection == Action::Selection::many);
    CHECK(registry[3].placement == Action::Placement::menu);
    const auto duplicate = rummage::core::parse_config(
        valid + "\n[[actions]]\nid='upscale'\nlabel='Again'\nargv=['tool']", "actions.toml");
    CHECK_FALSE(duplicate.actions_valid);
    CHECK(duplicate.config.actions.empty());
}

TEST_CASE("actions: config supports menu placement and explicit submenu placement") {
    const auto result = rummage::core::parse_config(R"(
[[actions]]
id = "compress"
label = "Compress…"
argv = ["file-roller", "--add", "{files}"]
selection = "many"
placement = "menu"
[[actions]]
id = "goblin"
label = "Consult the File Goblin"
argv = ["notify-send", "Quack"]
placement = "actions"
[[actions]]
id = "extract_here"
placement = "actions"
)",
                                                    "actions.toml");
    REQUIRE(result.problems.empty());
    REQUIRE(result.config.actions.size() == 3);
    CHECK(result.config.actions[0].placement == Action::Placement::menu);
    CHECK(result.config.actions[1].placement == Action::Placement::actions);
    const auto registry = action_registry(result.config.actions);
    CHECK(registry[0].placement == Action::Placement::menu);
    CHECK(registry[2].placement == Action::Placement::actions);
    CHECK(registry[3].placement == Action::Placement::menu);
}

TEST_CASE("actions: handoff passes arguments and cwd literally and reports failures") {
    rummage::test::TempDir dir;
    rummage::core::EventLoop loop;
    std::vector<std::string> errors;
    rummage::platform::ActionHandoff handoff{loop,
                                             rummage::platform::Environment::from_environment(),
                                             [&](std::string text, bool error) {
                                                 if (error) {
                                                     errors.push_back(std::move(text));
                                                     loop.quit(0);
                                                 }
                                             }};
    Action action{.id = "record",
                  .label = "Record",
                  .argv = {"sh", "-c", "printf '%s\\0' \"$PWD\" \"$@\" > arguments; exit 7",
                           "rummage-test", "{files}"},
                  .mime = {},
                  .selection = Action::Selection::many};
    const std::string tricky = (dir.path / "a b;'$(touch BAD)\n.png").string();
    const ActionContext context{.directory = dir.path, .targets = {{tricky, "image/png"}}};
    handoff.run(action, context);
    const auto timeout = loop.add_timer(5s, 0ms, [&] { loop.quit(1); });
    REQUIRE(loop.run() == 0);
    loop.remove(timeout);
    REQUIRE(errors.size() == 1);
    CHECK(errors.front().find("status 7") != std::string::npos);
    std::ifstream input{dir.path / "arguments", std::ios::binary};
    const std::string bytes{std::istreambuf_iterator<char>{input},
                            std::istreambuf_iterator<char>{}};
    CHECK(bytes == dir.path.string() + '\0' + tricky + '\0');
    CHECK_FALSE(std::filesystem::exists(dir.path / "BAD"));
    action.argv = {"rummage-nonexistent-action-program", "{files}"};
    handoff.run(action, context);
    REQUIRE(errors.size() == 2);
    CHECK(errors.back().find("not installed") != std::string::npos);
}

TEST_CASE("actions: pending activation cannot use a destroyed handoff") {
    rummage::core::EventLoop loop;
    std::function<void(std::string)> pending;
    unsigned reports = 0;
    {
        rummage::platform::ActionHandoff handoff{
            loop, rummage::platform::Environment::from_environment(),
            [&](std::string, bool) { ++reports; }, [&](auto done) { pending = std::move(done); }};
        const Action action{.id = "noop",
                            .label = "Noop",
                            .argv = {"sh", "-c", "exit 0"},
                            .mime = {},
                            .selection = Action::Selection::background};
        handoff.run(action, {.directory = "/tmp", .targets = {}});
    }
    REQUIRE(pending);
    pending("token");
    CHECK(reports == 0);
}

TEST_CASE("actions: destination picker config and literal argument expansion") {
    const auto result = rummage::core::parse_config(R"(
[[actions]]
id = "compress"
label = "Compress to ZIP…"
argv = ["7z", "a", "-tzip", "{destination}", "--", "{files}"]
selection = "many"
destination = "file"
destination_name = "Archive.zip"
[[actions]]
id = "copy-to"
label = "Copy To…"
argv = ["cp", "--", "{files}", "{destination}"]
selection = "many"
destination = "directory"
)",
                                                    "picker-actions.toml");
    REQUIRE(result.problems.empty());
    REQUIRE(result.config.actions.size() == 2);
    const auto& save = result.config.actions[0];
    CHECK(save.destination == Action::Destination::file);
    CHECK(save.destination_name == "Archive.zip");
    CHECK(result.config.actions[1].destination == Action::Destination::directory);
    ActionContext context{.directory = "/tmp",
                          .targets = {{"/tmp/a b", "text/plain"}, {"/tmp/@list", "text/plain"}}};
    CHECK(action_matches(save, context));
    CHECK(action_arguments(save, context).empty());  // no program launch before a choice
    const std::string chosen = "/tmp/quote'\n$(touch BAD).zip";
    CHECK(action_arguments(save, context, chosen) ==
          std::vector<std::string>{"7z", "a", "-tzip", chosen, "--", "/tmp/a b", "/tmp/@list"});
    for (const auto* fields : {
             "argv=['tool','{destination}']",
             "argv=['tool']\ndestination='file'",
             "argv=['tool','{destination}']\ndestination='open'",
             "argv=['tool','{destination}']\ndestination=true",
             "argv=['tool','{destination}']\ndestination='none'",
             "argv=['tool','--output={destination}']\ndestination='file'",
             "argv=['{destination}']\ndestination='file'",
             "argv=['tool']\ndestination_name='out.zip'",
             "argv=['tool','{destination}']\ndestination='directory'\ndestination_name='out.zip'",
             "argv=['tool','{destination}']\ndestination='file'\ndestination_name='../out.zip'",
             "argv=['tool','{destination}']\ndestination='file'\ndestination_name='..'",
             "argv=['tool','{destination}']\ndestination='file'\ndestination_name=123",
         }) {
        CAPTURE(std::string{fields});
        const auto invalid = rummage::core::parse_config(
            "[[actions]]\nid='bad'\nlabel='Bad'\n" + std::string{fields}, "actions.toml");
        CHECK_FALSE(invalid.actions_valid);
        CHECK_FALSE(invalid.problems.empty());
    }
    CHECK_FALSE(rummage::core::parse_config(
                    "[[actions]]\nid='extract_here'\ndestination='directory'", "actions.toml")
                    .actions_valid);
}

TEST_CASE("actions: chosen destinations launch once with captured selection and cwd") {
    rummage::test::TempDir dir;
    rummage::core::EventLoop loop;
    using Handoff = rummage::platform::ActionHandoff;
    Handoff::DirectoryChosen pending;
    rummage::core::PickerRequest request;
    std::vector<std::string> errors;
    Handoff handoff{loop,
                    rummage::platform::Environment::from_environment(),
                    [&](std::string text, bool error) {
                        if (error) {
                            errors.push_back(std::move(text));
                            loop.quit(0);
                        }
                    },
                    {},
                    {},
                    [&](const auto& picker, auto chosen) {
                        request = picker;
                        pending = chosen;
                    }};
    Action action{.id = "record",
                  .label = "Save Output",
                  .argv = {"sh", "-c", "printf '%s\\0' \"$PWD\" \"$@\" > arguments; exit 7",
                           "rummage-test", "{destination}", "{files}"},
                  .mime = {},
                  .selection = Action::Selection::many,
                  .destination = Action::Destination::file,
                  .destination_name = "Archive.zip"};
    ActionContext context{
        .directory = dir.path,
        .targets = {{dir.path / "one file", "text/plain"}, {dir.path / "two files", "text/plain"}}};
    SUBCASE("save file") {}
    SUBCASE("choose directory") {
        action.destination = Action::Destination::directory;
        action.destination_name.clear();
    }
    handoff.run(action, context);
    REQUIRE(pending);
    CHECK_FALSE(std::filesystem::exists(dir.path / "arguments"));
    CHECK(request.folder == dir.path.string());
    CHECK(request.title == "Save Output");
    CHECK(request.name == action.destination_name);
    const bool directory = action.destination == Action::Destination::directory;
    CHECK(request.directory == directory);
    CHECK(request.mode == (directory ? rummage::core::PickerRequest::Mode::open
                                     : rummage::core::PickerRequest::Mode::save));
    const auto destination = dir.path / "chosen '\n$(touch BAD)";
    if (directory)
        std::filesystem::create_directory(destination);
    const auto original = context;
    context.directory = "/";
    context.targets.clear();  // navigation while the picker is open cannot change the action
    pending(destination);
    const auto timeout = loop.add_timer(5s, 0ms, [&] { loop.quit(1); });
    REQUIRE(loop.run() == 0);
    loop.remove(timeout);
    REQUIRE(errors.size() == 1);
    CHECK(errors.front().find("status 7") != std::string::npos);
    std::ifstream input{dir.path / "arguments", std::ios::binary};
    const std::string bytes{std::istreambuf_iterator<char>{input},
                            std::istreambuf_iterator<char>{}};
    CHECK(bytes == dir.path.string() + '\0' + destination.string() + '\0' +
                       original.targets[0].path.string() + '\0' +
                       original.targets[1].path.string() + '\0');
    CHECK_FALSE(std::filesystem::exists(dir.path / "BAD"));
    if (!directory)
        CHECK_FALSE(std::filesystem::exists(destination));  // picker creates no output
}

TEST_CASE("actions: cancellation invalid destinations and destroyed handoffs do not launch") {
    rummage::test::TempDir dir;
    rummage::core::EventLoop loop;
    using Handoff = rummage::platform::ActionHandoff;
    Handoff::DirectoryChosen pending;
    unsigned reports = 0;
    Action action{.id = "record",
                  .label = "Record",
                  .argv = {"sh", "-c", "touch launched", "rummage-test", "{destination}"},
                  .mime = {},
                  .selection = Action::Selection::background,
                  .destination = Action::Destination::file};
    {
        Handoff handoff{loop,
                        rummage::platform::Environment::from_environment(),
                        [&](std::string, bool) { ++reports; },
                        {},
                        {},
                        [&](const auto&, auto chosen) { pending = chosen; }};
        handoff.run(action, {.directory = dir.path, .targets = {}});
        REQUIRE(pending);
        SUBCASE("cancel") {
            pending(std::nullopt);
            CHECK(reports == 0);
        }
        SUBCASE("relative path") {
            pending("relative.zip");
            CHECK(reports == 1);
        }
        SUBCASE("missing parent") {
            pending(dir.path / "missing" / "out.zip");
            CHECK(reports == 1);
        }
        SUBCASE("wrong type") {
            pending(dir.path);
            CHECK(reports == 1);
        }
        SUBCASE("missing application") {
            pending = {};
            action.argv[0] = "rummage-nonexistent-program";
            handoff.run(action, {.directory = dir.path, .targets = {}});
            CHECK_FALSE(pending);
            CHECK(reports == 1);
        }
        SUBCASE("destroy while choosing") {}
    }
    const auto previous = reports;
    if (pending)
        pending(dir.path / "later.zip");
    CHECK(reports == previous);
    CHECK_FALSE(std::filesystem::exists(dir.path / "launched"));
}

TEST_CASE("actions: completion notification config is opt in and external only") {
    CHECK_FALSE(Action{}.notify_on_completion);
    for (const bool enabled : {false, true}) {
        const auto result = rummage::core::parse_config(
            "[[actions]]\nid='compress'\nlabel='Compress'\nargv=['7z']\nnotify_on_completion=" +
                std::string{enabled ? "true" : "false"},
            "notify.toml");
        REQUIRE(result.actions_valid);
        REQUIRE(result.config.actions.size() == 1);
        CHECK(result.config.actions[0].notify_on_completion == enabled);
    }
    for (const auto* value : {"'true'", "1", "[]"}) {
        const auto result = rummage::core::parse_config(
            "[[actions]]\nid='compress'\nlabel='Compress'\nargv=['7z']\nnotify_on_completion=" +
                std::string{value},
            "notify.toml");
        CHECK_FALSE(result.actions_valid);
    }
    CHECK_FALSE(rummage::core::parse_config(
                    "[[actions]]\nid='extract_to'\nnotify_on_completion=true", "notify.toml")
                    .actions_valid);
    CHECK(rummage::core::parse_config(
              "[[actions]]\nid='extract_to'\nargv=['tool','{files}']\nnotify_on_completion=true",
              "notify.toml")
              .actions_valid);
}

TEST_CASE("actions: completion notifications follow exit status and signals") {
    rummage::test::TempDir dir;
    rummage::core::EventLoop loop;
    Action action{.id = "complete",
                  .label = "Compress <test> & files",
                  .argv = {"sh", "-c", "printf complete > output; exit 0"},
                  .mime = {},
                  .selection = Action::Selection::background,
                  .notify_on_completion = true};
    bool failed = false;
    std::string expected = "Completed successfully";
    SUBCASE("success") {}
    SUBCASE("nonzero exit") {
        action.argv.back() = "exit 7";
        failed = true;
        expected = "Program exited with status 7";
    }
    SUBCASE("terminated by signal") {
        action.argv.back() = "kill -TERM $$";
        failed = true;
        expected = "Program stopped by signal 15";
    }
    SUBCASE("disabled keeps existing error reporting without notification") {
        action.notify_on_completion = false;
        action.argv.back() = "exit 7";
        failed = true;
        expected = "Program exited with status 7";
    }
    std::vector<std::pair<std::string, bool>> reports;
    std::vector<std::string> notifications;
    rummage::platform::ActionHandoff handoff{
        loop,
        rummage::platform::Environment::from_environment(),
        [&](std::string text, bool error) {
            reports.emplace_back(std::move(text), error);
            if (error && !action.notify_on_completion)
                loop.quit(0);
        },
        {},
        {},
        {},
        [&](const std::string& title, const std::string& body, bool error) {
            notifications.push_back(title);
            CHECK(body == expected);
            CHECK(error == failed);
            if (!failed)
                CHECK(std::filesystem::exists(dir.path / "output"));
            loop.quit(0);
        }};
    handoff.run(action, {.directory = dir.path, .targets = {}});
    CHECK(notifications.empty());
    const auto timeout = loop.add_timer(5s, 0ms, [&] { loop.quit(1); });
    REQUIRE(loop.run() == 0);
    loop.remove(timeout);
    REQUIRE(reports.size() == 2);
    CHECK(reports.back().first == action.label + ": " + expected);
    CHECK(reports.back().second == failed);
    if (action.notify_on_completion) {
        REQUIRE(notifications.size() == 1);
        CHECK(notifications.front() ==
              std::string{failed ? "Failed: " : "Completed: "} + action.label);
    } else
        CHECK(notifications.empty());
}

TEST_CASE("actions: cancelled picker and launch failures do not notify completion") {
    rummage::test::TempDir dir;
    rummage::core::EventLoop loop;
    using Handoff = rummage::platform::ActionHandoff;
    Handoff::DirectoryChosen pending;
    unsigned notifications = 0;
    unsigned errors = 0;
    Handoff handoff{loop,
                    rummage::platform::Environment::from_environment(),
                    [&](std::string, bool error) {
                        if (error)
                            ++errors;
                    },
                    {},
                    {},
                    [&](const auto&, auto chosen) { pending = chosen; },
                    [&](const auto&, const auto&, bool) { ++notifications; }};
    Action action{.id = "compress",
                  .label = "Compress",
                  .argv = {"sh", "-c", "exit 0", "test", "{destination}"},
                  .mime = {},
                  .selection = Action::Selection::background,
                  .destination = Action::Destination::file,
                  .notify_on_completion = true};
    SUBCASE("cancel") {
        handoff.run(action, {.directory = dir.path, .targets = {}});
        REQUIRE(pending);
        pending(std::nullopt);
        CHECK(errors == 0);
    }
    SUBCASE("missing executable") {
        action.argv.front() = "rummage-nonexistent-program";
        handoff.run(action, {.directory = dir.path, .targets = {}});
        CHECK_FALSE(pending);
        CHECK(errors == 1);
    }
    SUBCASE("spawn error") {
        action.destination = Action::Destination::none;
        action.argv = {"sh", "-c", "exit 0"};
        handoff.run(action, {.directory = dir.path / "missing", .targets = {}});
        CHECK(errors == 1);
    }
    CHECK(notifications == 0);
}

TEST_CASE("actions: native path chooser forwards open and save requests without creating files") {
    rummage::test::TempDir directory;
    rummage::core::EventLoop loop;
    using Handoff = rummage::platform::ActionHandoff;
    Handoff::DirectoryChosen pending;
    rummage::core::PickerRequest forwarded;
    Handoff handoff{loop,
                    rummage::platform::Environment::from_environment(),
                    [](std::string, bool) {},
                    {},
                    {},
                    [&](const auto& request, auto done) {
                        forwarded = request;
                        pending = std::move(done);
                    }};
    rummage::core::PickerRequest request;
    request.folder = directory.path.string();
    request.title = "Restore annotations";
    SUBCASE("open") {}
    SUBCASE("save") {
        request.mode = rummage::core::PickerRequest::Mode::save;
        request.title = "Export annotations";
        request.name = "Photo annotations.json";
    }
    bool completed = false;
    std::optional<std::filesystem::path> result;
    handoff.choose_path(request, [&](auto path) {
        result = std::move(path);
        completed = true;
    });
    REQUIRE(pending);
    CHECK(forwarded == request);
    CHECK_FALSE(completed);
    CHECK(std::filesystem::is_empty(directory.path));
    pending(std::nullopt);
    CHECK(completed);
    CHECK_FALSE(result);
    CHECK(std::filesystem::is_empty(directory.path));
}

TEST_CASE("actions: single path chooser refuses multi-selection before launching") {
    rummage::core::EventLoop loop;
    using Handoff = rummage::platform::ActionHandoff;
    bool launched = false;
    bool cancelled = false;
    Handoff handoff{
        loop, rummage::platform::Environment::from_environment(), [](std::string, bool) {}, {},
        {},   [&](const auto&, auto) { launched = true; }};
    rummage::core::PickerRequest request;
    request.multiple = true;
    handoff.choose_path(request, [&](auto path) { cancelled = !path; });
    CHECK_FALSE(launched);
    CHECK(cancelled);
}

TEST_CASE("metadata: action requires one file and mat2") {
    const auto actions = action_registry();
    const auto action = std::ranges::find(actions, "clean_metadata", &Action::id);
    REQUIRE(action != actions.end());
    ActionContext context{.directory = "/tmp", .targets = {{"/tmp/a.jpg", "image/jpeg"}}};
    CHECK(action_matches(*action, context));
    context.targets.push_back({"/tmp/b.jpg", "image/jpeg"});
    CHECK_FALSE(action_matches(*action, context));
    context.targets = {{"/tmp/folder", "inode/directory"}};
    CHECK_FALSE(action_matches(*action, context));
    context.targets = {{"/tmp/a.jpg", "image/jpeg"}};
    context.trash = true;
    CHECK_FALSE(action_matches(*action, context));
    const auto config = rummage::core::parse_config(
        "[[actions]]\nid='clean_metadata'\nenabled=false", "metadata.toml");
    REQUIRE(config.problems.empty());
    CHECK_FALSE(action_registry(config.config.actions).back().enabled);
    rummage::test::TempDir dir;
    rummage::core::EventLoop loop;
    auto environment = rummage::platform::Environment::from_environment();
    environment.path = dir.path.string();
    std::string error;
    rummage::platform::ActionHandoff handoff{loop, environment,
                                             [&](std::string message, bool failed) {
                                                 CHECK(failed);
                                                 error = std::move(message);
                                             }};
    context.trash = false;
    CHECK_FALSE(handoff.available(*action, context));
    handoff.run(*action, context);
    CHECK(error.find("Install mat2") != std::string::npos);
}

namespace {
std::filesystem::path metadata_tool(const rummage::test::TempDir& dir, std::string_view body) {
    const auto shell = rummage::platform::find_program(
        "sh", rummage::platform::Environment::from_environment().path);
    REQUIRE(shell);
    const auto program = dir.write("mat2", "#!" + shell->string() + "\n" + std::string{body});
    REQUIRE(chmod(program.c_str(), 0700) == 0);
    return program;
}

std::string metadata_read(const std::filesystem::path& file) {
    std::ifstream in{file};
    return {std::istreambuf_iterator<char>{in}, {}};
}

bool metadata_staging_exists(const std::filesystem::path& directory) {
    for (const auto& entry : std::filesystem::directory_iterator{directory})
        if (entry.path().filename().string().starts_with(".rummage-clean-"))
            return true;
    return false;
}
}  // namespace

TEST_CASE("metadata: private snapshot publishes without overwriting originals or copies") {
    rummage::test::TempDir dir;
    const auto source = dir.write("-photo $(touch bad);'\n.jpg", "original metadata");
    const auto existing = dir.write("-photo $(touch bad);'\n.cleaned.jpg", "existing");
    const auto link = dir.path / "-photo $(touch bad);'\n.cleaned-1.jpg";
    std::filesystem::create_symlink(source, link);
    const auto tool = metadata_tool(dir, R"(
[ "$1" = --unknown-members ] && [ "$2" = abort ] && [ "$3" = -- ] || exit 9
printf changed > "$4"
printf cleaned > "${4%/*}/input.cleaned.jpg"
)");
    const auto result = rummage::platform::create_metadata_copy(source, tool, {});
    REQUIRE(result.error.empty());
    CHECK(result.path == dir.path / "-photo $(touch bad);'\n.cleaned-2.jpg");
    CHECK(metadata_read(result.path) == "cleaned");
    CHECK(metadata_read(source) == "original metadata");
    CHECK(metadata_read(existing) == "existing");
    CHECK(std::filesystem::is_symlink(link));
    CHECK_FALSE(metadata_staging_exists(dir.path));
    struct stat info{};
    REQUIRE(stat(result.path.c_str(), &info) == 0);
    CHECK((info.st_mode & 0777) == 0600);
}

TEST_CASE("metadata: failures never publish partial output") {
    rummage::test::TempDir dir;
    auto source = dir.write("photo.jpg", "original metadata");
    std::string body = "printf partial > \"${4%/*}/input.cleaned.jpg\"; exit 1\n";
    SUBCASE("partial output and failure") {}
    SUBCASE("success without output") { body = "exit 0\n"; }
    SUBCASE("empty output") { body = ": > \"${4%/*}/input.cleaned.jpg\"\n"; }
    SUBCASE("unsupported format") { body = "printf 'Unsupported format'; exit 1\n"; }
    SUBCASE("directory") { source = dir.path; }
    SUBCASE("symlink") {
        std::filesystem::create_symlink(source, dir.path / "link.jpg");
        source = dir.path / "link.jpg";
    }
    SUBCASE("fifo") {
        source = dir.path / "pipe.jpg";
        REQUIRE(mkfifo(source.c_str(), 0600) == 0);
    }
    const auto result =
        rummage::platform::create_metadata_copy(source, metadata_tool(dir, body), {});
    CHECK_FALSE(result.error.empty());
    CHECK(result.path.empty());
    CHECK(metadata_read(dir.path / "photo.jpg") == "original metadata");
    CHECK_FALSE(std::filesystem::exists(dir.path / "photo.cleaned.jpg"));
    CHECK_FALSE(metadata_staging_exists(dir.path));
}

TEST_CASE("metadata: cancellation terminates the cleaner and removes staging") {
    rummage::test::TempDir dir;
    const auto source = dir.write("photo.jpg", "original metadata");
    const auto tool = metadata_tool(dir, ": > \"$4.started\"\nwhile :; do :; done\n");
    rummage::core::CancelToken token;
    auto future = std::async(std::launch::async, [&] {
        return rummage::platform::create_metadata_copy(source, tool, token);
    });
    bool started = false;
    for (unsigned i = 0; i < 200 && !started; ++i) {
        for (const auto& entry : std::filesystem::directory_iterator{dir.path})
            if (entry.is_directory() && std::filesystem::exists(entry.path() / "input.jpg.started"))
                started = true;
        if (!started)
            std::this_thread::sleep_for(5ms);
    }
    token.cancel();
    CHECK(started);
    CHECK(future.wait_for(2s) == std::future_status::ready);
    const auto result = future.get();
    CHECK_FALSE(result.error.empty());
    CHECK_FALSE(metadata_staging_exists(dir.path));
    CHECK(metadata_read(source) == "original metadata");
}

TEST_CASE("metadata: compound tar suffixes survive cleaning") {
    rummage::test::TempDir dir;
    const auto source = dir.write("bundle.tar.gz", "archive");
    const auto tool = metadata_tool(dir, "printf cleaned > \"${4%/*}/input.cleaned.tar.gz\"\n");
    const auto result = rummage::platform::create_metadata_copy(source, tool, {});
    REQUIRE(result.error.empty());
    CHECK(result.path.filename() == "bundle.cleaned.tar.gz");
}

TEST_CASE("metadata: real mat2 removes PNG text" *
          doctest::skip(std::getenv("RUMMAGE_TEST_MAT2") == nullptr)) {
    rummage::test::TempDir dir;
    const rummage::picture::Image image{2, 2, std::vector<std::uint8_t>(16, 255)};
    const auto png = rummage::picture::encode_png(image, {{"Author", "Rummage privacy test"}});
    REQUIRE_FALSE(png.empty());
    const std::string original{png.begin(), png.end()};
    const auto source = dir.write("photo.png", original);
    const auto result =
        rummage::platform::create_metadata_copy(source, std::getenv("RUMMAGE_TEST_MAT2"), {});
    INFO(result.error);
    REQUIRE(result.error.empty());
    const auto cleaned = metadata_read(result.path);
    CHECK(cleaned.starts_with("\x89PNG\r\n\x1a\n"));
    CHECK(cleaned.find("Rummage privacy test") == std::string::npos);
    const auto decoded = rummage::formats::image::load({.path = result.path});
    REQUIRE(decoded.failure == rummage::picture::Failure::none);
    CHECK(decoded.image.width == 2);
    CHECK(decoded.image.height == 2);
    CHECK(metadata_read(source) == original);
    CHECK_FALSE(metadata_staging_exists(dir.path));
}

TEST_CASE("metadata: handoff reports completion and cancels when its window closes") {
    rummage::test::TempDir dir;
    const auto source = dir.write("photo.jpg", "original metadata");
    bool close_while_running = false;
    SUBCASE("completion") {}
    SUBCASE("window closes") { close_while_running = true; }
    metadata_tool(dir, close_while_running ? ": > \"$4.started\"\nwhile :; do :; done\n"
                                           : "printf cleaned > \"${4%/*}/input.cleaned.jpg\"\n");
    auto environment = rummage::platform::Environment::from_environment();
    environment.path = dir.path.string();
    rummage::core::EventLoop loop;
    unsigned reports = 0;
    unsigned notifications = 0;
    bool completed = false;
    auto handoff = std::make_unique<rummage::platform::ActionHandoff>(
        loop, environment,
        [&](std::string message, bool error) {
            CHECK_FALSE(error);
            ++reports;
            if (message.starts_with("Created metadata-cleaned copy:")) {
                completed = true;
                loop.quit(0);
            }
        },
        rummage::platform::ActionHandoff::Activate{},
        rummage::platform::ActionHandoff::ChooseDirectory{},
        rummage::platform::ActionHandoff::ChooseDestination{},
        [&](const std::string&, const std::string&, bool error) {
            CHECK_FALSE(error);
            ++notifications;
        });
    const auto action = action_registry().back();
    handoff->run(action, {.directory = dir.path, .targets = {{source, "image/jpeg"}}});
    CHECK(reports == 1);
    bool closed = false;
    if (close_while_running) {
        loop.add_timer(5ms, 5ms, [&] {
            for (const auto& entry : std::filesystem::directory_iterator{dir.path}) {
                if (entry.is_directory() &&
                    std::filesystem::exists(entry.path() / "input.jpg.started")) {
                    handoff.reset();
                    closed = true;
                    loop.quit(0);
                    break;
                }
            }
        });
    }
    loop.add_timer(5s, 0ms, [&] { loop.quit(1); });
    CHECK(loop.run() == 0);
    CHECK(completed == !close_while_running);
    CHECK(closed == close_while_running);
    CHECK(notifications == (close_while_running ? 0 : 1));
    CHECK(reports == (close_while_running ? 1 : 2));
    CHECK(metadata_read(source) == "original metadata");
    CHECK(std::filesystem::exists(dir.path / "photo.cleaned.jpg") == !close_while_running);
    CHECK_FALSE(metadata_staging_exists(dir.path));
}
