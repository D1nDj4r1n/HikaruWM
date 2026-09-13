# Hikaru Repository Baseline

**Date:** 2026-09-13
**Status:** TESTED for the documented baseline

## Scope

This baseline records the current repository after runtime and output integration. It is descriptive, not a claim of daily usability. The original model has been preserved and extended, not replaced.

## What Works

- Meson configures a C11 project named `Hikaru`.
- The core library builds from `src/hikaru_core.c` and `src/hikaru_core.h`.
- The `hikaru` executable and three test executables build through Meson.
- A headless wlroots backend, Pixman renderer, Wayland display, surface globals, and a zero-capability seat initialize and shut down cleanly.
- Independent clients connect over the Wayland socket, commit shared-memory surfaces and subsurfaces, and disconnect; SIGINT/SIGTERM cleanup is tested with and without a live client.
- The in-memory state model covers:
  - one or more workspaces
  - sheets associated with workspaces
  - views associated with workspaces and sheets
  - a single explicit focus record
  - marks with clear/replace behavior
  - output records with active, reconfiguring, disabled, and destruction operations
  - output-to-workspace reassignment
- View destruction removes marks targeting the destroyed view, compacts storage without changing surviving IDs, and repairs focus indexes. View IDs are monotonic within a state lifetime, never reused, and creation fails before integer overflow. Mark targets are resolved by ID, not by array index.
- The current regression test covers core initialization, focus, mark clearing, output configuration, disable, destruction, and reassignment.
- Output IDs are stable across compaction and not reused after reconnect. Core configuration transactions reject invalid requests, detect stale completion tokens, and retain the previous committed configuration on rejection.
- The shared wlroots adapter handles real headless output add/destroy and backend request-state events. Tests verify output publication, resize, refresh, transforms, fractional geometry, disable/re-enable, capacity rejection, and twenty reconnect cycles.
- Core focus includes a stable output ID. Removing the focused output preserves its workspace on a surviving output; removing the last output clears view focus without deleting contexts, views, or marks. Focus and view mutations enforce workspace/sheet ownership.
- The scene renders a background only when there is output work. Tests inspect submitted pixels and observe no further buffer submissions during a bounded idle interval or after a no-op configuration. This is not a CPU, GPU, or battery benchmark.

## What Is Partial

- Output lifecycle is connected to wlroots and tested headlessly, but physical DRM modesets, physical hotplug, nested operation, and application migration are unvalidated.
- wlroots provides protocol surfaces, but they are not yet associated with Core view records. No xdg-shell toplevel or popup management exists.
- View lifecycle is currently limited to in-memory creation and destruction; it is not connected to a client or surface lifecycle.
- Focus is represented in the core model. A seat exists but advertises no input capabilities; device routing and the action pipeline are absent.
- Project source, executable, help/version output, logs, and staged installation use Hikaru naming. Packaging, configuration, hikaructl, CI, and session installation remain absent. Wayland sockets retain the standard auto-selected `wayland-N` naming.

## What Is Broken or Absent

Missing product functionality:

- Core Client/SurfaceTree integration and managed application lifecycle
- real focus and input handling
- window layout, stacking, and application geometry
- application rendering, presentation protocol, and explicit synchronization integration
- clipboard, popups, transients, fullscreen, and video behavior
- session lock
- IPC and `hikaructl`
- configuration parsing and reload
- XWayland adapter
- real-application, hardware, performance, battery, and full recovery validation

Known model debt: legacy per-view focus flags remain as a checked cache of the
focus record. Groups, authoritative active sheets, general actions, and stable
Client/SurfaceTree ownership are absent. Fixed-capacity storage is bounded but
not yet configurable. New outputs use the default workspace unless context
preservation or explicit reassignment selects another; mirrored assignments
are not yet a complete multi-workspace presentation policy.

## Inherited Hikari Material

The repository contains guidance referencing Hikari concepts, but inspection of
the working source and available history found only the small C core and its
tests, not a substantial upstream compositor implementation. No upstream code
has been removed by this runtime slice. Historical guidance and attribution
remain intact; complete provenance cannot be inferred from identifier names.

## Architecture Map

```text
Meson
  -> hikaru_core private static library
       -> explicit in-memory Hikaru state
            -> workspace, sheet, view, focus, mark, output records
  -> test_core regression executable
  -> hikaru_output private static library
       -> Core ChangeSet -> output commit -> Core acknowledgement
       -> derived geometry -> output layout / scene / damage-driven frames
  -> hikaru runtime
       -> existing Core state and shared output adapter
       -> wlroots backend / allocator / renderer / seat / surface globals
       -> Wayland display / event loop / socket
  -> test_runtime independent Wayland client and process supervisor
  -> test_output real headless backend lifecycle and pixel tests
```

Core remains independent of wlroots. Runtime owns infrastructure lifetimes;
protocol surfaces are not managed views yet. Core output configuration now flows
through ChangeSet/reconciliation; input and managed-view actions must extend that
boundary rather than inventing another authority. See
[runtime decision](../ADR/0001-RUNTIME-FOUNDATION.md).

## Dependencies

- C11 compiler and standard C library
- Meson and Ninja
- wlroots `>=0.17,<0.18` (validated: Ubuntu 0.17.1)
- Wayland server/client `>=1.22` (validated: 1.22.0)
- Pixman (validated: 0.42.2; direct dependency of output damage checks)
- wlroots development dependencies supplied by the distribution

The previously recorded dependency blocker was resolved by installing the Ubuntu
development packages. Core itself still links only the C standard library.

## Build and Test Evidence

Validation on 2026-09-13:

```bash
meson compile -C build
meson test -C build --print-errorlogs
meson test -C build/release --print-errorlogs
meson test -C build/sanitize --print-errorlogs
meson compile -C build/analyze
```

Result: five tests passed in each build (core model, runtime lifecycle, output
lifecycle, help, version). Release and combined ASan/UBSan builds used warning
level 3 and warnings-as-errors. GCC `-fanalyzer` completed without diagnostics.
A staged installation passed `hikaru --version` and the independent client test
without `LD_LIBRARY_PATH`. Commands are in the [README](../../README.md).

This validates only the model and headless runtime. It does not validate real
application windows, physical devices, GPU rendering, or daily-driver operation.
Distribution dependencies were not rebuilt with sanitizers.

## Must Be Preserved

- explicit core ownership of semantic state
- deterministic, testable model operations
- output lifecycle as an explicit state transition surface
- stable naming and project identity
- focused Meson regression execution

## Must Change Next

Next: connect stable Client, SurfaceTree, and View lifetimes through xdg-shell
and reconciliation, followed by input and window layout. A rendered background
and protocol surfaces do not establish application usability. Session security,
Ghostty/Firefox acceptance, and physical display validation remain required.
