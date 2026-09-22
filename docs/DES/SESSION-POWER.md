# Session, Idle, and Power Management

Date: 2026-09-22

Hikaru remains a compositor. Wallpaper, authentication UI, idle policy, display
power requests, and hardware power policy stay in external programs.

## Compatibility matrix

| Feature | Status | Notes |
| --- | --- | --- |
| `ext-session-lock-v1` | Present | Protected presentation before `locked`; fail-closed locker death; replacement locker while LOCKED |
| `ext-idle-notify-v1` | Present | Activity from keyboard, pointer motion/buttons/axis, and touch down/motion/up |
| `zwp_idle_inhibit_manager_v1` | Present | Mapped inhibitors pause `ext-idle-notify` only while lock is NORMAL |
| `zwlr_output_power_manager_v1` | Present | Core enable path; allowed while locked; not output destruction |
| `zwlr_layer_shell_v1` | Present | Background layer under ordinary content; hidden while locked |
| `hyprland-lock-notify-v1` | Added | Read-only compatibility global for hypridle `inhibit_sleep=3` |
| waylock | External | `hikaru-lock` wrapper; colors init/input/failure |
| wbg | External | Optional wallpaper via autostart |
| hypridle | External | `data/hypridle.conf`; 300/600/1800 s |
| wlopm | External | Display power from hypridle |
| TLP | Host | Example only; not applied by meson install |
| systemd-logind | Host | Example drop-in only |
| swayidle/swaylock/swaybg | Removed from session helpers | Do not restore them |

## Intended session

Start Hikaru with `autostart hikaru-autostart`. After five minutes without
input, hypridle starts `hikaru-lock`. After ten minutes, `wlopm --off '*'`.
After thirty minutes, `systemctl suspend`. Activity restores displays through
`wlopm --on '*'` and does not unlock. Closing the lid requests suspend; hypridle
holds a logind delay inhibitor until Hikaru emits lock-notify `locked` after
protected presentation.

## Idle inhibitors

A mapped `zwp_idle_inhibitor_v1` on a visible surface, or on a layer surface,
sets `wlr_idle_notifier_v1` inhibited while lock is NORMAL. That pauses every
hypridle listener, including lock, display power, and the 30-minute suspend
timer. It does not unlock, it does not disable session lock, and it does not
stop logind lid or power-button handling. While the session is locking or
locked, inhibitors are ignored so display-off and suspend can still proceed.

Idle inhibition is visual/session idle, not a substitute for logind sleep
inhibitors. Firefox fullscreen video is expected to create a mapped inhibitor;
that path is implemented in the compositor and covered by the protocol client.
Physical Firefox inhibition is unvalidated.

## Rendering while idle or powered off

Outputs without Core geometry (disabled or powered off) do not commit scene
frames. Lock presentation does not schedule frames on disabled outputs. wbg
layer surfaces sit under the content tree and are disabled while locked. No
unconditional render loop was added. This is not a battery measurement.

## Security-critical prerequisites

waylock and hypridle are required for lock-before-suspend. If they are missing,
`hikaru-autostart` logs that the session is not secure for idle lock or
lock-before-sleep. The compositor still starts. Do not treat that log as a
successful lock.
