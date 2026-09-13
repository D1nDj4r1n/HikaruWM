# Hikaru Staged Completion Gates

**Assessment date:** 2026-09-13
**Repository version:** `0.1.0`
**Overall status:** IN PROGRESS

This ledger describes the actual Core, runtime, and output implementation, not
the product target. A passing build or a tested subpath does not pass an entire
gate. No gate is certified `GATE PASSED` here. All outstanding acceptance work
remains explicit, including Ghostty and physical hardware validation.

## Evidence

- **E7 - Managed applications (2026-09-13):** The shared shell adapter tracks real Wayland clients/surfaces and Core views. Tests cover multiple toplevels, transient parents, nested popups, map/unmap/remap, configure acknowledgement, frame callbacks, and rapid destruction. Ghostty 1.3.1 and foot 1.16.2 mapped and completed controlled termination against Hikaru headless/Pixman. This is startup/map/teardown evidence only: no interactive keyboard, pointer, clipboard transfer, fullscreen, or physical-output claim. Ghostty used the Ubuntu 24.04 community package linked by its official installation docs, release `1.3.1-0-ppa2`, SHA-256 `478d440153ef544426418efc7d6d8901715359f452c46be29071901a94b8cd47`, extracted without installation scripts.
- **E1 - Core:** [model regression](../../tests/test_core_state.c) passes. Covers stable view/output IDs, stale references, identity exhaustion, output transactions and rollback, logical geometry, focus ownership, workspace preservation, and mark cleanup.
- **E2 - Runtime:** [independent client test](../../tests/test_runtime.c) passes with zero, one, and two headless outputs. Tests discovery, seat/output metadata, repeated SHM surface/subsurface commits, SIGINT/SIGTERM, live-client shutdown, invalid backend, renderer fallback, and unsafe runtime directory rejection.
- **E3 - Outputs:** [headless adapter test](../../tests/test_output_lifecycle.c) passes using the same adapter as `hikaru`. Tests add/remove, resize requests, explicit refresh, scale/rotation, logical geometry agreement, disable/re-enable, no-op configurations, twenty reconnect cycles, capacity rejection, rendered pixels, submission/presentation observations, and bounded idle with no new submissions.
- **E4 - Build matrix:** Five registered tests passed in each of debug, strict release, and ASan/UBSan builds. Release uses `b_ndebug=true` with assertions explicitly retained in tests. Sanitizer build uses normal undefined-symbol linker checks. System dependencies were not rebuilt with sanitizers.
- **E5 - Analysis:** GCC 13.3 `-fanalyzer`, warning level 3, and warnings-as-errors compiled all targets without diagnostics. This is not a security audit or a fuzzing result.
- **E6 - Installation:** Staged `hikaru --version` reported `Hikaru 0.1.0`; the independent client lifecycle test also passed against the staged executable with `LD_LIBRARY_PATH` unset.

Commands are in the [README](../../README.md). Raw test logs are generated under
`build/meson-logs`, `build/release/meson-logs`, and `build/sanitize/meson-logs`;
they are local build artifacts, not committed evidence archives. Results above
were observed on 2026-09-13 with Ubuntu 24.04, wlroots 0.17.1, Wayland 1.22.0,
and Pixman 0.42.2. Ghostty/foot scope is limited to E7. No Firefox, complete GTK/Qt
matrix, physical monitor, nested session, suspend/resume, GPU recovery, performance,
or battery result is claimed.

## Slice Record

- **Basic managed-window lifecycle: SLICE COMPLETE** for client/surface/view association, initial placement, map/unmap/remap, raw subsurfaces, ungrabbed nested popups, frame callbacks, and cleanup. E1/E2/E7 provide model, protocol, and narrow real-application evidence. The full Client/Surface/View Gate remains IN PROGRESS: popup grabs, full input, and wider application/hardware scenarios still require validation.
- **Clipboard startup compatibility: IN PROGRESS.** The foot startup reproducer failed without `wl_data_device_manager`; the global and Core focus/serial authorization now allow startup. Actual data transfer, unfocused-client protocol tests, primary selection, and drag/drop remain required.
- **Next selected slice: Focus/Input.** Add keyboard and pointer device lifetimes and semantic actions on the existing shell, then validate protocol input and clipboard transfer before widening scope.

## Status Summary

| Gate | Name | Status | Evidence / blocker |
| --- | --- | --- | --- |
| 0 | Repository baseline | TESTED | [Baseline](../ARC/BASELINE.md); source inventory, architecture, dependencies, current tests, and limitations recorded. |
| 1 | Hikaru identity | IN PROGRESS | E2/E6: executable, help/version, logs, and staged installation use Hikaru; packaging and session surfaces absent. |
| 2 | Build and test foundation | TESTED | E4/E5/E6: debug, release, sanitizers, static analysis, and staged installation verified; no CI yet. |
| 3 | Runtime foundation | IN PROGRESS | E2/E3: display, backend, allocator, renderer, seat, output adapter, and shutdown integrated; physical/nested operation unvalidated. |
| 4 | Client / surface / view | IN PROGRESS | E1/E2: Core view lifecycle and protocol surfaces tested separately; no Core Client/SurfaceTree adapter or xdg-shell. |
| 5 | Focus and input | IN PROGRESS | E1: hierarchical Core focus and output repair; seat has no input capabilities or action pipeline. |
| 6 | Core user model | IN PROGRESS | Workspace, sheet, focus, and mark primitives exist; view-destruction invalidation is tested, while sheet derivation, groups, and user operations are incomplete. |
| 7 | Layout | NOT STARTED | No layout or geometry engine. |
| 8 | Outputs and multi-monitor | IN PROGRESS | E1/E2/E3: stable IDs and transactional headless lifecycle; physical hotplug and application migration unvalidated. |
| 9 | Scaling | IN PROGRESS | E1/E3: physical/logical output geometry and fractional scale/rotation; application scaling protocols absent. |
| 10 | Rendering | IN PROGRESS | E3: scene background pixels, damage-driven submissions, and idle/no-op checks; application pipeline and explicit sync absent. |
| 11 | Application compatibility | NOT STARTED | Ghostty is primary terminal target; no real-application matrix run. |
| 12 | Clipboard / popups / transients | IN PROGRESS | E2: basic subsurface lifecycle; clipboard, popups, dialogs, and grabs absent. |
| 13 | Fullscreen / video | NOT STARTED | No managed windows or video/fullscreen policy. |
| 14 | Session lock | NOT STARTED | No security state machine or lock protocol path. |
| 15 | Security hardening | IN PROGRESS | E2/E4/E5: directory checks, sanitizers, static analysis; no complete security review or lock boundary. |
| 16 | IPC and diagnostics | IN PROGRESS | Local runtime diagnostics exist; no control socket or hikaructl. Wayland socket is not control IPC. |
| 17 | Configuration | NOT STARTED | No parser, validator, typed configuration, or reload path. |
| 18 | XWayland | NOT STARTED | No XWayland adapter. |
| 19 | Performance | NOT STARTED | No representative performance measurements; bounded idle submission test is not a benchmark. |
| 20 | Battery | NOT STARTED | No laptop workload or battery baseline. |
| 21 | Failure recovery | IN PROGRESS | E1/E2/E3: invalid requests, cleanup, output removal, and model rollback; GPU recovery absent. |
| 22 | Daily-driver candidate | NOT STARTED | Window management, input, clipboard, lock, and real-application requirements incomplete. |
| 23 | Hardened daily driver | NOT STARTED | No real-world, physical hardware, full recovery, or release acceptance evidence. |
| 24 | Release ready | NOT STARTED | E6 verifies only executable installation; no usable session or stable release acceptance. |
| 25 | Long-term maintenance | NOT STARTED | Perpetual post-release gate; release has not been reached. |

## Gate Checklists

## Gate 0: Repository Baseline

- **Status:** TESTED
- **Scope:** Existing C Core, runtime, output adapter, build, and tests.
- **Required implementation:** Source/dependency/identity/provenance inventory and architecture map maintained.
- **Required tests:** Current build and test matrix identified and run.
- **Required real-world validation:** Not applicable to this documentation gate.
- **Evidence:** [baseline](../ARC/BASELINE.md), E1-E6.
- **Known limitations:** Available source/history does not establish a substantial inherited compositor; provenance beyond it is not inferred.
- **Blocking issues:** None for baseline understanding.
- **Date:** 2026-09-13

## Gate 1: Hikaru Identity

- **Status:** IN PROGRESS
- **Scope:** Project-owned naming and public identity.
- **Required implementation:** Existing source/build/runtime identity uses Hikaru; complete future packaging, configuration, control CLI, and session naming.
- **Required tests:** Help/version, installed runtime, and future installed-product identity audit.
- **Required real-world validation:** Full installed session interaction remains outstanding.
- **Evidence:** E2/E6; standard Wayland `wayland-N` socket naming intentionally retained.
- **Known limitations:** Historical Hikari references remain in engineering guidance where they describe provenance or assumptions.
- **Blocking issues:** Packaging, session files, configuration, and hikaructl are absent.
- **Date:** 2026-09-13

## Gate 2: Build and Test Foundation

- **Status:** TESTED
- **Scope:** Current Core and runtime development pipeline.
- **Required implementation:** Meson setup, compile, and test paths.
- **Required tests:** Repeatable debug, release, ASan/UBSan, warning, and test commands documented and exercised.
- **Required real-world validation:** Reproduction on another supported installation remains outstanding.
- **Evidence:** E4/E5/E6: five tests passed in each runtime build; static analysis completed without diagnostics.
- **Known limitations:** No CI; distribution libraries are not sanitizer-instrumented; other toolchains unvalidated.
- **Blocking issues:** No observed critical build failure in the validated environment.
- **Date:** 2026-09-13

## Gate 3: Runtime Foundation

- **Status:** IN PROGRESS
- **Scope:** Process, Wayland display/event loop, backend, seat, renderer, allocator, and output adapter.
- **Required implementation:** Startup, owned resource cleanup, shutdown signals, and fatal diagnostics exist; real device operation remains unvalidated.
- **Required tests:** Independent clients, startup rejection, live-client cleanup, backend lifecycle, and installed runtime.
- **Required real-world validation:** Nested and physical session startup/shutdown.
- **Evidence:** E2/E3/E4/E6; [ownership decision](../ADR/0001-RUNTIME-FOUNDATION.md).
- **Known limitations:** Seat advertises zero input capabilities; no managed application windows.
- **Blocking issues:** Input/client adapters and physical/nested acceptance are missing.
- **Date:** 2026-09-13

## Gate 4: Client / Surface / View

- **Status:** IN PROGRESS
- **Scope:** Core view records and separate wlroots protocol surfaces.
- **Required implementation:** Connect stable Client/SurfaceTree/View lifetimes; add managed mapping, unmapping, toplevels, popups, and transients.
- **Required tests:** Existing ID/mark/focus and raw surface tests must be extended to complete client ownership and destruction.
- **Required real-world validation:** Multiple real application windows, abrupt exit, popups, and rapid open/close.
- **Evidence:** E1/E2; stable IDs and raw SHM/subsurface lifecycles tested separately.
- **Known limitations:** Client connections and protocol surfaces are not yet associated with Core views.
- **Blocking issues:** xdg-shell and client adapter are missing; development packages are available.
- **Date:** 2026-09-13

## Gate 5: Focus and Input

- **Status:** IN PROGRESS
- **Scope:** Hierarchical Core focus and runtime seat.
- **Required implementation:** XKB, layouts/modifiers/repeat/compose, keyboard and pointer devices, grabs, cursor, action pipeline, and modal states.
- **Required tests:** Core ownership and output-focus tests exist; device, action, mode, and protocol input tests remain required.
- **Required real-world validation:** Ghostty keyboard/pointer workflows, multiple keyboards, layout switching, and popup focus.
- **Evidence:** E1/E2 verify focus invariants and a zero-capability seat only.
- **Known limitations:** No input is routed to clients; per-view focus flags remain a checked legacy cache.
- **Blocking issues:** Input and managed-client adapters absent.
- **Date:** 2026-09-13

## Gate 6: Core User Model

- **Status:** IN PROGRESS
- **Scope:** Workspace, sheet, group, and mark semantics.
- **Required implementation:** Complete switching/movement, authoritative active sheets and derivation, group membership/operations, mark jump, and focus restoration.
- **Required tests:** Primitives and destruction cleanup tested; action sequences, groups, visibility, and layout derivation required.
- **Required real-world validation:** Ghostty/Firefox navigation and movement across all contexts.
- **Evidence:** E1; workspaces/views/marks survive output loss without identity renumbering.
- **Known limitations:** No groups, active-sheet state, mark jump, or complete action model.
- **Blocking issues:** Semantic actions and managed view reconciliation remain missing.
- **Date:** 2026-09-13

## Gate 7: Layout

- **Status:** NOT STARTED
- **Scope:** Window geometry, placement, stacking, and layout policy.
- **Required implementation:** Deterministic window arrangement, resize/move, floating, fullscreen interaction, and workspace/sheet changes.
- **Required tests:** Renderer-independent layout cases and constraints.
- **Required real-world validation:** Arrange and navigate real windows predictably.
- **Evidence:** No window layout evidence; output placement in E3 is a different scope.
- **Known limitations:** Core views have no managed window geometry.
- **Blocking issues:** Client/view integration and layout implementation absent.
- **Date:** 2026-09-13

## Gate 8: Outputs and Multi-Monitor

- **Status:** IN PROGRESS
- **Scope:** Core output lifecycle and shared wlroots adapter.
- **Required implementation:** Stable IDs, transactions, mode/refresh/scale/transform, disable/re-enable, removal, context repair, and derived layout implemented for the tested headless path.
- **Required tests:** E1/E2/E3 cover current paths; physical backend rejection/failure injection and connected-client hotplug sequences remain required.
- **Required real-world validation:** Laptop, external and multiple monitors, unplug/reconnect, modes, refresh, transforms, and application migration.
- **Evidence:** E1/E2/E3/E4; actual headless backend events, registry metadata, scene pixels, and twenty reconnect cycles.
- **Known limitations:** Eight-output bound; lifetime IDs are not persistent connector IDs; default/mirrored workspace assignments are not full presentation policy. Modesets may temporarily clear before the scene frame.
- **Blocking issues:** Physical/nested validation, managed application migration, and GPU/backend failure recovery unimplemented or unvalidated.
- **Date:** 2026-09-13

## Gate 9: Scaling

- **Status:** IN PROGRESS
- **Scope:** Physical output modes versus logical geometry.
- **Required implementation:** Output scale and transforms exist; complete surface/buffer scale, viewports, fractional-scale protocol, and client movement.
- **Required tests:** Geometry agreement tested at fractional scales; mixed-scale real surfaces and output migration required.
- **Required real-world validation:** Ghostty/Firefox between differently scaled displays.
- **Evidence:** E1/E3; 1.25/1.5 scales and rotated logical geometry.
- **Known limitations:** Scale bound 0.25-8; no application scaling protocol or viewport support yet.
- **Blocking issues:** Managed surfaces, protocol support, and real application/hardware acceptance missing.
- **Date:** 2026-09-13

## Gate 10: Rendering

- **Status:** IN PROGRESS
- **Scope:** Scene, damage, output submission, and internal presentation events.
- **Required implementation:** Background rendering and demand-driven submission implemented; complete application scenes, frame callbacks, presentation protocol, buffer synchronization, and release behavior.
- **Required tests:** Pixel, no-op, and bounded idle tests exist; application damage, frame timing, synchronization, and release tests required.
- **Required real-world validation:** Normal desktop, video, fullscreen, and real GPU rendering.
- **Evidence:** E3/E4; nonblank scene pixels, separate submission/presentation observations, no idle/no-op submissions in the tested interval.
- **Known limitations:** No application scene or explicit sync; modeset clear buffers are not scene frames; no latency or wakeup benchmark.
- **Blocking issues:** Managed clients and remaining rendering protocols absent.
- **Date:** 2026-09-13

## Gate 11: Application Compatibility

- **Status:** NOT STARTED
- **Scope:** Ghostty, Firefox, GTK, Qt, Neovim/editor, popup, fullscreen, video, and clipboard workloads.
- **Required implementation:** Complete the protocols and policies needed by ordinary applications without app-specific behavior.
- **Required tests:** Focus, resize, menus/dialogs, clipboard, fullscreen, scaling, keyboard, pointer, rapid creation/destruction.
- **Required real-world validation:** Run the application matrix; Ghostty is the primary terminal target, never a dependency.
- **Evidence:** No application acceptance run. Raw protocol tests E2 do not qualify.
- **Known limitations:** Normal windows cannot run in the current runtime.
- **Blocking issues:** xdg-shell, input, window layout, clipboard, and other application paths missing.
- **Date:** 2026-09-13

## Gate 12: Clipboard / Popups / Transients

- **Status:** IN PROGRESS
- **Scope:** Data transfer and transient surface relationships.
- **Required implementation:** Clipboard ownership/offers, drag/drop, popups/dialogs/menus/tooltips, grabs, positioning, and dismissal.
- **Required tests:** Basic subsurface lifecycle exists; cross-client transfer and full transient/grab destruction tests required.
- **Required real-world validation:** Ordinary Ghostty, GTK, Qt, and Firefox interaction without workarounds.
- **Evidence:** E2 for synchronized subsurface creation, SHM commit, and destruction only.
- **Known limitations:** No clipboard, primary selection, xdg popup, or transient policy.
- **Blocking issues:** Client adapter and protocol implementations absent.
- **Date:** 2026-09-13

## Gate 13: Fullscreen / Video

- **Status:** NOT STARTED
- **Scope:** Normal/maximized/fullscreen transitions and video workloads.
- **Required implementation:** Output selection, geometry/focus restoration, stacking, input, efficient damage, and a scanout-compatible design.
- **Required tests:** Entry/exit, output loss, focus/input, restoration, and playback scenarios.
- **Required real-world validation:** Fullscreen Ghostty/Firefox, video, and representative fullscreen applications.
- **Evidence:** No fullscreen or video acceptance.
- **Known limitations:** Using the wlroots scene API does not prove direct scanout or video support.
- **Blocking issues:** Managed windows, input, and fullscreen policy absent.
- **Date:** 2026-09-13

## Gate 14: Session Lock

- **Status:** NOT STARTED
- **Scope:** Security boundary NORMAL -> LOCKING -> LOCKED -> UNLOCKING -> NORMAL.
- **Required implementation:** Deny normal input/focus/content while locked, explicit unlock, and secure failure behavior.
- **Required tests:** Lock/unlock, client activity/destruction, output changes, focus events, and lock-client failure.
- **Required real-world validation:** Locking and suspend/resume on a real session.
- **Evidence:** None; the rendered background is not a lock implementation.
- **Known limitations:** No protection for session contents or input is claimed.
- **Blocking issues:** Security state and lock protocol absent; do not use as a protected login session.
- **Date:** 2026-09-13

## Gate 15: Security Hardening

- **Status:** IN PROGRESS
- **Scope:** Memory ownership, privileges, IPC/configuration, client isolation, capture, XWayland, lock, and recovery.
- **Required implementation:** Complete security controls and a documented threat-model review for all exposed paths.
- **Required tests:** ASan/UBSan/static analysis exist; fault injection, relevant fuzz/property tests, and security regressions remain required.
- **Required real-world validation:** Review deployment privileges, dependencies, isolation, and locking on supported systems.
- **Evidence:** E2/E4/E5; [current controls](../ADR/0001-RUNTIME-FOUNDATION.md) and [protocol exposure](../DES/PROTOCOLS.md).
- **Known limitations:** System libraries uninstrumented; no complete security review or real lock.
- **Blocking issues:** Security-critical product paths remain missing and must not be self-certified.
- **Date:** 2026-09-13

## Gate 16: IPC and Diagnostics

- **Status:** IN PROGRESS
- **Scope:** Local inspection and control, not remote administration.
- **Required implementation:** hikaructl over an authorized Unix socket for state, outputs, views, focus, contexts, input, renderer, security, lock, and reload; reject arbitrary shell execution.
- **Required tests:** Framing, malformed input, authorization, lifetime, and command behavior.
- **Required real-world validation:** Diagnose common session failures without a debugger.
- **Evidence:** E2/E6 for local runtime/output logs and help/version only.
- **Known limitations:** The Wayland socket is not a control IPC implementation.
- **Blocking issues:** Control protocol, authorization, and hikaructl absent.
- **Date:** 2026-09-13

## Gate 17: Configuration

- **Status:** NOT STARTED
- **Scope:** Parse -> validate -> typed configuration -> runtime.
- **Required implementation:** Startup and appropriately reloadable data-only configuration, atomic validation, and diagnostics.
- **Required tests:** Valid/invalid inputs, failure preservation, reload, and resource bounds.
- **Required real-world validation:** Install and reload configuration without losing a working session.
- **Evidence:** No Hikaru configuration implementation; wlroots environment selection is infrastructure, not this gate.
- **Known limitations:** No configuration parser or typed reload path.
- **Blocking issues:** Configuration schema and implementation absent.
- **Date:** 2026-09-13

## Gate 18: XWayland

- **Status:** NOT STARTED
- **Scope:** Optional isolated X11 compatibility.
- **Required implementation:** Adapter to common clients/views for lifecycle, focus, stacking, fullscreen, input, clipboard, and failure isolation.
- **Required tests:** Native-only operation plus adapter lifecycle and XWayland failure tests when enabled.
- **Required real-world validation:** Representative X11 applications with XWayland enabled.
- **Evidence:** Current native runtime has no XWayland dependency; no compatibility test performed.
- **Known limitations:** No X11 support.
- **Blocking issues:** Common managed client path and optional adapter absent.
- **Date:** 2026-09-13

## Gate 19: Performance

- **Status:** NOT STARTED
- **Scope:** Idle CPU/memory/wakeups, startup, render frequency, frame/input latency, and output changes.
- **Required implementation:** Representative benchmark workload and measurement procedure.
- **Required tests:** Idle, Ghostty, Neovim, Firefox, video/fullscreen, contexts, and external monitor comparisons.
- **Required real-world validation:** Measurements on supported graphics/input hardware.
- **Evidence:** E3 only checks submission counts in a bounded idle/no-op test; no performance result.
- **Known limitations:** Headless test duration is not a latency or CPU benchmark.
- **Blocking issues:** Application workloads and measurement baseline absent.
- **Date:** 2026-09-13

## Gate 20: Battery

- **Status:** NOT STARTED
- **Scope:** Laptop CPU/GPU activity, wakeups, timers, render frequency, and external displays.
- **Required implementation:** Established project energy/activity baseline and comparison process.
- **Required tests:** Idle, Ghostty, Neovim, Firefox, video, fullscreen, context switching, external monitor, and suspend/resume.
- **Required real-world validation:** Laptop hardware and power measurements against the baseline.
- **Evidence:** None; no battery claim derives from E3.
- **Known limitations:** Virtual/headless outputs do not represent laptop power behavior.
- **Blocking issues:** Real workloads, hardware measurements, and baseline absent.
- **Date:** 2026-09-13

## Gate 21: Failure Recovery

- **Status:** IN PROGRESS
- **Scope:** Detect, classify, isolate, recover, report, and continue when safe.
- **Required implementation:** Preserve valid state on failure; complete client, output, config/IPC, XWayland, resource exhaustion, and renderer/backend recovery paths.
- **Required tests:** Existing rejection/cleanup/output tests plus fault injection and all component failure scenarios.
- **Required real-world validation:** Recoverable failures during real application and monitor workflows.
- **Evidence:** E1/E2/E3: model rollback, stale-ID rejection, output loss, capacity rejection, startup failure, and client cleanup.
- **Known limitations:** Backend/renderer loss or frame commit failure terminates rather than recovers; GPU/allocator failure paths not fault-injection tested.
- **Blocking issues:** Full recovery policy and unimplemented component boundaries remain open.
- **Date:** 2026-09-13

## Gate 22: Daily-Driver Candidate

- **Status:** NOT STARTED
- **Scope:** Login -> Hikaru -> Ghostty/Neovim/Firefox -> work -> lock/suspend/resume -> logout.
- **Required implementation:** All ordinary input, context, layout, clipboard/transient, video, output/scaling, security, and recovery workflows.
- **Required tests:** Full application and system acceptance sequence.
- **Required real-world validation:** Substantial maintainer work without recurring compositor blockers.
- **Evidence:** None; headless runtime/output success is insufficient.
- **Known limitations:** Normal application workflow cannot currently run.
- **Blocking issues:** Multiple foundational software gates and all daily-use acceptance remain incomplete.
- **Date:** 2026-09-13

## Gate 23: Hardened Daily Driver

- **Status:** NOT STARTED
- **Scope:** Trustworthy daily operation with documented limitations.
- **Required implementation:** Regression suite, app/hardware matrix, recovery/install/diagnostic docs, performance baseline, limitations, and release notes for a usable candidate.
- **Required tests:** Full regression, sanitizer, hardware, compatibility, and recovery acceptance.
- **Required real-world validation:** Candidate use and no known critical blockers in the covered release scope.
- **Evidence:** E1-E6 are partial foundations only, not this gate.
- **Known limitations:** No daily-driver candidate, full security boundary, or operational matrix.
- **Blocking issues:** Gate 22 and preceding critical acceptance incomplete.
- **Date:** 2026-09-13

## Gate 24: Release Ready

- **Status:** NOT STARTED
- **Scope:** Source, tests, docs, build, installation, configuration, recovery, version, and release notes agree.
- **Required implementation:** Complete stable release packaging and truthful operational documentation.
- **Required tests:** Clean build/test/sanitizers, application/hardware/configuration acceptance, security and performance reviews.
- **Required real-world validation:** Clean installation and supported session operation.
- **Evidence:** E6 verifies executable staging only.
- **Known limitations:** Version 0.1.0 is a development identifier, not a stable release certification.
- **Blocking issues:** Critical gates through hardened daily driver remain incomplete; no stable publishing justified.
- **Date:** 2026-09-13

## Gate 25: Long-Term Maintenance

- **Status:** NOT STARTED
- **Scope:** Perpetual post-release correctness, stability, security, compatibility, maintainability, performance, and battery preservation.
- **Required implementation:** Maintain regression ownership and reopen gates affected by significant changes.
- **Required tests:** Relevant existing and newly affected gate suites for each change.
- **Required real-world validation:** Ongoing supported application and hardware validation.
- **Evidence:** No released product exists yet; present tests establish only an initial regression base.
- **Known limitations:** This gate has no permanent completion point.
- **Blocking issues:** Release and preceding acceptance have not been reached.
- **Date:** 2026-09-13

## Gate Advancement Rule

Continue on the existing runtime with Client/SurfaceTree/View integration,
xdg-shell, input, and window layout. A background frame and protocol roundtrip
are not application usability. Preserve the output/Core tests while extending
the ChangeSet boundary. When acceptance regresses, record `REGRESSED`, add a
reproducer and regression test, fix the cause, and rerun the affected gate before
restoring any earlier status. No future feature may bypass these requirements.
