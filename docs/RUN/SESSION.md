# Running a Hikaru Session

Date: 2026-09-22

## What this session is

Hikaru is a compositor: seats, outputs, views, workspaces, sheets, groups,
marks, lock, and a local control socket. Launchers, bars, notification
daemons, and terminals are external programs.

The daily terminal is foot running tmux (`terminal foot -e tmux new-session
-A -s main` in both samples). Neither is a Hikaru dependency; the compiled
default is plain `foot`. `terminal` takes a program and literal arguments.
xterm is a commented alternative that needs XWayland
([ADR 0018](../ADR/0018-HIKARI-WINDOW-PRESENTATION.md)).

## Configuration

Search order: `HIKARU_CONFIG`, `$XDG_CONFIG_HOME/hikaru/hikaru.conf`,
`~/.config/hikaru/hikaru.conf`, `$sysconfdir/hikaru/hikaru.conf` (the Meson
sysconfdir, `/usr/local/etc` by default), `/etc/hikaru/hikaru.conf`, compiled
defaults. `HIKARU_SYSCONFDIR` replaces both system locations when set.

Useful keys: `terminal`, `locker`, `exec`, `autostart`, `xkb-layout`,
`xkb-variant`, `xkb-options`, `repeat-rate`, `repeat-delay`, `sheets`,
`layout`, `workspace`, `bind`, `border`, `gap-inner`, `gap-outer`,
`color-background`, `color-focused`, `color-inactive`, `color-unfocused`,
`color-urgent`, `focus-follows-mouse`, `cursor-theme`, `cursor-size`,
`tap-to-click`,
`natural-scroll`, `disable-while-typing`, `middle-emulation`,
`pointer-accel`, `pointer-accel-profile`, `click-method`, `drag-lock`,
`scroll-factor`, `shortcuts-inhibit`, `window-rule`, `output` (including
`serial` and `adaptive-sync`), `resize-edge`, `animation-ms`,
`allow-tearing`, `blur`, `gamma-temperature`, `gesture`, and `input`.

Commands are unqualified names plus literal arguments. A font line is not a
configuration key. foot, wmenu, fuzzel, and mako own their fonts. The
shipped mako config already uses JetBrainsMono Nerd Font 10. Hikaru does not
write foot's or tmux's configuration. `focus-border` is obsolete: it still
parses and has no effect. Keyboard layout, variant, and options reload
when the keymap builds. A name that does not build is rejected and the
running session stays unchanged.

The sample file [data/hikaru.conf](../../data/hikaru.conf) is the working
daily configuration. It sets `border 2`, `gap-inner 8`, `gap-outer 4`, and
`focus-follows-mouse off`. One border width covers tiled and floating
windows. There is no second border width and no titlebar color.
`color-background` is the compositor background. Compiled defaults use the
same bindings and noir colors (ADR 0026), with border and gaps left at 0,
`focus-follows-mouse on`, layout `us`, and an empty cursor theme. Copy the
sample to `~/.config/hikaru/hikaru.conf` before changing it.
The sample sets `xkb-layout eu`. If that layout is not installed, keymap
creation fails and Hikaru does not start; use `us` until `eu` is available.
Sheet shortcuts follow keysyms, so a non-US layout can change shifted digits.

Default bindings:

| Keys | Action |
| --- | --- |
| Super+Return | foot running tmux (`terminal`) |
| Super+d | `hikaru-menu`, wmenu in the session colors (`exec launcher`) |
| Super+b | Firefox (`exec browser`) |
| Print | `hikaru-screenshot` |
| XF86MonBrightnessUp / Down | `brightnessctl set +5%` / `5%-` |
| Super+q, Super+Shift+q | Close the focused view |
| Super+Shift+space, Super+s | Toggle floating |
| Super+space, Super+c | Cycle layout (split, stack, full, grid, scroll) |
| Super+Alt+s / t / f / g / c | Select split, stack, full, grid, or scroll on the focused sheet |
| Super+f | Fullscreen |
| Super+h/j/k/l | Spatial focus left/down/up/right |
| Super+Shift+h/j/k/l | Spatial move |
| Super+1..6 | Sheets. A seventh sheet is rejected |
| Super+Shift+1..6 | Move the focused view to that sheet |
| Super+Alt+1..6 | Switch workspace. The sample defines four: default, development, research, communication |
| Super+Ctrl+1..6 | Move the focused view to that workspace |
| Super+r | Resize mode |
| Super+Shift+r | Move mode. `h`/`j`/`k`/`l` slide the focused view as floating and do not swap tiles |
| Super+left drag | Drag the view under the pointer. Release drops it where it is; it may hang over the screen edge or onto the next monitor (64 px stay on its screen) |
| Super+minus | Toggle the scratchpad |
| Super+o | Workspace overview |
| Super+u | Focus the next urgent view, including one on another workspace |
| Super+` | Return to the previously focused view |
| Super+Shift+` | Return to the previous workspace |
| Super+Ctrl+] / Super+Ctrl+[ | Focus the next or previous output without moving the view |
| Super+Shift+c | Reload configuration |
| Super+Shift+m | Lock the session |
| Super+Shift+Escape | Stop the compositor |
| Super+Shift+n | Dismiss one mako notification. Super+n still minimizes |
| Super+Ctrl+n / Super+Ctrl+p | Next or previous sheet on this workspace |
| Super+Ctrl+g | Next group that has a view on this workspace |
| Super+Ctrl+Shift+g | Hide every other group, or show them again |
| Super+Ctrl+Shift+v | Join the focused view to the previous view's group |
| three-finger swipe left / right | Previous or next workspace |
| three-finger swipe up / down | Previous or next sheet |

Resize mode stays active. `h` shrinks width, `l` grows width, `j` grows
height, and `k` shrinks height, each by 10 logical pixels. Escape returns to
normal mode. On the default grid, a key exchanges that space with the
neighboring tile and both windows stay tiled. A single tiled window, or a
grid axis with no neighbor, leaves the grid and resizes as a floating window.
Tiled split windows only change column width; `j` and `k` do nothing there.
Floating windows change geometry. Groups, marks, maximize, and minimize
remain on Super+g, Super+Shift+", Super+', Super+m, and Super+n.
Super+Ctrl+n and Super+Ctrl+p wrap sheets. Super+Ctrl+g walks groups by name.
Super+Ctrl+Shift+g shows only the focused group, then restores the others.
Super+Ctrl+Shift+v consumes the focused view into the previous view's group
and does not create a group. A focused view in move, mark, group, sheet,
workspace, or overview draws one urgent pixel when the border would otherwise
be zero. `resize-edge` defaults to 4 logical pixels and starts a pointer
resize on a floating or maximized view. Tiled and fullscreen clicks stay with
the client. Three-finger swipes are bound. Pinch and hold are not, so a client
zoom still arrives. `output NAME adaptive-sync on` requests variable refresh
on that connector. A panel that cannot do it rejects the enable.

A second output takes the next unused workspace. The cap is six workspaces
and six sheets on each workspace. The sample defines four workspaces,
`default`, `development`, `research`, and `communication`, so the internal
panel and an external screen show different workspaces. Super+Alt+5 and
Super+Alt+6 are bound for two further names added in configuration.
Switching to a workspace that the other screen already shows moves
focus there and leaves both assignments in place. The pointer does the same
when it enters that screen, except during a move or resize grab and while the
session is locked. `Super+h/j/k/l` crosses onto the neighboring output.
`Super+]` and `Super+[` move the focused view between outputs.
`Super+Ctrl+]` and `Super+Ctrl+[` focus the neighboring output and leave each
view on its workspace. `Super+u` follows the next urgent view. Super+grave
returns to the previously focused view. Super+Shift+grave returns to the
previous workspace. Shifted grave is also bound as `asciitilde`, because that
is the keysym a US shift level emits. A layout that emits another symbol for
that key needs its own `bind`.

The first modeset keeps the backend's transform. A panel reported as rotated
90 or 270 has a portrait logical size, and the grid lays tiles into that
rectangle. Outputs pack left to right. A position with a non-zero `y` stacks
one above the other through wlr-output-management. This is not a hardware
certification.

`hikaructl action` exposes the same Core actions, including `focus-left` and
`move-right`. It cannot run `exec`. `hikaructl output-disable ID` and
`output-enable ID` toggle outputs and are refused while locked.
`hikaructl output-power off|on` blanks or restores every output's display power
without logical disable and is allowed while locked.

Replace the launcher without recompiling:

```text
exec launcher fuzzel
bind Super+d exec launcher
```

A missing executable is logged and is not replaced with another program.
Super+e is unbound. Add another `exec` name and `bind` in the configuration
file when a further program should start from a key. Terminal programs,
including Yazi, are started from the terminal. Hikaru has no file-manager binding
and no program-specific handling for them.

## Locking

`Super+Shift+m`, `hikaructl lock`, a coming suspend, and `idle-lock` seconds
without input lock the session. Hikaru does that itself, at once: Core hides
normal clients and withholds their input while locking or locked, and the
session is LOCKED when every output shows a protected frame. Then it starts
the configured locker (default `hikaru-lock`) for the password, and starts it
again when it dies. Nobody else may take over a locked session. When the
locker is not installed the session does not lock and `hikaructl lock` answers
`ERR no-locker NAME`. See
[ADR 0029](../ADR/0029-LOCK-WITHOUT-ITS-LOCKER.md) and
[the lock acknowledgement record](../SEC/CONTROLS.md#lock-acknowledgement-release-blocker).

`hikaru-lock` execs waylock with init `0x0b0b0c`, input `0x2c2c30`,
and failure `0xe0283c` (ADR 0026). It exits 0 without starting one when
`hikaructl security` says `locker=1`: this session already has a lock client,
and the compositor would refuse a second. Run by hand on a locked session that
has none, it asks Hikaru to start the locker. It does not search the process
list, because a process called waylock may belong to another user, a jail, or a
container; until 2026-12-27 any of those kept the session from locking while
the helper reported success.
Stasis tracks a foreground locker and login1 `LockedHint`. Hikaru publishes
`LockedHint=true` only when Core is LOCKED (protected presentation).

## External session programs

Hikaru does not implement a panel or a notification daemon. Autostart starts
optional helpers in [data/scripts](../../data/scripts):

- `hikaru-screenshot` runs `grim`, by the Print key only when `capture` names it
  (ADR 0030; the samples do), and writes
  `$XDG_PICTURES_DIR/Screenshots` or `~/Pictures/Screenshots`.
- `hikaru-lock` starts waylock with the session colors.
- `hikaru-autostart` runs `hikaru-wallpaper --if-none`, which starts one
  `wbg` (or, without wbg, `swaybg -m fill -i`) when a wallpaper file exists,
  then `stasis -c` with `$HIKARU_STASIS_CONF`, `~/.config/hikaru/stasis.rune`,
  or `/etc/hikaru/stasis.rune`. Wallpaper order is `HIKARU_WALLPAPER` if that
  path is a file, then `$XDG_CONFIG_HOME/hikaru/wallpaper` or
  `~/.config/hikaru/wallpaper`, then `HIKARU_INSTALLED_WALLPAPER` (the
  compositor sets this to the installed `hikaru-main.png` under the configured
  datadir when the variable is unset). If that path is missing, the helper
  also looks for `../share/hikaru/wallpapers/hikaru-main.png` beside the
  `hikaru` executable. `wbg` keeps the image aspect ratio unless `-s` is
  passed; Hikaru does not pass `-s`. `wbg` does not accept `-m`. A missing
  image or a missing program leaves the opaque compositor background, and
  `hikaru-wallpaper` run in a terminal says which. A second wbg or swaybg is
  not started. If systemd started Hikaru
  (`INVOCATION_ID`), autostart runs `uwsm finalize` when uwsm is installed.
  Missing tools are logged. The sample configuration starts this once after
  `WAYLAND_DISPLAY` exists, and not again on reload.
- `hikaru-autostart` also starts one `mako` when that program is on `PATH`.
  Config order is `HIKARU_MAKO_CONF`, then `$XDG_CONFIG_HOME/mako/config` or
  `~/.config/mako/config`, then `/etc/hikaru/mako/config`. A missing file
  starts `mako` with its own defaults. A second `mako` is not started.
  "Already running" means a process of this user, outside any jail (FreeBSD)
  or in the same pid namespace (Linux); the same holds for `stasis`, the
  wallpaper program, and `hikaru-bar`.
  Super+Shift+n runs `makoctl dismiss`. Super+n still minimizes. The shipped
  config is data: no shell action, three visible notifications, five seconds
  unless the sender sets an expiry, and critical urgency on the overlay layer.
  `makoctl mode -a do-not-disturb` hides new notifications; `-r` shows them
  again. Mako is a layer-shell client, so a lock hides it with the other
  layers. Hikaru does not speak `org.freedesktop.Notifications` and does not
  draw a notification. A missing `mako` is a log line.
- Hikaru requests server-side decoration through xdg-decoration and the
  KDE server-decoration protocol, and draws only the border, so Qt and GTK3
  windows have no title bar. It does not remove a GTK4 header bar or browser
  chrome. Every window is configured tiled on all edges, so toolkits draw
  square corners and no shadows (ADR 0018).
- `hikaru-suspend` runs `systemctl suspend` only when `hikaructl security`
  already contains `lock=locked`. It does not poll or request the locker.

Idle timeouts in `data/stasis.rune` are sequential Stasis 1.6 steps: 300
seconds to lock, 300 more to power outputs off, restore on activity, and 1200
more to request suspend (cumulative 5 / 10 / 30 minutes). That file is the
laptop plan and stays the autostart default. `data/stasis.desktop.rune` is
the same lock and display-off steps with no suspend. Copy it to
`~/.config/hikaru/stasis.rune` or set `HIKARU_STASIS_CONF` on a desktop that
must not sleep while idle. Closing the laptop lid is logind policy. A desktop
has no lid switch; the example lid lines do not suspend a chassis that has
none. Stasis `prepare_sleep_command` is `None`; Hikaru locks on
logind `PrepareForSleep`. Example drop-ins, greetd, and uwsm files live in
[data/session](../../data/session) and are not applied by meson install.
Do not run `swaymsg`, swayidle, swaylock, swaybg, hypridle, or hyprlock from
these scripts.

See [session and power requirements](../DES/SESSION-POWER.md) and
[the hardware checklist](HARDWARE.md).

## Ly

The installed session entry is `hikaru.desktop` (`Name=Hikaru`, `Exec=hikaru`,
`DesktopNames=Hikaru`). Meson places it in `$prefix/share/wayland-sessions`.
With the default prefix that path is `/usr/local/share/wayland-sessions`.

Ly discovers Wayland sessions from `waylandsessions` in `/etc/ly/config.lua`,
or in `/etc/ly/config.ini` on older builds. A packaged Ly uses
`/usr/share/wayland-sessions`. Current Ly sets `XDG_SESSION_TYPE=wayland` for
an entry in that directory. `/etc/ly/custom-sessions` is a custom session, and
current Ly sets `XDG_SESSION_TYPE` to `unspecified` there (`tty` when
`Terminal=true`).

`scripts/hikaru-install --ly` runs `data/scripts/hikaru-ly-session`. That
helper copies the entry into the first `waylandsessions` directory and leaves
Ly's configuration file unchanged. The flag is off unless named. After Meson
install, `hikaru-ly-session` is the same copy. Ly loads the list at startup,
so restart ly from another TTY, or reboot, before Hikaru shows in the menu.
Ly's default `path` includes `/usr/local/bin`. The desktop entry omits
`TryExec`. This repository did not start ly.

## Daily use

Status stays NOT READY. These steps prepare a session on Arch, Debian, Void,
and FreeBSD. They do not record a GPU, Firefox, hotplug, lid, suspend/resume,
or a FreeBSD boot. `hikaru-autostart` starts one `wbg`, one `stasis`, and one
external `mako` when those programs are on `PATH`. `hikaru-lock` starts
waylock. `data/stasis.rune` still suspends after lock and remains the Linux
autostart plan. Copy `data/stasis.desktop.rune` yourself when a desktop must
not sleep. Hikaru does not pick an idle file from the chassis.

`sh scripts/hikaru-install --session` installs the session programs your
repositories package ([INSTALL.md](INSTALL.md) lists them per system). Stasis
is not among them, nor waylock and wbg where the system does not package them.

### Arch

```sh
sh scripts/hikaru-install --dry-run --ly
sh scripts/hikaru-install --user-config --ly
```

Build packages include `wlroots0.20` via `pacman -S --needed`. `--user-config`
copies `data/hikaru.conf` (`xkb-layout eu`, terminal foot with tmux,
`brightnessctl`, `wpctl`) and `data/stasis.rune`. Restart ly from another TTY
after `--ly`.

### Debian

```sh
sh scripts/hikaru-install --dry-run --ly
sh scripts/hikaru-install --user-config --ly
```

The script requests `libwlroots-0.20-dev` and does not install unversioned
`libwlroots-dev`. The config copy is the Linux sample. On Ubuntu 24.04 also
install `wlopm`, `tlp`, `powertop`, and `brightnessctl` if you want those host
tools, plus `libsystemd-dev` when you want delay inhibit and `LockedHint`.
`waylock`, `wbg`, `stasis`, `uwsm`, and `tuigreet` are not in noble. Restart
ly yourself after `--ly`.

### Void

```sh
sh scripts/hikaru-install --dry-run --ly
sh scripts/hikaru-install --user-config --ly
```

The script requests `wlroots0.20-devel`. The config copy is the Linux sample.
Install `wbg`, `waylock`, `stasis`, `mako`, `foot`, and `tmux` (or change
`terminal`) with the Void packages that provide those names. Restart ly
yourself after `--ly`.

### FreeBSD

```sh
sh scripts/hikaru-install --dry-run --ly
sh scripts/hikaru-install --user-config --ly
```

[FREEBSD.md](FREEBSD.md) has the whole setup, and
`sh scripts/hikaru-freebsd-check` prints what is still missing. The script
requests `wlroots020`, `evdev-proto`, and `seatd`, and it leaves
seatd disabled. Start seatd yourself before DRM. `--user-config` copies
`data/hikaru.freebsd.conf` (terminal `foot`, `xkb-layout us`, `backlight`,
`mixer`) and `data/stasis.freebsd.rune`. To lock before every suspend, enable
the installed service: `sysrc hikaru_lock_enable=YES`. Restart ly yourself
after `--ly`.

### Once Hikaru is running

1. First runs stay on a spare TTY: `dbus-run-session hikaru`. On FreeBSD,
   seatd has to run before, and the login on a console has made
   `XDG_RUNTIME_DIR`. Nested evaluation under another compositor is
   later in this file. Leave the known-good session installed.
2. Confirm `xkb-layout` matches an installed layout. For a rotated external
   monitor, set the connector name from `hikaructl outputs` on an `output`
   line.
3. A normal install provides `hikaru-main.png`. `~/.config/hikaru/wallpaper`
   or `HIKARU_WALLPAPER` replaces it (`hikaru-wallpaper FILE` sets it at
   once). A missing wbg and swaybg, or a missing image, leaves the compositor
   background.
4. Open the terminal with Super+Return, the launcher with Super+d, and
   Firefox with Super+b. Sheets are Super+1..6. Workspaces are Super+Alt+1..6.
   Lock with Super+Shift+m. Reload with Super+Shift+c. An invalid file keeps
   the running session.
5. Switch back by selecting the previous session at the greeter, or by
   returning to the TTY that is running it.

Example logind and TLP fragments in `data/session/` are not applied by meson
install. Review them, then copy from a spare TTY if you want those host
policies. Restarting systemd-logind can close graphical sessions.

## Recovery through a TTY

Ctrl+Alt+F1 to F12 leave Hikaru for that console at any time, also from the
lock screen; the same keys return. The locked session stays locked. Before
changing the greeter default, confirm that this works: switch to a free
console (Ctrl+Alt+F3), log in, and on Linux confirm that `loginctl` and
`systemctl` respond. From that console, `pkill -x hikaru` stops this
compositor; on Linux so does `loginctl terminate-session` on its session. It
does not remove Sway. If the graphical session will not return, start Sway
from that console with the existing Sway configuration. Do not edit the Sway
configuration as part of trying Hikaru.

If the lock screen takes no password, end it from a console, as the same user:
`pkill -x waylock`. Hikaru starts another within a second or two, the session
stays locked meanwhile, and you go back and type the password there. When
waylock cannot start at all (the log says `starting hikaru-lock again`), repair
it: reinstall the package, or put a working locker of the same name into a
directory of `PATH`. Hikaru tries again at least every 30 seconds. To make it
try at once:

```sh
XDG_RUNTIME_DIR=/run/user/$(id -u) WAYLAND_DISPLAY=wayland-0 hikaructl lock    # Linux
XDG_RUNTIME_DIR=/var/run/xdg/$USER WAYLAND_DISPLAY=wayland-0 hikaructl lock    # FreeBSD
```

`ls "$XDG_RUNTIME_DIR"` shows the display's name if it is not `wayland-0`.

## Known session limits

Headless tests cover configuration, directional layout, resize, layer shell,
SHM screencopy, output-power IPC, helper arguments, logind adapter init, and
the suspend helper's refusal while unlocked. They do not record foot, tmux,
or Firefox interactive use, physical hotplug, lid close, suspend/resume, GPU
scanout, or battery measurements. waylock, wbg, Stasis, and wlopm were not
installed on the development host. Tiled vertical resize is not implemented.
Do not treat this tree as a certified daily driver, and do not claim it uses
less power than another compositor.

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
existing config or the Sway configuration. Preserve WAYLAND_DISPLAY so the
nested backend can reach Sway. Hikaru clears an inherited X11 `DISPLAY` itself;
clearing it in the command as well keeps the parent X server out of the nested
environment. The sample requests `xkb-layout eu`. If that layout is missing,
copy the sample, set `xkb-layout us`, and point `HIKARU_CONFIG` at the copy.
Do not disable `autostart hikaru-autostart` until you intend to run without
idle lock. Nested evaluation still cannot certify lid, DRM, or battery:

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
env -u DISPLAY WAYLAND_DISPLAY="$HIKARU_TEST_DISPLAY" foot
```

Replace `wayland-N` with the observed value. `state` should report valid Core;
foot must appear in Hikaru. Launch Neovim there, open a second terminal, and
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
