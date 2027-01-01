# Floating windows above tiles, tiles cut to their box, outputs are not frames

Date: 2026-10-04
Status: Accepted for the current implementation, not a hardware certification.
Supersedes: "The surface is not cropped" in
[ADR 0008](0008-GEOMETRY-GRID-AND-DECORATION.md) and
[ADR 0018](0018-HIKARI-WINDOW-PRESENTATION.md) for tiled, maximized, and
fullscreen windows; "Leaving move mode clamps that view back onto the output"
in [ADR 0014](0014-POINTER-WINDOW-MOVE.md).

## Context

The owner reported that windows cut each other vertically when they overlap,
behave oddly between screens, and that every screen acts as a frame for
floating windows.

Reproduced with foot 1.25 on a headless Hikaru with two outputs, and with a
test client, before any change:

- **Stacking.** The scene order was focus recency (`stack_rank`) alone. A new
  window gets a rank when it opens, and an unfocused new window (marked
  urgent) still outranks the window that has focus. Toggling the focused
  window to floating left it under the later tiled windows: it disappeared
  behind them, apart from the strips the tiles did not cover.
- **Overflow.** A tiled window that draws wider than its tile (a client
  whose minimum size exceeds the tile, such as a browser in a narrow column)
  was not cut. Its extra width covered a vertical band of the neighboring
  tile whenever it was higher in the stack.
- **Outputs as frames.** Every rest position of a floating window was
  clamped so the whole window lay inside its output's usable area. Dropping a
  window across a screen edge pushed it back; a keyboard move stopped at the
  edge and never reached the next screen.

wlroots 0.20 facts used (types/scene/subsurface_tree.c, xdg_shell.c):
`wlr_scene_subsurface_tree_set_clip` cuts every subsurface tree below the
given node, in the root surface's coordinates; `wlr_scene_xdg_surface_create`
makes the window's subsurface tree its first child and places popups after
it, and positions that tree at minus the window geometry.

## Decision

- Core's presentation now carries `stack_layer` (tiled, floating, fullscreen)
  and `clip_content`. Core sets them; the shell only realizes them.
- The shell orders windows by band, then by focus recency inside the band.
  Maximized windows are in the tiled band; floating windows and dialogs are
  above them; a fullscreen window is above both. Dialogs still follow their
  parent.
- Windows whose size the layout chooses (tiled, maximized, fullscreen, and
  the full and overview layouts) have `clip_content`: the shell clips the
  window's own subsurface tree to the configured content size, starting at
  its window geometry. Popups and menus are not clipped. Floating windows are
  not clipped; their size follows the client.
- A floating window may hang over its output's edge, onto a neighbor or off
  the layout. On each axis, `HIKARU_FLOAT_GRIP` (64) pixels of it, or all of
  a smaller window, stay inside the usable area, so it can be grabbed again.
  It is still no larger than the usable area. A newly opened floating window
  is still placed wholly inside.
- Dropping a pointer drag keeps the window where it was dropped (the drag
  already moved it to the output under the pointer). A keyboard move that
  puts the window's center on another output moves it to that output's
  shown workspace and sheet, in the same place on the screen; focus follows.

## Alternatives rejected

- Raising every newly opened window on map: changes focus-related stacking
  for all windows and still lets an older floating window sink.
- Cutting floating windows too: a dialog that grows itself would be cut; its
  border follows Core's size, which grows to the client's minimum.
- Clipping the whole xdg scene tree: it would also cut menus at the window
  edge.

## Consequences

- `tests/test_window_stacking.c`: real xdg windows on headless Hikaru, read
  back with screencopy. Against the previous build it failed at the floating
  check; with only the stacking change it failed at the overflow check.
- `tests/test_core_state.c`: bands and clip flags, a window hanging over an
  edge, the grip, a keyboard move onto the next output; the drag test now
  expects the window to stay over the edge.
- Not validated: GPU sessions with browsers and GTK windows (RUN/HARDWARE.md).
