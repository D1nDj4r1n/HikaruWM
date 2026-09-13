# Hikaru

Hikaru is a Linux Wayland compositor in development, targeting a minimal,
keyboard-first workflow with Ghostty, Neovim, and Firefox. Ghostty is the primary
terminal compatibility target, not a dependency or a special protocol client.

## Current status

The existing C core now has an installable `hikaru` runtime using wlroots 0.17.
It creates a Wayland display, backend, renderer, surface globals, and seat, accepts
client connections, and shuts down on SIGINT/SIGTERM. A single output adapter
connects Core-owned configuration transactions to wlroots, publishes outputs,
handles output removal and backend resize requests, and renders a background
through the scene damage path. Tests cover stable identities, focus repair,
mode/refresh changes, transforms, fractional output geometry, and reconnects.

**This is not yet a usable desktop session.** There is no xdg-shell window
management, application presentation, input routing, clipboard, or session lock.
Do not use it as your login session or rely on it to protect screen contents.

The evidence-based completion status is tracked in [docs/STATUS/GATES.md](docs/STATUS/GATES.md), with the initial architecture and dependency baseline in [docs/ARC/BASELINE.md](docs/ARC/BASELINE.md).

## Build

On Ubuntu 24.04, install the development packages (requires administrator access):

```bash
sudo apt-get update
sudo apt-get install build-essential pkg-config libwayland-dev libwlroots-dev libpixman-1-dev wayland-protocols
```

The runtime currently requires wlroots `>=0.17,<0.18` and Wayland `>=1.22`.
Later wlroots versions require an explicit adapter update, not just a version bump.

```bash
python3 -m pip install --user meson ninja
export PATH="$HOME/.local/bin:$PATH"
meson setup build --buildtype=debug
meson compile -C build
meson test -C build --print-errorlogs
```

## Runtime Check

Run without display hardware using wlroots' headless backend and Pixman:

```bash
runtime_dir=$(mktemp -d)
XDG_RUNTIME_DIR="$runtime_dir" WLR_BACKENDS=headless WLR_HEADLESS_OUTPUTS=2 WLR_RENDERER=pixman build/src/hikaru
rmdir "$runtime_dir"
```

The process prints `WAYLAND_DISPLAY=...` when ready. Stop it with Ctrl+C.
This runs two offscreen outputs, not application windows or a visible desktop.
Use `WLR_HEADLESS_OUTPUTS=0` to check operation with no outputs. The test suite
performs client discovery, pixel readback, shutdown, and dynamic output checks
automatically, without a physical GPU or monitor.

## Validation Builds

```bash
meson setup build/release . --buildtype=release -Db_ndebug=true -Dwarning_level=3 -Dwerror=true
meson test -C build/release --print-errorlogs
meson setup build/sanitize . --buildtype=debug -Db_sanitize=address,undefined -Dwarning_level=3 -Dwerror=true
meson test -C build/sanitize --print-errorlogs
meson setup build/analyze . --buildtype=debug -Dc_args=-fanalyzer -Dwarning_level=3 -Dwerror=true
meson compile -C build/analyze
meson install -C build --destdir "$PWD/build/stage"
build/stage/usr/local/bin/hikaru --version
env -u LD_LIBRARY_PATH build/tests/test_runtime "$PWD/build/stage/usr/local/bin/hikaru"
```

Assertions remain enabled in tests even for release builds. Sanitizers cover
project code; distribution wlroots/Wayland libraries are not instrumented.
No Ghostty, Firefox, physical output, suspend/resume, or battery result is claimed.

Output policy, ownership, and current limitations are documented in the
[runtime decision](docs/ADR/0001-RUNTIME-FOUNDATION.md). Protocol exposure is
tracked in the [protocol matrix](docs/DES/PROTOCOLS.md). The five tests currently
pass in debug, release, and ASan/UBSan builds; this is evidence for those tested
paths, not a daily-driver certification.