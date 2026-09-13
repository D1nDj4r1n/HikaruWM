# Hikaru Staged Completion Gates

**Assessment date:** 2026-09-13
**Repository version:** `0.1.0`
**Overall status:** IN PROGRESS

This ledger describes the actual Core, runtime, shell, input, lock, IPC, and
configuration implementation, not the product target. A passing build or a
tested subpath does not pass an entire gate. No gate is certified `GATE PASSED`
here. All outstanding acceptance work remains explicit, including Ghostty on
physical hardware.

## Evidence

- **E10 - Session lock protocol and sanitizer matrix (2026-09-13):** Headless `ext-session-lock-v1` client locked, unlocked, died fail-closed while LOCKED, and a replacement lock client unlocked. `hikaructl security` observed `lock=locked` / `contents_exposed=0` and restoration to `lock=normal`. GCC 13.3 ASan/UBSan (`-Db_lundef=false -Dwerror=true`) and GCC release `-Dwerror=true` each ran 13/13 tests. GCC `-fanalyzer -Dwerror=true` compiled. Clang 18 debug also ran 13/13. This machine has no Ghostty package and no GPU; physical lockers, nested sessions, and Ghostty-under-lock are not recorded.
- **E9 - xdg-shell v5 and tiled pointer hit-testing (2026-09-13):** xdg-shell is advertised at v5. `wm_capabilities` is sent only when the toplevel resource version is at least 5, so v3 test clients no longer abort the compositor. Input protocol pointer motions target tiled column geometry for 64×64 buffers. Trailing newlines were restored for `-Wnewline-eof`.
- **E8 - Config/IPC/lock model (2026-09-13):** Typed configuration, `hikaructl` command encoding, Core lock/layout/group/mark actions, and session-lock adapter code exist in-tree. Unit tests cover the config parser and IPC command replies. Super+o requests an external locker process; Core LOCKING begins when an `ext-session-lock-v1` client connects. IPC `lock`/`reload` flag bits are stripped before sending the reply. No physical lock/unlock or Ghostty-under-lock run is recorded here.
- **E7 - Managed applications (2026-09-13):** The shared shell adapter tracks real Wayland clients/surfaces and Core views. Tests cover multiple toplevels, transient parents, nested popups, map/unmap/remap, configure acknowledgement, frame callbacks, and rapid destruction. Ghostty 1.3.1 and foot 1.16.2 mapped and completed controlled termination against Hikaru headless/Pixman in an earlier slice. That is startup/map/teardown evidence only.
- **E1 - Core:** [model regression](../../tests/test_core_state.c) covers identities, focus repair, output transactions, derived split/stack/fullscreen layout, sheets, groups, marks, and lock phases.
- **E2 - Runtime:** [independent client test](../../tests/test_runtime.c) covers discovery, seat/output metadata, SHM surfaces, SIGINT/SIGTERM, live-client shutdown, invalid backend, renderer fallback, and unsafe runtime directory rejection.
- **E3 - Outputs:** [headless adapter test](../../tests/test_output_lifecycle.c) using the same adapter as `hikaru`.
- **E4 - Build matrix:** Earlier five-test matrix passed in debug/release/ASan. Additional config/IPC tests and hikaructl help/version were added; rerun the matrix before treating E4 as current.
- **E5 - Analysis:** GCC 13.3 `-fanalyzer` previously compiled without diagnostics; rerun after this slice.
- **E6 - Installation:** Staged `hikaru --version` previously reported `Hikaru 0.1.0`. Session file and `/etc/hikaru/hikaru.conf` are now installed; hikaructl is a second installed binary.

Commands are in the [README](../../README.md). Raw test logs are generated under
`build/meson-logs`; they are local build artifacts, not committed evidence archives.
No Firefox, complete GTK/Qt matrix, physical monitor, nested session, suspend/resume,
GPU recovery, performance, or battery result is claimed.

## Slice Record

- **Basic managed-window lifecycle: SLICE COMPLETE** for client/surface/view association, map/unmap, transients, and ungrabbed popups. The full Client/Surface/View Gate remains IN PROGRESS.
- **Focus/input/clipboard: IN PROGRESS.** Keyboard/pointer devices, Core actions, clipboard transfer, a KEY_E enter/release regression, and a serial-checked xdg popup grab exist in the input protocol test. Shortcut inhibit, relative pointer, pointer gestures, and constraints are implemented at adapter level without hardware certification.
- **User model/layout: IN PROGRESS.** Sheets, groups, marks, split/stack/full layout, float/maximize/fullscreen are Core-derived. Ghostty navigation on real outputs is not recorded.
- **IPC/config/lock: IN PROGRESS.** hikaructl, data-only config, and ext-session-lock exist. Headless protocol lock/unlock, fail-closed lock-client death, and replacement-locker unlock are tested. External locker spawn and hardware lock/unlock are not certified.
- **Next selected slice:** Ghostty interactive validation on a machine with a GPU and the real terminal binary; physical outputs; popup grab dismissal edge cases; optional XWayland.

## Status Summary

| Gate | Name | Status | Evidence / blocker |
| --- | --- | --- | --- |
| 0 | Repository baseline | TESTED | [Baseline](../ARC/BASELINE.md). |
| 1 | Hikaru identity | IN PROGRESS | hikaru, hikaructl, session file, config path, logs, and version strings use Hikaru. Packaging beyond Meson install remains thin. |
| 2 | Build and test foundation | TESTED | Meson/Ninja tests exist; CI workflow added. E4/E10: debug, GCC release werror, and GCC ASan/UBSan each ran the current 13-test suite. |
| 3 | Runtime foundation | IN PROGRESS | Display, backend, seat, adapters, IPC socket, shutdown; physical/nested unvalidated. |
| 4 | Client / surface / view | IN PROGRESS | Shell tracks clients/surfaces/views/popups/subsurfaces; popup grab serial-checked; click-outside dismissal unvalidated. |
| 5 | Focus and input | IN PROGRESS | Action pipeline, XKB, repeat, cursor, modes, gestures; real-device/Ghostty matrix outstanding. |
| 6 | Core user model | IN PROGRESS | Workspaces, sheets, groups, marks, and actions exist; daily navigation unvalidated. |
| 7 | Layout | IN PROGRESS | Deterministic Core presentation for split/stack/full, float, max, fullscreen. Renderer-independent tests exist; interactive resize/move lightly covered. |
| 8 | Outputs and multi-monitor | IN PROGRESS | Headless transactions; physical hotplug unvalidated. |
| 9 | Scaling | IN PROGRESS | Output scale/transform plus fractional-scale notify; mixed-scale apps unvalidated. |
| 10 | Rendering | IN PROGRESS | Scene damage path plus presentation-time hook; scanout/video unvalidated. |
| 11 | Application compatibility | NOT STARTED | No current Ghostty/Firefox interactive matrix for this slice. |
| 12 | Clipboard / popups / transients | IN PROGRESS | Clipboard transfer tested; primary selection and DnD serial-checked; popup grab serial-checked in the input protocol test; click-outside dismissal and hardware menus unvalidated. |
| 13 | Fullscreen / video | IN PROGRESS | Core fullscreen/maximize exist; video/scanout unvalidated. |
| 14 | Session lock | IN PROGRESS | Core phases + ext-session-lock adapter; headless lock/unlock/fail-closed/replacement tested (E10). Hardware lock/unlock and suspend/resume unvalidated. |
| 15 | Security hardening | IN PROGRESS | Directory checks, lock fail-closed, IPC 0600, no capture global; no security audit. |
| 16 | IPC and diagnostics | IN PROGRESS | hikaructl over a private Unix socket; command unit tests exist. |
| 17 | Configuration | IN PROGRESS | Parse/validate/typed apply/reload-keep-old; live reload on a daily session unvalidated. |
| 18 | XWayland | NOT STARTED | No XWayland adapter. |
| 19 | Performance | NOT STARTED | No representative measurements. |
| 20 | Battery | NOT STARTED | No laptop workload. |
| 21 | Failure recovery | IN PROGRESS | Model rollback and shutdown cleanup; GPU recovery absent. |
| 22 | Daily-driver candidate | NOT STARTED | Real-application and hardware acceptance incomplete. |
| 23 | Hardened daily driver | NOT STARTED | No candidate certification. |
| 24 | Release ready | NOT STARTED | 0.1.0 is a development identifier. |
| 25 | Long-term maintenance | NOT STARTED | No release yet. |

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
- **Evidence:** E2/E6/E10; standard Wayland `wayland-N` socket naming intentionally retained.
- **Known limitations:** Historical Hikari references remain in engineering guidance where they describe provenance or assumptions.
- **Blocking issues:** Distribution packaging beyond Meson install remains thin.
- **Date:** 2026-09-13

## Gate 2: Build and Test Foundation

- **Status:** TESTED
- **Scope:** Current Core and runtime development pipeline.
- **Required implementation:** Meson setup, compile, and test paths.
- **Required tests:** Repeatable debug, release, ASan/UBSan, warning, and test commands documented and exercised.
- **Required real-world validation:** Reproduction on another supported installation remains outstanding.
- **Evidence:** E4/E5/E6/E10: current 13-test suite passed in Clang debug, GCC release werror, and GCC ASan/UBSan; GCC `-fanalyzer` compiled without diagnostics.
- **Known limitations:** CI is Ubuntu 24.04 only; distribution libraries are not sanitizer-instrumented; Clang ASan runtime was incomplete on one development image (GCC used for sanitizers).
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

- **Status:** IN PROGRESS
- **Scope:** Window geometry, placement, stacking, and layout policy.
- **Required implementation:** Deterministic window arrangement, resize/move, floating, fullscreen interaction, and workspace/sheet changes.
- **Required tests:** Renderer-independent layout cases and constraints.
- **Required real-world validation:** Arrange and navigate real windows predictably.
- **Evidence:** E1; split/stack/full, float, maximize, and fullscreen presentation are Core-derived. Interactive move/resize is lightly covered.
- **Known limitations:** Daily navigation and mixed floating/tiled ergonomics unvalidated on hardware.
- **Blocking issues:** Ghostty/Firefox layout acceptance missing.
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

- **Status:** IN PROGRESS
- **Scope:** Security boundary NORMAL -> LOCKING -> LOCKED -> UNLOCKING -> NORMAL.
- **Required implementation:** Deny normal input/focus/content while locked, explicit unlock, and secure failure behavior.
- **Required tests:** Lock/unlock, client activity/destruction, output changes, focus events, and lock-client failure.
- **Required real-world validation:** Locking and suspend/resume on a real session.
- **Evidence:** E1/E10: Core phases plus headless protocol lock/unlock, fail-closed death, and replacement locker. Super+o/`hikaructl lock` spawn an external locker and do not Core-lock by themselves.
- **Known limitations:** No hardware locker, nested session, or suspend/resume evidence. Fail-closed death leaves a blank locked session until a new lock client appears.
- **Blocking issues:** Do not treat this as a certified protected login session.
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
- **Evidence:** E8/E10: command unit tests plus live `hikaructl` against a headless runtime during the session-lock protocol test. Socket mode 0600.
- **Known limitations:** No authorization beyond Unix socket credentials/mode; not a remote admin API.
- **Blocking issues:** Daily-session diagnostic use unvalidated.
- **Date:** 2026-09-13

## Gate 17: Configuration

- **Status:** IN PROGRESS
- **Scope:** Parse -> validate -> typed configuration -> runtime.
- **Required implementation:** Startup and appropriately reloadable data-only configuration, atomic validation, and diagnostics.
- **Required tests:** Valid/invalid inputs, failure preservation, reload, and resource bounds.
- **Required real-world validation:** Install and reload configuration without losing a working session.
- **Evidence:** E8; parser/unit tests and invalid-reload-keeps-session in runtime. Sample `/etc/hikaru/hikaru.conf`.
- **Known limitations:** Live reload on a daily session unvalidated. Commands must be unqualified names.
- **Blocking issues:** Hardware/session reload acceptance outstanding.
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
