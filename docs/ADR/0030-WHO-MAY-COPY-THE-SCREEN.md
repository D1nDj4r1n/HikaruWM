# Who may copy the screen

Date: 2026-12-30
Status: Accepted for the current implementation, not a release certification.
Extends: the controlled screencopy of
[ADR 0004](0004-EXTERNAL-LAUNCH-AND-CONTROLLED-CAPTURE.md).

## Context

Hikaru offers one way to the pixels of the screen, its own
`zwlr_screencopy_manager_v1`. It refused copies while the session was locked,
and to clients marked as sandboxed. Everybody else got them: each program
with a Wayland connection could copy the whole screen at any time, and
nothing showed it. On a machine where one person's mail, bank, and terminal
share a screen, that is every program's view of everything.

Screenshots are wanted, though, and nearly always in one way: somebody
presses Print.

## Decision

- `capture` in `hikaru.conf` says who may: names of `exec` commands, `off`, or
  `any`. Without the line it is `any`, which is what it was before. Both
  samples have `capture screenshot`.
- **The key press is the consent.** A named command may copy the screen when
  its binding (key or gesture) starts it, together with what it starts, for
  as long as it runs. The same program started from a shell, by another
  command, or by autostart may not.
- Hikaru starts a named command in a process session of its own (`setsid`), as
  it does the locker ([ADR 0029](0029-LOCK-WITHOUT-ITS-LOCKER.md)). No other
  process can enter it. When a client connects, the session of its process
  says whether it belongs to a named command that still runs. Then Core marks
  the client (`hikaru_state_grant_capture`), and the mark lasts as long as the
  connection.
- The command finds `HIKARU_CAPTURE=1` in its environment. That gives it no
  right; it only lets a script tell a key press from a start by hand.
- Core decides (`hikaru_state_may_capture`): never while the session is not
  NORMAL, then by the policy, then by the mark. The protocol adapter asks for
  every frame, and again before it copies the pixels, so a lock or a reload in
  between counts.
- A refused client gets `failed`, the answer the protocol has for that, and
  which it gets under the lock. The log names each client once, with its
  process id, when it first copies the screen and when it is first refused.
- `hikaructl security` says `capture=any`, `capture=commands`, or `capture=off`;
  `hikaru --check` names the commands. `hikaru-screenshot` started by hand says
  why it takes no picture instead of leaving that to grim.

## Alternatives

- **A list of allowed programs.** Whoever wants a picture can start `grim`
  itself and read what it writes. The name of a program says nothing about
  who asked for it.
- **Ask each time.** Hikaru draws no dialogs, and the program that would is a
  client like the others. The press of the key is the same answer, given
  before the question.
- **A few seconds of permission after the key.** Too short for picking an area
  or for a recording, and long enough for somebody else. The process session
  is exact.
- **Hide the protocol from those who may not use it.** A client learns what
  there is when it connects. If the configuration changed after that, its
  next request would be a protocol error, which ends the client.
- **`commands` as the built-in default.** Safer, but a tool that worked would
  stop after an update without a word on the screen. Sessions with a
  configuration of their own have to choose. The FreeBSD host check points it
  out.

## Consequences

- With the samples, `grim` in a terminal fails (`failed to copy output`). Bind
  what you need to a key and name it: `exec area my-area-shot`, `bind
  Shift+Print exec area`, `capture screenshot area`.
- A script has to stay until its program is done, or become it (`exec`). A
  program left in the background that connects after the script ended is
  refused.
- **Sharing the screen from a browser** goes through a portal, a program that
  D-Bus starts. Hikaru has none and does not start one, so it is refused
  unless the policy is `any`, or a named command starts it.
- **It is no wall against programs of the same user** outside a jail. They can
  read the picture that Print saved, put their own `grim` earlier in `PATH`,
  change `hikaru.conf` and reload it, or, where the system lets them debug
  other processes, take over the program that may. What it ends is the quiet
  way, and that is the only one for a program that has the Wayland socket and
  nothing else, as in a jail that was given it.
- X11 programs see each other's windows inside XWayland. This changes nothing
  there; they do not see Wayland windows.
- Tested with keys on a real input adapter that start real programs
  (`tests/test_capture.c`), and with grim and the Print key in the CI sessions
  (`.github/ci/freebsd-seat.sh`, `.github/ci/linux-drm.sh`).
