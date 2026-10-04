# Hikari-style window presentation and the foot + tmux terminal

Date: 2026-10-04
Status: Accepted for the current implementation, not a hardware certification.
Supersedes: the `focus-border` decision in [ADR 0011](0011-SESSION-GAPS.md),
and README's statement that Ghostty is the intended terminal.

## Context

The owner asked for windows shown the way Hikari shows them: no title bar
where the application allows it, square corners, one plain border around every
window, and xterm with tmux as the main terminal. The foundations in
`AGENTS.md` still apply: Wayland-native, XWayland optional, minimal, no frame
without a reason.

The tree had four problems against that request:

- `xdg-decoration` already answered every client with server-side decoration,
  but GTK3 (Firefox, Thunderbird, GIMP 2) does not implement it. GTK3 reads
  only the older KDE `org_kde_kwin_server_decoration` protocol, which Hikaru
  did not offer, so GTK3 windows drew their own title bars.
- Core told a client it was tiled only on the edges that touch a neighbour.
  Floating windows, the outer edges of a split, and the centered 16:9 column
  were not tiled on every edge. GTK draws rounded corners and a drop shadow on
  every edge that is not tiled.
- The border width depended on focus and mode. `focus-border` wider than
  `border`, or any mode with `border 0`, changed the content size of the
  focused window, so every focus change or mode entry resized and redrew up to
  two clients. With the compiled defaults (`border 0`, `focus-border 1`) that
  happened on every Super+Tab. That violates "no frame is rendered without a
  reason".
- `terminal` took one program name, so `foot -e tmux` could not be written.

xterm has no Wayland backend. As the default terminal it would make the daily
session depend on XWayland (against "Wayland-native functionality must not
depend on XWayland"). It would expose what is typed in the terminal to every
other X11 client, because X11 clients can read each other's keyboard input.
And an xterm opened by a key would not take the keyboard: the launch credit is
spent per Wayland connection, and every X11 window arrives over the one
Xwayland connection. The owner chose foot with tmux instead.

## Decision

- Hikaru advertises `org_kde_kwin_server_decoration_manager` through wlroots
  with the default mode SERVER, next to `xdg-decoration`. A client that
  honours either protocol draws no title bar or frame; Hikaru draws only the
  border. wlroots marks the KDE protocol obsolete. When wlroots removes it,
  Hikaru removes it, and GTK3 windows draw their title bars again. GTK4 and
  libadwaita always draw their own decorations; Hikaru does not change that.
- Core presents every shown window as tiled on all four edges, floating and
  dialog windows included (`hikaru_state_view_presentation`). Toolkits that
  honour the tiled states draw square corners and no shadows. They may also
  drop their own resize handles; resizing stays with Hikaru (`resize-edge`,
  Super+r, a drag). The surface is still not cropped to its box: a client that
  ignores the states can still draw a shadow. (ADR 0022 now cuts tiled,
  maximized, and fullscreen windows to their box; floating ones are not cut.)
- One border width, `border`, for every window. Focus, urgency, and an active
  mode change only the border color. A focus change or a mode never changes a
  client's size. The compiled default is `border 1`, so focus has a visible
  color without a configuration file. `border 0` means no border and no mode
  color.
- `focus-border` is obsolete. It is still parsed, with its old range, so an
  existing file keeps loading. It has no effect. `hikaru --check`, startup, and
  reload say so.
- `terminal` takes literal arguments with the same rules as `exec`. The
  samples use `terminal foot -e tmux new-session -A -s main`: every
  Super+Return opens a foot window attached to one tmux session. The compiled
  default is `foot` alone, which works without tmux. `hikaru --check` warns
  when the program after `-e` is missing, because foot then closes at once.
- xterm with tmux stays a commented alternative in both samples, with its
  cost written next to it.

## Not taken from Hikari

Hikari draws an indicator with the view title, sheet, group, and mark. That
needs a text rendering dependency (cairo and pango, or fcft) and a design of
its own. It is not part of this decision. A mode is shown by the border color.

## Consequences

- Fewer client redraws: focus changes and modes no longer resize clients.
- GTK3 windows lose their title bars; their windows no longer show a close
  button, so Super+q is the way to close them. GTK header-bar applications keep
  their header bar, which is part of the application.
- A configuration that relied on a wider focused border shows the same width
  on every window after the update.
- The obsolete KDE protocol is one more global. It carries only a decoration
  mode and no data; it is not hidden from security-context clients.
- Physical checks are in [RUN/HARDWARE.md](../RUN/HARDWARE.md): Firefox,
  a GTK3 application, a GTK4 application, and Qt on a GPU session.
