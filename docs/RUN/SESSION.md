# Running a Hikaru Session

Date: 2026-09-14

## What this session is

Hikaru is a compositor: seats, outputs, views, workspaces, sheets, groups,
marks, lock, and a local control socket. Launchers, bars, notification
daemons, and terminals are external programs.

Ghostty is the intended daily terminal and the primary compatibility target.
It is not a Hikaru dependency. If `ghostty` is absent, change the `terminal`
key to another unqualified command name.

## Configuration

Search order: `HIKARU_CONFIG`, `$XDG_CONFIG_HOME/hikaru/hikaru.conf`,
`~/.config/hikaru/hikaru.conf`, `/etc/hikaru/hikaru.conf`, compiled defaults.

Useful keys: `terminal`, `locker`, `xkb-layout`, `xkb-variant`, `xkb-options`,
`repeat-rate`, `repeat-delay`, `sheets`, `layout`, `workspace`, `bind`.

Default bindings include sheet switch (`Super+1..9`), move to sheet
(`Super+Shift+1..9`), workspace switch (`Super+Alt+1..8`), move to workspace
(`Super+Ctrl+1..8`), minimize (`Super+n`), lock (`Super+o`), and reload
(`Super+r`). Modal mark/group/sheet/workspace entry is documented in the
sample file. The same user-model actions are available from `hikaructl action`
for scripts and Neovim without a plugin framework. `hikaructl output-disable ID`
and `output-enable ID` toggle outputs without a layout GUI.

## Locking

`Super+o` or `hikaructl lock` spawn the configured locker (default `swaylock`).
The compositor does not lock until an `ext-session-lock-v1` client connects.
While locked, normal clients are hidden and do not receive focus or input.

## Known session limits

This tree has headless protocol and Core tests. It does not record Ghostty or
Firefox interactive use, physical hotplug, suspend/resume, GPU scanout, or
battery measurements. Do not treat it as a certified daily driver.
