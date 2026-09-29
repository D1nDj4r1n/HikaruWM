# Session Ergonomics

Date: 2026-09-28
Status: Accepted for the current implementation, not a hardware certification.

## Context

Seven gaps sat between Hikaru and the keyboard-first session already described
by the product rules, without adding a panel, a portal, or a plugin list.

A `wlr-output-management` request that changed adaptive sync was rejected even
when the connector can do variable refresh. The configuration file had no key
for it. Sway and labwc enable it.

The default border is 0 and Hikaru draws no titlebar. Super+r and
`xdg_toplevel.resize` exist. An edge grab had nothing to hold when the client
does not draw its own edge.

Window rules matched `app_id`, workspace, sheet, and tiled or floating.
A Firefox picture-in-picture window and a dialog that does not carry the
parent `app_id` had no rule. Dialog focus when the parent is focused already
worked and stays separate.

Libinput covered tap, natural scroll, disable-while-typing, middle emulation,
left-handed, acceleration, and profile, including per device. It did not cover
click method, drag lock, scroll factor, calibration, sending events, or
mapping one device to an output. XKB layout, variant, and options existed, and
any change rejected reload.

Groups are a letter and Super+g. There was no next group, no show-only-one
group, and no consume of the focused view into the previous view's group.
Sheets are Super+1 through Super+6. There was no next-sheet binding.

RESIZE paints the urgent color on `focus-border`. MOVE, MARK, GROUP, SHEET,
WORKSPACE, and OVERVIEW had no signal when that border is 0. A bar or overlay
would be a desktop. Hikari shows the current mode.

Swipe, pinch, and hold were forwarded to the client and silenced while locked.
Sway can bind a gesture to a workspace. Keyboard stays first.

## Decision

- `output NAME adaptive-sync on|off` stores the desire on that output profile.
  There is no global switch. The default is off. A backend that does not
  support adaptive sync rejects an enable before `wlr_output_test_state`, so
  the headless transaction test still sees zero tests and zero commits. A
  supported change goes through the existing test, commit, and rollback. The
  stored desire survives while the output is disabled and is applied on the
  next enable. A profile commit that fails with the bit set is retried once
  without it. An output-management request is not retried. Every current-state
  copy keeps the stored bit so a later commit does not clear it.
- `resize-edge` is an inside margin, default 4 logical pixels, range 0..32.
  Zero leaves the edge to the client. A left click in that margin, while the
  session is NORMAL and the pointer is on the view's own toplevel surface,
  enters resize on a floating or maximized view. Tiled and fullscreen views
  keep the click. A window smaller than twice the margin is not stolen.
  Super+left drag still moves, including from that margin.
- A window rule may filter on a case-sensitive title substring and on
  `type normal`, `type dialog`, or `type any`. `*` is any `app_id`. A dialog
  is a view whose parent id is set. Title and type are filters; the rule still
  needs a workspace, a sheet, or an arrangement. Identity for replacement is
  `app_id` plus title plus type, so a general Firefox rule and a
  picture-in-picture rule coexist. The more specific match wins: a title
  filter scores 2, a type filter scores 1. A later rule wins a tie. The score
  is stored on the view and a weaker match is not applied again, so a later
  Firefox title change does not move or retile the window. A tiled rule does
  not retile a child. Fullscreen and maximize stay untouched.
- Global and per-device input lines accept `click-method`
  `none|button-areas|clickfinger`, `drag-lock`, `scroll-factor` from 0.1 to 10,
  `calibration` as six finite coefficients, `events enabled|disabled`, and
  `map-to-output NAME|none`. Omitted fields keep the device default. A later
  line for the same name replaces that profile. `events disabled` uses
  libinput send-events, so reload can enable the device again. The device stays
  on the seat. An unknown output name is logged and does not clear an existing
  mapping. Scroll factor is applied in the compositor to axis deltas. Click
  method and drag lock apply to touchpads. Send-events, calibration, acceleration,
  and left-handed apply before the touchpad-only return.
- Reload builds a new XKB keymap before any Core mutation when layout, variant,
  or options differ. A keymap that does not build rejects the reload. A keymap
  that builds is installed without restarting the session. If installation
  fails, the previous Core is restored.
- `sheet-next` and `sheet-previous` wrap the sheets of the focused workspace.
  Super+Ctrl+n and Super+Ctrl+p are bound. Super+n stays minimize.
  `workspace-next` and `workspace-previous` wrap workspaces and have no default
  keyboard binding; gestures use them. `group-next` walks groups that have a
  mapped, visible-to-layout view on the focused workspace, in name order, and
  unhides the target. Super+Ctrl+g. Super+g stays group-toggle. `group-only`
  hides every other group, or shows them again when they are already hidden.
  Ungrouped views stay visible. Super+Ctrl+Shift+g. `group-consume` joins the
  focused view to the group of the previous view. It does not invent a letter.
  Super+Ctrl+Shift+v.
- A focused view in any mode other than NORMAL draws at least one pixel of
  border when the window is large enough. That pixel uses the urgent color.
  An unfocused view stays at its configured border, including zero. There is
  no mode bar and no new color key.
- `gesture FINGERS KIND DIRECTION ACTION` stores up to 16 gestures. Fingers
  are 2..5. Swipe directions are left, right, up, and down. Pinch directions
  are in and out. Hold uses `none`. A duplicate fingers, kind, and direction
  replaces the action. The compiled defaults and the sample bind three-finger
  swipe left and right to the previous and next workspace, and up and down to
  the previous and next sheet. Pinch and hold stay unbound so a client zoom
  still arrives. A bound finger count and kind is not forwarded while the
  session is NORMAL and move or resize is not active. Below 15 logical pixels
  on both axes, a swipe does not fire. Lock still neither forwards nor runs
  the action.

## Non-goals

Hikaru does not implement xdg-desktop-portal. Firefox screen sharing stays on
an external portal. wlroots 0.20 scene has no Gaussian blur pass. `blur dim`
remains unfocused opacity 0.82. This slice does not add a mode bar, an OSD, a
foreign-toplevel list, clipboard history, or a plugin list. Super+e stays
unbound. `command_count` in the sample stays 8.

## Consequences

Core coverage is in `tests/test_core_state.c`. Config coverage is in
`tests/test_config.c`. The input, shell, output, runtime, IPC, and ctl files
that deliver adaptive sync, the edge grab, libinput, keymap install, and
gesture capture were not compiled in the environment that lacks wlroots 0.20.
Physical variable refresh, touchpad gestures, and a borderless edge resize
remain unvalidated. Status stays NOT READY.
