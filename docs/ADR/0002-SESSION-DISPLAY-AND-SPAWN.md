# Session DISPLAY Isolation and Process Spawn

Date: 2026-09-14
Status: Accepted for the current implementation, not a release certification.

## Context

Hikaru may start nested under an existing X11 session. An inherited `DISPLAY`
then leaks to `posix_spawn`'d terminals/lockers and to GTK clients that prefer
X11, so they attach to the parent X server instead of this Wayland session.

wlroots 0.20 XWayland uses lazy start: the X11 listen socket exists at
`wlr_xwayland_create`, and the `Xwayland` process starts on the first client
connection. The `ready` signal is therefore not a prerequisite for publishing
`$DISPLAY`.

A compositor-wide `waitpid(-1)` SIGCHLD handler reaped wlroots' intermediate
XWayland fork before `xserver_handle_ready` could wait on that pid
(`waitpid for Xwayland fork failed: No child processes`).

## Decision

- Unset inherited `DISPLAY` at session start and whenever XWayland is
  unavailable or destroyed.
- After a successful `wlr_xwayland_create`, set `DISPLAY` to the reserved
  server display name immediately so the first X11 client can connect and
  trigger lazy start. Log `Hikaru: XWayland DISPLAY=`. Log
  `Hikaru: XWayland ready on DISPLAY=` when the ready signal fires.
- Keep XWayland lazy. Native Wayland does not depend on the `Xwayland` binary.
- Do not install a SIGCHLD `waitpid(-1)` reaper. Compositor-owned children
  are recorded and reaped by that PID. The earlier double-fork helper was
  removed; current launch rules are in
  [external launch and controlled capture](0004-EXTERNAL-LAUNCH-AND-CONTROLLED-CAPTURE.md).
- `hikaructl security` reports `xwayland=disabled|unavailable|starting|ready`.

## Consequences

- GTK Wayland clients started without `DISPLAY` cannot fall back to a parent
  X server.
- X11 clients started from hikaru inherit the XWayland display once it is
  reserved.
- Distribution wlroots/libxcb may leak on XWayland teardown; sanitizer X11
  tests disable LSAN for that path only.
