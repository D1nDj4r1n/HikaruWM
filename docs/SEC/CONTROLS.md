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
| Spawned commands | `posix_spawnp` / `posix_spawn` for unqualified argv or one absolute path; Hikaru tracks only those PIDs and reaps them with `waitpid` on that PID | No shell, no `system()`, no command substitution. IPC cannot run `exec`. A missing executable is reported and is not replaced with another launcher |
| Session DISPLAY | Inherited `DISPLAY` is unset; XWayland publishes its reserved display only after create | Nested-from-X11 GTK clients must not attach to a parent X server |
| Session lock | `ext-session-lock-v1`; contents unexposed while not NORMAL | Hardware/suspend unvalidated; fail-closed death stays blank until a new locker |
| LockedHint / delay inhibit | `SetLockedHint(true)` only after Core LOCKED; delay inhibit held while NORMAL | Requires libsystemd and a logind session; `InhibitDelayMaxSec` remains a host risk |
| Suspend on FreeBSD | The rc.d script `hikaru_lock` asks each session as its own user to lock, and cancels the suspend when one does not within 5 s or a compositor does not answer | Off until `hikaru_lock_enable=YES`. Protects the screen, not the memory: GELI keys stay there in S3. Not consulted without devd, after the kernel's ten seconds, or when root approves the sleep itself ([ADR 0027](../ADR/0027-FREEBSD-HOST.md)) |
| Lock with nothing shown | With no monitor, all of them off, or the seat given to another console, `locked` is sent at once: nothing of the session is visible, and an output that comes later starts protected | LOCKING would be the weaker state to wait in, since the locker's death unlocks there. Tested headless with `WLR_HEADLESS_OUTPUTS=0` and with every output removed while locking |
| Console keys while locked | Ctrl+Alt+F1..F12 ask the seat manager for another console also while locked | The other console has its own login; the session stays locked and drives no output meanwhile. It is the way to a session whose locker died |
| Drag while locked | Refused drag sources are destroyed; in-progress drags cancel on lock | Input protocol test: active drag cancelled on lock; `start_drag` while locked cancelled; not a substitute for seat isolation |
| Capture | Hikaru-owned screencopy v3, SHM only; copies fail while lock is not NORMAL; `capture_advertised` stays false; sandboxed clients cannot bind it | Not a portal. Cursor is not composited. DMA-BUF capture is not offered |
| Security context | Sandboxed clients cannot bind session lock, wlr-output-management, input-method, nested security-context, screencopy, or output-power | Not a full sandbox; layer-shell and ordinary application globals remain |
| Clipboard / primary selection | Core stores owner client IDs only; native set-selection requires focused seat client, valid serial, and NORMAL lock; XWayland may own without native focus, still refused while locked | Payloads are not logged; not a clipboard manager; unfocused native clients cannot take ownership; hardware paste unvalidated |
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

`locked` requires proof for every active Core output and either a mapped locker
surface per output or expiration of the one-shot 1000 ms opaque-fallback wait.
The timeout never substitutes for presentation. With no output showing
anything (none connected, all powered off, or the seat given to another
console) there is no frame to wait for and `locked` follows at once; an output
that appears later starts protected.
Locker death after acknowledgement remains fail-closed, with explicit replacement.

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
lid/suspend recording. If waylock never presents, logind may sleep after
`InhibitDelayMaxSec`.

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
same-user clients are not isolated by this filter. Locker replacement and IME
access need a documented privileged-client policy; PATH command names and app
IDs are not trustworthy process identities. The owned screencopy global fails
copies while lock is not NORMAL and is hidden from security-context clients.
It does not authorize Firefox screen sharing and it is not a portal. Review activation token
provenance/serial policy with the pinned wlroots implementation before claiming
complete focus-stealing prevention.
