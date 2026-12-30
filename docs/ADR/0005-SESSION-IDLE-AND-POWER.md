# Session Idle and Power Stack

Date: 2026-09-22
Status: Superseded by [0006-STASIS-AND-LOGIND](0006-STASIS-AND-LOGIND.md) for
idle-manager choice and lock-before-sleep signalling, and by
[0029-LOCK-WITHOUT-ITS-LOCKER](0029-LOCK-WITHOUT-ITS-LOCKER.md) for who locks.
Kept as the record of the hypridle / `hyprland-lock-notify-v1` slice.

## Context

Daily use needs lock, idle timeouts, display power, suspend, lid handling, and
a static wallpaper. Those are not compositor Core features. The previous
helpers used swaylock, swaybg, and swayidle, and `hikaru-suspend` polled
`hikaructl security` with `sleep 0.2`. hypridle `inhibit_sleep=3` waits for
`hyprland-lock-notify-v1` and does not enable that mode if the global is
absent. `inhibit_sleep=1` releases the delay inhibitor when `before_sleep_cmd`
is launched, which is not lock confirmation.

## Decision (historical)

- Keep waylock, wbg, hypridle, wlopm, TLP, systemd-logind, and PowerTOP outside
  Core. Do not add Sway session utilities or the Hyprland compositor.
- Implement a small read-only `hyprland-lock-notify-v1` global over existing
  Core lock state. Emit `locked` only when Core is LOCKED, which is after
  protected presentation and the same moment as `ext-session-lock-v1` `locked`.
  Emit `unlocked` only after returning to NORMAL. Hide the global from
  security-context clients. Do not advertise other Hyprland protocols.
- Default locker is `hikaru-lock`, a wrapper that execs waylock with
  init `0x000000`, input `0x202020`, failure `0x8b0000` (colors superseded
  by [ADR 0019](0019-SESSION-THEME.md): `0x1e1e2e`, `0x313244`,
  `0xf38ba8`). Do not pass
  `-fork-on-lock`; Hikaru reaps the locker PID. Skip compositor locker spawn
  unless Core lock is NORMAL. `pgrep -x waylock` skips a second wrapper.
- Primary startup is `autostart hikaru-autostart` after `WAYLAND_DISPLAY`.
  Optional systemd --user units are examples and must not run beside autostart.
- hypridle uses an explicit config path (`-c`) under Hikaru directories.
  Timeouts: 300 s lock, 600 s `wlopm --off '*'`, 1800 s `systemctl suspend`,
  `inhibit_sleep=3`, `before_sleep_cmd=loginctl lock-session`,
  `after_sleep_cmd=wlopm --on '*'`.
- `hikaru-suspend` checks `hikaructl security` once and refuses unless
  `lock=locked`. It does not poll, sleep, or request the locker. Lid and idle
  suspend go through logind plus hypridle's delay inhibitor.
- TLP and logind drop-ins are examples installed under `$datadir/hikaru/session`.
  meson install does not modify `/etc/systemd/logind.conf.d` or `/etc/tlp.d`.

## Consequences (historical)

- That lock-notify global existed only to support hypridle `inhibit_sleep=3`.
- Stasis 1.6 uses foreground locker tracking and login1 `LockedHint` instead.
  See ADR 0006.
