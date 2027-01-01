# Consoles, outputs that return, and refused frames

Date: 2026-12-27
Status: Accepted for the current implementation, not a hardware certification.
Amends: "Frame commit failure ... terminates the runtime" in
[ADR 0001](0001-RUNTIME-FOUNDATION.md); "Zero-output sessions still wait" in
[ADR 0007](0007-OUTPUT-POWER-VS-ENABLE.md).

## Context

A workstation session is meant to last for days: across suspend, monitors
that are switched off, and a look at another console. These ended it, or
left it in pieces:

- **No way to another console.** While Hikaru has the seat, the seat manager
  keeps the console's keyboard raw (seatd: `terminal_set_keyboard`), so the
  kernel does not act on Ctrl+Alt+F1..F12. The compositor has to ask the seat
  manager, and Hikaru did not (E67 named this as missing). With a dead locker
  or a stuck screen, ssh and the power button were all that was left.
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
  is retrained. Hikaru stopped then, and every program with it. A console
  switch is such a reason: the right to the screen is gone a moment before
  Hikaru hears of it. In the first run on a DRM device (vkms, wlroots
  0.20.2) the kernel refused a frame, `Permission denied`, in 8 of 12
  switches.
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

### Consoles

- Ctrl+Alt+F1..F12, which every XKB layout maps to `XF86Switch_VT_1..12`,
  asks the seat manager for that console (`wlr_session_change_vt`). It comes
  before everything else that may take a key: the lock, bindings, an
  application that inhibits shortcuts, and an input method.
- It works while the session is locked. The other console has its own login,
  and the session stays locked and hidden; its outputs are not even driven.
  A person at the keyboard could reach another console by rebooting anyway,
  and without it a session whose locker died can only be killed.
- Without a seat of its own (nested, headless) Hikaru leaves the keys alone.
- They are not configurable. A binding that shadows them would take away the
  way out that is needed when the configuration is the problem.

- Clients keep their keyboard and pointer through the switch
  (`offer_capabilities`). wlroots 0.20 resumes libinput without reading its
  queue, so the devices that went, those that came, and the first key arrive
  together, when that key wakes it. Taking the keyboard off the seat for that
  instant lost the key: on the lock screen the first letter of the password,
  at every return. What is gone stays on offer for 250 ms, and until the
  devices are back when the seat went or came meanwhile.
- What the keyboards held when they went is up when they return
  (`settle_modifiers`). wlroots leaves it in the xkb state of its keyboard
  group: Ctrl and Alt, held to leave, would stay down until the next modifier
  key. Caps Lock stays.

### A refused frame

- The output keeps what it could not show, logs once, and tries again after
  50 ms, then 100, 200, up to 1.6 s apart. When a frame gets through it logs
  how many were refused.
- Layout and modeset failures that cannot be rolled back still end the session.
  A lost renderer did, too, until [ADR 0033](0033-A-GPU-THAT-IS-RESET.md).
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
- **Leave Ctrl+Alt+Fn to a binding.** See above.
- **Retry at once, or without a limit on the rate.** A driver that refuses
  every frame would then keep a core busy.

## Consequences

- Output ids change with every console switch, as with any replug. Scripts
  should name connectors, not ids.
- Clients see their `wl_output` go and come back. Bars, wallpaper, and lock
  screens already handle that for hotplug.
- An output whose driver refuses every frame stays dark while the session
  goes on; the log names it. `hikaructl` and the other outputs still work.
- Tested in the suite with a stand-in for the seat that takes and returns
  outputs the way the DRM backend does, and with injected refusals; in CI on
  a DRM device without a monitor (vkms, `.github/ci/linux-drm.sh`, with ASan
  and UBSan); and through seatd and vt(4) on FreeBSD, with a headless output
  (`.github/ci/freebsd-seat.sh`). No GPU with a monitor has run this yet:
  HARDWARE.md has the steps.
