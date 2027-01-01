# Hikaru on a FreeBSD host with jails

Date: 2026-12-27
Status: Accepted for the current implementation, not a hardware certification.
Amends: the sleep hook in [ADR 0017](0017-FREEBSD.md).

## Context

A FreeBSD workstation often does more than show windows: it has jails, more
than one user, encrypted disks, and the hardening options of the installer.
Hikaru runs on the host of such a machine. ADR 0017 made the tree build and
run on FreeBSD; its helpers still assumed one user and no jails, and one of
them never worked. Read against the FreeBSD sources of 14.3, 15.0, and main:

- **The process list is not ours alone.** `pgrep` on the host also finds the
  processes of its jails, and those of other users. `hikaru-lock` took
  anything called `waylock` for this session's locker, said it was running,
  and exited 0: a jailed process could keep the host's screen from locking by
  its name. `hikaru-autostart` left out the idle daemon in the same way.
- **Lock before suspend did nothing.** devd runs `/etc/rc.suspend` as root
  and without a session's environment. Hikaru's control socket refuses root,
  as it should. The hook took that for "no session is running" and approved:
  the machine slept unlocked. The example meant to replace `/etc/rc.suspend`
  did not even approve the sleep, so the kernel waited its ten seconds and
  slept by itself, and the hook's own wait was longer than that (15 s).

## Decision

### Whose processes count

- Whether this session has a locker is the compositor's knowledge.
  `hikaructl security` says `locker=1` or `locker=0`, and `hikaru-lock` asks
  that and not the process list.
- Where a helper must look at processes (is the bar, the wallpaper, the idle
  daemon already running?), it counts this user's own, outside jails
  (`pgrep -j none -u`), on Linux in its own pid namespace.

### Lock before suspend

- The build installs an rc.d script on FreeBSD, `hikaru_lock`, with
  `KEYWORD: nostart suspend`. The system's own `/etc/rc.suspend` runs every
  such script for each suspend request (lid, sleep key, `acpiconf -s`,
  `zzz`). Nothing in `/etc` is replaced. It is off until
  `sysrc hikaru_lock_enable=YES`.
- It runs `hikaru-lock-before-suspend`, which finds the control sockets under
  `/var/run/xdg` (pam_xdg) and `/var/run/user`, and asks each session as that
  session's own user (`su -m`). Root gets no exception on the socket.
- A session gets five seconds. When one does not lock, the script cancels the
  request (`acpiconf -k 1`), says why in the system log, and stops
  `rc.suspend`, which would otherwise approve the next request without asking
  anybody. The machine stays awake, visibly, rather than sleep unlocked.
- A `hikaru` process outside jails that answers on none of the sockets counts
  as unlocked: it hangs, or keeps its socket elsewhere
  (`hikaru_lock_sockets`). A socket without a process is what a crash left
  behind, and does not count.

### Setting up a machine

- `scripts/hikaru-freebsd-check` compares a machine with what a session
  needs, in that order, and prints the command for each gap. It changes
  nothing, chooses no GPU driver, and names no user, host, or serial number,
  so that its output can go into a report. It is not installed: whoever needs
  it has the checkout.
- The session starts from `ttyv1` with `exec dbus-run-session hikaru`. With
  `exec`, a crash while locked ends the login and leaves no open shell. A
  session on `ttyv0` would not be told of a suspend: vt(4) asks the owner of
  the console to give it up only when it switches, and it switches to
  `ttyv0`. mako's sd-bus needs a session bus, which a FreeBSD login has not.

What the lock before suspend does not do, so that nobody relies on it:

- It locks the screen. The GELI keys and everything else in memory stay there
  while the machine sleeps (S3). Against somebody who takes the sleeping
  machine, only switching it off helps.
- Without devd the kernel sleeps at once (`acpi_ReqSleepState`), and when
  nobody answers within ten seconds it sleeps by itself, on purpose, so that
  an overheating machine does. Root, and whoever may write to `/dev/acpi`,
  can approve a sleep past the hook (`acpiconf -k 0`).

## Alternatives

- **Let root use the control socket.** One rule less to explain, but it would
  also open the session to every root process, for one caller that can become
  the user anyway.
- **A devd client in the compositor.** ADR 0017 rejected it; the system has a
  place for this.
- **Replace `/etc/rc.suspend`.** It is a base system file. A merge would bring
  the old one back, or skip the new one.

## Consequences

- `data/session/freebsd-rc.suspend` is gone. Whoever copied it over
  `/etc/rc.suspend` should restore the system's file and enable the service.
- `service hikaru_lock suspend` locks the screen by hand, which is the way to
  try it.
- Tested in the suite with stand-ins for `su`, `rc.subr`, and `acpiconf`. CI
  runs the whole on FreeBSD 14 and 15 (`.github/ci/freebsd-seat.sh`): a login
  on `ttyv1`, seatd, waylock with a typed password, a jail and another user
  with a process called `waylock`, and the system's own `/etc/rc.suspend`
  with the service off, on, and without a locker. The machine does not sleep
  there; a real suspend needs the hardware.
