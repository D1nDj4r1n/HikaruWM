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
boxes when they would overlap. Each packed output starts at the previous active
packed output's resolved right edge, including displacement around explicit
boxes. The calculation is derived, independent of query order, and bounded by
the eight-output limit. Disabled outputs reserve no space; explicit positions
remain unchanged, including intentional overlaps between explicit outputs.
Collision checks use widened arithmetic; an unrepresentable packed right edge
returns failure without writing the result. Model regressions cover discovery
order, disable/re-enable/removal, scaled and rotated obstacles, vertical edge
contact, and the signed coordinate limit. Physical monitor acceptance remains
outstanding. New outputs take the lowest workspace that does
not already have an output, otherwise workspace 0.

View presentation is derived from the active sheet, group hide, minimize,
arrangement, and lock phase. FULL layout shows one view. Minimize hides a view
and repairs focus; `FOCUS_VIEW`, mark jump, maximize, fullscreen, and float
restore it. Group toggle hides or shows the focused view's group; if that view
has no group, it restores the most recently listed hidden group.

## Input and text

Keyboard groups, XKB, repeat, pointer, touch, and tablet tools attach through
the input adapter. Compositor bindings are skipped while the focused surface
inhibits shortcuts. Pointer constraints are activated only by the input adapter
when the constrained surface has pointer focus.

`text-input-v3` enter/leave is scoped to the focused surface's client.
`input-method-v2` is an external client; Hikaru does not implement an IME.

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
binds) and reconciles the shell. IPC never executes a shell command string.
Mutations are refused while the session is not NORMAL. hikaructl exits 1 when
a reply begins with `ERR`.
`views` reports minimize, committed content-type, and a fullscreen video/game
scanout candidate. `renderer`/`damage`/`outputs` include `scanout=` from
wlroots `prev_scanout` after commit (0 on Pixman headless).

## Content type

`wp-content-type-v1` is a Hikaru-owned global. `set_content_type` is pending
until the surface commits, then Core `view.content_type` is updated. Destroying
the content-type object pending-resets to none on the next commit. This is a
hint, not a compositor policy change and not a scanout guarantee.
