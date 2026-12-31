# Operations

Date: 2026-09-21

## Build

See [README.md](../../README.md). `scripts/hikaru-install` is the checkout
installer for Arch, Debian, Void, and FreeBSD. It does not upgrade the
system and does not enable services. `--ly` copies the Wayland session entry
and leaves ly stopped. Development matrix:

```bash
meson setup build --buildtype=debug
meson compile -C build
meson test -C build --print-errorlogs
```

Release, sanitizer, and analyzer commands are in the README. Use `CC=gcc` for
ASan/UBSan when the Clang sanitizer runtime is incomplete. `b_lundef=false` is
required for sanitizer linking on some toolchains.

## Install

Meson installs `hikaru`, `hikaructl`, `hikaru-screenshot`, `hikaru-autostart`,
`hikaru-suspend`, `hikaru-lock`, `hikaru-lock-before-suspend`,
`hikaru-ly-session`, `hikaru.desktop` under `$datadir/wayland-sessions`,
`$sysconfdir/hikaru/hikaru.conf`, `hikaru.freebsd.conf`, `stasis.rune`,
`stasis.desktop.rune`, `stasis.freebsd.rune`, and `mako/config` (`$sysconfdir`
is `/usr/local/etc` for the default prefix and `/etc` for prefix `/usr`;
`hikaru` and `hikaru-autostart` look there first, then in `/etc/hikaru`), and example session
files under `$datadir/hikaru/session`. Those examples are not enabled and do
not modify logind, TLP, greetd, or ly. `scripts/hikaru-install --ly` and
`hikaru-ly-session` copy the desktop entry into the first directory named by
Ly's `waylandsessions` key. The Ly configuration file stays unchanged, and the
ly service stays as the administrator set it. Distribution packaging beyond
Meson is not provided.

Arch build packages are in the README. They include `libinput` because the input
adapter calls libinput directly, and `wlroots0.20` (pkg-config `wlroots-0.20`,
`>=0.20.2,<0.21`). Ubuntu 24.04 `libwlroots-dev` is 0.17 and does not satisfy
this tree. An unversioned `wlroots.pc` is not consulted.

Build dependencies are the development files for Wayland 1.24 or newer, wlroots
0.20.2 or newer before 0.21, pixman 0.43 or newer, libxkbcommon 1.8 or newer,
and libinput, plus Meson and Ninja. Arch's package name follows that
distribution's soname split.

FreeBSD uses the same pkg-config names and seatd instead of logind. The
runbook is [docs/RUN/FREEBSD.md](../RUN/FREEBSD.md);
`scripts/hikaru-freebsd-check` compares a machine with it and changes nothing.

Session programs, installed by the user and not by `meson install`:

Ubuntu 24.04 packages that exist in noble:

```bash
sudo apt-get install wlopm tlp powertop brightnessctl
```

`waylock`, `wbg`, `stasis`, `uwsm`, and `tuigreet` are not in Ubuntu 24.04.
Build them from upstream (waylock from ifreund, wbg from dnkl, Stasis 1.6.x
from saltnpepper97, uwsm from Vladimir-csp, tuigreet from tuigreet) or install
distribution packages on a release that ships them. Do not substitute
swaylock, swaybg, swayidle, hypridle, or hyprlock. Do not enable
power-profiles-daemon, TuneD, auto-cpufreq, or system76-power alongside TLP.
This tree did not install those packages on the development host.

Arch Linux session packages, documented here and not installed by the build:

```text
foot tmux firefox wmenu grim wbg waylock stasis mako wlopm tlp powertop brightnessctl
```

Hikaru asks clients for server-side decoration (xdg-decoration and the KDE
protocol) and draws only a border, so foot, Qt, and GTK3 windows have no
title bar. The compositor does not write any client's configuration; the
separate `hikaru-theme` helper copies a foot, tmux, and GTK theme into
`~/.config` where the user has no file (ADR 0019; noir palette, ADR 0026).

`fuzzel` can replace `wmenu` (`exec launcher fuzzel`). The `Adwaita` cursor
theme and JetBrainsMono Nerd Font are optional: the cursor theme is
`cursor-theme`; `hikaru-theme` and `hikaru-menu` pick the first installed of
JetBrainsMono Nerd Font, JetBrains Mono, and DejaVu Sans Mono.

## Session

A display manager or `exec hikaru` from a tty can start the compositor. The
process prints `WAYLAND_DISPLAY=...` when ready. Default terminal launch
(`Super+Return`) runs the `terminal` command, by default `foot`; the samples
run `foot -e tmux new-session -A -s main`.

Headless check:

```bash
runtime_dir=$(mktemp -d)
chmod 700 "$runtime_dir"
XDG_RUNTIME_DIR="$runtime_dir" WLR_BACKENDS=headless WLR_HEADLESS_OUTPUTS=2 \
  WLR_RENDERER=pixman hikaru
```

## Control

```text
hikaructl state|outputs|views|focus|workspaces|sheets|groups|marks
         clients|surfaces|jails|input|renderer|damage|security|lock|reload
         output-disable ID|output-enable ID
         output-power off|on
         action ACTION [ARG]
```

`lock` locks the session, starts the configured locker, and replies
`OK locker-requested`. When that program is not installed nothing is locked and
the reply is `ERR no-locker NAME`. On a session that is locked and has no
locker it starts one at once instead of after the next pause.
`reload` reapplies a valid configuration file before the reply
(`OK reload-applied`). A present invalid file is rejected
(`ERR reload-rejected`) and keeps the running session, and a locked session
takes none (`ERR reload-locked`). `action` mutates Core
through the same action types as key bindings (sheets, workspaces, marks,
groups, layout, spatial focus and movement, fullscreen, minimize, and so on).
It does not run a shell and it cannot select `exec`. `action terminal` launches
the configured terminal name; `action stop` terminates the session.
`output-disable ID` and `output-enable ID` toggle a Core output through the
same transaction path as wlr-output-management apply and are refused while
locked. `output-power off|on` sets Core `powered` on every output without
logical disable and is allowed while locked. `input` includes `shortcut_inhibit=`
when the focused surface has an active keyboard-shortcuts inhibitor, `ime=`
when an input-method-v2 client is bound, and `ime_grab=` when that IM holds a
keyboard grab. `security` reports `lock=`, `locker=` (1 while a lock client is
attached; `lock=locked locker=0` is a locked session whose locker starts or
died), `contents_exposed=`,
`capture_advertised=`, `screencopy=controlled`, `xwayland=` (`disabled`,
`unavailable`, `starting`, or `ready`), `idle_lock=` and `idle_lock_limit=` in
seconds (0 is off), `idle_inhibited=` (1 while a window in sight keeps the
screen awake), and `capture=` (`any`, `commands`, or `off`: who may copy the
screen). hikaructl exits 1 when the compositor replies `ERR`.

## Failure

- SIGINT/SIGTERM stop the session after client teardown.
- Loss of the backend terminates the process. A lost renderer does not: see
  below.
- Lock-client death while LOCKED keeps the session locked with contents hidden,
  and Hikaru starts the locker again.
- Missing `Xwayland` is non-fatal for native Wayland clients. Inherited
  `DISPLAY` is cleared; XWayland publishes its reserved display when created.
- Missing waylock, Stasis, wbg, wlopm, brightnessctl, or TLP is non-fatal for
  the compositor. Autostart logs the gap. Without waylock nothing locks; a
  session left alone also needs Stasis or `idle-lock`.

### The screen flickers, and open menus are gone

`Hikaru: the GPU was reset; drawing everything again` in the log: the GPU hung,
and the driver reset it. `hikaructl renderer` counts them (`gpu_resets=`), and
`dmesg` says more (Intel: `GPU HANG`). The session goes on. A program that draws
with the GPU itself may have to be started again.

With `drawing=software` the GPU did not come back. Save your work and log out;
if it is still gone after that, restart the machine. When it happens often, try
another version of the graphics driver.

## Session and power monitoring

| What | How it is detected | Consequence | Action |
| --- | --- | --- | --- |
| Session not locked | `hikaructl security` without `lock=locked` | Desktop remains visible; suspend helpers refuse | Start waylock / `hikaructl lock`; do not kill the compositor to "fix" lock |
| waylock missing | `Hikaru: this session cannot lock` at the start; `ERR no-locker waylock` | The session stays open: idle, by key, and before suspend, which is refused | Install waylock; the running session finds it |
| Stasis missing | Autostart stderr | No screen-off or suspend timers; no idle lock either unless `idle-lock` is set | Set `idle-lock`, or install Stasis 1.6.x and the Hikaru `stasis.rune` path |
| Idle session does not lock | `hikaructl security`: `idle_lock=0`, or `idle_inhibited=1` | An unattended screen is open | Set `idle-lock`; a window in sight keeps the screen awake, at most `idle-lock-limit` seconds after the last input |
| Duplicate Stasis | Two idle timers | Races, extra suspends | Disable the user unit or the autostart line, not both active |
| libsystemd / logind missing | Compositor stderr | No delay inhibit / LockedHint | Rebuild with libsystemd; lock still works, managed suspend may race |
| Locker death while locked | `Hikaru: lock client disappeared; session remains locked` | Blank for a moment, then the next locker | None |
| Locker dies at every start | `Hikaru: starting hikaru-lock again`, then `still does not take the lock` | Blank locked session | Ctrl+Alt+Fn to another console and repair it ([SESSION.md](../RUN/SESSION.md), Recovery through a TTY); terminate from there if that fails |
| A program wants the lock of a locked session | `Hikaru: refused the lock to a program that is not the locker it started` | None; it is refused | A second locker started by hand is harmless. Anything else: find out what it is |
| A program copies the screen, or tries to | `Hikaru: client N (process PID) copied the screen`, or `may not copy the screen` | With `capture` naming commands, only what its key started gets a copy | `ps -p PID` while it runs. A tool of yours: bind it to a key and name it in `capture` |
| Output power request rejected | `output power request ... was rejected` | Panel may stay on | Check Core output id and lock vs disable |
| Frame refused by the driver | `Hikaru: output DP-1 refused a frame; trying again`, then `shows frames again after N refused` | That monitor keeps its last picture for a moment; the session goes on | Nothing if it recovers. If the second line never comes, switch to another console and back, or unplug and replug the monitor; report the kernel's DRM messages |
| logind delay timeout | Host sleeps while still unlocked | Desktop may suspend visible | Treat as a security incident; confirm `session locked` in the log before sleep; review `InhibitDelayMaxSec` |

Idle diagnostics are on demand. `stasis info` shows current state and pending
actions. `stasis blame` lists manual, D-Bus, application, media, and
suspend-only inhibitors. `hikaructl security` shows Core lock. Do not run
`stasis watch` unless a consumer is reading the stream.

PowerTOP is diagnostic only. Do not apply its tunables as Hikaru policy.

## Logs

Diagnostics go to stderr. They include lifecycle, seat device counts, output
add/remove, and lock phase changes. They must not include clipboard or buffer
contents.
