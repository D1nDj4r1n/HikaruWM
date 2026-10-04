# Pointer Window Move

Date: 2026-09-28
Status: Accepted for the current implementation, not a hardware certification.

## Context

Interactive move existed as `HIKARU_MODE_MOVE`, but a grabbed window was
presented through the same clamp as a resting floating window. A window near
the size of the output did not follow the pointer. There was no keyboard
binding that entered move mode, so `h`/`j`/`k`/`l` in that mode did nothing.
Super+Shift+h/j/k/l still nudges a floating window by 24 px or swaps tiled
neighbors. Borderless windows have no compositor titlebar, so a mouse drag
has to start from the compositor as well as from `xdg_toplevel.move`.

wlroots 0.20 clears seat pointer-button state when pointer focus changes.
A client move request can then fail the grab-serial check even though the
press was delivered.

`focus-follows-mouse` was absent. A night-light clock was absent; gamma was a
static temperature or an external client.

## Decision

- While move mode is active, the grabbed view is presented at its stored
  floating box, including past the usable edge. Leaving move mode clamps that
  view back onto the output. (Superseded by ADR 0022: it stays where it was
  dropped, with 64 pixels kept on its output.) Resize mode is unchanged. A fullscreen view
  cannot enter move mode. Leaving NORMAL lock clamps a move grab and returns
  to normal mode; pointer motion does not keep moving that view.
- Super+left drag focuses the view under the pointer and enters move mode
  without forwarding that press. Fullscreen is refused. A tiled or maximized
  view becomes floating on the first motion and keeps the grabbed size.
  Release returns to normal mode and clamps. Scroll and client cursor changes
  are ignored for the duration of move or resize.
- `xdg_toplevel.move` and resize accept the seat serial or the serial of the
  button press Hikaru delivered, so a focus change between the press and the
  request does not drop the grab.
- Super+Shift+r enters move mode. `h`/`j`/`k`/`l` slide the focused view by
  24 px as floating and do not swap tiles. Escape still leaves the mode.
  Super+Shift+h/j/k/l is unchanged.
- `focus-follows-mouse` defaults to on. Pointer motion focuses the view under
  the cursor when the session is unlocked, move or resize is not active, and
  no pointer button is held. `off` leaves click-to-focus.
- `night-light on` with `night-light-from`, `night-light-to`, and
  `night-light-temperature` selects the ramp inside that local clock window,
  wrapping midnight. Outside the window the effective temperature is 6500.
  A client `zwlr_gamma_control_v1` on the output still wins. The sample uses
  20:00 to 06:00 at 4000 K. One timer wakes at the next boundary and schedules
  a frame. It is not armed when night-light is off.

## Non-goals

Hikaru does not implement xdg-desktop-portal. Firefox screen sharing stays on
an external portal that binds the existing lock-gated screencopy global.
wlroots 0.20 scene has no Gaussian blur pass. `blur dim` remains unfocused
opacity 0.82. This slice does not add a shader.

## Consequences

Core coverage is in `tests/test_core_state.c`. Config coverage is in
`tests/test_config.c`. The input, shell, and output files that deliver the
drag, the serial fallback, and the night-light timer were not compiled in the
environment that lacks wlroots 0.20. Physical drag, focus-follows, and the
clock ramp remain unvalidated. Status stays NOT READY.
