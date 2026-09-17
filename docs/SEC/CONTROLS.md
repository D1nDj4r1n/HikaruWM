# Security Controls

Date: 2026-09-17
Status: Current controls. This is not a security audit or daily-driver lock
certification.

## Threat model (in-tree)

Untrusted Wayland clients, malformed IPC, invalid configuration, lock-client
failure, optional XWayland, and accidental capture exposure.

## Implemented controls

| Control | Mechanism | Limit |
| --- | --- | --- |
| Runtime directory | `XDG_RUNTIME_DIR` must be absolute, owned by the user, mode `0700` | Rejects startup; does not sandbox clients |
| Control socket | Mode 0600, `SO_PEERCRED` uid match, bounded nonblocking connections; inspect and allowlisted Core actions only | Same-user local process only; no shell; mutations refused while locked; diagnostics/handler limits remain below |
| Configuration | Data-only keys, strict numbers, bounded regular files; Core staged before publication; changed XKB settings rejected on reload | Commands are unqualified PATH names; XKB changes require restart; filesystem reads remain synchronous (see TDR) |
| Session lock | Ordinary content subtree disabled; per-output protected presentation required before `locked` | Headless proof tested; physical GPU/cursor planes and suspend remain unvalidated |
| Zero-output lock | Require at least one active output with protected presentation | Headless `WLR_HEADLESS_OUTPUTS=0` stays LOCKING |
| Drag while locked | Refused drag sources are destroyed; in-progress drags cancel on lock | Not a substitute for seat isolation |
| Capture | No screencopy/export global; Core rejects `capture_advertised` | Portals are out of process by design |
| Security context | Sandboxed clients cannot bind session lock, wlr-output-management, input-method, or nested security-context | Not a full sandbox; ordinary application globals remain |
| XWayland | Optional, lazy, fail-soft; arrangement/move/resize refused while locked | No X11 application evidence in this tree |
| Memory | ASan/UBSan and GCC `-fanalyzer` used in development | Distribution wlroots/Wayland are not instrumented |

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

CI on `0095a48d` passed 16/16 suites in debug and ASan/UBSan, including real Unix
socket framing/capacity/backpressure/expiry and continued Wayland window/frame
progress with a silent IPC peer. Local socket creation remains prohibited;
these are CI results. The CLI transport regressions also pass in that run.
This closes this transport finding, not the whole IPC/security gate: synchronous
command work, diagnostic bounds/encoding and the CLI response contract still
need their own acceptance.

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
The timeout never substitutes for presentation, and zero outputs never qualify.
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

## Diagnostic output and client trust

`hikaructl views` includes raw client-supplied titles and app IDs. These may
contain terminal control bytes or private document names. Escape control bytes
at the output boundary; use an explicitly selected/redacted diagnostic export.
An 8192-byte reply also cannot describe every allowed view/surface. Add bounded
pagination or streaming after asynchronous transport; preserve an explicit
completion/error marker. Do not silently truncate a supposedly complete dump.

Security-context filtering covers marked sandbox clients only. Unmarked
same-user clients are not isolated by this filter. Locker replacement and IME
access need a documented privileged-client policy; PATH command names and app
IDs are not trustworthy process identities. Any future capture interface must
authorize the actual peer and revoke access on lock. Review activation token
provenance/serial policy with the pinned wlroots implementation before claiming
focus-stealing prevention.
