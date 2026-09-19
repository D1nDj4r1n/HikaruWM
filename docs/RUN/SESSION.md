# Running a Hikaru Session

Date: 2026-09-15

## What this session is

Hikaru is a compositor: seats, outputs, views, workspaces, sheets, groups,
marks, lock, and a local control socket. Launchers, bars, notification
daemons, and terminals are external programs.

Ghostty is the intended daily terminal and the primary compatibility target.
It is not a Hikaru dependency. If `ghostty` is absent, change the `terminal`
key to another unqualified command name.

## Configuration

Search order: `HIKARU_CONFIG`, `$XDG_CONFIG_HOME/hikaru/hikaru.conf`,
`~/.config/hikaru/hikaru.conf`, `/etc/hikaru/hikaru.conf`, compiled defaults.

Useful keys: `terminal`, `locker`, `xkb-layout`, `xkb-variant`, `xkb-options`,
`repeat-rate`, `repeat-delay`, `sheets`, `layout`, `workspace`, `bind`.

Default bindings include sheet switch (`Super+1..9`), move to sheet
(`Super+Shift+1..9`), workspace switch (`Super+Alt+1..8`), move to workspace
(`Super+Ctrl+1..8`), minimize (`Super+n`), lock (`Super+o`), and reload
(`Super+r`). Modal mark/group/sheet/workspace entry is documented in the
sample file. The same user-model actions are available from `hikaructl action`
for scripts and Neovim without a plugin framework. `hikaructl output-disable ID`
and `output-enable ID` toggle outputs without a layout GUI.

## Locking

`Super+o` or `hikaructl lock` spawn the configured locker (default `swaylock`).
The compositor does not lock until an `ext-session-lock-v1` client connects.
Core requests normal clients hidden and input withheld while locking/locked.
The current acknowledgement does not wait for protected frames on every output;
see [the release blocker](../SEC/CONTROLS.md#lock-acknowledgement-release-blocker).
Do not use this tree's lock-before-sleep as protection for the primary session.

## Known session limits

This tree has headless protocol and Core tests. It does not record Ghostty or
Firefox interactive use, physical hotplug, suspend/resume, GPU scanout, or
battery measurements. Do not treat it as a certified daily driver.

## Isolated evaluation inside Sway

Purpose: exercise Hikaru application behavior while a known-good parent
compositor remains available. This validates a nested backend, not DRM,
hardware power, secure locking of the laptop, or battery use. Keep work saved
and keep the parent terminal accessible.

From the checkout root, inspect prerequisites and use the pinned adapter:

```sh
python3 scripts/hikaru-preflight.py --profile build
meson setup build --buildtype=debug -Dxwayland=disabled
meson compile -C build
meson test -C build --print-errorlogs
python3 scripts/hikaru-preflight.py --profile nested --build-dir build
```

If the build directory already exists, inspect its options before reconfiguring.
Stop on incompatible wlroots, failed tests, missing GPU/session capabilities,
or invalid configuration. The preflight checks prerequisite presence only.
Use the README's supported dependency version; it is not guaranteed to match
the currently installed Arch or Void package.

In an outer terminal, use the sample configuration without replacing the user's
existing config. Preserve WAYLAND_DISPLAY so the nested backend can reach Sway;
clear the parent X11 DISPLAY explicitly until the environment fix is integrated:

```sh
env -u DISPLAY WLR_BACKENDS=wayland HIKARU_CONFIG="$PWD/data/hikaru.conf" \
  ./build/src/hikaru
```

Expected: a nested output appears and Hikaru prints its own
`WAYLAND_DISPLAY=wayland-N`. Copy that value; do not guess that it is always
wayland-1. The outer terminal's environment does not change. From a second
outer terminal, point only the test command at the printed display:

```sh
HIKARU_TEST_DISPLAY=wayland-N
WAYLAND_DISPLAY="$HIKARU_TEST_DISPLAY" ./build/src/hikaructl state
env -u DISPLAY WAYLAND_DISPLAY="$HIKARU_TEST_DISPLAY" ghostty
```

Replace `wayland-N` with the observed value. `state` should report valid Core;
Ghostty must appear in Hikaru. Launch Neovim there, open a second terminal, and
use a dedicated disposable Firefox profile so an existing parent Firefox process
does not absorb the launch. Do not use a private working browser profile for
crash tests. Never copy an untrusted title/content dump into a shell.

Sway may consume Super shortcuts first. Set up deliberate forwarding or a
temporary parent mode with a known escape before evaluating Hikaru bindings;
do not remove the parent's recovery bindings blindly. IPC can check context
actions separately, but it does not substitute for keyboard validation.

Stop/rollback: close test clients and press Ctrl+C in the terminal running
Hikaru, or use `action stop` on the explicitly selected test display. If IPC is
stalled, use Ctrl+C or SIGTERM to the recorded Hikaru PID, never a broad process
name kill. If the parent also becomes inaccessible, switch to the previously
verified recovery TTY. Verify the parent still accepts input and the nested
socket/process is gone. No system install or default-session replacement is
needed for this procedure.

## Hardware acceptance and evidence

Proceed to a TTY/greeter test only after the IPC, protected-lock presentation and
reconfiguration blockers are fixed and the integrated tree passes its tests.
Retain a selectable known-good Sway session and a tested TTY recovery path.
Do not change the default session or remove the old compositor during evaluation.

Follow the workload table in [DES/DAILY-DRIVER.md](../DES/DAILY-DRIVER.md).
Record commit, build options, dependency versions, GPU/driver/kernel, connected
outputs/scales/refresh rates, input devices, client versions, workload and
observed pass/failure in the existing gate ledger. Logs can contain application
titles; retain only needed data and redact before sharing.

For each defect preserve the shortest reproducer, associated logs and affected
gate. Stop promotion on crashes, input delivered to an unintended/locked client,
unprotected lock presentation, corrupted reload state or inaccessible views.
Revert to the known-good session and fix the failed slice. A successful startup
or a quiet ten-minute idle test is not the daily-use acceptance gate.
