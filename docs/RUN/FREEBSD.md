# FreeBSD

Date: 2026-10-02

Hikaru can build and open a Wayland session on FreeBSD. seatd is the device
seat. logind is not. This page is a porting runbook. It is not a record of a
boot on FreeBSD hardware. Status stays NOT READY.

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
so a lid close will not ask the compositor to lock first. `LockedHint` is
not published. Wire a sleep hook outside Hikaru if the machine must lock
before suspend. Do not add a devd client inside the compositor for that.

`hikaru-suspend` still checks `hikaructl security` for `lock=locked`. It
then runs `acpiconf -s 3` when `systemctl` is absent. That is ACPI S3. It
does not delay the sleep while the locker starts. The caller must already
be allowed to suspend.

## Session programs

Copy `data/hikaru.conf` before editing. The sample brightness and volume
lines are Linux tools.

- Terminal: set `terminal` to a Wayland terminal that exists on the machine
  if `ghostty` is not installed.
- Wallpaper: `wbg`, launched by `hikaru-autostart`.
- Lock: `waylock`, launched by `hikaru-lock`.
- Notifications: `mako`.
- Idle: Stasis, if it is installed. The sample `stasis.rune` still names
  `hikaru-lock`, `wlopm`, and `hikaru-suspend`. `wlopm` is optional. Without
  it the display-off step in that file does not run.
- Volume: `wpctl` when PipeWire is installed. Otherwise replace the
  `exec louder`, `quieter`, and `mute` lines. Do not point them at a shell.
- Brightness: replace `brightnessctl` with the machine's backlight tool.
  Arguments stay literal tokens. The config file does not invoke a shell.

`data/session/` greetd, TLP, and logind drop-ins are Linux examples. Leave
them disabled.

## Not certified

No FreeBSD GPU, touchpad, suspend, or Firefox run is recorded. A passing
`meson test` on FreeBSD would still not be a daily-driver certification.
