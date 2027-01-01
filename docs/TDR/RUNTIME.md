# Technical Design Record: Hikaru Runtime

Date: 2026-09-17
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

SIGPIPE is ignored. The program that pastes chooses the pipe, and when the text
comes from X11 wlroots writes it: a pipe closed early is an error of that write
and must not end the session. Programs that Hikaru starts get the default back.

A renderer that is lost because the driver reset the GPU is replaced while the
session runs ([ADR 0033](../ADR/0033-A-GPU-THAT-IS-RESET.md)). `hikaru_renderer`
owns it; everybody else asks the output adapter for the one in use.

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

Giving the seat up is not an unplug. The DRM backend destroys every output
when another console takes over or the machine suspends, and announces them as
new ones afterwards. The output adapter follows `wlr_session.active`: before
the first loss Core remembers all outputs (`seat_pause`), an output that is
announced again takes back its place, workspace, and, with the same serial,
its configuration, and when the backend is done the focus returns to where it
was. Core has no focused output meanwhile. Input devices go and come with the
seat as well; the seat's capabilities do not follow them then, so clients keep
their `wl_keyboard`. See
[ADR 0028](../ADR/0028-CONSOLES-AND-RETURNING-OUTPUTS.md).

View presentation is derived from the active sheet, group hide, minimize,
arrangement, and lock phase. FULL layout shows one view. Minimize hides a view
and repairs focus; `FOCUS_VIEW`, mark jump, maximize, fullscreen, and float
restore it. Group toggle hides or shows the focused view's group; if that view
has no group, it restores the most recently listed hidden group.

The default sheet layout is adaptive grid. Split, stack, full, and scroll remain.
Grid rectangles are logical, use the usable area (output geometry minus outer
gap and layer insets), and do not overlap. `HIKARU_GRID_MIN_TILE` is 160.
Overflow stays on the same sheet; focus-next reveals the focused tile.
Keyboard resize on a grid exchanges 10 logical pixels with the neighbor on
that axis. Both windows stay tiled. With no neighbor, including one tiled
window, the focused view becomes floating and that axis changes by 10 pixels.
One tiled window fills the usable area on a 16:9-or-narrower output and is
not fullscreen. On a wider panel it is a centered 16:9 column. Fullscreen
covers the output; a maximized window and the full layout cover all that
panels leave of it, without gaps. Several windows on that panel share the
width, with a smaller empty-cell penalty so they are not one row of strips.
The choice does not schedule a frame. Scroll layout is one column per tiled
view, using that same 16:9 cap when the area is wider, and centers the focused
column. See [ADR 0008](../ADR/0008-GEOMETRY-GRID-AND-DECORATION.md) and
[ADR 0011](../ADR/0011-SESSION-GAPS.md).

Floating `width`/`height` are the outer box. Client commits record xdg window
geometry and must not shrink an established outer box. The shell configures
content as outer size minus twice the inset. The inset is `border` on every
view, focused or not, in every mode, so focus and mode changes never send a
new size (ADR 0018). Compiled `border` is 1; `focus-border` is obsolete and
ignored. A non-normal mode paints the focused border with the urgent color.

`animation-ms` defaults to 0, so sheet and workspace switches do not start a
timer. A positive value lerps position only, on a 16 ms timer that stops when
the move finishes. A hidden view's scene tree is disabled where it already
sits. It is not moved to the layout origin, and it is not given a 0×0 size
configure. Showing it again jumps. Fullscreen and maximize requests are still
acknowledged. Overview mode grids non-hidden views on the focused workspace.

## Clipboard and primary selection

This system and each jail have a clipboard and a primary selection of their own
([ADR 0032](../ADR/0032-A-CLIPBOARD-FOR-EACH-JAIL.md)). Core has a table of
places, by the label of their clients, with the owner of each: a client ID, or
`KEPT` for a text that Hikaru has itself. It never has payloads.
`src/hikaru_clipboard.c` has the offers. The seat gets a stand-in
(`struct stand_in`) for the one of the place where the keyboard is, and
`hikaru_shell_enter_keyboard` exchanges them when the keyboard goes to another
place: first nothing, then the keyboard, then the new ones. It goes by the
focused surface. The focused client of wlroots is NULL as long as a program has
no seat, and set by wlroots itself later.

`wl_data_device` and `zwp_primary_selection_device_v1` set-selection
requests must come from the focused seat client with a valid serial while the
session is NORMAL. XWayland is the exception: wlroots XWM may take ownership
for a connected XWayland client without native view focus, still refused while
lock is not NORMAL. Unfocused native clients cannot take ownership. Clearing
the source, or disconnecting the owner, resets the Core owner. `hikaructl state`
reports `selection=` and `primary=` for the place of the window in focus (`-1`:
nothing, `-2`: a text that Hikaru has). Hikaru is not a clipboard manager.

`clipboard-take` and `clipboard-give` carry a text from one place to another.
Core has the phase (`struct hikaru_carry`: none, taking, taken, given), the two
places, and the length; `follow_carry` in the adapter does what it says. The
target of both actions is the client that has the keyboard, which the input
adapter fills in, so a layer-shell menu counts as well. `state` has `carry=`,
`carry_length=`, `carry_from=`, and `carry_from_color=`.

`src/hikaru_text.c` moves a text between Hikaru and another program with the
event loop: a receiver with a deadline and a limit, and senders that write as
fast as the other side reads.

wlroots 0.20 XWM requires an XWayland surface focused to read or write X11
selections; Wayland offers are delivered to the keyboard-focused client.
Pointer drags require a valid pointer or touch grab serial; they are refused
while locked (the source is destroyed). Over a surface of another place than
the drag is from the pointer has no focus (`hikaru_shell_pointer_withheld`). An in-progress drag is cancelled when
Core enters a lock phase. A live input protocol test transfers UTF-8 from
`start_drag` through `enter`/`drop`/`receive`, then proves an active drag is
cancelled on `ext-session-lock-v1` lock and a later `start_drag` while locked
is cancelled. A live XWayland clipboard test copies UTF-8 both ways through
xclip while xeyes holds X11 focus, then restores native focus for `receive()`.
See [XWayland selection](../ADR/0003-XWAYLAND-SELECTION-BRIDGE.md). The source of
an X11 program is on the seat as it is, because the XWM knows it by its
implementation. It ends when it leaves the seat, so `keep_x11_text` asks for its
text first.

`wl-copy` and `wl-paste` open a window to get the keyboard
([ADR 0010](../ADR/0010-SESSION-POLICIES.md#amendment-wl-copy-and-wl-paste-2026-12-30)).

## Input and text

Keyboard groups, XKB, repeat, pointer, touch, and tablet tools attach through
the input adapter. `pointer-accel` is a libinput speed from -1 to 1.
`pointer-accel-profile` is `adaptive` or `flat`. Either key is omitted until
set; touchpad tap, natural scroll, disable-while-typing, and middle emulation
stay touchpad-only. `click-method` is `none`, `button-areas`, or `clickfinger`.
`drag-lock` is on or off. Both apply to touchpads. `scroll-factor` is 0.1 to 10
and scales axis deltas in the compositor. `calibration` is six coefficients
from -10 to 10. `events disabled` uses libinput send-events and can be enabled
again on reload; the device stays on the seat. `map-to-output NAME` confines
that device's cursor to one output, and `none` clears it. An unknown name is
logged and does not clear a mapping. `resize-edge` is an inside margin, default
4 logical pixels. A left click there resizes a floating or maximized view.
Tiled and fullscreen clicks stay with the client. Compositor bindings are skipped while the focused surface
has an active shortcut inhibitor. `shortcuts-inhibit on` activates every
inhibitor. `fullscreen` activates one only while that view is fullscreen and
deactivates it when the view leaves fullscreen. `off` leaves inhibitors
inactive. The default is `on`. Pointer constraints are activated only by the input adapter
when the constrained surface has pointer focus. Locked constraints do not
update Core pointer coordinates and do not emit `wl_pointer.motion`; relative
pointer events are still sent. Confined constraints clip layout motion to the
constraint region, or to the surface box when the region is empty. Swipe,
pinch, and hold gestures on the cursor are forwarded to `zwp_pointer_gestures_v1`
while the session is NORMAL and no gesture of that finger count and kind is
configured. A configured gesture is not forwarded. On end, a swipe of at least
15 logical pixels runs the bound action. Pinch uses scale 1.15 and 0.85. The
sample binds three-finger swipes to workspace and sheet changes and leaves
pinch and hold unbound. An IM keyboard grab receives keys instead of
compositor bindings only while unlocked; Super+Tab and swipe are not forwarded
to the grab or gesture client while locked. A locked session neither forwards
a gesture nor runs its action.

Idle inhibitors on mapped, visible surfaces inhibit `ext-idle-notify-v1`.
Refreshing idle during inhibitor destroy skips the dying object, which is still
linked in wlroots. A newly mapped toplevel takes keyboard focus when no view
is focused, when it is a dialog whose parent is the focused view, or when its
client connected after `terminal` or `exec`. Other maps set `urgent` and leave
the keyboard. One launch credit is consumed by the next client connection, up
to eight pending credits. A failed spawn can still grant the next client.
`xdg-activation-v1` applies Core `FOCUS_VIEW` when the token names this seat.
A NULL seat sets urgent and does not move focus. Activation is refused while
lock is not NORMAL.

`window-rule APP_ID` may set `workspace NAME`, `sheet N` (1-based), and
`tiled` or `floating`. `APP_ID` may be `*` for any application. Optional
filters are `title TEXT` (a case-sensitive substring; quote a phrase) and
`type normal|dialog|any`. A dialog is a view with a parent. The rule still
needs a workspace, a sheet, or an arrangement. A title filter outranks a type
filter, which outranks an `app_id`-only rule. A later rule wins a tie. The
rule runs when `app_id`, title, or parent changes, and only when the new match
is more specific than the one already applied. A later Firefox title change
does not move a window that already matched a picture-in-picture rule. An
unfocused view is placed without switching the keyboard. A focused view
follows. Fullscreen and maximize are left alone. A tiled rule does not retile
a child. The same `app_id` with an unchanged title does not reapply. An
unknown workspace name rejects the file. Reload copies rules for future
changes and does not reapply them to existing views.

`text-input-v3` enter/leave is scoped to the focused surface's client.
`input-method-v2` is an external client; Hikaru does not implement an IME.
A second connection may bind the manager; extras receive `unavailable`.
Client codegen uses `protocols/input-method-unstable-v2.xml` because
wayland-protocols only ships input-method-v1.
IM popup surfaces sit in a scene subsurface tree and receive
`text_input_rectangle` from the enabled text-input cursor rectangle.
While lock is not NORMAL, the IM is deactivated, IM `commit_string` is not
relayed, IM keyboard-grab keys/modifiers are not forwarded, and IM popup
scene nodes are disabled.

## Locking

Core goes `NORMAL → LOCKING → LOCKED → UNLOCKING → NORMAL`. Locked or locking
sessions disable the common ordinary-content scene subtree and deny normal
client input. LOCKED waits for protected presentation on each active output;
[SEC](../SEC/CONTROLS.md#lock-acknowledgement-release-blocker) owns
the generation/sequence, opaque-fallback and cursor isolation contract. With no
output that shows anything it follows at once
([ADR 0028](../ADR/0028-CONSOLES-AND-RETURNING-OUTPUTS.md)).

Hikaru locks by itself ([ADR 0029](../ADR/0029-LOCK-WITHOUT-ITS-LOCKER.md)).
The key, `hikaructl lock`, `PrepareForSleep`, and the idle time all call
`hikaru_lock_request`, which goes to LOCKING first and then starts the
configured locker. It refuses when that program is not installed, because
nobody could unlock. Such a lock ends only with an unlock.

The locker is a client like others in `ext-session-lock-v1`, but Hikaru starts
it in a process session of its own and knows it by that when it connects
(`handle_client_created`). In LOCKING and LOCKED only that client may take the
lock, unless no locker is installed. `locker_timer` starts the program again
when it is gone (after 0, 0.5, 1, 2 ... 30 s) and kills one that runs for 10 s
without asking for the lock.

A client may also lock an open session by itself (`client_began`). Then
`locked` waits up to 1000 ms for its surfaces as well, and until `locked` its
death opens the session again, unless Hikaru was asked to lock meanwhile.

`idle-lock` seconds without input lock the session. Core holds the times and
decides (`hikaru_state_idle_lock_delay`); the lock adapter reads the clock and
has one timer, armed for the time that is left. Input only notes its time.
A mapped idle inhibitor on a visible surface holds the lock off until
`idle-lock-limit` seconds after the last input.

## Windows from jails

[ADR 0031](../ADR/0031-WINDOWS-FROM-JAILS.md) has the reasons.
`src/hikaru_jail.c` listens on one socket for each `jail` line of the
configuration and follows a reload. A client that connects gets its label in
`handle_new_client`: `hikaru_peer_place` asks the kernel where the process
runs, and `hikaru_jail_label` in Core weighs that against the socket. The label
stays with the client and is all that the rest goes by:

- `hikaru_global_filter` offers it the globals in `jail_may_see`.
- `hikaru_state_view_inset` is the border and the frame of a view.
  `place_frame` draws the frame, `frame_menu` that of a menu, which it also
  cuts; `clip_content` is always set for a view.
- `hikaru_state_view_may_take_focus` answers activation, fullscreen, and
  maximize. A connecting client from a jail does not use up the focus that a
  launch has announced.
- `handle_cursor_request` in the input adapter checks size and hotspot of its
  cursor, also when either changes later.
- `hikaru_table_has_room` counts it against half of each table.

## Menus, drags, and the seat

wlroots lets a menu (`xdg_popup.grab`) and a drag hold the seat and asks them
before it moves the focus or sends a key. Hikaru lets a program hold it while it
has the keyboard or the pointer (`may_hold_input`), ends the hold when the focus
moves to another surface, and takes everything back, fingers included, when the
session locks (`take_input_back`). Key bindings work over an open menu, not
during a drag. A window holds or confines the pointer only while it has the
keyboard. When the window in focus goes away, the one that had the focus before
gets it back.

## Diagnostics

`hikaructl` uses `$XDG_RUNTIME_DIR/hikaru-$WAYLAND_DISPLAY.sock` (mode 0600; the
kernel has to say that the peer has the same uid and runs where Hikaru runs,
`src/hikaru_peer.c`). Inspect commands dump Core; `clients` and `surfaces`
report lifecycle phases, and `jails` the sockets of jails. `lock` locks the session and starts the locker, or
answers `ERR no-locker NAME` when it is not installed. `reload`
applies the search-path file before the reply and reports `reload-applied` or
`reload-rejected`. A present invalid file is not skipped for a later path.
While the session is not NORMAL it answers `ERR reload-locked`: the file names
the next locker.
`action` applies an allowlisted Core action (the same pipeline as keyboard
binds) and reconciles the shell. `output-disable ID` and `output-enable ID`
apply Core output transactions and reconcile the backend; they are refused
while the session is not NORMAL. IPC never executes a shell command string.
Mutations are refused while the session is not NORMAL. hikaructl exits 1 when
a reply begins with `ERR`.
The prefix is accumulated across reads. Empty and non-newline-terminated
replies fail; sends handle partial writes and EINTR, and reads handle EINTR.
`tests/test_ctl_transport.c` injects deterministic transport faults without
network syscalls; `tests/test_ctl.py` checks real Unix streams where permitted.
The CLI does not yet validate a full response frame or impose its own deadline.
The server transport contract below bounds its connection lifetime.
`views` reports minimize, committed content-type, and a fullscreen video/game
scanout candidate. `input` reports `shortcut_inhibit=` when the focused
surface has an active keyboard-shortcuts inhibitor, `ime=` when an
`input-method-v2` client is bound, and `ime_grab=` when that IM holds a
keyboard grab. `security` reports `xwayland=disabled|unavailable|starting|ready`,
`capture_advertised=0`, and `screencopy=controlled`.
`renderer`/`damage`/`outputs`
include `scanout=` counted when a commit buffer is a client buffer outside the
output swapchain (0 on Pixman headless). wlroots 0.20 keeps the old
`prev_scanout` flag private. `renderer` ends with `drawing=gpu` or
`drawing=software` and `gpu_resets=`, the number of renderers lost so far.

## XWayland and DISPLAY

Inherited `DISPLAY` is unset before adapters start. If XWayland is created,
`$DISPLAY` is set to the reserved server name immediately (lazy start still
waits for the first X11 client). Destroy or create-failure leaves `DISPLAY`
unset. Terminal, named `exec`, and autostart processes are started
with `posix_spawnp` or `posix_spawn`, the locker (Locking, above) and commands
that may copy the screen with `fork`, `setsid`, and `execve`, and all are
reaped by the specific PID Hikaru
recorded. The compositor does not `waitpid(-1)` on SIGCHLD, which would reap
wlroots' XWayland intermediate fork. See
[session DISPLAY decision](../ADR/0002-SESSION-DISPLAY-AND-SPAWN.md),
[external launch](../ADR/0004-EXTERNAL-LAUNCH-AND-CONTROLLED-CAPTURE.md), and
[XWayland selection](../ADR/0003-XWAYLAND-SELECTION-BRIDGE.md).

## IPC transport

The IPC adapter owns up to 16 live client records, each with a nonblocking,
close-on-exec Unix socket, read/write event source, one absolute 2000 ms timer,
a 255-byte request limit, and a 512 KiB reply buffer. Listener work is also
bounded to 16 accept attempts per dispatch. No recurring timer remains after
all clients disconnect. Permission/peer checks run before a record is admitted.

Each connection carries one request completed by write EOF: clients send all
bytes, call `shutdown(fd, SHUT_WR)`, then read the reply to EOF. The one
exception is `subscribe` (ADR 0023): after `OK subscribed` the connection stays
open without a deadline and receives `changed\n` once per event loop pass in
which Core changed (an idle source armed by the shell's `published` signal and
the output adapter's `changed` signal). At most 8 of the 16 connections
subscribe. A subscriber has no read interest; a short write is completed
before the next line, a full socket keeps the pending line (one unread
`changed` already says enough), and a gone peer is dropped on hangup or on the
next write. hikaructl already
uses this sequence. An optional final LF/CRLF (or CR) is accepted; a newline by
itself does not complete a request. Other clients must half-close their writes.
Empty/whitespace-only, NUL, embedded control/newline, and oversized requests are
rejected before parsing/actions. Fragment boundaries do not affect execution.

Replies resume on writability after short writes/EAGAIN; EINTR is retried and
MSG_NOSIGNAL prevents peer disconnect from terminating the compositor. Timeout,
transport failure and teardown remove both event sources, close the descriptor
and free its record. Excess clients are closed. The deadline covers request and
reply together and is not extended by slow traffic. Transport expiry may return
no reply or an incomplete reply; it does not roll back an accepted Core action.

Reload executes before its result is formatted. Deferred terminal/locker/stop
hooks run once when the accepted request is finalized, even if reply delivery
fails; compositor teardown discards pending hooks. Do not automatically retry
mutating commands merely because the reply was lost. Command handlers and reload
are still synchronous; a connection timer does not bound arbitrary handler work.

`tests/test_ipc_transport.c` uses real Unix sockets and Wayland event sources,
with narrow send fault injection for deterministic EINTR/EAGAIN/short writes.
It also checks real kernel backpressure, fragmented requests, invalid frames,
capacity/expiry, disconnected receivers and teardown. `test_runtime.c` keeps a
silent IPC connection while exercising Wayland roundtrips, surfaces, xdg windows
and frame callbacks. CI results are recorded in [the gate ledger](../STATUS/GATES.md).

## Content type

`wp-content-type-v1` is a Hikaru-owned global. `set_content_type` is pending
until the surface commits, then Core `view.content_type` is updated. Destroying
the content-type object pending-resets to none on the next commit. This is a
hint, not a compositor policy change and not a scanout guarantee.

## Reload transaction gap

Status: the reviewed live-mutation defect is fixed at `dbddca54` (2026-09-16).
`hikaru_config_apply_state` applies the candidate to a copy of Core, validates
all capacity/name/layout changes and final invariants, then publishes once.
A late failure leaves live Core byte-for-byte unchanged. Existing workspace and
sheet identities are retained; configuration renames by position and adds missing
entries, without deleting occupied contexts or their marks.

Runtime first loads and validates the candidate. A keymap is built before any
Core mutation when `xkb-layout`, `xkb-variant`, or `xkb-options` differ. A name
that does not build rejects the reload and leaves the session unchanged. A
keymap that builds is installed after Core preparation. If that install fails,
the previous Core is restored and the new keymap is released. Repeat rate and
delay remain reloadable and update actual keyboards without rebuilding a keymap
when the XKB fields are unchanged. After a successful keymap install, runtime
publishes config, applies repeat, and reconciles the shell before reporting
`reload-applied`.

Integer settings require a complete in-range numeric token. Configuration files
must be regular files no larger than 65536 bytes, with no embedded NUL; symlinks
to regular files are allowed. Nonblocking open prevents a FIFO from waiting for
a writer. Reads detect size changes and errors. Filesystem work remains
synchronous: a byte bound is not a deadline for slow storage.

Config regressions cover late aggregate sheet-capacity failure and exact state
preservation, malformed/overflowing numbers, NUL/oversized/non-regular files and
reload scope. Headless session tests reject an unknown keymap name alongside
other changes, retain workspaces/sheets/marks, complete a Wayland roundtrip,
and subsequently accept a valid reload. A layout name that builds is no longer
in that rejection list. Input tests preserve keymap/XKB-state identity and held
Shift across repeat changes for two keyboards and their group. E17 in
[the gate ledger](../STATUS/GATES.md) records full CI. The live keymap install
path was not compiled in the environment that lacks wlroots 0.20.
Real keyboard layouts and reload on the deployment machine remain acceptance work.

## Multi-output transaction gap

Status: the reviewed numeric-only test and partial-apply defect is fixed at
`8b41f55b` (2026-09-17). Output-manager requests first prepare/finish all requested
heads on a private Core copy and validate the resulting geometry. Duplicate,
invalid or unsupported heads reject without publishing any Core change. Requests
that enable adaptive sync on a head which does not support it reject before a
backend test rather than reporting success. A supported adaptive-sync change
is committed with the rest of that head. Disabling the output keeps the stored
desire for the next enable. A profile commit that fails with the bit set is
retried once without it. An output-management request is not retried.

Each head gets an initialized pending backend state and a saved previous state.
All `wlr_output_test_state` calls precede the first `wlr_output_commit_state`.
A protocol `test` returns after that phase, with no Core publication or commit.
Apply commits only heads requiring hardware changes; position-only changes stay
staged too. Core and the derived layout are published once all commits succeed.

If a later commit fails, earlier successful commits are restored in reverse
order. The failed commit itself is atomic according to the pinned wlroots
`wlr_output_commit_state` API. Live Core remains unchanged and layout is reconciled back to it. A previously
disabled output is disabled again, with its old scale/transform restored; wlroots
forbids modesetting a disabled output, so its dormant backend mode cache may
retain the attempted mode until the next enable. Core retains the previous
intended mode, which is applied on re-enable. No active display uses that cache.

If any rollback fails, the output adapter enters its failure state and terminates
the Wayland display; runtime exits with failure. It never reports the request as
successful or continues rendering from a falsely restored Core state.

This is staged publication with compensating per-output commits, not a physical
multi-output atomic modeset. Per-head tests cannot reserve shared GPU resources,
and commits/rollback can briefly disrupt outputs or expose intermediate output
metadata to wlroots clients. Physical failure recovery remains a deployment gate.

E19 records 18/18 debug/sanitizer CI suites. `test_output_transactions.c` uses
real headless outputs and production manager callbacks, with narrow backend
failure injection and reply observation. It covers backend rejection after valid
numeric input, test purity, late numeric rejection, unsupported adaptive sync,
second-head commit failure, restored geometry, one-time Core/layout publication,
position-only staging, disabled-output rollback/re-enable and terminal rollback
failure. It does not emulate DRM resources or claim a wire-client/hardware test.

## Named commands and autostart

`exec NAME argv...` stores a bounded command: at most 16 names, 8 arguments,
64 bytes each. `argv[0]` and later tokens must be unqualified basenames.
Shell metacharacters, slashes, and command substitution are rejected at parse
time. A `bind` of `exec NAME` stores the command index; the input adapter
looks up that argv and calls `posix_spawnp`, or starts it in a process session
of its own when a `capture` line names it. IPC `action` cannot select
`exec`. A missing executable logs `Hikaru: cannot launch %s (%s)` and is not
replaced with another program. Compiled defaults name `launcher`, `browser`,
`screenshot`, `brighter`, and `dimmer`. Additional names are ordinary
configuration entries. Hikaru does not special-case any terminal application.

`terminal` and `locker` remain single unqualified names. `autostart` is either
one absolute path with no `..` segment, executed with `posix_spawn` (the kernel
honors a shebang), or one unqualified basename. It runs once, after
`WAYLAND_DISPLAY` is exported. The flag is set even when spawn fails, so reload
does not start it again. Compiled defaults leave autostart empty. The sample
configuration starts `hikaru-autostart` so a copied daily config launches wbg,
Stasis, and mako after the Wayland socket exists. Missing helpers are logged.
Mako is not a compositor protocol. The dismiss command is an ordinary named
`exec`.

## Directional focus, movement, and resize

Focus left/down/up/right chooses the visible view whose presentation center is
in that direction. It is not focus-next or focus-previous. Tiled movement swaps
`tile_order` with the spatial tiled neighbor. Floating movement shifts stored
geometry by 24 logical pixels. It may pass the usable edge until 64 pixels of
it remain inside (ADR 0022); when its center reaches another output it joins
that output's shown workspace and sheet. Fullscreen and maximized movement
return false. Up or down on a full-height tiled column returns false.

`Super+r` enters resize mode and stays there. Escape returns to normal mode.
`h`/`l` change width by 10 logical pixels and `j`/`k` change height by 10.
Floating windows modify geometry, with a 64-pixel minimum, then clamp inside
the usable area.
Tiled windows in split layout adjust `tile_span` against the horizontal
neighbor, also with a 64-pixel minimum. Tiled `j`/`k` return false in split:
that layout is columns. Adaptive grid exchanges 10 logical pixels with the
neighbor on that axis and both windows stay tiled. A grid axis with no
neighbor, including a single tiled window, detaches that view to floating and
resizes the outer box. Pointer move and resize grabs still float the window.
Fullscreen and maximized views are not resized in this mode. New floating
windows are not rearranged when another client maps.

## Several outputs and portrait panels

Each new output takes the lowest unused workspace. With the compiled defaults
that is a different workspace per output until four are in use. A further
output shares workspace 0 only when every workspace is already shown. Views of
one workspace are presented on one output: the focused output if it shows that
workspace, otherwise the first output that does.

The first modeset copies the backend transform and a valid backend scale. A
portrait panel is commonly a landscape mode plus transform 90 or 270. Logical
width and height swap for 90, 270, flipped-90, and flipped-270, then divide by
scale. Packed layout places the next automatic output to the right of that
logical box, top-aligned. An output placed above or below another uses an
explicit position (`x`/`y` from wlr-output-management).

Switching to a workspace that an enabled output already shows moves focus to
that output and leaves every assignment unchanged. A workspace that no enabled
output shows is placed on the focused output, which is the single-output
behavior. A disabled output does not count as showing its workspace.

Pointer motion, outside a move or resize grab and while lock is NORMAL, focuses
the output under the cursor and that output's workspace. It does not retarget
a window on the same output. `focus-left` / `focus-down` / `focus-up` /
`focus-right` can move to a visible window on another output when that window
lies fully past the current edge and still overlaps the other axis. If no such
window exists, focus moves to an empty neighboring output. From an empty
output the same keys move back. Keyboard focus that lands on another output
moves the Core pointer onto that output, so the next pointer event does not
immediately return to the previous head. A move or resize grab does not warp
the pointer. Lock does not follow the pointer onto another workspace.

The adaptive grid uses the destination output's logical usable area, so two
tiled windows on a 1080×1920 logical box stack vertically. Physical hotplug,
panel orientation, and mixed-scale seats remain unvalidated.

## Output profiles

`output NAME ...` is configuration data. `NAME` is a connector (`DP-1`,
`HDMI-A-1`, `eDP-1`) or `*`. A named profile replaces `*` for that connector;
omitted fields are not filled from `*`. The last line for one name replaces
the earlier line when both lines have an empty serial. `serial TOKEN` matches
the backend EDID serial before the connector name, including after the cable
moves. That profile does not apply to a different panel on the same connector.
The last line for one serial replaces the earlier line. A `*` line with an
empty serial is the fallback. See [ADR 0009](../ADR/0009-DESKTOP-OUTPUT-PROFILES.md)
and [ADR 0010](../ADR/0010-SESSION-POLICIES.md).

On hotplug the base is the preferred mode, the backend transform, and a valid
backend scale. On reload the base is that output's current Core configuration,
so an omitted field is not reset to the preferred mode. A profile may set
`mode WxH` or `mode WxH@Hz` (Hz stored times 1000; omitted Hz matches any
refresh of that size), `position X,Y`, `scale`, `transform`, `enable` or
`disable`, and `workspace NAME`.

`disable` cannot be the first prepare while the output is still `CREATED`, and
it cannot change mode, refresh, scale, or transform in the same prepare. Those
cases commit the desired mode enabled, then commit that same mode disabled.
The enabled commit can flash. An invalid overlay is logged. On hotplug Hikaru
then tries the backend base. On reload that output is left as it was. One
rejected head does not fail the reload. An unknown workspace name is logged
after the mode commit and does not change assignment.

A desktop monitor rotated on a stand stays `normal` until a profile or
wlr-output-management sets a transform. A laptop panel that already reports
90 or 270 keeps that transform when no profile field overrides it. Connector
names are not stable EDID identities. No physical modeset is claimed.

## Layer shell, screencopy, and output power

Layer surfaces live in four scene trees under the ordinary content tree, so
they are disabled with the rest of client content while locking or locked.
NULL output is assigned to the focused output, otherwise the first output,
before the layer surface is returned. Arrange runs on the initial commit or
geometry state, on output changes, and on lock changes. Exclusive-zone insets
are written into Core and subtracted from the usable area. From below, the
order is background and bottom layers, tiled and floating windows, the top
layer, a fullscreen window, and the overlay (`hikaru_shell_restack`,
`tests/test_panels.c`). While a menu in the top layer has the keyboard, that
layer is above a fullscreen window, too. An exclusive
keyboard layer takes seat keyboard focus while it is mapped and lock is
NORMAL. A click on a layer that wants keyboard focus enters that surface when
no exclusive layer holds the keyboard.

Screencopy is a Hikaru-owned `zwlr_screencopy_manager_v1` version 3. The wlroots
manager has no authorization hook, so that global is not created. Readback uses
`wlr_texture_from_buffer` and `wlr_texture_read_pixels`.
Copies are SHM only. `capture_output` fails immediately when lock is not
NORMAL, the client may not copy the screen, the output is disabled, or the
output is unknown; the same is asked again before the pixels are copied.
`hikaru_state_may_capture` decides: by the policy (`capture` in the
configuration) and by the grant that a client gets when it connects from the
process session of a named command
([ADR 0030](../ADR/0030-WHO-MAY-COPY-THE-SCREEN.md)). `capture_advertised`
stays false. Security-context clients cannot bind the global. `overlay_cursor`
is accepted and the cursor is not composited. Frame flags are 0. Y-invert and
DMA-BUF are not claimed. A headless Pixman client received `buffer` and
`ready` while unlocked, and `failed` after lock, before a buffer.

Output power uses `wlr_output_power_manager_v1`. `set_mode` and
`hikaructl output-power off|on` toggle Core `powered` on each output. They do
not use the logical enable/disable transaction, they do not steal workspaces,
and they are allowed while locked. The backend enable bit is `ACTIVE &&
powered`. `output-disable` and `output-enable` stay refused while locked.
Physical panel power is not certified by the headless tests. See
[ADR 0007](../ADR/0007-OUTPUT-POWER-VS-ENABLE.md).

## Idle, logind, and suspend helpers

`hikaru-autostart`, `hikaru-screenshot`, `hikaru-lock`, and `hikaru-suspend`
are external scripts installed to the bindir. They are not a second idle
daemon. Hikaru itself has the one timer of `idle-lock` (Locking, above), which
is off in the Linux sample. Stasis, when autostart runs, uses sequential
timeouts: lock at 300
seconds, display off 300 seconds later (10 minutes cumulative), and
`hikaru-suspend` 1200 seconds after that (30 minutes cumulative).
`hikaru-suspend` checks `hikaructl security` once and refuses unless
`lock=locked`. Spawning waylock is not a completed lock.
`data/stasis.rune` is the laptop plan and includes that suspend step.
`data/stasis.desktop.rune` is lock and display-off only. Autostart does not
switch files by chassis. A desktop copies the desktop file to the stasis path
or sets `HIKARU_STASIS_CONF`.

When libsystemd is present, `hikaru_logind` watches the system bus. While Core
is NORMAL it holds a login1 `sleep` delay inhibitor. `PrepareForSleep(true)`
locks the session. `PrepareForSleep(false)` logs resume and does
not unlock. `SetLockedHint(true)` runs only after Core LOCKED (protected
presentation). Returning to NORMAL clears the hint and takes a new delay
inhibitor. Locker death while LOCKED leaves the hint set. Stasis
`prepare_sleep_command` is `None` so it does not race the compositor lock
request. Without libsystemd the compositor logs that lock-hint and delay
inhibit are off.

Lid-close handling remains logind configuration (`HandleLidSwitch=suspend` in
the example drop-in) and is a release blocker until a physical test records it.
Stasis is not configured to suspend on lid.
