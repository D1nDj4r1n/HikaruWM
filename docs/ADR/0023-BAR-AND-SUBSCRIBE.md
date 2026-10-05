# A bar through waybar, fed by a change stream on the control socket

Date: 2026-10-04
Status: Accepted for `hikaructl subscribe`. The waybar part is superseded by
[ADR 0024](0024-HIKARU-BAR.md): Hikaru now ships its own bar, `hikaru-bar`.

## Context

The owner asked for a bar for FreeBSD "like waybar": workspaces and sheets
at a glance, whether the scratchpad is in use, date and time, the IP address
and connection, ZFS status, and the focused window in the middle; no control
buttons.

Constraints:

- `AGENTS.md`: Hikaru is not a desktop environment and gets no taskbar or
  widgets; battery first, no timers or frames without a reason; IPC never
  executes commands.
- The control socket answered one request per connection. A bar that shows
  the focused window and the sheet would have had to ask every second or so:
  a wakeup a second in the bar and in Hikaru, idle or not.
- A title change made no Core change flag, so nothing downstream learned of
  it.

Facts checked:

- waybar 0.15.0 is in FreeBSD ports (`x11/waybar`, `devel/dbus` in its
  default options), Void (`Waybar`), and Debian/Ubuntu (`waybar`, 0.9.24 in
  Ubuntu 24.04). Its `custom` module runs a script that loops by itself when
  no `interval` is set (`waybar-custom(5)`, 0.15.0 and 0.9.24), takes
  `return-type: json` (`text`, `tooltip`, `class`), and renders Pango markup.
- waybar 0.9.24 stops at start without a D-Bus session bus ("Cannot
  autolaunch D-Bus without X11 $DISPLAY"), seen here. A FreeBSD Hikaru session
  has none unless the user starts one. `dbus-run-session` is part of
  `devel/dbus`.
- FreeBSD formats used, from the sources: `route -n get default` prints
  `  interface: NAME` and `    gateway: ADDR` (sbin/route/route.c);
  `ifconfig` prints `\tinet ADDR`, `\tstatus: VALUE` (ifmedia.c), and
  `\tssid NAME channel ...` (ifieee80211.c); `zpool list -H -o
  name,health,capacity` and `zpool status -x` ("all pools are healthy").

## Decision

- **`subscribe` on the control socket.** The reply is `OK subscribed`; the
  connection then stays open and receives `changed` once per event loop pass
  in which Core state changed (`hikaru_ipc_notify`, an idle source). It
  carries no state: a subscriber asks with the ordinary inspection commands,
  under the same same-user check. At most 8 of the 16 connections subscribe.
  A subscriber has no lifetime bound and no read interest (its side is
  already shut by the EOF framing); a full socket keeps the pending line, a
  line cut short is finished before another starts, and a gone peer is
  dropped on hangup or on the next write. `hikaructl subscribe` prints each
  line as it comes.
- The shell emits a new `published` signal for every reconciled change, and
  title and app_id changes now set `HIKARU_CHANGE_TITLE` and are reconciled
  (published only; nothing is laid out). Output changes notify too.
- **The bar is waybar.** Hikaru ships data and a read-only script, as for
  mako and wmenu: `data/waybar/config.jsonc` and `style.css` (installed under
  `share/hikaru/waybar`) and `hikaru-bar` (installed in `bin/`). Its modules:
  `desk` (workspaces; the shown workspace's sheets as filled, used, and empty
  dots; workspaces on other outputs; hidden and shown scratchpad windows; the
  input mode), `title` (focused window with an app icon and a floating,
  maximized, or fullscreen badge), `net` (default route interface, IPv4
  address, Wi-Fi SSID, gateway; FreeBSD `route`/`ifconfig`, Linux `ip`/`iw`),
  `zfs` (pool health and fill; hidden without `zpool`), and waybar's clock.
  No buttons: nothing in the bar changes state.
- `desk` and `title` follow `hikaructl subscribe` and print a line only when
  it differs from the last, so waybar redraws only for a visible change.
  `net` runs every 15 s, `zfs` every 60 s, the clock every 60 s. The style
  uses transitions on change and no endless animation.
- `hikaru-bar run` starts waybar with the user's `~/.config/waybar/config`
  when there is one, else Hikaru's files, inside `dbus-run-session` when no
  session bus is set. `hikaru-autostart` runs it when waybar is installed and
  not running. `hikaru-theme waybar` copies the files for editing. waybar is
  in the session package lists.

## Alternatives rejected

- Polling `hikaructl` from waybar every second: constant wakeups in an idle
  session.
- Sending state in the stream (JSON events): a second schema to keep in step
  with the inspection replies, and a larger surface for a malformed peer.
- A bar inside Hikaru, or a Hikaru bar client: a taskbar in all but name,
  against the product scope; waybar already draws layer-shell bars.
- `ext-workspace-v1` for waybar's built-in workspace module: Hikaru's sheets
  and scratchpad have no place in it, and the protocol is not implemented.

## Consequences

- `tests/test_ipc_transport.c` covers the subscription (no lifetime bound,
  coalescing, short writes completing a line, the subscriber limit, gone
  peers, finishing with a pending notification); `tests/test_ipc.c` the
  command; `tests/test_bar_helper.sh` the modules' JSON with stubbed FreeBSD
  and Linux tools and ZFS states, repeat suppression, and `desk` following a
  real headless Hikaru; `tests/test_session_helpers.sh` the autostart and
  `run` paths.
- Seen by hand: waybar 0.9.24 under headless Hikaru with these files, its
  exclusive zone moving windows below it, and `desk`/`title` updating on a
  float toggle. That waybar also logs `basic_string::_M_create` at start with
  any of the modules alone, and keeps running.
- Not validated: waybar 0.15.0 on FreeBSD, real Wi-Fi and ZFS pools
  (RUN/HARDWARE.md).
