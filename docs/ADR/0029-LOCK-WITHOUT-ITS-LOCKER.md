# The lock does not depend on its locker

Date: 2026-12-30
Status: Accepted for the current implementation, not a hardware certification.
Amends: "Skip compositor locker spawn unless Core lock is NORMAL" in
[ADR 0006](0006-STASIS-AND-LOGIND.md) and
[ADR 0005](0005-SESSION-IDLE-AND-POWER.md), and that only an idle manager
locks a session left alone.

## Context

A lock began with the program that asks for the password. Hikaru started
waylock and locked when that asked for it through `ext-session-lock-v1`. So
the lock was as good as waylock's start:

- **Not installed, or it crashed on the way:** the session stayed open. A
  client that dies before `locked` takes its lock along.
- **It died later:** the session stayed locked, blank, until somebody started
  another one from another console.
- **Anybody could be that other one.** The protocol lets any client take over
  a locked session whose locker is gone, and that client can unlock it. No
  password is involved. `tests/test_idle_lock.sh takeover` did it with a
  plain program of the user before this change.

And nothing locked a session that was left alone, unless Stasis ran. FreeBSD
has no package of Stasis.

## Decision

### Hikaru locks, the locker unlocks

- Super+Shift+m, `hikaructl lock`, logind's `PrepareForSleep`, the FreeBSD
  service `hikaru_lock`, and the idle time below all end in one function
  (`hikaru_lock_request`). It moves Core to LOCKING at once, which hides the
  content and withholds input, and starts the locker, which has only the
  password to ask for. LOCKED follows when every monitor shows a protected
  frame, whether the locker is there by then or not.
- Such a lock ends with an unlock and with nothing else. Whatever becomes of
  the locker, at any moment, the session does not open.
- A session whose locker is not installed is **not** locked: nobody could
  unlock it. Hikaru says so at the start, in `hikaru --check`, in the log at
  each attempt, and as `ERR no-locker NAME` to `hikaructl lock`, on which
  `hikaru-lock-before-suspend` cancels the suspend. For `hikaru-lock` this
  means waylock, too.
- A program may still lock an open session by itself: waylock started by hand,
  or by Stasis. Until `locked` it can call that off, as the protocol has it,
  unless Hikaru was asked to lock in the meantime.

### Whose locker

- Hikaru starts the locker in a process session of its own (`setsid`). No
  other process can enter a session, on Linux or on FreeBSD. So the session
  of the process that connects (`wl_client_get_credentials`, `getsid`) says
  whether this is the locker, or a program the locker started. While the
  screen is locked only that client may take the lock. Everybody else is
  refused, and the log says so.
- One exception: when the configured locker is not installed (somebody locked
  with another one, and that died), any locker may take over. Otherwise the
  session could only be killed.
- A locked session refuses `hikaructl reload` (`ERR reload-locked`). The
  configuration names the next locker, and a program that names itself there
  would have the lock.

### Another locker

- Locked and without a lock client, Hikaru starts the locker again: at once
  after one that had the lock for ten seconds, else after 0.5, 1, 2, 4 ...
  seconds, at most 30. A locker that is repaired or reinstalled meanwhile is
  picked up without help.
- One at a time. A locker that runs for ten seconds without asking for the
  lock hangs and is killed.
- The table of child processes keeps room for it, so 64 programs left running
  cannot keep a locked session from being unlocked.

### Without input

- `idle-lock SECONDS` locks a session without input. It is off unless set. The
  FreeBSD sample sets 300; the Linux sample leaves it to Stasis, which also
  hears of films that are announced over D-Bus only.
- Input is what the seat's devices report. Hikaru has no virtual keyboard or
  pointer protocol, so no program can pretend. Time on another console
  counts: the session there has no input.
- A window in sight that asks to keep the screen awake
  (`zwp_idle_inhibit_manager_v1`) holds the lock off, and the time starts
  again when it stops. But `idle-lock-limit` seconds after the last input
  (10800, three hours, unless set) the session locks all the same. A
  forgotten tab must not keep it open overnight.
- When it is due is a function of Core's state and the time
  (`hikaru_state_idle_lock_delay`). There is one timer. Input does not touch
  it: it asks again when it fires. So typing costs no timer, and a session
  left alone wakes up for this at most twice.

## Alternatives

- **swayidle or another idle manager from ports.** The protocol for it is
  there (`ext-idle-notify-v1`), and it is still the way to anything else at
  idle. As the only thing that locks it is one more program that must be
  running, and its lock again begins with the locker.
- **Ask for the password in Hikaru.** Then nothing could be missing or die.
  But PAM modules would run inside the compositor, with everybody's windows
  in it, and on FreeBSD they need a setuid helper. Hikaru has no
  authentication, and this is no reason to begin.
- **Know the locker by its process id.** A wrapper may start it as a child, and
  who descends from whom is asked differently on each system. The session is
  the same for all of them.
- **Give the locker a connection of its own** (`WAYLAND_SOCKET`). This was the
  first version, and it asks nothing of the kernel. But libwayland takes the
  variable out of the environment after use, and the standard library of Zig
  0.16 and 0.17 goes on to read the environment with the length it had at the
  start. waylock 1.6 and 1.7 are built with it and die at the first line they
  log (`attempt to use null value`). In Arch's build that is the line before
  the unlock: no password was right any more. CI on a DRM device found it;
  waylock 1.5 on FreeBSD, built with Zig 0.15, is not affected.
- **Lock without an installed locker as well.** Nothing would show, but the
  session could only be killed, with everything unsaved in it.

## Consequences

- **A `locker` that is not one locks the session for good.** `true`, or an
  X11 locker, never asks for the lock. Such a session used to stay open; now
  it is locked and the program is started again and again. Hikaru cannot
  tell beforehand. Try a new locker once, with nothing unsaved. The way out
  is another console and a working program of that name, or ending the
  session.
- A wrapper has to stay until its locker has the lock, or become it (`exec`).
  When it ends before, Hikaru takes the locker for dead and starts the next.
- A locker cannot show a picture of the desktop: the session is locked before
  it starts, and nothing may copy the screen then.
- A locker that has the lock and hangs is not replaced; Hikaru cannot tell.
  waylock does that when the process that checks its passwords dies. From
  another console, `pkill -x waylock` is enough: Hikaru starts the next.
- `hikaru-lock` by hand on a locked session asks Hikaru for the locker
  (`hikaructl lock`), since its own waylock would be refused.
- `hikaructl security` has `locker=0` for the moment until the locker is
  there. `lock=locked` is what counts, as before, and comes sooner.
- **It is no wall against programs of the same user.** One that is not in a
  jail can kill the locker, which only starts the next one. It can also lock
  an open session with a false lock screen and read the password there, and
  where the system lets it debug other processes (`ptrace`), take over the
  locker or Hikaru. What this closes is the simple way: connect, lock,
  unlock.
- The screens stay on. Switching them off is left to an idle manager.
- Tested with a real Hikaru and lockers that work, die, crash at every start,
  hang, linger, and are missing (`tests/test_idle_lock.sh`); with a monitor
  whose frame is held back while the locker dies
  (`tests/test_lock_presentation.c`); and with waylock, PAM, and Firefox on
  FreeBSD (`.github/ci/freebsd-seat.sh`).
