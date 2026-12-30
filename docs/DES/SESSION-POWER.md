# Session, Idle, and Power Management

Date: 2026-09-22

Hikaru remains a compositor. Wallpaper, authentication UI, idle policy, display
power requests, and hardware power policy stay in external programs. The lock
itself does not: Hikaru locks, also without input when `idle-lock` is set, and
the external locker only asks for the password
([ADR 0029](../ADR/0029-LOCK-WITHOUT-ITS-LOCKER.md)).

## Compatibility matrix

| Feature | Existing implementation | Missing / limit | Required change | Verification |
| --- | --- | --- | --- | --- |
| `ext-session-lock-v1` | Hikaru locks before its locker runs; protected presentation before `locked`; a locker that dies or hangs is started again; nobody else may take over | Hardware locker, suspend/resume | None for protocol shape | Headless lock, locker, and presentation tests; waylock on FreeBSD in CI |
| Lock without input | `idle-lock` seconds, held off by an inhibitor for at most `idle-lock-limit` | Off unless set (300 in the FreeBSD sample) | None | Core and headless tests; FreeBSD session in CI |
| `ext-idle-notify-v1` | wlroots 0.20 advertises v2; activity from key, pointer, touch | Inhibitor-aware `get_idle_notification` still pauses idle. v2 `get_input_idle_notification` ignores inhibitors | Do not advertise a version above the wlroots global | Protocol client timeout 0 `idled`. Stasis 1.6 uses the inhibitor-aware object for lock timeouts and the v2 input object only to resume on input |
| `zwp_idle_inhibit_manager_v1` | Mapped inhibitors pause idle-notify and `idle-lock` while lock is NORMAL | Firefox video on hardware | None | Protocol client inhibit/uninhibit; a page's wake lock in Firefox on FreeBSD in CI |
| `zwlr_output_power_manager_v1` | Core `powered` flag; allowed while locked; preserves workspace/geometry | Physical panel power | None | Core, IPC, lifecycle, session tests |
| `zwlr_layer_shell_v1` | Background under content; hidden while locked; no exclusive keyboard on background | wbg on GPU | None | Headless layer-shell client |
| `hyprland-lock-notify-v1` | Removed | — | Stasis uses `LockedHint` | Registry tests no longer see the global |
| login1 delay inhibit / `LockedHint` | Optional libsystemd adapter | No session on some test hosts; `InhibitDelayMaxSec` | Present | `test_logind`; hardware lid/suspend |
| waylock | `hikaru-lock` wrapper | Not in Ubuntu 24.04 | External install | Helper argument test; hardware auth |
| wbg / swaybg | `hikaru-wallpaper --if-none` from autostart: one `wbg` without `-s`, else `swaybg -m fill -i` (ADR 0020). Order: `HIKARU_WALLPAPER`, user wallpaper file, installed `hikaru-main.png` | wbg is packaged only by Void; swaybg by Arch, Debian/Ubuntu, Void, FreeBSD. `wbg -m` is not a wbg option and exits | Background colour; `hikaru-wallpaper` in a terminal names the cause | Helper argument tests for both; asset is a PNG larger than 1 MiB |
| Stasis | `data/stasis.rune` laptop 300/300/1200 s; `data/stasis.desktop.rune` lock and blank only | Not in Ubuntu 24.04; no Hikaru app_id IPC; autostart does not switch by chassis | External install; copy the desktop file to use it | Helper config tokens; hardware idle |
| wlopm | Display power from Stasis | Physical DPMS | External install | Config tokens; hardware |
| brightnessctl | `exec brighter` / `dimmer`; XF86 keys | Hardware min level | External install | Config parser; hardware keys |
| wpctl | `exec louder` / `quieter` / `mute` on `@DEFAULT_AUDIO_SINK@` | PipeWire not required to start | External install | Config parser; hardware keys |
| TLP | Example only; TLP 1.6.1 keys | TLP 1.10 profile keys commented | Host review | `tlp-stat` on hardware |
| systemd-logind | Example drop-in; IdleAction=ignore | Lid/docked unvalidated | Host review | Hardware lid |
| uwsm / greetd+tuigreet | Example desktop and toml | Not applied by meson | Host review | Hardware login |
| swayidle/swaylock/hypridle | Removed from session helpers | Do not restore (swaybg returned as a wallpaper fallback only, ADR 0020) | None | Helper greps |

## Intended session

Start Hikaru with `autostart hikaru-autostart`, or optionally `uwsm start -- hikaru.desktop` after review. After five minutes without compositor-idle input, Stasis starts `hikaru-lock` in the foreground. After ten minutes, `wlopm --off '*'`. After thirty minutes, `hikaru-suspend` (refuses unless `lock=locked`). Activity restores displays through `wlopm --on '*'` and does not unlock. Closing the lid is logind policy (`HandleLidSwitch=suspend`); Hikaru holds a delay inhibitor until Core is LOCKED, then publishes `LockedHint=true`. Stasis `prepare_sleep_command` is `None` so only the compositor requests the locker on `PrepareForSleep`. Resume does not unlock. Stasis must not also suspend on lid.

Without Stasis, `idle-lock 300` in `hikaru.conf` does the first of these steps
alone, in Hikaru. That is the FreeBSD sample, for FreeBSD has no package of
Stasis. The screens stay on and nothing suspends.

## Idle inhibitors

A mapped `zwp_idle_inhibitor_v1` on a visible surface, or on a layer surface,
sets `wlr_idle_notifier_v1` inhibited while lock is NORMAL. That pauses Stasis
idle-notify waits, including lock, display power, and the 30-minute suspend
timer. It holds off Hikaru's own `idle-lock` in the same way, but only until
`idle-lock-limit` seconds after the last input (three hours unless set). It
does not unlock, it does not disable session lock, and it does not
stop logind lid or power-button handling. While the session is locking or
locked, inhibitors are ignored so display-off and suspend can still proceed.

Session D-Bus inhibitors and login1 blocking `idle` holds are Stasis policy;
`idle-lock` does not know of them. That is why the Linux sample leaves the
lock to Stasis.
login1 idle holds are suspend-only in Stasis 1.6: lock and DPMS continue.
`inhibit_apps` is empty. A browser or terminal existing in the process list is
not treated as activity. Hikaru has no native app_id idle IPC. Firefox
fullscreen video is expected to create a mapped Wayland inhibitor or a portal
inhibit; the compositor path is tested. Physical Firefox inhibition is
unvalidated.

Manual `hikaructl lock` / Super+Shift+m remain available regardless of idle
inhibition.

## Rendering while idle or powered off

Outputs without Core geometry (disabled or powered off) do not commit scene
frames. Lock presentation does not schedule frames on disabled outputs. wbg
layer surfaces sit under the content tree and are disabled while locked. No
unconditional render loop was added. This is not a battery measurement.

## Security-critical prerequisites

waylock is required for every lock: without it Hikaru refuses to lock, since
nobody could unlock, and a suspend that wants a locked session is refused. A
session left alone also needs Stasis or `idle-lock`. `hikaru-autostart` logs
what is missing, and so does Hikaru when it starts. The compositor still runs.
Do not treat that log as a successful lock.
Killing waylock does not unlock; Hikaru starts another. Killing Stasis stops
its timers; it does not unlock a LOCKED session, and `idle-lock` goes on.

## Failure modes

| Failure | Signal | Recovery |
| --- | --- | --- |
| Stasis not running / crash | Autostart stderr; its timers stop | Restart Stasis or the session, or set `idle-lock`; lock remains compositor state |
| waylock missing | `this session cannot lock` at the start, `not locking` at each attempt, `ERR no-locker waylock` | Install waylock; the running session finds it |
| waylock crash while LOCKED | `lock client disappeared; session remains locked` | None: Hikaru starts another |
| waylock crashes at every start | `starting hikaru-lock again`, then `still does not take the lock` | Ctrl+Alt+Fn to another console and repair it; Hikaru tries again at least every 30 s, or at once with `hikaructl lock` from there |
| PAM failure | waylock failure color | Keep typing; session stays locked |
| logind / D-Bus unavailable | Compositor stderr: lock-hint and delay inhibit off | Manual lock still works; managed suspend may race |
| Display restore while locked | `wlopm --on` / Stasis resume | Lock surfaces remain; desktop stays hidden |
| greetd/uwsm misconfigured | Session never becomes ready | TTY `dbus-run-session hikaru` |
| FreeBSD: a session does not lock before suspend | `hikaru_lock: suspend cancelled, a session is not locked` in `/var/log/messages`; the machine stays awake | Install waylock, or set `hikaru_lock_sockets`; try with `service hikaru_lock suspend` |
| Forced / emergency suspend | Host may sleep unlocked | Outside the managed guarantee; document as remaining risk |
