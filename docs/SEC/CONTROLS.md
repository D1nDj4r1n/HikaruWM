# Security Controls

Date: 2026-09-22
Status: Current controls. This is not a security audit or daily-driver lock
certification.

## Threat model (in-tree)

Untrusted Wayland clients, malformed IPC, invalid configuration, lock-client
failure, inherited X11 `DISPLAY`, optional XWayland, and accidental capture
exposure.

## Implemented controls

| Control | Mechanism | Limit |
| --- | --- | --- |
| Runtime directory | `XDG_RUNTIME_DIR` must be absolute, owned by the user, mode `0700` | Rejects startup; does not sandbox clients |
| Control socket | `hikaru-$WAYLAND_DISPLAY.sock` mode 0600 plus a peer uid match (`SO_PEERCRED` on Linux, `getpeereid` on the BSDs); inspect, allowlisted Core actions, and typed output enable/disable by ID | Same-user local process only; no shell; mutations refused while locked |
| Configuration | Data-only keys; commands must be unqualified PATH names; present invalid files are not skipped | Invalid reload keeps the session |
| Spawned commands | `posix_spawnp` / `posix_spawn` for unqualified argv or one absolute path, `fork` and `execve` for the locker and for commands that may copy the screen, which get a session of their own; Hikaru tracks only those PIDs and reaps them with `waitpid` on that PID | No shell, no `system()`, no command substitution. IPC cannot run `exec`. A missing executable is reported and is not replaced with another launcher |
| Session DISPLAY | Inherited `DISPLAY` is unset; XWayland publishes its reserved display only after create | Nested-from-X11 GTK clients must not attach to a parent X server |
| Session lock | Hikaru locks before its locker runs, by key, `hikaructl lock`, before suspend, and without input; contents unexposed while not NORMAL; only an unlock ends it ([ADR 0029](../ADR/0029-LOCK-WITHOUT-ITS-LOCKER.md)) | Not without an installed locker: nobody could unlock, so the session stays open and the log says so. Hardware/suspend unvalidated |
| Dead or hung locker | The session stays locked and Hikaru starts the locker again, after at most 30 s; one that runs 10 s without asking for the lock is killed | One that has the lock and hangs is not noticed: kill it from another console |
| Taking over a locked session | Only the locker that Hikaru started, known by its process session (`setsid`); a locked session takes no new configuration, which names the next locker | Any locker while none is installed. Not a wall against programs of the same user, see below |
| Lock without input | `idle-lock` seconds without a real input event; a window in sight that keeps the screen awake holds it off for at most `idle-lock-limit` seconds | Off unless set; the FreeBSD sample sets 300. Screens stay on |
| LockedHint / delay inhibit | `SetLockedHint(true)` only after Core LOCKED; delay inhibit held while NORMAL | Requires libsystemd and a logind session; `InhibitDelayMaxSec` remains a host risk |
| Suspend on FreeBSD | The rc.d script `hikaru_lock` asks each session as its own user to lock, and cancels the suspend when one does not within 5 s, has no locker, or a compositor does not answer | Off until `hikaru_lock_enable=YES`. Protects the screen, not the memory: GELI keys stay there in S3. Not consulted without devd, after the kernel's ten seconds, or when root approves the sleep itself ([ADR 0027](../ADR/0027-FREEBSD-HOST.md)) |
| Lock with nothing shown | With no monitor, all of them off, or the seat given to another console, `locked` is sent at once: nothing of the session is visible, and an output that comes later starts protected | LOCKING would be the weaker state to wait in, since the locker's death unlocks there. Tested headless with `WLR_HEADLESS_OUTPUTS=0` and with every output removed while locking |
| Console keys while locked | Ctrl+Alt+F1..F12 ask the seat manager for another console also while locked | The other console has its own login; the session stays locked and drives no output meanwhile. It is the way to a session whose locker does not work |
| Drag while locked | Refused drag sources are destroyed; in-progress drags cancel on lock | Input protocol test: active drag cancelled on lock; `start_drag` while locked cancelled; not a substitute for seat isolation |
| Capture | Hikaru-owned screencopy v3, SHM only; copies fail while lock is not NORMAL; with `capture` naming commands, for everybody but these, started by their key ([ADR 0030](../ADR/0030-WHO-MAY-COPY-THE-SCREEN.md)); `capture_advertised` stays false; sandboxed clients cannot bind it | `any` without the line; the samples name `screenshot`. Not a wall against programs of the same user, see below. Not a portal. Cursor is not composited. DMA-BUF capture is not offered |
| Jails, guests, containers | A socket for each, alone in a directory for mounting; its clients see a list of protocols, their windows have a frame, and the control socket refuses them ([ADR 0031](../ADR/0031-WINDOWS-FROM-JAILS.md)) | The frame is a hint, not a boundary; the clipboard is shared with the window in focus; see below |
| Security context | Sandboxed clients cannot bind session lock, wlr-output-management, input-method, nested security-context, screencopy, or output-power | Not a full sandbox; layer-shell and ordinary application globals remain |
| Clipboard / primary selection | Core stores owner client IDs only; native set-selection requires focused seat client, valid serial, and NORMAL lock; XWayland may own without native focus, still refused while locked. This system and each jail have their own; only two keys carry a text across ([ADR 0032](../ADR/0032-A-CLIPBOARD-FOR-EACH-JAIL.md)) | Payloads are not logged; not a clipboard manager; unfocused native clients cannot take ownership; a program outside jails can still take the keyboard and read the clipboard of this system |
| Input method | One `input-method-v2` per seat; extras `unavailable`; filtered from sandboxed clients; IME activate/commit skipped while lock is not NORMAL; keyboard grab receives keys instead of compositor bindings only while unlocked; IM popups hidden while locked | Sensitive text is relayed, not logged; no in-process IME; input protocol Super+Tab grab skip while locked |
| xdg-activation | `FOCUS_VIEW` only while lock is NORMAL and the token names this seat. `terminal`, `exec`, and `hikaructl action terminal` mint one seat token for the child (`XDG_ACTIVATION_TOKEN`, `DESKTOP_STARTUP_ID`); wlroots expires it unused | A NULL seat sets urgent and does not move keyboard focus. Autostart and the locker get no token, and no child keeps a token the compositor inherited. A launched program may hand its token to another client. Not a user-consent prompt |
| XWayland | Optional, lazy, fail-soft; inherited DISPLAY unset until the reserved XWayland display is published; arrangement/move/resize refused while locked; selection bridge is XWM plus Core owner IDs | Headless xeyes/xterm map/teardown; xclip UTF-8 both ways requires an XWayland surface focused (wlroots); interactive X11 unvalidated |
| Memory | ASan/UBSan used against wlroots 0.20.2 | The wlroots/Wayland libraries under test were not rebuilt with sanitizers |

## Explicit non-goals

- xdg-desktop-portal inside Hikaru
- hidden capture paths
- remote IPC
- privileged helpers
- treating a passing test matrix as a security review

Do not log clipboard contents, key material, or surface pixels.

## IPC transport release blocker

Status: the reviewed transport defect is fixed on this branch at `0095a48d`.
Main `b6acb590` and PR #6 `dfa562a5` still contain the old callback until the
change is integrated. The old listening socket was nonblocking, but accepted
sockets were blocking; a same-UID silent peer could freeze input/rendering.
Single-recv framing and `strlen(command)-1` trimming also mishandled fragmented,
blank or NUL data. Socket permissions did not prevent these failures.

The adapter now owns bounded nonblocking client records and event sources,
assembles an EOF-framed request before executing it, validates length/content,
handles partial writes, and expires each connection after 2000 ms. The exact
wire contract and lifecycle are maintained in [TDR](../TDR/RUNTIME.md#ipc-transport).
A client that stops sending or reading cannot block the transport callback.
`subscribe` (ADR 0023) keeps a connection open without the 2000 ms bound but
sends only the fixed line `changed`, never state, and holds at most one
pending line per subscriber; at most 8 subscribers, so 8 slots stay for
requests. Its peers pass the same same-user check.

CI on `0095a48d` passed 16/16 suites in debug and ASan/UBSan, including real Unix
socket framing/capacity/backpressure/expiry and continued Wayland window/frame
progress with a silent IPC peer. Local socket creation remains prohibited;
these are CI results. The CLI transport regressions also pass in that run.
This closes this transport finding, not the whole IPC/security gate: synchronous
command work, diagnostic bounds/encoding and the CLI response contract still
need their own acceptance.

## Whose locker is running

Status: fixed 2026-12-27 ([ADR 0027](../ADR/0027-FREEBSD-HOST.md)).
`hikaru-lock` used to exit 0, "already running", when `pgrep -x waylock` found
any process of that name. Another local user, a FreeBSD jail seen from its
host, or a Linux container could so keep the session from locking, with a
success status, by running anything called `waylock`. `hikaru-autostart` had
the same search for `stasis`, the program that locks an idle session. Now the
compositor answers whether this session has a lock client (`locker=` in
`hikaructl security`), and process searches are limited to this user's
processes outside jails and other pid namespaces. A process that already runs
as this user outside them is not a boundary this can hold.

## Who may unlock

Status: 2026-12-30 ([ADR 0029](../ADR/0029-LOCK-WITHOUT-ITS-LOCKER.md)).
`ext-session-lock-v1` lets any client take over a locked session whose locker
is gone, and unlock it. A program that can reach the Wayland socket, such as one
in a jail that was given it, needed only to wait for waylock to die. Now
Hikaru gives the lock of a locked session to the locker it started and to
nobody else (`tests/test_idle_lock.sh`, `takeover`).

What this does not hold off are programs that run as this user outside jails:

- They can lock an open session with a false lock screen of their own and read
  the password typed there. So can any program that has the session's own
  Wayland socket; one that has only the socket of a jail cannot.
- Where the system allows debugging other processes of the same user (FreeBSD:
  `security.bsd.unprivileged_proc_debug`, Linux: `kernel.yama.ptrace_scope`)
  they can take over the locker or Hikaru.
- They can change the configuration or put a program called `waylock` earlier in
  `PATH` for the next session.

## Who has the input of a locked session

Status: fixed 2026-12-30. An open menu can hold the keyboard and the pointer
(`xdg_popup.grab`), and wlroots asks the holder before it moves the focus or
sends a key. Hikaru did not end that when the session locked: with a menu open
at that moment, the password typed at the lock screen went to the program with
the menu, and the locker got nothing. The idle lock, the lock before suspend,
and `hikaructl lock` all lock over an open menu. A drag without data and a
finger left on the screen stayed with their program, too.

A lock now closes the menu, cancels the drag, and takes the fingers
(`take_input_back` in `src/hikaru_shell.c`, `tests/test_lock_input.c`).

wlroots grants the hold to any program that asks, without looking at the
serial that comes with the request. So a program in the background could take
clicks and keep the focus from moving, and while any menu was open Hikaru's own
keys, the lock key among them, went to its program. Now only a program that has
the keyboard or the pointer may hold the input, which during a lock is the
locker, and its menu closes when the focus moves on. Hikaru's keys work over an
open menu (`tests/test_open_menu.c`).

## Who may copy the screen

Status: 2026-12-30 ([ADR 0030](../ADR/0030-WHO-MAY-COPY-THE-SCREEN.md)).
Screencopy is the one way to the pixels that Hikaru offers. With `capture`
naming commands, as in both samples, a program gets them only when a key
started it for that, and only while it runs. The log names every process that
copied the screen or was refused.

For a program that has the Wayland socket and nothing else this is the end of
it, and a jail with a socket of its own cannot even ask. A program that runs as this user
outside jails still has other ways: the saved pictures, a `grim` of its own
earlier in `PATH`, `hikaru.conf` and a reload, and debugging the program that
may.

## Windows from jails

Status: 2026-12-30 ([ADR 0031](../ADR/0031-WINDOWS-FROM-JAILS.md)). The jail is
the boundary. The frame around its windows is for the person in front of them;
Hikaru decides nothing by it.

What a program gets that has only the socket of its jail:

| It may | It may not |
| --- | --- |
| open windows and menus, inside their frames | draw anywhere else: no layer-shell, no large cursor, no picture with a drag |
| have the keys and the pointer while the user has its window in focus | take the focus from another window, see keys as an input method, turn off Hikaru's keys, or hold the pointer after the focus has moved on |
| read and set the clipboard of its jail while in focus, and there find what the user has given it, before any paste | see that something was copied or dragged elsewhere, or read it |
| draw what the user sees in its windows | copy the screen, whatever `capture` says |
| see the outputs, with the model and serial number of each monitor | change them, turn them off, or set their colors |
| hold off the idle lock while in sight, up to `idle-lock-limit` | lock the session, unlock it, or learn that nobody is there |
| fill half of Hikaru's tables | keep the locker from connecting |

What this does not hold off:

- **A mistake in the compositor.** Hikaru, wlroots, and Mesa read what the client
  sends, with the rights of the user. A jail for somebody hostile is better
  off without the socket. `/dev/dri` in the jail adds the GPU driver.
- Memory, open files, and time: only numbers of clients, surfaces, and windows
  are limited. A session that a jail has worn out this way is left through
  another console.
- A person who does not look at the frame, or at what they paste. A text out of
  a jail has no control characters any more, but may have lines, and may differ
  from what the window showed. The bar shows its length before it is given.

On FreeBSD the kernel's word on where a process runs counts before the socket
(`src/hikaru_peer.c`). With `security.bsd.see_jail_proc=0` it says nothing, and
such a process is taken for a jailed one: on the session's own socket its
windows are marked `unknown`, and the control socket refuses it. Elsewhere only
the socket tells, so do not give a container the session's own.

## Lock acknowledgement release blocker

Status: the reviewed acknowledgement/ordinary-scene defect is fixed on this
branch at `5adb0f38` (2026-09-16). Main `b6acb590` and PR #6 `dfa562a5` still
acknowledge from mapped surfaces until integrated. The
[session-lock protocol](https://wayland.app/protocols/ext-session-lock-v1)
requires a protected frame to have reached every active display before `locked`.
Core `session_contents_exposed=0` alone is not presentation evidence.

All ordinary xdg/XWayland views, their popups/subsurfaces, IME popup trees and
drag icons descend from one scene subtree disabled throughout LOCKING/LOCKED.
An ordinary child mapped later cannot bypass its disabled ancestor. Per-output
opaque backgrounds and the locker tree remain outside that subtree. The input
adapter retires the previous cursor image on lock transitions; the output
adapter holds balanced software-cursor locks while protected, including hotplug.

A new protection generation begins on entering LOCKING. Only a buffer commit
from the protected scene render records its output commit sequence; unrelated
configuration commits cannot establish protection. A successful presentation
with that exact sequence and generation establishes the output proof. Failed
presentation schedules another frame; stale sequences are ignored. Mode, scale,
transform or enable changes invalidate proof. Unlock clears it.

`locked` requires proof for every active Core output. A lock that a client began
by itself also waits for a mapped locker surface per output or the expiration
of the one-shot 1000 ms opaque-fallback wait; one that Hikaru began does not.
The timeout never substitutes for presentation. With no output showing
anything (none connected, all powered off, or the seat given to another
console) there is no frame to wait for and `locked` follows at once; an output
that appears later starts protected.
Locker death after acknowledgement remains fail-closed. So does death before it
when Hikaru began the lock or was asked for it since. Hikaru starts the locker
again.

CI on `5adb0f38` passed 17/17 suites in debug and ASan/UBSan (E18). The new test
uses real headless/Pixman outputs and a Wayland locker. It withholds delivery of
one output's real presentation, injects stale/failed events, checks pixels and
ancestor visibility, hotplugs a third output, unlocks, then starts a new generation
with no locker surfaces. Existing client-death/replacement tests also pass.
This establishes the adapter synchronization and scene guard in that environment.
It does not validate real cursor planes, actual IME/drag/cursor clients, DRM
presentation, locker geometry after reconfiguration, physical hotplug or suspend.
Lock-before-sleep still requires the deployment-machine acceptance run.
Stasis waits on a foreground locker and on login1 `LockedHint`, which Hikaru
sets only after Core LOCKED. That is not a substitute for a physical
lid/suspend recording. The lock before a suspend no longer waits for waylock,
but logind may still sleep after `InhibitDelayMaxSec` when an output does not
present.

## Diagnostic output and client trust

`hikaructl views` includes client-supplied titles and app IDs. The reply is one
512 KiB buffer. Each title, app_id, and other client-controlled name is
percent-encoded so it stays one token: bytes outside printable non-space ASCII,
plus `%`, `=`, and `\`, become `%XX`. A dump that fits is not silently
truncated. `hikaructl --redact` replaces those values with `[redacted]` and
refuses mutation commands. Titles are not redacted by default, because the
diagnostic needs them. Do not log clipboard contents or screen pixels here.

`zwlr_gamma_control_manager_v1` is filtered from security-context clients, the
same way output power is. `wp_color_manager_v1` is not capture; sandbox clients
may bind it for their own buffers. Screencopy remains the controlled SHM path
and is still not a portal.

Security-context filtering covers marked sandbox clients only. Unmarked
same-user clients are not isolated by this filter. Locker replacement has its
rule ("Who may unlock", above); IME
access needs a documented privileged-client policy; PATH command names and app
IDs are not trustworthy process identities. The owned screencopy global fails
copies while lock is not NORMAL, follows the `capture` policy, and is hidden
from security-context clients.
It does not authorize Firefox screen sharing and it is not a portal. Review activation token
provenance/serial policy with the pinned wlroots implementation before claiming
complete focus-stealing prevention.
