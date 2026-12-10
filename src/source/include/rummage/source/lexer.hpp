#pragma once
#include <cstddef>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "rummage/source/counts.hpp"

namespace rummage::source {

// Pure lexical analysis, shared by source statistics and isolated text previews.

enum class Kind { code, string, comment, plain };

// A partition of a physical UTF-8 line, in byte offsets. Plain regions (e.g. JSX
// text) must not be interpreted as code by a presentation layer.
struct Span {
    std::size_t start, length;
    Kind kind;
    bool operator==(const Span&) const = default;
};
enum class Syntax {
    c,
    cpp,
    rust,
    python,
    js,
    java,
    csharp,
    go,
    shell,
    nix,
    html,
    css,
    markdown,
    json,
    yaml,
    toml,
    xml,
    sql,
    cmake,
    ruby,
    lua,
    make,
    php,
    haskell,
    lisp,
    erlang,
    fortran,
    basic,
    ocaml,
    fsharp,
    batch,
    powershell,
    jinja,
    m4
};

struct Language {
    std::string_view name, extensions, filenames, aliases;
    Syntax syntax;
};

const Language* detect(std::string_view filename, std::string_view first_line);
const Language* named(std::string_view alias);
bool binary_extension(std::string_view filename);

struct Lexer {
    explicit Lexer(const Language* value) : language{value} {}

    const Language* language;
    std::string end, block_end, block_open;
    unsigned block_depth{0};
    bool block_nested{false};
    bool escaped{false}, verbatim{false}, raw{false}, multiline{false}, fstring{false};
    bool backslash_verbatim{false}, lua_space_escape{false}, yaml_pending{false};
    bool continued_comment{false}, in_tag{false}, limited{false}, unsupported{false};
    bool shell_word{false}, shell_continued{false}, ruby_comment{false};

    struct HereDoc {
        std::string delimiter;
        bool tabs{false}, quoted{false};
        std::string joined;
        bool joining{false}, impossible{false};
    };

    struct Interpolation {
        std::string end;
        bool raw, verbatim, multiline, fstring{false};
        unsigned braces{0};
    };

    // Shell $() command substitution and $(( )) arithmetic expansion. `depth`
    // counts open parentheses so nested substitutions, subshells and grouped
    // arithmetic close at the matching delimiter.
    struct ShellSubstitution {
        std::string end;
        bool raw, verbatim, multiline;
        unsigned depth{0};
        bool backtick{false};
    };

    std::vector<Interpolation> interpolations;
    std::vector<ShellSubstitution> shell_subs;
    enum class JsKind {
        paren,
        control,
        function_decl,
        function_expr,
        object,
        block,
        ambiguous,
        bracket,
        interpolation,
        jsx_expr
    };

    struct JsContext {
        char close;
        JsKind kind;
    };

    std::vector<JsContext> js_context;

    struct JsxFrame {
        bool children{false};
        unsigned base{0};
    };

    std::vector<JsxFrame> jsx_stack;
    unsigned jsx_expr_depth{0};
    enum class JsGoal { expression, value, ambiguous };
    JsGoal js_goal{JsGoal::expression};
    bool js_statement{true}, js_property{false}, js_control{false}, js_label{false};
    bool js_first{true}, jsx{false};
    JsKind js_function{JsKind::ambiguous}, js_brace{JsKind::ambiguous};
    bool js_pending_function{false}, js_pending_class{false};
    Counts javascript_line(std::string_view text, std::vector<Span>* spans);
    int yaml_indent{-1};
    std::deque<HereDoc> heredocs;
    // Without spans, counting does not allocate token storage. With spans, replace
    // the output with a complete partition, or leave it empty when unsupported or
    // limited. State persists across physical lines; no text is retained.
    Counts line(std::string_view text, std::vector<Span>* spans = nullptr);

private:
    Counts scan_line(std::string_view text, std::vector<Span>* spans);
};

struct FileLexer {
    explicit FileLexer(const Language* language, std::string_view filename = {});
    Lexer parent;
    std::unique_ptr<Lexer> child;
    std::map<std::string, Counts> counts;  // Empty key: parent-owned lines.
    char fence{0};
    std::size_t fence_length{0};
    std::string html_tag;
    bool unsupported{false};
    void line(std::string_view text);
};
}  // namespace rummage::source
