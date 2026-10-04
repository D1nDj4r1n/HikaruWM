# Hikaru Repository Baseline

**Date:** 2026-09-14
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
- A new output's first modeset keeps the backend transform and a valid backend scale. Workspace switch focuses an output that already shows the target workspace. Pointer entry and directional focus cross outputs. Core tests cover a portrait logical box and an output stacked on `y`. Physical panels are not certified.
- `output` profiles overlay mode, position, scale, transform, enablement, and a workspace name. A named profile replaces `*`. Desktop idle is `stasis.desktop.rune` (no suspend) and is not selected automatically. Volume keys spawn `wpctl`. No physical desktop seat is certified.
- On a usable area wider than 16:9, one tiled window is a centered 16:9 column. Several windows still share the width. The grid path does not add a timer or a frame. No idle measurement is claimed.
- Core focus includes a stable output ID. Removing the focused output preserves its workspace on a surviving output; removing the last output clears view focus without deleting contexts, views, or marks. Focus and view mutations enforce workspace/sheet ownership.
- The scene renders a background only when there is output work. Tests inspect submitted pixels and observe no further buffer submissions during a bounded idle interval or after a no-op configuration. This is not a CPU, GPU, or battery benchmark.

## What Is Partial

- Output lifecycle is connected to wlroots and tested headlessly, including packed placement, explicit layout coordinates, `zwlr_output_manager_v1`, and mapped-client disable/re-enable plus move-output. Physical DRM modesets, physical hotplug, nested operation, and terminal-on-hardware migration are unvalidated.
- xdg-shell toplevels, popups, transients, clipboard, primary selection, lock,
  IPC (inspect and allowlisted Core actions), configuration, and IME relay
  exist and have headless tests. Terminal (foot) interactive use, Firefox, physical
  outputs, suspend/resume, and battery measurements are not recorded.
- Optional XWayland adapter compiles and fail-softs without the `Xwayland` binary. Inherited `DISPLAY` is unset; xeyes and xterm mapped headlessly when the binary is present. xclip clipboard/primary UTF-8 is bridged when an XWayland surface is focused. weston-fullscreen, weston-subsurfaces, and weston-simple-egl mapped headlessly.
- Named `exec` bindings, spatial focus and movement, resize mode, layer shell, lock-gated SHM screencopy, output power, and a logind lock-hint adapter exist and have headless tests. Adaptive grid is the default layout. The official wallpaper is `data/wallpapers/hikaru-main.png` and is installed with Hikaru. wmenu, grim, wbg, waylock, Stasis, and mako have not been run against this compositor on a GPU.

## What Is Broken or Absent

Missing or unvalidated product functionality:

- terminal/Firefox interactive acceptance on GPU hardware
- video/direct scanout certification
- session lock on a real locker plus suspend/resume
- performance and battery measurements
- GPU/backend recovery that continues the session
- X11 application compatibility beyond headless xeyes/xterm map/teardown

Known model debt: legacy per-view focus flags remain as a checked cache of the
focus record. Fixed-capacity storage is bounded but not yet configurable. New
outputs use the default workspace unless context preservation or explicit
reassignment selects another; packed layout is the default when no explicit
position is set.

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
       -> explicit in-memory Hikaru state (workspaces, sheets, groups, marks, lock, layout)
  -> hikaru_config / hikaru_ipc private libraries and hikaructl
  -> hikaru_output / hikaru_shell / hikaru_lock / hikaru_input / hikaru_xwayland adapters
       -> input event -> action -> Core mutation -> ChangeSet -> reconcile -> wlroots
  -> hikaru runtime
  -> test_core / test_config / test_ipc / test_runtime / test_output / test_input / test_lock / test_session / test_protocols / test_application
```

Core remains independent of wlroots. Protocol surfaces are associated with Core
clients, surfaces, and views through one shell adapter. Session lock, IPC, and
configuration extend that same Core rather than introducing a second compositor.
See [runtime decision](../ADR/0001-RUNTIME-FOUNDATION.md).

## Dependencies

- C11 compiler and standard C library
- Meson and Ninja
- wlroots `>=0.20.2,<0.21` via pkg-config `wlroots-0.20` (validated: 0.20.2)
- Wayland server/client `>=1.24` (validated: 1.26.90)
- Pixman `>=0.43` (validated: 0.46.4; direct dependency of output damage checks)
- xkbcommon `>=1.8` (validated: 1.13.2)
- wlroots development dependencies supplied by the distribution package `wlroots0.20`

The previously recorded dependency blocker was resolved by installing the Ubuntu
development packages. Core itself still links only the C standard library.

## Build and Test Evidence

Validation on 2026-09-14:

```bash
meson compile -C build
meson test -C build --print-errorlogs
meson test -C build/release --print-errorlogs
meson test -C build/sanitize --print-errorlogs
meson compile -C build/analyzer
```

Result: twenty tests passed in Clang debug, GCC release werror, and GCC
ASan/UBSan. GCC `-fanalyzer` compiled without diagnostics. A staged installation
and terminal/Firefox/physical hardware are not claimed by this baseline.

This validates only the model and headless runtime. It does not validate real
interactive application windows, physical devices, GPU rendering, or daily-driver
operation. Distribution dependencies were not rebuilt with sanitizers.

## Must Be Preserved

- explicit core ownership of semantic state
- deterministic, testable model operations
- output lifecycle as an explicit state transition surface
- stable naming and project identity
- focused Meson regression execution

## Daily-driver review (2026-09-15)

The modules cover Core, configuration, IPC/CLI, runtime, outputs, input, shell,
session lock and XWayland. Core is independently compilable; the Meson graph
still resolves all runtime dependencies even for a Core-only test run. A small
explicit Core-only build option would improve contributor testing without
weakening the default compositor build. Do not relax the wlroots 0.20 range to
make a rolling distro build; update the adapter deliberately or provide an
isolated supported dependency set.

The architecture is broadly aligned with the owner's workflow, but these
remaining work includes actual session/protocol integration, synchronous
reconfiguration vs event-loop progress, diagnostic bounds and hardware recovery.
E17 stages config/Core changes with startup-only XKB scope; E18 adds the ordinary
scene guard and per-output lock presentation proof; E19 stages whole-output
requests and compensates partial commits. Core and shell are large modules;
split by tested domain only when fixing one of these boundaries, not as a rewrite.
Fixed capacities are legitimate bounds but must be tested at exhaustion; the
reply buffer currently cannot report the entire allowed state. Layout also
needs client min/max-size constraints and keyboard resize acceptance.

Main still inherits parent DISPLAY and input uses waitpid(-1). PR #6 at
`dfa562a5` addresses environment/child ownership and adds IME, drag/lock,
selection bridging and application tests. Its source changes must be integrated
with the new output/CLI regressions and tested as one tree. Its reported 24-test
matrix is historical branch evidence, not a local run in this environment.
Resolved since (E26): inherited `DISPLAY` is unset at startup, and SIGCHLD
waits only for the PIDs in the owned-child table (`src/hikaru_process.c`).
The tree has no `waitpid(-1)`.

The IPC adapter now owns bounded asynchronous connections separately from the
command parser and Core actions. Its full wire/timeout contract is in TDR.
GitHub Actions ran 16/16 suites in debug and ASan/UBSan at `0095a48d`, including
actual Unix sockets and a silent-peer Wayland rendering regression. Local
dependency/socket restrictions did not apply to that CI environment.

No changes here merge PR #6 or certify it. Current prioritized findings and
behavior comparisons are maintained in [daily-driver acceptance](../DES/DAILY-DRIVER.md),
with security mechanisms in SEC and reconfiguration mechanics in TDR.

## Must Change Next

Next: terminal/Firefox interactive acceptance, physical outputs, remaining
video/scanout work, and interactive X11/GTK beyond map/teardown. Headless IME
and XWayland map/teardown coverage is not daily-driver certification.
