# Physical laptop validation

Date: 2026-09-22

This checklist is not passed. Record commit, kernel, GPU, outputs, and package
versions in [GATES.md](../STATUS/GATES.md) when a run happens. Nested Sway is
not lid, DRM, or battery evidence. Headless wlroots 0.20.2 tests are not a
DRM, GPU, or battery result.

## wlroots 0.20 on the Arch laptop

HARDWARE VALIDATION REQUIRED. Do not change greetd, TLP, or logind to perform
this check. Start from a TTY with the existing seat.

Record `git rev-parse HEAD` and `pkg-config --modversion wlroots-0.20` in the
notes for the run. This slice was built against wlroots 0.20.2
(`>=0.20.2,<0.21`).

## Adaptive grid and geometry

PHYSICAL VALIDATION REQUIRED. Headless Core tests are not this checklist.
The daily sample uses `layout grid`, `border 2`, gaps 8/4, and
`focus-follows-mouse off`. Steps that name `border 0` or
`focus-follows-mouse on` set that key for the check, then restore the sample.
The terminal is the sample's foot running tmux.

1. [ ] foot tiled: one window fills the usable area inside the sample 2 px border, stable size after a few seconds
2. [ ] foot floating: Super+Shift+space (or the configured float binding) keeps a useful size and position; toggling back to tiled and to floating again restores that floating box; it does not jump to 640×480 or shrink on each commit
3. [ ] Firefox tiled: ordinary window, not forced fullscreen
4. [ ] Firefox floating: same size rules as foot floating
5. [ ] Six foot windows on one sheet: adaptive grid, no overlap, gaps match `gap_inner` / `gap_outer`
6. [ ] More tiled windows than the page holds: no overlap, no automatic move to another sheet, none minimized or floated by the compositor
7. [ ] Super+Tab / Super+Shift+Tab (focus-next / focus-previous) reaches every tiled window, including ones that were off the first page; the focused tile is visible
8. [ ] A floating window stays above the grid and is not resized by the grid
9. [ ] Super+1 then Super+2: the sheet changes in one step. No slide, fade, or a frame of the other sheet. Repeat with the destination empty, and with both sheets populated. Repeat with wbg running and without it
10. [ ] Workspace switch (`Super+Alt+1` / `Super+Alt+2` in the sample config) is immediate and does not slide the desktop
11. [ ] Fullscreen a tiled window, then leave fullscreen: it returns to the grid, not to a stored fullscreen rectangle. Maximize and unmaximize do the same
12. [ ] External monitor: grid uses that output's logical usable area; unplug returns windows to the internal panel without overlap
13. [ ] Screenshot the background after a normal install, with no `HIKARU_WALLPAPER` and no `~/.config/hikaru/wallpaper`. `wbg` (no `-s`, no `-m`), or `swaybg -m fill` where wbg is not installed, shows the installed `hikaru-main.png` at its original aspect ratio. Do not stretch it and do not substitute another image. A single tiled window covers the usable area; the image is the background behind windows and in the outer gap
14. [ ] No client-drawn titlebar or window buttons on foot, a Qt application, and a GTK3 application (KDE server-decoration). A GTK4/libadwaita header bar and the Firefox tab strip may remain. Floating and tiled GTK3 and GTK4 windows have square corners and no drop shadow (ADR 0018)
15. [ ] The sample `border 2` draws a frame and does not shrink the window on each commit. Set `border 0`, reload, and confirm the frame is gone, then restore `border 2`
16. [ ] A stationary floating window does not change size across repeated identical client commits
17. [ ] No horizontal transition while switching sheets or workspaces (same observation as 9 and 10, judged on the pixels)
18. [ ] Focus stays on the window that was focused across sheet switches, output changes, and float toggles, unless the binding itself moves focus
19. [ ] Portrait panel, or an external monitor rotated in the firmware: the picture is upright, `hikaructl outputs` shows a quarter-turn transform, and two tiled windows stack on the tall logical area
20. [ ] Two monitors side by side: each shows its own workspace; `Super+Alt+` the other workspace focuses that monitor without blanking the first; the pointer and `Super+l` / `Super+h` move focus across; a monitor placed above the other is reached with `Super+k`
21. [ ] Desktop monitor rotated on a stand: `output CONNECTOR transform 90` (name from `hikaructl outputs`) shows an upright picture. DRM panel orientation does not report that stand rotation
22. [ ] Two desktop monitors with explicit `position` and `workspace` keep those assignments across reload; a shared workspace name shows its views on the focused output
22a. [ ] `hikaru-outputs` lists every connected monitor with the refresh rate, make, model, and size the monitor reports, and `landscape` or `portrait` matching how it stands; `hikaru-outputs modes NAME` lists its modes with the current one marked; `hikaru-outputs identify` shows each name on the right monitor; `hikaru-outputs set NAME mode WxH@HZ` with a listed mode, then `portrait`, then `left-of OTHER`, each apply at once and survive a log-out
23. [ ] Volume keys change the default sink through `wpctl` when PipeWire is running; a missing `wpctl` is a log line, not a compositor failure
24. [ ] With `stasis.desktop.rune` selected, idle locks and blanks and does not suspend. The laptop `stasis.rune` still suspends
25. [ ] Ultrawide (wider than 16:9): one tiled foot is a centered 16:9 column, not a full-width strip. Super+f covers the panel. Two tiled windows sit side by side. Five tiled windows use more than one row. Idle `hikaructl renderer` does not show a continuous submit stream
26. [ ] A background window mapping while foot is focused does not take the keyboard; the urgent color is available when `border` is greater than 0. A dialog of the focused window does take the keyboard. Super+Return still focuses the new terminal
27. [ ] `window-rule` for Firefox's `app_id` places that window on the named workspace without pulling the keyboard off foot unless Firefox was the launched client
28. [ ] `output CONNECTOR serial SERIAL` still applies after the cable moves to another connector. A different panel on the old connector does not inherit that mode
29. [ ] `pointer-accel` and `pointer-accel-profile flat` change a mouse and a touchpad. `shortcuts-inhibit fullscreen` lets a fullscreen client take Super and leaves Super to Hikaru otherwise
30. [ ] `output DP-1 adaptive-sync on` enables variable refresh on a monitor that supports it. A panel that does not support it keeps the previous mode and logs the rejection
31. [ ] With `border 0` and `resize-edge 4`, a left-button drag on the inside edge of a floating window resizes it. The same drag on a tiled terminal is a client click. Super+left drag still moves
32. [ ] `window-rule firefox title Picture-in-Picture floating` floats that window and does not move an ordinary Firefox window that already matched a weaker rule
33. [ ] Changing `xkb-layout` to an installed layout and reloading updates the keymap without restarting the session. A layout name that does not exist is rejected and the previous keymap remains
34. [ ] Super+Ctrl+n wraps sheets. Super+Ctrl+g walks groups. Super+Ctrl+Shift+g hides the other groups. Super+Ctrl+Shift+v joins the focused window to the previous window's group and does not invent one
35. [ ] Entering move, mark, group, sheet, or workspace mode turns the focused window's border to the urgent color without resizing any window; Super+Tab between two windows does not make either one redraw at a new size
36. [ ] A three-finger swipe left or right changes workspace. A three-finger swipe up or down changes sheet. A pinch still reaches Firefox. The same swipe does nothing while locked
37. [ ] With mako installed, `notify-send hikaru hello` appears on the focused output in the session colors. Super+Shift+n dismisses it. The same notification is not visible while the session is locked. A missing mako is one autostart log line and Hikaru still runs
38. [ ] After `hikaru-theme`, foot, tmux, the Super+d menu (`hikaru-menu`), the lock screen, mako, and a GTK program (and Firefox) use the session colors; foot uses a monospace font; an idle tmux causes no frames (`submitted=` in `hikaructl renderer` does not grow). On wmenu without `wmenu-run`, Super+d still lists and starts programs. Unplugging a monitor with a bar (hikaru-bar or waybar) closes that bar; its tray menus open and stay on screen

If step 9 or 17 still shows motion, note whether it is a single jump or a
multi-frame animation, whether wbg is running, and the output layout x from
`hikaructl outputs`. Hidden windows are no longer moved to (0, 0) in the scene.
There is no animation setting to disable.

```bash
pacman -Q wlroots0.20
pkg-config --modversion wlroots-0.20
python3 scripts/hikaru-preflight.py --profile hardware
```

Then, from a TTY, with `XDG_RUNTIME_DIR` private and DRM access through the
current logind seat:

- [ ] `hikaru` starts and prints `WAYLAND_DISPLAY`
- [ ] Seat and DRM open the internal panel without a second login manager
- [ ] foot with tmux, Neovim, and Firefox map, take keyboard focus, and survive workspace and sheet changes
- [ ] Touchpad motion, click, and scroll reach the focused client
- [ ] The internal panel mode, scale, and an external monitor hotplug/unplug keep workspaces
- [ ] `wlopm` powers a panel off and on without disabling it logically
- [ ] waylock locks and unlocks; killing waylock does not reveal the desktop
- [ ] Stasis locks before suspend; resume stays locked
- [ ] Idle and video battery behavior are measured, not assumed

Keep a known-good session and a tested TTY recovery path before using Hikaru as
the greeter default.

## Session lock

- [ ] Super+Shift+m shows waylock (black, then dark gray on input, dark red on failure)
- [ ] Wrong password stays locked
- [ ] Correct password restores the previous workspace, sheets, and focus
- [ ] Second lock request does not start a second waylock
- [ ] Killing waylock while locked does not show the desktop
- [ ] Hikaru starts another waylock by itself, and that one can unlock
- [ ] With a menu open in Firefox, Super+Shift+m locks, the menu closes, and the password unlocks
- [ ] With waylock renamed, Super+Shift+m does not lock and the log says why
- [ ] Print saves a picture of the screen; `grim` in a terminal is refused and the log names its process
- [ ] Lock with two monitors; neither shows desktop content
- [ ] Hotplug a monitor while locked; the new output does not show the desktop
- [ ] Unplug a monitor while locked; the session stays locked

## Idle

Use production `data/stasis.rune` on the laptop. Use `data/stasis.desktop.rune`
on a desktop that must lock and blank without suspend. Use `data/stasis.test.rune`
only in a nested session that must not suspend the host.

- [ ] Five minutes idle: session locks
- [ ] Ten minutes idle: panels power off
- [ ] Thirty minutes idle: machine suspends while locked
- [ ] Input one second before a timeout resets that timeout
- [ ] Input after display-off restores panels and keeps the lock
- [ ] Firefox fullscreen video with a valid idle inhibitor delays lock/display-off
- [ ] Missing waylock or Stasis is visible in compositor/autostart logs
- [ ] `stasis info --json` and `stasis blame --json` report after idle
- [ ] login1 idle inhibitor (for example a long build) blocks only suspend

## Power

- [ ] `systemctl suspend` while unlocked: lock presents before sleep
- [ ] Lid close while unlocked: lock presents before sleep
- [ ] Resume with the lock still showing; typing does not reach clients
- [ ] Suspend while already locked, then resume still locked
- [ ] Resume with an external monitor attached
- [ ] AC and battery transitions under TLP (`tlp-stat -s`)
- [ ] Display restore after resume does not unlock
- [ ] Docked lid does not suspend if the example logind docked=ignore policy is applied

## Compositor

- [ ] Keyboard and pointer go only to waylock while locked
- [ ] Workspace and sheet state match the pre-lock session after unlock
- [ ] Output power off does not destroy workspaces
- [ ] Hotplug after resume keeps Core output identities coherent
- [ ] Brightness keys change the panel via brightnessctl
- [ ] `hikaructl renderer` does not show a continuous submit stream with idle, locked, powered-off panels

## Session startup

- [ ] TTY `dbus-run-session hikaru` still starts
- [ ] Optional: greetd + tuigreet starts `uwsm start -- hikaru.desktop` after review
- [ ] Optional: Ly lists Hikaru after `hikaru-ly-session` and a ly restart from another TTY
- [ ] wbg or swaybg shows the local wallpaper, or the compositor background if missing; `hikaru-wallpaper` then names the cause
- [ ] Clean logout tears down Stasis and wbg or swaybg
- [ ] Failed compositor startup returns to TTY; greetd is not the only path

## Session gaps

These follow ADR 0011. None of them has a physical run.

- [ ] Super+Alt+s, t, f, g, and c select split, stack, full, grid, and scroll on the focused sheet
- [ ] Super+u focuses an urgent window on another workspace and leaves the other windows where they are
- [ ] Super+` returns to the previously focused view, and Super+Shift+` returns to the previous workspace
- [ ] Super+Ctrl+] and Super+Ctrl+[ focus the other output without moving the focused view
- [ ] Super+minus hides the focused view and shows it again as floating, then restores the previous focus
- [ ] Destroying the output that shows a scratchpad window stashes it when no other enabled output shows that workspace
- [ ] Every window has the same border width; only the focused one has the focused color
- [ ] The bar is not over a fullscreen film, and a maximized Firefox has its tabs below the bar
- [ ] A window from a jail with a socket of its own has its frame on the GPU, also fullscreen, and so have its menus
- [ ] A password copied on the host cannot be pasted in a window from a jail; after Super+Ctrl+c there and Super+Ctrl+v here it can, and the bar shows it in between
- [ ] In Neovim, `"+yy` and `"+p` work with `wl-clipboard`, in tmux as well, and the keyboard is back at once
- [ ] Super+r paints the focused border with the urgent color and Escape clears it
- [ ] `layout scroll` on an ultrawide panel shows a 16:9 column and hides the off-screen column
- [ ] Super+o shows views from every sheet of the focused workspace, and leaving it follows the selected view
- [ ] wlsunset changes the panel through gamma control, and a security-context client cannot bind that global
- [ ] `gamma-temperature 3000` and a reload turn the panel orange at once, `0` turns it back, and a screenshot is not orange; the same after the panel was off
- [ ] `hikaructl renderer` says `drawing=gpu`, and the log names the GPU (`GL renderer:`) and not `llvmpipe`
- [ ] After a GPU hang (`dmesg`, Intel: `GPU HANG`) the session goes on, every window and the wallpaper are there again, and `gpu_resets=` in `hikaructl renderer` has grown
- [ ] `allow-tearing on` during fullscreen video does not fail the output if the backend rejects tearing
- [ ] An `input` line for one device name changes that device and leaves another pointer alone
- [ ] `animation-ms 0` does not schedule frames while the desktop is idle
- [ ] `blur dim` only changes unfocused window opacity
- [ ] Super+left drag moves a floating window with the pointer and drops it on release; a tiled window detaches and follows the same way
- [ ] Dragging a window titlebar (`xdg_toplevel.move`) follows the pointer and does not leave the button stuck in the client
- [ ] Super+Shift+r then `h`/`j`/`k`/`l` slides the focused view as floating; past the screen edge it hangs over, its middle on the next monitor moves it there; Escape drops it where it is
- [ ] On DP-1 (2560x1080), `hikaru-bar` appears after login in black, white, and grey with the star, the white workspace pill and its sheet marks (the current sheet red), follows Super+1..6 and Super+Alt+1..6 at once, shows the focused window's icon and title, the Wi-Fi or cable icon and address (the unplugged sign with the cable pulled or Wi-Fi off), the ZFS ring, and the clock, every icon sharp at the monitor's scale; it is not on the other monitors; windows start below it; `top` shows no hikaru-bar or hikaru CPU while idle (ADR 0024, ADR 0025)
- [ ] A floating window opened before a tiled one stays above it after Super+s; Firefox or a GTK window in a narrow tile is cut at the tile edge and does not cover its neighbour; its menus are not cut (ADR 0022)
- [ ] Set `focus-follows-mouse on` (the daily sample is `off`): moving the pointer onto a window focuses it, and a held button does not. Restore `off` afterward
- [ ] `night-light on` warms the panel inside the configured clock window and leaves 6500 outside it; wlsunset still owns the output while it holds gamma control

## Launch focus

- [ ] With foot already open, Super+Return opens a second foot window attached to the same tmux session `main` (the same shells), and that window takes the keyboard
- [ ] With Firefox already running, Super+b opens a new Firefox window that takes the keyboard
- [ ] A program started from a terminal, not from a Hikaru binding, opens urgent and does not take the keyboard
- [ ] An X11 program started by a binding opens urgent unless it is the first window; this is the documented limit

## Long session

Run a normal working day, or at least four hours, in one session: foot and
tmux with Neovim and SSH, Firefox with several tabs, workspace and sheet changes,
lock and unlock, and an external monitor if one is used. Sample the
compositor from a terminal inside the session:

```bash
sh scripts/hikaru-soak --interval 60 --output ~/hikaru-soak.csv
```

Stop it with Ctrl+C; it prints a summary. Close every window before the last
samples so the counts return to the start.

- [ ] `views`, `surfaces`, and `clients` return to their starting values after the windows close
- [ ] Open descriptors return to the starting value (a steady rise is a leak)
- [ ] Resident memory settles: after the first hour it grows by less than 1 MiB per hour
- [ ] Compositor CPU time stays under 1% of one core while idle (no input, no animation, no video)
- [ ] `submitted` does not increase while nothing on screen changes
- [ ] No compositor restart, lost keyboard focus, or stuck modifier during the day

Attach the CSV and the summary to the GATES entry for the run.

## Battery

Measure on battery, panel brightness fixed, Wi-Fi in the same state, after
the system has settled for five minutes. Run each workload for 15 minutes
with `hikaru-soak --interval 30`, which records the discharge rate in
`battery_mw` where the system reports it (Linux `power_now`, or
`current_now` and `voltage_now`; FreeBSD `acpiconf -i 0`).

- [ ] Idle desktop, one foot with tmux, nothing changing
- [ ] Neovim editing in foot and tmux
- [ ] Firefox reading a static page
- [ ] Firefox fullscreen 1080p video
- [ ] Locked with panels powered off
- [ ] The same five workloads under Sway on the same machine, as the baseline

Report the mean `battery_mw` per workload next to the Sway numbers. Do not
claim lower power than another compositor without those numbers. PowerTOP
may be used to find wakeup sources; do not apply its "tunables" as policy.

## FreeBSD

CI runs a whole FreeBSD session in a VM, with seatd, keys, waylock, and
consoles, but without a GPU, a real suspend, or a battery. On a FreeBSD
machine, follow [FREEBSD.md](FREEBSD.md), then:

- [ ] `sh scripts/hikaru-freebsd-check` reports nothing MISSING; keep its output with this record
- [ ] `dbus-run-session hikaru` from `ttyv1`, with seatd as a service, opens the monitor, keyboard, and touchpad
- [ ] foot, Neovim, and Firefox map and take the keyboard; workspace and sheet changes behave as on Linux
- [ ] `backlight` brightness keys and `mixer` volume keys from the FreeBSD sample work
- [ ] waylock locks and unlocks; killing it does not reveal the desktop, and another appears
- [ ] Five minutes without input lock the session (`idle-lock 300`); a film in Firefox holds that off
- [ ] `hikaru-suspend` refuses while unlocked, suspends with `acpiconf -s 3` while locked, and resumes locked
- [ ] With `hikaru_lock_enable=YES`, closing the lid or `acpiconf -s 3` in an unlocked session locks first and resumes locked; with waylock renamed, the suspend is cancelled and `/var/log/messages` says so
- [ ] An external monitor hotplug keeps workspaces
- [ ] Ctrl+Alt+F2 shows another console and Ctrl+Alt+F1 (or the console Hikaru runs on) brings the session back: same workspaces, modes, focus, and scratchpad windows; the same while locked, where it comes back locked
- [ ] The long-session and battery checks above, with `procstat` and `acpiconf` as the data sources

## Recovery if the locker fails

From a previously verified TTY, `pkill -x waylock`: that does not unlock, but
Hikaru starts another one. If none works, `loginctl terminate-session` or
`pkill -x hikaru`, and start the known-good session. Do not patch the
compositor to treat locker death as unlock.
