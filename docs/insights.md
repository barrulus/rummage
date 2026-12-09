# Folder Insights

[Documentation](README.md) · [Using rummage](usage.md) · [Shortcuts](shortcuts.md)

See what a folder contains with file-type breakdowns, Iris rings, a Space map,
largest files, modification ages and source-language statistics.

## Open Insights

Use the **Insights** icon in the shared filter bar and choose a view,
press **Ctrl+Alt+I**, or choose **Insights…** from the
command palette or a folder's context menu, or use the information-pane button. A single selected
folder is inspected; otherwise the current folder is used. This view is available
for local folders in the browser, outside Trash, archives and file-picker mode.
Insights opens in a dedicated tab, leaving the original file-browsing tab and its
selection intact. Switch tabs to return to browsing; close the insights tab with
its × or Ctrl+W. Choosing a Place or bookmark while insights is active recentres
the graphs on that folder. The information/preview pane is hidden in insights,
leaving the full content width for graphs and file results.

## Views and navigation

The **Insights** icon opens a menu with **Types**, **Map**, **Iris**, **Largest**,
**Age** and **Languages**. While Insights is active, the menu also contains
**Size by: Size / Count** for applicable views and the **Subfolders** and
**Hidden files** toggles. Press the Insights shortcut again while an Insights tab
is active to open this menu with the keyboard. The choices are also searchable
in the command palette. These settings follow the active pane. Navigate with
the breadcrumb above the content; Insights has no separate location bar.
Numeric columns are right-aligned with fixed-width digits. Proportional row
fills make quantities comparable without relying on tiny underlines.

Map and Iris give folders distinct, stable colours, matched by their table bars.
Outer Iris rings retain their branch’s hue with lighter shades at each depth.
The multicolour Folders key denotes these branch colours; individual files and
file-type results use the category palette for documents, code, images, audio,
video, archives and other files. Age uses an ordered colour scale. Hover links
chart segments and their rows in both directions. Tiny map entries share a More tile; labels that cannot fit are hidden,
with the full name and amount shown in the chart's hover caption. The list remains
scrollable, with a total item count rather than page navigation.

- **Types** groups regular files by filename extension, ignoring ASCII case.
  PDF, DOC, DOCX and MD remain separate; common compound archive suffixes such as
  `.tar.gz` stay together. Extensionless files have their own row. This classifies
  names without reading file contents; it does not verify the actual format.
  With more than twelve types, the overview retains up to twelve leading types
  contributing at least 1% of the active measure and groups the remainder into
  **Other**. Select Other to browse all its types, then a type to see its files.
  No files or measured bytes are discarded by grouping.
- **Size by: Size / Count** changes ordering, proportions and treemap areas using
  the same scan. File size is selected initially. Click any table-column header to
  sort it; click again to reverse the direction. **Sort By** offers the same columns
  and ascending/descending options. Source columns include Files, Lines, Code,
  Comments and Blanks; embedded languages stay grouped with their parent. Sorting
  preserves the selected file. Wide type tables show percentages
  of the current scope (of the files counted so far when incomplete).
- **Subfolders** and **Hidden files** define the scan scope. Hidden files
  initially follow the browser's setting. Changing either option starts a new scan.
- Select a type to list its exact matches. Single-click a matching file to select
  it in place.
  Double-click or press Enter to open it; Space opens Quick Look. The normal context
  menu, copy/cut commands, drag-out and F2 inline rename act on that file without
  leaving insights. Ctrl/Shift selection and Ctrl+A operate on results in the
  selected file’s parent folder, as in the expandable details view.
  **Map** shows immediate children weighted by their total
  file count or size; select a folder to drill into it. The accompanying scrollable
  list also includes zero-sized entries and items too small to label on the map.
  Colored tiles represent folders; files use their file-type icons. Selecting a
  file selects it in place; double-click opens it. Icon sizes are capped for
  readability; use the size labels and list bars for exact comparisons.
- **Iris** is a sunburst inspired by [Luciole](https://github.com/Excelsies/luciole).
  The centre is the current folder and goes **Up** when clicked. Three rings show
  children, grandchildren and great-grandchildren: every child stays inside its
  parent's angular span. File branches end where the file appears. Size or count
  controls the angles; unmeasured folders and zero values get no invented area.
  Select a folder at any depth to drill in. Selecting a deeper file brings its
  containing folder and file selection into the same insights tab.
  The graph caps individual segments and combines tiny portions into **More**;
  selecting More brings the remaining entries into the scrollable list. Charts
  keep metric order when the list is sorted. Filtering selects the top-level
  branches and includes their descendants. The diagram is bounded to 256 segments;
  drill down to explore branches beyond its three displayed levels or segment budget.
  Navigation and measure changes animate with the app's motion and reduced-motion
  settings. Partial scans show only measured proportions.
- **Largest** ranks individual files across the scope by logical size, with
  proportional bars and relative paths. Select one to inspect it or use its normal
  file actions.
- **Age** groups file modification times into the last 24 hours, 1–7 days,
  7–30 days, 30–365 days, over a year, and future dates. These are elapsed periods
  relative to the scan time, not calendar dates. Switch between count and size;
  select a group to list its files.
- **Languages** analyzes source files within Rummage
  and shows files, lines, code, comments and blanks, with a stacked composition
  graph. Embedded languages (such as Python in Markdown) appear indented under
  their parent; their lines are counted separately, while the overall file total
  counts physical source files once. Select a language to see its source files.
- **Back**, **Backspace**, or **Alt+Left** retraces your visits, including type matches.
  **Alt+Up** opens the parent folder. Click a breadcrumb to jump to an ancestor,
  or press **Alt+D** to edit the breadcrumb path and recentre Insights.
  **Tab**, **Shift+Tab**, arrows and **Enter** operate controls and file rows.
  The wheel, touchpad, scrollbar and **Page Up/Down** scroll results.
  **Escape** dismisses the menu or returns from matching files to their
  previous graph; it leaves the insights tab open.

Switching tabs preserves the open insight, selection, location, measurement,
scroll position and scan options. A newly opened insights tab starts at the
selected folder; hidden files initially follow the browser setting.

## Source statistics

Source analysis starts only when you open **Languages** or **Source statistics…**
from the information pane. The pane then shows the **Last source analysis** for
that folder. Refresh the analysis after edits; the summary is a snapshot, not live
indexing. Analysis runs on the existing worker pool and requires no external executable.
**Stop** keeps completed files and marks the result partial. Closing, navigating or
refreshing cancels the old scan; obsolete results cannot replace the current view.

### Languages and detection

| Language | Extensions and special filenames |
| --- | --- |
| C | `.c`, `.h` |
| C++ | `.cpp`, `.cxx`, `.cc`, `.hpp`, `.hxx`, `.hh`, `.ipp`, `.tpp`, uppercase `.C`, `.H` |
| Rust | `.rs` |
| Python | `.py`, `.pyi`, `.pyw`, `SConstruct`, `SConscript` |
| JavaScript | `.js`, `.mjs`, `.cjs`, `.jsx` |
| TypeScript | `.ts`, `.mts`, `.cts`, `.tsx` |
| Java / C# / Go | `.java` / `.cs` / `.go` |
| Shell | `.sh`, `.bash`, `.zsh`, `.ksh`, `.bashrc`, `.bash_profile`, `.profile`, `.zshrc` |
| Nix | `.nix` |
| HTML / CSS | `.html`, `.htm` / `.css` |
| Markdown | `.md`, `.markdown`, `.mdown` |
| JSON | `.json`, `.ipynb` (notebook JSON, not its cells) |
| YAML / TOML | `.yaml`, `.yml` / `.toml`, `Cargo.lock` |
| XML | `.xml`, `.xsd`, `.xsl`, `.xslt`, `.svg`, `.ui`, `.glade` |
| SQL | `.sql` |
| CMake | `.cmake`, `CMakeLists.txt` |
| Ruby / Lua | `.rb`, `.rake`, `.gemspec`, `Gemfile`, `Rakefile` / `.lua`, `.luau` |
| OpenCL / GLSL / HLSL / Metal | `.cl`, `.opencl` / `.glsl`, `.vert`, `.frag`, `.comp`, `.geom`, `.tesc`, `.tese`, `.mesh`, `.task`, ray-tracing stages / `.hlsl`, `.fx`, `.fxh`, `.hlsli` / `.metal` |
| Makefile | `Makefile`, `makefile`, `GNUmakefile`, `.mk`, `.make`, `.mak` |
| Kotlin / Scala | `.kt`, `.kts` / `.scala` |
| Swift / Dart / Zig | `.swift` / `.dart` / `.zig` |
| Objective-C++ | `.mm` |
| R / Elixir / PHP | `.r`, `.R` / `.ex`, `.exs` / `.php`, `.phtml` |
| CUDA / Verilog / Solidity / Vala / Odin / Protobuf | `.cu`, `.cuh` / `.v`, `.vh`, `.sv`, `.svh` / `.sol` / `.vala`, `.vapi` / `.odin` / `.proto` |
| Cython / Julia / Crystal / Nim | `.pyx`, `.pxd`, `.pxi` / `.jl` / `.cr` / `.nim`, `.nims` |
| PowerShell / Tcl / Awk / Perl / CoffeeScript | `.ps1`, `.psm1`, `.psd1` / `.tcl` / `.awk` / `.pl`, `.pm`, `.t` / `.coffee` |
| Haskell / Elm / PureScript / VHDL | `.hs`, `.lhs` / `.elm` / `.purs` / `.vhd`, `.vhdl` |
| Lisp / Clojure / Scheme / Racket / Assembly | `.lisp`, `.lsp`, `.el` / `.clj`, `.cljs`, `.cljc`, `.edn` / `.scm`, `.ss` / `.rkt` / `.asm`, `.s` |
| Erlang / Prolog / TeX | `.erl`, `.hrl` / `.pro` / `.tex`, `.sty`, `.cls`, `.bib` |
| Fortran / Visual Basic | `.f`, `.f77`, `.f90`, `.f95`, `.for` / `.vb`, `.vbs`, `.bas` |
| Groovy / HCL / Thrift | `.groovy`, `.gvy` / `.tf`, `.tfvars`, `.hcl` / `.thrift` |
| OCaml / F# / Mathematica / Standard ML | `.ml`, `.mli` / `.fs`, `.fsi`, `.fsx` / `.wl`, `.wls` / `.sml`, `.sig`, `.fun` |
| Batch | `.bat`, `.cmd` |
| GDScript / Meson / Dockerfile / Justfile | `.gd` / `meson.build`, `meson_options.txt` / `Dockerfile`, `Containerfile` / `justfile`, `.just` |
| Ada / QML / GraphQL | `.adb`, `.ads` / `.qml`, `.qmltypes` / `.graphql`, `.gql` |
| Starlark / Raku / Nginx | `.bzl`, `.star`, `BUILD`, `WORKSPACE` / `.raku`, `.rakumod`, `.p6` / `.conf` |
| Svelte / Vue | `.svelte` / `.vue` |
| Jinja / Twig | `.j2`, `.jinja`, `.jinja2` / `.twig` |
| M4 / Autoconf | `.m4`, `.ac`, `configure.ac`, `configure.in`, `aclocal.m4` |

Extensions are case-insensitive except the explicit `.C`/`.H` distinction. A `.h`
file is classified as C using the shared C/C++ comment syntax; this does not infer
its compiler. `.ts` is treated as TypeScript only if it passes text validation.
Ambiguous `.m` files and other unsupported formats are excluded and reported as
unsupported files. Extensionless scripts can be recognized by Python, Node, Ruby,
Lua or Bourne-family shebangs, including `/usr/bin/env -S`. Filename/extension
recognition takes precedence over a shebang. Unrecognised names use a five-byte
prefix probe before reading a shebang line. Non-executable binary assets with
these extensions are reported as unsupported without opening their contents:
`png jpg jpeg gif webp avif ico bmp tif tiff woff woff2 ttf otf eot mp3 mp4 m4a
m4v ogg wav flac webm mov avi pdf zip gz xz bz2 zst 7z rar a so o obj exe dll
class pyc wasm`. Executable files bypass that asset filter, so a script with an
unusual asset extension can still be recognised by its shebang. Textual assets
such as SVG remain eligible. Quick Look shares language recognition and the
JavaScript/TypeScript, Python, shell and Nix lexical rules with source analysis.
The [preview language list](previews.md#text-quick-look) remains smaller than the
source-analysis registry; recognising a language here does not imply full syntax
highlighting in Quick Look.

### Counting and embedded code

Each physical line contributes exactly once: a line with code and a comment is
**code**, a comment-only line is **comment**, and a whitespace-only line is
**blank**, including inside multiline constructs. A final line without a newline
counts; an empty file has zero lines and still counts as one physical file.
Markdown prose and fence markers count as comments. Python docstrings are strings
and count as code. Hard-linked filenames count separately; symlinks are not followed.

The streaming lexer recognizes line/block comments, escaped quoted strings,
C++ raw strings, Rust raw strings and nested comments, Python triple strings and
f-strings (replacement fields with nested quotes, doubled braces, format specs
with nested widths and nested f-strings),
Java text blocks, C# verbatim/raw strings, Go backticks, JavaScript templates,
Nix indented strings and nested interpolation expressions, shell escaped words,
command substitution and arithmetic expansion (`$(` and `$((`, with nested
substitutions, subshells and quoting) and backtick substitution (`` `…` ``),
ANSI-C quotes and quoted/escaped heredoc delimiters (including `<<-`, continued
commands, joined unquoted body lines and multiple pending heredocs), YAML block
scalars with explicit/inferred indentation, TOML multiline strings with four/five
closing quotes, XML CDATA, SQL doubled quotes, `E` strings, dollar strings and nested
comments, Ruby `=begin`/`=end` comments, percent literals, heredocs, backticks
and `#{}` string interpolation, and CMake/Lua bracket strings and comments.
Lua `\z` whitespace escapes and C/C++ continued line comments are recognized.
JavaScript/TypeScript track token context for regex versus division, control
parentheses across lines, nested template interpolation expressions, and JSX/TSX
elements (tags, attributes, {…} expressions and fragments).

Markdown backtick/tilde fences (at most three leading spaces) recognize registry
language names and common aliases. Repeated fences of the same language in one
file are combined. Unknown and unlabeled fences stay with Markdown. HTML script
and style bodies recognize JavaScript, TypeScript, JSON and CSS. Opening and
closing boundary lines belong to HTML; only whole body lines belong to the child.
Inline script/style content stays with HTML. Parent and child counts are disjoint;
overall line totals sum both, and the physical file total counts the file once.

This is a lexical counter, not a compiler or a full Markdown/HTML parser. It does
not evaluate preprocessors or macros. The following detected constructs omit the
**whole physical file**, including embedded groups, and mark the result **partial**
with “unsupported source syntax”:

- C# interpolated strings.
- Java Unicode escape candidates (`\u`), including escaped occurrences: Unicode
  preprocessing can introduce comment delimiters and logical newlines.
- JavaScript escaped identifiers, Unicode-set (`v`) regexes, or a slash whose
  regex/division context remains ambiguous. Unclosed ordinary JavaScript strings
  without escaped newlines are also rejected.
- Multiline HTML script/style opening tags and C/C++ comment delimiters split by
  backslash-newline.

HTML script closing tags use HTML text rules. Nested embedded languages are not
recursively expanded; Markdown fences in blockquotes/lists are not recognized.
SQL dialect-specific quoting (outside the forms above), non-Bourne shell grammars,
shell parameter expansions, Ruby symbol/character literals, general C/C++
preprocessing line splicing and Nix path interpolation are not fully modeled.
Detection of unsupported syntax is conservative, not exhaustive. Other malformed
source is counted lexically; a complete scan indicates that no scan failure or
recognized unsupported construct was encountered, not proof of valid source or
full compiler grammar coverage. The independently labelled fixtures in
`tests/data/source-correctness` specify the audited cases for all 89 languages.

### Repository scope and incomplete results

`.gitignore` and `.ignore` apply independently of the hidden-file switch. Rules
support nested files, last-match negation, leading-slash anchoring, directory-only
patterns, `*`, `?`, bracket classes, `**` path components and escaped leading
`#`/`!` or trailing spaces. `.ignore` takes precedence over `.gitignore`;
within each kind, deeper rules override ancestor rules. An excluded directory is
pruned: a child cannot be re-included until its parent is re-included. Ancestor
rules are inherited up to the nearest `.git` repository marker; outside a
repository only the selected folder and descendants supply rules. Global Git
configuration, `.git/info/exclude` and `.gitmodules` are not consulted. Repository
metadata directories `.git`, `.hg` and `.svn` are always excluded. Current-folder
scope applies the same rules but does not visit subdirectories.

Source scans stay on the root filesystem, reject remote/FUSE roots under the
same policy as metadata scans, and never follow descendant symlinks or a linked
scan root. Files are opened relative to directory descriptors and checked again
after reading. Files that change, disappear, cannot be read, contain NUL
bytes, have invalid UTF-8 or unsupported encodings, or contain a line over
1 MiB are omitted in full and make the result **partial**, with reasons shown in
Languages and the information-pane summary. UTF-8 (with optional BOM), ASCII,
LF and CRLF are supported. Non-NUL ASCII controls (including literal ESC in
strings) are accepted; their presence alone does not imply binary content. UTF-16
and legacy encodings are not converted.

There is no subprocess timeout, report-size ceiling or intermediate JSON report.
Source analysis uses up to four existing pool workers, including the scan worker.
It reduces that number on smaller pools to leave capacity for browsing. File work
uses a sliding window of at most 256 jobs. Traversal overlaps parsing; results
merge in submission order, independently of completion order and worker count.
Reads use 64 KiB chunks and check cancellation between chunks and entries.
Complete lines are parsed directly from those buffers; only lines crossing a
chunk boundary need a separate line buffer.
A filesystem call itself cannot be interrupted. The scan
limits are one million examined entries, 128 directory levels and a conservative
128 MiB accounting budget for retained names, ignore rules and file records;
the lexer additionally holds at most one 1 MiB line per active parser. Ignore patterns are limited
to 4 KiB. Lua/CMake bracket markers allow up to 255 equals signs, SQL dollar-string
tags up to 255 characters, and shell heredoc delimiters up to 256 characters with
at most 64 pending heredocs. JavaScript delimiter/template nesting and Nix string
interpolation nesting are each limited to 256 frames. Exceeding these lexical
limits omits the file and
marks the result partial. Reaching a limit returns explicitly partial counts from completed files.
The report retains a bounded sample of diagnostic paths and a total issue count.
Results are sorted deterministically. These source totals can differ from metadata
views because source detection and repository ignores apply only here.

## Totals and scan limits

File sizes are logical bytes summed **per filename**, including every hard-link
name. They are not allocated space on disk and can differ from the information
pane's deduplicated total. Symbolic links, including a linked scan root, are not
followed. Hidden files are included only when enabled; sockets, devices and pipes
never contribute to regular-file totals.

Metadata scans run on a worker, stay on one filesystem, and stop at 200,000 examined entries,
32 MiB of names, 64 directory levels or 30 seconds between filesystem calls.
Folders are discovered breadth-first, so a deep tree does not hide its siblings.
Unreadable or skipped folders and stopped/limited scans are explicitly partial.
The map shows measured files only; unmeasured folders remain in the list as
**Unknown**, rather than appearing to be empty. Select a partial folder to scan
that smaller scope with a fresh budget.
**Stop** retains the partial result; closing cancels outstanding work. Network and
FUSE roots are skipped, except local fuseblk disks. Charts are snapshots, not live
filesystem monitors: use **Refresh** after changes. Refreshing a nested scope keeps
Back available. The filename filter in the browser does not restrict these scans.

## Iris in action

![Folder Insights Iris rings and file-size list, with an explicitly partial scan](images/rummage-insights-iris.webp)

Outer rings show deeper folders; select a folder segment to explore it and the
centre to go up. This capture shows a partial result after a scan limit was
reached. Only measured files have area; **At least** and **≥** indicate lower bounds.

## Types, Map and scope examples

These earlier development captures show the custom dark palette. Current builds
choose these views and scan options from the shared **Insights** menu described above.

| Types by count | Types by size |
| --- | --- |
| ![Extension counts in Folder Insights](images/rummage-insights-types-count.webp) | ![Extension sizes in Folder Insights](images/rummage-insights-types-size.webp) |

![A size-weighted Space map with its file list](images/rummage-insights-space-map.webp)

![Insights scope options for subfolders and hidden files](images/rummage-insights-scope.webp)
