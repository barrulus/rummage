# Architecture

[Documentation](../docs/README.md) · [Development](development.md) · [Security](../docs/security.md)

rummage is a Linux C++20 application with a native Wayland/OpenGL ES UI. It uses
system libraries for text shaping, graphics, configuration and selected codecs,
without a GTK/Qt/GLib application layer. Public headers live in each module's
`include/rummage/…`; implementation lives under `src/` within that module. CMake
aliases follow the `rummage::` namespace.

## Source map

| Directory | Responsibility |
| --- | --- |
| `src/app` | CLI, service setup, browser/picker assembly and event-loop lifetime |
| `src/core` | Event loop, workers, logging, file watchers, settings, action/menu definitions and picker messages |
| `src/ui` | Wayland objects, EGL/GLES rendering, fonts/text, icons, input, clipboard and generic widgets |
| `src/theme` | Palette parsing, desktop colours, syntax colours and accent application icon |
| `src/fs` | Directory models/watchers, MIME, sort/selection, search, places, transfers, trash and undo |
| `src/views` | Browser, columns/grid/details, sidebar, tabs, palettes, menus, dialogs, Quick Look and picker UI |
| `src/source` | Language registry and streaming lexical analysis shared by Insights and isolated text previews; no IO or UI dependencies |
| `src/platform` | D-Bus, desktop entries/app associations, launching, archives, notifications, devices and portal backend |
| `src/engines` | Manifest parsing, program discovery and MIME-family routing |
| `src/picture` | Image types, geometry/scaling, cache image support and loader interface |
| `src/text` | Text representation, loading interface, selection and syntax support |
| `src/archive` | Archive metadata and reader interfaces; parsing stays in the helper |
| `src/formats` | Actual file readers linked into the helper; image and text families |
| `src/isolate` | Helper startup/pooling, descriptor protocol, resource limits and sandbox |
| `src/thumbs` | Shared thumbnail cache |
| `src/media` | Bundled isolated FFmpeg video engine |
| `src/pdf` | Bundled isolated PDFium PDF engine |
| `src/svg` | Shared librsvg/Cairo adapter for theme icons and isolated file previews: bounds, aspect-ratio sizing and straight-alpha RGBA |
| `src/tools` | Developer renderers, inspectors and benchmarks |
| `tests` | Doctest suite, standalone integrations, fixtures and fuzz targets |
| `data`, `nix`, `packaging` | Desktop/portal/theme assets and packaging |

## UI, I/O and state

`src/app/main.cpp` constructs the event loop, workers, display, renderer, fonts,
theme and application services. A browser window owns the navigation/view state
and connects commands to platform/filesystem services. Picker mode reuses the
browser with selection constraints and its own accept/cancel controls.

The window thread processes Wayland/input events and drawing. Directory scans,
MIME work, thumbnail loads and filesystem work use background execution so they
do not block interaction. Directory models accept incremental results and watch
changes with inotify. Transfers report progress and conflicts back to the UI.
Rendering is requested on changes and animation frames rather than a permanent
idle redraw loop.

`ui::Motion` schedules bounded per-surface transitions from browser events and
confirmed transfer results. Native geometry handles focus, selection and travelling
icons; the renderer's optional GLES pass composites bounded captures. Configuration
and desktop reduced-motion changes cancel active effects immediately. See
[motion effects](../docs/motion.md) for settings and user-visible behavior. See
[development](development.md#motion-validation-and-profiling) for validation and profiling.

Views share filesystem models and browser commands. Two tab groups hold separate
location/view/sort/hidden/filter state; sidebar, information pane and undo serve
the window. The browser owns split orientation, divider and active-pane state.
`views::StateKeeper` writes remembered state. Config and palette watchers reload
supported settings; font construction is a startup operation.

## Preview engines

The application selects a family from engine manifests. Its picture/text loader
interfaces submit work to the helper pool. The parent opens the input file and
passes a descriptor over a Unix socket; the helper decodes through `src/formats`
and returns validated picture/text results. Bulk image output uses shared file
descriptors/mappings rather than serializing pixels through UI objects.

```mermaid
flowchart LR
    V[Browser / Quick Look] --> R[Engine registry]
    R --> H[Helper pool]
    H -->|Input descriptor + request| P[rummage-preview]
    P --> F[Image / text readers]
    F -->|Picture / text result| H
    H --> V
    V --> C[Thumbnail cache]
```

`data/engines/base.toml` describes the shipped engine. In a build tree, manifests
live in `engines/` beside the executable and helpers beside it. Installed layouts
use `../share/rummage/engines/` and `../libexec/rummage/`. Discovery is relative to
the executable; a missing manifest directory is not replaced by an arbitrary
system-wide plugin search. `RUMMAGE_ENGINE_PATH` adds explicit trusted absolute
manifest directories (colon-separated), with helpers located under the matching
prefix’s `libexec/rummage`. Custom helper installations can configure this path.

| Manifest field | Contract |
| --- | --- |
| `engine.name` | Engine identifier |
| `engine.program` | Plain executable filename, resolved in the helper locations |
| `engine.protocol` | Must match the current protocol version (8) |
| `family.name` | Reader-family identifier |
| `family.shows` | `picture`, `text` or `archive` |
| `family.info`, `family.thumbnails` | Advertised capabilities |
| `family.mime` | Types handled by this family |
| `family.subclasses` | Also match MIME subtypes when true |

Invalid manifests, incompatible protocols or missing programs are skipped with
diagnostics. Manifests load in name order; already-owned types stay with the earlier
registration. `--about` lists discovered engines. See
[engines.hpp](../src/engines/include/rummage/engines/engines.hpp) and
[protocol.hpp](../src/isolate/src/protocol.hpp) for exact contracts.

Adding a manifest alone does not implement decoding: its program must speak the
protocol and satisfy isolation/validation expectations. This is an internal
extension mechanism, not a stable third-party plugin ABI. Decoders must remain
out of the main application's format-reader dependency graph. The bundled `rummage-media` helper uses the same isolation protocol and links FFmpeg
libraries only in that helper; the bundled `rummage-pdf` helper does the same with PDFium. SVG theme icons and thumbnail cache parsing have
different boundaries; see
[security](../docs/security.md).

## Commands, actions and menus

Built-in keyboard commands originate in `views/shortcuts.cpp`; browser command
dispatch and palette/menu construction route to shared behavior. Configurable
actions are parsed/validated in `core/actions.cpp`, then matched against a captured
selection and MIME context. `platform/action_handoff.cpp` handles launching and
destination selection; notifications track the launched process's exit.

Menu layouts are a separate tree of IDs, groups, separators and a remaining-items
placeholder. They arrange available commands without changing applicability or
palette/shortcut access. Reload validates actions, menus and shortcuts together,
preserving the prior valid set on failure. Built-in archive workflows have their
own backend selection and completion handling in `platform/archives.cpp`.

## File-chooser portal

The installed D-Bus service activates `rummage --portal`. The backend handles
OpenFile, SaveFile and SaveFiles, translates requests to picker messages and
starts picker children. Results return as file URIs; cancellation and child failure
are handled per request. The backend can serve concurrent requests and exits after
30 seconds idle or when its D-Bus connection is lost. Cancellation allows three
seconds for the child to flush its UI state before forced termination.

The picker UI reuses views/previews while excluding external actions and avoiding
writes to the file manager's state. Its own view, window size and last folder are
saved separately in `picker.toml`. Wayland parenting uses xdg-foreign-v2 and optional modal
hints. Portal selection is desktop configuration, independent of the default
`inode/directory` application. See [file-picker setup](../docs/file-picker.md) and its
integration tests for observable behavior.

## File manager service

The optional user-local `org.freedesktop.FileManager1` service activates the same
executable with `--file-manager1`, without Wayland. Its three methods reply before
posting URI parsing and child launch to the event loop. The service performs no
filesystem lookup on requested paths: the child checks availability before window
startup, then browser selection rechecks for races. This preserves responsiveness
when a requested local path belongs to an unavailable mount.

ShowFolders starts `--open-folders`, ShowItems starts `--reveal`, and
ShowItemProperties starts `--properties`. The browser groups selections into tabs
on its active pane, leaves the first requested folder focused, and preserves the
other pane. Startup tokens are consumed before worker creation and redeemed once
after the first frame; child launches receive only their request's token. The
service exits after 30 seconds idle or when its bus connection is lost.

Setup is opt-in through `--set-file-manager`; no global FileManager1 service is
installed. Generated services preserve the public launcher when a Nix wrapper is
present. See [commands and desktop setup](../docs/command-line.md#show-in-folder).

## Motion implementation

`core/motion.hpp` defines the effect registry used by configuration names, native
feedback dispatch and generated GLSL constants. Shader branches use those named
constants rather than duplicated numeric IDs. `ui::MotionChannel` names the two
pane channels, overlay and operation channel.

`views/browser_motion.cpp` owns motion observation, invalidation, operation
provenance and render integration. The normal browser flow calls those helpers
at navigation, transfer and draw boundaries. Column, grid and details layouts
share `views::ItemBounds` to clip focused/selected item bounds and accumulate the
visible selection. The browser reads the same bounds interface for all layouts.
The focused item's `ItemVisual` records its painted thumbnail or icon and geometry.
Transfers retain that visual before submission; completion animates it without reading
the moved/deleted source again. Shared thumbnail pins prevent cache eviction during
the effect, and the cache keeps final GPU deletion inside its frame cleanup.

Persistent effects use a separate redraw deadline in the application, leaving the
bounded transition scheduler unchanged. `Renderer::draw_ambient` draws procedural
quads without capturing content, behind views or around selection bounds. Background
blending preserves destination alpha. Custom background files implement the same
`effect(vec2)` interface as the built-in background; reload compiles a replacement
before swapping the active program. The settings preview uses its own `ui::Motion`
instance and never dispatches filesystem operations.

## Shared source lexing

`rummage::source` supplies language detection and a stateful lexer. Counting callers
omit span output, avoiding token storage. Text previews request a partition of each
UTF-8 line into code, string, comment and literal-text byte ranges, then apply their
keyword/type/function tables only to code. Unsupported syntax or a lexer limit
clears span output for that line and subsequent lines in the same lexer instance.
Preview limits and helper isolation remain in the text family; the source library
does not read files or link platform services. Markdown fences create independent
lexer instances so a failed or unfinished block cannot affect the next block.

JS/TS, Python, shell and Nix use this shared path. Other preview languages retain
their existing lexers, including the dedicated Markdown, diff and configuration
styles. Changes to lexical boundaries should run both `source-analysis` and
`syntax-highlighting`, including the fixture partition and byte-offset checks.


## Change entry points

For a new setting, update `core/config`, validation tests and the example/reference.
For a file operation, inspect `fs`, browser dispatch and undo/conflict tests together.
For a view interaction, check all three views, shortcuts and picker constraints.
For a format, update readers, engine MIME registration, bounded failure handling,
helper tests and preview documentation. Dependency/installation changes must be
reflected in CMake, applicable packaging and the installation guide.

Protocol 6 adds archive listing/member reads and bounded Markdown presentation data,
alongside the video metadata fields introduced in protocol 5. Install matching
base, media and PDF helpers with the application; incompatible manifests are rejected.
Metadata requests route by MIME type, just like preview images.
