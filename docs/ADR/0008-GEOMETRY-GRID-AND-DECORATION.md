# ADR 0008 — Outer geometry, server-side decoration, and Adaptive Grid

**Status:** Accepted
**Date:** 2026-09-22

## Context

Physical use on a minimal Arch laptop showed five defects: floating windows
that shrank after they left the tile, a visible frame, application titlebars
from decoration negotiation, tiled windows that overlapped once enough of them
were open, and an apparent horizontal slide of the desktop on Super+1 /
Super+2. There is no scene animation system in Hikaru.

## Geometry contract

`view->width`, `view->height`, `floating_x`, and `floating_y` are the outer
floating box, including any compositor border. `committed_width` and
`committed_height` are the client's xdg window geometry (content). Tiled,
maximized, and fullscreen rectangles are computed by presentation. They are
not written back into the floating box.

`hikaru_border_inset()` is 0 when the configured border is 0, greater than 32,
or `2 * border` does not fit in the outer box. Otherwise it is the border
width. The shell configures content as outer size minus twice that inset.
Popup unconstrain bounds use the same inset, because the content scene node
sits inside the outer tree.

`floating_valid` means an intentional outer box exists.

- Tiled to floating, with no saved box: snapshot the current presentation
  rectangle and set `floating_valid`. Do not reset to 640×480.
- Floating to tiled: return to layout-managed geometry and keep the saved box.
- Tiled to floating again: restore that box.
- Leaving maximized or fullscreen does not snapshot the fullscreen rectangle
  over a saved floating box.

`hikaru_state_view_commit_content` records content size and min/max. A
non-floating commit does not change the outer box. A floating commit with
`floating_valid` never shrinks that box. It may grow so the content can meet
the client's minimum, then `hikaru_clamp_floating` runs. The same commit
repeated is idempotent. A maximum is recorded and is not used to shrink.
A floating commit before any intentional box sets the outer size to content
plus twice the border, grown to the minimum.

This is the HIK-001 fix. With `border 2`, the shell configured content as
outer minus `2 * border`, and the commit path stored that content size as the
next outer box. Each commit shrank the window by twice the border. Border 0
could still shrink if a smaller commit was adopted as the outer box.

## Decoration and border

Compiled defaults use `border 0`. The daily samples set `border 2`, one width
for tiled and floating windows. A positive border remains a configuration
value. Focus, urgency, and border colors stay. Hikaru does not draw a
titlebar, shadow, corner radius, or blur.

`xdg-decoration` is answered with
`WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE` after the decoration object
is initialized. Server-side mode means the client should not draw its own
window frame. Hikaru still draws no titlebar. A configured border is a frame
around tiled and floating windows, not a titlebar. This does not remove an
application-owned GTK header bar or browser chrome, and it does not crop the
surface or force fullscreen.

Ghostty can still draw its own frame. The optional user setting is
`window-decoration = none` in Ghostty's configuration. Hikaru does not write
that file.

## Adaptive Grid

`HIKARU_LAYOUT_GRID` is the default for new sheets, compiled configuration,
and `data/hikaru.conf`. `layout-cycle` is split, stack, full, grid, scroll,
then split. Super+Alt+s, t, f, g, and c select those layouts on the focused
sheet. Split, stack, full, grid, and scroll remain selectable.

The grid uses the usable logical rectangle: output logical size, minus outer
gaps and layer-shell insets. Scale enters only through that logical geometry.
Tiles are ordered by existing `tile_order`, then view index. Titles are not
a sort key.

`HIKARU_GRID_MIN_TILE` is 160 logical pixels. Each axis accepts as many slots
as fit at that minimum. The page capacity is the product, at least one. The
anchor slot is the focused tiled view on this sheet when one exists, otherwise
`sheet->grid_anchor_id`. The page is `anchor_slot / capacity`. Windows that
do not fit stay on the same sheet. They are not moved, minimized, destroyed,
or floated. Focus-next and focus-previous include those tiled views, and
focus moves the anchor so the focused tile is on the visible page. Destroying
the anchor clears it. There is no page indicator.

Column count minimizes `|tile_width - tile_height|`, plus a penalty of
one quarter of the shorter usable side for each empty cell. Candidates that
meet `HIKARU_GRID_MIN_TILE` on both axes win over candidates that do not,
when any candidate fits. The last row uses only the windows it has and
stretches them across the full width, so a balanced row does not reserve an
empty cell. Integer remainders go to the first tiles. One tiled window uses
the usable area and is not marked fullscreen. Fullscreen and floating stay
outside the grid.

Keyboard resize of a grid tile moves 10 logical pixels to or from the
neighbor on that axis. The other tiles on the row or column keep their size,
and every window stays tiled. An axis with only one cell, including a single
tiled window, detaches that view to floating and applies the same 10-pixel
change to the outer box. Split `h`/`l` resize is unchanged. Split `j`/`k`
still does nothing. Floating resize is unchanged.

## Wide panels

A usable area wider than 16:9 (`HIKARU_GRID_WIDE_NUM` / `HIKARU_GRID_WIDE_DEN`)
is an ultrawide or a 32:9 band. One tiled window is centered at that ratio
instead of stretching across the panel. 3440×1440 yields a 2560×1440 column.
3840×1080 yields 1920×1080. 5120×1440 yields 2560×1440. A 16:9 panel, including
1920×1080 and 2560×1440, still fills. The window stays tiled. Fullscreen and
maximize still use the whole output. Keyboard resize of that single column
detaches it to floating at the centered box, then applies the 10-pixel step.

Several tiled windows still share the usable width. The empty-cell penalty on
a wide panel is one eighth of the shorter side, not one quarter, so five
windows on 3440×1440 use two rows instead of one row of full-height strips.
Two windows stay side by side at full height. The decision is the same bounded
loop as before. A wide panel does not add a timer, a thread, or a frame.
Clients are configured to the column, so a lone window is not asked for a
full 32:9 buffer. No idle CPU or memory figure is claimed.

If a client's minimum exceeds its tile, the tile is not enlarged and
neighbors are not overlapped. The client remains on the sheet and remains
focusable. The surface is not cropped. A client that ignores the configure
may paint outside its rectangle. Hikaru does not promise correct pixels for
every non-cooperative client. (Superseded by ADR 0022: tiled, maximized, and
fullscreen windows are now cut to their box.)

## Several outputs and portrait panels

A new output's first configuration keeps the backend transform and a valid
backend scale. Logical size swaps width and height for quarter-turn transforms
before dividing by scale. Packed outputs sit to the right of the previous
logical box. Explicit positions may stack one output above another.

Workspace switch focuses an output that already shows the target workspace.
It reassigns the focused output only when no enabled output shows that
workspace. Pointer entry focuses the output under the cursor without changing
which window is focused on the current output. Directional focus crosses to a
window or empty output that sits fully past the current edge. The grid is
unchanged: it consumes the logical usable rectangle, so a portrait box prefers
a vertical stack when that aspect is closer to square tiles.

Core tests cover a 1920×1080 output beside a transform-90 1920×1080 output
(logical 1080×1920 at x=1920), pointer entry, workspace focus without stealing,
a disabled output, and an output placed at y=1080. They do not drive a panel.

## Sheet and workspace switches

Sheet and workspace changes are immediate Core focus updates. There is no
transition, fade, or zoom. Presentation for an inactive sheet is not visible
and does not carry a layout position.

Reconciliation disables a hidden scene tree in place. It does not move that
tree to the layout origin. Moving a still-enabled tree to `(0, 0)` was the
horizontal jump: every outgoing window translated together, especially when
the output's layout x was not zero. Hidden toplevels still receive
activation, maximize, and fullscreen updates so a client request is
acknowledged, including when no output is configured. Their size and tiled
edges are left at the last real geometry, so an unaffected sheet is not
reconfigured to 0×0.

wbg is a layer-shell client. Sheet switches do not move it. A Core-only test
does not prove the pixels on the laptop. Physical confirmation is still
required. If a slide remains, record whether wbg is running, whether the
motion is one frame or continuous, and whether it happens with an empty
destination sheet.

## Wallpaper

Wallpaper stays outside Core. `hikaru-autostart` launches at most one `wbg`
with the image path and no scaling flag. dnkl `wbg` preserves aspect ratio
unless `-s`/`--stretch` is passed, and it rejects `-m`. Selection order:

1. `HIKARU_WALLPAPER` when it is an existing file.
2. `$XDG_CONFIG_HOME/hikaru/wallpaper`, or `~/.config/hikaru/wallpaper`.
3. `HIKARU_INSTALLED_WALLPAPER`, which the compositor sets to
   `{prefix}/{datadir}/hikaru/wallpapers/hikaru-main.png` only when the
   variable is unset. If that file is absent, autostart uses
   `../share/hikaru/wallpapers/hikaru-main.png` relative to the `hikaru`
   executable.
4. No wbg. The opaque compositor background remains.

The official file is `data/wallpapers/hikaru-main.png`. Meson installs that
file to `{datadir}/hikaru/wallpapers/hikaru-main.png`. A fresh install uses
it when the user has not set `HIKARU_WALLPAPER` or a personal wallpaper file.
The bytes are the supplied image, unchanged.

## Consequences

- AUTOMATED TESTED: repeated float commits at border 0 and border 2, grid
  counts and overflow, sheet and workspace switches that do not move stored
  floating geometry, decoration mode server-side, wallpaper helper priority.
- PHYSICAL VALIDATION REQUIRED: Ghostty, Firefox, a real panel, an external
  monitor, the visual sheet switch, and a screenshot of the installed wallpaper.
- Not a daily-driver certification.
