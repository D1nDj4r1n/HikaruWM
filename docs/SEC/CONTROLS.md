# Security Controls

Date: 2026-09-15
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
| Configuration | Data-only keys; commands must be unqualified PATH names; present invalid files are not skipped | Parse failure is preserved; application/keymap rollback is incomplete (see TDR) |
| Session lock | `ext-session-lock-v1`; Core requests normal content hidden while not NORMAL | Protected presentation before acknowledgement is not enforced; release blocker below |
| Zero-output lock | Do not send `locked` until at least one enabled output has a lock surface | Headless `WLR_HEADLESS_OUTPUTS=0` stays LOCKING |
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

`maybe_send_locked` checks mapped lock-surface count and calls
`wlr_session_lock_v1_send_locked`; it does not wait for protected presentation
on each output. This is unchanged in PR #6. The
[session-lock protocol](https://wayland.app/protocols/ext-session-lock-v1)
requires protected frames to have reached every display before that event.
Otherwise a client that suspends immediately after acknowledgement can race
unlocked display contents. Core `session_contents_exposed=0` is policy state,
not evidence of what is physically on screen.

Track per-output protected presentation for the current lock generation,
including hotplug, failed commits, cursor planes and stale presentation events.
Normal views, IME popups, drag icons and client cursor surfaces must all be
excluded from the protected scene; a presentation counter alone cannot prove
that. The existing output counters do not associate a commit with its lock
generation or its rendered content. Review synchronous headless and delayed
DRM presentation event ordering with the pinned wlroots before wiring the ack.
Provide opaque fallback and a bounded wait for the locker to supply content.
Do not declare protection from buffer mapping alone. Existing headless lock
tests establish some state transitions, not this presentation requirement.
This is a source-confirmed missing synchronization boundary; hardware exposure
was not reproduced here. Do not rely on this implementation for lock-before-sleep.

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
