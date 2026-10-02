# Mako Notifications

Date: 2026-10-01
Status: Accepted for the current implementation, not a hardware certification.

## Context

Firefox, GTK, and Qt already send `org.freedesktop.Notifications`. Hikaru had
no process listening for them. The layer-shell protocol row already names mako
as a client, next to wmenu, fuzzel, and wbg.

A notification daemon inside the compositor would be a desktop component.
Swaync is a notification center. fnott is smaller and keyboard-native, and it
speaks the same bus name, but mako is the daemon those sessions already
install, it carries icons and actions, and an action can request focus through
`xdg-activation-v1`, which Hikaru already implements.

## Decision

- Hikaru does not implement `org.freedesktop.Notifications` and does not draw
  a notification surface.
- `hikaru-autostart` starts one `mako` when the binary is on `PATH`. A second
  process is not started. A missing binary is a log line. The compositor
  continues. Config order is `HIKARU_MAKO_CONF`, then
  `$XDG_CONFIG_HOME/mako/config` or `~/.config/mako/config`, then
  `/etc/hikaru/mako/config`. With no file, mako keeps its own defaults.
- The installed file is appearance data. It does not use mako's `exec` action,
  so the shipped config does not start a shell. At most three notifications
  are visible. The default timeout is five seconds when the sender does not
  set one. Critical urgency uses the urgent color, ignores the sender expiry,
  and uses the overlay layer. Other notifications stay on the top layer.
  `makoctl mode -a do-not-disturb` hides new notifications.
- Super+Shift+n runs `makoctl dismiss`. Super+n still minimizes. The named
  command is `dismiss`. The sample and the compiled defaults now have nine
  exec names. Super+e stays unbound.
- Mako is an ordinary layer-shell client. While the session is locking or
  locked, Hikaru disables that tree with the other ordinary layers. A
  notification is not lock content.

## Non-goals

No notification history view, no center, no sound, and no portal. Clipboard
history stays out. `on-notify=exec` is not part of the shipped file.

## Consequences

The autostart helper test covers the config path, a user file, an already
running mako, and a missing binary. Config tests cover the dismiss binding.
Mako itself was not started here. A real `notify-send`, a locked session, and
a second monitor remain unvalidated. Status stays NOT READY.
