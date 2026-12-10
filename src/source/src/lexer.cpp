#include "rummage/source/lexer.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <unordered_map>

namespace rummage::source {
namespace {
// Independently authored registry; additions select a lexical family, not an external engine.
constexpr Language registry[]{
    {"C", "c h", "", "c", Syntax::c},
    {"C++", "cpp cxx cc hpp hxx hh ipp tpp", "", "cpp c++ cxx", Syntax::cpp},
    {"Rust", "rs", "", "rust rs", Syntax::rust},
    {"Python", "py pyi pyw", "SConstruct SConscript", "python python3 py", Syntax::python},
    {"JavaScript", "js mjs cjs jsx", "", "javascript js jsx node", Syntax::js},
    {"TypeScript", "ts mts cts tsx", "", "typescript ts tsx", Syntax::js},
    {"Java", "java", "", "java", Syntax::java},
    {"C#", "cs", "", "csharp cs c#", Syntax::csharp},
    {"Go", "go", "", "go golang", Syntax::go},
    {"Shell", "sh bash zsh ksh", ".bashrc .bash_profile .profile .zshrc", "sh bash zsh shell",
     Syntax::shell},
    {"Nix", "nix", "", "nix", Syntax::nix},
    {"HTML", "html htm", "", "html", Syntax::html},
    {"CSS", "css", "", "css", Syntax::css},
    {"Markdown", "md markdown mdown", "", "markdown md", Syntax::markdown},
    {"JSON", "json ipynb", "", "json", Syntax::json},
    {"YAML", "yaml yml", "", "yaml yml", Syntax::yaml},
    {"TOML", "toml", "Cargo.lock", "toml", Syntax::toml},
    {"XML", "xml xsd xsl xslt svg ui glade", "", "xml svg", Syntax::xml},
    {"SQL", "sql", "", "sql", Syntax::sql},
    {"CMake", "cmake", "CMakeLists.txt", "cmake", Syntax::cmake},
    {"Ruby", "rb rake gemspec", "Gemfile Rakefile", "ruby rb", Syntax::ruby},
    {"Lua", "lua luau", "", "lua luau", Syntax::lua},
    {"OpenCL", "cl opencl", "", "opencl", Syntax::c},
    {"GLSL", "glsl vert frag comp geom tesc tese mesh task rgen rint rahit rchit rmiss rcall", "",
     "glsl", Syntax::c},
    {"HLSL", "hlsl fx fxh hlsli", "", "hlsl", Syntax::cpp},
    {"Metal", "metal", "", "metal", Syntax::cpp},
    {"Makefile", "mk make mak", "Makefile makefile GNUmakefile", "make makefile", Syntax::make},
    {"Kotlin", "kt kts", "", "kotlin kt", Syntax::java},
    {"Swift", "swift", "", "swift", Syntax::cpp},
    {"Dart", "dart", "", "dart", Syntax::cpp},
    {"Scala", "scala", "", "scala", Syntax::java},
    {"Zig", "zig", "", "zig", Syntax::c},
    {"Objective-C++", "mm", "", "objective-c++ objc++", Syntax::cpp},
    {"R", "r", "", "r rlang", Syntax::python},
    {"Elixir", "ex exs", "", "elixir ex", Syntax::python},
    {"PHP", "php phtml", "", "php", Syntax::php},
    {"CUDA", "cu cuh", "", "cuda", Syntax::c},
    {"Vala", "vala vapi", "", "vala", Syntax::c},
    {"Solidity", "sol", "", "solidity", Syntax::c},
    {"Verilog", "v vh sv svh", "", "verilog systemverilog", Syntax::c},
    {"Odin", "odin", "", "odin", Syntax::c},
    {"Protocol Buffers", "proto", "", "protobuf proto", Syntax::c},
    {"Cython", "pyx pxd pxi", "", "cython", Syntax::python},
    {"Julia", "jl", "", "julia", Syntax::python},
    {"Crystal", "cr", "", "crystal", Syntax::python},
    {"Nim", "nim nims", "", "nim", Syntax::python},
    {"PowerShell", "ps1 psm1 psd1", "", "powershell", Syntax::powershell},
    {"Tcl", "tcl", "", "tcl", Syntax::python},
    {"Awk", "awk", "", "awk", Syntax::python},
    {"Perl", "pl pm t", "", "perl", Syntax::python},
    {"CoffeeScript", "coffee", "", "coffeescript coffee", Syntax::python},
    {"Haskell", "hs lhs", "", "haskell hs", Syntax::haskell},
    {"Elm", "elm", "", "elm", Syntax::haskell},
    {"PureScript", "purs", "", "purescript purs", Syntax::haskell},
    {"VHDL", "vhd vhdl", "", "vhdl", Syntax::haskell},
    {"Common Lisp", "lisp lsp", "", "lisp common-lisp", Syntax::lisp},
    {"Emacs Lisp", "el", "", "emacs-lisp elisp", Syntax::lisp},
    {"Clojure", "clj cljs cljc edn", "", "clojure", Syntax::lisp},
    {"Scheme", "scm ss", "", "scheme", Syntax::lisp},
    {"Racket", "rkt", "", "racket", Syntax::lisp},
    {"Assembly", "asm s", "", "assembly asm", Syntax::lisp},
    {"Erlang", "erl hrl", "", "erlang", Syntax::erlang},
    {"Prolog", "pro", "", "prolog", Syntax::erlang},
    {"TeX", "tex sty cls bib", "", "tex latex", Syntax::erlang},
    {"Fortran", "f f77 f90 f95 f03 f08 for fpp", "", "fortran", Syntax::fortran},
    {"Visual Basic", "vb vbs bas", "", "visual-basic vb vbscript vba", Syntax::basic},
    {"Groovy", "groovy gvy gy gsh", "", "groovy", Syntax::php},
    {"HCL", "tf tfvars hcl", "", "hcl terraform", Syntax::php},
    {"Thrift", "thrift", "", "thrift", Syntax::php},
    {"OCaml", "ml mli", "", "ocaml", Syntax::ocaml},
    {"F#", "fs fsi fsx", "", "fsharp f#", Syntax::fsharp},
    {"Mathematica", "wl wls", "", "mathematica wolfram", Syntax::ocaml},
    {"Standard ML", "sml sig fun", "", "standard-ml sml", Syntax::ocaml},
    {"Batch", "bat cmd", "", "batch bat dos", Syntax::batch},
    {"GDScript", "gd", "", "gdscript", Syntax::python},
    {"Meson", "", "meson.build meson_options.txt", "meson", Syntax::python},
    {"Dockerfile", "", "Dockerfile Containerfile", "dockerfile docker", Syntax::python},
    {"Justfile", "just", "justfile Justfile .justfile", "just justfile", Syntax::make},
    {"Ada", "adb ads", "", "ada", Syntax::haskell},
    {"QML", "qml qmltypes", "", "qml", Syntax::c},
    {"GraphQL", "graphql gql", "", "graphql", Syntax::python},
    {"Starlark", "bzl star", "BUILD BUILD.bazel WORKSPACE", "starlark bazel", Syntax::python},
    {"Raku", "raku rakumod rakutest p6 pm6 pod6", "", "raku perl6", Syntax::python},
    {"Nginx", "conf", "", "nginx", Syntax::python},
    {"Svelte", "svelte", "", "svelte", Syntax::html},
    {"Vue", "vue", "", "vue", Syntax::html},
    {"Jinja", "j2 jinja jinja2", "", "jinja jinja2", Syntax::jinja},
    {"Twig", "twig", "", "twig", Syntax::jinja},
    {"M4", "m4 ac", "configure.ac configure.in aclocal.m4", "m4 autoconf", Syntax::m4},
};

bool word(std::string_view list, std::string_view value) {
    while (!list.empty()) {
        auto n = list.find(' ');
        if (list.substr(0, n) == value)
            return true;
        if (n == list.npos)
            break;
        list.remove_prefix(n + 1);
    }
    return false;
}

std::string lower(std::string_view s) {
    std::string out{s};
    for (auto& c : out)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v'; }

std::string_view trim(std::string_view s) {
    while (!s.empty() && space(s.front()))
        s.remove_prefix(1);
    while (!s.empty() && space(s.back()))
        s.remove_suffix(1);
    return s;
}

bool identifier(char c) {
    const auto byte = static_cast<unsigned char>(c);
    return std::isalnum(byte) || c == '_' || c == '$' || byte >= 128;
}

bool yaml_value(std::string_view before) {
    before = trim(before);
    // Tags and anchors may precede a quoted or block scalar.
    while (!before.empty()) {
        const auto gap = before.find_last_of(" \t");
        const auto token = before.substr(gap == before.npos ? 0 : gap + 1);
        if (token.empty() || (token.front() != '&' && token.front() != '!'))
            break;
        before = gap == before.npos ? std::string_view{} : trim(before.substr(0, gap));
    }
    return before.empty() || before == "-" || before.ends_with(" -") ||
           std::string_view{":,[{?"}.find(before.back()) != std::string_view::npos;
}

void add(Counts& a, Counts b) {
    a.code += b.code;
    a.comments += b.comments;
    a.blanks += b.blanks;
}

// Optional output is deliberately separate from line classification: whitespace-only
// lines still count as blank even when their bytes belong to a string or comment.
void emit(std::vector<Span>* spans, std::size_t start, std::size_t end, Kind kind) {
    if (!spans || start >= end)
        return;
    if (!spans->empty() && spans->back().kind == kind &&
        spans->back().start + spans->back().length == start)
        spans->back().length += end - start;
    else
        spans->push_back({start, end - start, kind});
}

// Record each consumed lexical step, including opening/closing delimiters. A
// transition into a string/comment owns its delimiter; interpolation bodies are
// ordinary code on the following step. No token storage is needed by counters.
struct Step {
    std::vector<Span>* spans;
    const Lexer& lexer;
    const std::size_t& position;
    std::size_t start, size;
    Kind kind;

    Step(std::vector<Span>* output, const Lexer& state, const std::size_t& at, std::size_t length)
        : spans{output},
          lexer{state},
          position{at},
          start{at},
          size{length},
          kind{state.block_depth    ? Kind::comment
               : !state.end.empty() ? Kind::string
                                    : Kind::code} {}

    ~Step() {
        if (!spans)
            return;
        if (kind == Kind::code || kind == Kind::plain) {
            if (lexer.block_depth)
                kind = Kind::comment;
            else if (!lexer.end.empty())
                kind = Kind::string;
        }
        emit(spans, start, std::min(position, size), kind);
    }
};

// Keep each delimiter search moving forward within one physical line. Without
// this cache, a distant quote gets searched again for every preceding escape.
struct CharSearch {
    char needle{0};
    std::size_t offset{0};
    bool initialized{false};

    std::size_t find(std::string_view text, char value, std::size_t from) {
        if (!initialized || needle != value || offset < from) {
            needle = value;
            initialized = true;
            offset = text.find(value, from);
        }
        return offset;
    }
};

// Lua and CMake bracket delimiters: [=[ ... ]=].
std::string bracket(std::string_view s, std::size_t& used, bool& limited) {
    if (s.empty() || s[0] != '[')
        return {};
    std::size_t i = 1;
    while (i < s.size() && s[i] == '=' && i < 256)
        ++i;
    if (i == 256 && i < s.size() && s[i] == '=')
        limited = true;
    if (i == s.size() || s[i] != '[')
        return {};
    used = i + 1;
    return "]" + std::string(i - 1, '=') + "]";
}

std::size_t opening_tag(std::string_view text, std::string_view name) {
    // Skip comments and other tags, including quoted attribute values containing '<'.
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text.substr(i).starts_with("<!--")) {
            auto close = text.find("-->", i + 4);
            if (close == text.npos)
                return text.npos;
            i = close + 2;
        } else if (text[i] == '<') {
            const auto tail = text.substr(i + 1);
            if (tail.starts_with(name) && (tail.size() == name.size() || space(tail[name.size()]) ||
                                           tail[name.size()] == '>'))
                return i;
            char quote = 0;
            for (++i; i < text.size(); ++i) {
                if (quote) {
                    if (text[i] == quote)
                        quote = 0;
                } else if (text[i] == '\'' || text[i] == '"')
                    quote = text[i];
                else if (text[i] == '>')
                    break;
            }
        }
    }
    return text.npos;
}

bool closing_tag(std::string_view text, std::string_view name) {
    const auto needle = "</" + std::string{name};
    auto at = text.find(needle);
    while (at != text.npos) {
        const auto end = at + needle.size();
        if (end < text.size() && (space(text[end]) || text[end] == '>' || text[end] == '/'))
            return true;
        at = text.find(needle, end);
    }
    return false;
}

std::string_view script_type(std::string_view attributes) {
    while (!attributes.empty()) {
        attributes = trim(attributes);
        auto end = attributes.find_first_of("= \t\r>/");
        if (end == 0 || end == attributes.npos)
            break;
        auto name = attributes.substr(0, end);
        attributes = trim(attributes.substr(end));
        if (!attributes.starts_with('='))
            continue;
        attributes = trim(attributes.substr(1));
        if (attributes.empty())
            break;
        const char quote = attributes.front();
        const bool quoted = quote == '\'' || quote == '"';
        if (quoted)
            attributes.remove_prefix(1);
        end = quoted ? attributes.find(quote) : attributes.find_first_of(" \t\r>");
        auto value = attributes.substr(0, end);
        if (name == "type")
            return value;
        if (end == attributes.npos)
            break;
        attributes.remove_prefix(end + (quoted ? 1U : 0U));
    }
    return {};
}
}  // namespace

const Language* named(std::string_view alias) {
    const auto name = lower(alias);
    for (const auto& lang : registry)
        if (word(lang.aliases, name))
            return &lang;
    return nullptr;
}

bool binary_extension(std::string_view filename) {
    const auto dot = filename.rfind('.');
    if (dot == filename.npos)
        return false;
    // Independently specified asset formats, not a source-language database.
    // Executable files bypass this filter so explicitly executable scripts may
    // still use an unusual suffix. SVG and other textual formats are not here.
    const auto ext = lower(filename.substr(dot + 1));
    return word(
        "png jpg jpeg gif webp avif ico bmp tif tiff woff woff2 ttf otf eot "
        "mp3 mp4 m4a m4v ogg wav flac webm mov avi pdf zip gz xz bz2 zst "
        "7z rar a so o obj exe dll class pyc wasm",
        ext);
}

const Language* detect(std::string_view filename, std::string_view first) {
    struct Index {
        std::unordered_map<std::string_view, const Language*> filenames, extensions;

        Index() {
            for (const auto& lang : registry) {
                for (auto [list, index] : {std::pair{lang.filenames, &filenames},
                                           std::pair{lang.extensions, &extensions}}) {
                    while (!list.empty()) {
                        const auto end = list.find(' ');
                        index->emplace(list.substr(0, end), &lang);
                        if (end == list.npos)
                            break;
                        list.remove_prefix(end + 1);
                    }
                }
            }
        }
    };

    static const Index index;
    if (const auto it = index.filenames.find(filename); it != index.filenames.end())
        return it->second;
    auto dot = filename.rfind('.');
    if (dot != filename.npos) {
        auto ext = filename.substr(dot + 1);
        if (ext == "C" || ext == "H")
            return named("cpp");
        // .ts can also be MPEG transport-stream; content validation still applies.
        const auto folded = lower(ext);
        if (const auto it = index.extensions.find(folded); it != index.extensions.end())
            return it->second;
    }
    if (first.starts_with("#!")) {
        first.remove_prefix(2);
        bool environment = false;
        while (!first.empty()) {
            first = trim(first);
            const auto end = first.find_first_of(" \t\r");
            auto token = first.substr(0, end);
            const auto slash = token.rfind('/');
            if (slash != token.npos)
                token.remove_prefix(slash + 1);
            if (!environment && token == "env")
                environment = true;
            else if (!(environment && (token.starts_with('-') || token.find('=') != token.npos))) {
                if (token == "python" ||
                    (token.starts_with("python") &&
                     token.substr(6).find_first_not_of("0123456789.") == token.npos))
                    return named("python");
                if (token == "node" || token == "nodejs")
                    return named("js");
                if (token == "ruby")
                    return named("ruby");
                if (token == "lua" ||
                    (token.starts_with("lua5") &&
                     token.substr(4).find_first_not_of("0123456789.") == token.npos))
                    return named("lua");
                if (word("sh bash dash zsh ksh", token))
                    return named("sh");
                break;
            }
            if (end == first.npos)
                break;
            first.remove_prefix(end + 1);
        }
    }
    return nullptr;
}

Counts Lexer::javascript_line(std::string_view text, std::vector<Span>* spans) {
    bool code = false, comment = false;
    bool jump_statement = false;
    CharSearch quotes, escapes, dollars;
    const bool blank = trim(text).empty();
    if (js_first && text.starts_with("#!")) {
        js_first = false;
        emit(spans, 0, text.size(), Kind::comment);
        return {0, 1, 0};
    }
    js_first = false;
    const auto push = [&](char close, JsKind kind) {
        if (js_context.size() == 256) {
            limited = true;
            return false;
        }
        js_context.push_back({close, kind});
        return true;
    };
    for (std::size_t i = 0; i < text.size() && !unsupported && !limited;) {
        Step step{spans, *this, i, text.size()};
        const auto rest = text.substr(i);
        if (block_depth) {
            comment = true;
            const auto at = text.find("*/", i);
            if (at == text.npos) {
                i = text.size();
                break;
            }
            i = at + 2;
            block_depth = 0;
            continue;
        }
        if (!end.empty()) {
            code = true;
            const char quote = end.front();
            if (escaped) {
                escaped = false;
                ++i;
            } else if (text[i] == '\\') {
                escaped = true;
                ++i;
            } else if (text[i] == quote) {
                end.clear();
                js_goal = JsGoal::value;
                js_statement = false;
                ++i;
            } else if (quote == '`' && rest.starts_with("${")) {
                if (!push('}', JsKind::interpolation))
                    break;
                end.clear();
                js_goal = JsGoal::expression;
                js_statement = false;
                i += 2;
            } else {
                auto next =
                    std::min(quotes.find(text, quote, i + 1), escapes.find(text, '\\', i + 1));
                if (quote == '`')
                    next = std::min(next, dollars.find(text, '$', i + 1));
                if (next == text.npos) {
                    i = text.size();
                    break;
                }
                i = next;
            }
            continue;
        }
        if (space(text[i])) {
            ++i;
            continue;
        }
        if (!jsx_stack.empty() && jsx_expr_depth == jsx_stack.back().base) {
            step.kind = Kind::plain;
            auto& frame = jsx_stack.back();
            if (!frame.children) {
                // JSX opening tag: comments between attributes are comments.
                if (rest.starts_with("//")) {
                    comment = true;
                    step.kind = Kind::comment;
                    i = text.size();
                    break;
                }
                if (rest.starts_with("/*")) {
                    block_depth = 1;
                    comment = true;
                    i += 2;
                    continue;
                }
                code = true;
                // JSX opening tag: attributes, expression values, then > or />.
                if (text[i] == '"' || text[i] == '\'') {
                    end.assign(1, text[i]);
                    escaped = false;
                    ++i;
                } else if (text[i] == '{') {
                    if (!push('}', JsKind::jsx_expr))
                        break;
                    ++jsx_expr_depth;
                    js_goal = JsGoal::expression;
                    js_statement = false;
                    ++i;
                } else if (text[i] == '>') {
                    frame.children = true;
                    ++i;
                } else if (text[i] == '/' && rest.size() > 1 && text[i + 1] == '>') {
                    jsx_stack.pop_back();
                    js_goal = JsGoal::value;
                    js_statement = false;
                    i += 2;
                } else {
                    ++i;
                }
                continue;
            }
            code = true;
            // JSX children: text, nested elements, expressions and closing tags.
            if (rest.starts_with("</")) {
                jsx_stack.pop_back();
                if (jsx_stack.empty()) {
                    js_goal = JsGoal::value;
                    js_statement = false;
                }
                i += 2;
                while (i < text.size() && text[i] != '>')
                    ++i;
                if (i < text.size())
                    ++i;
            } else if (text[i] == '<') {
                if (jsx_stack.size() == 256) {
                    limited = true;
                    break;
                }
                jsx_stack.push_back({false, jsx_expr_depth});
                ++i;
            } else if (text[i] == '{') {
                if (!push('}', JsKind::jsx_expr))
                    break;
                ++jsx_expr_depth;
                js_goal = JsGoal::expression;
                js_statement = false;
                ++i;
            } else {
                ++i;
            }
            continue;
        }
        if (rest.starts_with("//")) {
            comment = true;
            step.kind = Kind::comment;
            i = text.size();
            break;
        }
        if (rest.starts_with("/*")) {
            block_depth = 1;
            comment = true;
            i += 2;
            continue;
        }
        code = true;
        if (text[i] == '/') {
            if (js_goal == JsGoal::ambiguous) {
                unsupported = true;
                break;
            }
            if (js_goal == JsGoal::expression) {
                step.kind = Kind::string;
                bool in_class = false, escape = false, closed = false;
                for (++i; i < text.size();) {
                    const char c = text[i++];
                    if (escape)
                        escape = false;
                    else if (c == '\\')
                        escape = true;
                    else if (c == '[')
                        in_class = true;
                    else if (c == ']')
                        in_class = false;
                    else if (c == '/' && !in_class) {
                        closed = true;
                        break;
                    }
                }
                if (!closed) {
                    unsupported = true;
                    break;
                }
                const auto flags = i;
                while (i < text.size() && identifier(text[i]))
                    ++i;
                // Unicode-set regexps add nested character-class grammar.
                if (text.substr(flags, i - flags).find('v') != text.npos)
                    unsupported = true;
                js_goal = JsGoal::value;
            } else {
                i += rest.starts_with("/=") ? 2U : 1U;
                js_goal = JsGoal::expression;
            }
            js_statement = js_label = js_property = false;
            js_brace = JsKind::ambiguous;
            continue;
        }
        if (text[i] == '\'' || text[i] == '"' || text[i] == '`') {
            end.assign(1, text[i++]);
            escaped = false;
            js_goal = JsGoal::value;
            js_statement = js_label = js_property = false;
            js_brace = JsKind::ambiguous;
            continue;
        }
        const auto byte = static_cast<unsigned char>(text[i]);
        if (std::isalpha(byte) || text[i] == '_' || text[i] == '$' || byte >= 128) {
            const auto start = i++;
            while (i < text.size() && identifier(text[i]))
                ++i;
            const auto token = text.substr(start, i - start);
            const bool statement = js_statement, property = js_property;
            js_property = false;
            js_label = statement && !property;
            js_statement = false;
            js_brace = JsKind::ambiguous;
            if (!property && word("if while for with switch catch", token)) {
                js_control = true;
                js_goal = JsGoal::expression;
                js_label = false;
            } else if (!property && (token == "function" || token == "class")) {
                js_function = statement ? JsKind::function_decl : JsKind::function_expr;
                js_pending_function = token == "function";
                js_pending_class = token == "class";
                js_goal = JsGoal::expression;
                js_label = false;
            } else if (!property && word("else do try finally", token)) {
                js_statement = true;
                js_goal = JsGoal::expression;
                js_label = false;
            } else if (!property && word("break continue debugger", token)) {
                // These statements end at the physical newline (an optional
                // break/continue label does not turn the next slash into division).
                jump_statement = true;
                js_statement = true;
                js_goal = JsGoal::expression;
                js_label = false;
            } else if (!property &&
                       word("return throw yield await typeof void delete new in instanceof case",
                            token)) {
                js_goal = JsGoal::expression;
                js_label = false;
            } else if (!property && statement && word("export default async", token)) {
                js_statement = true;
                js_goal = JsGoal::expression;
                js_label = false;
            } else {
                js_goal = JsGoal::value;
                if (!js_pending_function && !js_pending_class && token != "await")
                    js_control = false;
            }
            continue;
        }
        if (std::isdigit(byte)) {
            ++i;
            while (i < text.size() && (identifier(text[i]) || text[i] == '.' ||
                                       ((text[i] == '+' || text[i] == '-') &&
                                        (text[i - 1] == 'e' || text[i - 1] == 'E'))))
                ++i;
            js_goal = JsGoal::value;
            js_statement = js_label = js_property = false;
            continue;
        }
        if (text[i] == '(') {
            const auto kind = js_control            ? JsKind::control
                              : js_pending_function ? js_function
                                                    : JsKind::paren;
            if (!push(')', kind))
                break;
            js_pending_function = js_control = false;
            js_goal = JsGoal::expression;
            js_statement = js_label = js_property = false;
            js_brace = JsKind::ambiguous;
        } else if (text[i] == '[') {
            if (!push(']', JsKind::bracket))
                break;
            js_goal = JsGoal::expression;
            js_statement = js_label = js_property = false;
        } else if (text[i] == '{') {
            auto kind = js_pending_class ? js_function : js_brace;
            if (kind == JsKind::ambiguous) {
                if (js_statement || js_control)
                    kind = JsKind::block;
                else if (js_goal == JsGoal::expression)
                    kind = JsKind::object;
            }
            if (!push('}', kind))
                break;
            js_pending_class = js_control = false;
            js_brace = JsKind::ambiguous;
            js_goal = JsGoal::expression;
            js_statement = kind != JsKind::object;
            js_label = js_property = false;
        } else if (text[i] == ')' || text[i] == ']' || text[i] == '}') {
            if (js_context.empty() || js_context.back().close != text[i]) {
                // Embedded examples can start midway through a construct. Only a
                // subsequent slash requires deciding the missing context.
                js_context.clear();
                js_goal = JsGoal::ambiguous;
                js_statement = js_label = js_property = false;
                ++i;
                continue;
            }
            const auto kind = js_context.back().kind;
            js_context.pop_back();
            js_statement = kind == JsKind::control || kind == JsKind::block ||
                           (text[i] == '}' && kind == JsKind::function_decl);
            js_goal = js_statement ? JsGoal::expression : JsGoal::value;
            js_brace =
                text[i] == ')' && (kind == JsKind::function_decl || kind == JsKind::function_expr)
                    ? kind
                    : JsKind::ambiguous;
            if (text[i] == '}' && kind == JsKind::ambiguous)
                js_goal = JsGoal::ambiguous;
            if (kind == JsKind::interpolation) {
                end = "`";
                escaped = false;
            } else if (kind == JsKind::jsx_expr) {
                --jsx_expr_depth;
            }
            js_label = js_property = false;
        } else if (rest.starts_with("=>")) {
            js_brace = JsKind::function_expr;
            js_goal = JsGoal::expression;
            js_statement = js_label = js_property = false;
            i += 2;
            continue;
        } else if (rest.starts_with("++") || rest.starts_with("--")) {
            // Prefix operators leave an expression open; postfix operators end a value.
            js_statement = js_label = js_property = false;
            i += 2;
            continue;
        } else if (rest.starts_with("<<") || rest.starts_with(">>") || rest.starts_with("<=") ||
                   rest.starts_with(">=")) {
            // Consume the whole operator: its second '<' is not JSX.
            const char direction = text[i++];
            while (i < text.size() && text[i] == direction)
                ++i;
            if (i < text.size() && text[i] == '=')
                ++i;
            js_goal = JsGoal::expression;
            js_statement = js_label = js_property = false;
            js_brace = JsKind::ambiguous;
            continue;
        } else if (text[i] == ';') {
            jump_statement = false;
            js_statement = true;
            js_goal = JsGoal::expression;
            js_label = js_property = false;
            js_brace = JsKind::ambiguous;
        } else if (text[i] == ':') {
            js_statement = js_label;
            js_goal = JsGoal::expression;
            js_label = js_property = false;
        } else if (text[i] == '.' && !rest.starts_with("...")) {
            js_property = true;
            js_statement = js_label = false;
            js_goal = JsGoal::value;
        } else {
            if (text[i] == '\\') {
                unsupported = true;
                break;
            }
            if (text[i] == '<' && js_goal == JsGoal::expression &&
                (language->name != "TypeScript" || jsx) && rest.size() > 1 &&
                (identifier(rest[1]) || rest[1] == '>')) {
                if (jsx_stack.size() == 256) {
                    limited = true;
                    break;
                }
                jsx_stack.push_back({false, jsx_expr_depth});
                js_goal = JsGoal::value;
                js_statement = js_label = js_property = false;
                js_brace = JsKind::ambiguous;
                ++i;
                continue;
            }
            // '!' after a value is a TypeScript non-null assertion, not a
            // prefix negation; the value is still a value, so a later slash
            // remains division rather than starting a regex.
            if (!(text[i] == '!' && js_goal == JsGoal::value))
                js_goal = JsGoal::expression;
            js_statement = js_label = js_property = false;
            js_brace = JsKind::ambiguous;
        }
        ++i;
    }
    if (!end.empty() && end != "`" && !escaped)
        unsupported = true;  // Ordinary JS strings require a closing quote or escaped newline.
    if (jump_statement) {
        js_statement = true;
        js_goal = JsGoal::expression;
    }
    escaped = false;  // A backslash-newline continues the string, not the next character's escape.
    return blank     ? Counts{0, 0, 1}
           : code    ? Counts{1, 0, 0}
           : comment ? Counts{0, 1, 0}
                     : Counts{1, 0, 0};
}

Counts Lexer::line(std::string_view text, std::vector<Span>* spans) {
    if (spans)
        spans->clear();
    const auto counts = scan_line(text, (limited || unsupported) ? nullptr : spans);
    if (spans && (limited || unsupported))
        spans->clear();
    return counts;
}

Counts Lexer::scan_line(std::string_view text, std::vector<Span>* spans) {
    const auto syntax = language->syntax;
    const auto stripped = trim(text);
    if (syntax == Syntax::java && text.find("\\u") != text.npos)
        unsupported = true;  // Unicode escape preprocessing can introduce comments/newlines.
    if (syntax == Syntax::js)
        return javascript_line(text, spans);
    CharSearch quotes, escapes, dollars, backticks, hashes, open_braces, close_braces;
    const bool continuation = shell_continued;
    shell_continued = false;
    if (!continuation)
        shell_word = false;
    if (!heredocs.empty() && !continuation && end.empty()) {
        auto candidate = text;
        auto& doc = heredocs.front();
        if (doc.tabs)
            while (!candidate.empty() && candidate.front() == '\t')
                candidate.remove_prefix(1);
        std::size_t slashes = 0;
        while (slashes < candidate.size() && candidate[candidate.size() - slashes - 1] == '\\')
            ++slashes;
        const bool join = !doc.quoted && slashes % 2 != 0;
        if (join)
            candidate.remove_suffix(1);
        bool closes = false;
        if (join || doc.joining) {
            if (!doc.impossible && doc.joined.size() + candidate.size() <= doc.delimiter.size())
                doc.joined.append(candidate);
            else
                doc.impossible = true;
            closes = !join && !doc.impossible && doc.joined == doc.delimiter;
            doc.joining = join;
            if (!join) {
                doc.joined.clear();
                doc.impossible = false;
            }
        } else
            closes = candidate == doc.delimiter;
        if (closes)
            heredocs.pop_front();
        emit(spans, 0, text.size(), Kind::string);
        return stripped.empty() ? Counts{0, 0, 1} : Counts{1, 0, 0};
    }
    if (syntax == Syntax::ruby && end.empty()) {
        const auto marker = [&](std::string_view value) {
            return text.starts_with(value) &&
                   (text.size() == value.size() || space(text[value.size()]));
        };
        if (ruby_comment || marker("=begin")) {
            ruby_comment = !marker("=end");
            emit(spans, 0, text.size(), Kind::comment);
            return stripped.empty() ? Counts{0, 0, 1} : Counts{0, 1, 0};
        }
    }
    if (yaml_indent >= 0 && !stripped.empty()) {
        const auto indent = text.find_first_not_of(' ');
        if (yaml_pending && indent > static_cast<std::size_t>(yaml_indent)) {
            yaml_indent = static_cast<int>(indent) - 1;
            yaml_pending = false;
        }
        if (indent > static_cast<std::size_t>(yaml_indent)) {
            emit(spans, 0, text.size(), Kind::string);
            return {1, 0, 0};
        }
        yaml_indent = -1;
        yaml_pending = false;
    }
    if (syntax == Syntax::markdown) {
        emit(spans, 0, text.size(), Kind::plain);
        return stripped.empty() ? Counts{0, 0, 1} : Counts{0, 1, 0};
    }
    if (syntax == Syntax::json) {
        emit(spans, 0, text.size(), Kind::plain);
        return stripped.empty() ? Counts{0, 0, 1} : Counts{1, 0, 0};
    }
    bool code = false, comment = false, python_fstring = false;
    if (syntax == Syntax::batch) {
        const auto folded = lower(stripped);
        if (folded.starts_with("::") ||
            (folded.starts_with("rem") && (folded.size() == 3 || space(folded[3])))) {
            emit(spans, 0, text.size(), Kind::comment);
            return {0, 1, 0};
        }
    }
    if (continued_comment) {
        continued_comment = text.ends_with('\\');
        emit(spans, 0, text.size(), Kind::comment);
        return stripped.empty() ? Counts{0, 0, 1} : Counts{0, 1, 0};
    }
    const bool slash = syntax == Syntax::c || syntax == Syntax::cpp || syntax == Syntax::rust ||
                       syntax == Syntax::js || syntax == Syntax::java || syntax == Syntax::csharp ||
                       syntax == Syntax::go || syntax == Syntax::php || syntax == Syntax::fsharp;
    const bool dash = syntax == Syntax::sql || syntax == Syntax::lua || syntax == Syntax::haskell;
    const bool nested = syntax == Syntax::rust || syntax == Syntax::sql;
    const bool hash = syntax == Syntax::python || syntax == Syntax::shell ||
                      syntax == Syntax::nix || syntax == Syntax::yaml || syntax == Syntax::toml ||
                      syntax == Syntax::cmake || syntax == Syntax::ruby || syntax == Syntax::make ||
                      syntax == Syntax::php || syntax == Syntax::powershell || syntax == Syntax::m4;
    for (std::size_t i = 0; i < text.size();) {
        Step step{spans, *this, i, text.size()};
        const auto rest = text.substr(i);
        if (block_depth) {
            comment = true;
            const auto next = block_nested
                                  ? std::min(text.find(block_open, i), text.find(block_end, i))
                                  : text.find(block_end, i);
            if (next == text.npos) {
                if ((syntax == Syntax::c || syntax == Syntax::cpp) && text.ends_with("*\\"))
                    unsupported = true;
                i = text.size();
                break;
            }
            if (next != i) {
                i = next;
                continue;
            }
            if (rest.starts_with(block_end)) {
                i += block_end.size();
                --block_depth;
            } else if (block_nested && rest.starts_with(block_open)) {
                ++block_depth;
                i += block_open.size();
            } else
                ++i;
            continue;
        }
        if (!end.empty()) {
            code = true;
            if (syntax == Syntax::shell)
                shell_word = true;
            if (lua_space_escape) {
                if (space(text[i])) {
                    ++i;
                    continue;
                }
                lua_space_escape = false;
            }
            if (!escaped) {
                auto next = quotes.find(text, end.front(), i);
                if (!raw && (!verbatim || backslash_verbatim))
                    next = std::min(next, escapes.find(text, '\\', i));
                if (fstring) {
                    next = std::min(next, open_braces.find(text, '{', i));
                    next = std::min(next, close_braces.find(text, '}', i));
                }
                if (syntax == Syntax::nix)
                    next = std::min(next, dollars.find(text, '$', i));
                if (syntax == Syntax::shell && end != "'") {
                    next = std::min(next, dollars.find(text, '$', i));
                    next = std::min(next, backticks.find(text, '`', i));
                }
                if (syntax == Syntax::ruby && end == "\"")
                    next = std::min(next, hashes.find(text, '#', i));
                if (next == text.npos) {
                    i = text.size();
                    break;
                }
                if (next != i) {
                    i = next;
                    continue;
                }
            }
            if (escaped) {
                escaped = false;
                ++i;
            } else if (fstring && (rest.starts_with("{{") || rest.starts_with("}}"))) {
                i += 2;  // Doubled braces are literal text in an f-string.
            } else if (fstring && text[i] == '{') {
                if (interpolations.size() == 256) {
                    limited = true;
                    break;
                }
                interpolations.push_back({end, raw, verbatim, multiline, fstring});
                end.clear();
                fstring = false;
                ++i;
            } else if (syntax == Syntax::nix && rest.starts_with("${")) {
                if (interpolations.size() == 256) {
                    limited = true;
                    break;
                }
                interpolations.push_back({end, raw, verbatim, multiline});
                end.clear();
                i += 2;
            } else if (syntax == Syntax::shell && end != "'" && rest.starts_with("$(")) {
                if (shell_subs.size() == 256) {
                    limited = true;
                    break;
                }
                const bool arithmetic = rest.starts_with("$((");
                shell_subs.push_back({end, raw, verbatim, multiline, arithmetic ? 2U : 1U});
                end.clear();
                i += arithmetic ? 3 : 2;
            } else if (syntax == Syntax::shell && end != "'" && rest.starts_with('`')) {
                if (shell_subs.size() == 256) {
                    limited = true;
                    break;
                }
                shell_subs.push_back({end, raw, verbatim, multiline, 0U, true});
                end.clear();
                ++i;
            } else if (syntax == Syntax::ruby && end == "\"" && rest.starts_with("#{")) {
                if (interpolations.size() == 256) {
                    limited = true;
                    break;
                }
                interpolations.push_back({end, raw, verbatim, multiline});
                end.clear();
                i += 2;
            } else if (syntax == Syntax::lua && !raw && rest.starts_with("\\z")) {
                lua_space_escape = true;
                i += 2;
            } else if (syntax == Syntax::nix && end == "''" && rest.starts_with("''") &&
                       rest.size() > 2 && (rest[2] == '\'' || rest[2] == '$' || rest[2] == '\\'))
                i += 3;
            else if (verbatim && rest.starts_with(end + end))
                i += 2 * end.size();
            else if (rest.starts_with(end)) {
                auto length = end.size();
                if (syntax == Syntax::toml && length == 3) {
                    while (length < rest.size() && rest[length] == end.front())
                        ++length;
                    if (length > 5)
                        unsupported = true;
                }
                i += length;
                if (end == "]]>")
                    in_tag = false;
                end.clear();
                fstring = false;
            } else if (!raw && (!verbatim || backslash_verbatim) && text[i] == '\\') {
                escaped = true;
                ++i;
            } else
                ++i;
            continue;
        }
        if (space(text[i])) {
            if (syntax == Syntax::shell)
                shell_word = false;
            ++i;
            continue;
        }
        std::size_t used = 0;
        if ((syntax == Syntax::cmake && text[i] == '#') ||
            (syntax == Syntax::lua && rest.starts_with("--"))) {
            const auto prefix = syntax == Syntax::cmake ? 1U : 2U;
            auto closing = bracket(rest.substr(prefix), used, limited);
            if (!closing.empty()) {
                block_end = closing;
                block_depth = 1;
                comment = true;
                i += prefix + used;
                continue;
            }
        }
        if ((slash && rest.starts_with("//")) || (dash && rest.starts_with("--")) ||
            (syntax == Syntax::lisp && text[i] == ';') ||
            (syntax == Syntax::erlang && text[i] == '%') ||
            (syntax == Syntax::fortran && text[i] == '!') ||
            (syntax == Syntax::basic && text[i] == '\'') ||
            (syntax == Syntax::m4 && rest.starts_with("dnl") &&
             (i == 0 || !identifier(text[i - 1])) &&
             (i + 3 == text.size() || !identifier(text[i + 3]))) ||
            (hash && text[i] == '#' && (syntax != Syntax::shell || !shell_word) &&
             (syntax != Syntax::yaml || i == 0 || space(text[i - 1])) &&
             (syntax != Syntax::php || !rest.starts_with("#[")))) {
            comment = true;
            continued_comment =
                (syntax == Syntax::c || syntax == Syntax::cpp) && text.ends_with('\\');
            step.kind = Kind::comment;
            i = text.size();
            break;
        }
        if (((slash || syntax == Syntax::css || syntax == Syntax::nix || syntax == Syntax::sql) &&
             rest.starts_with("/*")) ||
            ((syntax == Syntax::html || syntax == Syntax::xml) && rest.starts_with("<!--")) ||
            ((syntax == Syntax::haskell || syntax == Syntax::ocaml || syntax == Syntax::fsharp) &&
             (rest.starts_with("{-") || rest.starts_with("(*"))) ||
            (syntax == Syntax::powershell && rest.starts_with("<#")) ||
            (syntax == Syntax::jinja && rest.starts_with("{#"))) {
            if (rest.starts_with("<!--")) {
                block_open = "<!--";
                block_end = "-->";
                block_nested = false;
            } else if (rest.starts_with("{-")) {
                block_open = "{-";
                block_end = "-}";
                block_nested = true;
            } else if (rest.starts_with("(*")) {
                block_open = "(*";
                block_end = "*)";
                block_nested = true;
            } else if (rest.starts_with("<#")) {
                block_open = "<#";
                block_end = "#>";
                block_nested = false;
            } else if (rest.starts_with("{#")) {
                block_open = "{#";
                block_end = "#}";
                block_nested = false;
            } else {
                block_open = "/*";
                block_end = "*/";
                block_nested = nested;
            }
            block_depth = 1;
            comment = true;
            i += block_open.size();
            continue;
        }
        code = true;
        if (syntax == Syntax::make && text[i] == '\\') {
            // A backslash escapes the next character (e.g. \# or \$) or, at end
            // of line, continues the logical line.
            i += i + 1 < text.size() ? 2U : 1U;
            continue;
        }
        if (!interpolations.empty()) {
            if (text[i] == '{') {
                ++interpolations.back().braces;
                ++i;
                continue;
            }
            if (text[i] == '}') {
                auto& frame = interpolations.back();
                if (frame.braces)
                    --frame.braces;
                else {
                    end = std::move(frame.end);
                    raw = frame.raw;
                    verbatim = frame.verbatim;
                    multiline = frame.multiline;
                    fstring = frame.fstring;
                    interpolations.pop_back();
                }
                ++i;
                continue;
            }
        }
        if (syntax == Syntax::shell) {
            if (!shell_subs.empty()) {
                if (shell_subs.back().backtick) {
                    if (text[i] == '`') {
                        auto& frame = shell_subs.back();
                        end = std::move(frame.end);
                        raw = frame.raw;
                        verbatim = frame.verbatim;
                        multiline = frame.multiline;
                        shell_subs.pop_back();
                        shell_word = true;
                        ++i;
                        continue;
                    }
                } else {
                    if (text[i] == '(') {
                        ++shell_subs.back().depth;
                        shell_word = false;
                        ++i;
                        continue;
                    }
                    if (text[i] == ')') {
                        auto& frame = shell_subs.back();
                        const bool closing = --frame.depth == 0;
                        if (closing) {
                            end = std::move(frame.end);
                            raw = frame.raw;
                            verbatim = frame.verbatim;
                            multiline = frame.multiline;
                            shell_subs.pop_back();
                        }
                        shell_word = closing;
                        ++i;
                        continue;
                    }
                }
            }
            if (rest.starts_with("$(")) {
                if (shell_subs.size() == 256) {
                    limited = true;
                    break;
                }
                const bool arithmetic = rest.starts_with("$((");
                shell_subs.push_back({std::string{}, false, false, false, arithmetic ? 2U : 1U});
                shell_word = true;
                i += arithmetic ? 3 : 2;
                continue;
            }
            if (rest.starts_with('`')) {
                if (shell_subs.size() == 256) {
                    limited = true;
                    break;
                }
                shell_subs.push_back({std::string{}, false, false, false, 0U, true});
                shell_word = true;
                ++i;
                continue;
            }
            if (text[i] == '\\') {
                if (i + 1 == text.size()) {
                    shell_continued = true;
                    ++i;
                } else {
                    shell_word = true;
                    i += 2;
                }
                continue;
            }
            shell_word = std::string_view{";|&()<>"}.find(text[i]) == std::string_view::npos;
            if (rest.starts_with("$'")) {
                end = "'";
                raw = verbatim = escaped = backslash_verbatim = false;
                multiline = true;
                i += 2;
                continue;
            }
        }
        if (syntax == Syntax::nix &&
            (std::isalpha(static_cast<unsigned char>(text[i])) || text[i] == '_')) {
            do {
                ++i;
            } while (i < text.size() && (identifier(text[i]) || text[i] == '-' || text[i] == '\''));
            continue;
        }
        if ((syntax == Syntax::c || syntax == Syntax::cpp) && rest == "\\" && i > 0 &&
            (text[i - 1] == '/' || text[i - 1] == '*'))
            unsupported = true;
        if (syntax == Syntax::ruby && rest.starts_with("<<") && rest.size() > 2 &&
            (rest[2] == '-' || rest[2] == '~' || rest[2] == '\'' || rest[2] == '"' ||
             identifier(rest[2]))) {
            // Ruby heredoc: <<END, <<'END', <<"END", <<~END, <<-END.
            std::size_t j = 2;
            const bool tabs = rest[j] == '-' || rest[j] == '~';
            if (tabs)
                ++j;
            std::string delimiter;
            bool quoted = false;
            char quote = 0;
            while (j < rest.size() && delimiter.size() <= 256) {
                const char c = rest[j];
                if (!quote && !identifier(c) && c != '\'' && c != '"')
                    break;
                if (c == quote)
                    quote = 0;
                else if (!quote && (c == '\'' || c == '"')) {
                    quoted = true;
                    quote = c;
                } else
                    delimiter += c;
                ++j;
            }
            if (quote || delimiter.empty())
                unsupported = true;
            else if (delimiter.size() <= 256 && heredocs.size() < 64)
                heredocs.push_back({delimiter, tabs, quoted, {}, false, false});
            else
                limited = true;
            step.kind = Kind::string;
            i += j;
            continue;
        }
        if (syntax == Syntax::ruby && rest.size() >= 3 && rest[0] == '%' &&
            std::string_view{"qQwWiIrxs"}.find(rest[1]) != std::string_view::npos &&
            !identifier(rest[2])) {
            // Ruby percent literal: %q{...}, %w[...], %r/.../, etc.
            const char open = rest[2];
            const char close = open == '('   ? ')'
                               : open == '[' ? ']'
                               : open == '{' ? '}'
                               : open == '<' ? '>'
                                             : open;
            end = std::string(1, close);
            raw = multiline = true;
            i += 3;
            continue;
        }
        if (syntax == Syntax::ruby && text[i] == '`') {
            end = "`";
            raw = multiline = true;
            ++i;
            continue;
        }
        if (syntax == Syntax::ruby && text[i] == '/') {
            std::size_t k = i;
            while (k > 0 && space(text[k - 1]))
                --k;
            const char previous = k == 0 ? '\0' : text[k - 1];
            // A slash after an operator, open delimiter or at the start of an
            // expression begins a regex; otherwise it is division.
            if (previous == '\0' || std::string_view{"=([]{};,:.!~&|?<>+-*%^"}.find(previous) !=
                                        std::string_view::npos) {
                end = "/";
                raw = multiline = false;
                ++i;
                continue;
            }
        }
        if (syntax == Syntax::python && (i == 0 || !identifier(text[i - 1]))) {
            const auto prefix = rest.substr(0, std::min(std::size_t{3}, rest.size()));
            const auto quote = prefix.find_first_of("\"'");
            if (quote != prefix.npos && quote > 0) {
                const auto letters = lower(prefix.substr(0, quote));
                if (word("b br f fr r rb rf t tr rt u", letters)) {
                    python_fstring = letters.find_first_of("ft") != letters.npos;
                    step.kind = Kind::string;
                    i += quote;
                    continue;
                }
            }
        }
        if (syntax == Syntax::csharp && (rest.starts_with("$\"") || rest.starts_with("$@\"") ||
                                         rest.starts_with("@$\"") || rest.starts_with("$$")))
            unsupported = true;
        if (syntax == Syntax::html || syntax == Syntax::xml) {
            if (text[i] == '<')
                in_tag = true;
            else if (text[i] == '>')
                in_tag = false;
            if (!in_tag && (text[i] == '\'' || text[i] == '"')) {
                ++i;
                continue;
            }
        }
        if (syntax == Syntax::yaml &&
            (text[i] == '\'' || text[i] == '"' || text[i] == '|' || text[i] == '>') &&
            !yaml_value(text.substr(0, i))) {
            // A quote/pipe inside a plain scalar is text. Skip to a possible
            // scalar boundary instead of reexamining its entire prefix per quote.
            i = text.find_first_of("#,[]{}", i + 1);
            if (i == text.npos)
                break;
            continue;
        }
        raw = verbatim = multiline = escaped = backslash_verbatim = false;
        if (syntax == Syntax::xml && rest.starts_with("<![CDATA[")) {
            end = "]]>";
            raw = multiline = true;
            i += 9;
            continue;
        }
        if ((syntax == Syntax::cpp || syntax == Syntax::c) && rest.starts_with("R\"")) {
            auto open = rest.find('(', 2);
            if (open != rest.npos && open <= 18 &&
                rest.substr(2, open - 2).find_first_of(" \\\t\r)") == rest.npos) {
                end = ")" + std::string{rest.substr(2, open - 2)} + "\"";
                raw = multiline = true;
                i += open + 1;
                continue;
            }
        }
        if (syntax == Syntax::rust &&
            (rest.starts_with('r') || rest.starts_with("br") || rest.starts_with("cr"))) {
            std::size_t j = rest[0] == 'r' ? 1 : 2;
            const auto start = j;
            while (j < rest.size() && rest[j] == '#' && j - start < 256)
                ++j;
            if (j < rest.size() && rest[j] == '"') {
                end = "\"" + std::string(j - start, '#');
                raw = multiline = true;
                i += j + 1;
                continue;
            }
        }
        if ((syntax == Syntax::cmake || syntax == Syntax::lua) &&
            !(end = bracket(rest, used, limited)).empty()) {
            raw = multiline = true;
            i += used;
            continue;
        }
        if (syntax == Syntax::sql && (text[i] == 'E' || text[i] == 'e') && rest.size() > 1 &&
            rest[1] == '\'' && (i == 0 || !identifier(text[i - 1]))) {
            end = "'";
            multiline = verbatim = backslash_verbatim = true;
            i += 2;
            continue;
        }
        if (syntax == Syntax::sql && text[i] == '$' && (i == 0 || !identifier(text[i - 1]))) {
            auto j = rest.find('$', 1);
            if (j != rest.npos &&
                (j == 1 || std::isalpha(static_cast<unsigned char>(rest[1])) || rest[1] == '_') &&
                rest.substr(1, j - 1).find_first_not_of(
                    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") ==
                    rest.npos) {
                if (j > 256) {
                    limited = true;
                    break;
                }
                end = std::string{rest.substr(0, j + 1)};
                raw = multiline = true;
                i += j + 1;
                continue;
            }
        }
        if (syntax == Syntax::shell && rest.starts_with("<<<")) {
            i += 3;  // Here-string operator: not a heredoc delimiter.
            continue;
        }
        if (syntax == Syntax::shell && rest.starts_with("<<") && !rest.starts_with("<<<")) {
            const auto before = text.substr(0, i);
            const auto arithmetic = before.rfind("((");
            const auto close = before.rfind("))");
            if (arithmetic != before.npos && (close == before.npos || arithmetic > close)) {
                i += 2;
                continue;
            }
            std::size_t j = 2;
            bool tabs = j < rest.size() && rest[j] == '-';
            if (tabs)
                ++j;
            while (j < rest.size() && space(rest[j]))
                ++j;
            std::string delimiter;
            bool has_delimiter = false, quoted = false;
            char quote = 0;
            while (j < rest.size() && delimiter.size() <= 256) {
                char c = rest[j];
                if (!quote &&
                    (space(c) || std::string_view{";|&()<>"}.find(c) != std::string_view::npos))
                    break;
                has_delimiter = true;
                if (c == quote)
                    quote = 0;
                else if (!quote && (c == '\'' || c == '"')) {
                    quoted = true;
                    quote = c;
                } else if (c == '\\' && quote != '\'' && j + 1 < rest.size()) {
                    quoted = true;
                    delimiter += rest[++j];
                } else
                    delimiter += c;
                ++j;
            }
            if (quote)
                unsupported = true;
            if (has_delimiter) {
                if (delimiter.size() <= 256 && heredocs.size() < 64)
                    heredocs.push_back({delimiter, tabs, quoted, {}, false, false});
                else
                    limited = true;
            }
            if (has_delimiter)
                step.kind = Kind::string;
            i += std::max(j, std::size_t{2});
            continue;
        }
        if (syntax == Syntax::yaml && (text[i] == '|' || text[i] == '>') &&
            yaml_value(text.substr(0, i))) {
            yaml_indent = static_cast<int>(text.find_first_not_of(' '));
            yaml_pending = true;
            for (std::size_t j = 1; j < rest.size() && j <= 2; ++j) {
                if (rest[j] >= '1' && rest[j] <= '9') {
                    yaml_indent += rest[j] - '1';
                    yaml_pending = false;
                    break;
                }
                if (rest[j] != '+' && rest[j] != '-')
                    break;
            }
        }
        if (syntax == Syntax::nix && rest.starts_with("''")) {
            end = "''";
            raw = multiline = true;
            i += 2;
            continue;
        }
        if (syntax == Syntax::csharp && rest.starts_with("@\"")) {
            end = "\"";
            verbatim = multiline = true;
            i += 2;
            continue;
        }
        if ((syntax == Syntax::python || syntax == Syntax::toml || syntax == Syntax::java ||
             syntax == Syntax::csharp) &&
            (rest.starts_with("\"\"\"") ||
             ((syntax == Syntax::python || syntax == Syntax::toml) && rest.starts_with("'''")))) {
            std::size_t length = 3;
            if (syntax == Syntax::csharp)
                while (length < rest.size() && rest[length] == '"')
                    ++length;
            end = std::string(length, text[i]);
            multiline = true;
            raw = syntax == Syntax::csharp || (syntax == Syntax::toml && text[i] == '\'');
            fstring = syntax == Syntax::python && python_fstring;
            python_fstring = false;
            i += length;
            continue;
        }
        // Rust lifetimes and C++ digit separators are not character literals.
        if (text[i] == '\'' && ((syntax == Syntax::rust &&
                                 !(rest.size() >= 3 && (rest[2] == '\'' || rest[1] == '\\'))) ||
                                ((syntax == Syntax::cpp || syntax == Syntax::c) && i > 0 &&
                                 std::isalnum(static_cast<unsigned char>(text[i - 1]))))) {
            ++i;
            continue;
        }
        if ((text[i] == '"' && syntax != Syntax::make && syntax != Syntax::batch &&
             syntax != Syntax::m4) ||
            (text[i] == '\'' && syntax != Syntax::json && syntax != Syntax::nix &&
             syntax != Syntax::make && syntax != Syntax::lisp && syntax != Syntax::batch &&
             syntax != Syntax::m4) ||
            (text[i] == '`' && (syntax == Syntax::js || syntax == Syntax::go ||
                                syntax == Syntax::shell || syntax == Syntax::sql))) {
            end = std::string(1, text[i]);
            multiline = syntax == Syntax::html || syntax == Syntax::xml ||
                        syntax == Syntax::shell || syntax == Syntax::sql || syntax == Syntax::nix ||
                        syntax == Syntax::toml || syntax == Syntax::yaml ||
                        syntax == Syntax::ruby ||
                        (text[i] == '`' && (syntax == Syntax::go || syntax == Syntax::js));
            raw = syntax == Syntax::html || syntax == Syntax::xml ||
                  (syntax == Syntax::go && text[i] == '`') ||
                  ((syntax == Syntax::shell || syntax == Syntax::toml) && text[i] == '\'');
            verbatim = syntax == Syntax::sql || (syntax == Syntax::yaml && text[i] == '\'');
            fstring = syntax == Syntax::python && python_fstring;
            python_fstring = false;
            ++i;
            continue;
        }
        ++i;
    }
    // Blank physical lines remain blank even inside multiline strings/comments.
    if (stripped.empty())
        return {0, 0, 1};
    if (syntax == Syntax::shell && !end.empty())
        shell_continued = true;
    if (!multiline && !escaped && !lua_space_escape) {
        end.clear();
        fstring = false;
    }
    escaped = false;
    return code ? Counts{1, 0, 0} : comment ? Counts{0, 1, 0} : Counts{0, 0, 1};
}

FileLexer::FileLexer(const Language* language, std::string_view filename) : parent{language} {
    counts[""] = {};
    const auto dot = filename.rfind('.');
    if (dot != filename.npos) {
        const auto ext = lower(filename.substr(dot + 1));
        parent.jsx = ext == "jsx" || ext == "tsx";
    }
}

void FileLexer::line(std::string_view text) {
    auto stripped = trim(text);
    if (parent.language->syntax == Syntax::markdown) {
        auto indent = text.find_first_not_of(' ');
        if (indent <= 3 && !stripped.empty() && (stripped[0] == '`' || stripped[0] == '~')) {
            std::size_t n = 0;
            while (n < stripped.size() && stripped[n] == stripped[0])
                ++n;
            if (!fence && n >= 3) {
                fence = stripped[0];
                fence_length = n;
                auto info = trim(stripped.substr(n));
                auto alias = info.substr(0, info.find_first_of(" \t"));
                if (const auto* lang = named(alias); lang && lang->syntax != Syntax::markdown) {
                    child = std::make_unique<Lexer>(lang);
                    const auto label = lower(alias);
                    child->jsx = label == "jsx" || label == "tsx";
                }
                add(counts[""], parent.line(text));
                return;
            }
            if (fence == stripped[0] && n >= fence_length && trim(stripped.substr(n)).empty()) {
                fence = 0;
                child.reset();
                add(counts[""], parent.line(text));
                return;
            }
        }
        if (child) {
            add(counts[std::string{child->language->name}], child->line(text));
            return;
        }
    }
    if (parent.language->syntax == Syntax::html) {
        const auto folded = lower(stripped);
        if (!html_tag.empty()) {
            if (closing_tag(folded, html_tag)) {
                html_tag.clear();
                child.reset();
                add(counts[""], {1, 0, 0});
                return;
            }
            if (child) {
                add(counts[std::string{child->language->name}], child->line(text));
                return;
            }
        } else if (!parent.block_depth && parent.end.empty() && !parent.in_tag) {
            for (const auto tag : {std::string_view{"script"}, std::string_view{"style"}}) {
                auto open = opening_tag(folded, tag);
                if (open == folded.npos)
                    continue;
                auto tail = std::string_view{folded}.substr(open + tag.size() + 1);
                if (!tail.empty() && !(space(tail.front()) || tail.front() == '>'))
                    continue;
                if (tail.find('>') == tail.npos) {
                    unsupported = true;
                    break;
                }
                if (closing_tag(folded, tag))
                    break;
                html_tag = tag;
                const Language* lang = named(tag == "style" ? "css" : "js");
                const auto type = script_type(tail);
                if (type == "application/json" || type.ends_with("+json") || type == "importmap" ||
                    type == "speculationrules")
                    lang = named("json");
                else if (type == "text/typescript" || type == "application/typescript")
                    lang = named("ts");
                else if (!type.empty() && type != "module" && type != "text/javascript" &&
                         type != "application/javascript" && type != "text/ecmascript" &&
                         type != "application/ecmascript" && tag == "script")
                    lang = nullptr;
                if (lang)
                    child = std::make_unique<Lexer>(lang);
                break;
            }
        }
    }
    add(counts[""], parent.line(text));
}
}  // namespace rummage::source
