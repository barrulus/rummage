#include <algorithm>
#include <fstream>
#include <string>

#include <doctest/doctest.h>

#include "rummage/platform/code_stats.hpp"
#include "temp_dir.hpp"

namespace {
using namespace rummage::platform;
using rummage::test::TempDir;
namespace fs = std::filesystem;

const CodeLanguage& language(const CodeReport& report, std::string_view name,
                             std::size_t depth = 0) {
    auto found = std::ranges::find_if(
        report.languages, [&](const auto& l) { return l.name == name && l.depth == depth; });
    REQUIRE(found != report.languages.end());
    return *found;
}

void invariant(const CodeReport& report) {
    CodeCounts sum;
    for (const auto& group : report.languages) {
        CodeCounts files;
        for (const auto& file : group.files) {
            files.code += file.counts.code;
            files.comments += file.counts.comments;
            files.blanks += file.counts.blanks;
            CHECK_FALSE(file.relative.is_absolute());
        }
        CHECK(files == group.counts);
        sum.code += files.code;
        sum.comments += files.comments;
        sum.blanks += files.blanks;
    }
    CHECK(sum == report.total);
}
}  // namespace

TEST_CASE("source stats: independently labelled lexical audit") {
    const fs::path fixtures = fs::path{RUMMAGE_TEST_DATA} / "source-correctness";
    std::ifstream manifest{fixtures / "expectations.txt"};
    REQUIRE(manifest.good());
    std::string name, status;
    CodeCounts expected;
    unsigned cases = 0;
    while (manifest >> name >> expected.code >> expected.comments >> expected.blanks >> status) {
        INFO(name);
        const TempDir dir;
        fs::copy_file(fixtures / name, dir.path / name);
        const auto report = scan_code(dir.path);
        CHECK(report.total == expected);
        CHECK(report.complete() == (status == "complete"));
        CHECK(report.files == (status == "complete" ? 1 : 0));
        if (status == "syntax") {
            REQUIRE(report.diagnostics.size() == 1);
            CHECK(report.diagnostics.front().reason == CodeIssue::syntax);
        }
        invariant(report);
        ++cases;
    }
    CHECK(cases == 57);
}

TEST_CASE("source stats: python f-strings tolerate same-quote nesting (PEP 701)") {
    const TempDir dir;
    // Same-quote nesting is only valid from Python 3.12, so these lines are not
    // part of the ast-validated corpus. They must still be counted without omitting
    // the file, because the inner quotes belong to the interpolation expression.
    dir.write("nested.py",
              "a = f\"{d[\"key\"]}\"\n"
              "b = f\"{f\"{y}\"}\"\n"
              "c = f\"{ {'x': 1}['x'] }\"\n");
    const auto report = scan_code(dir.path);
    REQUIRE(report.complete());
    CHECK(report.files == 1);
    CHECK(report.total == CodeCounts{3, 0, 0});
    invariant(report);
}

TEST_CASE("source stats: shell command substitution tracks nesting and comments") {
    const TempDir dir;
    dir.write("subst.sh",
              "echo $(echo hi)#notcomment\n"
              "echo $(echo hi) # comment\n"
              "x=$(echo first\n"
              "  second)\n"
              "y=$(printf '%s' '# not comment')\n");
    const auto report = scan_code(dir.path);
    REQUIRE(report.complete());
    CHECK(report.files == 1);
    // A line with both code and a comment counts as code, so only the '#' after
    // a word boundary is a real comment; the mid-word '#' and quoted '#' are text.
    CHECK(report.total == CodeCounts{5, 0, 0});
    invariant(report);
}

TEST_CASE("source stats: shell backtick substitution with quoting and comments") {
    const TempDir dir;
    dir.write("bt.sh",
              "echo `echo \"# not comment\"`\n"
              "out=\"`dirname $0`\"\n"
              "x=`echo hi # comment\n"
              "  more`\n");
    const auto report = scan_code(dir.path);
    REQUIRE(report.complete());
    CHECK(report.files == 1);
    CHECK(report.total == CodeCounts{4, 0, 0});
    invariant(report);
}

TEST_CASE("source stats: jsx elements track nesting expressions and text") {
    const TempDir dir;
    dir.write("a.jsx",
              "const x = <div className=\"box\">\n"
              "  text // not a comment\n"
              "{\n"
              "  /* a comment */\n"
              "}\n"
              "  <span>{name}</span>\n"
              "</div>;\n");
    const auto report = scan_code(dir.path);
    REQUIRE(report.complete());
    CHECK(report.files == 1);
    // '// not a comment' is JSX text, not a comment; '/* a comment */' is a real
    // comment because it sits inside a {…} expression container.
    CHECK(report.total == CodeCounts{6, 1, 0});
    invariant(report);
}

TEST_CASE("source stats: typescript non-null assertion keeps a slash as division") {
    const TempDir dir;
    dir.write("a.ts",
              "const x = rate! / 100;\n"
              "const y = a != b;\n"
              "const z = !flag && a / 2;\n");
    const auto report = scan_code(dir.path);
    REQUIRE(report.complete());
    CHECK(report.files == 1);
    CHECK(report.total == CodeCounts{3, 0, 0});
    invariant(report);
}

TEST_CASE("source stats: shader and makefile languages map to lexical families") {
    const TempDir dir;
    dir.write("shader.hlsl", "// HLSL\nfloat4 main() : SV_Target { return 0.0; }\n");
    dir.write("shader.metal", "// Metal\nkernel void k() {}\n");
    dir.write("vert.vert", "#version 450\n// vertex\nvoid main() { gl_Position = vec4(0); }\n");
    dir.write("GNUmakefile", "# gnumake\nall:\n\techo hi\n");
    dir.write("src.mk", "# mk\nX = 1\n");
    const auto report = scan_code(dir.path);
    REQUIRE(report.complete());
    CHECK(report.files == 5);
    CHECK(report.total == CodeCounts{7, 5, 0});
    CHECK(language(report, "HLSL").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "Metal").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "GLSL").counts == CodeCounts{2, 1, 0});
    CHECK(language(report, "Makefile").counts == CodeCounts{3, 2, 0});
    invariant(report);
}

TEST_CASE("source stats: modern language extensions map to lexical families") {
    const TempDir dir;
    dir.write("a.kt", "// kotlin\nfun main() { println(\"hi\") }\n");
    dir.write("a.swift", "// swift\nprint(\"hi\")\n");
    dir.write("a.dart", "// dart\nvoid main() { print('hi'); }\n");
    dir.write("a.scala", "// scala\nobject A { def main = println(\"hi\") }\n");
    dir.write("a.zig", "// zig\nconst x = 1;\n");
    dir.write("a.mm", "// objc++\nint main() { return 0; }\n");
    dir.write("a.ex", "# elixir\nIO.puts(\"hi\")\n");
    const auto report = scan_code(dir.path);
    REQUIRE(report.complete());
    CHECK(report.files == 7);
    CHECK(report.total == CodeCounts{7, 7, 0});
    CHECK(language(report, "Kotlin").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "Swift").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "Dart").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "Scala").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "Zig").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "Objective-C++").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "Elixir").counts == CodeCounts{1, 1, 0});
    invariant(report);
}

TEST_CASE("source stats: additional language extensions resolve to families") {
    const TempDir dir;
    dir.write("k.cu", "// cuda\n__global__ void k() {}\n");
    dir.write("j.jl", "# julia\nf(x) = x + 1\n");
    dir.write("s.ps1", "# powershell\nWrite-Output 'hi'\n");
    dir.write("e.elm", "-- elm\nmain = text \"hi\"\n");
    dir.write("s.scm", "; scheme\n(display \"hi\")\n");
    dir.write("p.pro", "% prolog\nfact(0,1).\n");
    dir.write("g.groovy", "// groovy\ndef x = 1\n");
    dir.write("t.tf", "# terraform\nresource \"x\" \"y\" {}\n");
    const auto report = scan_code(dir.path);
    REQUIRE(report.complete());
    CHECK(report.files == 8);
    CHECK(report.total == CodeCounts{8, 8, 0});
    CHECK(language(report, "CUDA").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "Julia").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "PowerShell").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "Elm").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "Scheme").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "Prolog").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "Groovy").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "HCL").counts == CodeCounts{1, 1, 0});
    invariant(report);
}

TEST_CASE("source stats: ocaml fsharp batch and config languages resolve") {
    const TempDir dir;
    dir.write("a.gd", "# gdscript\nextends Node\n");
    dir.write("Dockerfile", "# docker\nFROM alpine\n");
    dir.write("justfile", "# just\nbuild:\n\techo hi\n");
    dir.write("a.adb", "-- ada\nprocedure Hello is begin null; end;\n");
    dir.write("a.graphql", "# graphql\ntype Query { hi: String }\n");
    dir.write("a.qml", "// qml\nimport QtQuick\n");
    dir.write("a.raku", "# raku\nsay 'hi';\n");
    const auto report = scan_code(dir.path);
    REQUIRE(report.complete());
    CHECK(report.files == 7);
    CHECK(report.total == CodeCounts{8, 7, 0});
    CHECK(language(report, "GDScript").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "Dockerfile").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "Justfile").counts == CodeCounts{2, 1, 0});
    CHECK(language(report, "Ada").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "GraphQL").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "QML").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "Raku").counts == CodeCounts{1, 1, 0});
    invariant(report);
}

TEST_CASE("source stats: dense escapes and plain scalar quotes on long lines") {
    const TempDir dir;
    // Each quoted line is just below the 1 MiB limit. Independent searches for
    // quote and backslash used to rescan the suffix once per escape pair.
    const auto escapes = std::string(1024 * 1024 - 32, '\\');
    dir.write("escaped.js", "const text = \"" + escapes + "\";\n// comment\n");
    dir.write("escaped.py", "text = \"" + escapes + "\"\n# comment\n");
    dir.write("plain.yaml", "text: plain" + std::string(1024 * 1024 - 32, '\'') + "\n# comment\n");
    const auto report = scan_code(dir.path);
    REQUIRE(report.complete());
    CHECK(report.files == 3);
    CHECK(report.total == CodeCounts{3, 3, 0});
    invariant(report);
}

TEST_CASE("source stats: syntax fixtures separate strings, comments and blanks") {
    const fs::path fixtures = fs::path{RUMMAGE_TEST_DATA} / "source";
    const auto report = scan_code(fixtures);
    REQUIRE(report.complete());

    struct Expected {
        const char* name;
        CodeCounts counts;
    };

    for (const auto& expected :
         {Expected{"C++", {7, 3, 1}}, {"Rust", {5, 4, 1}},      {"Python", {5, 1, 1}},
          {"JavaScript", {5, 2, 0}},  {"Java", {4, 1, 0}},      {"C#", {7, 1, 0}},
          {"Go", {4, 1, 0}},          {"Shell", {7, 1, 0}},     {"Nix", {5, 2, 0}},
          {"CSS", {2, 2, 0}},         {"JSON", {3, 0, 0}},      {"YAML", {5, 1, 0}},
          {"TOML", {5, 1, 0}},        {"XML", {2, 2, 0}},       {"SQL", {6, 3, 0}},
          {"CMake", {5, 3, 0}},       {"Lua", {4, 3, 0}},       {"Ruby", {2, 1, 0}},
          {"C", {1, 1, 0}},           {"TypeScript", {1, 1, 0}}}) {
        INFO(expected.name);
        CHECK(language(report, expected.name).counts == expected.counts);
    }
    CHECK(report.files == 20);
    invariant(report);
}

TEST_CASE("source stats: embedded lines and repeated fragments have one owner") {
    const TempDir dir;
    dir.write("guide.md",
              "# Title\n\n```python\n# "
              "first\nprint('hello')\n```\n~~~python\nprint(2)\n~~~\n```unknown\n// prose\n```\n");
    dir.write("page.html",
              "<html>\n<script type=\"module\">\n// script\nlet x = '/*';\n</script>\n<style>\n/* "
              "style */\na {}\n</style>\n<script>inline()</script>\n</html>\n");
    auto report = scan_code(dir.path);
    REQUIRE(report.complete());
    CHECK(report.files == 2);
    CHECK(report.total.lines() == 23);
    CHECK(language(report, "Python", 1).counts == CodeCounts{2, 1, 0});
    CHECK(language(report, "Python", 1).files.size() == 1);
    CHECK(language(report, "Markdown").counts == CodeCounts{0, 8, 1});
    CHECK(language(report, "JavaScript", 1).counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "CSS", 1).counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "HTML").counts.lines() == 7);
    invariant(report);
}

TEST_CASE("source stats: filenames shebangs empty files encodings and ambiguous extensions") {
    const TempDir dir;
    dir.write("run", "#!/usr/bin/env -S python3 -u\nprint('x')\n");
    dir.write("empty.cpp", "");
    dir.write("main.C", "// C++\n");
    dir.write("header.h", "/* shared C subset */\n");
    dir.write("Cargo.lock", "# lock\n");
    dir.write("a.m", "ambiguous Objective-C or MATLAB\n");
    dir.write("README", "unknown prose\n");
    dir.write("not-python", "#!/bin/echo python3\n");
    dir.write("bom.json", "\xef\xbb\xbf{}\r\n\r\n{}");
    auto report = scan_code(dir.path);
    REQUIRE(report.complete());
    CHECK(report.files == 6);
    CHECK(report.unsupported == 3);
    CHECK(language(report, "Python").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "C++").files.size() == 2);
    CHECK(language(report, "JSON").counts == CodeCounts{2, 0, 1});
    invariant(report);
}

TEST_CASE("source stats: ignore precedence nesting negation directory glob and scope") {
    const TempDir dir;
    fs::create_directories(dir.path / ".git");
    fs::create_directories(dir.path / "src/deep");
    fs::create_directories(dir.path / "other");
    fs::create_directories(dir.path / "build");
    dir.write(".gitignore",
              "*.py\n!keep.py\n/root.cpp\nbuild/\n!build/keep.py\n**/generated?.cpp\nsrc/**/"
              "skip.cpp\n\\#literal.cpp\nspace\\ .cpp\n");
    dir.write(".ignore", "other/\n");
    dir.write("src/.gitignore", "!nested.py\n/root.cpp\n");
    dir.write("src/.ignore", "!override.py\n");
    for (const auto name : {"a.py", "keep.py", "root.cpp", "build/keep.py", "other/a.cpp",
                            "src/a.py", "src/nested.py", "src/override.py", "src/root.cpp",
                            "src/deep/root.cpp", "src/deep/skip.cpp", "src/deep/generated1.cpp",
                            "#literal.cpp", "space .cpp", "src/keep.cpp"})
        dir.write(name, "code\n");
    auto report = scan_code(dir.path);
    REQUIRE(report.complete());
    CHECK(report.files == 5);
    invariant(report);
    auto nested = scan_code(dir.path / "src");
    REQUIRE(nested.complete());
    CHECK(nested.files == 4);
    CHECK(scan_code(dir.path / "build").files == 0);
    auto shallow = scan_code(dir.path, {.recursive = false});
    CHECK(shallow.files == 1);
    dir.write(".hidden.cpp", "code\n");
    CHECK(scan_code(dir.path).files == 5);
    CHECK(scan_code(dir.path, {.hidden = true}).files == 6);
    // A directory-only pattern must not exclude a regular file with that name.
    dir.write("file.cpp", "code\n");
    dir.write(".ignore", "other/\nfile.cpp/\n");
    CHECK(scan_code(dir.path).files == 6);
}

TEST_CASE("source stats: unsafe and incomplete inputs never fabricate counts") {
    const TempDir dir;
    dir.write("ok.cpp", "int x;\n");
    dir.write("nul.py", std::string{"a\0b\n", 4});
    dir.write("encoding.rs", std::string{"\xff\xfe", 2});
    dir.write("long.js", std::string(1024 * 1024 + 1, 'x'));
    fs::create_symlink(dir.path / "ok.cpp", dir.path / "linked.cpp");
    fs::create_directory_symlink(dir.path, dir.path / "cycle");
    auto report = scan_code(dir.path);
    CHECK_FALSE(report.complete());
    CHECK(report.issues == 3);
    CHECK(report.files == 1);
    CHECK(report.total.lines() == 1);
    invariant(report);
    // The drill-down listing groups offending files by reason.
    CHECK(report.issue_groups.size() == 3);
    for (const auto& group : report.issue_groups) {
        REQUIRE(group.files.size() == 1);
        if (group.reason == CodeIssue::binary)
            CHECK(group.files.front() == "nul.py");
        else if (group.reason == CodeIssue::encoding)
            CHECK(group.files.front() == "encoding.rs");
        else if (group.reason == CodeIssue::long_line)
            CHECK(group.files.front() == "long.js");
    }
    CHECK(scan_code(dir.path / "cycle/").error == CodeError::invalid_root);
    CHECK(scan_code(dir.path / "missing").error == CodeError::invalid_root);
    CHECK_FALSE(scan_code(dir.path, {.max_entries = 1}).complete());
    CHECK_FALSE(scan_code(dir.path, {.max_memory = 1}).complete());
    fs::create_directory(dir.path / "sub");
    dir.write("sub/a.cpp", "code\n");
    CHECK_FALSE(scan_code(dir.path, {.max_depth = 0}).complete());
}

TEST_CASE("source stats: large streamed file and tree exceed former report-era limits") {
    const TempDir dir;
    {
        std::ofstream file{dir.path / "large.cpp"};
        const std::string block = "int x; // mixed\n/* comment */\n\n";
        for (int i = 0; i < 600000; ++i)
            file << block;
    }
    auto report = scan_code(dir.path);
    REQUIRE(report.complete());
    CHECK(report.total == CodeCounts{600000, 600000, 600000});
    invariant(report);
    fs::remove(dir.path / "large.cpp");
    for (int i = 0; i < 3000; ++i)
        dir.write(std::to_string(i) + ".py", "# comment\nx=1\n");
    report = scan_code(dir.path);
    REQUIRE(report.complete());
    CHECK(report.files == 3000);
    CHECK(report.total == CodeCounts{3000, 3000, 0});
    invariant(report);
}

TEST_CASE("source stats: prose apostrophes CDATA CRLF continuations and heredoc blanks") {
    const TempDir dir;
    dir.write("a.html",
              "<p>don't open a quote</p>\n<!-- comment -->\n<script>\n// child\n</script>\n");
    dir.write("a.yaml", "title: don't open a quote\n# comment\n");
    dir.write("a.xml", "<![CDATA[\n<!-- text -->\n]]>\n<!-- comment -->\n");
    dir.write("a.cpp", "// continued\\\r\nnot_code\r\n\r\nint x;\r\n");
    dir.write("a.sh", "((x << 2))\n# comment\ncat <<EOF\n\n# data\nEOF\n# comment\n");
    const auto report = scan_code(dir.path);
    REQUIRE(report.complete());
    CHECK(language(report, "HTML").counts == CodeCounts{3, 1, 0});
    CHECK(language(report, "JavaScript", 1).counts == CodeCounts{0, 1, 0});
    CHECK(language(report, "YAML").counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "XML").counts == CodeCounts{3, 1, 0});
    CHECK(language(report, "C++").counts == CodeCounts{1, 2, 1});
    CHECK(language(report, "Shell").counts == CodeCounts{4, 2, 1});
    invariant(report);
}

TEST_CASE("source stats: HTML tags inside attributes and comments do not create children") {
    const TempDir dir;
    dir.write("a.html",
              "<!-- <script> -->\n<div title=\"<script>\">text</div>\n<script type = "
              "'application/ld+json'>\n{\"x\": 1}\n</script>\n<script "
              "type=\"text/typescript\">\n// child\nconst x: number = 1;\n</script>\n<script "
              "type=\"text/unknown\">\n// parent text\n</script>\n");
    const auto report = scan_code(dir.path);
    REQUIRE(report.complete());
    CHECK(report.files == 1);
    CHECK(report.total.lines() == 12);
    CHECK(report.languages.size() == 3);
    CHECK(language(report, "JSON", 1).counts == CodeCounts{1, 0, 0});
    CHECK(language(report, "TypeScript", 1).counts == CodeCounts{1, 1, 0});
    CHECK(language(report, "HTML").counts == CodeCounts{8, 1, 0});
    invariant(report);
}

TEST_CASE("source stats: lexical resource limits are explicit partial results") {
    const TempDir dir;
    dir.write("long.sh", "cat <<" + std::string(300, 'E') + "\n# data\n");
    dir.write("long.lua", "--[" + std::string(300, '=') + "[\ncomment\n");
    dir.write("long.sql", "select $" + std::string(300, 'a') + "$\n-- string\n");
    dir.write("empty.sh", "cat <<''\n# data\n\n# comment\n");
    const auto report = scan_code(dir.path);
    CHECK_FALSE(report.complete());
    CHECK(report.issues == 3);
    CHECK(report.files == 1);
    CHECK(language(report, "Shell").counts == CodeCounts{2, 1, 1});
    for (const auto& issue : report.diagnostics)
        CHECK(issue.reason == CodeIssue::limit);
}

TEST_CASE("source stats: span reads preserve delimiters UTF-8 BOM and physical line boundaries") {
    const TempDir dir;
    // End delimiters, CRLF and multi-byte sequences straddle every position in a read.
    for (int offset = -4; offset <= 4; ++offset) {
        const auto pad = static_cast<std::size_t>(65536 + offset);
        dir.write("comment" + std::to_string(offset) + ".cpp",
                  "/*" + std::string(pad - 2, 'x') + "*/\r\nint x;\n\n");
        dir.write("string" + std::to_string(offset) + ".py",
                  "\"\"\"" + std::string(pad - 3, 'x') + "\"\"\"\n# comment\n");
        dir.write("utf" + std::to_string(offset) + ".json",
                  std::string(pad, ' ') + "\"\xf0\x9f\x98\x80\"\r\n\r\n{}");
    }
    dir.write("bom", "\xef\xbb\xbf#!/usr/bin/env python3\nprint('x')");
    dir.write("empty.json", "\xef\xbb\xbf");
    dir.write("blank.json", "\xef\xbb\xbf\r\n");
    dir.write("limit.cpp", std::string(1024 * 1024, 'x') + "\n");
    const auto report = scan_code(dir.path);
    REQUIRE(report.complete());
    CHECK(report.files == 31);
    CHECK(language(report, "C++").counts == CodeCounts{10, 9, 9});
    CHECK(language(report, "Python").counts == CodeCounts{10, 10, 0});
    CHECK(language(report, "JSON").counts == CodeCounts{18, 0, 10});
    invariant(report);
}

TEST_CASE(
    "source stats: ASCII fast validation accepts non-NUL controls and rejects invalid UTF-8 across "
    "word boundaries") {
    const TempDir dir;
    std::uint64_t expected_good = 0, expected_bad = 0;
    for (unsigned value = 0; value < 256; ++value) {
        for (unsigned offset = 0; offset < 8; ++offset) {
            auto text = std::string(24 + offset, 'x');
            text += static_cast<char>(value);
            text += "tail\n";
            dir.write(std::to_string(value) + "-" + std::to_string(offset) + ".json", text);
            const bool good = value > 0 && value < 128;
            if (good)
                ++expected_good;
            else
                ++expected_bad;
        }
    }
    const auto report = scan_code(dir.path);
    CHECK(report.files == expected_good);
    CHECK(report.issues == expected_bad);
    // A newline byte creates one extra physical line in each of its eight files.
    CHECK(report.total == CodeCounts{expected_good + 8, 0, 0});
    invariant(report);
}

TEST_CASE("source stats: invalid UTF-8 and failure ordering at chunk and line limits") {
    const TempDir dir;
    for (const auto& invalid : {std::string{"\xc0\xaf"}, std::string{"\xed\xa0\x80"},
                                std::string{"\xf4\x90\x80\x80"}, std::string{"\xe2\x82"}}) {
        for (int offset = -3; offset <= 1; ++offset) {
            dir.write("bad.cpp",
                      std::string(static_cast<std::size_t>(65536 + offset), 'x') + invalid);
            auto report = scan_code(dir.path);
            CHECK(report.files == 0);
            REQUIRE(report.diagnostics.size() == 1);
            CHECK(report.diagnostics.front().reason == CodeIssue::encoding);
        }
    }
    dir.write("bad.cpp", std::string(1024 * 1024 + 1, 'x') + '\0');
    auto report = scan_code(dir.path);
    REQUIRE(report.diagnostics.size() == 1);
    CHECK(report.diagnostics.front().reason == CodeIssue::long_line);
    dir.write("bad.cpp", std::string(1024 * 1024, 'x') + '\0');
    report = scan_code(dir.path);
    REQUIRE(report.diagnostics.size() == 1);
    CHECK(report.diagnostics.front().reason == CodeIssue::binary);
}

TEST_CASE(
    "source stats: binary assets are excluded before content probes and executable scripts "
    "survive") {
    const TempDir dir;
    dir.write("asset.PNG", "#!/usr/bin/env python3\nprint('not selected')\n");
    dir.write("script.jpg", "#!/usr/bin/env python3\nprint('selected')\n");
    fs::permissions(dir.path / "script.jpg", fs::perms::owner_exec, fs::perm_options::add);
    dir.write("unknown.xyz", "#!/usr/bin/env python3\nprint('selected')\n");
    dir.write("image.svg", "<svg/>\n");
    dir.write("photo.webp", "binary bytes are never opened");
    fs::permissions(dir.path / "photo.webp", fs::perms::none);
    const auto report = scan_code(dir.path);
    fs::permissions(dir.path / "photo.webp", fs::perms::owner_all);
    REQUIRE(report.complete());
    CHECK(report.files == 3);
    CHECK(report.unsupported == 2);
    CHECK(language(report, "Python").counts == CodeCounts{2, 2, 0});
    CHECK(language(report, "XML").counts == CodeCounts{1, 0, 0});
    invariant(report);
}
