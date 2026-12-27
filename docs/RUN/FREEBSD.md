# FreeBSD

Date: 2026-10-03

Hikaru can build and open a Wayland session on FreeBSD. seatd is the device
seat. logind is not. This page is a porting runbook. It is not a record of a
boot on FreeBSD hardware. Status stays NOT READY.

CI builds the tree in VMs with the newest FreeBSD 14 and 15 releases, with
the base Clang and `-Dwerror=true`, native and with XWayland, and runs the whole suite there:
foot, xeyes, xterm, and xclip included. It then installs with
`scripts/hikaru-install` and starts the installed `hikaru` headless
(`.github/ci/freebsd-vm.sh`, gate ledger E59, E60, and E63). The VM has no DRM
device and no seatd session, so everything below about seats, GPUs, and
sleep is still unrun.

## What the compositor uses

wlroots opens DRM and evdev through libseat. On FreeBSD that means seatd,
not systemd. The kernel needs the `evdev` module and a DRM driver for the
GPU. The user who starts Hikaru must be allowed to open `/dev/dri/card*`
and the evdev devices seatd hands out. `XDG_RUNTIME_DIR` must still be an
absolute directory owned by that user, with no group or other permissions.
The check is `runtime_directory_is_valid` in `src/hikaru_runtime.c`.

Build tools are the same pkg-config names as on Linux:

```text
wayland-server >= 1.24
wayland-protocols
wlroots-0.20 >= 0.20.2, < 0.21
pixman-1 >= 0.43
xkbcommon >= 1.8
libinput
```

Install the ports or packages that provide those `.pc` files, plus `seatd`
and the evdev headers (`dev/evdev/input-event-codes.h`). Start seatd before
Hikaru. Do not start a second seat manager.

From a checkout, `scripts/hikaru-install` installs these packages with
`pkg`, then runs Meson. It does not enable seatd and it does not replace
`/etc/rc.suspend`. `--dry-run` prints the commands. The same script covers
Arch, Debian, and Void; this page is the FreeBSD session.

```sh
sh scripts/hikaru-install --dry-run --ly
sh scripts/hikaru-install --user-config --ly
```

`--user-config` copies `data/hikaru.freebsd.conf` and
`data/stasis.freebsd.rune` when those files are absent. `--ly` adds a copy of
`hikaru.desktop` into the first directory named by Ly's `waylandsessions`
key after the build. It leaves Ly's configuration file unchanged and leaves
ly stopped. Restart ly from another TTY, or reboot, before the name appears.
If Hikaru is already installed, `hikaru-ly-session` is that same copy.
Ly's default `path` includes `/usr/local/bin`, so `Exec=hikaru` resolves
there.

A manual build is the same Meson sequence:

```sh
meson setup build --buildtype=debug -Dwarning_level=3 -Dwerror=true
meson compile -C build
meson test -C build --print-errorlogs
```

Headless:

```sh
runtime_dir=$(mktemp -d)
chmod 700 "$runtime_dir"
XDG_RUNTIME_DIR="$runtime_dir" \
    WLR_BACKENDS=headless WLR_HEADLESS_OUTPUTS=2 WLR_RENDERER=pixman \
    ./build/src/hikaru
```

## What is not logind

The logind adapter is compiled only when `libsystemd` is found. On FreeBSD
it is the stub in `src/hikaru_logind.c`. The session still locks through
`ext-session-lock-v1` and waylock. Nothing in Hikaru listens for ACPI sleep,
and `LockedHint` is not published; the service `hikaru_lock` locks before
suspend instead (below).

`hikaru-suspend` still checks `hikaructl security` for `lock=locked`. It
then runs `acpiconf -s 3` when `systemctl` is absent. That is ACPI S3. The
caller must already be allowed to suspend.

## Session file

`data/hikaru.freebsd.conf` is the daily file for this system. Copy it to
`~/.config/hikaru/hikaru.conf`. Do not point `HIKARU_CONFIG` at the Linux
sample: that sample runs `brightnessctl` and `wpctl`.

The FreeBSD file keeps the same bindings and the same daily appearance as the
Linux sample: `border 2`, `gap-inner 8`, `gap-outer 4`, and
`focus-follows-mouse off`. Compiled defaults stay at border 1, gaps 0, and
`focus-follows-mouse on`. It changes the programs those bindings start:

| Key | Command | Meaning |
| --- | --- | --- |
| terminal | `foot -e tmux new-session -A -s main` | foot running tmux. `pkg install foot tmux dejavu` (foot needs a font). xterm is a commented alternative that needs XWayland |
| brighter / dimmer | `backlight incr 5` / `backlight decr 5` | `backlight(8)` synopsis. `incr` raises, `decr` lowers |
| louder / quieter | `mixer vol=+5%` / `mixer vol=-5%` | `mixer(8)` relative volume |
| mute | `mixer vol.mute=toggle` | `mixer(8)` mute toggle |
| xkb-layout | `us` | so a missing `eu` map does not refuse startup |

Wallpaper, lock, and notifications are `swaybg` (or `wbg`), `waylock`, and
`mako`, started by `hikaru-autostart` and `hikaru-lock`. Arguments stay
literal tokens. The file does not invoke a shell.

## Bar

`hikaru-bar` is built with Hikaru when `fcft` is installed
(`pkg install fcft tllist`: fcft's pkg-config file needs the header-only
tllist; `hikaru-install` installs both with the build packages). On
FreeBSD 14, where pkg-config cannot resolve fcft because the base system has
no `bzip2.pc`, the build uses `/usr/local/lib/libfcft` directly. It draws
on DP-1, or on the monitor showing 2560x1080, and `hikaru-autostart` starts
it. Its FreeBSD parts:

- network: the interface of the default route (`route -n get default`, run
  without a shell every 30 s), its IPv4 address and state from
  `getifaddrs`; an interface named `wlanN` is Wi-Fi;
- ZFS: `zpool list -H -o name,health,capacity` every 60 s, with a 5 s
  limit, so a hung pool cannot stop the bar. The ring shows the fullest
  pool and turns red when a pool is not ONLINE or is 90 % full. Without
  pools there is no ring.

The icons are drawn by the bar itself; no icon font is needed. The text
uses `jetbrains-mono` or `nerd-fonts-jetbrainsmono` when installed, else
DejaVu Sans Mono (`dejavu`). CONFIGURATION.md 7.15 describes the bar.

## Idle and sleep

`data/stasis.freebsd.rune` is the idle plan. Copy it to
`~/.config/hikaru/stasis.rune` or set `HIKARU_STASIS_CONF`. logind
integration is off. The timeline is still lock, then `wlopm` if it is
installed, then `hikaru-suspend`. `hikaru-suspend` runs `acpiconf -s 3`
only after Core reports `lock=locked`.

The service `hikaru_lock` locks before every suspend, whether the lid, the
sleep key, `acpiconf -s 3`, or `zzz` asked for it:

```sh
sysrc hikaru_lock_enable=YES
service hikaru_lock suspend      # try it: this only locks the screen
```

The system's `/etc/rc.suspend`, which devd starts for each request, runs it;
no file in `/etc` has to be changed. If you copied the old example
`freebsd-rc.suspend` over `/etc/rc.suspend`, put the system's file back.

When a session does not lock within five seconds, the suspend is cancelled and
the reason is in `/var/log/messages` (`hikaru_lock: suspend cancelled, ...`).
Usual reasons: `waylock` is not installed, or `XDG_RUNTIME_DIR` is not under
`/var/run/xdg`; then name the place in `/etc/rc.conf`:

```sh
sysrc hikaru_lock_sockets='/where/you/keep/it/hikaru-*.sock'
```

It locks the screen and no more. The GELI keys stay in memory while the
machine sleeps: switch it off when it leaves your sight for long. The limits
are listed in [ADR 0027](../ADR/0027-FREEBSD-HOST.md).

`data/session/` greetd, TLP, and logind drop-ins stay Linux examples.
Leave them disabled.

## Not certified

No FreeBSD GPU, touchpad, suspend, or Firefox run is recorded. A passing
`meson test` on FreeBSD would still not be a daily-driver certification.
