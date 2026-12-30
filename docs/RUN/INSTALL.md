# Installing, updating, and theming Hikaru

This page is the checklist: what to install, how to install Hikaru, how to
update it, and how the session theme is applied. For the configuration file
itself see [CONFIGURATION.md](CONFIGURATION.md); for changing Hikaru see
[MODIFYING.md](MODIFYING.md). Start with [GUIDE.md](GUIDE.md) if Hikaru is new
to you.

Supported systems: Arch, Debian and Ubuntu, Void, and FreeBSD. Hikaru needs
wlroots 0.20 (`>=0.20.2,<0.21`). Ubuntu 24.04 has no wlroots 0.20 and cannot
build it from packages.

## 1. What a Hikaru session uses

Hikaru is only the compositor. Everything you see besides window borders is a
separate program. The installer builds Hikaru; with `--session` it also
installs the programs below that your repositories have.

| Role | Program | Needed? | Without it |
| --- | --- | --- | --- |
| Terminal (Super+Return) | `foot` | yes | Super+Return does nothing |
| Terminal sessions | `tmux` | yes, for the default `terminal` line | change `terminal` to plain `foot` |
| Program menu (Super+d) | `wmenu` (run by `hikaru-menu`) | yes | Super+d does nothing |
| Password on the lock screen | `waylock` (run by `hikaru-lock`) | yes | the session does not lock, not even before sleep; see 2.2 |
| Notifications | `mako` | recommended | notifications are not shown |
| Bar on DP-1 or the 2560x1080 monitor | `hikaru-bar`, built with Hikaru when `fcft` and its header-only `tllist` are installed (build packages) | recommended | no bar |
| Idle: screen off, sleep, lock | `stasis` | recommended | the screens stay on; for the lock alone set `idle-lock` in `hikaru.conf` |
| Wallpaper | `swaybg` or `wbg` (run by `hikaru-wallpaper`) | recommended | the plain background colour |
| Screenshot (Print) | `grim` (`slurp` to pick an area yourself) | optional | Print does nothing |
| Brightness keys | `brightnessctl` (FreeBSD: base `backlight`) | laptops | the keys do nothing |
| Volume keys | `wireplumber` for `wpctl` (FreeBSD: base `mixer`) | optional | the keys do nothing |
| Fonts | JetBrainsMono Nerd Font, JetBrains Mono, or DejaVu Sans Mono | yes, one of them | foot falls back to `monospace` |
| Browser (Super+b) | `firefox` | optional | Super+b does nothing |
| Editor | `neovim` | optional | |
| Clipboard in scripts and Neovim | `wl-clipboard` | optional | |
| Test notifications (`notify-send`) | `libnotify` | optional | |
| X11 programs | `Xwayland` | optional | X11 programs do not start |
| Seat | systemd-logind (most Linux) or `seatd` (FreeBSD, Void without elogind) | yes | Hikaru cannot open the screen |
| Login screen | `ly` or `greetd`, or none (start from a TTY) | optional | log in on a TTY and run `hikaru` |

## 2. Package names

`sh scripts/hikaru-install --list-session-packages` prints the list for your
system. These names were checked against each system's package sources (the
Ubuntu archive for Debian names, the ports tree for FreeBSD, void-packages
for Void); CI checks the Arch and FreeBSD lists against the live
repositories. A `-` means the system does not package it.

| Program | Arch | Debian / Ubuntu | Void | FreeBSD |
| --- | --- | --- | --- | --- |
| foot | `foot` | `foot` | `foot` | `foot` |
| tmux | `tmux` | `tmux` | `tmux` | `tmux` |
| wmenu | `wmenu` | `wmenu` | `wmenu` | `wmenu` |
| mako | `mako` | `mako-notifier` | `mako` | `mako` |
| waylock | `waylock` | - | `waylock` | `waylock` |
| swaybg | `swaybg` | `swaybg` | `swaybg` (the list installs `wbg`) | `swaybg` |
| wbg | - | - | `wbg` | - |
| grim, slurp | `grim slurp` | `grim slurp` | `grim slurp` | `grim slurp` |
| brightnessctl | `brightnessctl` | `brightnessctl` | `brightnessctl` | base system |
| wpctl | `wireplumber` | `wireplumber` | `wireplumber` | base `mixer` |
| fonts | `ttf-jetbrains-mono-nerd ttf-dejavu` | `fonts-jetbrains-mono fonts-dejavu-core` | `dejavu-fonts-ttf` | `nerd-fonts-jetbrainsmono jetbrains-mono dejavu` |
| Neovim | `neovim` | `neovim` | `neovim` | `neovim` |
| wl-clipboard | `wl-clipboard` | `wl-clipboard` | `wl-clipboard` | `wl-clipboard` |
| notify-send | `libnotify` | `libnotify-bin` | `libnotify` | `libnotify` |
| dbus-run-session (mako needs a bus) | with `dbus` | with `dbus-daemon` | with `dbus` | `dbus` |
| Firefox | `firefox` | `firefox-esr` (Debian; Ubuntu uses a snap) | `firefox` | `firefox` |
| Xwayland | `xorg-xwayland` | `xwayland` | `xorg-server-xwayland` | `xwayland` |

Not in the repositories checked here:

- **stasis** (idle). Build it from its upstream project, or look in your
  distribution's user repository (the AUR on Arch). Without it the screens
  stay on and nothing sleeps on its own. Hikaru can still lock by itself:
  `idle-lock 300` in `hikaru.conf` ([CONFIGURATION.md](CONFIGURATION.md)
  7.12; already set in the FreeBSD sample).
- **waylock** on Debian and Ubuntu. Use `swaylock` instead: `locker` takes one
  program name without arguments, so write `~/.local/bin/my-lock`:

  ```sh
  #!/bin/sh
  exec swaylock -c 0b0b0c
  ```

  then `chmod +x ~/.local/bin/my-lock` and `locker my-lock` in
  `hikaru.conf`.
- **wbg** on Arch (not in the official repositories; look in the AUR),
  Debian, Ubuntu, and FreeBSD. `hikaru-wallpaper` uses swaybg there; wbg is
  used first when both are installed.

On Void without elogind, enable `seatd` and add yourself to the `_seatd`
group. On FreeBSD see [FREEBSD.md](FREEBSD.md) for the graphics driver, seatd,
and the lock before suspend.

## 3. Installing

1. Get the source:

   ```sh
   git clone https://github.com/D1nDj4r1n/HikaruWM.git ~/src/HikaruWM
   cd ~/src/HikaruWM
   ```

2. See what would happen; nothing is installed:

   ```sh
   sh scripts/hikaru-install --dry-run --session --user-config
   ```

3. Install. Run it as yourself; it asks for root (sudo or doas) only for
   packages and for `/usr/local`:

   ```sh
   sh scripts/hikaru-install --session --user-config
   ```

   This installs the build packages and the session programs your
   repositories have, builds Hikaru, runs its tests, installs it under
   `/usr/local`, copies the sample `~/.config/hikaru/hikaru.conf` and
   `stasis.rune` if you have none, and applies the session theme (section 5)
   where you have no files. Add `--ly` to list Hikaru in Ly's menu, and
   `--xwayland disabled` if you never run X11 programs.

4. Install what section 2 lists as missing for your system (stasis, swaylock
   on Debian and Ubuntu).

5. Check the configuration: `hikaru --check`. It names the file, and the line
   of each problem.

6. Start Hikaru: pick "Hikaru" in your login screen, or on a text console
   run `dbus-run-session hikaru`. On FreeBSD, run
   `sh scripts/hikaru-freebsd-check` first; [FREEBSD.md](FREEBSD.md) has the
   whole setup.
   [GUIDE.md](GUIDE.md) section 3 describes the first start and what to do if
   nothing appears.

Installed files (prefix `/usr/local`):

| Path | Contents |
| --- | --- |
| `bin/hikaru`, `bin/hikaructl` | the compositor and its control client |
| `bin/hikaru-menu`, `hikaru-lock`, `hikaru-theme`, `hikaru-wallpaper`, `hikaru-outputs`, `hikaru-bar`, `hikaru-autostart`, `hikaru-screenshot`, `hikaru-suspend`, ... | session helpers |
| `etc/hikaru/hikaru.conf`, `stasis.rune`, `mako/config` | samples used when you have no file of your own |
| `share/hikaru/themes/` | `foot.ini`, `tmux.conf`, `gtk.ini`, `mako.conf` |
| `share/hikaru/wallpapers/hikaru-main.png` | the wallpaper |
| `share/wayland-sessions/hikaru.desktop` | the login-screen entry |

## 4. Updating

From the checkout, as yourself:

```sh
cd ~/src/HikaruWM
sh scripts/hikaru-install --update
```

`--update`:

1. refuses if you changed files in the checkout (commit or stash them, or see
   [MODIFYING.md](MODIFYING.md) section 4) or if it runs as root;
2. runs `git pull --ff-only` and prints the new commits;
3. installs any new build packages, rebuilds in the same build directory,
   runs the tests, and installs. Nothing is installed if the build or a test
   fails;
4. runs `hikaru --check` on your `~/.config/hikaru/hikaru.conf`. If it fails,
   fix the named line before you log in again: a newer Hikaru can reject a
   setting an older one accepted, and Hikaru does not start with a file it
   rejects.

Then log out and back in; the running session keeps the old program until
then. Your configuration and theme files are never replaced.

After an update:

- **New settings.** Compare your file with the new sample:
  `diff ~/.config/hikaru/hikaru.conf /usr/local/etc/hikaru/hikaru.conf`.
- **New theme.** `hikaru-theme --force foot tmux` writes the new theme and
  keeps your files as `FILE.hikaru-backup-DATE-TIME`.
- **System packages.** `--update` does not upgrade your system. Upgrade it as
  usual (`pacman -Syu`, `apt upgrade`, `xbps-install -Su`, `pkg upgrade`). If
  wlroots changed, run `sh scripts/hikaru-install --skip-packages` once more
  so Hikaru is rebuilt against it. Hikaru builds only against wlroots 0.20; a
  system that moves to 0.21 needs a Hikaru that supports it.
- **Going back.** `git log --oneline` shows the versions. To install an older
  one: `git checkout COMMIT`, then `sh scripts/hikaru-install --skip-packages`.
  Return with `git checkout main` and `--update`.

Without the installer, the same steps by hand:

```sh
git pull --ff-only
meson setup --reconfigure build/wlroots020
meson compile -C build/wlroots020
meson test -C build/wlroots020 --print-errorlogs
sudo meson install -C build/wlroots020
hikaru --check
```

## 5. The session theme

Every part of the session uses one palette, Hikaru noir: ink, greys, paper
white for what has focus, and red only for what needs the eye. It is the
palette of `hikaru-bar` and of Hikaru's own colours in `hikaru.conf`
(ADR 0026):

| Name | Colour | Where |
| --- | --- | --- |
| Ink | `#0b0b0c` | `color-background`; background of foot, tmux, menu, mako; the lock |
| Edge | `#2c2c30` | `color-unfocused`; tmux current window and pane lines, menu selection, the lock while typing, low-urgency mako |
| Smoke | `#3a3a3e` | `color-inactive` (windows on another monitor); foot selection, mako border |
| Ash | `#6e6e73` | quiet text: tmux window numbers and host, foot's bright black |
| Silver | `#b6b6bb` | secondary text: tmux window names, the menu, low-urgency mako |
| Paper | `#f1eee8` | `color-focused`; foot cursor, tmux session, menu prompt, mako text |
| Red | `#e0283c` | `color-urgent` (also the focused window during a mode), critical mako, a failed unlock, foot's red |

foot's other colours are tinted greys (sepia, sage, steel, dusk, slate), so
`ls`, `git diff`, and Neovim stay readable while red still stands out.

What each program gets:

| Program | How |
| --- | --- |
| Hikaru (borders, background) | the `color-*` lines in `hikaru.conf` |
| foot | `~/.config/foot/foot.ini`, written by `hikaru-theme` |
| tmux | `~/.config/tmux/tmux.conf`, written by `hikaru-theme`; no clock, so an idle terminal is never redrawn |
| Program menu | `hikaru-menu` passes the colours and a font to wmenu |
| Lock screen | `hikaru-lock` passes the colours to waylock |
| Notifications | the installed `etc/hikaru/mako/config`; `hikaru-theme mako` copies it to `~/.config/mako/config` for editing |
| GTK programs and Firefox | `~/.config/gtk-3.0/settings.ini` and `gtk-4.0/settings.ini` (dark variant), and `color-scheme prefer-dark`, by `hikaru-theme` |
| Wallpaper | `hikaru-main.png`, shown by wbg or swaybg (`hikaru-wallpaper`) |
| Bar | `hikaru-bar` draws in the same palette; its colours are in `src/bar/bar_render.c` |
| Cursor | `cursor-theme Adwaita` in `hikaru.conf`: black with a white edge |

`hikaru-theme` (run by `--user-config`, and by you at any time):

```sh
hikaru-theme                 # foot, tmux, GTK, where you have no file
hikaru-theme mako            # also copy mako's config, to edit it
hikaru-theme --dry-run       # say what would be written
hikaru-theme --force foot    # replace your foot.ini, keeping a backup
```

For foot it picks the first installed of JetBrainsMono Nerd Font, JetBrains
Mono, and DejaVu Sans Mono, and checks the file with `foot --check-config`.
Older foot versions name the colour section differently (1.25 and older use
`[colors]`, 1.21 and older also `[cursor] color=`); `hikaru-theme` writes the
form your foot accepts. If you install foot after the theme, run
`foot --check-config`; if it reports `invalid section name: colors-dark`, run
`hikaru-theme --force foot`.

Adjusting the theme:

- **Font size.** In `~/.config/foot/foot.ini`, change `size=10` in the `font=`
  line. For the menu, set `HIKARU_MENU_FONT="JetBrains Mono 12"` in the
  environment Hikaru starts in, or write your own launcher (below).
- **Other colours everywhere.** Change the six colours of the table in
  `hikaru.conf` (`color-*`), `foot.ini`, `tmux.conf`, and your copy of mako's
  config (`hikaru-theme mako`). For the menu and the lock, copy the script
  (`cp /usr/local/bin/hikaru-menu ~/.local/bin/my-menu`), edit its colours,
  and name it in `hikaru.conf`: `exec launcher my-menu`, `locker my-lock`.
- **Cursor.** `cursor-theme` names a directory in `/usr/share/icons` or
  `~/.local/share/icons` that contains `cursors/`. The sample says
  `Adwaita`, which GTK and Firefox install; if it is missing, Hikaru logs it
  and uses the default cursor. `ls /usr/share/icons` lists what you have.
- **Neovim.** Inside foot and tmux, Neovim 0.10 and newer uses true colour,
  and its default dark scheme, greys with muted accents, suits noir; nothing
  needs installing.
- **Coming from the earlier palette.** `hikaru-theme` never replaces your
  files. `hikaru-theme --force foot tmux mako` writes the noir ones and keeps
  yours as backups. In your own `hikaru.conf`, change the `color-*` lines to
  the table above, or delete them for the same compiled colours.
