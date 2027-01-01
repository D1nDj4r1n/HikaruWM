# Session Gaps: Scratchpad, Scroll, Overview, Gamma, Input

Date: 2026-09-27
Status: Accepted for the current implementation, not a hardware certification.

## Context

After the session policies in ADR 0010, the remaining daily-use gaps were a
scratchpad, a focus border, per-device pointer settings, a scroll layout, a
workspace overview, optional motion, a dim for unfocused windows, gamma for an
external night-light client, color-management advertisement, tearing for
fullscreen video or games, and a small set of allowlisted command names.

Firefox screen sharing stays out. Hikaru does not implement
xdg-desktop-portal and does not add a second capture path.

## Decision

- A scratchpad is two flags on a view plus `scratchpad_return_id` and
  `scratchpad_recent_id`. It is not a workspace and not a group. Super+minus
  stashes the focused view, shows the most recent stashed member as floating
  on the focused workspace and sheet, or stashes again and returns focus.
  A stashed view cannot take focus. Destroying the output that was showing a
  workspace stashes visible scratchpad members when no other enabled output
  still shows that workspace. Logical disable does not stash them.
- Superseded by [ADR 0018](0018-HIKARI-WINDOW-PRESENTATION.md) on
  2026-10-04: one border width for every window, `focus-border` obsolete.
  Original decision: `focus-border` defaults to 1 and is drawn inside the outer box of the
  focused view only. Compiled `border` stays 0. The daily sample sets
  `border 2`. Unfocused inset is still `border`. RESIZE mode paints the
  focused border with the urgent color and
  does not add width.
- `animation-ms` defaults to 0. A positive value, at most 1000, lerps view
  position for that many milliseconds on a 16 ms timer that is armed only
  while a move is in flight, then removed from the idle path. Size snaps.
  A view that was hidden jumps. Timer creation failure snaps.
- `blur off|dim`. `dim` sets unfocused window buffers to opacity 0.82 and the
  focused buffer to 1. wlroots 0.20 scene has no Gaussian blur pass. `off`
  restores opacity 1.
- `layout scroll` is one column per tiled view. A panel wider than 16:9 uses
  the same 16:9 column cap as the grid. The focused tiled column is centered
  and clamped. Columns with no overlap are not visible. Fullscreen and
  maximize still cover the output.
- Overview is an input mode, not a new workspace. It grids non-hidden views
  on the focused workspace and ignores sheet. Leaving it returns to normal
  mode and follows the focused view's workspace and sheet. Super+o toggles
  it. Escape already leaves any non-normal mode.
- `input NAME` stores tap, natural scroll, disable-while-typing, middle
  emulation, left-handed, accel, and accel profile. `NAME` is `*`, an
  unquoted token, or a quoted string. The last line for a name replaces that
  profile. Effective settings start from the global keys, then overlay set
  fields from `*`, then from the libinput device name. Mice still skip tap,
  scroll, and middle emulation. Accel and left-handed still apply when the
  device supports them. Omitted keys leave the previous layer.
- `zwlr_gamma_control_manager_v1` is advertised and attached to the scene.
  Fallback LUT size is 256. Security-context clients cannot bind it.
  `gamma-temperature` 0 or 6500 applies no compositor ramp. Any other value
  from 1000 to 25000 is a static LUT, skipped while a client control owns
  that output. There is no night-light timer. wlsunset or gammastep owns the
  schedule.
- `wp_color_manager_v1` version 1 is created from the renderer transfer
  function and primaries lists, plus the five named render intents. Failure
  is logged and is not fatal. This advertises what the renderer reports. It
  does not claim that a panel is HDR.
- `allow-tearing` defaults to off. It requests a tearing page flip only when
  the focused view is fullscreen video or game on that output and lock is
  NORMAL. A rejected tearing commit is retried without tearing. Rejection
  alone does not fail the output adapter.
- Allowlisted action names: `scratchpad`, `overview`, `layout-split`,
  `layout-stack`, `layout-full`, `layout-grid`, `layout-scroll`. IPC `action`
  uses the same parser and accepts those layout names. It still cannot
  execute a shell command. Compiled defaults and `data/hikaru.conf` bind
  Super+Alt+s/t/f/g/c to split, stack, full, grid, and scroll. Super+c and
  Super+space still cycle, including scroll. New sheets still start on grid.

## Non-goals

No portal, no secret capture path, no Gaussian blur, no compositor night-light
schedule, no sway command language beyond the allowlist, no per-device
programming language, and no claim that advertising color management makes a
panel HDR.

## Consequences

Core scratchpad, scroll, overview, focus inset, gamma ramp, tearing predicate,
and lerp are covered by `tests/test_core_state.c`. Config parse, input merge,
and the sample file are covered by `tests/test_config.c`. Those host checks
are `gcc -Wall -Wextra -Wpedantic -Werror` only. This environment has no
wlroots 0.20, so `hikaru_input.c`, `hikaru_shell.c`, `hikaru_output.c`, and
the protocol client were not compiled here. Ghostty, Firefox, hotplug, lid,
suspend, GPU presentation, and battery measurements remain unvalidated.
Status stays NOT READY.

## Amendment: a color temperature that shows (2026-12-31)

`gamma-temperature`, and `night-light` after it
([ADR 0014](0014-POINTER-WINDOW-MOVE.md)), never changed the picture. Hikaru gave the
ramp to the renderer, and of wlroots' renderers only the one for Vulkan applies it.
GLES2, which draws on nearly every GPU, and Pixman ignore it without a word. The
tests checked the numbers in the ramp and not what became of them.

The ramp now goes where wlsunset puts its own, into the color table of the
display, with as many entries as the display has. Nothing is drawn for it, a
fullscreen film can still go to the display directly, and a screenshot has the
true colors. It is set once and again after the monitor was off. An output without
a table (headless, nested) has no color temperature. A display that refuses the
table is asked once, and the log says so.
