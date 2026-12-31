# Configuring Hikaru, step by step

Date: 2026-10-04

This page shows how to make and change Hikaru's configuration file. Read
[GUIDE.md](GUIDE.md) first if words like *workspace* or *sheet* are new.
Every setting is listed in `man 5 hikaru.conf`; this page explains how to use
them.

## 1. The short version

```sh
mkdir -p ~/.config/hikaru
cp data/hikaru.conf ~/.config/hikaru/hikaru.conf           # Linux
cp data/hikaru.freebsd.conf ~/.config/hikaru/hikaru.conf   # FreeBSD
# edit the file with any editor, then:
hikaru --check
# inside a running Hikaru: Super+Shift+c (or: hikaructl reload)
```

That is the whole loop: **copy once, edit, check, reload.**

`data/` is in the Hikaru source checkout. After `meson install` the same
samples are also in `/usr/local/etc/hikaru/` (or `/etc/hikaru/` when Hikaru
was installed to `/usr`).

## 2. Which file Hikaru reads

Hikaru reads **one** file. It takes the first of these that exists:

1. the file named by the `HIKARU_CONFIG` variable, if it is set;
2. `$XDG_CONFIG_HOME/hikaru/hikaru.conf`;
3. `~/.config/hikaru/hikaru.conf` (this is the normal place);
4. the system sample, `/usr/local/etc/hikaru/hikaru.conf` or
   `/etc/hikaru/hikaru.conf`.

If none exists, Hikaru uses its built-in defaults.

Ask Hikaru which file it would use:

```sh
hikaru --check
```

The first word of the answer is the file name.

Two rules surprise people:

- Files are **not** merged. Your file replaces the system sample completely.
  To start from the sample, copy it (section 1).
- If the file Hikaru finds has a mistake, Hikaru stops. It does **not** fall
  back to the next file. This is deliberate: you should never get a
  half-configured session without noticing.

## 3. What the file looks like

```text
# This is a comment. Hikaru ignores it.
terminal foot
gap-inner 8
bind Super+Return terminal
bind Super+b exec browser
```

The rules are few:

- **One setting per line.** First the name (`terminal`), then its values
  (`foot`), separated by spaces.
- Lines starting with `#` are comments. Empty lines are fine.
- **On/off settings** take `on` or `off` (`true`/`false` and `yes`/`no`
  work too).
- **Unknown names are errors.** A typo such as `termnial foot` stops Hikaru
  with a message naming the line. Nothing is silently ignored.
- **Programs are names, not paths and not shell commands.** Write `foot`,
  not `/usr/local/bin/foot`. Hikaru finds it on your `PATH`. The characters
  `/ $ \` ; | & < > \ ' " ( )` are not allowed in a program name **or in
  its arguments**, because the file is data and is never given to a shell.
  If you need a file path, a pipe or a variable, put the command in a small
  script in `~/.local/bin/` (make sure that directory is on your `PATH`) and
  name the script.
- The file must be smaller than 64 KiB.

## 4. Checking a file before you use it

```sh
hikaru --check                        # the file Hikaru would read
hikaru --check ~/my-new-hikaru.conf   # any file
```

`--check` reads the file exactly like startup does, builds the keyboard
layout, and looks for every program the file names. It opens no window and
touches no device, so you can run it anywhere, even over SSH.

Possible answers:

```text
/home/you/.config/hikaru/hikaru.conf: locks after 300 s without input
/home/you/.config/hikaru/hikaru.conf: only these may copy the screen, started by their key: screenshot
/home/you/.config/hikaru/hikaru.conf: OK
```

The first line is there when `idle-lock` is set (7.12), and the second says
who may copy the screen (7.16).

The file is fine. Hikaru will start with it.

```text
/home/you/.config/hikaru/hikaru.conf: warning: terminal program 'foot' is not installed or not on PATH
/home/you/.config/hikaru/hikaru.conf: OK
```

The file is fine, but pressing Super+Return will do nothing until you
install `foot`. Warnings never stop Hikaru.

```text
/home/you/.config/hikaru/hikaru.conf: line 14: gap-inner out of range
```

Line 14 has a value Hikaru does not accept. Hikaru would refuse to start.
The exit status is 1. Fix that line and check again.

## 5. Making changes take effect

Inside a running Hikaru, after saving the file:

- press **Super+Shift+c**, or
- run `hikaructl reload`. It answers `OK reload-applied` or
  `ERR reload-rejected`.

A rejected reload changes **nothing**: the session keeps the old settings,
and the reason is written to Hikaru's log (`~/hikaru.log` if you started it
as in [GUIDE.md](GUIDE.md) section 3.2). Run `hikaru --check` to see the same
reason.

What a reload does:

- Keys, programs, colours, borders, gaps, keyboard layout, key repeat,
  touchpad, cursor, monitors, window rules, `idle-lock` and `capture` change
  immediately.
- Every sheet goes back to the `layout` from the file.
- Workspaces are renamed in order, and new `workspace` lines add workspaces.
  Removing a `workspace` line does not remove that workspace until you
  restart Hikaru. Windows are never closed by a reload.
- `autostart` is **not** run again. It runs once per session.

## 6. When Hikaru refuses your file

Hikaru prints `invalid configuration: line N: what is wrong` and exits.
You are back on the text console. Then:

1. Run `hikaru --check` to see the message again.
2. Open the file at that line, for example `vi +14 ~/.config/hikaru/hikaru.conf`.
3. Fix it, check again, start Hikaru again.

In a hurry? Move the file away and Hikaru starts with the system sample or
the built-in defaults:

```sh
mv ~/.config/hikaru/hikaru.conf ~/.config/hikaru/hikaru.conf.broken
```

Common messages:

| Message | What it means | Example fix |
| --- | --- | --- |
| `unknown configuration key` | the first word is not a setting name | check the spelling against `man 5 hikaru.conf` |
| `unknown bind action` | the last word of a `bind` line is not an action | `bind Super+x closee` → `bind Super+x close` |
| `unknown key in bind` | the key name does not exist | use XKB names: `Return`, `space`, `comma`, `bracketleft` (section 7.2) |
| `unknown modifier in bind` | before the `+` must be Super, Shift, Ctrl or Alt | `Win+x` → `Super+x` |
| `duplicate binding` | the same keys are bound twice | delete one of the two lines |
| `unknown exec command` | `bind ... exec NAME` uses a name with no `exec NAME` line above it | add `exec NAME program` **before** the `bind` line |
| `command must be an unqualified name` | a path or shell character in a program | `/usr/bin/foot` → `foot` |
| `... out of range` | the number is too big or too small | see the allowed range in `man 5 hikaru.conf` |
| `expected on or off` | an on/off setting got something else | `tap-to-click 1` → `tap-to-click on` |
| `invalid color` | colours are `#` and six hex digits | `color-focused white` → `color-focused #f1eee8` |
| `window rule workspace is unknown` (no line number) | a `window-rule` names a workspace that no `workspace` line defines | add the `workspace` line or fix the name |
| `keyboard layout does not build` | the `xkb-layout`, `xkb-variant` or `xkb-options` name does not exist | `xkb-layout polish` → `xkb-layout pl` |

## 7. Recipes

Each recipe is a few lines to add to or change in your file. Run
`hikaru --check` and reload after each change.

### 7.1 The terminal

The samples start foot with tmux inside it:

```text
terminal foot -e tmux new-session -A -s main
```

`terminal` takes a program and its arguments, like `exec`. `-e` tells foot
which program to run; `new-session -A -s main` tells tmux to attach to the
session `main`, or create it. Both foot and tmux must be installed;
`hikaru --check` warns when either is missing.

A plain shell without tmux:

```text
terminal foot
```

Any terminal works (`alacritty`, `kitty`, `ghostty` ...). xterm works only in
a Hikaru built with XWayland, because xterm is an X11 program. It is not the
default because X11 programs can read each other's keyboard input and an
xterm opened by a key does not take the keyboard
([ADR 0018](../ADR/0018-HIKARI-WINDOW-PRESENTATION.md)). If you still want it:

```text
terminal xterm -e tmux new-session -A -s main
```

### 7.2 Add a key that starts a program

Two steps: give the program a name with `exec`, then bind a key to that
name.

```text
exec files nnn
bind Super+e exec files
```

To pass arguments, write them after the program:

```text
exec editor foot -e nvim
bind Super+Shift+e exec editor
```

Arguments cannot contain `/`. To open a particular file, write a script,
for example `~/.local/bin/open-notes`:

```sh
#!/bin/sh
exec foot -e nvim "$HOME/notes.md"
```

Make it executable (`chmod +x ~/.local/bin/open-notes`) and use
`exec notes open-notes`.

How to write keys:

- Modifiers: `Super`, `Shift`, `Ctrl`, `Alt`, joined with `+`:
  `Super+Shift+e`.
- Letters and digits as they are: `e`, `5`.
- Other keys by their XKB name: `Return`, `space`, `Tab`, `Escape`,
  `BackSpace`, `Print`, `comma`, `period`, `minus`, `apostrophe`, `grave`,
  `bracketleft`, `bracketright`, `F1` ... `F12`, `XF86AudioMute`.
  To find a name, run `wev` (or `xev` under XWayland) and press the key.
- With Shift, the shifted symbol is bound as well, so `Super+Shift+q` also
  catches `Super+Q`.

### 7.3 The big rule about key bindings

> If your file has **at least one** `bind` line, **only your** `bind` lines
> exist. All built-in key bindings are gone.

That is why the sample files list every key. Do not delete the `bind` block
of the sample; edit it. A file with no `bind` line at all keeps the built-in
keys (listed in `man hikaru`).

Even then, five safety keys keep working unless you bind those exact keys
yourself: Super+Return, Super+q, Super+Tab, Super+Shift+Tab and
Super+Shift+Escape.

### 7.4 Change what an existing key starts

The built-in program names are `launcher` (hikaru-menu), `browser` (firefox),
`screenshot`, `brighter`, `dimmer`, `louder`, `quieter`, `mute` and
`dismiss`. They exist even if your file never mentions them. Defining the
same name again replaces it:

```text
exec launcher fuzzel
exec browser chromium
```

Super+d now opens fuzzel, Super+b chromium.

### 7.5 Keyboard layout

```text
xkb-layout pl
```

Two layouts, switched with Alt+Shift:

```text
xkb-layout us,pl
xkb-options grp:alt_shift_toggle
```

Typing speed when a key is held: `repeat-delay 300` (milliseconds before
repeating) and `repeat-rate 40` (characters per second).

### 7.6 Touchpad and mouse

```text
tap-to-click on
natural-scroll off
disable-while-typing on
pointer-accel 0.3
```

`natural-scroll on` scrolls like a phone. `pointer-accel` is -1 (slow) to 1
(fast). For one device only, use its name from `hikaructl input`:

```text
input "SynPS/2 Synaptics TouchPad" natural-scroll on tap on
```

### 7.7 Monitors

The easy way is `hikaru-outputs`, in a terminal inside Hikaru:

```sh
hikaru-outputs                 # every screen: size, refresh rate, rotation,
                               # landscape or portrait, scale, position, model
hikaru-outputs identify        # each screen shows its own name for 6 seconds
hikaru-outputs modes DP-1      # the sizes and refresh rates DP-1 offers
hikaru-outputs set DP-1 mode 2560x1440@143.912 left-of eDP-1
hikaru-outputs set HDMI-A-1 portrait right-of eDP-1
hikaru-outputs set eDP-1 scale 1.25
hikaru-outputs set eDP-1 disable
hikaru-outputs config          # the screens as they are now, as output lines
```

`set` writes the `output` line for you: it keeps what the line already said,
checks the file with `hikaru --check`, keeps the old file as
`hikaru.conf.hikaru-backup-TIME`, and applies it at once. Add `--dry-run` to
see the line without writing. `left-of`, `right-of`, `above`, and `below`
give both screens a fixed position. It does not turn off the last screen
that is on.

By hand: names look like `eDP-1` (laptop screen), `DP-1`, `HDMI-A-1`
(`hikaru-outputs` or `hikaructl outputs` shows them). One line per monitor;
a later line for the same name replaces the earlier one completely, so put
everything for one monitor on one line:

```text
# External monitor on the left, laptop to its right, and the "research"
# workspace on the external monitor when it connects
output DP-1 mode 2560x1440@144 position 0,0 workspace research
output eDP-1 position 2560,0 scale 1.25

# Turn the laptop screen off while the external one is used
# output eDP-1 disable
```

- `position` is in logical pixels, after scaling. With `scale 2` a
  2560-pixel-wide monitor is 1280 logical pixels wide.
- `scale` makes everything bigger (1.25, 1.5, 2 ...).
- `transform 90` rotates a monitor standing on its side; if the picture is
  then upside down, use `270`. `hikaru-outputs` then shows it as portrait.
- A refresh rate must match one from `hikaru-outputs modes` (for example
  `@59.951`, not `@60`), or the monitor is asked for a mode it may not
  have.
- Reload applies the words a line has. A word you delete (a `mode` or a
  `position`) keeps its current value until Hikaru starts again or the
  monitor is plugged in again.
- `output * ...` applies to every monitor without its own line.
- A monitor without any line uses its preferred mode and is placed
  automatically.

### 7.8 How it looks

```text
border 2
gap-inner 8
gap-outer 4
color-focused #f1eee8
color-unfocused #2c2c30
color-urgent #e0283c
blur dim
```

- `border` is the frame around every window in pixels (0 = none). It is the
  same on every window; focus changes only its colour. `focus-border` from
  older files is still accepted and does nothing; delete that line.
- `gap-inner` is the space between windows, `gap-outer` the space at the
  screen edge.
- Colours are `#rrggbb`. `color-focused` frames the window you type in,
  `color-urgent` a window that wants attention (and yours while a mode is
  active). The values above are Hikaru noir, the compiled colours and those
  of the bar; INSTALL.md section 5 lists the whole palette.
- `blur dim` makes the other windows slightly transparent. It is not a real
  blur.
- Hikaru has no font setting and draws no title bars; it also asks programs
  to leave out theirs, and to draw square corners. Fonts belong to your
  terminal, menu and notification programs.

### 7.9 Workspaces, sheets and the first layout

```text
workspace main
workspace web
workspace chat
sheets 4
layout grid
```

- Each `workspace` line adds one, in order: `main` is workspace 1
  (Super+Alt+1), `web` is 2. At most six.
- A file **with** `workspace` lines has exactly those. A file **without**
  any has a single workspace called `default`. (The built-in defaults,
  used when there is no file at all, have four.)
- `sheets` is how many sheets each workspace has (1 to 6).
- `layout` is how every sheet starts: `grid`, `split`, `stack`, `full` or
  `scroll`.

### 7.10 Send programs to a workspace automatically

```text
workspace main
workspace web
window-rule firefox workspace web
window-rule mpv floating
window-rule * type dialog floating
window-rule firefox title Picture-in-Picture floating
```

- The first word after `window-rule` is the application ID. Run
  `hikaructl views` while the program is open; it is the `app=` field.
  `*` means every program.
- Then where it goes: `workspace NAME`, `sheet N`, and/or `floating` or
  `tiled`.
- `title TEXT` limits the rule to windows whose title contains TEXT;
  `type dialog` to dialogs.
- The workspace must have a `workspace` line in the same file.

### 7.11 Programs at login, wallpaper, notifications

```text
autostart hikaru-autostart
```

`hikaru-autostart` (part of Hikaru) starts the wallpaper (through
`hikaru-wallpaper`, which uses `wbg` or else `swaybg`), the idle timer
(`stasis`) and notifications (`mako`) if they are installed. Leave this line
as it is.

- Your own wallpaper: `hikaru-wallpaper ~/Pictures/beach.jpg` copies the
  picture to `~/.config/hikaru/wallpaper` and shows it at once. Saving the
  file there yourself works too; it shows from the next login, or after
  `hikaru-wallpaper`.
- No wallpaper, only the plain colour: run `hikaru-wallpaper` in a terminal.
  It says what is missing (neither `wbg` nor `swaybg` installed, no picture)
  or prints the program's own error. `hikaru-wallpaper --status` shows the
  picture and program it would use.
- Your own notification style: `~/.config/mako/config`.
- Idle times (lock after N minutes, screen off, sleep):
  `~/.config/hikaru/stasis.rune` (copy `data/stasis.rune`, or
  `data/stasis.freebsd.rune` on FreeBSD). Without `stasis`, Hikaru can lock
  by itself: see 7.12.

To run your own list of programs instead, write a small script, put it on
your `PATH`, and name it: `autostart my-autostart`. An absolute path is also
accepted here. Add `hikaru-wallpaper --if-none` to it to keep the wallpaper.

### 7.12 Lock screen

```text
locker hikaru-lock
idle-lock 300
idle-lock-limit 10800
```

**`idle-lock`** locks the screen after that many seconds without a key press
or a mouse move. `off` (or no line) switches it off. It needs no other
program. The FreeBSD sample has 300, five minutes. In the Linux sample it is a
comment, because there `stasis` locks; use one of the two.

A film does not get locked away: a window you can see may ask to keep the
screen awake, and the time starts again when it stops asking. But three hours
(`idle-lock-limit`) after the last key press the screen locks all the same, so
that a forgotten browser tab cannot keep it open all night.
`idle-lock-limit off` removes that end. `hikaructl security` shows both
numbers, and `idle_inhibited=1` while a window keeps the screen awake.

**`locker`** is the program that asks for your password. `hikaru-lock` runs
`waylock`. Any program that speaks the `ext-session-lock-v1` protocol works,
for example `swaylock`. It is one name without arguments; for options write a
small script that ends with `exec swaylock ...`.

Hikaru locks first and then starts this program. When it dies, Hikaru starts
it again. So:

- If the program is not installed, the screen does **not** lock, because you
  could not get back in. `hikaru --check` warns you.
- If the name is right but the program is no lock screen, the screen locks and
  stays locked. Try a new `locker` once, with nothing unsaved.
- While the screen is locked, `hikaructl reload` is refused.

### 7.13 Warmer colours in the evening

```text
night-light on
night-light-from 20:00
night-light-to 06:00
night-light-temperature 4000
```

Lower numbers are warmer (more orange). Outside those hours the screens are
normal. Screenshots always have the true colours: the monitor's output is warmed,
and not the picture.

### 7.14 Focus follows the mouse

```text
focus-follows-mouse off
```

`on` (the built-in default) gives the keyboard to the window under the
mouse. `off` (the samples) changes focus only on click or with keys.

### 7.15 The bar at the top

`hikaru-bar` is Hikaru's own bar: a small separate program, installed with
Hikaru when the `fcft` library was there at build time, started by
`hikaru-autostart`. It sits on **DP-1**, or, without a DP-1, on the monitor
showing **2560x1080**; on no other monitor. It is icons first, with words
only where an icon cannot say it, in a noir style: ink-black islands,
paper white and greys, and one red for what needs your eye. The icons are
Hikaru's own drawings, not a font:

- left: a star (Hikaru, "to shine"), then each workspace as an icon (a
  house for default, `</>` for development, a flask for research, a speech
  bubble for communication, or its first letter). The workspace you are in
  is a white pill with its sheets as marks inside: the red bar is the sheet
  you are on, a black square a sheet with windows, a faint one an empty
  sheet. Other workspaces are dark grey when empty, light grey with a dot
  under them when they have windows, and white with a line under them when
  another monitor shows them. A ghost with a number counts the windows
  hidden in the scratchpad (white while one is shown). A red square shows
  the mode (move, resize, ...) while one is active. A clipboard with an arrow
  is a text on its way to another clipboard (7.18);
- centre: the window you type in, its program's icon and its title, with
  light falling through blinds across it and a short red line under it,
  and a mark when it floats, is maximized, or is fullscreen;
- right: the network (Wi-Fi or cable in grey with the address, or a red
  crossed-out sign when offline), ZFS as a ring that fills with the fullest
  pool and holds a Z (white, grey from 80 %, red from 90 % or when a pool is
  not ONLINE; no ring without ZFS), and the time over the date.

It has no buttons: clicks go through to what is below. It does not poll
Hikaru: it redraws the moment a workspace, sheet, window, or title changes,
and otherwise wakes once a minute for the clock, every 30 s for the network,
and every 60 s for ZFS. It draws only when what it shows changed.

Other monitor or size:

```sh
hikaru-bar --output HDMI-A-1           # this monitor instead of DP-1
hikaru-bar --size 3440x1440            # the monitor showing this mode
```

To make that the default, set it for the session in a small script, for
example `~/.local/bin/my-autostart`:

```sh
#!/bin/sh
export HIKARU_BAR_OUTPUT=HDMI-A-1      # or HIKARU_BAR_SIZE=3440x1440
exec hikaru-autostart
```

then `chmod +x ~/.local/bin/my-autostart` and `autostart my-autostart` in
`hikaru.conf`. No icon font is needed. The text uses the first installed
of JetBrains Mono, JetBrainsMono Nerd Font, and DejaVu Sans Mono (else any
monospace font); with no font at all the bar is drawn without text. No bar:
stop it with
`pkill hikaru-bar`, or build Hikaru with `-Dbar=disabled`.

### 7.16 Screenshots, and who may take them

```text
exec screenshot hikaru-screenshot
bind Print exec screenshot
capture screenshot
```

Print saves a picture of the screen in `~/Pictures/Screenshots`.

**`capture`** names the commands that may copy the screen. They may when
**you press their key**, and as long as they run. Every other program is
refused, and Hikaru's log names it: `client 7 (process 4242) may not copy the
screen`. This is the setting in the samples. Without the line every program
may, at any time (`capture any`). With `capture off` nobody may.

So `grim` typed in a terminal says `failed to copy output`. To take a picture
of a part of the screen, write a script, bind it to a key, and name it too:

```sh
#!/bin/sh
# ~/.local/bin/my-area-shot
exec grim -g "$(slurp)" "$HOME/Pictures/area-$(date +%s).png"
```

```text
exec area my-area-shot
bind Shift+Print exec area
capture screenshot area
```

The script has to run until the picture is taken; do not end it with `&`.

Sharing the screen in a browser needs a portal program, which Hikaru does not
have and does not start. One that you run yourself needs `capture any`, or a key
that starts it.

This keeps programs from watching quietly. It does not protect you from a
program of yours that goes out of its way: it can read the pictures you
saved, or change this file ([ADR 0030](../ADR/0030-WHO-MAY-COPY-THE-SCREEN.md)).

### 7.17 Windows from jails, guests, and containers

```text
jail browser #5f87af
jail work #af875f
```

Each line gives a jail a socket of its own and its windows a frame in this
color, inside the usual border. hikaru-bar shows the name before the title of
the window in focus. A name has letters, digits, `.`, `_`, and `-`, up to 31;
there can be 16.

`hikaructl jails` shows where the sockets are. Each is alone in a directory
that you mount into the jail: [FREEBSD.md](FREEBSD.md#windows-from-a-jail) has
the steps. A container on Linux gets it the same way:

```sh
podman run -v ~/.local/state/hikaru/jails/work:/hikaru:ro \
    -e WAYLAND_DISPLAY=/hikaru/wayland-0 ...
```

A program that comes through such a socket cannot draw outside its frame, copy
the screen, lock the session, or take the keyboard by itself. A frame in the
red of a window that wants attention is one from a jail that has no line here.

The frame tells you where a window is from. **It is no protection**: that is the
jail's work ([ADR 0031](../ADR/0031-WINDOWS-FROM-JAILS.md)).

### 7.18 A clipboard for each jail

```text
bind Super+Ctrl+c clipboard-take
bind Super+Ctrl+v clipboard-give
```

What you copy in a window can be pasted in windows of the same place: this
system, or one jail. The same goes for text that you mark and paste with the
middle button, and for what you drag.

`clipboard-take` takes the text that was copied in the window in focus,
`clipboard-give` puts it into the clipboard of the window in focus then. So from
one place to another it is Ctrl+C, Super+Ctrl+C, the other window, Super+Ctrl+V,
Ctrl+V. In between, hikaru-bar shows a clipboard with the name of the jail (none
for this system) and the number of characters. Compare it with what you copied:
a program can put something else there than its window shows.

- Only text goes across, up to 1 MiB, and without control characters. When there
  is none, or the program does not answer within three seconds, the bar shows
  nothing and the log says why.
- It can be given once. Taking again replaces it, and locking forgets it.
- What a jail was given, its programs can read whenever they have the keyboard,
  until you copy something else there.
- Without a `jail` line there is one clipboard, and the keys do nothing.

`hikaru --check` warns when there is a `jail` line and one of the two keys is
missing. More in [ADR 0032](../ADR/0032-A-CLIPBOARD-FOR-EACH-JAIL.md).

## 8. A complete small file

A working file you can type in five minutes. It has its own `bind` lines,
so it lists every key it wants (section 7.3).

```text
terminal foot -e tmux new-session -A -s main
xkb-layout us,pl
xkb-options grp:alt_shift_toggle
border 2
gap-inner 6
focus-follows-mouse off
autostart hikaru-autostart

workspace main
workspace web
window-rule firefox workspace web

exec launcher hikaru-menu
exec browser firefox
exec screenshot hikaru-screenshot
capture screenshot

bind Super+Return terminal
bind Super+d exec launcher
bind Super+b exec browser
bind Print exec screenshot
bind Super+q close
bind Super+Tab focus-next
bind Super+f fullscreen
bind Super+s toggle-float
bind Super+c layout-cycle
bind Super+h focus-left
bind Super+j focus-down
bind Super+k focus-up
bind Super+l focus-right
bind Super+1 sheet-1
bind Super+2 sheet-2
bind Super+Alt+1 workspace-1
bind Super+Alt+2 workspace-2
bind Super+Shift+1 move-sheet-1
bind Super+Shift+2 move-sheet-2
bind Super+Shift+c reload
bind Super+Shift+m lock
bind Super+Shift+Escape stop
```

## 9. More

- Every setting with its allowed values: `man 5 hikaru.conf`.
- Every action name for `bind` and `hikaructl action`: `man hikaructl`.
- The commented samples: `data/hikaru.conf` (Linux) and
  `data/hikaru.freebsd.conf` (FreeBSD).
- FreeBSD specifics (seatd, sleep): [FREEBSD.md](FREEBSD.md).
