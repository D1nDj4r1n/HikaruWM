# A clipboard for each jail

Date: 2026-12-30
Status: Accepted for the current implementation, not a release certification.
Extends: windows from jails ([ADR 0031](0031-WINDOWS-FROM-JAILS.md)) and X11
selections ([ADR 0003](0003-XWAYLAND-SELECTION-BRIDGE.md)).

## Context

A window from a jail had a frame of its own, and the same clipboard as
everybody. Wayland offers what was copied last to whichever program has the
keyboard, and that program reads it when it likes; no paste is needed. So one
click into a window of the jail gave it the password that was copied on the
host a minute before.

The other direction is no better. What a jail copies can be pasted on the
host in good faith, and it need not be what its window showed: a command with
a line break at its end, for one.

## Decision

### One for each place

- This system and each jail have a clipboard and a primary selection (what is
  marked, for the middle button) of their own. A window is offered what was
  copied in its own place, and nothing says that there is more elsewhere.
- The place is the name that Hikaru gives the client when it connects
  (ADR 0031), so windows with the same name share. X11 programs are part of this
  system.
- What is dragged stays in its place, too. Over a window of another place the
  pointer is as over the wallpaper.
- Who has no jails sees no difference.

### Two keys carry a text

- **Super+Ctrl+C** (`clipboard-take`) takes the text from the clipboard of the
  window in focus. **Super+Ctrl+V** (`clipboard-give`) puts it into the
  clipboard of the window in focus then. Copying before and pasting after are
  the usual Ctrl+C and Ctrl+V. Qubes OS does it the same way.
- Hikaru reads the text at the first key. What the program copies afterwards is
  not in it.
- It can be given once. Another take replaces it, also one that finds nothing.
  A locked session forgets it.
- Only text: UTF-8, up to 1 MiB, or nothing at all; it is never cut. Control
  characters go, all but tab and newline: a terminal would obey them, and one
  sequence of them ends a protected ("bracketed") paste.
- hikaru-bar shows a text on its way, with the jail it is from and its length.
  The length should be that of what you copied.
- Only the keys do this. The control socket refuses both actions. The log says
  from where to where, and not what or how long.

## How

wlroots has one clipboard, that of the seat, and ends what it holds when it
gets something else. The seat therefore gets a stand-in for the program's own
offer, and always one from the place where the keyboard is.
`hikaru_shell_enter_keyboard` is the only way to give the keyboard to a surface:
it empties the seat, moves the keyboard, and fills the seat for the new place.
Neither side sees an offer of the other in between, and all old offers are void.
The second part matters. wlroots answers an old offer of the primary selection
with whatever is marked at that moment.

The offer of an X11 program cannot have a stand-in: wlroots would take it for a
native one and take the clipboard away from that program. It ends when it leaves
the seat. Hikaru asks for its text just before and offers that later.

Hikaru has a text itself in two cases, then, a carried one and that of an X11
program. `src/hikaru_text.c` reads and writes it without waiting: 3 seconds for
an answer, at most 16 slow readers for each text, and only into pipes and
sockets. Memory with a text in it is overwritten before it is freed.

## Alternatives

- **One key that brings what was copied last somewhere else.** Shorter, but with
  two jails nobody knows which "somewhere" it is: a program with the keyboard
  can put something into its clipboard at any moment.
- **A question before each paste.** Hikaru has no dialogs, and one that comes
  every time is answered without reading.
- **No clipboard at all for jails.** Then Ctrl+C does nothing in their windows,
  and people mount a shared directory instead.
- **Clear the clipboard after some seconds.** Loses what you copied for later,
  and helps only against slow programs.
- **Protocol objects of our own for jails,** in place of stand-ins. wlroots would
  not notice them, but drag and drop would have to be written a second time.
- **`ext-data-control-v1`** for tools and clipboard managers: see
  [ADR 0010](0010-SESSION-POLICIES.md#amendment-wl-copy-and-wl-paste-2026-12-30).

## Consequences

- **What you give to a jail, the jail has.** Any of its programs that gets the
  keyboard can read it from then on, pasted or not, until something else is
  copied there.
- **What you take out of a jail is the word of the jail.** The control characters
  are gone; the lines are not. Look at a command before you press Return.
- Pictures, files, and formatted text do not cross. Use a directory for those.
- What an X11 program copied survives a visit to a window from a jail as plain
  text. A picture does not.
- Two jails without a name that Hikaru knows are both `unknown`, and share.
- A program outside jails is not held off. It can take the keyboard as `wl-paste`
  does, and read the clipboard of this system.
- A viewer for a guest has the clipboard of the guest only if it was started
  through the socket of the guest. Started like any other program, it may pass
  the clipboard of this system on to the guest.
- With your own `bind` lines the two keys are missing until you add them.
  `hikaru --check` says so when there is a `jail` line.

Tested by `tests/test_clipboard.c` (compositor and clients in one process, also
programs that keep old offers, ask for the seat late, or give it up during a
drag), `tests/test_x11_places.c` with real X11 programs, `tests/test_text.c`,
and in the CI session on FreeBSD with one Firefox on the host and one in a jail
(`.github/ci/freebsd-seat.sh`).
