# Operations

Date: 2026-09-14

## Build

See [README.md](../../README.md). Development matrix:

```bash
meson setup build --buildtype=debug
meson compile -C build
meson test -C build --print-errorlogs
```

Release, sanitizer, and analyzer commands are in the README. Use `CC=gcc` for
ASan/UBSan when the Clang sanitizer runtime is incomplete. `b_lundef=false` is
required for sanitizer linking on some toolchains.

## Install

Meson installs `hikaru`, `hikaructl`, `hikaru.desktop` under
`$datadir/wayland-sessions`, and `/etc/hikaru/hikaru.conf`. Distribution
packaging beyond Meson is not provided.

## Session

A display manager or `exec hikaru` from a tty can start the compositor. The
process prints `WAYLAND_DISPLAY=...` when ready. Default terminal launch
(`Super+Return`) looks up `ghostty` on PATH as configuration data.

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
         clients|surfaces|input|renderer|damage|security|lock|reload
         output-disable ID|output-enable ID
         action ACTION [ARG]
```

`lock` starts the configured locker process. `reload` reapplies a valid
configuration file before the reply (`OK reload-applied`). A present invalid
file is rejected (`ERR reload-rejected`) and keeps the running session.
`action` mutates Core through the same action types as key bindings (sheets,
workspaces, marks, groups, layout, focus, fullscreen, minimize, and so on).
It does not run a shell. `action terminal` launches the configured terminal
name; `action stop` terminates the session. `output-disable ID` and
`output-enable ID` toggle a Core output through the same transaction path as
wlr-output-management apply. `input` includes `shortcut_inhibit=` when the
focused surface has an active keyboard-shortcuts inhibitor, `ime=` when
an input-method-v2 client is bound, and `ime_grab=` when that IM holds a
keyboard grab. `security` reports `xwayland=` (`disabled`, `unavailable`,
`starting`, or `ready`). hikaructl exits 1
when the compositor replies `ERR`.

## Failure

- SIGINT/SIGTERM stop the session after client teardown.
- Renderer or backend loss terminates the process; GPU recovery is not
  implemented.
- Lock-client death while LOCKED keeps the session locked with contents hidden.
- Missing `Xwayland` is non-fatal for native Wayland clients. Inherited
  `DISPLAY` is cleared; XWayland publishes its reserved display when created.

## Logs

Diagnostics go to stderr. They include lifecycle, seat device counts, output
add/remove, and lock phase changes. They must not include clipboard or buffer
contents.
