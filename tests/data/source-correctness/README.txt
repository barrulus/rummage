Independent lexical audit
=========================
expectations.txt: filename code comment blank status

Expected classifications were hand-labelled when writing these fixtures, before
running the engine. They are not snapshots of this or any other counter's output.
A line containing code wins over a comment; whitespace-only physical lines are
blank even inside strings/comments. Markdown prose/fence boundaries are comments;
HTML script/style boundary lines belong to HTML. Embedded counts have disjoint
ownership. The test checks totals, physical-file counts and aggregation invariants.
Files with status syntax must be omitted entirely with CodeIssue::syntax.

Coverage: all 89 registered languages, plus explicit unsupported constructs.
identifiers.nix: apostrophes are identifier characters, not string delimiters.
interpolation.nix: escaped indented interpolation, nested strings and comments.
escaped.sh: escaped quote/hash, continued word and ANSI-C quoting.
heredoc.sh: joined unquoted delimiter, quoted body and continued opening command.
substitution.sh: command substitution inside double quotes, including nested
substitutions and quoted '#' text.
unquoted-substitution.sh: unquoted substitution, arithmetic expansion, and
arithmetic containing a nested command substitution.
regexp.js: regex after control parentheses/blocks, division after calls/objects,
functions and arrows; shift operators must not trigger JSX detection.
jumps.js: newline-terminated break/continue/debugger statements before regexes.
templates.js: comments inside nested template expression bodies versus string text.
markup.jsx/.tsx: JSX text ('/*' and '//' are literal) versus comments inside {…} expressions.
controls.py: a literal ESC byte in a valid string is not binary.
fstring.py: replacement fields with nested quotes, doubled braces, format
specs with nested widths, raw and nested f-strings, and a multiline f-string
whose text contains a '#'. Same-quote nesting (PEP 701, Python 3.12+) is covered
separately by code_report_test.cpp rather than this ast-validated corpus.
quotes.toml: four/five closing quotes retain one/two literal quotes.
scalars.yaml: plain quotes/pipes versus explicit/inferred block indentation.
quotes.sql: E-string escapes, dollar tags and nested comments.
whitespace.lua: whitespace spanning physical lines after a backslash-z escape.
block.rb: column-zero =begin/=end comments.
heredoc.rb: a Ruby heredoc whose body contains a '#' that is text, not a comment.
interpolation.rb: a Ruby #{…} interpolation inside a double-quoted string.
percent.rb: a Ruby %q{…} percent literal whose '#' is text.
regexp.rb: a Ruby /…/ regex whose '#' is text, not a comment.
opencl.cl: a C-family kernel with // and /* */ comments.
shader.glsl: a GLSL fragment shader with preprocessor and comments.
Makefile: assignments, a tab-indented recipe, $(VAR) references and comments.
php.php: //, # and /* */ comments, a #[Attribute] annotation and strings.
stats.r: # comments, assignment and a trailing comment.
example.hs/.clj/.erl/.f90/.vb: the five additional comment styles (--/{- -},
;, %, ! and ').
example.ml/.fs/.bat: (* *) blocks, // with (* *) blocks, and ::/rem comments.
example.ps1/.j2/configure.ac: <# #> blocks, {# #} blocks, and dnl/# comments.
Other fixtures exercise ordinary/raw/multiline quoting and embedded ownership.

The Python, TOML, Bash, JavaScript and Nix fixtures were additionally accepted by
Python ast/tomllib, bash -n, node --check and nix-instantiate --parse respectively
on the validation host. These tools validate fixture syntax only; tests do not
require them or any external source counter.

Grammar references (implementation and fixtures independently authored):
https://nix.dev/manual/nix/2.25/language/identifiers
https://nix.dev/manual/nix/2.25/language/string-literals
https://www.gnu.org/software/bash/manual/bash.html
https://tc39.es/ecma262/2026/multipage/ecmascript-language-lexical-grammar.html
https://toml.io/en/v1.0.0
https://www.lua.org/manual/5.4/manual.html

This is a bounded regression corpus, not a claim of complete language grammar
coverage. See docs/insights.md for supported constructs and known limitations.
