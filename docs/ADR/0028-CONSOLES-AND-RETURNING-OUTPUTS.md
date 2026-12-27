# Outputs that return with the seat, and refused frames

Date: 2026-12-27
Status: Accepted for the current implementation, not a hardware certification.
Amends: "Frame commit failure ... terminates the runtime" in
[ADR 0001](0001-RUNTIME-FOUNDATION.md); "Zero-output sessions still wait" in
[ADR 0007](0007-OUTPUT-POWER-VS-ENABLE.md).

## Context

A workstation session is meant to last for days: across suspend, monitors
that are switched off, and a look at another console. These ended it, or
left it in pieces:

- **A console switch looked like unplugging every monitor.** wlroots 0.20
  destroys every connected DRM output when the seat goes and announces new
  ones when it is back (`backend/drm/backend.c`, `handle_session_active`).
  Core piled the workspaces up on the outputs still left, put shown
  scratchpad windows away, forgot modes and places set while running, and
  gave the focus to another window. FreeBSD does this on every suspend: vt(4)
  switches to `ttyv0` first (`kern.vt.suspendswitch`, 1 by default in 14.3,
  15.0, and main).
- **One refused frame ended the session.** A DRM commit can fail for reasons
  that pass: the kernel still has a frame in flight, a GPU wakes up, a link
  is retrained. Hikaru stopped then, and every program with it.
- **A lock without an output never completed.** Many DisplayPort monitors
  disconnect when they are switched off. Locking then waited in LOCKING for a
  frame on an output that did not exist: the locker got no `locked`,
  `hikaru-suspend` refused, and the locker's death unlocked.

## Decision

### The seat goes and comes back

- Core gets `seat_pause`. Before the backend takes the first output away
  because the seat is gone, `hikaru_state_pause_outputs` remembers every
  output: name, serial, configuration, workspace, and its place among the
  others. Until the seat is back Core moves no workspace, puts no scratchpad
  window away, and has no focused output or window.
- An output that is announced again takes its place and workspace back. When
  its serial is the one it had, it also gets its configuration
  (`hikaru_state_claim_paused_output`), which wins over an `output` line of
  the configuration: it is newer. Another monitor on the same connector is
  set up like any new one.
- `hikaru_state_resume_outputs` then returns the focus to the output that
  shows the focused workspace, and there to the window that had it.
- A monitor that is still missing when others are back counts as unplugged:
  a scratchpad window on its workspace is put away, and the workspace may be
  taken. Should it come later, it gets its configuration, and its workspace
  if that is free. When no monitor is back yet (DisplayPort links that train
  slowly after resume), all of them stay expected.
- Hikaru knows the difference from `wlr_session.active`. Unplugging a
  monitor while Hikaru has the seat works as before.
- Whether a monitor's power was off (`wlopm`) is not remembered: it is on
  when the seat returns, which is when somebody is at the machine.

### A refused frame

- The output keeps what it could not show, logs once, and tries again after
  50 ms, then 100, 200, up to 1.6 s apart. When a frame gets through it logs
  how many were refused.
- A lost renderer still ends the session, as do layout and modeset failures
  that cannot be rolled back.
- A lock is not acknowledged by a refused frame: `locked` still waits for a
  presented protected one.

### Locking with nothing shown

- With no output that shows anything (none, all off, or the seat gone),
  `locked` is sent at once. Nothing of the session is visible, and an output
  that appears later starts protected. Only LOCKED survives the locker's
  death, so waiting in LOCKING was the weaker choice.

## Alternatives

- **Remember workspaces by connector name for every hotplug.** A cable pulled
  on purpose would then keep its workspace out of sight, against the rule
  that the focused workspace stays visible ([RUNTIME](../TDR/RUNTIME.md),
  Layout and outputs). The seat is the one case where the loss is known to
  be temporary.
- **Keep one invisible output while the seat is away** (what sway does with
  its fallback output). It hides the change from the layout, but focus,
  modes, and scratchpad would still have to be remembered.
- **Retry at once, or without a limit on the rate.** A driver that refuses
  every frame would then keep a core busy.

## Consequences

- Output ids change with every console switch, as with any replug. Scripts
  should name connectors, not ids.
- Clients see their `wl_output` go and come back. Bars, wallpaper, and lock
  screens already handle that for hotplug.
- An output whose driver refuses every frame stays dark while the session
  goes on; the log names it. `hikaructl` and the other outputs still work.
- Tested headless with a stand-in for the seat that takes and returns
  outputs the way the DRM backend does, and with injected refusals. No GPU
  has run this yet: HARDWARE.md has the steps.
