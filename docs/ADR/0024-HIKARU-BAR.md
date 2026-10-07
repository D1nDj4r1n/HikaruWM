# hikaru-bar: Hikaru's own bar, a separate client for one output

Date: 2026-10-05
Status: Accepted for the current implementation, not a hardware certification.
The look (colours and Nerd Font icons) is superseded by
[ADR 0025](0025-BAR-NOIR.md): noir, with the bar's own icons.
Supersedes: the waybar part of [ADR 0023](0023-BAR-AND-SUBSCRIBE.md) (its
config, style, `hikaru-bar` script, autostart, and session packages) and that
ADR's rejection of "a Hikaru bar client". `hikaructl subscribe` from ADR 0023
stays and is what this bar reads.

## Context

After the waybar setup, the owner asked for a good-looking Hikaru bar of its
own instead of waybar, for one monitor only (2560x1080, or simply DP-1),
modern, in Hikaru's spirit, with more icons than text.

`AGENTS.md` keeps a taskbar and desktop widgets out of Hikaru. The owner, who
sets that scope, asked for this bar; it is kept to what does not contradict
the rule: no window list, no buttons, no launcher, nothing in the
compositor.

Facts checked:

- fcft (foot's font library: fontconfig, FreeType, glyphs as pixman images)
  is packaged as `fcft` on Arch and FreeBSD (`x11-fonts/fcft` 3.3.3),
  `fcft-devel` on Void, and `libfcft-dev` on Debian/Ubuntu (3.1.8 in Ubuntu
  24.04). Its pkg-config file requires the header-only `tllist`, a separate
  package on Arch, Void, and FreeBSD (`devel/tllist`) that the fcft package
  does not pull in; without it meson does not find fcft and skips the bar
  (the first CI run showed this). On FreeBSD 14.3 pkg-config still cannot
  resolve fcft: `freetype2.pc` requires `bzip2`, and the 14.3 base system has
  no `bzip2.pc` (CI printed "Package 'bzip2', required by 'freetype2', not
  found"; 15.0 resolves it). fcft's public header includes only `pixman.h`
  and C headers. Its API was read from the 3.1.8 header: `fcft_from_name`,
  `fcft_rasterize_char_utf32`, and glyph images in `a8` or, for color glyphs,
  `a8r8g8b8`.
- The Nerd Font code points used were looked up in Nerd Fonts'
  `glyphnames.json`.
- wl_output version 4 gives the connector name (`name` event); the current
  mode gives the size.

## Decision

- `hikaru-bar` is a separate Wayland client in C (`src/bar/`), built when
  fcft and wayland-client are found (`-Dbar=auto`), installed in `bin/` with
  `hikaru-bar(1)`. It is never linked into the compositor.
- It places one layer-shell surface (top layer, anchored top, 48 logical
  pixels, exclusive) on the output named DP-1, else on the first output whose
  current mode is 2560x1080; `--output`/`--size` or `HIKARU_BAR_OUTPUT`/
  `HIKARU_BAR_SIZE` change that. Without a match it waits; outputs that come
  and go are followed.
- When pkg-config cannot resolve fcft, meson looks for `libfcft` and
  `fcft/fcft.h` in wayland-client's prefix and uses them directly (FreeBSD
  14). `-Dbar=enabled` makes a missing fcft an error; CI's native Arch and
  FreeBSD builds use it, so the bar is not skipped unnoticed.
- It draws with pixman (premultiplied ARGB, shm buffers, integer scale) and
  fcft. Three floating islands in Catppuccin Mocha: workspaces as icons, the
  current one a gradient pill holding its sheets as dots, a scratchpad ghost
  with a count, a red pill for an active mode; the focused window's program
  icon and title with an accent line; network icon and address, a ZFS fill
  ring coloured by health, and the clock. Shapes are anti-aliased by a
  coverage mask computed in `bar_render.c`.
- Input region empty and no keyboard interactivity: clicks go through.
- Hikaru's state comes from `subscribe` and the inspection commands; several
  pending `changed` lines are one refresh. The network is read every 30 s
  (`getifaddrs`; the default route from `/proc/net/route` on Linux and
  `route -n get default` on FreeBSD), ZFS every 60 s (`zpool list -H -o
  name,health,capacity`), the clock at each minute. Tools run through
  `posix_spawnp` without a shell, are read from a pipe in the poll loop, and
  are killed after 5 s. A frame is drawn only when the model differs from
  the last one drawn.
- `hikaru-autostart` starts it when it is installed and not running. fcft
  joins the build packages; waybar leaves the session lists; `hikaru-theme
  waybar` and the waybar files are removed.

## Alternatives rejected

- Keeping waybar: the owner asked for Hikaru's own bar.
- cairo and pango: heavier dependencies than fcft, which foot (the session
  terminal) already brings.
- Drawing the bar in the compositor: the bar would gain the compositor's
  privileges and its failures would be the compositor's; a client keeps the
  scope and the failure domain small.
- A configuration file for the bar: two settings (output, size) are covered
  by options and the environment; colours and layout stay in code until a
  need shows.

## Consequences

- `tests/test_bar_model.c`: Hikaru's replies, zpool, both route formats,
  percent-decoding, and malformed replies. `tests/test_bar_session.c`: a
  real headless Hikaru with `hikaru-bar --output HEADLESS-1`, read back with
  screencopy: the pill appears, a window is laid out below the exclusive
  zone, the pill follows a workspace switch both ways, and SIGTERM exits 0.
  `tests/test_session_helpers.sh`: autostart starts it once. `hikaru-bar(1)`
  passes `mandoc -Tlint`.
- valgrind: no error in the bar's code. One fixed 716-byte block that
  fcft 3.1.8 and fontconfig allocate while opening the fonts stays at exit;
  it does not grow with use (1 and 60 workspace round trips leak the same).
  The snapshot path, which loads and frees the same fonts, is clean.
- Not validated: a 2560x1080 DP-1 on hardware, fractional scaling (the bar
  renders at the output's integer scale), FreeBSD's `route` and `zpool`
  output on a real system (RUN/HARDWARE.md).
