# Daily-driver scope and acceptance

Assessment: 2026-09-21. Status: NOT READY FOR PRIMARY SESSION USE.
Update 2026-09-27: connector `output` lines, a desktop idle file without
suspend, and `wpctl` volume keys are implemented (ADR 0009). Map focus,
EDID serial match, `app_id` window rules, pointer acceleration, and
`shortcuts-inhibit` are implemented (ADR 0010). They do not change this
status. No primary-session certification is claimed.

Update 2026-10-03: the checkout installer covers Arch, Debian, Void, and
FreeBSD. `--ly` copies `hikaru.desktop` into Ly's `waylandsessions` directory
and leaves the ly service stopped. Autostart still starts `wbg`, `stasis`, and
external `mako`. Lock and the existing suspend plans are unchanged. Ly was not
started. No GPU, hotplug, lid, Firefox, or FreeBSD boot is recorded. Status
stays NOT READY.

Update 2026-10-03, later: CI builds and tests the tree on Arch and on FreeBSD
14.3 and 15.0 and starts the installed compositor on each (E59, E60, E62,
E63). Manual
pages are installed. `scripts/hikaru-soak` records numbers for the two-workday
and idle/power rows below once someone runs it on the laptop (E61). Launches
from bindings carry activation tokens (E58). All of it is headless; the
acceptance table below is still the gate. Status stays NOT READY.

Update 2026-10-04: the daily terminal is foot running tmux, and windows are
shown as in Hikari: no client title bar where the toolkit allows it, square
corners, one border width whose color alone shows focus
([ADR 0018](../ADR/0018-HIKARI-WINDOW-PRESENTATION.md)). xterm was not made
the default because it would make the session depend on XWayland. Status
stays NOT READY.

This is the maintained product acceptance plan for the existing HikaruWM,
not a new compositor specification. The review covers the current source
modules, build/configuration, tests and seven documentation layers at main
`b6acb590` plus this branch. PR #6 at `dfa562a5` was inspected separately for
overlap; its fixes and claimed test runs are not merged-main evidence.
This is an engineering review with local Core/CLI checks and subsequent full
headless CI at `0095a48d`, not an exhaustive security audit or hardware certification.

## The owner's working session

The target is a laptop running foot with tmux, Neovim, Firefox, SSH and local Unix
tools, often with an external monitor and frequently on battery. The owner
maintains the project alone. Local state, predictable keyboard actions, and
recoverability take priority over desktop feature count.

| Need | Hikaru behavior to preserve or deliver |
| --- | --- |
| Long editing/SSH sessions | Stable focus, complete key press/release pairs, no unexpected activation, compose/Polish text, uninterrupted clipboard |
| Switching project context | Named persistent workspaces; sheets within them; marks for exact views; groups for related views |
| Laptop away from desk | Correct touchpad, scale, panel power, lock-before-sleep, lid/monitor transitions, recoverable session startup |
| Terminal-first operation | `hikaructl` diagnostics and actions; optional Neovim integration via the same local protocol |
| Minimal maintenance | One authoritative implementation per subsystem, bounded dependencies, a small supported hardware/application matrix |
| Security-conscious work | Honest lock status, controlled privileged protocols, no implicit capture, bounded IPC, no arbitrary shell evaluation inside Core |

Keep the existing contexts initially: development for editor/build sessions,
research for browser/docs, communication for calls/messages, and default for
general/operations work. This is a workflow convention, not automatic placement.
A session holds at most six workspaces, and each workspace holds at most six
sheets. Two further workspace names can be added in configuration. Sheets distinguish
active tasks. Shortcuts must leave normal Neovim/terminal Ctrl/Alt bindings
available. Directional focus/resize may use Super+h/j/k/l after conflict checks.

The normal desktop remains keyboard-first. Touch/tablet compatibility belongs
at the protocol boundary; Field-specific pen workflows, radial controls and
large touch UI belong to the separate Hikaru Field scope.

## Readiness decision and blockers

The Core separation, stable identities, explicit actions, derived layout,
bounded state and existing headless suite are useful foundations. They do not
establish daily reliability. The following source findings block promotion:

| Priority | Finding and consequence | Canonical implementation/security record |
| --- | --- | --- |
| P1 | IPC replies are a 512 KiB buffer. Titles and app_ids are percent-encoded, and `hikaructl --redact` replaces them with `[redacted]`. A complete dump is not silently truncated. Daily diagnostic use is still unvalidated | [SEC: diagnostics](../SEC/CONTROLS.md#diagnostic-output-and-client-trust) |
| P1 | No validated foot/Firefox GPU session, real hotplug, suspend/resume, or laptop power baseline | [Gate ledger](../STATUS/GATES.md) |

The 2026-09-15 finding that main inherited `DISPLAY` and reaped with
`waitpid(-1)` is closed (E26): `src/hikaru_runtime.c` unsets `DISPLAY` at
startup and the SIGCHLD handler in `src/hikaru_process.c` waits only for the
PIDs Hikaru spawned.

Packed output overlap, CLI stream handling and the server IPC transport defect
are fixed on this branch. IPC has bounded nonblocking connections, complete
request framing, partial replies, timeouts and cleanup. Blank/NUL/oversized
frames cannot reach mutation. Debug and ASan/UBSan CI at `0095a48d` each passed
16/16 suites, including real Unix streams, stalled readers and continued Wayland
windows/frames with a silent IPC peer. This is a concrete transport improvement,
not closure of the security or daily-driver gate. See [SEC](../SEC/CONTROLS.md#ipc-transport-release-blocker)
and [the wire contract](../TDR/RUNTIME.md#ipc-transport).

Configuration reload now stages Core before publication (E17). A keymap is
built before that mutation (E53). A name that does not build is rejected and
the session stays unchanged. A keymap that builds is installed without a
session restart. Repeat remains live. Protected locking now has an ordinary-content scene guard
and per-output presentation proof (E18, 17/17 debug/sanitizer CI). Actual auxiliary
clients and physical lock/suspend remain acceptance work; this does not establish
a daily-driver session. Whole-output requests now stage Core, test each backend
state and roll back earlier commits if a later head fails (E19, 18/18 CI suites).
This is compensating recovery, not a physically simultaneous modeset. Canonical
contracts and limits are in TDR and SEC.

## Useful ideas from other WM and DE projects

Behavior is the reference. The 2026-09-27 policies in [ADR 0010](../ADR/0010-SESSION-POLICIES.md) cover part of the rows below. The rest stays open.

| Reference | Useful behavior | Hikaru scope and priority |
| --- | --- | --- |
| [Sway output management](https://github.com/swaywm/sway/blob/master/sway/sway-output.5.scd) | Power off a display while retaining its windows/workspaces; identify monitors beyond a changing connector name | Power is separate from logical disable. EDID serial match is in ADR 0010. Dock/undock policy and physical hotplug remain unvalidated. Do not simulate blanking by disabling the output. |
| [Sway input configuration](https://github.com/swaywm/sway/blob/master/sway/sway-input.5.scd) | Device-specific keyboard/touchpad settings | Layout/options reload when the keymap builds. `input NAME` field-merges tap, scroll, dwt, middle emulation, left-handed, accel, click method, drag lock, scroll factor, calibration, send-events, and map-to-output over `*` and the global keys (ADR 0011, ADR 0015). Device tests on hardware are still required. |
| [Sway commands](https://github.com/swaywm/sway/blob/master/sway/sway.5.scd) | Scratchpad and configurable focus behavior | Super+minus toggles a scratchpad: hide, show as floating, previous focus, and stash when the showing output is destroyed. It is not a workspace. IPC still cannot run a shell. |
| [niri window rules](https://niri-wm.github.io/niri/Configuration:-Window-Rules.html) | App-based placement, floating exceptions, opening focus policy, visible focus and capture exclusions | Rules match `app_id`, a title substring, and `type dialog` or `normal` (ADR 0010, ADR 0015). A weaker match is not applied again. The daily sample sets `border 2`. Compiled defaults stay at 0, and a non-normal mode draws one urgent pixel when the border would otherwise be zero. Capture exclusions and Firefox screen sharing remain out. |
| [labwc integration](https://labwc.github.io/integration.html) | External tools for monitor profiles, locking, idle and input methods | Document one minimal session composition. Adopt only needed companions and the protocols they require; a panel/menu is not required. |
| [KWin window behavior](https://docs.kde.org/trunk_kf6/en/kwin/kcontrol/windowbehaviour/index.html) | Explicit activation/raising policy and focus-stealing prevention | `focus-follows-mouse` defaults to on and focuses the view under the cursor when no button is held (ADR 0014). The daily sample sets it `off`, which keeps click-to-focus. Background maps and NULL-seat activation set urgent (ADR 0010). A dialog of the focused view takes focus. Real-seat restoration is unvalidated. |
| [GNOME keyboard operation](https://help.gnome.org/gnome-help/keyboard-shortcuts-set.html) | Keyboard move, resize, maximize and restore | Super+Shift+r enters move mode; `h`/`j`/`k`/`l` slide that view as floating. Super+left drag moves the view under the pointer. Super+r resizes. Super+Shift+h/j/k/l still nudges a floating window or swaps tiles. Escape leaves the mode. |

The niri documentation includes versioned and unreleased options. Treat this
comparison as design input, not a promise that every option exists in a packaged
version. In particular, title-based capture suppression has race limitations
documented upstream. Future capture needs an explicit policy boundary regardless
of the chosen backend.

Still open after ADR 0011. Headless Core and config tests do not certify a seat:

- foot and Firefox on a real seat, hotplug, lid close, suspend/resume,
  GPU presentation, and battery measurements. Lid close is already
  `HandleLidSwitch=suspend` in the example logind drop-in, and
  `PrepareForSleep` requests the lock. That path was not newly invented here
  and has not been run on hardware. Status stays NOT READY.
- Firefox screen sharing. The SHM screencopy global is not a portal. Hikaru
  does not implement xdg-desktop-portal and does not add another capture path.

ADR 0011 covers the other gaps with these limits:

- IPC replies are 512 KiB. Titles and app_ids are percent-encoded.
  `hikaructl --redact` replaces them with `[redacted]`. That encoding was
  already in the tree; the older 8192-byte note was stale.
- Scratchpad, scroll layout, and overview are Core policies. Super+minus and
  Super+o are in the compiled defaults and the sample file. Super+Alt+s/t/f/g/c
  select split, stack, full, grid, and scroll. New sheets still start on grid.
- Super+u focuses the next urgent view and follows its workspace. Super+grave
  returns to the previous view. Super+Shift+grave returns to the previous
  workspace. Super+Ctrl+] and Super+Ctrl+[ focus another output without
  moving a view. See ADR 0012. Physical use is unvalidated.
- Night light is `zwlr_gamma_control_manager_v1` for wlsunset or gammastep,
  plus an optional static `gamma-temperature`. The sample also schedules a
  local window, 20:00–06:00 at 4000 K. A client gamma control on that output
  still wins. See ADR 0014.
- `blur dim` is flat buffer opacity. It is not a Gaussian blur.
- Color management v1 is advertised from renderer capabilities. That is not
  a claim that the panel is HDR.
- `allow-tearing` defaults to off and applies only to fullscreen video or game.
- Per-device `input` lines field-merge over `*` and the global keys.
- Allowlisted names (`scratchpad`, `overview`, `layout-scroll`, and the other
  layout names) are actions. IPC still cannot execute a shell.
- Notifications are external mako, started by autostart when the binary is
  present. Super+Shift+n dismisses one. The shipped config does not run a
  shell. Swaync is a center and is not used. See ADR 0016.
- ADR 0015 adds per-output adaptive sync, a 4 px resize edge, title and
  dialog window rules, the remaining libinput keys, live XKB reload when the
  keymap builds, next sheet, next group, group-only, group-consume, a
  one-pixel mode hint, and three-finger workspace and sheet swipes. Pinch and
  hold stay with the client. There is still no mode bar.

Do not add a plugin framework, a notification daemon, integrated clipboard
history, or a portal to close the remaining blockers.

## Minimal surrounding session

Required: Hikaru, the user's terminal/editor/browser, and a real external locker.
Hikaru locks by itself, also without input when `idle-lock` is set; the locker
asks for the password (ADR 0029). Stasis is the idle manager for the rest. It
waits on compositor idle-notify, a foreground
locker, and login1 `LockedHint`. Hikaru publishes `LockedHint` only after Core
LOCKED. Do not equate `hikaructl lock` returning `locker-requested` with a
protected session: `lock=locked` in `hikaructl security` is that.

Output profile tooling may use wlr-output-management once transaction semantics
are repaired and tested. Output power requires its own support. Audio, brightness,
networking and secret agents remain external OS/session responsibilities.
Use the distro's existing session facilities; do not invent a parallel supervisor.
If using systemd, verify user-service environment and teardown. Other session
managers need equivalent lifecycle behavior, not a hard-coded systemd dependency.

Screen sharing is part of the primary Firefox compatibility target. Hikaru now
owns an SHM screencopy global for grim: copies fail while lock is not NORMAL,
`capture_advertised` stays false, and security-context clients cannot bind it.
That global is not a portal. An external portal does not appear by itself.
Firefox screen sharing remains unimplemented. Design authorized sources,
consent/revocation, lock-time denial, trusted backend identity, and PipeWire/portal
integration before exposing capture. Do not implement a portal inside Hikaru.
Optional XWayland must be validated independently and remain removable.

## Sway workflow slice

Implemented in this tree, and covered by the Clang debug suite recorded as E34:

- Named `exec` commands and bindings for `wmenu-run`, Firefox,
  `hikaru-screenshot`, and brightnessctl, using `posix_spawnp` with no shell.
  IPC cannot run them. Further commands are ordinary configuration. Hikaru has
  no file-manager binding.
- Spatial focus and movement, sheet keys, floating toggle, and resize mode.
  Split resize changes column spans only. Adaptive grid keyboard resize
  changes both axes, exchanging space with the neighbor or detaching a lone
  window to floating. Floating resize still changes both axes.
- Layer shell v4, lock-gated SHM screencopy, and output power as Core `powered`.
- Sample Catppuccin colors, `border 2`, `layout grid`, 8/4 gaps,
  `focus-follows-mouse off`, touchpad-only libinput defaults, and
  `autostart hikaru-autostart`. One border width covers tiled and floating
  windows. Compiled defaults use grid, keep gaps and borders at 0, keep
  `focus-follows-mouse on`, and use keyboard layout `us`. A positive
  `border` is still accepted.
- External `hikaru-lock`, `hikaru-autostart`, and `hikaru-suspend`. Suspend is
  refused unless `hikaructl security` reports `lock=locked`. Stasis uses
  sequential idle steps and compositor `LockedHint` for lock-before-sleep.

Still blocking primary use: foot and Firefox on a real seat, nested use
inside the owner's Sway session, monitor hotplug, lid close, suspend/resume,
GPU presentation, and battery measurements. Those items are not marked passed.
Spawning waylock is still not a completed lock. Do not claim lower power
than Sway.

## Ordered completion slices

1. **Event-loop transport safety — implemented and tested:** bounded asynchronous
   IPC, complete request framing, safe parsing, partial writes, deadline and
   teardown. The silent-peer Wayland regression, split/blank/NUL/oversized frames,
   disconnect, capacity and backpressure tests pass in CI. Synchronous command
   work and complete diagnostic response validation remain separate follow-ups.
2. **Protected locking — adapter guard implemented and tested:** lock generations,
   per-output presentation, opaque fallback and common ordinary-scene isolation.
   E18 proves the headless acknowledgement boundary. Actual auxiliary clients,
   locker reconfiguration, physical cursor planes and lock/suspend remain.
3. **Atomic reconfiguration:** staged Core/config publication and honest reload
   scope are implemented and tested (E17); XKB changes require restart. Whole-output
   requests use backend tests and compensating rollback (E19); do not claim
   simultaneous physical modesetting. Hardware recovery remains unvalidated.
4. **Integrate existing work:** review PR #6 by coherent subsystem, resolve shared
   test insertion conflicts, and run the resulting tree. Do not merge it only
   because its description reports many passing tests.
5. **Real workstation compatibility:** current deployment OS/dependencies,
   foot/tmux/Neovim/Firefox, GTK/Qt dialogs, external screen, mixed scale, keyboard
   layouts, touchpad and X11 only if enabled. See the RUN procedure.
6. **Laptop/session behavior:** output power, idle/lock-before-sleep, lid/docking,
   authenticated capture for screen sharing, volume/brightness via external tools,
   and a measured power baseline. Keep manual output state and display power apart.
7. **Promote by evidence:** only after the blockers and acceptance below pass;
   optional convenience features follow actual friction observed during use.

Remaining lock acceptance includes actual auxiliary clients and physical
protection during output changes and suspend. CI runs headless regressions;
it cannot supply physical display planes, DRM hotplug, suspend/resume, the
owner's application session or battery measurements. Those require the actual
deployment machine. Do not promote the candidate or mark those gates passed
from successful headless tests. PR #6 integration and diagnostic bounds/trust
still require source work, not merely hardware evidence.

## Acceptance on the owner's laptop

Use [RUN/SESSION.md](../RUN/SESSION.md) for commands, isolation and recovery.
The following is a proposed modest release gate for a solo maintainer, not a
claim that this test has happened or a universal reliability guarantee.

| Workload | Observable pass condition |
| --- | --- |
| Startup/logout, 10 repetitions | Correct session/socket and children; no parent DISPLAY contamination or leftover processes |
| foot + tmux + Neovim + Firefox, two complete workdays | No compositor crash, stuck modifier, missing popup, unexpected focus theft, lost clipboard or required compositor restart |
| Toplevel/popup lifecycle, 100 automated cycles | No stale focus/mark/surface IDs, invalid Core state or sanitizer report |
| External monitor, 20 disconnect/reconnect cycles | Every view reachable; deterministic reassignment; no overlapping packed outputs; scaling/input coordinates remain correct |
| Lock and suspend/resume, 20 cycles | Protected-frame evidence before acknowledgement; no normal input/capture while locked; no unprotected content on resume |
| Keyboard/touchpad | US/PL or configured layout, AltGr/compose, repeat, multiple keyboards, hot removal, scroll/tap, no reserved-shortcut dead end |
| Firefox video/fullscreen | Popups, controls and fullscreen restoration work. Screen sharing stays an external portal and is not a Hikaru pass condition |
| Idle/power | Compare repeated 10-minute steady intervals against Sway on the same hardware/settings; record CPU, RSS, wakeups and energy. No unexplained continual composition when static. |
| Failure/recovery | Bad config/reload leaves the session intact; malformed/silent IPC cannot stall it; known-good fallback session remains usable |

Compare the exact same apps, brightness, refresh rates, displays, power profile
and thermal conditions. Record raw observations and differences, not a marketing
claim that Hikaru must be faster. Protocol frame callbacks and presentation events
still need service when required: demand-driven rendering does not mean suppressing
all frame-related work whenever a scene looks unchanged.

Update the existing gate ledger with commit, environment, actual checks, results
and defects. Daily review looks for real failures; weekly review checks dependency
changes, recurring faults and recovery readiness. No new documentation bureaucracy
or recurring automation is created by this plan.
