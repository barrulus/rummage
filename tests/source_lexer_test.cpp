#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "rummage/source/lexer.hpp"

namespace source = rummage::source;

TEST_CASE("source spans: fixture partitions preserve counting and parser status") {
    for (const auto& file : std::filesystem::directory_iterator(
             std::filesystem::path{RUMMAGE_TEST_DATA} / "source-correctness")) {
        if (!file.is_regular_file())
            continue;
        const auto name = file.path().filename().string();
        const auto* language = source::detect(name, {});
        if (!language)
            continue;
        INFO(name);
        source::Lexer counter{language}, painter{language};
        counter.jsx = painter.jsx =
            file.path().extension() == ".tsx" || file.path().extension() == ".jsx";
        std::ifstream input{file.path()};
        REQUIRE(input.good());
        std::string line;
        std::vector<source::Span> spans;
        while (std::getline(input, line)) {
            INFO(line);
            CHECK(counter.line(line) == painter.line(line, &spans));
            CHECK(counter.unsupported == painter.unsupported);
            CHECK(counter.limited == painter.limited);
            if (painter.unsupported || painter.limited) {
                CHECK(spans.empty());
                continue;
            }
            std::size_t offset = 0;
            for (const auto& span : spans) {
                CHECK(span.start == offset);
                CHECK(span.length > 0);
                offset += span.length;
                CHECK(offset <= line.size());
            }
            CHECK(offset == line.size());
        }
    }
}

TEST_CASE("source spans: strings, interpolation and comments use UTF-8 byte offsets") {
    source::Lexer lexer{source::named("js")};
    std::vector<source::Span> spans;
    const std::string line = "`é ${1 /* comment */} tail`";
    CHECK(lexer.line(line, &spans) == source::Counts{1, 0, 0});
    REQUIRE(spans.size() == 4);
    CHECK(line.substr(spans[0].start, spans[0].length) == "`é ${");
    CHECK(spans[0].kind == source::Kind::string);
    CHECK(line.substr(spans[1].start, spans[1].length) == "1 ");
    CHECK(spans[1].kind == source::Kind::code);
    CHECK(line.substr(spans[2].start, spans[2].length) == "/* comment */");
    CHECK(spans[2].kind == source::Kind::comment);
    CHECK(line.substr(spans[3].start, spans[3].length) == "} tail`");
}

TEST_CASE("source spans: unsupported and bounded nesting do not leak stale output") {
    for (const auto& line : {std::string{"/[[a]--[b]]/v"}, std::string(300, '(')}) {
        source::Lexer lexer{source::named("js")};
        std::vector<source::Span> spans{{0, 1, source::Kind::comment}};
        lexer.line(line, &spans);
        CHECK((lexer.unsupported || lexer.limited));
        CHECK(spans.empty());
        lexer.line("const next = 'text';", &spans);
        CHECK(spans.empty());
    }
}
