# Hikaru Product Specification

This document is the repository-level product brief for Hikaru. It supplements the engineering rules in [.github/copilot-instructions.md](../../.github/copilot-instructions.md) and [AGENTS.md](../../AGENTS.md).

## Purpose

Hikaru is a small, predictable, keyboard-first Wayland compositor aimed at daily use. It should be quiet, reliable, and transparent rather than feature-rich or desktop-like.

## Product priorities

1. Correctness and stability over novelty.
2. Security and explicit lifecycle ownership over convenience.
3. Compatibility with Ghostty, Neovim, Firefox, and standard GTK/Qt workflows.
4. Deterministic state and clean architectural boundaries.
5. Measurable performance and battery behavior.

## Core architectural rules

- Core state is the source of truth.
- Renderer, backend, and callbacks are realizations of state rather than independent authorities.
- Input resolves to semantic actions, not backend mutation.
- Layout is deterministic and testable without a GPU.
- Workspace, sheet, view, output, focus, and security state must be explicit.
- Locking is a security state machine, not a cosmetic fullscreen window.
- No frame is rendered without a reason.

## Daily-driver target

The target workflow is:

```
login
→ Hikaru
→ Ghostty
→ Neovim / Vim
→ Firefox
→ workspaces and sheets
→ external monitor when needed
→ lock / suspend / resume
→ continue working
```

## Terminal compatibility

Ghostty is the default terminal and primary terminal compatibility target, not a
Hikaru dependency. Do not add application-specific APIs or workarounds. Its
validation matrix must cover startup/shutdown, multiple windows, keyboard,
repeat/modifiers, clipboard/selection, pointer/scrolling, resize/fullscreen,
focus, workspace/sheet movement, multi-monitor movement, scaling,
suspend/resume, and rapid creation/destruction. No such application validation
has been performed by the current headless runtime tests.

## Required semantic objects

- Client
- SurfaceTree
- Surface
- View
- Workspace
- Sheet
- Group
- Mark
- Output
- Seat
- Focus
- SecurityState

These should have explicit ownership, lifecycle, and invariants.

## Quality gate

A release is not daily-driver ready unless the compositor supports the basics of startup, focus, keyboard, pointer, popups, fullscreen, multiple outputs, scaling, lock/unlock, diagnostics, and quiet idle behavior.

## Output subsystem requirements

The output subsystem is a first-class part of core state. Each output must track identity, mode, geometry, workspace assignment, lifecycle state, and damage/reconfiguration state without standing in as a source of truth for layout or rendering.

Required lifecycle states:

- DETECTED
- CREATED
- CONFIGURED
- ACTIVE
- RECONFIGURING
- DISABLED
- DESTROYED

Required behaviors:

- Output creation is explicit and deterministic.
- Reconfiguration updates geometry and keeps the output in a typed lifecycle state.
- Disabled outputs must be isolated from active focus and layout logic.
- Destroyed output storage may be compacted, but surviving IDs must not change. Workspace assignment and focus must be repaired deterministically without destroying workspaces.
- Hotplug behavior must preserve explicit state transitions and avoid hidden global mutation.

## Implementation stance

The repository now has a core model and headless-tested runtime/output integration.
Follow [the gate evidence](../STATUS/GATES.md) for actual capabilities; neither
compilation nor a successful protocol roundtrip establishes daily usability.
The current owner-workflow scope, blocker order and source-backed WM/DE
comparison live in [DES/DAILY-DRIVER.md](../DES/DAILY-DRIVER.md).
