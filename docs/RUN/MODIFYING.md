# Configuring and changing Hikaru

Two ways to make Hikaru yours. Section 1-3: the configuration file and the
programs around Hikaru, no compiling, changes apply with one key. Section 4-6:
changing the C source, for what the file cannot do. Installation and updates
are in [INSTALL.md](INSTALL.md).

## 1. The configuration file in five steps

1. Have your own file. Hikaru reads the first that exists of `$HIKARU_CONFIG`,
   `~/.config/hikaru/hikaru.conf`, and the installed sample. Files are not
   merged: yours replaces the sample.

   ```sh
   mkdir -p ~/.config/hikaru
   cp /usr/local/etc/hikaru/hikaru.conf ~/.config/hikaru/hikaru.conf
   ```

   (`hikaru-install --user-config` did this already if you used it.)

2. Edit it with any editor. One setting per line, `#` starts a comment, every
   line is data: nothing is run through a shell.

3. Check it:

   ```sh
   hikaru --check
   ```

   It prints the file name and `OK`, or the line number and the reason. Warnings
   (a program that is not installed) do not stop Hikaru; errors do.

4. Apply it in the running session: **Super+Shift+c**, or `hikaructl reload`.
   A rejected reload changes nothing. Keys, programs, colours, borders, gaps,
   keyboard layout, touchpad, cursor, monitors, and window rules change at
   once. `autostart` runs only at login; removing a workspace needs a restart.

5. If Hikaru will not start after an edit, log in on a text console
   (Ctrl+Alt+F2 from the login screen), run `hikaru --check`, and fix the
   line it names. Hikaru does
   not start with a file it rejects, so you never get half a configuration.

Every setting, with recipes and error messages, is in
[CONFIGURATION.md](CONFIGURATION.md) and `man 5 hikaru.conf`.

## 2. The changes people make first

| I want to ... | Write in `hikaru.conf` | Details |
| --- | --- | --- |
| a different terminal | `terminal alacritty` (or `terminal foot` without tmux) | CONFIGURATION.md 7.1 |
| a key for a program | `exec files nnn` then `bind Super+e exec files` | 7.2 |
| change what Super+d starts | `exec launcher fuzzel` | 7.4 |
| my keyboard layout | `xkb-layout pl` | 7.5 |
| touchpad behaviour | `tap-to-click off`, `natural-scroll off` | 7.6 |
| a second monitor on the left | nothing: run `hikaru-outputs set HDMI-A-1 left-of eDP-1` | 7.7 |
| a monitor turned on its side | nothing: run `hikaru-outputs set DP-1 portrait` | 7.7 |
| thicker borders, gaps, colours | `border 3`, `gap-inner 8`, `color-focused #a6e3a1` | 7.8 |
| fewer sheets, another first layout | `sheets 4`, `layout split` | 7.9 |
| a program always on one workspace | `window-rule firefox workspace web` | 7.10 |
| my own wallpaper | nothing: run `hikaru-wallpaper ~/Pictures/beach.jpg` | 7.11 |
| another lock screen | `locker NAME` (one program, no arguments) | 7.12 |
| lock after five minutes without input | `idle-lock 300` | 7.12 |
| let another command take screenshots | `capture screenshot NAME` | 7.16 |
| warmer colours at night | `night-light on` | 7.13 |
| the bar on another monitor | `hikaru-bar --output NAME` from your own autostart script | 7.15 |

Key bindings: if your file has at least one `bind` line, only your `bind`
lines exist; the compiled ones are gone. The sample file lists them all, so
start from it and edit.

`exec` arguments are single words without spaces or `/`. For anything longer,
write a small script in `~/.local/bin`, make it executable, and name it:

```sh
#!/bin/sh
exec foot -e nvim "$HOME/notes.md"
```

`exec notes open-notes`, `bind Super+Shift+o exec notes`.

## 3. The programs around Hikaru

| What | Its file | Reload |
| --- | --- | --- |
| Terminal look | `~/.config/foot/foot.ini` | new foot windows |
| tmux | `~/.config/tmux/tmux.conf` | `tmux source-file ~/.config/tmux/tmux.conf` |
| Notifications | `~/.config/mako/config` (`hikaru-theme mako` copies Hikaru's) | `makoctl reload` |
| Idle: screen off, sleep, lock | `~/.config/hikaru/stasis.rune` | log out and in |
| Wallpaper | `~/.config/hikaru/wallpaper` | `hikaru-wallpaper` |
| Bar | none: options `--output`, `--size`; look in `src/bar/bar_render.c` | `pkill hikaru-bar; hikaru-bar &` |
| Menu colours and font | a copy of `hikaru-menu` named in `exec launcher` | next Super+d |
| Lock colours | a copy of `hikaru-lock` named in `locker` | next lock |
| GTK and Firefox dark mode | `~/.config/gtk-3.0/settings.ini`, `gtk-4.0/settings.ini` | restart the program |

The theme section of [INSTALL.md](INSTALL.md) lists the colours and how to
change them in all of these at once.

## 4. Changing the source: setup

You need the checkout the installer used and the build packages it
installed.

```sh
cd ~/src/HikaruWM
git switch -c my-hikaru            # your changes live on your own branch
meson setup build/dev --buildtype=debug -Dwarning_level=3 -Dwerror=true
meson compile -C build/dev
meson test -C build/dev --print-errorlogs
```

Try a change without touching your installed Hikaru:

- `build/dev/src/hikaru --check FILE` checks a configuration with the new
  parser.
- Inside a running Wayland session, the new build opens as a window:
  `build/dev/src/hikaru`. Stop it with Ctrl+C in the terminal you started it
  from. Keys with Super reach the outer compositor first: inside an outer
  Hikaru, Super+Shift+Escape would end your real session.
  [SESSION.md](SESSION.md), "Isolated evaluation inside Sway", describes this
  nested run.
- Headless, as the tests do: `WLR_BACKENDS=headless WLR_RENDERER=pixman
  build/dev/src/hikaru`, then `hikaructl` against its socket.

Install it when the tests pass:

```sh
sh scripts/hikaru-install --skip-packages
```

Keep your changes across updates. `hikaru-install --update` refuses a
checkout with local changes, so commit on your branch and rebase onto the new
version instead:

```sh
git commit -am "My change"
git fetch origin
git rebase origin/main
sh scripts/hikaru-install --skip-packages
```

## 5. Where things are

Hikaru keeps its decisions in one place, Core, and the rest only carries them
out. Change policy in Core; change how wlroots shows it in the adapters.

| File | What it does | Change it to ... |
| --- | --- | --- |
| `src/hikaru_core.c`, `.h` | all state: windows, focus, workspaces, sheets, groups, layouts, actions, lock. No wlroots | add an action, change a layout, change focus rules |
| `src/hikaru_config.c` | `hikaru.conf` parser and the compiled defaults (`hikaru_config_defaults`: keys, colours, programs) | add a setting, change a default |
| `src/hikaru_input.c` | keyboard, pointer, touchpad; keys to actions | change key handling, pointer behaviour |
| `src/hikaru_shell.c` | windows of Wayland programs, the scene, borders | change how windows are drawn or configured |
| `src/hikaru_layer.c` | bars, wallpapers, notifications (layer shell) | |
| `src/hikaru_output.c` | monitors: hotplug, modes, scale, power, frames | |
| `src/hikaru_lock.c` | the lock screen protocol | (security: read `docs/SEC` first) |
| `src/hikaru_ipc.c`, `hikaru_ctl.c` | the control socket and `hikaructl` | add a query or allow an action |
| `src/hikaru_xwayland.c` | X11 programs | |
| `src/hikaru_runtime.c` | `main`: start-up and shutdown order | |
| `data/` | sample configs, theme files, scripts, man pages, wallpaper, the FreeBSD rc.d script | |
| `scripts/` | installer, FreeBSD host check, soak sampler | |
| `.github/ci/` | what CI runs, whole sessions included | |
| `tests/` | one test file per area; `meson test` runs them all | |

[docs/ARC/INTERN-READING.md](../ARC/INTERN-READING.md) reads the C in the
order a session starts.

## 6. Two worked changes

**A new compiled default key.** In `src/hikaru_config.c`,
`hikaru_config_defaults` adds the default bindings, for example
`add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_d, HIKARU_ACTION_EXEC, 0);`.
Add a line there, add the same `bind` line to `data/hikaru.conf` and
`data/hikaru.freebsd.conf` so the samples stay complete, extend the binding
checks in `tests/test_config.c`, and run `meson test`.

**A new action for `bind` and `hikaructl action`.**

1. Add the action to `enum hikaru_action_type` in `src/hikaru_core.h`.
2. Give it a name in `hikaru_action_parse` (`src/hikaru_core.c`): this is the
   word used after `bind KEYS` and `hikaructl action`.
3. Do the work in `hikaru_state_apply_action`: change Core state only, and
   set the `changes` flags that say what changed (views, focus, ...). The
   adapters redraw from those flags; do not call wlroots from Core.
4. If `hikaructl action NAME` should run it, add it to `ipc_action_allowed`
   in `src/hikaru_ipc.c`. Leave out anything that starts programs or reads
   the screen: the socket must never become a way to run commands.
5. Test it in `tests/test_core_state.c`: apply the action and check the state
   and `hikaru_state_is_valid`.
6. Document the name in `docs/RUN/CONFIGURATION.md` and
   `data/man/hikaru.conf.5`.

Rules that keep Hikaru dependable are in `AGENTS.md`: Core owns the state,
configuration is data, no frame without a reason, and every fixed bug gets a
test that fails without the fix.
