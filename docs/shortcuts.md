# Keyboard shortcuts

[Documentation](README.md) · [Using rummage](usage.md) · [Configuration](configuration.md)

The tables below describe the desktop defaults. **F1** (or `?`) shows searchable
active bindings with their context and source, including custom sequences. Identical bindings
share one row listing their contexts; different command arguments or override sources remain
separate. Editors, dialogs, Quick Look and file pickers have their own input context;
a shortcut's meaning follows the focused control.

## Views, navigation and search

![The current keyboard shortcut overlay in the dark appearance](images/rummage-dark-shortcuts.webp)

| Keys | Action | Configurable ID |
| --- | --- | --- |
| Ctrl+, | Settings | `show_settings` |
| Ctrl+1 / Ctrl+2 / Ctrl+3 | Columns / grid / details | `columns_view`, `grid_view`, `details_view` |
| Ctrl+I | Toggle information pane | `toggle_info` |
| Alt+J / Alt+K | Scroll the information pane down / up by three lines | `scroll_preview_down`, `scroll_preview_up` |
| Alt+Page Down / Alt+Page Up | Scroll the information pane by a page | `scroll_preview_page_down`, `scroll_preview_page_up` |
| Ctrl+B | Hide/restore sidebar | `toggle_sidebar` |
| F6 | Focus sidebar / return to view | `focus_sidebar` |
| Shift+F6 | Focus the file list; leave path editing or filename filtering | `focus_files` |
| No default | Focus Places | `focus_places` |
| Alt+D | Edit the breadcrumb path, with Tab/Shift+Tab completion | `edit_path` |
| Ctrl+H | Show/hide hidden files | `toggle_hidden` |
| No default | Toggle thumbnails / file-type icons | `toggle_thumbnails` |
| No default | Show/hide file extensions | `toggle_extensions` |
| Ctrl+D | Bookmark current folder | `add_bookmark` |
| Ctrl+K | Command palette | `command_palette` |
| Ctrl+L | Go to a folder or server; Tab/Shift+Tab complete paths, Ctrl+Tab focuses the sidebar checkbox | `go_to` |
| Ctrl+Shift+F | Filter filenames in the view | `filter_names` |
| Ctrl+F | Find files under current folder | `find_files` |
| Space | Quick Look | `quick_look` |
| F1 or ? | Shortcut overlay | `show_shortcuts` |
| Menu or Shift+F10 | Context menu | `context_menu` |
| Alt+Left / Alt+Right | History back / forward | `back`, `forward` |
| Enter / Alt+Down | Open selected file/folder or focused sidebar location | `open_selected` |
| Backspace or Alt+Up | Parent folder | `parent_folder` |
| Right / Left | Column hierarchy; expand/collapse/parent in details | `move_right`, `move_left` |
| Up / Down, Page Up/Down, Home/End | Move through entries or Places | `move_up`, `move_down`, `page_up`, `page_down`, `first_entry`, `last_entry` |
| Ctrl+plus / Ctrl+minus / Ctrl+wheel | Increase/decrease zoom | Fixed |
| Ctrl+0 | Reset zoom | Fixed |
| Ctrl+Q | Close the current window; exit when the last window closes | Fixed |

## Panes

| Keys | Action | Configurable ID |
| --- | --- | --- |
| F3 | Toggle two panes / active pane full-width | `toggle_split` |
| Tab | Switch active pane while browsing | `switch_pane` |
| Ctrl+F5 | Copy selection to the other pane | `copy_other_pane` |
| Ctrl+F6 | Move selection to the other pane | `move_other_pane` |
| No default | Swap pane positions | `swap_panes` |
| No default | Change side-by-side / top-bottom orientation | `orient_panes` |
| Ctrl+Alt+Enter | Open selected folder or focused sidebar location in the other pane | `open_other_pane` |
| No default | Focus the first / second pane (left/right or top/bottom) | `focus_first_pane`, `focus_second_pane` |
| No default | Expand / collapse a folder; in Grid, open it / go to parent | `expand_folder`, `collapse_folder` |
| No default | Show current folder in the other pane | `same_other_pane` |

Tab retains its normal focus behavior in text fields and dialogs. The picker stays
single-pane. Cross-pane transfers require both panes to be visible. Tabs and file
commands below operate in the active pane.

## Tabs and selection

| Keys | Action | Configurable ID |
| --- | --- | --- |
| Ctrl+N | New browser window | `new_window` |
| Ctrl+T | New tab | `new_tab` |
| Ctrl+Enter | Open selected folder or focused sidebar location in a new tab | `open_selected_tab` |
| Ctrl+W | Close current tab, except the last | `close_tab` |
| Ctrl+Shift+T | Reopen the last closed tab in this pane | `reopen_tab` |
| Ctrl+Tab / Ctrl+Shift+Tab | Next / previous tab | `next_tab`, `previous_tab` |
| Alt+1…9 | Select numbered tab | Fixed |
| Ctrl+A | Select all in the current scope | `select_all` |
| Ctrl+S | Select by filename fragment or wildcard pattern | `select_pattern` |
| Ctrl+Shift+I | Invert selection among visible entries | `invert_selection` |
| Ctrl+Space | Toggle selected item | `toggle_selection` |
| Shift+movement | Extend selection | Fixed |
| Ctrl+movement | Move without selecting | Fixed |
| Escape | Back to one entry/cancel current interaction | Fixed |

Expanded details-tree selections stay within a single parent folder. Mouse
selection gestures are covered in [Using rummage](usage.md#navigate-and-select).

## Files

The shared filter bar acts on the active pane, above its tabs and breadcrumb.
The Insights icon opens **Types**, **Map**, **Iris**, **Largest**, **Age** and
**Languages**, with measurement and scan options when applicable. Press the
configured Insights shortcut again in an Insights tab to open this menu; use
arrows and Enter to choose an item. These choices also appear in the command
palette. **Alt+D** edits the breadcrumb path; **Alt+Up** goes to the parent.

| Keys | Action | Configurable ID |
| --- | --- | --- |
| Ctrl+Alt+I | Open Insights; in an Insights tab, open its view menu | `folder_insights` |
| Alt+Enter | Properties / folder icon selection | `properties` |
| F2 | Rename; Batch Rename with several entries selected | `rename` |
| Ctrl+Shift+N | New folder | `new_folder` |
| Ctrl+C / Ctrl+X / Ctrl+V | Copy / cut / paste | `copy`, `cut`, `paste` |
| Ctrl+Alt+C | Copy selected filenames, including extensions | `copy_name` |
| Delete | Trash; permanent delete when already in Trash | `trash` |
| Shift+Delete | Delete permanently with confirmation | `erase` |
| Ctrl+Z / Ctrl+Shift+Z | Undo / redo | `undo`, `redo` |
| Shift+Escape | Stop the active transfer, extraction, compression or delete | `stop_transfer` |
| F4 | Open external terminal in folder | `open_terminal` |
| Shift+F4 | Show or hide embedded terminal | `toggle_terminal` |
| Ctrl+` | Focus terminal or files | `focus_terminal` |

Copy Location, Extract Here and Extract To have no default shortcuts. Bind their
IDs `copy_location`, `extract_here`, `extract_to` or `action:<id>` explicitly.
Copy Name copies plain text, with multiple names separated by newlines. Its
`copy_name` binding also accepts the alias `action:copy_name`.

## Context-specific keys

| Context | Keys |
| --- | --- |
| Quick Look | Space/Escape closes; arrows change file |
| Text Quick Look | Home/End, Page Up/Down scroll; Ctrl+A selects text; Ctrl+C copies selection; Shift+wheel scrolls horizontally |
| PDF Quick Look | Page Up/Down changes page; Home/End goes first/last; +/− or Ctrl+wheel zooms; 0 fits; wheel pans vertically, Shift+wheel horizontally |
| Markdown Quick Look | M switches between rendered text and source |
| Command palette | Arrows/Page Up/Down choose; Enter runs; Escape closes |
| Search query | Enter/Tab focuses results in the current file view; Escape closes search; Ctrl+F returns focus to the query |
| Picker finder | Space types a space while editing; after arrow-key navigation it previews; Shift+Space always types a space; Shift+Enter opens in application |
| Rename editor | Enter accepts, Escape cancels, Ctrl+arrows moves words, Ctrl+C / Ctrl+X / Ctrl+V copies/cuts/pastes text, Ctrl+Z / Ctrl+Shift+Z edits undo history |
| Batch Rename | Tab/Shift+Tab moves between fields and controls; Enter applies valid changes; Escape cancels; Page Up/Down scrolls the preview |
| Conflict dialog | R replaces a file or merges folders, S skips, Enter keeps both, A applies to rest, Escape stops |
| Permanent-delete dialog | Enter confirms, Escape cancels |
| Context menu | Up/Down chooses, Right enters a submenu, Left/Escape backs out, Enter runs |
| File picker | Ctrl+Enter accepts; Tab/Shift+Tab cycles controls; Escape closes transient UI before cancelling |

## Override bindings

![Settings Keyboard shortcuts showing configurable commands and their bindings in a custom palette](images/rummage-settings-keybindings.webp)

Use **Settings → Keyboard shortcuts** to edit the **Thumbnails** and **File extensions**
commands (both unbound by default), or add to one `[keybindings]` table in `config.toml`:

```toml
[keybindings]
rename = "Ctrl+r"
select_all = "Ctrl+g"
toggle_selection = "Ctrl+j"
erase = ""
copy_location = "Ctrl+Shift+c"
toggle_thumbnails = "Ctrl+Alt+t"
toggle_extensions = "Ctrl+Alt+e"
```

Each entry replaces all default chords for that action. An empty string disables
it, and an omitted entry retains defaults. Use modifiers `Ctrl`, `Shift`, `Alt`,
`Super` and XKB key names; key names are case-insensitive, modifier spellings are
as shown. Use `Ctrl+plus`, not `Ctrl++`, for a literal plus key.

Custom actions use quoted keys such as `"action:compress" = "Ctrl+Alt+z"`; first
define the action using the [actions guide](actions.md). Numbered-tab, quit and editor/dialog
keys are not configurable through `[keybindings]`; use structured records below. Movement bindings retain
Shift for extending selection and Ctrl for moving without changing selection;
choose a base chord without Ctrl or Shift. Conflict detection includes these
selection variants.

Unknown IDs, invalid chords and conflicting bindings reject the binding set.
Actions, menus and bindings reload together; the prior valid set survives an
invalid reload. Run `rummage --check-config` and check F1 after editing.

## Sequences and alternatives

Choose the optional **Yazi-inspired** keyboard preset in Settings → General. Desktop remains
the default. Presets and custom bindings share the same compiler and resolver. Switching a
preset retains custom overrides; resetting a binding restores that preset's inherited version.
Type-to-jump defaults to off with Yazi and on with Desktop, unless explicitly configured.

A sequence stays pending until completed or cancelled; it has no timeout. A small continuation
card appears after a short delay without taking focus. Escape cancels only the pending sequence.
An invalid next key cancels the sequence and consumes that key. Changing focus, tab, pane,
location, view or configuration also cancels it. Held keys never advance a sequence. Text fields,
dialogs and the embedded terminal retain ownership of their input.

Each `keys` array is one sequence. Multiple records provide alternatives; structured movement
bindings use explicit modifier and selection semantics:

```toml
[[bindings]]
id = "half-page-down"
context = "files"
keys = ["Super+j"]
command = "move"
args = { direction = "down", amount = "half_page", selection = "replace" }

[[bindings]]
id = "viewport-middle"
context = "files"
keys = ["Super+m"]
command = "move"
args = { target = "viewport_middle", selection = "keep" }
```

Movement accepts `direction` (`up`, `down`, `left`, `right`), `amount` (`item`, `page`,
`half_page`), `target` (`relative`, `first`, `last`, `viewport_top`, `viewport_middle`,
`viewport_bottom`), `selection` (`replace`, `extend`, `keep`, `toggle`) and `count`
(1–10000). Each view resolves movement against its own geometry. `parent_folder` and
`enter_directory` are separate from spatial Left/Right movement in Grid.

Other parameterized commands include `go_to` with `path`, `sort` with `key` and optional
`descending`/`directories_first`, `select_tab` with a one-based `index`, and `action` with
an existing action `id`. `new_file` creates an empty file through the existing name editor.
Use `Shift+g` for Shift; a bare uppercase `G` is rejected in structured bindings.
Modified legacy spelling such as `Ctrl+C` remains accepted.

### Command chains

Use `commands` instead of `command` and `args` to run an ordered list. This is the Yazi Space
binding, and can also be assigned to another key:

```toml
[[bindings]]
id = "yazi.toggle_selection_next"
context = "files"
keys = ["Space"]
commands = [
  { command = "toggle_selection", args = { persistent = true } },
  { command = "move", args = { direction = "next", selection = "keep" } }
]
```

Chains contain 1–16 commands and cannot nest. Every step is validated before the keymap is
published, including command arguments and custom action IDs. The chain is rejected as a whole
if it is invalid. At execution, availability is checked before starting and again before each
step. Execution stops if a step opens another input owner, changes location/pane/tab, or starts
asynchronous work. Completed steps are not rolled back. Held keys do not repeat a chain.

Chains are supported in `files`, `columns`, `grid`, `details` and `picker` contexts. Text-editor,
menu, preview, terminal and window owners retain their single-command dispatch. Settings can
record a new key sequence for a chain, add an alternative, disable it or reset it without losing
its steps; edit the `commands` array in the config to change the actions themselves.

`move` also accepts `direction = "next"` or `"previous"` for sequential entries, independent of
Grid geometry, with no wrapping. `toggle_selection`, `select_all` and `invert_selection` accept
`persistent = true`. `clear_selection` clears persistent marks. `toggle_selection_next` remains
available as a compatibility command; the preset now expresses Space as the chain above.

Other bindable actions include `open_with`, `create_link` and `paste_link` with
`kind = "absolute"`, `"relative"` or `"hard"`; `reveal_link_target`; `open_trash`;
`find_content`; `cancel_search`; `clear_yank`; and `close_tab_or_quit`.
`copy_value` accepts `kind = "path"`, `"url"`, `"directory"`, `"directory_url"`, `"name"` or
`"stem"`. `find_name` accepts `backwards = true` for a backward prompt. `enter_directory`
accepts `hovered = true` to enter the cursor's directory independently of selection marks.

### Yazi-inspired preset

The preset keeps arrows and the desktop controls unless a Yazi binding replaces a conflicting
key. Its additional file-list bindings are:

| Keys | Action |
| --- | --- |
| J / K, Up / Down | Next / previous entry |
| H / L | Parent directory / enter the hovered directory |
| Left / Right | Parent directory / enter the hovered directory |
| Shift+H / Shift+L | History back / forward |
| Shift+J / Shift+K | Scroll the information-pane preview down / up |
| O / Enter | Open selected items, or the cursor when nothing is marked |
| Shift+O / Shift+Enter | Open With chooser |
| Tab | Quick Look |
| Y / X / P | Copy / cut / paste |
| Shift+Y / Shift+X | Cancel the current yank/cut |
| Minus / Shift+underscore / Ctrl+minus | Paste absolute symbolic / relative symbolic / hard links |
| R | Rename |
| D / Shift+D | Trash / permanently delete with the existing confirmation |
| A / Shift+A | New empty file / new folder |
| U | Undo; Ctrl+Shift+Z remains available for redo |
| Space | Toggle a persistent selection mark and advance one entry |
| Ctrl+A / Ctrl+R | Select all / invert persistent marks |
| V / Shift+V | Begin visual selection / deselection |
| Escape / Ctrl+bracketleft | Finish a visual range, otherwise clear selection marks |
| S / Shift+S / Ctrl+S | Filename search / content search / leave search |
| / / Shift+question | Forward / backward filename-find prompt |
| N / Shift+N | Next / previous filename match |
| F | Filter filenames |
| Period | Toggle hidden files |
| Z / Shift+Z | fzf navigation / zoxide jump (requires the corresponding integration) |
| Semicolon | Run Shell Command prompt |
| T then T | New tab |
| 1–9 / [ / ] | Select tab / previous tab / next tab |
| Ctrl+C | Close the tab, or close the window if it is the last tab |
| Q / Shift+Q | Close the window |
| G then G / Shift+G | First / last entry |
| Ctrl+B / Ctrl+F | Page up / down |
| Ctrl+U / Ctrl+D; Shift+Page Up / Down | Half-page up / down |
| Shift+M | Middle of the viewport |
| G then H / C / D | Home / ~/.config / Downloads |
| G then Space / T / F | Location prompt / Trash / show symlink target |
| C then C / Shift+C | Copy selected paths / file URLs |
| C then D / Shift+D | Copy current directory path / file URL |
| C then F / N | Copy filenames / filenames without extensions |
| Comma then N / M / B / S | Sort by name / modified / created / size |
| Comma then Shift+N / Shift+M / Shift+B / Shift+S | Reverse the corresponding sort |
| F1 / Shift+asciitilde | Shortcut help |

Letters in this table name the key; Shift is required only where shown. For example,
G then D is `keys = ["g", "d"]`. Existing preview scrolling with Alt+J/K and
Alt+Page Up/Down remains available. No numeric repeat prefix is reserved.

Space promotes the ordinary cursor selection to a persistent mark and advances one entry.
Further presses toggle individual marks. J/K, arrows and filename finding preserve marks,
including an empty set; Space clamps at the last entry. Ctrl+A and Ctrl+R use the same persistent
selection. Escape clears marks; a normal mouse selection restores ordinary desktop selection.
The Desktop preset retains Space for Quick Look and its existing selection behaviour.

In both presets, copied files use a distinct colour from files cut for moving,
independently of selection marks. See [Copy, move and conflicts](file-operations.md#copy-move-and-conflicts)
for the colours and when clipboard marks clear.

Visual mode keeps a stable selection baseline while moving. Reversing direction restores the
baseline outside the current range. Escape or V finishes the range and keeps the result;
a later range builds on those marks. Pressing Escape again clears selection marks.
Copying or cutting (yanking) also finishes the visual
range and keeps the chosen files selected; later movement no longer extends or shrinks it.
Directory, pane and tab changes
end visual mode; sorting or filtering ends it to avoid reinterpreting an existing range.
Details-tree selections remain within one parent folder. Sequential next/previous movement,
including Space's advance, stays in that folder rather than crossing to another tree owner.

The preset uses Rummage's native workflows rather than loading Yazi plugins. Content search
uses the built-in content finder, Tab opens Quick Look, preview scrolling uses Rummage's line
increments, and Shift+A still creates a folder. Terminal suspension, forced paste, bulk-create,
metadata line modes, tab rename/reordering, the Yazi task manager, and random/extension/separate
alphabetical sorting have no matching preset action. U and Shift+M are additional Rummage
bindings. Desktop input/editor controls remain in effect inside text fields and dialogs.

Filename find is separate from filtering and recursive search: it keeps every visible entry in
place, remembers the query for the current location and wraps through matches. It follows the
same simple Unicode case folding as type-to-jump; it does not normalize accents or expand
characters into multiple letters. No match leaves the cursor unchanged. A location change clears
the query; refreshed entries are matched again.

### Component contexts

`files` applies in file views, with `columns`, `grid` and `details` providing view-specific
overrides. Other contexts are `sidebar`, `preview`, `menu`, `picker`, `input`, `terminal` and
`window`. More specific exact bindings override inherited file bindings where allowed; ambiguous
prefixes in overlapping contexts are rejected. An unrelated context can reuse the same sequence.
Text owners do not fall back to file commands.

Menus support movement, first/last entry, page movement, `accept` and `cancel`. Preview controls
include movement and scrolling, `zoom_in`, `zoom_out`, `zoom_reset`, `preview_toggle_playback`,
`preview_seek_backward`, `preview_seek_forward`, `preview_toggle_markdown` and
`preview_toggle_details`, where supported by the displayed format. Picker `accept` confirms the
selection; `focus_next`/`focus_previous` cycle controls and `cancel` closes the picker after any
pending sequence has been cancelled.

The `input` context controls text movement, selection and editing. It includes `move_left`,
`move_right`, `first_entry`, `last_entry`, `input_word_left`/`input_word_right`,
`input_select_left`/`input_select_right`, `input_select_word_left`/`input_select_word_right`,
`input_select_start`/`input_select_end`, `input_delete_backward`/`input_delete_forward`,
`input_delete_word_backward`/`input_delete_word_forward`, and the usual clipboard, select-all,
undo, redo, accept and focus commands. Widgets keep their existing completion and submission
rules. Composition and AltGr text entry are preserved. The `terminal` context is restricted to
terminal visibility/focus controls; other terminal input goes to the shell. `window` supports
`quit`. Modal text editing is not implemented in this release.

For example, these records add menu controls without claiming those letters while typing:

```toml
[[bindings]]
id = "menu-next-j"
context = "menu"
keys = ["j"]
command = "move_down"

[[bindings]]
id = "menu-accept-x"
context = "menu"
keys = ["x"]
command = "accept"
```

## Jump to a folder

Use a quoted `go:<path>` key in the existing `[keybindings]` table:

```toml
[keybindings]
"go:~/Downloads" = "Ctrl+Alt+d"
"go:/srv/projects" = "Ctrl+Alt+p"
```

The shortcut opens the folder in the active pane’s current tab and preserves back/forward
history. It works from the views, sidebar and Quick Look; editors and dialogs keep
their input. Missing destinations show a message and leave the current folder in
place. Absolute paths, `~` and `~/` paths are supported, without shell or variable
expansion. Bindings reload live and appear in F1; the usual chord-conflict checks
and empty-string disabling apply.

### Bookmark and preview additions

| Shortcut | Action |
| --- | --- |
| Ctrl+Shift+C | Copy the active folder's path, regardless of selection (`copy_path`) |
| F2 with Places focused | Rename the selected local bookmark |
| Alt+Up / Alt+Down with Places focused | Move the selected local bookmark |
| I in Quick Look | Show or hide Details |
| Ctrl+A / Ctrl+C on a selected Details value | Select all / copy that value |

### Editing shortcuts in Settings

Settings → Keyboard shortcuts has a searchable command list, including custom actions and
configured folder shortcuts. Select a command and choose **Record shortcut** to replace one
binding, or **Add alternative sequence** to retain the existing alternatives. Press the keys in
order, choose the context, then **Finish recording** (Ctrl+Enter). Modifier-only and held-key
repeats are ignored. Escape or **Cancel recording** discards the draft. **Record Escape**
(Alt+Escape) inserts Escape as a key without cancelling; **Remove last key** corrects a mistake.
Escape can be a standalone binding, but cannot continue a sequence because it cancels pending input.
Validation happens before saving. A rejected sequence stays visible as an unfinished draft.

Each effective binding shows its ID, context and source. **Disable this binding** writes an
explicit disabled override; **Reset this binding** removes the override and restores the selected
preset's binding, or removes an added alternative. The legacy **Reset shortcut to default** and
**Disable shortcut** controls edit the command's `[keybindings]` replacement. Disabling and
resetting are distinct: a reset can restore an inherited shortcut.

Folder shortcuts accept an absolute path or `~/` path before recording. Custom actions can also
receive shortcuts directly from their editing form under Settings → Actions. No action or folder
shortcut executes while it is being edited.

`reset_folder_view` restores the active folder’s default view preferences and has
no default shortcut. It is also available in Sort By and the command palette.

### Path completion and drop choices

| Gesture | Action |
| --- | --- |
| Tab / Shift+Tab while editing the breadcrumb path | Complete a path and cycle matches forward / backward |
| Enter while editing the breadcrumb path | Open the folder or reveal the file |
| Alt while dropping files | Choose a copy, move, grouping or archive extraction action |

### Browse entirely with the keyboard

Type a filename prefix to select its first match in visible order. Matching ignores
case, including simple Unicode case mappings; it does not normalize accents or expand
letters such as ß into multiple characters. The status bar shows the prefix or **No match**;
an unmatched prefix leaves selection unchanged. After one second without typing the
prefix clears. Backspace removes its last character, and Escape clears it. Changing
folders, views or tabs also clears it. Hidden and filtered-out entries are excluded;
Details includes children of expanded folders. Space keeps its Quick Look binding.
Configured shortcuts take priority over printable typing, and editors, dialogs and
picker name fields keep their own text input.

In **Settings → General**, enable **Legacy Vim navigation** for H/J/K/L movement, or **Wrap
navigation** to continue at the opposite edge. Both are off by default. Vim keys use
the same hierarchy and selection behavior as arrows; existing shortcuts such as
Ctrl+K for the command palette win. In a grid, Left/Right wrap the whole list, while
Up/Down wrap between the first and last rows in the same column (clamped when the
last row is incomplete). Columns and Details wrap vertically. Home/End and Page
Up/Down retain their existing behavior. **Type to jump** can be disabled separately.

Use **F6** to focus Places, choose a row with arrows or Page Up/Down, then use
**Enter**, **Ctrl+Enter** or **Ctrl+Alt+Enter** to open it in the current tab, a new
tab or the other pane. **Menu / Shift+F10** opens that row’s context menu with its
first enabled action selected. **F4**, **Alt+Enter** and **Ctrl+Shift+C** act on
that location too, opening a terminal, showing Properties or copying its path.
Unmounted locations must be mounted before path-based actions become available.
Escape from a sidebar menu returns to the same sidebar row; opening a location
hands focus to its file list. **Shift+F6** explicitly returns to the file list.

**Alt+D** selects the breadcrumb path for editing. Enter navigates, while Escape
or Shift+F6 cancels the edit. Filename filters remain applied when Shift+F6 returns
to the files. The active file area gets an outline during keyboard browsing;
Places uses a highlighted focus row. Dialogs and text editors retain their own
movement and text input, and closing them restores the underlying browsing focus.

The new navigation and focus commands also appear in the command palette and the
shortcut editor. With Places focused, the palette offers actions for its focused
location and commands to return to browsing. For a single selected folder, Ctrl+Enter focuses its new tab;
several selected folders open background tabs. Files open through the usual Open
command. In a file picker, Ctrl+Enter continues to confirm the selection.

For example, to move with J/K, change these entries in your existing table:

```toml
[keybindings]
move_down = "j"
move_up = "k"
command_palette = "Ctrl+Shift+p"
```

Here Shift+J/K extends the selection and Ctrl+J/K moves the cursor alone. The
palette is reassigned because Ctrl+K now belongs to movement. Original Up/Down
bindings are replaced; editors and dialogs keep their normal arrow keys. Each
action can be reset separately in Settings. New default shortcuts give way to
existing custom assignments.

### Search results

**Ctrl+F** or the Search toolbar button focuses a recursive query in the existing
toolbar. Results use the current Columns, Grid or Details view, with the normal
sidebar, breadcrumbs, context menu and file shortcuts. **Enter** or **Tab** moves
from the query to the results; **Ctrl+F** focuses the query again. **Escape** while
editing the query closes search, and **Alt+Left / Alt+Right** navigate history.

With results focused, Ctrl/Shift-click and Shift+arrows extend selection, Ctrl+A
selects displayed results, Ctrl+C/Ctrl+X copy/cut, Delete trashes, F2 renames one
item, Space previews and Enter opens. Ctrl+Z/Ctrl+Shift+Z undo/redo supported file
operations. Search-specific **Save Search…**, **Stop**, **Refresh** and **Copy
Search Details** are commands in **Ctrl+K**. **Saved Searches…** in View or Ctrl+K
opens a saved query in the same browser. The query retains normal text-editing
shortcuts; Ctrl+S in the file view keeps its normal Select by Name meaning.

In the sidebar, **Left/Right** collapse/expand folders or move to their
parent/first child. **Alt+Up/Down** reorders Places entries and separators within
their section; it does not reorder tree folders. **View → Sidebar** provides
keyboard access to section visibility and restore/reset controls.

The configurable command `reset_column_root` makes the focused column the root
without changing the selection. It has no default shortcut and is also available
in the View menu and command palette.

In an audio/video Quick Look preview, **P** toggles playback, **J/L** seeks five
seconds, **Home** returns to the beginning, and **+/-** changes volume. Space and
Escape still close the preview; arrows still select another file.

The [embedded terminal](terminal.md) consumes ordinary browsing shortcuts while focused.
`fzf_navigate`, `zoxide_jump` and `shell_command` are palette commands with no default binding.
