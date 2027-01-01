# Session Policies: Focus, Serial, Rules, Accel, Inhibit

Date: 2026-09-27
Status: Accepted for the current implementation, not a hardware certification.

## Context

Sway, niri, and KWin keep a few session policies that Hikaru still treated as
unconditional. A new toplevel always took the keyboard. Output profiles matched
only the connector name. Placement was manual. Pointer acceleration was the
libinput default. Shortcut inhibitors were always activated.

Those are Core or typed-configuration policies. They are not a panel, a portal,
a plugin language, or a title matcher.

## Decision

- A mapped toplevel takes keyboard focus only when the seat has no focused
  view, the view's parent is the focused view, or the client consumed a launch
  credit. Otherwise the view is urgent and the keyboard stays. A dialog whose
  parent is attached after map follows the same parent rule. Credits are a
  counter of at most eight, incremented by `terminal` and by a successful
  `exec`, and spent by the next client that connects. The credit is consumed
  on that client's first eligible map. A splash can spend it. A failed spawn
  can still credit the next client. Map while locked does not spend the credit
  and does not focus.
- An `xdg-activation` token whose seat is this seat still focuses the view.
  A token with a NULL seat sets urgent and does not move focus. A token for
  another seat is ignored. Lock other than NORMAL still refuses activation.
- `output NAME serial TOKEN` matches the backend EDID serial before the
  connector name. A serial-specific profile does not apply to a different
  panel on that connector. Otherwise the empty-serial connector profile
  applies, then `*`. Scale stays explicit. Make and model are not matched.
  A serial of 64 characters or more fails parse. The backend string is stored
  truncated to 63 characters.
- `window-rule APP_ID` may set a workspace name, a 1-based sheet, and
  `tiled` or `floating`. The last line for an `app_id` replaces that rule.
  An unknown workspace name rejects the whole file. The rule runs when
  `app_id` changes, including after map. The same `app_id` does not reapply.
  An unfocused view is placed without moving the keyboard. A focused view
  follows. Fullscreen and maximize are left alone. A tiled rule does not
  retile a child view. Reload copies rules for later `app_id` changes and
  does not reapply them to existing views.
- `pointer-accel` is optional, from -1 to 1 inclusive. `pointer-accel-profile`
  is `adaptive` or `flat`. Either key is applied to every libinput pointer
  that supports acceleration, including mice. Omitted keys leave the device
  default. There is no per-device block.
- `shortcuts-inhibit` is `on`, `fullscreen`, or `off`. The default is `on`,
  so an inhibitor on the focused surface still receives `active`. `fullscreen`
  activates only while that view is fullscreen. `off` leaves inhibitors
  inactive. Reconciliation activates or deactivates each live inhibitor.

## Amendment: launch tokens (2026-10-03)

The credit follows a new Wayland connection. A program that opens its window
on a connection that already exists never spends it: an X11 program behind
the running Xwayland, and single-instance programs (Ghostty, Firefox) whose
second launch asks the running process for a window. Their window stayed
urgent, and the unspent credit went to whichever client connected next.

- `terminal`, `exec`, and `hikaructl action terminal` also mint an
  `xdg-activation` token on this seat and give it to the child as
  `XDG_ACTIVATION_TOKEN` and `DESKTOP_STARTUP_ID`. GTK, Qt, Firefox, and foot
  forward that token to the instance that opens the window, which activates
  it. wlroots expires an unused token.
- No token is minted while the lock is not NORMAL.
- Autostart and the locker get no token. Every child, launched or not, has an
  inherited `XDG_ACTIVATION_TOKEN` or `DESKTOP_STARTUP_ID` removed, so a token
  handed to the compositor never reaches its children.
- X11 programs do not read the token. They stay urgent unless they are the
  first window or a dialog of the focused view.

## Amendment: wl-copy and wl-paste (2026-12-30)

Hikaru has no data-control protocol, so the programs of wl-clipboard open a
window of one pixel and wait until it has the keyboard: only that client may
copy or paste. Under the rule above it never got it. `wl-copy` and `wl-paste`
hung, and Neovim with them, which uses both for its `+` register.

- A window whose `app_id` is `io.github.bugaevc.wl-clipboard` takes the
  keyboard when it opens, floats, and gives the keyboard back when it closes.
  The other windows do not move for it, and a fullscreen window stays.
- Any program can use this name. On this system that only makes it easier to
  do what it can do anyway. From a jail, such a window takes the keyboard only
  while a window of the same jail has it ([ADR 0031](0031-WINDOWS-FROM-JAILS.md)).
- One that comes too early, from a jail that the user has just left or behind the
  lock, waits. It has its turn when the user is back in a window that it may take
  the keyboard from, once: one that never closes keeps nobody out.
- It does not count as the window before for `focus-back`.
- Rejected: `ext-data-control-v1`. It would let every program read the
  clipboard at any time, without the keyboard, and wlroots' implementation
  shows it whatever the seat has, which now may be the clipboard of a jail
  ([ADR 0032](0032-A-CLIPBOARD-FOR-EACH-JAIL.md)). Rejected as well: a
  `focus` word for `window-rule`; nobody has asked for more than this one.

## Non-goals

No portal, no per-device input language, no title match, no automatic DPI,
no gamma control, no scratchpad context, no focus border change, and no
sway command language. Compiled `border` stays 0. The daily sample sets `border 2`.

## Consequences

- Headless Core and configuration tests cover map focus, launch credit,
  dialog focus, window rules, serial lookup, and the inhibit helper. They
  do not drive a panel or a libinput device. `src/hikaru_input.c` is not
  compiled by those tests.
- The protocol client no longer expects a NULL-seat token to move
  `XDG_TOPLEVEL_STATE_ACTIVATED`. That client was updated and was not run
  in this environment. A seat-matched token still needs a keyboard serial,
  which the headless client does not have.
- Gate 5, Gate 7, Gate 8, and Gate 17 stay IN PROGRESS. This is not a
  daily-driver certification.
