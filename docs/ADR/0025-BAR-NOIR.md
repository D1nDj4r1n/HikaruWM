# hikaru-bar in noir, with its own icons

Date: 2026-10-07
Status: Accepted for the current implementation, not a hardware certification.
The rest of the session followed the bar's palette in
[ADR 0026](0026-SESSION-NOIR.md).
Supersedes: the look of [ADR 0024](0024-HIKARU-BAR.md) (Catppuccin Mocha
colours and Nerd Font icon glyphs). Everything else in ADR 0024 stays: one
output, a separate client, `subscribe`, the wake-ups, and drawing only on a
change.

## Context

The owner asked for a more noir style for `hikaru-bar` and to see what
Hikaru can make on its own instead of borrowing.

What the bar borrowed: its colours (Catppuccin Mocha, the session palette)
and its icons, which were glyphs of JetBrainsMono Nerd Font or Symbols Nerd
Font. Without one of those fonts every icon was a box, and the icons of one
font differ in weight and size, so they were centred by their ink box
rather than drawn to one grid.

Facts checked:

- The bar already draws its shapes (rounded boxes, the ZFS ring) as
  anti-aliased coverage masks from signed distances (`bar_render.c`), so
  icons need no new dependency.
- fontconfig returns a best match for any family, installed or not: with
  "JetBrains Mono" first and not installed, fcft took DejaVu Sans (seen in a
  snapshot), and the other names served only as fallbacks for missing
  glyphs. One pattern listing the families ("JetBrains Mono,JetBrainsMono
  Nerd Font,DejaVu Sans Mono,monospace") resolves to the first installed one
  (`fc-match`, and snapshots with and without JetBrainsMono Nerd Font).

## Decision

- **Own icons.** `src/bar/bar_icons.c` holds 34 icons as lists of shapes on
  a 24-unit grid: strokes with round ends, arcs, discs, rounded boxes and
  outlines, filled polygons, and erasing shapes that cut what came before
  (the ghost's eyes, the gap around the offline slash). A pixel's coverage is
  0.5 minus its signed distance in pixels, so every icon is sharp at any
  integer scale, and strokes are kept at least 1.2 pixels wide at small
  sizes. It is pure C with no pixman or Wayland, in the `hikaru_bar_pure`
  library with the model parser, and has its own unit test.
- **Noir.** Islands are ink (#0b0b0c, a faint sheen at the top) with a
  hairline edge and a deep shadow; text and icons are paper white (#f1eee8)
  and greys. Red (#e0283c) is the only colour and is kept for what needs the
  eye: the current sheet, an active input mode, a lost network, a ZFS pool
  not ONLINE or 90 % full, and one short line under the focused title. The
  current workspace is a white pill with ink icon and sheet marks. Light
  falls through blinds across the centre island: faint diagonal bands,
  brightest at its left end. Corners are tighter (9 px islands, 7 px pills).
- One code path lays out and draws each island: the renderer runs it once
  only measuring, for the island's width, then draws. The widths cannot
  drift from the drawing.
- Text fonts are one fontconfig family list; no icon font is loaded. Without
  any font the islands and icons are still drawn, without text.

## Alternatives rejected

- Keeping Nerd Font glyphs in grey: a font dependency for 34 symbols, boxes
  without it, and mixed weights.
- SVG icons through a library (librsvg, nanosvg): a parser and a dependency
  for a fixed set of simple drawings.
- Making the session palette noir (foot, tmux, mako, borders): not asked;
  the bar's colours stay in its code.
- A grain or vignette effect: texture with no information, drawn on every
  frame.

## Consequences

- `tests/test_bar_icons.c`: every icon at 14, 20, 48, and 64 px has ink
  within its box and differs from every other; bad arguments write nothing;
  the ghost's eyes are cut; house, arrows, grid, and play button are
  symmetric; the offline slash cuts the arcs. `tests/test_bar_session.c`
  now finds the white pill (a silver pill fails it), and follows the
  workspace switch both ways. Debug, ASan/UBSan, Clang, GCC release
  (`-Wpedantic -Werror`), and `-fanalyzer` builds are clean; valgrind of a
  scale-2 snapshot reports no error and no leak.
- Seen: snapshots at scale 1 and 2 with every state (mode, shown
  scratchpad, offline, degraded pool, no window, fullscreen badge) and a
  headless 2560x1080 Hikaru session with foot windows and the wallpaper.
- Not validated: the look on a real DP-1 monitor, fractional scaling
  (RUN/HARDWARE.md).
