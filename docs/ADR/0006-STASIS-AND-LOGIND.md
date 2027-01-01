# Stasis Idle Manager and Compositor logind Adapter

Date: 2026-09-22
Status: Accepted for the current implementation, not a hardware certification.
Supersedes: [0005-SESSION-IDLE-AND-POWER](0005-SESSION-IDLE-AND-POWER.md) for idle-manager choice and lock-before-sleep signalling.

## Context

ADR 0005 used hypridle plus a Hikaru-owned `hyprland-lock-notify-v1` global so
`inhibit_sleep=3` could wait for Core LOCKED. Stasis 1.6.x is the selected idle
manager. It tracks a foreground locker and login1 `LockedHint`. It does not
require a Hyprland protocol. Advertising `hyprland-lock-notify-v1` is no longer
justified.

wlroots 0.20's `wlr_idle_notifier_v1_create` advertises `ext-idle-notify-v1`
version 2. Stasis 1.6 binds that version. Compositor idle timeouts still use
inhibitor-aware `get_idle_notification`. The v2 `get_input_idle_notification`
object is used by Stasis only to report input resume. Hikaru does not invent a
higher version.

## Decision

- Keep waylock, wbg, Stasis, wlopm, TLP, systemd-logind, brightnessctl, PowerTOP,
  uwsm, and greetd/tuigreet outside Core. Do not add Sway session utilities,
  hypridle, hyprlock, or the Hyprland compositor. Do not copy GPL Stasis source.
- Remove `hyprland-lock-notify-v1`. Core lock state remains the source of truth.
- When libsystemd is present, Hikaru opens the system bus, takes a logind
  `sleep` delay inhibitor while Core is NORMAL, and calls `SetLockedHint(true)`
  only after Core is LOCKED (protected presentation, same moment as
  `ext-session-lock-v1` `locked`). `SetLockedHint(false)` and a fresh delay
  inhibitor follow return to NORMAL. Locker death while LOCKED does not clear
  the hint. `PrepareForSleep(true)` requests the configured locker if Core is
  still NORMAL. Without libsystemd the compositor logs that lock-hint and delay
  inhibit are off.
- Default locker remains `hikaru-lock` (waylock colors, no `-fork-on-lock`).
  Skip compositor locker spawn unless Core lock is NORMAL. `pgrep -x waylock`
  skips a second wrapper. (Both superseded: Hikaru locks by itself and starts
  the locker again when it dies, [ADR 0029](0029-LOCK-WITHOUT-ITS-LOCKER.md);
  the process list is not asked, [ADR 0027](0027-FREEBSD-HOST.md).)
- Primary startup is `autostart hikaru-autostart` after `WAYLAND_DISPLAY`.
  If `INVOCATION_ID` is set and `uwsm` is on PATH, autostart runs `uwsm finalize`
  for the compositor environment. Optional systemd --user units and greetd
  examples must not be enabled beside autostart, and meson install does not
  replace the host display manager.
- Stasis uses `stasis -c` with Hikaru directories. Sequential timeouts (Stasis
  1.6.x): 300 s lock, +300 s `wlopm --off '*'`, +1200 s `hikaru-suspend`
  (cumulative 5 / 10 / 30 minutes). Laptop chassis copies live under `ac:` and
  `battery:`. `enable_loginctl_integration` is PrepareForSleep/wake, not lock
  tracking. `prepare_sleep_command` is `None`: Hikaru owns lock-before-sleep
  through the delay inhibitor. A Stasis `prepare_sleep_command hikaru-lock`
  can exit 0 because waylock is already running, which is not Core LOCKED.
  `inhibit_apps` stays empty. D-Bus and Wayland inhibitors plus login1 idle
  holds are the supported inhibit paths. No `lid_close_action` suspend
  (logind owns the lid).
- `hikaru-suspend` checks `hikaructl security` once and refuses unless
  `lock=locked`. It does not poll, sleep, or request the locker.
- Brightness keys spawn `brightnessctl`. TLP and logind drop-ins remain
  examples under `$datadir/hikaru/session`.

## Consequences

- Lock-before-managed-sleep is race-free only when the monitors show a
  protected frame in time and the delay inhibitor is held. (It used to depend
  on waylock as well; not since
  [ADR 0029](0029-LOCK-WITHOUT-ITS-LOCKER.md).) Else logind may still
  sleep after `InhibitDelayMaxSec` (example drop-in uses 15 s; systemd often
  defaults to 5 s). Forced suspend, emergency power, and operations outside
  the managed user session are not covered.
- `loginctl lock-session` is a request. Stasis may start `hikaru-lock`. A
  positive `LockedHint` is a completed-state indication published by Hikaru
  after Core LOCKED, not after spawning the locker.
- Headless tests cover session lock, helper arguments, sequential Stasis
  config tokens, brightness bindings, logind adapter init/finish, and suspend
  refusal. waylock, wbg, Stasis, wlopm, lid, resume, TLP, greetd, uwsm, and
  battery behavior remain unvalidated on hardware.
- `data/stasis.desktop.rune` is an opt-in desktop plan with lock and display
  power and no suspend step. Autostart still loads `stasis.rune` unless
  `HIKARU_STASIS_CONF` or the user config path selects the desktop file.
  See [ADR 0009](0009-DESKTOP-OUTPUT-PROFILES.md).
