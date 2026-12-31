# Runtime Ownership and Output Reconciliation

Date: 2026-09-13
Status: Accepted for the current implementation, not a release certification.

## Context

The repository's existing C Core and model tests had no Wayland runtime. The
distribution originally provided wlroots 0.17.1 and Wayland 1.22.0. The first runtime
accepted protocol clients but had no managed output adapter. Array compaction
also renumbered identities, invalidating persistent references.

## Decision

- Extend the existing Meson project with one `hikaru` process. Core and the
  output adapter are private static libraries, so installation does not depend
  on an uninstalled project shared library.
- Keep wlroots headers out of Core. Pin the unstable adapter API boundary to
  `wlroots-0.20` `>=0.20.2,<0.21`. The 0.17 pin was retired after that migration
  compiled and passed the headless suite. A later generation still requires an
  explicit migration.
- Runtime owns Core, display, backend, allocator, renderer, seat, shutdown
  sources, and one output adapter. Runtime phases are STARTING, RUNNING,
  STOPPING, and STOPPED.
- The adapter owns output bindings/listeners, scene nodes, and output layout.
  A binding references a stable Core output ID, never a cached array index.
  wlroots owns the backend output object. Reconnect creates a new lifetime/ID;
  it is not persistent connector identity across compositor restarts.
- Use existing wlroots backend, allocator, scene, damage, and buffer APIs.
  There is no independent compositor event loop, render timer, or second state
  manager. Tests use the same adapter as the executable.

## Output Transactions

```text
backend detection -> Core DETECTED -> render resource setup -> Core CREATED
configuration request -> Core validation -> CONFIGURED or RECONFIGURING
    -> ChangeSet(output ID, serial) -> backend test/commit
    -> Core acknowledgement -> ACTIVE or DISABLED
    -> derived logical layout -> wlroots layout/scene -> damage -> frame
```

Committed configuration and pending configuration have distinct lifetimes.
Failed backend acceptance restores the prior state; stale serials and destroyed
IDs cannot complete a newer transaction. Repeated configuration produces an
empty ChangeSet and no backend commit. The legacy model-only convenience APIs
still synchronously acknowledge their changes; runtime configuration must use
the prepare/reconcile path instead.

Physical mode width/height remain separate from logical geometry. Core applies
rotation and scale, truncating positive logical dimensions to integer units,
and packs active outputs left-to-right in creation order. Scale is finite and
bounded to 0.25 through 8.0. Geometry arithmetic is bounded to avoid overflow;
actual backend modes and allocation limits are still validated by wlroots.
Refresh is in millihertz; zero means unspecified/backend preference. This is
output geometry support, not complete fractional application scaling.

Disabling cannot also change a committed mode or transform: apply such changes
when enabling instead. New outputs start on the default workspace unless focus
context restoration selects another. If the focused output disappears, Core
prefers a survivor already showing the focused workspace, otherwise transfers
that workspace to the oldest active survivor. The displaced workspace remains
intact. With no active outputs, workspace/sheet context survives but view focus
is cleared. A returning output restores an eligible view deterministically.

The renderer submits scene frames only when the output needs a frame or the
scene has damage. Submission and presentation counters are separate runtime
observations, not semantic ownership. A headless modeset or enable transition
may submit a temporary clear buffer before the subsequent scene frame. Tests
classify these separately; glitch-free physical modesets are not certified.

## Ownership and Failure

Destroy clients before output scenes, backend output resources, allocator,
renderer, and display. Remove listeners before their owners disappear. Startup
failure uses the same ordered cleanup. Backend output destruction removes its
Core identity and adapter resources and recomputes the surviving layout.

Invalid configuration, unsupported modes, duplicate names, and capacity excess
are rejected without advertising a new usable output. Irrecoverable layout
failure terminates the runtime with diagnostics; recovery from a backend that is
gone is not implemented. No claim of secure session recovery is introduced. A
frame the backend refuses was in this list until 2026-12-27; it is now tried
again, at most every 1.6 s
([ADR 0028](0028-CONSOLES-AND-RETURNING-OUTPUTS.md)). A lost renderer was in it
until 2026-12-31; it is now replaced ([ADR 0033](0033-A-GPU-THAT-IS-RESET.md)).

## Security Controls

| Purpose | Signals | Criteria | Consequence | Action |
| --- | --- | --- | --- | --- |
| Restrict local socket placement | XDG_RUNTIME_DIR and filesystem metadata | Absolute directory, owned by current user, no group/other access | Reject unsafe startup | Supply a private runtime directory; useful error on failure |
| Bound output state | Name, dimensions, scale, transform, ID/serial, capacity | Core validity and backend acceptance | Reject request or preserve prior state | Diagnose rejected output; do not publish partial activation |
| Preserve ownership | Destroy/loss signals and shutdown | Remove listeners/resources in owner order | Drop stale IDs; terminate if rendering integrity is lost | Test lifecycle; do not continue a failed renderer |

These controls are not session locking, capture authorization, IPC authorization,
or a full security review. There is no lock guarantee. Do not use this runtime
as a protected login session.

## Alternatives and Consequences

Replacing the Core or embedding policy in a separate wlroots example would
create competing implementations and was rejected. Targeting APIs unavailable
in the container would be unverifiable. Distribution versions enable immediate
integration tests but are not an endorsement of long-term dependency security.

The adapter's fixed-capacity output model and horizontal placement are explicit
initial policies, not a generic output management framework. Managed clients,
window layout, input, sheet derivation, and capture remain separate unfinished
slices. Ghostty-specific behavior is neither needed nor introduced.

## Evidence

## Managed Clients (2026-09-13)

The existing Core now owns bounded Client and SurfaceNode records with monotonic
IDs. SurfaceTree is derived from parent references and identifies its root,
client, and managed view; it is not a separately synchronized visible-surface
list. Toplevels reference their root surface. Popups/subsurfaces reference a
same-client parent; transient toplevels have a separate cycle-checked View
parent. Unmapping preserves View identity and marks; destruction invalidates
marks and repairs focus. Runtime destruction detaches listeners before releasing
records, and shutdown checks for remaining client/surface/view/mark references.

One shell adapter bridges wl_display client creation, wl_compositor surfaces,
xdg-shell roles, Core mutations, and the existing output scene. Core produces
initial floating placement and visibility; a separate scene container prevents
wlroots' role-map notifications from overriding Core visibility. Wayland and
wlroots retain protocol/buffer ownership. This is not a second compositor or
a replacement Core. xdg-shell headers are generated from installed protocol XML.

The standard data-device global is required for normal terminals. Selection
requests use wlroots' requester-serial validation plus a focused-seat-client
serial check and Core client ownership decision before reconciliation. The
Core stores only selection owner identity, never clipboard contents. No clipboard
manager is introduced. XWayland may own selection without native focus; see
[XWayland selection](0003-XWAYLAND-SELECTION-BRIDGE.md).

Tests initially cover ungrabbed popups and raw subsurfaces. Fullscreen/maximize
requests receive configure responses but are currently declined. Ghostty/foot
startup smoke tests do not certify input, locking, general application
compatibility, or real-display operation.

Core regressions and independent process/output tests pass in debug, optimized
release, and ASan/UBSan builds. GCC static analysis and staged installation were
also exercised. Physical monitors, application windows, nested compositors,
GPU failure injection, and suspend/resume were not validated. See
[gate evidence](../STATUS/GATES.md) and [commands](../../README.md).