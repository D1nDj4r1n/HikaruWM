# The session in noir, the palette of hikaru-bar

Date: 2026-10-08
Status: Accepted for the current implementation, not a hardware certification.
Supersedes: the palette of [ADR 0019](0019-SESSION-THEME.md) (Catppuccin
Mocha) and its waylock colours. How themes are shipped and copied
(`hikaru-theme`, never replacing a user's file) stays as ADR 0019 decided.

## Context

After `hikaru-bar` became noir ([ADR 0025](0025-BAR-NOIR.md)), the owner
asked for the style of the whole of Hikaru to follow the bar. Until then
the bar was noir and everything else (window borders, foot, tmux, mako, the
menu, the lock, the sample configurations, the compiled defaults) was
Catppuccin Mocha.

Seen while checking the result in a headless 2560x1080 session with the bar,
foot, tmux, swaybg, and mako 1.11:

- mako's notifications covered the bar's right island. wlr-layer-shell
  (`set_exclusive_zone`, XML in wlroots 0.20.2) says a surface with zone 0
  "would like to be moved to avoid occluding surfaces with a positive
  exclusive zone" and gives a notification as the example. Hikaru arranged
  layer surfaces in one pass in list order, newest first, so a notification
  mapped after the bar was placed before the bar had reserved its 48 pixels.
  `wlr_scene_layer_surface_v1_configure` places a zone-0 surface in the
  usable area it is given and shrinks that area only for a mapped surface
  with a positive zone (`types/scene/layer_shell_v1.c`).
- `color-background #000000` showed as `#17191c`: the output code treated a
  black background as unset and replaced it.
- mako gives notifications on different layers their own surfaces
  (mako(5): layer and anchor are style options, allowed in criteria). Once
  both kept clear of the bar, a critical notification (overlay layer, so it
  shows over fullscreen) covered the normal ones at the same corner.
- The official wallpaper, `hikaru-main.png`, is already a night scene in
  near-monochrome blue-grey and white; it is left as it is.

## Decision

- One palette, named as in the bar: ink `#0b0b0c`, edge `#2c2c30`, smoke
  `#3a3a3e`, ash `#6e6e73`, silver `#b6b6bb`, paper `#f1eee8`, red
  `#e0283c`. Paper marks what has focus, red only what needs the eye.
- Hikaru: `color-background` ink, `color-focused` paper, `color-unfocused`
  edge, `color-inactive` smoke, `color-urgent` red (which also frames the
  focused window during a mode), in the compiled defaults and both sample
  files. The cursor theme in the samples is `Adwaita`, black with a white
  edge, which GTK and Firefox install.
- foot: ink background, `#d8d5cf` text, paper cursor; red stays red, every
  other ANSI colour is a tinted grey (sepia, sage, steel, dusk, slate) so
  programs that colour their output stay readable.
- tmux: the session name is a paper pill as the bar's current workspace, the
  current window paper on edge, the active pane line paper, a bell red.
- mako: an ink card with the bar's 9-pixel corners and a smoke hairline,
  paper text; low urgency silver on edge; critical with a red edge, on the
  overlay layer at the top centre, under the bar's title island.
- wmenu (`hikaru-menu`, `hikaru-outputs`): ink, silver text, the prompt a
  paper pill, the selection paper on edge. waylock (`hikaru-lock`): ink,
  edge while typing, red after a wrong password.
- Layer surfaces are arranged in two passes per output: those with a
  positive exclusive zone first, then the others, so zone-0 surfaces are
  placed in what every panel leaves, whatever the mapping order.
- `color-background` is used as given; black is black.

## Alternatives rejected

- Keeping Catppuccin outside the bar: two styles on one screen, against the
  owner's request.
- A pure black-and-white terminal: `git diff`, `ls`, and compiler output
  rely on colour; tinted greys keep them apart and keep red unique.
- A new noir wallpaper: the shipped one already fits; replacing the
  owner's chosen image was not asked.
- Moving all notifications to the overlay layer: normal notifications would
  cover fullscreen video; only critical ones should.

## Consequences

- Tests: `test_window_stacking` now runs with `color-background #000000`
  and checks the black edge and the compiled border colours (paper around
  the focused window, red around the urgent one); it failed on the black
  background before the output fix. `test_bar_session` maps a
  notification-like layer surface (top layer, top-right, zone 0) after the
  bar and finds it at 48..108, not over the bar; it failed before the
  arrange fix. `test_output_lifecycle` checks the exact background colour
  Core holds. `test_config` checks both samples against the noir values and
  the compiled defaults; `test_themes.sh` and `test_session_helpers.sh` the
  foot, menu, and lock colours. foot 1.25 accepts the theme
  (`--check-config`).
- Seen: a headless 2560x1080 session with the wallpaper, the bar, two foot
  windows (tmux with the ANSI palette, `git log`, `git diff`), and mako
  with a normal and a critical notification. wmenu could not be shown
  headless: it requires a keyboard.
- Users who copied the earlier theme keep it until they run
  `hikaru-theme --force foot tmux mako` and change the `color-*` lines of
  their own `hikaru.conf` (INSTALL.md section 5).
- Not validated: the palette on a real monitor and in daylight, Firefox and
  GTK programs (dark variant, unchanged), the Adwaita cursor on FreeBSD
  (RUN/HARDWARE.md).
