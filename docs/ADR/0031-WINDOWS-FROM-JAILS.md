# Windows from jails

Date: 2026-12-30
Status: Accepted for the current implementation, not a release certification.
Extends: the FreeBSD host of [ADR 0027](0027-FREEBSD-HOST.md) and the capture
policy of [ADR 0030](0030-WHO-MAY-COPY-THE-SCREEN.md).

## Context

Hikaru runs on a host that keeps risky things in jails and guests. Their
programs have windows, too, on the same screen, and two things were missing.

- **Nothing showed where a window is from.** A login page looks the same from
  the jail for the bank and from the jail for everything else.
- **A jail got all or nothing.** Whoever has the session's Wayland socket is a
  program of yours: it may draw over everything, take the lock of an open
  session and show a false lock screen, watch keys as an input method, and
  change the outputs. The guide could only say not to share it.

## Decision

### A frame

- `jail NAME #rrggbb` in `hikaru.conf` names a jail, a guest, or a container, up
  to 16. Its windows have a frame of 4 pixels in that color, inside the
  ordinary border: tiled, floating, maximized, fullscreen.
- **The frame is a hint for the person in front of the screen and not a trust
  boundary.** The jail is the boundary. Hikaru decides nothing by the color,
  and the code says so where it draws it.
- Hikaru draws the frame, and what the program draws stays inside: the window
  is always cut to its content, floating or not. A menu has a frame of its own
  and is cut to where that is in sight all around. A cursor may be 128 pixels
  large and has to be at the pointer; otherwise the ordinary one is shown. A
  drag has no picture.
- A client from a jail without a line in the configuration has the red that
  means "look here", under the name `unknown` if nobody knows it.
- hikaru-bar shows the name before the title of the window in focus. `views`
  and `clients` in `hikaructl` have it, `jails` lists the jails.

### A socket for each jail

- Hikaru listens for each jail on a socket of its own,
  `~/.local/state/hikaru/jails/NAME/wayland-0`. It is alone in its directory,
  and that directory is what the jail gets, read-only: neither the session's
  own socket nor the control socket comes with it.
- The place stays the same across logins. Jails start with the machine, and
  the runtime directory comes and goes with the login (pam_xdg).
- Every user in the jail may connect, so that programs there need not run with
  your uid. On the host nobody else gets that far: the directory above has
  mode 700, and Hikaru opens no socket when it has not.
- Hikaru trusts nothing it finds in the directory. It removes what is called
  `wayland-0` and makes it anew, follows no link, and refuses a directory that
  others can write to.
- One session has the sockets at a time. A reload opens and closes them;
  clients that are connected stay.
- **A client from a jail sees a list of protocols and nothing else:** windows,
  menus, input while in focus, a clipboard, pictures, scaling, idle
  inhibition. Not on it are layer-shell, the session lock, screencopy, input
  methods, output management and power, gamma, shortcut inhibition, and idle
  notification. What Hikaru offers in the future is hidden until somebody puts
  it on the list, and a test fails until then.

### Who is from where

- When a client connects, the kernel says whether its process is in a jail,
  and in which (`kern.proc.pid`, `jail_get`; FreeBSD). That counts first, on any
  socket: a program in a jail that was given the session's own socket has the
  frame and the short list as well.
- With `security.bsd.see_jail_proc=0`, which the installer offers, the kernel
  does not show such a process at all. Then the socket it came through names
  the jail, and on the session's own socket it is `unknown`.
- Elsewhere the socket alone decides. On Linux a process of another pid
  namespace that the kernel cannot name is `unknown`, too.
- The control socket refuses every process that is not shown to run where
  Hikaru runs, also with the right uid.

### What it cannot take

- **The focus.** A window from a jail gets it when the user gives it, or when
  no window has it. Fullscreen, maximize, and activation, which take it along,
  only work from a window of the same jail; otherwise the window is marked.
  None of them works behind a lock. A program that connects just after a key
  started another one does not get that one's focus.
- **The tables.** Clients of jails together may fill half of the clients (64),
  surfaces (512), and windows (64). The last 4 clients and 32 surfaces are for
  the locker alone, so whatever others open, the session can be unlocked.
- **The screen.** No jail copies it, not even with `capture any`.

## Alternatives

- **`security-context-v1`**, as Flatpak uses it: a program creates a socket and
  hands it to Hikaru with a name. That is the standard way and works, but it
  is one more program for each jail, started in each session before the jail
  can open a window, and the name is that program's word. Hikaru still offers
  the protocol, and hides the dangerous globals from such clients.
- **Hide a few protocols instead of showing a few.** The filter for sandboxed
  clients does that. A list of what is allowed fails to the safe side when a
  new protocol comes.
- **A compositor in a window for each jail** (cage, sway). The strictest, and
  possible through the jail's socket. All windows of the jail are then in one.
- **Mount the socket itself.** `mount_nullfs` can, but each session makes a new
  socket, and the mount would keep the old one.
- **Refuse clients of unknown jails.** Nobody would see why nothing opens. A red
  frame says it.
- **A color made from the name.** Needs no configuration, and makes a jail that
  nobody meant to have windows look like any other.
- **The name in the title.** The title is the program's own word, and cut off
  first.

## Consequences

A window in a jail still can:

- ~~read the clipboard while it has the focus,~~ until
  [ADR 0032](0032-A-CLIPBOARD-FOR-EACH-JAIL.md) of the same day: each jail has a
  clipboard of its own now, and what is dragged stays in its place;
- see your monitors with model and serial number, in the names of the outputs;
- hold off the lock of an idle session while it is in sight, up to
  `idle-lock-limit`;
- ask for attention, and make Hikaru slow. Only counts are limited, not
  memory, open files, or time;
- find a mistake in Hikaru, wlroots, or Mesa. What a client says is parsed by
  the compositor, with your rights. **For a jail that is meant to hold somebody
  hostile, this socket is the widest opening in it.** Give it to jails that
  need windows, and to no others. A GPU device in the jail opens the kernel's
  driver as well.

X11 programs all come through one Xwayland and cannot be told apart. Do not
share the X11 socket (`/tmp/.X11-unix`) with a jail.

A fullscreen window with a frame is never scanned out directly.

Tested by `tests/test_jail.c` (every way out of the frame that we could think
of, compositor and clients in one process), `tests/test_jail_session.sh`, and in
the CI session on FreeBSD with real jails, foot, Firefox, grim, and waylock
(`.github/ci/freebsd-seat.sh`). For a bhyve guest the program on the host that
shows it is started through a socket of its name; that was tested with foot,
without a guest behind it.
