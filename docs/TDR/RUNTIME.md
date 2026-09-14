# Technical Design Record: Hikaru Runtime

Date: 2026-09-14
Status: Describes the current implementation, not a release certification.

## Purpose

Record how the running compositor realizes Core state. This is not a second
architecture document; it maps the existing C modules onto the product pipeline.

## Process and ownership

`hikaru` owns one process. Startup creates, in order:

1. typed configuration
2. Core state
3. Wayland display and event loop
4. wlroots backend, renderer, allocator
5. output adapter and scene
6. compositor, subcompositor, seat
7. shell, session lock, optional XWayland, input, IPC

Failure uses the same ordered teardown as SIGINT/SIGTERM. Runtime phases are
STARTING, RUNNING, STOPPING, STOPPED.

## Semantic pipeline

```
device / protocol event
    → input or shell adapter
    → hikaru_action / Core mutation
    → ChangeSet
    → shell + output reconciliation
    → wlroots scene / seat / protocol
```

Core does not include wlroots headers. Adapters may not invent workspace, sheet,
focus, lock, or layout truth.

## Layout and outputs

Logical geometry is derived from committed output configuration. Packed outputs
are placed left-to-right and shifted past explicit `zwlr_output_manager_v1`
boxes when they would overlap. New outputs take the lowest workspace that does
not already have an output, otherwise workspace 0. Disabling an output keeps
its identity; remaining enabled outputs may be reassigned so the focused
workspace stays visible. Re-enabling an output that would share a workspace
with another enabled output takes the lowest unused workspace when one exists.
`MOVE_OUTPUT` assigns the view to the target output's workspace and focuses
that output even if two heads currently share a workspace.

View presentation is derived from the active sheet, group hide, minimize,
arrangement, and lock phase. FULL layout shows one view. Minimize hides a view
and repairs focus; `FOCUS_VIEW`, mark jump, maximize, fullscreen, and float
restore it. Group toggle hides or shows the focused view's group; if that view
has no group, it restores the most recently listed hidden group.

## Clipboard and primary selection

Clipboard and primary selection ownership live in Core as client IDs, never as
payloads. `wl_data_device` and `zwp_primary_selection_device_v1` set-selection
requests must come from the focused seat client with a valid serial while the
session is NORMAL. XWayland is the exception: wlroots XWM may take ownership
for a connected XWayland client without native view focus, still refused while
lock is not NORMAL. Unfocused native clients cannot take ownership. Clearing
the source, or disconnecting the owner, resets the Core owner. `hikaructl state`
reports `selection=` and `primary=`. Hikaru is not a clipboard manager.
wlroots 0.17 XWM requires an XWayland surface focused to read or write X11
selections; Wayland offers are delivered to the keyboard-focused client.
Pointer drags require a valid pointer or touch grab serial; they are refused
while locked (the source is destroyed). An in-progress drag is cancelled when
Core enters a lock phase. A live input protocol test transfers UTF-8 from
`start_drag` through `enter`/`drop`/`receive`, then proves an active drag is
cancelled on `ext-session-lock-v1` lock and a later `start_drag` while locked
is cancelled. A live XWayland clipboard test copies UTF-8 both ways through
xclip while xeyes holds X11 focus, then restores native focus for `receive()`.
See [XWayland selection](../ADR/0003-XWAYLAND-SELECTION-BRIDGE.md).

## Input and text

Keyboard groups, XKB, repeat, pointer, touch, and tablet tools attach through
the input adapter. Compositor bindings are skipped while the focused surface
inhibits shortcuts. Pointer constraints are activated only by the input adapter
when the constrained surface has pointer focus. Locked constraints do not
update Core pointer coordinates and do not emit `wl_pointer.motion`; relative
pointer events are still sent. Confined constraints clip layout motion to the
constraint region, or to the surface box when the region is empty. Swipe,
pinch, and hold gestures on the cursor are forwarded to `zwp_pointer_gestures_v1`
while the session is NORMAL. An IM keyboard grab receives keys instead of
compositor bindings only while unlocked; Super+Tab and swipe are not forwarded
to the grab or gesture client while locked.

Idle inhibitors on mapped, visible surfaces inhibit `ext-idle-notify-v1`.
Refreshing idle during inhibitor destroy skips the dying object, which is still
linked in wlroots. `xdg-activation-v1` applies Core `FOCUS_VIEW` for a mapped
view. Tokens with a seat must match this seat; NULL-seat tokens that survived
wlroots commit are allowed. Activation is refused while lock is not NORMAL.

`text-input-v3` enter/leave is scoped to the focused surface's client.
`input-method-v2` is an external client; Hikaru does not implement an IME.
A second connection may bind the manager; extras receive `unavailable`.
Client codegen uses `protocols/input-method-unstable-v2.xml` vendored from
wlroots 0.17.1 because wayland-protocols only ships input-method-v1.
IM popup surfaces sit in a scene subsurface tree and receive
`text_input_rectangle` from the enabled text-input cursor rectangle.
While lock is not NORMAL, the IM is deactivated, IM `commit_string` is not
relayed, IM keyboard-grab keys/modifiers are not forwarded, and IM popup
scene nodes are disabled.

## Locking

`ext-session-lock-v1` drives Core `NORMAL → LOCKING → LOCKED → UNLOCKING → NORMAL`.
Locked or locking sessions hide normal views and deny normal client input.
A lock client that dies while LOCKED leaves the session fail-closed. A lock
attempt with zero enabled outputs stays LOCKING until an output exists or the
lock client disappears.

## Diagnostics

`hikaructl` uses `$XDG_RUNTIME_DIR/hikaru-$WAYLAND_DISPLAY.sock` (mode 0600,
SO_PEERCRED uid match). Inspect commands dump Core; `clients` and `surfaces`
report lifecycle phases. `lock` requests external locker spawn. `reload`
applies the search-path file before the reply and reports `reload-applied` or
`reload-rejected`. A present invalid file is not skipped for a later path.
`action` applies an allowlisted Core action (the same pipeline as keyboard
binds) and reconciles the shell. `output-disable ID` and `output-enable ID`
apply Core output transactions and reconcile the backend; they are refused
while the session is not NORMAL. IPC never executes a shell command string.
Mutations are refused while the session is not NORMAL. hikaructl exits 1 when
a reply begins with `ERR`.
`views` reports minimize, committed content-type, and a fullscreen video/game
scanout candidate. `input` reports `shortcut_inhibit=` when the focused
surface has an active keyboard-shortcuts inhibitor, `ime=` when an
`input-method-v2` client is bound, and `ime_grab=` when that IM holds a
keyboard grab. `security` reports `xwayland=disabled|unavailable|starting|ready`.
`renderer`/`damage`/`outputs`
include `scanout=` from wlroots `prev_scanout` after commit (0 on Pixman headless).

## XWayland and DISPLAY

Inherited `DISPLAY` is unset before adapters start. If XWayland is created,
`$DISPLAY` is set to the reserved server name immediately (lazy start still
waits for the first X11 client). Destroy or create-failure leaves `DISPLAY`
unset. Named terminal/locker commands double-fork; the compositor does not
`waitpid(-1)` on SIGCHLD, which would reap wlroots' XWayland intermediate
fork. See [session DISPLAY decision](../ADR/0002-SESSION-DISPLAY-AND-SPAWN.md)
and [XWayland selection](../ADR/0003-XWAYLAND-SELECTION-BRIDGE.md).

## Content type

`wp-content-type-v1` is a Hikaru-owned global. `set_content_type` is pending
until the surface commits, then Core `view.content_type` is updated. Destroying
the content-type object pending-resets to none on the next commit. This is a
hint, not a compositor policy change and not a scanout guarantee.
