# Security Controls

Date: 2026-09-14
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
| Control socket | `hikaru-$WAYLAND_DISPLAY.sock` mode 0600 plus `SO_PEERCRED` uid match; inspect, allowlisted Core actions, and typed output enable/disable by ID | Same-user local process only; no shell; mutations refused while locked |
| Configuration | Data-only keys; commands must be unqualified PATH names; present invalid files are not skipped | Invalid reload keeps the session |
| Spawned commands | Unqualified PATH names; double-fork so grandchildren are not compositor children | No shell; SIGCHLD is not `waitpid(-1)` |
| Session DISPLAY | Inherited `DISPLAY` is unset; XWayland publishes its reserved display only after create | Nested-from-X11 GTK clients must not attach to a parent X server |
| Session lock | `ext-session-lock-v1`; contents unexposed while not NORMAL | Hardware/suspend unvalidated; fail-closed death stays blank until a new locker |
| Zero-output lock | Do not send `locked` until at least one enabled output has a lock surface | Headless `WLR_HEADLESS_OUTPUTS=0` stays LOCKING |
| Drag while locked | Refused drag sources are destroyed; in-progress drags cancel on lock | Input protocol test: active drag cancelled on lock; `start_drag` while locked cancelled; not a substitute for seat isolation |
| Capture | No screencopy/export global; Core rejects `capture_advertised` | Portals are out of process by design |
| Security context | Sandboxed clients cannot bind session lock, wlr-output-management, input-method, or nested security-context | Not a full sandbox; ordinary application globals remain |
| Clipboard / primary selection | Core stores owner client IDs only; native set-selection requires focused seat client, valid serial, and NORMAL lock; XWayland may own without native focus, still refused while locked | Payloads are not logged; not a clipboard manager; unfocused native clients cannot take ownership; hardware paste unvalidated |
| Input method | One `input-method-v2` per seat; extras `unavailable`; filtered from sandboxed clients; IME activate/commit skipped while lock is not NORMAL; keyboard grab receives keys instead of compositor bindings only while unlocked; IM popups hidden while locked | Sensitive text is relayed, not logged; no in-process IME; input protocol Super+Tab grab skip while locked |
| xdg-activation | `FOCUS_VIEW` only while lock is NORMAL; seat-backed tokens must match this seat | NULL-seat tokens that pass wlroots serial/commit checks can request focus; not a user-consent prompt |
| XWayland | Optional, lazy, fail-soft; inherited DISPLAY unset until the reserved XWayland display is published; arrangement/move/resize refused while locked; selection bridge is XWM plus Core owner IDs | Headless xeyes/xterm map/teardown; xclip UTF-8 both ways requires an XWayland surface focused (wlroots); interactive X11 unvalidated |
| Memory | ASan/UBSan and GCC `-fanalyzer` used in development | Distribution wlroots/Wayland are not instrumented |

## Explicit non-goals

- xdg-desktop-portal inside Hikaru
- hidden capture paths
- remote IPC
- privileged helpers
- treating a passing test matrix as a security review

Do not log clipboard contents, key material, or surface pixels.
