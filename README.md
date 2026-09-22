# Hikaru

Hikaru is a Linux Wayland compositor in development, targeting a minimal,
keyboard-first workflow with Ghostty, Neovim, and Firefox. Ghostty is the primary
terminal compatibility target, not a dependency or a special protocol client.

## Current status

**Daily-driver readiness still needs physical application and hardware
acceptance.** See [the review and acceptance plan](docs/DES/DAILY-DRIVER.md).
For isolated evaluation inside an existing Wayland session, follow
[the session runbook](docs/RUN/SESSION.md#isolated-evaluation-inside-sway).
`python3 scripts/hikaru-preflight.py --profile build` checks prerequisites only.
The current tree adds named `exec` bindings, spatial focus and movement,
resize mode, layer shell, a lock-gated SHM screencopy global, output-power
control, and a logind adapter that publishes `LockedHint` only after Core
LOCKED. Stasis is the idle manager. `hyprland-lock-notify-v1` is not advertised.
Supported infrastructure is wlroots `>=0.20.2,<0.21` (`wlroots-0.20` pkg-config).
The default layout is adaptive grid with paged overflow. The default border is
0. xdg-decoration requests server-side mode and Hikaru draws no titlebar.
Floating size is an outer box and is not replaced by client content commits.
On this host, official wlroots 0.20.2 was used from a private prefix. Clang 18
debug with `-Dxwayland=disabled -Dwarning_level=3 -Dwerror=true` passed 28/28
after the grid and geometry changes. Clang 18 debug with
`-Dxwayland=enabled -Dwarning_level=3 -Dwerror=true` passed 31/31, including
xeyes, xterm, and the XWayland clipboard bridge. GCC 13.3 ASan/UBSan
(`-Db_sanitize=address,undefined -Db_lundef=false -Dxwayland=enabled
-Dwarning_level=3 -Dwerror=true`) passed 31/31 with
`LSAN_OPTIONS=detect_leaks=0`. GCC release and `-fanalyzer` were not rerun.
GitHub Actions has not been observed on this commit yet. The default
wallpaper is `data/wallpapers/hikaru-main.png`, installed under the
configured datadir. A personal wallpaper file still overrides it. See the
gate ledger.

Labels for this slice: IMPLEMENTED, AUTOMATED TESTED, PHYSICAL VALIDATION
REQUIRED. Not daily-driver certified.

The existing C Core now has an installable `hikaru` runtime using wlroots 0.20
and a `hikaructl` control client. The runtime creates a Wayland display, backend,
renderer, seat, xdg-shell, data devices, and additional application protocols,
accepts client connections, routes keyboard/pointer/touch input through Core
actions, derives sheet layout, relays text-input to an external input method,
and shuts down on SIGINT/SIGTERM. Output configuration uses Core transactions,
packed or explicit layout, and `zwlr_output_manager_v1`. Session locking uses
`ext-session-lock-v1`. An optional XWayland adapter is compiled when wlroots
provides it; native Wayland does not depend on the `Xwayland` binary.

**This is not yet a certified daily-driver session.** Headless protocol tests
(including idle-inhibit, shortcut-inhibit `active`, xdg-activation focus,
text-input/IME pairing, IME lock deactivate, clipboard, primary-selection,
pointer drag-and-drop transfer, layer-shell configure, and lock-gated SHM
screencopy), Core model tests, session diagnostics (`hikaructl` content-type,
minimize, idle frames, security-context filter, two-window Core actions),
mousepad/xfce4-terminal Wayland map/teardown, and earlier xeyes/xterm and
weston map/teardown evidence exist.
Ghostty, Firefox, wmenu, fuzzel, physical outputs, lid close, suspend/resume,
and battery measurements are not claimed by this tree. Do not treat an
unvalidated lock path as a security audit.

The evidence-based completion status is tracked in [docs/STATUS/GATES.md](docs/STATUS/GATES.md), with the initial architecture and dependency baseline in [docs/ARC/BASELINE.md](docs/ARC/BASELINE.md).

## Build

Arch Linux is the supported host. Install the versioned wlroots 0.20 development
package. Do not substitute Ubuntu `libwlroots-dev` (0.17) or an unversioned
`wlroots.pc`.

```bash
sudo pacman -S --needed base-devel meson ninja pkgconf python \
    wayland wlroots0.20 pixman libxkbcommon libinput wayland-protocols
pkg-config --modversion wlroots-0.20
```

The runtime requires wlroots `>=0.20.2,<0.21` and Wayland `>=1.24`.
XWayland is a Meson feature (`-Dxwayland=auto|enabled|disabled`, default auto).
Native Wayland builds with `-Dxwayland=disabled`. Optional X11 tests also need
`xorg-xwayland`, `xorg-xeyes`, `xterm`, `xclip`, `libxcb`, and `xcb-util-wm`.

```bash
meson setup build/wlroots020 --buildtype=debug \
    -Dxwayland=disabled -Dwarning_level=3 -Dwerror=true
meson compile -C build/wlroots020
meson test -C build/wlroots020 --print-errorlogs
```

## Runtime Check

Run without display hardware using wlroots' headless backend and Pixman:

```bash
runtime_dir=$(mktemp -d)
chmod 700 "$runtime_dir"
XDG_RUNTIME_DIR="$runtime_dir" WLR_BACKENDS=headless WLR_HEADLESS_OUTPUTS=2 WLR_RENDERER=pixman build/src/hikaru
rmdir "$runtime_dir"
```

The process prints `WAYLAND_DISPLAY=...` when ready. Stop it with Ctrl+C.
`hikaructl` talks to `$XDG_RUNTIME_DIR/hikaru-$WAYLAND_DISPLAY.sock` (mode 0600).
Inspect with `hikaructl views` / `focus` / `clients` / `outputs`. Mutate with
`hikaructl action sheet 2`, `hikaructl action move-output-next`, and
`hikaructl output-disable ID`. Use `WLR_HEADLESS_OUTPUTS=0` to check operation
with no outputs.

Default terminal launch (Super+Return) looks up `ghostty` on PATH. That command
is configuration data, not a compositor API.

## Configuration

Data-only file. Search order: `HIKARU_CONFIG`, `$XDG_CONFIG_HOME/hikaru/hikaru.conf`,
`~/.config/hikaru/hikaru.conf`, `/etc/hikaru/hikaru.conf`, then compiled defaults.
Reload validates and stages Core changes before publication; rejected candidates
leave the live session unchanged. XKB layout/variant/options require restarting
the session; repeat settings remain reloadable without resetting held keys.
Files must be regular, NUL-free and at most 64 KiB. See
[reload semantics](docs/TDR/RUNTIME.md#reload-transaction-gap).
A present invalid file is not skipped for `/etc` or compiled defaults. Commands must be unqualified names.

A sample file is installed as `/etc/hikaru/hikaru.conf`. It sets the daily
bindings, Catppuccin colors, gaps, `xkb-layout eu`, `locker hikaru-lock`, and
`autostart hikaru-autostart`. `stasis.rune` installs beside it. A Wayland
session file is installed as `hikaru.desktop`.
`hikaru-screenshot`, `hikaru-autostart`, `hikaru-lock`, and `hikaru-suspend`
install as executables. See [the session runbook](docs/RUN/SESSION.md).

## Validation Builds

```bash
meson setup build/release . --buildtype=release -Db_ndebug=true -Dwarning_level=3 -Dwerror=true
meson test -C build/release --print-errorlogs
meson setup build/sanitize . --buildtype=debug -Db_sanitize=address,undefined -Db_lundef=false -Dwarning_level=3 -Dwerror=true
meson test -C build/sanitize --print-errorlogs
meson setup build/analyze . --buildtype=debug -Dc_args=-fanalyzer -Dwarning_level=3 -Dwerror=true
meson compile -C build/analyze
meson install -C build --destdir "$PWD/build/stage"
build/stage/usr/local/bin/hikaru --version
build/stage/usr/local/bin/hikaructl --version
env -u LD_LIBRARY_PATH build/tests/test_runtime "$PWD/build/stage/usr/local/bin/hikaru"
```

Assertions remain enabled in tests even for release builds. Sanitizers cover
project code; distribution wlroots/Wayland libraries are not instrumented.
On toolchains where Clang's sanitizer runtime is incomplete, use `CC=gcc`.
`b_lundef=false` is required for sanitizer linking with some Clang/GCC setups.
No Ghostty, Firefox, physical output, suspend/resume, or battery result is claimed
unless a gate ledger records a specific run.

Output policy, ownership, and current limitations are documented in the
[runtime decision](docs/ADR/0001-RUNTIME-FOUNDATION.md). Protocol exposure is
tracked in the [protocol matrix](docs/DES/PROTOCOLS.md).
