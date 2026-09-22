# Physical laptop validation

Date: 2026-09-22

This checklist is not passed. Record commit, kernel, GPU, outputs, and package
versions in [GATES.md](../STATUS/GATES.md) when a run happens. Nested Sway is
not lid, DRM, or battery evidence. Headless wlroots 0.20.2 tests are not a
DRM, GPU, or battery result.

## wlroots 0.20 on the Arch laptop

HARDWARE VALIDATION REQUIRED. Do not change greetd, TLP, or logind to perform
this check. Start from a TTY with the existing seat.

```bash
pacman -Q wlroots0.20
pkg-config --modversion wlroots-0.20
python3 scripts/hikaru-preflight.py --profile hardware
```

Then, from a TTY, with `XDG_RUNTIME_DIR` private and DRM access through the
current logind seat:

- [ ] `hikaru` starts and prints `WAYLAND_DISPLAY`
- [ ] Seat and DRM open the internal panel without a second login manager
- [ ] Ghostty, Neovim, and Firefox map, take keyboard focus, and survive workspace and sheet changes
- [ ] Touchpad motion, click, and scroll reach the focused client
- [ ] The internal panel mode, scale, and an external monitor hotplug/unplug keep workspaces
- [ ] `wlopm` powers a panel off and on without disabling it logically
- [ ] waylock locks and unlocks; killing waylock does not reveal the desktop
- [ ] Stasis locks before suspend; resume stays locked
- [ ] Idle and video battery behavior are measured, not assumed

Keep a known-good session and a tested TTY recovery path before using Hikaru as
the greeter default.

## Session lock

- [ ] Super+Shift+m shows waylock (black, then dark gray on input, dark red on failure)
- [ ] Wrong password stays locked
- [ ] Correct password restores the previous workspace, sheets, and focus
- [ ] Second lock request does not start a second waylock
- [ ] Killing waylock while locked does not show the desktop
- [ ] A replacement waylock can unlock
- [ ] Lock with two monitors; neither shows desktop content
- [ ] Hotplug a monitor while locked; the new output does not show the desktop
- [ ] Unplug a monitor while locked; the session stays locked

## Idle

Use production `data/stasis.rune` on the laptop. Use `data/stasis.test.rune`
only in a nested session that must not suspend the host.

- [ ] Five minutes idle: session locks
- [ ] Ten minutes idle: panels power off
- [ ] Thirty minutes idle: machine suspends while locked
- [ ] Input one second before a timeout resets that timeout
- [ ] Input after display-off restores panels and keeps the lock
- [ ] Firefox fullscreen video with a valid idle inhibitor delays lock/display-off
- [ ] Missing waylock or Stasis is visible in compositor/autostart logs
- [ ] `stasis info --json` and `stasis blame --json` report after idle
- [ ] login1 idle inhibitor (for example a long build) blocks only suspend

## Power

- [ ] `systemctl suspend` while unlocked: lock presents before sleep
- [ ] Lid close while unlocked: lock presents before sleep
- [ ] Resume with the lock still showing; typing does not reach clients
- [ ] Suspend while already locked, then resume still locked
- [ ] Resume with an external monitor attached
- [ ] AC and battery transitions under TLP (`tlp-stat -s`)
- [ ] Display restore after resume does not unlock
- [ ] Docked lid does not suspend if the example logind docked=ignore policy is applied

## Compositor

- [ ] Keyboard and pointer go only to waylock while locked
- [ ] Workspace and sheet state match the pre-lock session after unlock
- [ ] Output power off does not destroy workspaces
- [ ] Hotplug after resume keeps Core output identities coherent
- [ ] Brightness keys change the panel via brightnessctl
- [ ] `hikaructl renderer` does not show a continuous submit stream with idle, locked, powered-off panels

## Session startup

- [ ] TTY `dbus-run-session hikaru` still starts
- [ ] Optional: greetd + tuigreet starts `uwsm start -- hikaru.desktop` after review
- [ ] wbg shows the local wallpaper or the compositor background if missing
- [ ] Clean logout tears down Stasis and wbg
- [ ] Failed compositor startup returns to TTY; greetd is not the only path

## PowerTOP

Record idle, terminal, Neovim, Firefox, video, and locked+panels-off once.
Do not apply PowerTOP "tunables" as policy. Do not claim lower power than
another compositor without those numbers.

## Recovery if the locker fails

From a previously verified TTY: `loginctl terminate-session` or `pkill -x hikaru`.
Start the known-good session. Do not kill waylock to unlock. Do not patch the
compositor to treat locker death as unlock.
