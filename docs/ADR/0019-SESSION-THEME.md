# One session theme for foot, tmux, the launcher, the lock, and GTK

Date: 2026-10-04
Status: Accepted for the current implementation, not a hardware certification.
The palette (Catppuccin Mocha) is superseded by
[ADR 0026](0026-SESSION-NOIR.md): the session is noir, as hikaru-bar.
Supersedes: the waylock colors in [ADR 0005](0005-SESSION-IDLE-AND-POWER.md)
(init `0x000000`, input `0x202020`, failure `0x8b0000`), and the sample
configuration's statement that Hikaru does not write foot's or tmux's
configuration.

## Context

The owner asked for a theme for foot, the default terminal, and for mako and
the other programs of a session, plus install, update, and configuration
instructions. Hikaru's own colors (`color-background #1e1e2e`,
`color-focused #89b4fa`, ...) and the shipped mako config were already
Catppuccin Mocha. foot, tmux, wmenu, waylock, and GTK programs used their own
defaults, so a fresh session mixed four palettes.

Constraints from `AGENTS.md` and earlier decisions:

- Configuration is data. Hikaru has no font key and no theme engine, and must
  not get one: theming belongs to the programs.
- A user's file is never replaced (the installer already followed this for
  `hikaru.conf`).
- `exec` arguments in `hikaru.conf` are literal tokens without spaces or `/`,
  so a Pango font such as `JetBrainsMono Nerd Font 10` cannot be passed to
  wmenu from the configuration.
- Battery first: no timer or redraw without a reason.

Facts checked before the decision, not assumed:

- foot 1.27 names the color section `[colors-dark]` and keeps the cursor color
  in it. foot 1.25 rejects `[colors-dark]` (`invalid section name`, exit 230)
  and accepts `[colors]` with the cursor color in it. foot 1.21 and 1.16 also
  reject a cursor color in `[colors]` and want `[cursor] color=`. Checked with
  the Ubuntu builds of 1.16, 1.21, and 1.25 and `foot --check-config`, and the
  1.27 manual and binary strings.
- wmenu 0.1.6 (Ubuntu 24.04) has no `wmenu-run`; 0.1.9 and 0.2.0 do. All of
  them take `-i`, `-f`, and `-N -n -M -m -S -s` colors.
- tmux 3.4 loads the theme with `start-server \; source-file` exit 0 and
  returns 1 for an unknown option.
- `fc-list -q FAMILY` exits 1 when the family is not installed. A missing
  primary family in foot falls back through fontconfig to a non-monospace
  default, so the font must be chosen from what is installed.

## Decision

- Catppuccin Mocha is the session palette. Theme files are data in
  `data/themes/` (`foot.ini`, `tmux.conf`, `gtk.ini`) and the existing
  `data/mako/config`, installed together under `$datadir/hikaru/themes`
  (mako's as `mako.conf`). Hikaru (the compositor) reads none of them.
- `hikaru-theme` (installed in `bin/`) copies them into `~/.config` only where
  the user has no file; `--force` first renames the user's file to
  `FILE.hikaru-backup-TIME`. Without arguments it writes foot, tmux, and GTK;
  mako is copied only on request, because `hikaru-autostart` already uses the
  installed copy and a personal copy would stop receiving updates.
- For foot it picks the first installed of JetBrainsMono Nerd Font, JetBrains
  Mono, and DejaVu Sans Mono (else `monospace`), then writes the first of
  three variants (current, `[colors]`, `[colors]` plus `[cursor] color=`) that
  the installed foot accepts with `--check-config`. If foot rejects all three,
  nothing is written and it exits 1. Without foot, the current variant is
  written.
- For GTK it writes `gtk-application-prefer-dark-theme=true` to the GTK 3 and
  4 `settings.ini`, and sets `org.gnome.desktop.interface color-scheme` to
  `prefer-dark` with gsettings only while it is `default`. Firefox follows.
- `hikaru-menu` replaces `wmenu-run` as the launcher, compiled default and
  sample alike. It passes the palette and a font chosen as for foot
  (`HIKARU_MENU_FONT` overrides). Without `wmenu-run` it lists `PATH` itself,
  runs `wmenu`, and executes the chosen words directly, without a shell.
- `hikaru-lock` passes waylock init `0x1e1e2e`, input `0x313244`, failure
  `0xf38ba8`. A black screen saves a little power on OLED panels; edit
  `hikaru-lock`'s copy to return to `0x000000`.
- The tmux theme has no clock and `status-interval 0`: the status line changes
  only when a window does, so an idle tmux causes no redraw.
- `hikaru-install --user-config` runs `hikaru-theme` after copying the sample;
  `--session` installs the session programs each system packages, filtered by
  what the repositories actually have; `--update` pulls the checkout
  (`--ff-only`, refused with local changes or as root), rebuilds, installs, and
  runs `hikaru --check` on the user's file. A rerun reconfigures an existing
  build directory, so changed options apply.

## Alternatives rejected

- A font or theme key in `hikaru.conf`: Hikaru would become a theme engine for
  other programs, against "configuration is data" and the minimal scope.
- Installing into `/etc/xdg/foot/foot.ini`: overrides every user's foot and
  collides with the distribution's own file.
- One foot file per foot version chosen by version number: the version where
  each change happened is not known for every release; asking the installed
  foot is exact.
- Passing wmenu options through `exec launcher wmenu-run -f ...`: the font
  needs spaces, which `exec` arguments may not contain.

## Consequences

- A fresh install looks the same in the compositor, terminal, tmux, launcher,
  notifications, lock, and GTK programs.
- `tests/test_themes.sh` covers copying, keeping user files, `--force`
  backups, the foot adaptation (with a stub foot like 1.21 and, when present,
  the real foot), the real tmux, and the launcher's arguments and its
  no-shell fallback. CI checks the Arch and FreeBSD session package names
  against the live repositories and the installed theme files.
- Not validated: the look on a GPU session (RUN/HARDWARE.md).
