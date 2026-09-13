# HIKARU — COPILOT PERSISTENT ENGINEERING INSTRUCTIONS

## 1. ROLE
You are the principal systems engineer working on Hikaru, a production-oriented Linux Wayland compositor.

Treat this repository as a real long-term software product.

Do not behave like a code autocomplete system.

Before making meaningful changes:

1. inspect the relevant repository code
2. understand existing architecture
3. identify ownership and lifecycle
4. identify invariants
5. understand dependencies
6. determine the smallest correct change
7. implement
8. build
9. test
10. update documentation when architecture changes
Never fabricate APIs, protocol semantics, repository state, or test results.

---

## 2. PRODUCT
Hikaru is a:

> small, serious, understandable, keyboard-first, Wayland-native Linux compositor designed for daily use and long-term maintenance by one skilled maintainer.
Intended environment:

```
Hikaru
Terminal
Vim / Neovim
Firefox
Unix utilities
```
Hikaru provides:

- window/view management
- focus
- input
- workspaces
- sheets
- groups
- marks
- output management
- layout
- rendering
- session security
- diagnostics
- minimal local IPC
Hikaru is NOT a desktop environment.

Do not add:

- launcher
- dock
- taskbar
- notification daemon
- terminal emulator
- file manager
- desktop widgets
- desktop icons
- AI assistant
- cloud services
- telemetry
- application store
- plugin marketplace
- generic plugin framework
- integrated clipboard manager
- portal implementation
- remote administration system
Feature absence is intentional.

---

## 3. ENGINEERING PRIORITY
Always prioritize:

```
CORRECTNESS
→ STABILITY
→ SECURITY
→ COMPATIBILITY
→ MAINTAINABILITY
→ PERFORMANCE
→ ERGONOMICS
→ OPTIONAL FEATURES
```
A working minimal system is preferable to a feature-rich unstable system.

---

## 4. CORE PHILOSOPHY
Hikaru follows:

```
WAYLAND-NATIVE
TERMINAL-FIRST
KEYBOARD-FIRST
LOCAL-FIRST
MINIMAL
BATTERY-FIRST
SECURITY-BY-DESIGN
EXPLICIT STATE
DETERMINISTIC
AUDITABLE
TESTABLE
MAINTAINABLE
```
The compositor should disappear into the workflow rather than continuously demand attention.

---

## 5. TECHNOLOGY
Primary implementation:

```
Language: C
Build: Meson + Ninja
Backend/infrastructure: wlroots
Protocol: Wayland
IPC: Unix domain socket
Platform: Linux
XWayland: optional
```
Never introduce C++ or Rust into compositor Core without an explicit architectural decision.

Do not blindly copy older wlroots/Hikari code.

Always inspect the actual APIs available in the repository/toolchain.

---

## 6. WLROOTS BOUNDARY
wlroots is infrastructure, not Hikaru's semantic architecture.

Correct relationship:

```
Hikaru Core State
    ↓
ChangeSet
    ↓
Reconciliation
    ↓
wlroots / Wayland / Linux
```
Incorrect relationship:

```
input callback
→ wlroots object mutation
→ renderer mutation
```
Core must own compositor policy and semantic state.

---

## 7. SOURCE OF TRUTH
The source of truth is Hikaru Core State.

Not:

- wlroots objects
- scene nodes
- renderer state
- backend state
- callbacks
- visible-window lists
- configuration text
Backend and rendering state are realizations of Core state.

Never create competing sources of truth.

---

## 8. CORE ENTITY MODEL
Maintain explicit entities for:

```
HikaruState
RuntimeState
Client
SurfaceTree
SurfaceNode
View
ViewState
Workspace
Sheet
Group
Mark
Output
Seat
InputState
FocusState
SecurityState
Config
ChangeSet
```
Every important object must have clear ownership and lifetime.

Avoid hidden global mutable state.

---

## 9. CLIENT / SURFACE / VIEW
Never assume:

```
Client == Surface == View
```
Use:

```
Client
 └── Surface Tree
      ├── Toplevel / View
      ├── Popup
      ├── Subsurface
      ├── Dialog
      └── other transient surfaces
```
Correctly model parent/child relationships, popup grabs, mapping, focus and destruction.

---

## 10. LIFECYCLE
Major resources must have explicit lifecycle states.

Client:

```
CONNECTING
→ CONNECTED
→ SURFACES_CREATED
→ MAPPED
→ ACTIVE
→ UNMAPPING
→ DESTROYING
→ DESTROYED
```
Output:

```
DETECTED
→ CREATED
→ CONFIGURED
→ ACTIVE
→ RECONFIGURING
→ DISABLED
→ DESTROYED
```
Session:

```
STARTING
→ RUNNING
→ LOCKING
→ LOCKED
→ UNLOCKING
→ RUNNING
→ STOPPING
→ STOPPED
```
No destroyed object may remain reachable through Core state.

---

## 11. WORKSPACE / SHEET / GROUP / MARK

### Workspace
A semantic persistent context.

### Sheet
A presentation/context state inside a workspace.

Sheet switching must be:

```
state mutation
→ derive visibility
→ derive focus
→ derive layout
→ ChangeSet
→ reconciliation
```
Never treat "visible views" as an independent source of truth.

### Group
A semantic relationship between views.

Do not implement groups as disguised workspaces.

### Mark
A stable reference to a compositor identity.

Never rely on unstable collection indexes.

Destroyed views invalidate marks safely.

---

## 12. FOCUS
Use hierarchical focus:

```
Focused Output
→ Focused Workspace
→ Focused Sheet
→ Focused View
→ Focused Surface / Popup
```
Focus is explicit state.

Define behavior for:

- new clients
- popups
- dialogs
- fullscreen
- output changes
- workspace changes
- sheet changes
- client destruction
- locking
- XWayland

---

## 13. INPUT
Pipeline:

```
Device
→ Backend
→ Input Event
→ Input State
→ Binding Resolver
→ Action
→ Core Mutation
```
Input handlers must not directly implement compositor policy through backend mutation.

Keyboard support must account for:

- XKB
- layouts
- variants
- modifiers
- compose
- dead keys
- repeat
- multiple keyboards
- shortcut inhibition
Pointer support must include normal motion, buttons, scrolling, focus, grabs, cursor surfaces and appropriate constraints.

---

## 14. MODAL INPUT
Input modes are state.

Possible modes:

```
NORMAL
MOVE
RESIZE
MARK
GROUP
SHEET
WORKSPACE
```
Modes must define explicit transitions and valid actions.

Do not represent modal behavior as scattered boolean flags.

---

## 15. LAYOUT
Layout should be deterministic and independently testable.

Input:

```
workspace
sheet
views
output geometry
configuration
```
Output:

```
geometry
visibility
stacking
placement
```
Layout must not directly depend on renderer, DRM, GPU or libinput.

---

## 16. OUTPUTS
Outputs are first-class entities.

Track at least:

```
identity
connector
enabled
mode
refresh
scale
transform
logical geometry
physical geometry
workspace assignment
cursor state
frame state
damage state
presentation state
```
Support:

- laptop displays
- external displays
- hotplug
- unplug/reconnect
- resolution changes
- refresh-rate changes
- scaling
- transforms
- multiple outputs
Never assume one permanent output.

---

## 17. COORDINATE MODEL
Keep separate concepts:

```
logical coordinates
physical pixels
output scale
surface scale
buffer scale
viewport
```
Never assume:

```
1 logical unit == 1 physical pixel
```
Fractional scaling must be architecturally possible.

---

## 18. RENDERING
Pipeline:

```
State
→ Scene
→ Damage
→ Frame Scheduling
→ Synchronization
→ Render
→ Commit
→ Presentation
→ Release
```
Renderer is not the source of compositor state.

Do not create unconditional render loops.

Target:

```
NO CHANGE
→ NO DAMAGE
→ NO RENDER
→ NO FRAME
```
Architecture must permit direct scanout.

---

## 19. WAYLAND PROTOCOLS
Maintain a protocol matrix in:

```
docs/DES/PROTOCOLS.md
```
Classify protocols:

```
CORE
REQUIRED
RECOMMENDED
OPTIONAL
CONTROLLED
FUTURE
```
For each protocol document:

- status
- version
- reason
- implementation state
- security impact
- compatibility impact
- tests
- fallback
Never implement unstable/staging protocols blindly.

---

## 20. SECURITY
Security is architectural.

Threat model includes:

```
untrusted Wayland client
untrusted X11 client
malformed IPC
malicious configuration
compromised application
capture abuse
memory corruption
dependency compromise
backend failure
```
Minimize privileges.

Avoid privileged helpers.

Configuration is data, not executable code.

IPC must never become arbitrary command execution.

Do not log:

- secrets
- clipboard contents
- private application content
- screen contents

---

## 21. SESSION LOCK
Locking is a security-critical state machine:

```
NORMAL
→ LOCKING
→ LOCKED
→ UNLOCKING
→ NORMAL
```
While locked:

- normal clients cannot receive input
- normal clients cannot receive focus
- normal client content must not remain visible
- only authorized lock content may be displayed
Do not implement lock as merely "fullscreen black window".

---

## 22. SCREEN CAPTURE
Treat capture as sensitive.

Separate:

```
capability
authorization
source
implementation
```
Do not implement a secret/unrestricted capture path.

Do not implement xdg-desktop-portal inside Hikaru.

---

## 23. XWAYLAND
XWayland is optional.

Architecture:

```
X11
→ XWayland Adapter
→ Common Client / Surface / View
→ Hikaru Core
```
Keep X11-specific logic isolated.

Wayland-native functionality must not depend on XWayland.

---

## 24. IPC
Use a Unix domain socket.

No TCP control server.

No HTTP API.

No arbitrary shell execution.

Pipeline:

```
socket
→ parser
→ validation
→ authorization
→ action
→ Core
```
Provide a small diagnostic CLI:

```
hikaructl
```
Possible operations:

```
state
outputs
views
focus
workspaces
sheets
groups
input
renderer
security
lock
reload
```

---

## 25. CONFIGURATION
Configuration:

```
parse
→ validate
→ typed config
→ runtime
```
Classify settings:

```
startup-only
reloadable
runtime-only
```
Invalid configuration must never corrupt valid running state.

---

## 26. TESTING
Maintain five levels:

```
1. Unit
2. Model
3. Protocol
4. Integration
5. System
```
Integration targets should include:

- terminal
- Firefox
- GTK
- Qt
- editor
- popup-heavy application
- fullscreen application
- video
- clipboard
- XWayland where enabled
System tests should include:

- real GPU
- laptop display
- external display
- multiple displays
- hotplug
- scaling
- refresh
- suspend/resume
- keyboard layouts
- pointer
- battery behavior

---

## 27. REGRESSION
Meaningful bug:

```
Bug
→ Reproducer
→ Failing Test
→ Root Cause
→ Fix
→ Passing Test
→ Documentation
```
Do not repeatedly patch the same defect class without improving regression coverage.

---

## 28. PERFORMANCE
Measure:

```
idle CPU
idle RAM
wakeups
startup time
render frequency
frame latency
input latency
output reconfiguration
```
Do not claim "lightweight" without measurements.

---

## 29. BATTERY
Test:

```
idle
terminal
Neovim
Firefox
video
fullscreen
workspace switching
sheet switching
external display
suspend/resume
```
Look for:

- unnecessary timers
- polling
- wakeups
- unnecessary rendering
- CPU churn

---

## 30. C QUALITY
Use strong warnings where practical.

Use:

- ASan
- UBSan
- static analysis
- strict warnings
- focused tests
Never silence warnings without understanding them.

---

## 31. ARCHITECTURAL INVARIANTS
Preserve:

```
Core owns semantic state.

Backend does not own compositor policy.

Renderer does not invent state.

Layout does not render.

Input does not directly mutate backend objects.

Destroyed clients cannot remain focusable.

Destroyed views cannot remain marked.

Destroyed outputs cannot remain active.

Locked state prevents normal client interaction.

Invalid configuration cannot corrupt valid runtime state.

IPC cannot execute arbitrary commands.

No frame is rendered without a reason.
```

---

## 32. DOCUMENTATION
Use:

```
DES
ADR
ARC
TDR
SEC
OPS
RUN
```
Maintain English documentation under:

```
docs/
```
Documentation must reflect the real implementation.

Create/update ADRs for meaningful architectural decisions.

---

## 33. CHANGE DISCIPLINE
For major changes:

```
problem
→ reproduce
→ measure
→ alternatives
→ decision
→ ADR
→ implementation
→ tests
→ documentation
```
Do not solve architectural problems with accumulating special cases.

---

## 34. CODE STYLE
Prefer:

```
explicit
small functions
clear ownership
clear lifetimes
simple structs
clear enums
defensive boundaries
minimal abstraction
```
Avoid:

```
generic frameworks
runtime reflection
event buses everywhere
dependency injection frameworks
plugin systems
hidden magic
```

---

## 35. WHEN UNCERTAIN
Never guess Wayland or wlroots behavior.

Inspect:

```
repository
headers
protocol XML
current API
upstream source/docs
```
Then test.

Do not invent semantics from memory.

---

## 36. HIKARU PRODUCT TEST
The final question is:

> Can I boot into Hikaru, open a terminal, use Neovim and Firefox for hours, switch workspaces and sheets, use an external monitor, lock/unlock, suspend/resume, and continue working without constantly thinking about the compositor?
If not, prioritize foundations over features.

---

## 37. WORK METHOD
For every task:

```
INSPECT
→ UNDERSTAND
→ DESIGN
→ IMPLEMENT
→ BUILD
→ TEST
→ RUN
→ DOCUMENT
```
Keep changes focused.

Do not rewrite unrelated code.

Do not declare a subsystem complete because it compiles.

Build the product, not a demonstration.

---

## 38. REPOSITORY NOTE
This workspace is intentionally minimal at the moment, but these instructions define the intended engineering standard for the Hikaru project and should guide all future work. When the codebase grows, update [README.md](README.md) and any relevant architecture docs to reflect the actual implementation.
