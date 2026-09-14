# HIKARU — PRODUCT SPECIFICATION

## PURPOSE
This document defines the product-level behavior and architectural target for Hikaru.

It supplements [AGENTS.md](../AGENTS.md).

The product objective is a small, reliable, daily-usable Wayland compositor.

---

# 1. PRODUCT CHARACTER
Hikaru should feel:

- immediate
- quiet
- predictable
- spatial
- keyboard-driven
- minimal
- technically transparent
It should not feel like a desktop environment.

The compositor should disappear into the user's workflow.

---

# 2. USER WORKFLOW
Primary workflow:

```
login
→ Hikaru
→ terminal
→ Vim/Neovim
→ Firefox
→ workspaces/sheets
→ external monitor when needed
→ lock
→ suspend/resume
→ continue work
```
No launcher, panel or taskbar is required.

The terminal is the user's launch surface.

---

# 3. CORE OBJECTS
Required semantic entities:

```
Client
SurfaceTree
Surface
View
Workspace
Sheet
Group
Mark
Output
Seat
Focus
SecurityState
```
All must have explicit lifecycle and ownership.

---

# 4. CLIENT MODEL
Client represents a Wayland application connection.

A client may own:

- one or more surfaces
- toplevels
- popups
- subsurfaces
- related transient surfaces
A client must not be treated as a single window.

---

# 5. VIEW MODEL
View represents a managed application toplevel.

Typical View state:

```
identity
client
surface
mapped
focused
fullscreen
maximized
floating
workspace
sheet
groups
marks
geometry
constraints
visibility
stacking
activation
```
Derived information should be calculated rather than duplicated.

---

# 6. WORKSPACE MODEL
Workspace is a persistent user context.

Examples:

```
development
research
operations
communication
personal
```
A workspace may be associated with an output.

Output topology must not dictate workspace identity.

---

# 7. SHEET MODEL
Sheet is a distinct presentation/context of workspace views.

Changing sheet changes active context.

Sequence:

```
new sheet
→ visibility derivation
→ focus derivation
→ layout derivation
→ ChangeSet
→ reconciliation
→ damage
→ frame
```
No manual "visibility truth" should bypass sheet state.

---

# 8. GROUP MODEL
Groups express semantic relationships between views.

Group semantics must be explicit.

Do not copy undocumented Hikari assumptions.

Group state should not duplicate View ownership data unnecessarily.

---

# 9. MARK MODEL
Marks are stable symbolic references.

Examples:

```
mark a
jump a
clear a
```
Marks point to stable object identity.

Destruction invalidates marks safely.

---

# 10. FOCUS MODEL
Focus hierarchy:

```
Output
→ Workspace
→ Sheet
→ View
→ Surface/Popup
```
Only one authoritative focus state should exist.

Focus transitions must be reproducible.

---

# 11. OUTPUT MODEL
Each output has:

```
identity
connector
mode
refresh
scale
transform
logical geometry
physical geometry
workspace
frame state
damage
presentation
```
Output state survives hotplug events through explicit lifecycle transitions.

---

# 12. OUTPUT TOPOLOGY
Hikaru must be able to support:

```
single display
dual display
multiple displays
laptop + external
external display removal
external display reconnect
```
Removing an output must trigger deterministic reassignment of affected state.

---

# 13. GEOMETRY
Maintain separate concepts:

```
logical space
physical pixel space
surface space
buffer space
viewport
scale
transform
```
Fractional scaling must not require a structural redesign.

---

# 14. INPUT MODEL
Input path:

```
device
→ backend
→ event
→ input state
→ binding
→ action
→ Core
```
An Action is a semantic operation.

Examples:

```
focus next
move view
resize view
switch workspace
switch sheet
set mark
jump mark
lock
reload
```
Input bindings do not contain compositor logic.

---

# 15. MODES
Modes are state machines.

Example:

```
NORMAL
  ↓
MOVE
  ↓
NORMAL
```
The compositor must know which actions are legal in the current mode.

Invalid actions are rejected safely.

---

# 16. LAYOUT
Layout receives semantic state and produces desired geometry.

It must be deterministic.

It must be testable without a GPU.

---

# 17. RENDERING
Rendering must not continuously run.

Frame lifecycle concept:

```
state change
→ damage
→ frame scheduled
→ synchronization
→ render
→ commit
→ presentation
→ release
```
If there is no work:

```
idle
```

---

# 18. DAMAGE
Damage should be as localized as practical.

A small view change must not automatically imply full-screen work unless the rendering pipeline requires it.

---

# 19. DIRECT SCANOUT
Direct scanout is an optimization target.

It should become possible for safe fullscreen/video/game scenarios.

It must not dictate Core state design.

---

# 20. SYNCHRONIZATION
Explicit synchronization should be modeled as part of rendering and buffer lifecycle.

Never scatter synchronization assumptions across unrelated code.

---

# 21. CLIENT COMPATIBILITY
Daily driver compatibility should prioritize:

### Firefox

- windows
- popups
- dialogs
- fullscreen
- video
- scaling
- clipboard
- focus
- activation
- screen sharing/capture integration

### GTK

- windows
- menus
- dialogs
- scaling
- clipboard
- transient surfaces

### Qt

- windows
- menus
- dialogs
- scaling
- clipboard
- transient surfaces

### Terminals

- keyboard
- pointer
- selection
- clipboard
- resize

### Editors

- keyboard
- pointer
- clipboard
- focus
- multiple windows

---

# 22. WAYLAND FUNCTIONALITY
The product target includes reliable support for:

```
xdg-shell
wl_seat
keyboard
pointer
wl_compositor
wl_surface
shared memory
DMA-BUF
clipboard/data transfer
drag/drop
presentation
```
Additional compatibility should include, where justified:

```
fractional scale
viewport
xdg activation
pointer constraints
relative pointer
shortcuts inhibit
primary selection
text input
XDG decoration
tablet
gestures
```
Advanced/staging protocols must remain isolated.

---

# 23. SESSION LOCK
Session lock must be real security, not cosmetic UI.

Requirements:

```
secure transition into lock
no normal client interaction
no normal client visibility
secure unlock
secure failure behavior
```
Test:

- lock
- unlock
- client activity while locked
- lock client destruction
- output changes while locked
- focus events while locked

---

# 24. FAILURE HANDLING
Expected failures:

```
client crash
output removal
output reconfiguration failure
renderer failure
GPU issue
XWayland failure
bad config
bad IPC
protocol violation
resource exhaustion
```
Desired behavior:

```
detect
→ isolate
→ recover
→ report
→ continue
```
when safe.

---

# 25. OBSERVABILITY
`hikaructl` and logs should make it possible to inspect:

```
state
outputs
views
focus
workspace
sheet
groups
input mode
renderer
damage
security
configuration
```
Diagnostics should be local.

---

# 26. SECURITY CONTROLS
Important controls should document:

```
Purpose
Signals
Criteria
Consequence
Action
```
This includes:

- IPC validation
- session lock
- capture
- privileged operations
- configuration loading
- client lifecycle
- dangerous protocol interfaces

---

# 27. PERFORMANCE GOALS
Hikaru should minimize:

- idle CPU
- idle GPU
- wakeups
- memory
- frame scheduling
- unnecessary damage
- unnecessary I/O
Benchmark changes instead of assuming optimization.

---

# 28. BATTERY GOALS
The laptop workload matters.

Benchmark:

```
idle
terminal
Neovim
Firefox
video
fullscreen
workspace switching
external display
suspend/resume
```

---

# 29. DAILY-DRIVER QUALITY GATE
A release cannot be considered daily-driver ready until:

```
session startup works
normal applications work
focus works
keyboard works
pointer works
clipboard works
popups work
fullscreen works
multiple outputs work
scaling works
lock works
recovery works
diagnostics work
normal idle is quiet
```

---

# 30. LONG-TERM RULE
Never trade long-term maintainability for a quick feature.

Every architectural shortcut creates future maintenance.

Prefer a smaller correct design.

---

# 31. PRODUCT END STATE
The finished product should be:

```
small
fast
quiet
secure
predictable
Wayland-native
keyboard-first
battery-conscious
local-first
auditable
testable
maintainable
```
The target is not "many features".

The target is:

> a compositor good enough to live inside every day.
