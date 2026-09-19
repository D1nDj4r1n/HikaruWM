# Hikaru Staged Completion Gates

**Assessment date:** 2026-09-17
**Repository version:** `0.1.0`
**Overall status:** IN PROGRESS

This ledger describes the actual Core, runtime, shell, input, lock, IPC, and
configuration implementation, not the product target. A passing build or a
tested subpath does not pass an entire gate. No gate is certified `GATE PASSED`
here. All outstanding acceptance work remains explicit, including Ghostty on
physical hardware.

## Evidence

- **E19 — Whole-output request staging and rollback (2026-09-17, `8b41f55b`):**
  [GitHub Actions run 35211104508](https://github.com/D1nDj4r1n/HikaruWM/actions/runs/35211104508)
  passed 18/18 suites in debug (`105168548644`) and ASan/UBSan/werror
  (`105168548479`), with zero failures, skips or timeouts. Real headless outputs
  and production manager callbacks exercise all-head prevalidation, backend test
  rejection, second-head commit failure with reverse rollback, position-only
  staging, disabled-output restoration/re-enable and terminal rollback failure.
  Backend failure and protocol reply observation are injected at narrow boundaries.
  Physical simultaneous modesetting, shared GPU resources and recovery are not
  certified; see the output transaction contract in TDR.

- **E18 — Protected lock presentation (2026-09-16, `5adb0f38`):**
  [GitHub Actions run 35105365290](https://github.com/D1nDj4r1n/HikaruWM/actions/runs/35105365290)
  passed 17/17 suites in debug (`104825059673`) and ASan/UBSan/werror
  (`104825059778`), with zero failures, skips or timeouts. Real headless/Pixman
  outputs and a Wayland locker exercise delayed/failed/stale presentation,
  ordinary-scene pixels and late children, a new hotplugged output, balanced
  software-cursor locks, unlock and a fresh lock generation with no surfaces.
  The opaque timeout cannot acknowledge an output lacking presentation proof.
  Presentation delivery is deliberately intercepted/injected in this test;
  physical GPU/cursor planes, actual auxiliary clients and suspend are unvalidated.

- **E17 — Transactional configuration reload (2026-09-16, `dbddca54`):**
  [GitHub Actions run 35103411914](https://github.com/D1nDj4r1n/HikaruWM/actions/runs/35103411914)
  passed 16/16 suites in debug (`104818325258`) and ASan/UBSan/werror
  (`104818325502`), with zero failures, skips or timeouts. Tests cover late Core
  capacity failure without mutation, strict numeric/file bounds, whole-reload
  rejection for changed XKB settings, retained contexts/marks and subsequent
  successful reload. Two actual headless keyboards and their group retain
  keymap/XKB-state pointers, pressed Shift and modifiers when repeat changes.
  XKB layout/variant/options are startup-only, not a live keymap transaction.
  Synchronous filesystem latency and deployment keyboard/session acceptance remain.

- **E16 — Asynchronous IPC (2026-09-15, `0095a48d`):**
  [GitHub Actions run 35003444550](https://github.com/D1nDj4r1n/HikaruWM/actions/runs/35003444550)
  built the complete branch on Ubuntu 24.04. Debug job `104497211394` and GCC
  ASan/UBSan/werror job `104497211130` each passed 16/16 suites, with zero failures,
  skips or timeouts. This includes the earlier output/CLI fixes and actual Unix
  stream CLI tests. The new IPC test covers split and invalid frames, request
  bounds, EINTR/short writes/EAGAIN, real kernel send backpressure, 16-client
  capacity, absolute expiry, disconnected receivers and pending-client teardown.
  The runtime lifecycle test maps windows and receives frame callbacks with a
  silent IPC peer connected. No socket stand-in is used for that runtime test.
  The transport-specific test uses real sockets/event sources plus narrow send
  fault injection for reproducible partial-write paths.
  This closes the source-confirmed server transport defect. Whole gates remain
  IN PROGRESS: lock presentation, reload/output transactions, diagnostic capacity,
  application/GPU, physical hotplug, suspend and battery acceptance are open.
  The earlier local limitations below still apply locally; CI supplied the
  missing runtime dependencies and Unix-socket permissions, not physical hardware.


- **Daily-driver review and CLI transport (2026-09-15):** Static review found
  blocking IPC/unsafe trimming, premature lock acknowledgement, non-atomic
  config/keymap reload and incomplete multi-output testing/rollback. See
  [the acceptance plan](../DES/DAILY-DRIVER.md), SEC and TDR for scope and
  closure criteria. `tests/test_ctl_transport.c` failed before the CLI fix
  and passed afterwards with deterministic one-byte reads/writes and EINTR,
  empty/truncated replies, ERR and success responses. GCC strict compilation
  and `-fanalyzer` passed for the CLI. Real Unix stream tests were added as
  `tests/test_ctl.py` but socket creation returns EPERM here, so no live result
  is claimed locally; E16 subsequently supplies the CI result. The read-only preflight runs and correctly reports missing
  build prerequisites. No daily-driver gate passes or advances.

- **Packed-output overlap regression (2026-09-15, baseline `b6acb590`):**
  With an explicit 800-pixel output at `(0,0)` followed by two packed 800-pixel
  outputs, both packed outputs resolved to `x=800`. The new model regression
  failed before the fix and passes with packed positions `800` and `1600`.
  Geometry now continues from the preceding packed output's resolved right
  edge. Tests cover all three discovery positions for the explicit output,
  disable/re-enable/removal, scaled/rotated obstacles, vertical edge contact,
  query purity, and rejection of an unrepresentable right edge. The complete
  Core test executable passed with GCC 13.3 strict warnings in default and
  `-O2` builds, and ASan/UBSan with `ASAN_OPTIONS=detect_leaks=0`; GCC
  `-fanalyzer -Werror` compiled Core without diagnostics. LeakSanitizer failed
  because the execution environment uses ptrace, so leak checking is not
  claimed. The production patch also applied to PR #6's Core at `dfa562a5`;
  its Core suite passed after inserting the same new test cases (the test-file
  hunk needs integration because that branch added tests at the same location).
  No gate advances: Meson, Ninja, Wayland/wlroots development dependencies,
  and a graphics session are unavailable here; APT dependency setup failed on
  setgroups/setuid permissions. E16 subsequently supplies full Meson/headless validation in CI. Application
  and hardware acceptance still require the deployment environment.

  Reproduce the renderer-independent checks from the repository root:

  ```sh
  mkdir -p build/core-check
  cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Isrc \
    src/hikaru_core.c tests/test_core_state.c -o build/core-check/test_core
  build/core-check/test_core
  cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Isrc \
    src/hikaru_core.c tests/test_core_state.c -o build/core-check/test_core_release
  build/core-check/test_core_release
  cc -std=c11 -g -O1 -Wall -Wextra -Wpedantic -Werror \
    -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
    -Isrc src/hikaru_core.c tests/test_core_state.c -o build/core-check/test_core_sanitize
  ASAN_OPTIONS=detect_leaks=0 build/core-check/test_core_sanitize
  cc -std=c11 -Wall -Wextra -Wpedantic -Werror -fanalyzer -Isrc \
    -c src/hikaru_core.c -o build/core-check/core_analysis.o
  ```

- **E15 - Configuration reload result and search-path honesty (2026-09-14):** `hikaructl reload` applies configuration before the socket reply and reports `OK reload-applied` or `ERR reload-rejected`. hikaructl exits 1 when a reply begins with `ERR`. A present but invalid file in the search path is no longer skipped in favor of `/etc` or compiled defaults. The session client wrote `$XDG_CONFIG_HOME/hikaru/hikaru.conf`, reloaded to `workspace coding` / `layout stack`, then proved `layout spiral` was rejected without losing that session. Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran 16/16 tests. GCC `-fanalyzer -Dwerror=true` compiled. This machine still has no Ghostty package, no GPU, and no `Xwayland` binary in PATH.
- **E14 - Allowlisted hikaructl Core actions and group restore (2026-09-14):** `hikaructl action` applies the same Core actions as keyboard binds over the existing uid/0600/`SO_PEERCRED` socket. Typed tokens only; no shell. Mutations are refused while the session is locked. Bind names (`sheet-2`) and explicit forms (`sheet 2`, `mark-set a`, `focus-view ID`) are accepted. `lock`/`reload` remain dedicated commands; `action terminal`/`action stop` request the configured terminal or session stop. Shell reconciliation follows each successful mutation. `GROUP_TOGGLE` restores a hidden group when focus is not in that group, and `action group-toggle g` can name a group. `hikaructl clients`/`surfaces` dump Core lifecycle phases. [IPC unit tests](../../tests/test_ipc.c) cover apply, rejection, and lock refusal. The [session client](../../tests/test_session.c) mapped two SHM toplevels and drove focus, sheets, marks, layout, fullscreen, groups, and optional workspace switch through hikaructl. Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran 16/16 tests. GCC `-fanalyzer -Dwerror=true` compiled after a NULL guard on numeric IPC action arguments. This machine still has no Ghostty package, no GPU, and no `Xwayland` binary in PATH.
- **E12 - IME relay, FULL layout, application protocols (2026-09-14):** Core `HIKARU_LAYOUT_FULL` is exclusive (including floating views). Group hide repairs focus so a hidden view cannot remain focused. Move/resize grabs keep layout-absolute origins and store output-relative floating geometry, including workspace reassignment when the pointer crosses outputs. The shell relays `text-input-v3` to `input-method-v2` (activate/surrounding/content-type, commit/preedit/delete, keyboard grab, IM popups). Tablet-v2 is advertised; tablet tools attach to the cursor. Presentation-time is required at startup. Idle inhibitors listen to map/unmap. XWayland dissociate releases managed trees; maximize/fullscreen/move/resize are refused while locked. Headless [protocol client](../../tests/test_protocols.c) asserts advertised globals (including input-method and tablet), CSD, fractional-scale ≥120, presentation feedback, text-input enter, idle notify, and viewporter. Optional weston-terminal mapped and tore down under the existing application harness. Clang debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran 15/15 tests. GCC `-fanalyzer -Dwerror=true` compiled after a NULL-check on wlr-output-management apply. This machine still has no Ghostty package, no GPU, and no `Xwayland` binary in PATH.
- **E11 - Arrangement, output layout, popup dismissal, optional XWayland (2026-09-14):** Core honors protocol maximize/fullscreen requested state (keyboard actions still toggle), restores floating geometry after leaving fullscreen/maximize, and supports explicit output layout coordinates alongside packed placement. `zwlr_output_manager_v1` is advertised; apply/test feed Core transactions. Headless input protocol test clicks outside a grabbed xdg popup after relative motion and expects `popup_done`. Touch devices attach to the seat; confined pointer constraints clip motion. IPC `accept` checks `SO_PEERCRED` uid. Optional XWayland adapter compiles when wlroots reports `have_xwayland`; `wlr_xwayland_create` is lazy and fail-soft if the `Xwayland` binary is absent. Clang debug and GCC 13.3 ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran 13/13 tests, including foot application tests. This machine still has no Ghostty package, no GPU, and no `Xwayland` binary in PATH, so Ghostty/hardware/X11-app evidence is not recorded.
- **E10 - Session lock protocol and sanitizer matrix (2026-09-13):** Headless `ext-session-lock-v1` client locked, unlocked, died fail-closed while LOCKED, and a replacement lock client unlocked. `hikaructl security` observed `lock=locked` / `contents_exposed=0` and restoration to `lock=normal`. GCC 13.3 ASan/UBSan (`-Db_lundef=false -Dwerror=true`) and GCC release `-Dwerror=true` each ran 13/13 tests. GCC `-fanalyzer -Dwerror=true` compiled. Clang 18 debug also ran 13/13. This machine has no Ghostty package and no GPU; physical lockers, nested sessions, and Ghostty-under-lock are not recorded.
- **E9 - xdg-shell v5 and tiled pointer hit-testing (2026-09-13):** xdg-shell is advertised at v5. `wm_capabilities` is sent only when the toplevel resource version is at least 5, so v3 test clients no longer abort the compositor. Input protocol pointer motions target tiled column geometry for 64×64 buffers. Trailing newlines were restored for `-Wnewline-eof`.
- **E8 - Config/IPC/lock model (2026-09-13):** Typed configuration, `hikaructl` command encoding, Core lock/layout/group/mark actions, and session-lock adapter code exist in-tree. Unit tests cover the config parser and IPC command replies. Super+o requests an external locker process; Core LOCKING begins when an `ext-session-lock-v1` client connects. IPC `lock`/`reload` flag bits are stripped before sending the reply. No physical lock/unlock or Ghostty-under-lock run is recorded here.
- **E7 - Managed applications (2026-09-13):** The shared shell adapter tracks real Wayland clients/surfaces and Core views. Tests cover multiple toplevels, transient parents, nested popups, map/unmap/remap, configure acknowledgement, frame callbacks, and rapid destruction. Ghostty 1.3.1 and foot 1.16.2 mapped and completed controlled termination against Hikaru headless/Pixman in an earlier slice. That is startup/map/teardown evidence only.
- **E1 - Core:** [model regression](../../tests/test_core_state.c) covers identities, focus repair, output transactions, derived split/stack/full/fullscreen layout, sheets, groups, marks, output-relative move grabs, and lock phases.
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
- **Focus/input/clipboard: IN PROGRESS.** Keyboard/pointer devices, Core actions, clipboard transfer, a KEY_E enter/release regression, and a serial-checked xdg popup grab exist in the input protocol test. Shortcut inhibit, relative pointer, pointer gestures, constraints, text-input enter, and IME relay exist at adapter level without hardware certification.
- **User model/layout: IN PROGRESS.** Sheets, groups, marks, split/stack/full layout, float/maximize/fullscreen/minimize are Core-derived. Group hide repairs focus; group toggle from an ungrouped view restores a hidden group. Move/resize grabs are output-relative. Ghostty navigation on real outputs is not recorded.
- **IPC/config/lock: IN PROGRESS.** hikaructl inspects Core and applies allowlisted actions; reload reports apply/reject; data-only config and ext-session-lock exist. Headless protocol lock/unlock, fail-closed lock-client death, and replacement-locker unlock are tested. External locker spawn and hardware lock/unlock are not certified.
- **Next selected slice:** Integrate reviewed session/process and protocol fixes
  from PR #6, complete bounded/terminal-safe diagnostics, then run the resulting
  application/hardware matrix. E16–E19 supply CI adapter validation; local missing
  dependencies and AF_UNIX restrictions remain. No hardware gate advances.

## Status Summary

| Gate | Name | Status | Evidence / blocker |
| --- | --- | --- | --- |
| 0 | Repository baseline | TESTED | [Baseline](../ARC/BASELINE.md). |
| 1 | Hikaru identity | IN PROGRESS | hikaru, hikaructl, session file, config path, logs, and version strings use Hikaru. Packaging beyond Meson install remains thin. |
| 2 | Build and test foundation | TESTED | E19: 18/18 full Meson suites in debug and ASan/UBSan/werror CI. Local dependency/socket limitations remain; hardware is separate. |
| 3 | Runtime foundation | IN PROGRESS | Display, backend, seat, adapters, IPC socket, shutdown; physical/nested unvalidated. |
| 4 | Client / surface / view | IN PROGRESS | Shell tracks clients/surfaces/views/popups/subsurfaces; popup grab serial-checked; click-outside dismissal unvalidated. |
| 5 | Focus and input | IN PROGRESS | Action pipeline, XKB, repeat, cursor, modes, gestures, IME relay; real-device/Ghostty matrix outstanding. |
| 6 | Core user model | IN PROGRESS | Workspaces, sheets, groups, marks, and actions exist; group hide repairs focus and group toggle can restore a hidden group; daily navigation unvalidated. |
| 7 | Layout | IN PROGRESS | Deterministic Core presentation for split/stack/full, float, max, fullscreen. Renderer-independent tests cover FULL exclusivity and output-relative move grabs. |
| 8 | Outputs and multi-monitor | IN PROGRESS | E19: whole-request staging, backend tests and compensating rollback. Physical hotplug, shared GPU resources and recovery remain unvalidated. |
| 9 | Scaling | IN PROGRESS | Output scale/transform plus fractional-scale notify; headless client received preferred-scale ≥120. Mixed-scale hardware unvalidated. |
| 10 | Rendering | IN PROGRESS | Scene damage path plus required presentation-time; session test observed idle submitted frames unchanged; scanout/video unvalidated. |
| 11 | Application compatibility | NOT STARTED | No current Ghostty/Firefox interactive matrix. E12 adds headless protocol, foot, and weston-terminal map/teardown only. |
| 12 | Clipboard / popups / transients | IN PROGRESS | Clipboard transfer tested; primary selection and DnD serial-checked; popup grab serial-checked; click-outside dismissal asserted in the headless input protocol test; hardware menus unvalidated. |
| 13 | Fullscreen / video | IN PROGRESS | Core fullscreen/maximize plus protocol requested-state; content-type hint in Core; video/scanout unvalidated. |
| 14 | Session lock | IN PROGRESS | E18: scene isolation and protected presentation pass headless tests. Actual auxiliary clients, GPU/cursor planes and lock/suspend remain unvalidated. |
| 15 | Security hardening | IN PROGRESS | E16/E18 close reviewed IPC transport and premature lock acknowledgement defects. Diagnostic trust, privileged-client policy and hardware acceptance remain. |
| 16 | IPC and diagnostics | IN PROGRESS | hikaructl inspects Core and applies allowlisted actions; uid check; command unit tests plus live two-window session actions. |
| 17 | Configuration | IN PROGRESS | E17: staged Core publication, strict bounded files, reload scope and held-key repeat tests pass. XKB changes require restart; daily session unvalidated. |
| 18 | XWayland | IN PROGRESS | Optional isolated adapter compiles and fail-softs without the `Xwayland` binary. No X11 application evidence. |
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
- **Evidence:** E4/E5/E6/E10/E12/E13/E14/E15: the then-current 16-test suite passed in Clang debug, GCC release werror, and GCC ASan/UBSan; GCC `-fanalyzer` compiled after a NULL guard on numeric IPC action arguments.
- **Known limitations:** CI is Ubuntu 24.04 only; distribution libraries are not sanitizer-instrumented; Clang ASan runtime was incomplete on one development image (GCC used for sanitizers).
- **Blocking issues:** No observed critical build failure in the validated environment.
- **Date:** 2026-09-14

## Gate 3: Runtime Foundation

- **Status:** IN PROGRESS
- **Scope:** Process, Wayland display/event loop, backend, seat, renderer, allocator, and output adapter.
- **Required implementation:** Startup, owned resource cleanup, shutdown signals, and fatal diagnostics exist; real device operation remains unvalidated.
- **Required tests:** Independent clients, startup rejection, live-client cleanup, backend lifecycle, and installed runtime.
- **Required real-world validation:** Nested and physical session startup/shutdown.
- **Evidence:** E2/E3/E4/E6; [ownership decision](../ADR/0001-RUNTIME-FOUNDATION.md).
- **Known limitations:** Seat capabilities follow attached keyboard/pointer/touch devices. Nested and physical sessions remain unvalidated.
- **Blocking issues:** Physical/nested acceptance outstanding.
- **Date:** 2026-09-14

## Gate 4: Client / Surface / View

- **Status:** IN PROGRESS
- **Scope:** Core view records and separate wlroots protocol surfaces.
- **Required implementation:** Connect stable Client/SurfaceTree/View lifetimes; add managed mapping, unmapping, toplevels, popups, and transients.
- **Required tests:** Existing ID/mark/focus and raw surface tests must be extended to complete client ownership and destruction.
- **Required real-world validation:** Multiple real application windows, abrupt exit, popups, and rapid open/close.
- **Evidence:** E1/E2; stable IDs and raw SHM/subsurface lifecycles tested separately.
- **Known limitations:** Popup click-outside is covered in a headless protocol test; real application menus and rapid open/close on hardware are not.
- **Blocking issues:** Ghostty/Firefox lifecycle on a GPU session outstanding.
- **Date:** 2026-09-14

## Gate 5: Focus and Input

- **Status:** IN PROGRESS
- **Scope:** Hierarchical Core focus and runtime seat.
- **Required implementation:** XKB, layouts/modifiers/repeat/compose, keyboard and pointer devices, grabs, cursor, action pipeline, and modal states.
- **Required tests:** Core ownership and output-focus tests exist; device, action, mode, and protocol input tests remain required.
- **Required real-world validation:** Ghostty keyboard/pointer workflows, multiple keyboards, layout switching, and popup focus.
- **Evidence:** E1/E11/E12: Core focus repair including group-hidden views; input protocol plus IME relay and text-input enter in the headless protocol client. Seat keyboard group is attached even with zero physical keyboards; client KEYBOARD capability still follows attached devices.
- **Known limitations:** Touch, tablet, and confined-pointer paths exist without hardware certification. Per-view focus flags remain a checked cache of the focus record. No in-process IME; the compositor relays to an external input-method-v2 client.
- **Blocking issues:** Real-device/Ghostty input matrix outstanding.
- **Date:** 2026-09-14

## Gate 6: Core User Model

- **Status:** IN PROGRESS
- **Scope:** Workspace, sheet, group, and mark semantics.
- **Required implementation:** Complete switching/movement, authoritative active sheets and derivation, group membership/operations, mark jump, and focus restoration.
- **Required tests:** Primitives and destruction cleanup tested; action sequences, groups, visibility, and layout derivation required.
- **Required real-world validation:** Ghostty/Firefox navigation and movement across all contexts.
- **Evidence:** E1/E12/E13/E14; workspaces/views/marks survive output loss without identity renumbering. Group hide and minimize repair focus; GROUP_ASSIGN emits view/focus ChangeSets. Super+n and xdg `request_minimize` hide the view. GROUP_TOGGLE restores a hidden group when the focused view is not in that group. hikaructl can switch sheets/workspaces, set/jump marks, cycle layout, and toggle fullscreen/groups on mapped SHM toplevels.
- **Known limitations:** Groups, sheets, marks, and actions exist in Core; daily navigation unvalidated.
- **Blocking issues:** Ghostty/Firefox navigation outstanding.
- **Date:** 2026-09-14

## Gate 7: Layout

- **Status:** IN PROGRESS
- **Scope:** Window geometry, placement, stacking, and layout policy.
- **Required implementation:** Deterministic window arrangement, resize/move, floating, fullscreen interaction, and workspace/sheet changes.
- **Required tests:** Renderer-independent layout cases and constraints.
- **Required real-world validation:** Arrange and navigate real windows predictably.
- **Evidence:** E1/E12; split/stack/full, float, maximize, and fullscreen presentation are Core-derived. FULL hides non-focused on-sheet views including floating. Output-relative move grabs and cross-output workspace reassignment are unit-tested.
- **Known limitations:** Daily navigation and mixed floating/tiled ergonomics unvalidated on hardware.
- **Blocking issues:** Ghostty/Firefox layout acceptance missing.
- **Date:** 2026-09-14

## Gate 8: Outputs and Multi-Monitor

- **Status:** IN PROGRESS
- **Scope:** Core output lifecycle and shared wlroots adapter.
- **Required implementation:** Stable IDs, transactions, mode/refresh/scale/transform, disable/re-enable, removal, context repair, and derived layout implemented for the tested headless path.
- **Required tests:** E1/E2/E3 cover current paths; physical backend rejection/failure injection and connected-client hotplug sequences remain required.
- **Required real-world validation:** Laptop, external and multiple monitors, unplug/reconnect, modes, refresh, transforms, and application migration.
- **Evidence:** E1/E2/E3/E4; actual headless backend events, registry metadata, scene pixels, and twenty reconnect cycles.
- **Known limitations:** Eight-output bound; lifetime IDs are not persistent connector IDs; default/mirrored workspace assignments are not full presentation policy. Modesets may temporarily clear before the scene frame. Packed layout remains the default; explicit positions come from wlr-output-management or Core config.
- **Blocking issues:** Physical/nested validation, managed application migration, and GPU/backend failure recovery unimplemented or unvalidated.
- **Date:** 2026-09-14

## Gate 9: Scaling

- **Status:** IN PROGRESS
- **Scope:** Physical output modes versus logical geometry.
- **Required implementation:** Output scale and transforms exist; complete surface/buffer scale, viewports, fractional-scale protocol, and client movement.
- **Required tests:** Geometry agreement tested at fractional scales; mixed-scale real surfaces and output migration required.
- **Required real-world validation:** Ghostty/Firefox between differently scaled displays.
- **Evidence:** E1/E3/E12; 1.25/1.5 scales and rotated logical geometry. Headless protocol client received `wp_fractional_scale_v1.preferred_scale` ≥120 and set a viewporter destination.
- **Known limitations:** Scale bound 0.25-8; fractional-scale notify exists; mixed-scale hardware unvalidated.
- **Blocking issues:** Real application/hardware acceptance missing.
- **Date:** 2026-09-14

## Gate 10: Rendering

- **Status:** IN PROGRESS
- **Scope:** Scene, damage, output submission, and internal presentation events.
- **Required implementation:** Background rendering and demand-driven submission implemented; complete application scenes, frame callbacks, presentation protocol, buffer synchronization, and release behavior.
- **Required tests:** Pixel, no-op, and bounded idle tests exist; application damage, frame timing, synchronization, and release tests required.
- **Required real-world validation:** Normal desktop, video, fullscreen, and real GPU rendering.
- **Evidence:** E3/E4/E12/E13; nonblank scene pixels, separate submission/presentation observations, no idle/no-op submissions in the tested interval. Presentation-time is required at compositor startup; a client received presented or discarded feedback. The session client observed `hikaructl renderer submitted=` unchanged across 400ms with a mapped SHM toplevel.
- **Known limitations:** No complete application scene certification; modeset clear buffers are not scene frames; no latency or wakeup benchmark.
- **Blocking issues:** GPU rendering and remaining scanout/video work outstanding.
- **Date:** 2026-09-14

## Gate 11: Application Compatibility

- **Status:** NOT STARTED
- **Scope:** Ghostty, Firefox, GTK, Qt, Neovim/editor, popup, fullscreen, video, and clipboard workloads.
- **Required implementation:** Complete the protocols and policies needed by ordinary applications without app-specific behavior.
- **Required tests:** Focus, resize, menus/dialogs, clipboard, fullscreen, scaling, keyboard, pointer, rapid creation/destruction.
- **Required real-world validation:** Run the application matrix; Ghostty is the primary terminal target, never a dependency.
- **Evidence:** E7 records earlier Ghostty 1.3.1 and foot map/teardown against headless/Pixman only. E12 adds a headless protocol client plus foot and weston-terminal map/teardown on this machine. No interactive Ghostty/Firefox matrix.
- **Known limitations:** Interactive Ghostty/Firefox/GTK/Qt acceptance is not recorded on this machine. Ghostty is not installed here.
- **Blocking issues:** GPU session and application matrix outstanding.
- **Date:** 2026-09-14

## Gate 12: Clipboard / Popups / Transients

- **Status:** IN PROGRESS
- **Scope:** Data transfer and transient surface relationships.
- **Required implementation:** Clipboard ownership/offers, drag/drop, popups/dialogs/menus/tooltips, grabs, positioning, and dismissal.
- **Required tests:** Basic subsurface lifecycle exists; cross-client transfer and full transient/grab destruction tests required.
- **Required real-world validation:** Ordinary Ghostty, GTK, Qt, and Firefox interaction without workarounds.
- **Evidence:** E2/E11/E12: clipboard transfer, serial-checked popup grab, click-outside `popup_done`, and IME popup scene trees. Drag icons are attached to the scene when a drag starts.
- **Known limitations:** Hardware menus and application-specific transients unvalidated.
- **Blocking issues:** Daily-application popup/clipboard acceptance outstanding.
- **Date:** 2026-09-14

## Gate 13: Fullscreen / Video

- **Status:** IN PROGRESS
- **Scope:** Normal/maximized/fullscreen transitions and video workloads.
- **Required implementation:** Output selection, geometry/focus restoration, stacking, input, efficient damage, and a scanout-compatible design.
- **Required tests:** Entry/exit, output loss, focus/input, restoration, and playback scenarios.
- **Required real-world validation:** Fullscreen Ghostty/Firefox, video, and representative fullscreen applications.
- **Evidence:** E1/E11/E13: Core arrangement restore and protocol `requested.fullscreen` / `requested.maximized` plus `requested.fullscreen_output`. Committed content-type is stored on the view; `scanout_candidate` is reported for fullscreen video/game. Pixman headless `scanout=` remains 0. No video or GPU scanout run.
- **Known limitations:** Using the wlroots scene API does not prove direct scanout or video support.
- **Blocking issues:** Video/scanout and hardware fullscreen acceptance outstanding.
- **Date:** 2026-09-14

## Gate 14: Session Lock

- **Status:** IN PROGRESS
- **Scope:** Security boundary NORMAL -> LOCKING -> LOCKED -> UNLOCKING -> NORMAL.
- **Required implementation:** Deny normal input/focus/content while locked, explicit unlock, and secure failure behavior.
- **Required tests:** Lock/unlock, client activity/destruction, output changes, focus events, and lock-client failure.
- **Required real-world validation:** Locking and suspend/resume on a real session.
- **Evidence:** E1/E10/E13/E18: protected presentation and ordinary-scene isolation plus headless protocol lock/unlock, fail-closed death, replacement locker, and zero-output LOCKING until the lock client disconnects. Super+o/`hikaructl lock` spawn an external locker and do not Core-lock by themselves.
- **Known limitations:** No hardware locker, nested session, or suspend/resume evidence. Fail-closed death leaves a blank locked session until a new lock client appears.
- **Blocking issues:** E18 closes mapped-only acknowledgement and missing ordinary-scene ancestor isolation. Actual auxiliary clients, locker reconfiguration and physical lock/suspend acceptance remain; do not certify a protected login session from headless evidence.
- **Date:** 2026-09-13

## Gate 15: Security Hardening

- **Status:** IN PROGRESS
- **Scope:** Memory ownership, privileges, IPC/configuration, client isolation, capture, XWayland, lock, and recovery.
- **Required implementation:** Complete security controls and a documented threat-model review for all exposed paths.
- **Required tests:** ASan/UBSan/static analysis exist; fault injection, relevant fuzz/property tests, and security regressions remain required.
- **Required real-world validation:** Review deployment privileges, dependencies, isolation, and locking on supported systems.
- **Evidence:** E2/E4/E5/E12/E13/E14; [current controls](../SEC/CONTROLS.md) and [protocol exposure](../DES/PROTOCOLS.md). GCC ASan/UBSan 16/16 and `-fanalyzer` compile on this slice. IPC mutations are allowlisted Core actions, refused while locked, and never execute a command string.
- **Known limitations:** System libraries uninstrumented; no complete security review or real lock.
- **Blocking issues:** Diagnostic trust, privileged-client policy and complete security acceptance remain open. E16/E18 close the reviewed transport and lock presentation/ordinary-scene defects; see SEC.
- **Date:** 2026-09-14

## Gate 16: IPC and Diagnostics

- **Status:** IN PROGRESS
- **Scope:** Local inspection and control, not remote administration.
- **Required implementation:** hikaructl over an authorized Unix socket for state, outputs, views, focus, contexts, clients, surfaces, input, renderer, security, lock, reload, and allowlisted Core actions; reject arbitrary shell execution.
- **Required tests:** Framing, malformed input, authorization, lifetime, and command behavior.
- **Required real-world validation:** Diagnose common session failures without a debugger.
- **Evidence:** E16 adds bounded asynchronous framing/lifetime/backpressure and silent-peer window/frame regressions in CI. E8/E10/E13/E14/E15: command unit tests plus live `hikaructl` against a headless runtime during session-lock, session-diagnostics, two-window user-model actions, and configuration reload. Socket mode 0600. Mutations go through `hikaru_state_apply_action` and shell reconciliation. Reload applies before the reply (`reload-applied` / `reload-rejected`). hikaructl exits 1 when a reply begins with `ERR`.
- **Known limitations:** Authorization is Unix socket mode 0600 plus SO_PEERCRED uid match; not a remote admin API. Hardware daily-session diagnostic use unvalidated.
- **Blocking issues:** Complete bounded diagnostics, terminal-safe encoding, CLI frame validation/deadline and daily-session diagnostic acceptance remain open.
- **Date:** 2026-09-14

## Gate 17: Configuration

- **Status:** IN PROGRESS
- **Scope:** Parse -> validate -> typed configuration -> runtime.
- **Required implementation:** Startup and appropriately reloadable data-only configuration, atomic validation, and diagnostics.
- **Required tests:** Valid/invalid inputs, failure preservation, reload, and resource bounds.
- **Required real-world validation:** Install and reload configuration without losing a working session.
- **Evidence:** E8/E15/E17; staged Core publication, late-failure preservation, bounded files/numbers, live reload rejection/recovery and held-key repeat tests. Sample `/etc/hikaru/hikaru.conf`.
- **Known limitations:** XKB layout/variant/options require session restart. Filesystem reads remain synchronous. Live reload on a daily hardware session unvalidated; commands must be unqualified names.
- **Blocking issues:** Hardware/session reload acceptance outstanding. E17 closes the reviewed partial Core mutation and falsely successful XKB reload paths.
- **Date:** 2026-09-14

## Gate 18: XWayland

- **Status:** IN PROGRESS
- **Scope:** Optional isolated X11 compatibility.
- **Required implementation:** Adapter to common clients/views for lifecycle, focus, stacking, fullscreen, input, clipboard, and failure isolation.
- **Required tests:** Native-only operation plus adapter lifecycle and XWayland failure tests when enabled.
- **Required real-world validation:** Representative X11 applications with XWayland enabled.
- **Evidence:** E11/E12: optional adapter is compiled when wlroots `have_xwayland` is true. Creation is lazy and fail-soft if `Xwayland` is missing. Native Wayland does not depend on it. Dissociate releases managed trees; maximize/fullscreen/move/resize are refused while the session is not NORMAL. No X11 client was run (binary not in PATH).
- **Known limitations:** No X11 application compatibility evidence. Clipboard bridging through XWayland is wlroots' XWM, not separately tested.
- **Blocking issues:** Install `Xwayland` and run representative X11 applications before claiming compatibility.
- **Date:** 2026-09-14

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
- **Known limitations:** Normal application workflow cannot currently be certified as daily-driver ready.
- **Blocking issues:** Hardware, Ghostty interactive, and remaining acceptance gates remain incomplete.
- **Date:** 2026-09-14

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

Continue on the existing runtime. Preserve Core, the ChangeSet boundary, and
headless tests. When acceptance regresses, record `REGRESSED`, add a reproducer
and regression test, fix the cause, and rerun the affected gate before restoring
any earlier status. No future feature may bypass these requirements.
