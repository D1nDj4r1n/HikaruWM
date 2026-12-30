# Hikaru from zero

Date: 2026-10-04

This page explains what Hikaru is, how to start it, and how to use it every
day. No previous knowledge is assumed. The configuration file has its own
page: [CONFIGURATION.md](CONFIGURATION.md).

Words in `code font` are things you type or file names.
**Super** is the key with the Windows logo (on a Mac keyboard, Command).

## 1. What Hikaru is

Your screen needs a program that decides where every window goes, which
window gets your keyboard, and what is drawn. On Linux and FreeBSD with
Wayland this program is called a **compositor**. Hikaru is a compositor.

Hikaru does only that job. It has **no** panel, no start menu, no clock, no
desktop icons, no notification bubbles, and no built-in terminal. Separate
small programs do those things, and Hikaru starts some of them for you:

| You want | Program | Who starts it |
| --- | --- | --- |
| A terminal | `foot` running `tmux` (your choice) | you, with Super+Return |
| A program menu | `wmenu`, through `hikaru-menu` | you, with Super+d |
| The password on the lock screen | `waylock`, through `hikaru-lock` | Hikaru, whenever it locks |
| A wallpaper | `wbg` or `swaybg`, through `hikaru-wallpaper` | `hikaru-autostart` when Hikaru starts |
| Notifications | `mako` | `hikaru-autostart` |
| Screens off, sleep, and a lock when idle | `stasis` (for the lock alone, `idle-lock` in `hikaru.conf` is enough) | `hikaru-autostart` |
| A bar on DP-1 (or the 2560x1080 monitor): workspaces, sheets, window, network, ZFS, clock | `hikaru-bar` (part of Hikaru) | `hikaru-autostart` |

If one of these programs is not installed, Hikaru still works. That one
feature is simply missing, and a line in the log says so.

Two programs come with Hikaru itself:

- `hikaru` is the compositor.
- `hikaructl` asks a running Hikaru questions ("which windows are open?") or
  gives it orders ("lock", "reload the configuration").

## 2. The picture in your head

Hikaru organises windows in boxes inside boxes. Learn these five words and
everything else makes sense.

```text
Output (one physical monitor)
 └─ shows one Workspace (a topic: "development", "research", ...)
     └─ has up to 6 Sheets (pages inside that topic: 1, 2, 3 ...)
         └─ hold Windows, arranged by the sheet's Layout
```

- **Output** is a monitor: the laptop screen, an external screen.
- **Workspace** is a topic you work on. The sample configuration has four:
  `default`, `development`, `research`, `communication`. A file can define up
  to six. Each monitor shows one workspace at a time.
- **Sheet** is a page inside a workspace. Every workspace has up to 6 sheets
  (numbered 1 to 6). Use them to separate tasks in one topic, for example
  sheet 1 for the editor and sheet 2 for the test runner.
- **Window** is an application window. It lives on exactly one sheet of one
  workspace.
- **Layout** is how the windows of one sheet share the screen (section 5).

Three more tools, for later:

- **Group**: give several windows the same group name (one letter or digit).
  You can then hide or show them together, or show only that group.
  A group is a label on windows. It is not another workspace.
- **Mark**: a bookmark on one window, one letter or digit. Jump back to that
  window from anywhere with two keys. If the window closes, the mark
  disappears.
- **Scratchpad**: a window you hide and recall with one key (Super+minus),
  for example a calculator or a notes terminal.

## 3. Starting Hikaru

### 3.1 Before the first start

1. Install Hikaru and the programs of the table above:
   `sh scripts/hikaru-install --session --user-config` does both and applies
   the session theme. [INSTALL.md](INSTALL.md) lists every program and its
   package name, and how to update later.
2. If you installed by hand: install the terminal, `foot` and `tmux`. The
   samples start foot with tmux inside it (section 5.1). On FreeBSD foot also
   needs a font: `pkg install foot tmux dejavu`. On Arch: `pacman -S foot tmux`.
3. Copy the sample configuration (details in
   [CONFIGURATION.md](CONFIGURATION.md)):

   ```sh
   mkdir -p ~/.config/hikaru
   cp data/hikaru.conf ~/.config/hikaru/hikaru.conf           # Linux
   cp data/hikaru.freebsd.conf ~/.config/hikaru/hikaru.conf   # FreeBSD
   ```

4. Check it:

   ```sh
   hikaru --check
   ```

   `...: OK` means Hikaru will start with it. Warnings about programs that
   are not installed are fine for a first test.

   The Linux sample uses the keyboard layout `eu`. If `--check` answers
   `keyboard layout does not build`, that layout is not installed on your
   system: change the line `xkb-layout eu` to `xkb-layout us` (or `pl`, ...).

5. FreeBSD only: as root, start seatd once and put yourself in the `video`
   group (your login name instead of `YOU`), then log out and in again:

   ```sh
   sysrc seatd_enable=YES
   service seatd start
   pw groupmod video -m YOU
   ```

   The graphics driver, the lock before suspend, and more are in
   [FREEBSD.md](FREEBSD.md). `sh scripts/hikaru-freebsd-check` prints what is
   still missing. On Linux, logind (systemd) does this job and nothing is
   needed.

### 3.2 Start it

Log in on a text console (Ctrl+Alt+F2 if a graphical login is running) and
type the line below. Remember which console it is: Ctrl+Alt+F1 to F12 switch
between consoles inside Hikaru too, and the same keys bring you back.

```sh
dbus-run-session hikaru 2> ~/hikaru.log
```

`dbus-run-session` gives the notifications (mako) the message bus they need.
Without it, or without D-Bus installed, plain `hikaru 2> ~/hikaru.log` works
too. `2> ~/hikaru.log` keeps Hikaru's messages in a file. If something goes
wrong, that file says why. Read it later with `less ~/hikaru.log`.

A display manager such as Ly can start Hikaru too: the session is called
"Hikaru". See the README section "Ly".

### 3.3 What you see

The wallpaper (or a plain dark background when neither `wbg` nor `swaybg` is
installed: run `hikaru-wallpaper` in a terminal to see why). The bar shows
only on the monitor DP-1 or one with 2560x1080 pixels, and there are no icons
and no start button. That is normal. Press **Super+Return**: a terminal
opens. Press **Super+d**: the program menu appears at the top (if `wmenu` is
installed). Type `firefox` and press Return.

### 3.4 Stop it

Press **Super+Shift+Escape**. Hikaru closes and you are back on the console.
`hikaructl action stop` does the same from a terminal.

### 3.5 If nothing works

If you are stuck inside Hikaru, these keys work even if your configuration
forgot to bind them: **Super+Return** (terminal), **Super+q** (close
window), **Super+Tab** and **Super+Shift+Tab** (next or previous window),
**Super+Shift+Escape** (leave Hikaru). Your own `bind` lines can reuse those
keys for something else; then the safety key is replaced.

**Ctrl+Alt+F1** to **Ctrl+Alt+F12** go to another console. Nothing in Hikaru
can take these keys: not a `bind` line, not a program that grabs the
keyboard, not the lock screen. Log in there and look at `~/hikaru.log`, or
end the session with `pkill -x hikaru`. Your windows are untouched meanwhile;
switch back to the console Hikaru runs on, and every monitor shows what it
showed before.

If Hikaru does not start at all, it printed the reason. Look at
`~/hikaru.log`, or start it without `2>` to read the message on screen. The
most common reasons:

| Message | Meaning | Fix |
| --- | --- | --- |
| `invalid configuration: line 12: ...` | a mistake in your file | see [CONFIGURATION.md](CONFIGURATION.md) section 6 |
| `XDG_RUNTIME_DIR must be an absolute, private directory` | the login did not create your runtime directory | log in on a real console or through a display manager; on FreeBSD see [FREEBSD.md](FREEBSD.md) |
| `failed initializing input adapter` | the keyboard layout name does not exist | fix `xkb-layout` |
| `failed creating backend` or `failed starting backend` | no permission for the screen or keyboard | FreeBSD: start seatd and join `video`; Linux: log in on a real console |

## 4. Everyday keys

These are the keys of the shipped sample files (`data/hikaru.conf`,
`data/hikaru.freebsd.conf`). A file with its own `bind` lines uses only
those lines. `man hikaru` lists the defaults too.

### 4.1 Programs

| Keys | What happens |
| --- | --- |
| Super+Return | open the terminal |
| Super+d | program menu (`hikaru-menu`, which runs wmenu) |
| Super+b | browser (`firefox`) |
| Print | screenshot (`hikaru-screenshot`), saved in `~/Pictures/Screenshots`; with the sample file nothing else may copy the screen |
| brightness and volume keys | brighter, dimmer, louder, quieter, mute |
| Super+Shift+n | dismiss one notification |

### 4.2 Windows

| Keys | What happens |
| --- | --- |
| Super+q | close the window you are typing in |
| Super+Tab / Super+Shift+Tab | next / previous window on this sheet |
| Super+h, j, k, l | move the keyboard to the window on the left, below, above, right (like Vim) |
| Super+Shift+h, j, k, l | move the window itself in that direction |
| Super+f | fullscreen on / off |
| Super+m | maximise on / off (covers the screen but stays a normal window) |
| Super+n | minimise (hide). Super+\` right afterwards brings it back; later, jump to its mark (section 6) |
| Super+s | floating on / off (section 5) |
| Super+u | jump to the window that asked for attention (urgent) |
| Super+\` (grave) | jump back to the window you were in before |

### 4.3 Sheets and workspaces

| Keys | What happens |
| --- | --- |
| Super+1 ... Super+6 | show sheet 1 ... 6 of this workspace |
| Super+Shift+1 ... 6 | send this window to sheet 1 ... 6 |
| Super+Alt+1 ... 6 | show workspace 1 ... 6 |
| Super+Ctrl+1 ... 6 | send this window to workspace 1 ... 6 |
| Super+Shift+\` | back to the previous workspace |
| Super+Ctrl+n / Super+Ctrl+p | next / previous sheet |
| three fingers left / right on the touchpad | previous / next workspace |
| three fingers up / down | previous / next sheet |

### 4.4 Several monitors

| Keys | What happens |
| --- | --- |
| Super+] / Super+[ | send this window to the next / previous monitor |
| Super+Ctrl+] / Super+Ctrl+[ | move the keyboard to the next / previous monitor |

To see and change the monitors, run `hikaru-outputs` in a terminal: it lists
each one with its size, refresh rate, rotation, and whether it stands
landscape or portrait. `hikaru-outputs identify` shows each monitor's name
on that monitor, and `hikaru-outputs set NAME ...` changes it (CONFIGURATION.md
7.7).

### 4.5 Session

| Keys | What happens |
| --- | --- |
| Super+Shift+m | lock the screen now |
| Super+Shift+c | reload the configuration file |
| Super+Shift+Escape | leave Hikaru |

### 4.6 Copy and paste

Ctrl+C and Ctrl+V are the program's own (Ctrl+Shift+C and Ctrl+Shift+V in a
terminal). In a terminal, `wl-copy` and `wl-paste` do the same for scripts, and
Neovim uses them for its `+` register.

Windows from a jail (section 7.17 of [CONFIGURATION.md](CONFIGURATION.md)) have a
clipboard of their own for each jail. Two more keys carry a text across:

| Keys | What happens |
| --- | --- |
| Super+Ctrl+c | take the text that you have just copied in this window |
| Super+Ctrl+v | give it to the clipboard of this window; then paste as usual |

## 5. Layouts and floating windows

Each sheet has a layout. Super+c (or Super+space) switches to the next one in
this order: split, stack, full, grid, scroll. Super+Alt+s, t, f, g, c pick one
directly.

```text
grid (default)       split                stack / full         scroll
+------+------+      +----+----+----+     +--------------+     ...+------+...
|  1   |  2   |      |    |    |    |     |              |        |      |
+------+------+      | 1  | 2  | 3  |     |  only the    |      2 | [3]  | 4
|  3   |  4   |      |    |    |    |     |  window you  |        |      |
+------+------+      +----+----+----+     |  are in      |     ...+------+...
                                          +--------------+
```

- **grid**: every window gets a tile; the tiles do not overlap.
- **split**: windows side by side in columns.
- **stack** and **full**: only the window you are in is shown, over the
  whole screen. Super+Tab moves to the next one.
- **scroll**: one column per window, the current one in the middle; the
  others slide off the edges.

A **floating** window ignores the layout: it keeps its own size and
position and lies above every tiled window (a fullscreen window still covers
it). Dialogs (save, open, settings) are usually floating. Super+s makes any
window floating or tiled again. A floating window may hang over the edge of
the screen, also onto the next monitor; a strip of it always stays on its own
screen so you can grab it again. Moving it with the keys (Super+Shift+h/l, or
Super+Shift+r then h/l) until its middle is on the other monitor moves it
there.

A tiled window always stays inside its tile. A program that cannot be made
that small (a browser with a large minimum width) is cut at the tile edge
instead of covering its neighbour; make the tile wider, or the window
floating, to see the rest.

On a very wide monitor (wider than 16:9) a single window is not stretched:
it is a 16:9 column in the middle. Fullscreen still uses the whole screen.

### 5.1 How windows look

Like in Hikari:

- **No title bars.** Hikaru asks every program to leave out its title bar
  and its own frame, and draws none itself. Most programs follow: Qt
  programs, GTK3 programs, foot. Programs built with GTK4/libadwaita always
  draw their own header bar, and Firefox draws its tab strip at the top;
  Hikaru cannot remove those. Without a title bar there is no close button:
  close windows with **Super+q**.
- **Square corners, no shadows.** Hikaru tells every window it is "tiled" on
  all four sides. Toolkits then draw square corners and no drop shadow.
- **One border.** Every window has the same frame, `border` pixels wide
  (2 in the samples, 1 without a file). Only its colour changes: blue-ish
  for the window you type in, grey for the others, red for urgent windows
  and while a mode waits for a key. Changing focus never resizes a window.

### 5.2 The terminal: foot and tmux

Super+Return opens **foot**, and foot starts **tmux** in the session called
`main`. The first Super+Return creates that session; every further
Super+Return opens another window *attached to the same session*. Your
shells keep running when you close a terminal window, and come back with the
next Super+Return.

tmux basics (the prefix is **Ctrl+b**, press it, release, then the key):

| Keys | What happens |
| --- | --- |
| Ctrl+b c | new tmux window (a new shell) |
| Ctrl+b n / Ctrl+b p | next / previous tmux window |
| Ctrl+b % / Ctrl+b " | split the tmux window left-right / top-bottom |
| Ctrl+b arrow | move between those splits |
| Ctrl+b d | detach: close the terminal, keep everything running |

`man tmux` has the rest. To get a plain shell without tmux, change the
`terminal` line (see [CONFIGURATION.md](CONFIGURATION.md) section 7.1).

## 6. Modes: keys that wait for one more key

Some keys switch Hikaru into a **mode**. In a mode, the next plain key is
an answer, not typing. **Escape always leaves a mode.** While a mode is
active, the border of your window has the urgent colour, so you can see that
Hikaru is waiting.

| Press | Then | Result |
| --- | --- | --- |
| Super+r (resize) | h, j, k, l as often as you like, then Escape | the window gets narrower, taller, shorter, wider |
| Super+Shift+r (move) | h, j, k, l, then Escape | the window moves 24 pixels per press (it becomes floating) |
| Super+Shift+' (set mark) | a letter or digit, e.g. `e` | this window is now mark `e` |
| Super+' (jump to mark) | the same letter, `e` | you are back at that window, wherever it is |
| Super+Shift+g (group) | a letter or digit, e.g. `w` | this window joins group `w` |
| Super+, (sheet) | a digit 1-6 | show that sheet |
| Super+. (workspace) | a digit 1-6 | show that workspace |
| Super+o (overview) | h, j, k, l to pick, Super+o or Escape to leave | all windows of the workspace side by side |

Groups after you made some:

| Keys | What happens |
| --- | --- |
| Super+g | hide or show the group of this window |
| Super+Ctrl+g | go to the next group |
| Super+Ctrl+Shift+g | show only this group; press again to show all |
| Super+Ctrl+Shift+v | put this window into the group of the window you were in before |

## 7. Which window gets the keyboard

This is called **focus**. Hikaru is careful about it so nothing steals your
typing.

- A window you started yourself (Super+Return, Super+d, any `exec` key) gets
  the keyboard when it opens.
- The very first window, and a dialog of the window you are in, get it too.
- `wl-copy` and `wl-paste` borrow it for a moment, or they could not reach the
  clipboard. You may see a dot in the middle of the screen.
- Any other new window does **not** take the keyboard. It is marked
  **urgent** (red border, `color-urgent`). Press Super+u to go to it.
- With `focus-follows-mouse on` the window under the mouse pointer gets the
  keyboard. The samples set it `off`; the compiled default is `on`.

## 8. Locking and sleep

- Super+Shift+m locks the screen. It is blank at first; type your password
  (`waylock` turns grey as you type and red when it is wrong) and press
  Return.
- With `idle-lock 300` in `hikaru.conf` it also locks after five minutes
  without a key press or a mouse move. A film holds that off.
- While locked, no window gets keys and no window is visible. If the lock
  program crashes, the screen stays locked and Hikaru starts it again.
- Without an installed lock program the screen does not lock at all, for you
  could not get back in. The log and `hikaru --check` say so.
- If `stasis` is installed, `hikaru-autostart` starts it with
  `~/.config/hikaru/stasis.rune`: it locks after a while of no input, then
  turns screens off, then suspends (laptop plan). The desktop plan
  `stasis.desktop.rune` never suspends.
- `hikaru-suspend` refuses to suspend unless the screen is locked.

## 9. Asking Hikaru questions: hikaructl

Run these in a terminal inside Hikaru.

| Command | Answer |
| --- | --- |
| `hikaructl state` | short summary: lock state, mode, how many windows, workspaces ... |
| `hikaructl views` | every window with its workspace, sheet and group |
| `hikaructl outputs` | every monitor with its name (DP-1, eDP-1 ...), size, refresh rate, rotation, orientation, scale, make and model (`hikaru-outputs` shows the same as a table) |
| `hikaructl modes` | the sizes and refresh rates each monitor offers |
| `hikaructl subscribe` | prints `changed` every time something changes, until Hikaru stops (what the bar listens to) |
| `hikaructl input` | keyboards, mice, touchpads and their names |
| `hikaructl security` | is it locked, when does it lock by itself, does a window keep it awake |
| `hikaructl reload` | read the configuration file again |
| `hikaructl lock` | lock the screen |
| `hikaructl action sheet 2` | do any key action by name, here "show sheet 2" |
| `hikaructl --redact views` | the same list with titles hidden, safe to paste into a bug report |

`man hikaructl` lists every command and action. `hikaructl` can only
reach the session of the same user, and it can never run arbitrary
programs.

## 10. Where things are

| Path | What it is |
| --- | --- |
| `~/.config/hikaru/hikaru.conf` | your configuration |
| `~/.config/hikaru/stasis.rune` | your idle plan (lock, screen off, sleep) |
| `~/.config/hikaru/wallpaper` | your wallpaper image (optional) |
| `~/.config/mako/config` | your notification style (optional) |
| `/usr/local/etc/hikaru/` | the installed samples (`/etc/hikaru/` for a `/usr` install) |
| `$XDG_RUNTIME_DIR/hikaru-wayland-*.sock` | the control socket `hikaructl` talks to |

Manual pages: `man hikaru`, `man hikaructl`, `man 5 hikaru.conf`.
