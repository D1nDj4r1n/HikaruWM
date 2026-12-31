# Hikaru

Hikaru 0.1.0 is a small, keyboard-first Wayland compositor for daily work
with a terminal, Neovim, and Firefox. It is written in C11, built with Meson,
and uses wlroots 0.20 as infrastructure. Core owns compositor policy. The
backend, scene, and renderer realize that state. A FreeBSD build uses seatd
instead of logind. That path is [docs/RUN/FREEBSD.md](docs/RUN/FREEBSD.md).
CI builds and tests it on the newest FreeBSD 14 and 15 releases, and runs a
console session there with seatd, real key events, and waylock. No session on
a GPU under FreeBSD is recorded.

The terminal is foot running tmux (`terminal foot -e tmux new-session -A -s
main` in the samples). Windows are shown the way Hikari shows them: square,
without a title bar where the application allows it, with one plain border
([ADR 0018](docs/ADR/0018-HIKARI-WINDOW-PRESENTATION.md)). Hikaru does not
ship a terminal, a launcher, or a desktop environment. Those programs stay
outside the compositor.

First time here? [docs/RUN/GUIDE.md](docs/RUN/GUIDE.md) explains Hikaru from
zero, and [docs/RUN/CONFIGURATION.md](docs/RUN/CONFIGURATION.md) walks through
the configuration file.

## Origin

Hikaru is based on [Hikari](https://hikari.acmelabs.space/), a stacking Wayland
compositor written by [raichoo](https://hub.darcs.net/raichoo/hikari). Views,
groups, sheets, and the workspace come from that work. The code in this
repository is Hikaru's own implementation.

Completion status lives in [docs/STATUS/GATES.md](docs/STATUS/GATES.md). No
gate is `GATE PASSED`. Physical application and hardware acceptance is still
required. Headless tests do not certify foot, Firefox, a GPU, lock on a
real locker, suspend/resume, or battery behavior.

## What a session includes

- Views, focus, workspaces, sheets, groups, and marks
- Adaptive grid by default, plus split, stack, full, and scroll
- Keyboard and pointer input, including resize mode
- Output layout, hotplug policy, and display power separate from logical disable
- Session lock that holds without its locker, also after a time without input
  (`idle-lock`); the locker speaks `ext-session-lock-v1`
- A colored frame and a restricted Wayland socket for each jail, guest, or
  container that opens windows ([ADR 0031](docs/ADR/0031-WINDOWS-FROM-JAILS.md)),
  with a clipboard of its own and two keys that carry text across
  ([ADR 0032](docs/ADR/0032-A-CLIPBOARD-FOR-EACH-JAIL.md))
- A session that goes on when the driver resets the GPU
  ([ADR 0033](docs/ADR/0033-A-GPU-THAT-IS-RESET.md))
- A local Unix socket and the `hikaructl` client
- Optional XWayland, compiled only when wlroots provides it

Hikaru locks by itself and starts an external program for the password
([ADR 0029](docs/ADR/0029-LOCK-WITHOUT-ITS-LOCKER.md)). Switching screens off
and sleeping when idle is left to
[Stasis](docs/ADR/0006-STASIS-AND-LOGIND.md). Hikaru
publishes logind `LockedHint` only after Core reaches LOCKED. Copies of the
screen go through one SHM screencopy global, never while locked, and with the
samples only to the command of the Print key
([ADR 0030](docs/ADR/0030-WHO-MAY-COPY-THE-SCREEN.md)). There is no panel, notification daemon,
or portal inside Hikaru.

## Requirements

The runtime needs wlroots `>=0.20.2,<0.21` through the `wlroots-0.20`
pkg-config file, and Wayland `>=1.24`. Do not link Ubuntu `libwlroots-dev`
(0.17) or an unversioned `wlroots.pc`. Arch is the host this tree was
developed on. Debian, Void, and FreeBSD use the same `.pc` names.

XWayland is a Meson feature (`-Dxwayland=auto|enabled|disabled`, default
`auto`). A native Wayland build uses `-Dxwayland=disabled`. logind support
(sleep delay inhibit and `LockedHint`) is `-Dlogind=auto|enabled|disabled`
and needs libsystemd; FreeBSD and systems without libsystemd build without it. Optional X11 tests
also need `xorg-xwayland`, `xorg-xeyes`, `xterm`, `xclip`, `libxcb`, and
`xcb-util-wm` (the Debian and Void names differ; the installer lists them).

## Installation

The full checklist, with the package name of every session program on each
system, is [docs/RUN/INSTALL.md](docs/RUN/INSTALL.md). From a checkout of this
repository:

```bash
sh scripts/hikaru-install --dry-run --session --user-config
sh scripts/hikaru-install --session --user-config
```

`--session` also installs the session programs (foot, tmux, wmenu, mako,
waylock, grim, fonts, ...) your repositories have. `--user-config` copies the
sample configuration and the session theme where you have no files.

Update later with `sh scripts/hikaru-install --update`: it pulls the
checkout (`--ff-only`), rebuilds, tests, installs, and runs `hikaru --check`
on your file. A rerun reuses and reconfigures the build directory.

`--dry-run` prints the package command and the Meson commands. It does not
install anything. The real run:

1. Detects Arch, Debian (including Ubuntu via `ID_LIKE`), Void, or FreeBSD.
2. Installs the build packages. This is not a full system upgrade.
3. Stops if `pkg-config` cannot see `wlroots-0.20` at `>=0.20.2` and `<0.21`.
4. Runs `meson setup`, `meson compile`, `meson test`, and `meson install`.
5. Leaves display managers, seatd, and sleep hooks as the administrator set them.
6. With `--ly`, copies `hikaru.desktop` into the first Ly `waylandsessions`
   directory. Without `--ly`, that copy is skipped.

| System | wlroots package the script requests |
| --- | --- |
| Arch | `wlroots0.20` |
| Debian | `libwlroots-0.20-dev` |
| Void | `wlroots0.20-devel` |
| FreeBSD | `wlroots020`, plus `evdev-proto` and `seatd` |

Debian is not given the unversioned `libwlroots-dev`. On Ubuntu 24.04 that
package is 0.17, and the installer stops before Meson if 0.20 is absent.
FreeBSD installs `seatd` and does not enable it. Start seatd yourself before
a DRM session. See [docs/RUN/FREEBSD.md](docs/RUN/FREEBSD.md).

Useful options:

```bash
sh scripts/hikaru-install --prefix /usr/local
sh scripts/hikaru-install --xwayland disabled
sh scripts/hikaru-install --skip-packages
sh scripts/hikaru-install --skip-tests
sh scripts/hikaru-install --skip-install
sh scripts/hikaru-install --ly
sh scripts/hikaru-install --help
```

`--user-config` copies a sample only when `~/.config/hikaru/hikaru.conf` does
not exist yet. Linux receives `data/hikaru.conf` and `data/stasis.rune`.
FreeBSD receives `data/hikaru.freebsd.conf` and `data/stasis.freebsd.rune`.
It then runs `hikaru-theme` for foot, tmux, and GTK. An existing file is left
in place. Under sudo or doas, these files are written as the invoking user.

The same build by hand, after the packages are installed:

```bash
pkg-config --modversion wlroots-0.20
python3 scripts/hikaru-preflight.py --profile build
meson setup build/wlroots020 --buildtype=debug \
    -Dxwayland=disabled -Dwarning_level=3 -Dwerror=true
meson compile -C build/wlroots020
meson test -C build/wlroots020 --print-errorlogs
meson install -C build/wlroots020
```

Under the install prefix (`/usr/local` unless `--prefix` is set):

| Path | Contents |
| --- | --- |
| `bin/hikaru`, `bin/hikaructl` | compositor and control client |
| `bin/hikaru-autostart`, `hikaru-lock`, `hikaru-menu`, `hikaru-theme`, `hikaru-wallpaper`, `hikaru-outputs`, `hikaru-screenshot`, `hikaru-suspend`, `hikaru-lock-before-suspend`, `hikaru-ly-session` | session helpers |
| `bin/hikaru-bar` | the bar on DP-1 or the 2560x1080 monitor in black and white with its own icons (built when fcft is installed; ADR 0024, ADR 0025) |
| `etc/hikaru/hikaru.conf` | sample configuration for the target system (`data/hikaru.conf` on Linux, `data/hikaru.freebsd.conf` on FreeBSD) |
| `etc/hikaru/stasis.rune`, `stasis.desktop.rune` | idle plans (`stasis.rune` is the FreeBSD plan on FreeBSD) |
| `etc/hikaru/mako/config` | mako appearance |
| `share/wayland-sessions/hikaru.desktop` | session entry |
| `share/hikaru/wallpapers/hikaru-main.png` | official wallpaper |
| `share/hikaru/themes/` | foot, tmux, GTK, and mako theme read by `hikaru-theme` |
| `etc/rc.d/hikaru_lock` | FreeBSD only: locks before suspend once `sysrc hikaru_lock_enable=YES` is set |
| `share/hikaru/session/` | example greetd, logind, TLP, and uwsm files |
| `share/man/man1/hikaru.1`, `hikaructl.1`, `share/man/man5/hikaru.conf.5` | manual pages |

`meson install --destdir` stages the same tree without writing the real prefix.
The example units and the FreeBSD service are not enabled.

## Ly

`hikaru.desktop` is the Wayland session entry (`Name=Hikaru`, `Exec=hikaru`,
`DesktopNames=Hikaru`). Meson installs it under
`$prefix/share/wayland-sessions`. The default prefix is `/usr/local`.

Ly lists Wayland sessions from the `waylandsessions` key in
`/etc/ly/config.lua`. Older Ly builds use `/etc/ly/config.ini` with the same
key. A packaged Ly points that key at `/usr/share/wayland-sessions`, so the
file under `/usr/local` stays off the list. Current Ly sets
`XDG_SESSION_TYPE=wayland` for an entry found in a `waylandsessions`
directory. An entry in `/etc/ly/custom-sessions` is a custom session, and
current Ly sets `XDG_SESSION_TYPE` to `unspecified` for it.

`--ly` is off unless you pass it. It runs `data/scripts/hikaru-ly-session`,
which copies `hikaru.desktop` into the first directory named by
`waylandsessions`. The Ly configuration file stays as it is. Ly reads the
session list when it starts. Restart ly from another TTY, or reboot, before
the name appears. Ly's default `path` includes `/usr/local/bin`, so
`Exec=hikaru` resolves there. The entry has no `TryExec` key, because a scan
`PATH` that omits `/usr/local/bin` would hide the session.

After `meson install`, the same copy is:

```bash
hikaru-ly-session
hikaru-ly-session --dry-run
```

`hikaru-ly-session --dry-run` prints the destination. `--config` and `--dest`
select a config file or a directory. When no Ly config is on the machine, the
destination is `/usr/share/wayland-sessions`. Ly was not started in this tree.

## Daily session

Status stays NOT READY. The commands below install Hikaru and, when asked,
list it in Ly. They do not boot a seat, start Ly, drive a GPU, or certify
Firefox, hotplug, lid close, or suspend/resume. The procedure for a real seat
is [docs/RUN/SESSION.md](docs/RUN/SESSION.md). FreeBSD seat setup is
[docs/RUN/FREEBSD.md](docs/RUN/FREEBSD.md).

On every system the compositor sample starts `hikaru-autostart` once
`WAYLAND_DISPLAY` exists. That helper starts one `wbg`, one `stasis`, and one
external `mako` when those programs are on `PATH`. The password on the lock
screen is asked by `hikaru-lock` (waylock); without it the session does not
lock. The Linux laptop idle file `data/stasis.rune` still suspends after
lock. `data/stasis.desktop.rune` locks and blanks and does not suspend; copy
it yourself on a desktop. Hikaru does not switch idle files from chassis
detection.

Session programs are not part of `hikaru-install`. Install `wbg`, `waylock`,
`stasis`, `mako`, `foot`, and `tmux` yourself. Both samples run tmux in
foot. On Linux brightness is `brightnessctl` and volume is `wpctl`; on
FreeBSD they are `backlight` and `mixer`. The FreeBSD `foot` package does not
pull in a font and foot exits without one; `pkg install foot tmux dejavu` is
enough. xterm is X11 only: it is a commented alternative in the samples and
needs a Hikaru built with XWayland.

### Arch

```bash
sh scripts/hikaru-install --dry-run --ly
sh scripts/hikaru-install --user-config --ly
```

The package line requests `wlroots0.20`. It is `pacman -S --needed`, not a
full upgrade. `--user-config` copies `data/hikaru.conf` and `data/stasis.rune`
when those files are absent. `--ly` adds the desktop-file copy after install.
Restart ly yourself. First runs from a spare TTY:

```bash
dbus-run-session hikaru
```

### Debian

```bash
sh scripts/hikaru-install --dry-run --ly
sh scripts/hikaru-install --user-config --ly
```

The package line requests `libwlroots-0.20-dev`. Leave the unversioned
`libwlroots-dev` uninstalled. The config copy is the Linux sample. On Ubuntu
24.04, `waylock`, `wbg`, and `stasis` are not in noble; build them from
upstream. `brightnessctl` and `wlopm` are in noble. Restart ly yourself after
`--ly`. First runs:

```bash
dbus-run-session hikaru
```

### Void

```bash
sh scripts/hikaru-install --dry-run --ly
sh scripts/hikaru-install --user-config --ly
```

The package line requests `wlroots0.20-devel` through `xbps-install -S`. The
config copy is the Linux sample. Install `wbg`, `waylock`, `stasis`, `mako`,
and the sample terminal with the Void packages that provide those program
names. Restart ly yourself after `--ly`. First runs:

```bash
dbus-run-session hikaru
```

### FreeBSD

```bash
sh scripts/hikaru-install --dry-run --ly
sh scripts/hikaru-install --user-config --ly
```

The package line requests `wlroots020`, `evdev-proto`, and `seatd`. seatd is
installed and left disabled. Start seatd yourself before a DRM session.
`--user-config` copies `data/hikaru.freebsd.conf`, which locks after five
minutes without input, and
`data/stasis.freebsd.rune`. The install includes the service `hikaru_lock`,
which locks before suspend; enable it with `sysrc hikaru_lock_enable=YES`.
`--ly` adds the desktop-file copy after install. Restart ly yourself. A headless check
and the seat notes are in [docs/RUN/FREEBSD.md](docs/RUN/FREEBSD.md). CI
runs this installer on the newest FreeBSD 14 and 15 and starts the installed compositor
headless; a seatd session on hardware is not recorded.

## Run without a display

```bash
runtime_dir=$(mktemp -d)
chmod 700 "$runtime_dir"
XDG_RUNTIME_DIR="$runtime_dir" \
    WLR_BACKENDS=headless WLR_HEADLESS_OUTPUTS=2 WLR_RENDERER=pixman \
    build/wlroots020/src/hikaru
rmdir "$runtime_dir"
```

The process prints `WAYLAND_DISPLAY=...` when ready. Stop it with Ctrl+C.
`WLR_HEADLESS_OUTPUTS=0` checks a session with no outputs.

`hikaructl` uses `$XDG_RUNTIME_DIR/hikaru-$WAYLAND_DISPLAY.sock` (mode 0600).
Inspect with `hikaructl state`, `outputs`, `views`, `focus`, `workspaces`,
`sheets`, `groups`, `clients`, `input`, `renderer`, or `security`.
Mutate with allowlisted Core actions, for example `hikaructl action sheet 2`
and `hikaructl action move-output-next`. `hikaructl output-disable ID` and
`output-enable ID` are refused while locked. `hikaructl output-power off|on`
blanks every output without logically disabling it and is allowed while locked.
`hikaructl --help` lists the full command set. `action` cannot run `exec`.

For a nested look inside an existing Wayland session, follow
[isolated evaluation](docs/RUN/SESSION.md#isolated-evaluation-inside-sway).
A real seat is described in [the session runbook](docs/RUN/SESSION.md).

## Configuration

New to Hikaru? Read [docs/RUN/GUIDE.md](docs/RUN/GUIDE.md) (how Hikaru works
and how to use it) and [docs/RUN/CONFIGURATION.md](docs/RUN/CONFIGURATION.md)
(the configuration file, step by step, with recipes).

Configuration is data. Commands are unqualified names plus literal arguments.
Nothing in the file is passed through a shell. `hikaru --check [FILE]`
validates the file a session would read (or FILE) without starting one;
errors name the line.

Search order:

1. `HIKARU_CONFIG`
2. `$XDG_CONFIG_HOME/hikaru/hikaru.conf`
3. `~/.config/hikaru/hikaru.conf`
4. `$sysconfdir/hikaru/hikaru.conf`, then `/etc/hikaru/hikaru.conf`
   (`$sysconfdir` is the Meson one: `/usr/local/etc` for the default
   `/usr/local` prefix and FreeBSD ports, `/etc` for prefix `/usr`).
   `HIKARU_SYSCONFDIR`, when set, names the only system directory searched.
5. compiled defaults

A present file that fails validation is not replaced by a later file. The
installed `hikaru.conf` is the daily sample described below; a file in
`~/.config` takes precedence over it. Reload
stages a candidate and publishes it only when the whole candidate is valid.
XKB layout, variant, and options reload when the keymap builds. A name that
does not build is rejected and the running session stays unchanged. Repeat
rate and delay stay reloadable. Files must be regular,
NUL-free, and at most 64 KiB. Details are in
[reload semantics](docs/TDR/RUNTIME.md#reload-transaction-gap).

The sample [data/hikaru.conf](data/hikaru.conf) is the working daily file.
Copy it to `~/.config/hikaru/hikaru.conf` before editing. It uses layout
`grid`, border `2`, inner gap `8`, outer gap `4`, `focus-follows-mouse off`,
and `xkb-layout eu`. One border width covers every window; focus, urgency,
and modes change only its color. There is no title bar. If the `eu` layout is
not installed, keymap creation fails and Hikaru does not start; use `us`
until it is available. Compiled defaults use the same bindings, layout
`grid`, border `1`, gaps `0`, `focus-follows-mouse on`, `xkb-layout us`, and
terminal `foot`. `focus-border` is obsolete and has no effect.
A font line is not a compositor key. foot, wmenu, fuzzel, and mako own
their fonts. `hikaru-theme` writes a foot, tmux, and GTK theme in the
session colors; `hikaru-menu`, `hikaru-lock`, and the shipped mako config use
the same palette ([INSTALL.md](docs/RUN/INSTALL.md), ADR 0019).

| Keys | Action |
| --- | --- |
| Super+Return | terminal (`foot` running tmux in the sample) |
| Super+d | launcher (`hikaru-menu`, wmenu in the session colors) |
| Super+b | browser (`firefox`) |
| Super+1..6 | switch sheet |
| Super+Alt+1..6 | switch workspace. The sample defines four, including `research` |
| Super+s, Super+Shift+space | toggle floating |
| Super+c, Super+space | cycle layout |
| Super+h/j/k/l | focus left/down/up/right, including the neighboring output |
| Super+] / Super+[ | move the focused view to the next or previous output |
| Super+r | resize mode |
| Super+Shift+r | move mode. `h`/`j`/`k`/`l` slide the focused view as floating |
| Super+left drag | drag the view under the pointer. Release drops it |
| Super+Ctrl+n / p | next or previous sheet |
| Super+Ctrl+g | next group |
| Super+Ctrl+Shift+g | show only the focused group, or show the others again |
| Super+Ctrl+Shift+v | join the focused view to the previous view's group |
| Super+Shift+n | dismiss one mako notification. Super+n still minimizes |
| Super+Shift+m | lock the session |
| Super+Shift+c | reload configuration |
| Super+Shift+Escape | stop the compositor |

Each connected output takes the next free workspace. The sample configuration
defines four, so a second screen shows a different workspace from the first.
The first modeset keeps the panel transform reported by the backend. A
portrait panel stays portrait: logical width and height swap for a quarter
turn, and the grid uses that rectangle. A desktop monitor turned on its stand
does not report that rotation. Set it in configuration:

```
output DP-1 transform 90 position 0,0 workspace development
output HDMI-A-1 mode 2560x1440@144 position 1080,0 workspace default
```

`DP-1` is the connector name from `hikaructl outputs` or `hikaru-outputs`,
which also lists refresh rate, rotation, orientation, make and model, shows
each name on its screen (`identify`), and writes checked `output` lines
(`set`; ADR 0021). A line for one name
replaces `output *` rather than merging fields. `serial` matches that panel
after the connector name changes. Omitted fields keep the detected mode on
connect and the current mode on reload. A new toplevel takes the keyboard
when it is the first window, a dialog of the focused window, or the client
started by Super+Return or `exec`. Those launches also pass an
`XDG_ACTIVATION_TOKEN`, so a single-instance program (Firefox) that
opens the window from its running process gets the keyboard too. Other new
windows are marked urgent.
`window-rule` places by `app_id`, and may also filter on a title substring
or `type dialog`. `pointer-accel` is optional. `output NAME adaptive-sync on`
requests variable refresh on that connector. `resize-edge` defaults to 4.
Notifications are an external `mako` process started by `hikaru-autostart`.
Hikaru does not implement `org.freedesktop.Notifications`. Super+Shift+n
runs `makoctl dismiss`.
`shortcuts-inhibit` defaults to `on`. `focus-follows-mouse` defaults to `on`:
the view under the cursor takes the keyboard when no button is held. The
daily sample sets `focus-follows-mouse off`, which keeps click-to-focus.
`Super+Alt+1..6` focuses the output already showing that workspace. Moving the
pointer onto another output focuses it. `Super+h/j/k/l` crosses onto a
neighboring output. Super+left drag moves the view under the pointer and
drops it on release. A client `xdg_toplevel.move` uses the same grab. The
night-light schedule in the sample warms the panel from 20:00 to 06:00 unless
an external gamma client owns the output.
Physical multi-monitor use is not certified.

Audio keys run `wpctl` on `@DEFAULT_AUDIO_SINK@` when PipeWire's `wpctl` is
installed. Brightness keys still run `brightnessctl`. A missing tool is logged
and is not fatal.

`stasis.rune` is the laptop idle plan: lock, display off, then suspend.
`stasis.desktop.rune` locks and blanks and does not suspend. Autostart keeps
using `stasis.rune` until that file is replaced or `HIKARU_STASIS_CONF` points
at the desktop plan. This is not a daily-driver certification.

The full binding list, lock behavior, and external helpers are in
[docs/RUN/SESSION.md](docs/RUN/SESSION.md).

## Layout, borders, and wallpaper

The default layout is an adaptive grid. Rows and columns come from the usable
logical area, the tiled count, and a minimum tile of 160 logical pixels.
Extra tiled views stay on the same sheet and are reached from the keyboard.
One tiled window fills the usable area on a 16:9 or narrower output and is
not fullscreen. On a wider panel, including 3440×1440 and 5120×1440, that
window is a centered 16:9 column, so the client is not given a full-width
buffer. Fullscreen and maximize still cover the panel. Two or more tiled
windows share the width. Layout cycle
order is split, stack, full, grid, scroll. Super+r enters resize mode. `h`/`l` and
`j`/`k` then change width and height by 10 logical pixels. On a grid with a
neighbor on that axis the tiles stay tiled and exchange that space. A single
tiled window leaves the grid and resizes as a floating window, which is the
same size change a pointer drag already applies. Split `h`/`l` still changes
column width. Split `j`/`k` does not change the column height.

The compiled default border is 1. The daily sample sets border 2. Every
window has the same width; focus, urgency, and modes change only the color,
so a focus change never resizes a client. Decoration requests (xdg-decoration
and the KDE protocol GTK3 uses) are answered with server-side mode, Hikaru
draws no titlebar, and every window is configured tiled on all edges, so
toolkits draw square corners and no shadows. Application chrome, including
GTK4 header bars, stays with the client.

A floating window's size is its outer box, including any border. Client
content commits do not replace an established outer box.

Wallpaper is an external program started by `hikaru-wallpaper`, which
`hikaru-autostart` runs once (ADR 0020): `wbg IMAGE` when wbg is installed,
else `swaybg -m fill -i IMAGE`. Both keep the image aspect ratio and cover the
screen. Hikaru does not pass wbg `-s`; wbg has no `-m` option. Lookup order:

1. `HIKARU_WALLPAPER`, when that path is a file
2. `$XDG_CONFIG_HOME/hikaru/wallpaper` or `~/.config/hikaru/wallpaper`
3. the installed `hikaru-main.png` (`HIKARU_INSTALLED_WALLPAPER`, set from the build prefix, or the same file beside the `hikaru` executable)
4. the opaque compositor background

A missing image or a missing program leaves the background color; run
`hikaru-wallpaper` in a terminal to see which. A second wbg or swaybg is not
started. `hikaru-wallpaper FILE` changes the image at once. One tiled window
covers the usable area, so the image is visible in the outer gap and on empty
space. Running from the build tree without `meson install` does not see the
installed wallpaper path.

## Documentation

| Document | Subject |
| --- | --- |
| [docs/RUN/GUIDE.md](docs/RUN/GUIDE.md) | Start here: what Hikaru is, starting it, everyday keys |
| [docs/RUN/INSTALL.md](docs/RUN/INSTALL.md) | What to install (package names per system), installing, updating, the session theme |
| [docs/RUN/MODIFYING.md](docs/RUN/MODIFYING.md) | Configuring Hikaru and the programs around it; changing the source |
| [docs/RUN/CONFIGURATION.md](docs/RUN/CONFIGURATION.md) | The configuration file step by step, recipes, error messages |
| `man hikaru`, `man hikaructl`, `man 5 hikaru.conf` | Installed manual pages (`data/man/`) |
| [docs/STATUS/GATES.md](docs/STATUS/GATES.md) | Evidence ledger and gate status |
| [docs/ARC/BASELINE.md](docs/ARC/BASELINE.md) | What the tree implements today |
| [docs/ARC/INTERN-READING.md](docs/ARC/INTERN-READING.md) | Read the C in the order the session starts |
| [docs/DES/DAILY-DRIVER.md](docs/DES/DAILY-DRIVER.md) | Daily-use acceptance plan |
| [docs/DES/PROTOCOLS.md](docs/DES/PROTOCOLS.md) | Protocol matrix |
| [docs/DES/SESSION-POWER.md](docs/DES/SESSION-POWER.md) | Idle, lock, and display power |
| [docs/TDR/RUNTIME.md](docs/TDR/RUNTIME.md) | Runtime, layout, and reload |
| [docs/ADR/](docs/ADR/) | Architecture decisions, including [geometry and grid](docs/ADR/0008-GEOMETRY-GRID-AND-DECORATION.md), [desktop output profiles](docs/ADR/0009-DESKTOP-OUTPUT-PROFILES.md), [session policies](docs/ADR/0010-SESSION-POLICIES.md), [session gaps](docs/ADR/0011-SESSION-GAPS.md), [keyboard navigation](docs/ADR/0012-KEYBOARD-NAVIGATION.md), [workspace and sheet caps](docs/ADR/0013-WORKSPACE-SHEET-CAP.md), and [pointer move](docs/ADR/0014-POINTER-WINDOW-MOVE.md) |
| [docs/OPS/OPERATIONS.md](docs/OPS/OPERATIONS.md) | Operations notes |
| [docs/RUN/SESSION.md](docs/RUN/SESSION.md) | Session runbook |
| [docs/RUN/HARDWARE.md](docs/RUN/HARDWARE.md) | Physical checklists |
| [docs/RUN/FREEBSD.md](docs/RUN/FREEBSD.md) | FreeBSD build and seatd session |
| [docs/SEC/CONTROLS.md](docs/SEC/CONTROLS.md) | Security controls |

## Validation builds

Assertions stay enabled in tests, including release builds. Sanitizers cover
project code. Distribution wlroots and Wayland libraries are not instrumented.
Use `CC=gcc` when Clang's sanitizer runtime is incomplete. `b_lundef=false`
is required for sanitizer linking on some Clang and GCC setups.

```bash
meson setup build/release . --buildtype=release -Db_ndebug=true \
    -Dwarning_level=3 -Dwerror=true
meson test -C build/release --print-errorlogs

meson setup build/sanitize . --buildtype=debug \
    -Db_sanitize=address,undefined -Db_lundef=false \
    -Dwarning_level=3 -Dwerror=true
meson test -C build/sanitize --print-errorlogs

meson setup build/analyze . --buildtype=debug -Dc_args=-fanalyzer \
    -Dwarning_level=3 -Dwerror=true
meson compile -C build/analyze
```

CI (`.github/workflows/test.yml`) runs every push on two systems. An Arch
Linux container builds native, XWayland, without logind, Clang, release,
GCC `-fanalyzer`, and ASan/UBSan, all with `-Dwerror=true`, and runs the
suite against foot, weston clients, xeyes, xterm, and xclip. VMs with the
newest FreeBSD 14 and 15 build native and XWayland with the base Clang and
run the same suite.
Both then install with `scripts/hikaru-install` and start the installed
`hikaru` headless with no user configuration (`.github/ci/install-smoke.sh`).
Two more jobs run whole sessions. On FreeBSD a user logs in on a console, and
seatd, a virtual keyboard, foot, Neovim, Firefox, waylock, jails with windows
of their own, and `/etc/rc.suspend` take part (`.github/ci/freebsd-seat.sh`); the output is
headless. On Linux Hikaru drives a DRM device of the kernel without a monitor
(vkms, `.github/ci/linux-drm.sh`), built with ASan and UBSan. Pixman renders
everywhere. CI runs no GPU and no logind session.

Recorded host results belong in the gate ledger, not in this page. Output
policy is in [ADR 0001](docs/ADR/0001-RUNTIME-FOUNDATION.md).
