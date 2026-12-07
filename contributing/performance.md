# Paired performance measurements

Use `scripts/performance/` to compare live Rummage and Nordend processes on the
same Linux host. This procedure covers executable size, direct and loaded
libraries, startup, idle memory and CPU, scrolling, image and text previews,
input delivery, and a synced 1 GB copy. Keep result logs outside the source tree.

Build both applications in Release mode with the same compiler and dependencies.
Record optional feature settings; additional Rummage features need not have a
Nordend equivalent. Build each application's main executable, preview helper and
`*-transfer` tool. Do not run builds or tests while collecting measurements.

## Prepare telemetry

The live input tests need a small probe in each application's main loop. The
preparation script compiles a temporary copy of `main.cpp` and links it against
the existing build's libraries. It does not edit either checkout or overwrite the
original binaries. The probes are identical for both applications. Their per-frame trace writes
add overhead; the results do not subtract a separately calibrated probe cost. Source anchors
are checked so an upstream change fails visibly instead of silently dropping a
measurement. Run preparation inside the original build's development shell.

```sh
python3 scripts/performance/instrument.py \
  --source /path/to/rummage --build /path/to/rummage/build-perf \
  --prefix rummage --out /tmp/performance-bin/rummage
python3 scripts/performance/instrument.py \
  --source /path/to/nordend --build /path/to/nordend/build-perf \
  --prefix nordend --out /tmp/performance-bin/nordend
```

Virtual input uses Umbriel's existing test client and generated Wayland protocol
files, with monotonic send timestamps added in a temporary source copy. It
requires Wayland, xkbcommon and a C++23 compiler with `std::print` support.

```sh
python3 scripts/performance/build_input.py \
  --umbriel /path/to/umbriel --build /path/to/umbriel/build-debug \
  --out /tmp/performance-input
```

## Run on an isolated display

The display runner requires an installed Umbriel compositor and access to a GPU
render node. Choose the node using `/sys/class/drm/renderD*/device/driver`;
render-node numbers are machine-specific. Pin the graphics vendor when needed
and use `--expect-renderer` to reject a software fallback. The example below is
for an Intel/Mesa machine; adapt the renderer and GLVND JSON path for the host.

```sh
python3 scripts/performance/display.py \
  --directory /tmp/performance-display \
  --render-device /dev/dri/renderD129 \
  --egl-vendor /run/opengl-driver/share/glvnd/egl_vendor.d/50_mesa.json -- \
  python3 scripts/performance/run.py \
  --runtime '{runtime}' --input /tmp/performance-input/input \
  --rummage-source /path/to/rummage --rummage-build /path/to/rummage/build-perf \
  --rummage-probe /tmp/performance-bin/rummage/rummage \
  --nordend-source /path/to/nordend --nordend-build /path/to/nordend/build-perf \
  --nordend-probe /tmp/performance-bin/nordend/nordend \
  --out /tmp/performance-results --fixtures /tmp/performance-fixtures \
  --copy-root /path/to/disk-backed/performance-copy \
  --runs 3 --startup-runs 9 --idle-seconds 10 --scroll-seconds 30 \
  --expect-renderer 'Mesa Intel'
python3 scripts/performance/report.py /tmp/performance-results/results.json
```

Output directories must be new. Fixtures are reusable and their modification
times stay stable. Use a disk-backed copy directory with at least 2 GB free;
copying on tmpfs measures memory-backed storage. The copy fixture is retained,
but verified destination copies are removed after each trial. Application
configuration, cache, state and data roots are isolated; `HOME` is unchanged.
A shared per-application cache is warmed before measured trials. The compositor
uses its own runtime and explicit IPC socket, disables autostart and Xwayland,
and cannot deliver the benchmark input to the desktop compositor. It is stopped
when the command finishes or fails.

For a quick infrastructure check, use `--phases live --live-fixtures files20
--runs 1 --idle-seconds 2`. Such a check is not a comparative performance result.
`--phases startup live copy` selects measurement groups independently.
`--phases idle` repeats only the idle CPU measurements.

True cold startup is optional through `--cold-cache-hook COMMAND`, run before
each measured cold launch. Supply a cache-reset procedure only on a disposable
benchmark host. A new process, new application cache or `posix_fadvise` on one
executable does not establish a system-wide cold filesystem cache. The report
must retain the exact hook and distinguish its cold samples from warm starts.

## Interpret measurements

| Original comparison metric | Harness measurement |
|---|---|
| Binary size | Stripped copy of the original executable; unstripped size and SHA-256 also recorded |
| Direct / loaded libraries | ELF `DT_NEEDED` entries / distinct mapped `.so` paths in the live idle process |
| Warm startup, 20 and 10,000 files | Original executable's `folder-shown` frame callback; alternating app order, discarded warm-up pair |
| Cold startup, 20 files | Same endpoint after the supplied cold-cache hook; explicitly unmeasured without a hook |
| Idle memory, 20 / 10,000 files / 30 large images | Live process and helper tree after settling; three samples per process |
| Idle CPU | CPU time during an idle interval, normalized to one core; sampling resolution recorded |
| Scrolling median / p95 / worst / late frames | Frame callback gaps during continuous virtual pointer input; late means >1.5× output frame budget |
| Memory after scrolling | Same process after animation settles |
| PNG / C preview latency | Virtual key send to callback for the expected selection; loaded and animation-complete endpoints are separate |
| PNG missed keys | Delivery failures, unchanged selections and missing settled results are reported separately |
| Memory after PNG / C preview | First selection, after 28 transitions, and Quick Look are separate samples |
| Copy 1 GB including sync | Application transfer engine and `cp`, then destination file and directory fsync; hash verified outside timing |

Memory values are bytes in JSON and decimal MB in the report. Main-process RSS
counts shared resident pages in full. PSS apportions them; private memory sums
private clean and dirty pages. Tree PSS includes live helpers without counting
shared mappings in full for each process. Summed tree RSS does double-count
shared mappings and is retained only as a raw diagnostic. Compositor memory and
some GPU allocations are outside these figures. A software-rendered offscreen
snapshot's RSS is a different workload and must never replace a live-window
number from another machine.

The image fixture has 30 distinct 4000×3000 RGB PNG files with identical pixels
and differing metadata. This exercises distinct cache keys while keeping image
content complexity fixed. Text fixtures have 30 files each, containing either
30 or 5,000 synthetic C lines; exact sizes and hashes are recorded. Nordend's
8 KiB / 40-line sidebar text limit and Rummage's scrollable text limit differ, so retain both
sidebar and Quick Look measurements rather than assuming equal work.

Frame callbacks report compositor pacing, not physical display presentation.
The headless display cannot establish input-to-photon latency. Preview timing
separates the first loaded callback from the callback after animation finishes;
an animation tail is not additional decoding time. Preview settlement
is an application-state endpoint, not a pixel-stability heuristic; do not compare
it numerically with another report unless that report uses the same endpoint.
The selection checks apply to column mode. Input is paced at 400 ms, so this does
not establish behavior under rapid key-repeat or burst input.

Idle CPU uses the high-resolution POSIX process CPU clock, including all
main-process threads and excluding helpers. This avoids the 0.1 percentage-point
quantization of 100 Hz tick accounting over a 10-second interval. Repeat idle
intervals to distinguish occasional work from sustained CPU use; the clock’s
nominal resolution does not establish statistical accuracy. Frame-gap worst
values and late-frame counts also depend on trial duration and background load.
Keep raw distributions, trial order and sample counts alongside medians.

Run the metric interpretation tests without a display:

```sh
python3 -m unittest discover -s scripts/performance -p 'test_*.py' -v
```

## Source analysis

Build the development benchmark with tests enabled, then scan the same unchanged
tree at different worker counts:

```sh
cmake --build build --target rummage-source-benchmark
build/tests/rummage-source-benchmark /path/to/repository 1
build/tests/rummage-source-benchmark /path/to/repository 4
build/tests/rummage-source-benchmark /path/to/repository 8
build/tests/rummage-source-benchmark /path/to/repository 4 --no-ignore
build/tests/rummage-source-benchmark /path/to/large-tree 4 cancel
```

The optional worker count is 1–8 (default 4). `--no-ignore` bypasses `.gitignore`
and `.ignore`, including inherited rules. Hidden files remain excluded, symlinks
are not followed, and scan limits still apply. The application continues to
honour ignore files by default. The benchmark runs the native scanner
on the existing worker pool with one spare thread, matching the application's
capacity policy. Timing covers submission through event-loop delivery, excluding
pool creation and UI rendering. Each invocation reports elapsed time, process CPU,
peak RSS and a fingerprint of ordered counts, file paths and diagnostics. Compare
fingerprints as well as totals, and retain partial-result reasons. The `cancel`
argument requests cancellation after 10 ms and reports time from that request to
delivery; use a tree large enough that it is still scanning then.

For a tree exceeding the application limits, `--large-tree` explicitly raises the
benchmark's entry limit to ten million and accounting budget to 512 MiB. It does
not change the application defaults, per-file limits or partial-result reporting.
Record this option when comparing results; a scan stopped by a limit is not a
full-tree throughput measurement.

Use a separate process per RSS measurement. Record build mode, machine, cache
state and background load, repeat timings, and keep ignore and hidden-file scope
identical. Comparisons with other counters must also account for supported
languages and embedded-line ownership. This benchmark does not measure UI
responsiveness while browsing or cold-storage throughput unless tested separately.

### Native scanner validation, 2026-11-29

Release GCC 16.2 on an Intel Core Ultra 9 275HX (24 logical CPUs). Three
trials per case; elapsed times below are medians and memory is the highest process
peak RSS. No builds/tests ran during measurement. Cache and unrelated machine
activity were uncontrolled. The live development tree changed slightly between
trials, so its cross-run fingerprints are not a correctness oracle.

| Scope | Workers | Elapsed | Peak RSS | Result |
| --- | ---: | ---: | ---: | --- |
| Small repository (`lpr`) | 4 | 1.00 ms | 8.9 MiB | Complete |
| Rummage | 4 | 39.11 ms | 9.5 MiB | Partial: 100 issues |
| `~/dev`, ignores enabled | 4 | 2225.35 ms | 58.9 MiB | Partial: 5,941 issues |
| `~/dev`, no ignores | 4 | 10662.30 ms | 188.1 MiB | Partial: 8,276 issues |
| `~/dev`, no ignores | 8 | 9172.38 ms | 199.1 MiB | Partial: 8,276 issues |
| 100,000-file synthetic tree | 4 | 325.20 ms | 54.9 MiB | Complete |

No-ignore scans used `--large-tree`; hidden files remained excluded. The final
native scan counted 353,585 physical files and 87,805,557 lines, with 8,276 issues.
Detected unsupported syntax now omits whole files rather than returning misleading
counts. See [the support contract](../docs/insights.md#counting-and-embedded-code)
for the constructs that cause partial results and other grammar limitations.

Interleaved `eza --code` runs on the same root had a 5.104 s median
(range 4.903–9.614 s), with up to 2,138.5 MiB peak RSS. Its final result counted
310,896 files and 78,541,977 lines. It remains faster in this sample. These are
not equal-coverage measurements: languages, rejected syntax, file selection and
embedded-line classification differ. The native four-worker and eight-worker
ranges were 10.599–10.745 s and 9.112–9.249 s respectively.

Cancellation on the synthetic tree took 1.269–1.366 ms from request to delivery,
after requesting stop at 10 ms. The dense-escape regression scans three almost
1 MiB lines (JavaScript, Python and YAML) in about 9 ms including fixture I/O;
cached delimiter searches avoid repeatedly scanning the same long suffix.

Validation passed: 41 independently labelled syntax fixtures across all 22
registered languages; 36 source/worker tests with 8,915 assertions, also under
ASan/UBSan and TSan and with no executables on `PATH`; 26 Insights UI tests;
and all 17 CTest targets. Tests cover ignore/scope rules, embedded ownership,
256 MiB files, unreadable/changing/disappearing inputs, cancellation and stale
result delivery. Rendered UI checks confirmed partial labels, language-to-file
navigation, scope toggles and refresh. Strict translation lint still reports
20 pre-existing unused photo/duplicate-view keys per locale, with no missing or
invalid translations; unrelated keys were retained.
