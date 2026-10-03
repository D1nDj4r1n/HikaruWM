# Hikaru Staged Completion Gates

**Assessment date:** 2026-09-22
**Repository version:** `0.1.0`
**Overall status:** IN PROGRESS

wlroots migration labels: BUILD PASSED, HEADLESS TESTS PASSED, SANITIZERS
PASSED, XWAYLAND TESTS PASSED, HARDWARE VALIDATION REQUIRED. No gate is
`GATE PASSED`.

This ledger describes the actual Core, runtime, shell, input, lock, IPC, and
configuration implementation, not the product target. A passing build or a
tested subpath does not pass an entire gate. No gate is certified `GATE PASSED`
here. All outstanding acceptance work remains explicit, including Ghostty on
physical hardware.

## Evidence

- **E58 - Launch tokens for user launches (2026-10-03):** IMPLEMENTED. AUTOMATED TESTED on Ubuntu stonking with wlroots 0.20.2 (GCC 15.3 debug with XWayland, GCC ASan/UBSan). `tests/test_spawn.py` starts `hikaru` with a stale inherited `XDG_ACTIVATION_TOKEN`; `hikaructl action terminal` children receive a fresh, unique token in both `XDG_ACTIVATION_TOKEN` and `DESKTOP_STARTUP_ID`, and the locker receives neither. `tests/test_activation.py` runs a client that already owns the keyboard, maps a second window (stays unactivated), activates it with a made-up token (stays unactivated), then activates it with the token the launched process received, and observes `XDG_TOPLEVEL_STATE_ACTIVATED` move to the second window. With token minting disabled the same test fails after its timeout. See the [ADR 0010 amendment](../ADR/0010-SESSION-POLICIES.md). PHYSICAL VALIDATION REQUIRED: no Ghostty, Firefox, or Qt single-instance launch was run. X11 programs do not read the token. Not a daily-driver certification.
- **E57 - Daily session path for Arch, Debian, Void, FreeBSD, and Ly (2026-10-03):** IMPLEMENTED as installer, helper, and documentation. AUTOMATED TESTED on this Linux host with `sh` and `dash` for `tests/test_install.sh` and `tests/test_ly_session.sh`. The installer dry-run names `wlroots0.20` on Arch, `libwlroots-0.20-dev` on Debian, `wlroots0.20-devel` on Void, and `wlroots020` plus `evdev-proto` and `seatd` on FreeBSD. Debian's dry-run keeps the unversioned `libwlroots-dev` out. `--ly` prints `hikaru-ly-session --desktop` and the `waylandsessions` copy for each of those four ids. The default dry-run leaves Ly unchanged. The Ly helper was run here against temporary config.lua and config.ini files: colon-separated paths, a `$PREFIX_DIRECTORY` token, a dry run, replacement of a previous `hikaru-ly-session` copy, and refusal when `waylandsessions` is null, the key is missing, or a foreign `hikaru.desktop` is already there. PHYSICAL VALIDATION REQUIRED. `scripts/hikaru-install` does not enable seatd, a sleep hook, or ly, and it does not rewrite `/etc/ly/config.ini` or `config.lua`. `hikaru-ly-session` writes one desktop file into the first `waylandsessions` directory. Current Ly sets `XDG_SESSION_TYPE=wayland` for that directory. A file in `custom-sessions` is a custom session (`XDG_SESSION_TYPE=unspecified`). The shipped entry has `Name=Hikaru`, `Exec=hikaru`, and `DesktopNames=Hikaru`, and it has no `TryExec` key. This host has no `meson` and no `wlroots-0.20` pkg-config, so Meson was not run. Ly was not started. No GPU, idle-CPU, hotplug, lid, Firefox, or FreeBSD boot result is claimed. Status stays NOT READY. Not a daily-driver certification.
- **E56 - FreeBSD source portability (2026-10-02):** IMPLEMENTED as source, config, and helper changes. NOT RUN on FreeBSD. Button codes come from `hikaru_evdev.h`. Test children use `procctl` there and `prctl` on Linux. `data/hikaru.freebsd.conf` binds brightness to `backlight incr`/`decr` and volume to `mixer`. `data/stasis.freebsd.rune` turns logind integration off. `hikaru-suspend` runs `acpiconf -s 3` when `systemctl` is absent, still only after `lock=locked`. `hikaru-lock-before-suspend` is the external sleep hook; `data/session/freebsd-rc.suspend` is an example and is not installed over `/etc/rc.suspend`. seatd owns the device seat. See [ADR 0017](../ADR/0017-FREEBSD.md) and [docs/RUN/FREEBSD.md](../RUN/FREEBSD.md). No GPU, suspend, or Firefox result on FreeBSD is claimed. Not a daily-driver certification.
- **E55 - Ly session entry (2026-10-02):** IMPLEMENTED. AUTOMATED TESTED for copying `hikaru.desktop` into the first `waylandsessions` directory from a Ly `config.lua` and `config.ini`, a colon-separated path, a `$PREFIX_DIRECTORY` token, a dry run, replacement of a previous `hikaru-ly-session` copy, and refusal when `waylandsessions` is null, the key is missing, or a foreign `hikaru.desktop` is already there. PHYSICAL VALIDATION REQUIRED. Ly sets `XDG_SESSION_TYPE=wayland` for an entry found under `waylandsessions`. A file in `custom-sessions` is a custom session on current Ly (`XDG_SESSION_TYPE=unspecified`). `hikaru-ly-session` reads the config and writes one desktop file. It leaves the Ly configuration text alone and does not start ly. The shipped entry has `Name=Hikaru`, `Exec=hikaru`, and `DesktopNames=Hikaru`, and it has no `TryExec` key. The helper script was run on this host. Ly itself was not started. No greeter, seat, or GPU result is claimed. Not a daily-driver certification.
- **E54 - Mako notifications (2026-10-01):** IMPLEMENTED. AUTOMATED TESTED for autostart config selection, a user mako file, skip when mako is already running, a missing binary, and the Super+Shift+n dismiss binding. PHYSICAL VALIDATION REQUIRED. Hikaru does not implement `org.freedesktop.Notifications`. `hikaru-autostart` starts one external `mako`. The installed config is data and does not run a shell. Lock hides the layer with the other ordinary layers. See [ADR 0016](../ADR/0016-MAKO-NOTIFICATIONS.md). The helper script was run on this host. Mako itself was not started. No GPU or `notify-send` result is claimed. Not a daily-driver certification.
- **E53 - Session ergonomics (2026-09-28):** IMPLEMENTED. AUTOMATED TESTED for adaptive-sync prepare and finish, the one-pixel mode inset, resize-edge geometry, title and dialog window-rule specificity, sheet and workspace wrap, group-next, group-only, group-consume, gesture direction, and config parse of those keys. PHYSICAL VALIDATION REQUIRED. `output NAME adaptive-sync on|off` is per output and defaults off. An unsupported enable is rejected before a backend test. `resize-edge` defaults to 4. Window rules may filter on a title substring and `type dialog|normal`. XKB layout, variant, and options reload when the keymap builds. Super+Ctrl+n/p cycle sheets. Super+Ctrl+g, Super+Ctrl+Shift+g, and Super+Ctrl+Shift+v are group-next, group-only, and group-consume. A non-normal mode draws one urgent pixel on a focused view when the border would otherwise be zero. Three-finger swipes in the sample move workspace and sheet. Pinch and hold stay unbound. See [ADR 0015](../ADR/0015-SESSION-ERGONOMICS.md). Host check was `gcc -Wall -Wextra -Wpedantic -Werror` on the core and config tests. `hikaru_input.c`, `hikaru_shell.c`, `hikaru_output.c`, `hikaru_runtime.c`, and `hikaructl` were not compiled here. Firefox screen sharing stays on an external portal. `blur dim` is still opacity, not a Gaussian. Not a daily-driver certification.
- **E52 - Pointer window move (2026-09-28):** IMPLEMENTED. AUTOMATED TESTED for an unclamped move grab, clamp on drop, keyboard move mode detaching a tiled view without swapping tile order, pointer-focus gated by `focus_follows_mouse`, the night-light clock, refusal of move mode on a fullscreen view, and clamp plus grab clear when the session leaves NORMAL. PHYSICAL VALIDATION REQUIRED. Super+left drag and `xdg_toplevel.move` share the move grab. Super+Shift+r enters move mode. `focus-follows-mouse` defaults to on. The sample night-light window is 20:00–06:00 at 4000 K and yields to a client gamma control. Host check was `gcc -Wall -Wextra -Wpedantic -Werror` on the core and config tests. `hikaru_input.c`, `hikaru_shell.c`, and `hikaru_output.c` were not compiled here. Firefox screen sharing stays on an external portal. `blur dim` is still opacity, not a Gaussian. Not a daily-driver certification.
- **E51 - Six workspaces and six sheets (2026-09-27):** IMPLEMENTED. AUTOMATED TESTED for the per-workspace sheet cap, the global 36-sheet table, rejected `sheets 7`, a seventh workspace line, and `window-rule` `sheet 7`. PHYSICAL VALIDATION REQUIRED. Compiled defaults and `data/hikaru.conf` bind digits 1 through 6. The sample still names `default`, `development`, `research`, and `communication`. Super+Alt+5 and Super+Alt+6 are bound for two further names. Host check was `gcc -Wall -Wextra -Wpedantic -Werror` on the core and config tests. Not a daily-driver certification.
- **E50 - Keyboard navigation (2026-09-27):** IMPLEMENTED. AUTOMATED TESTED for Core focus-back, workspace-back, urgent follow across outputs, minimized unhide, skipped stashed and group-hidden urgent views, lock refusal, and focus-output without moving views. PHYSICAL VALIDATION REQUIRED. Super+u, Super+`, Super+Shift+`, and Super+Ctrl+[/] are in the compiled defaults and the sample file. `hikaructl focus` reports `back` and `workspace_back`. `hikaructl action` accepts the names. Host check was `gcc -Wall -Wextra -Wpedantic -Werror` on the core and config tests. `hikaructl` itself was not rebuilt here. Not a daily-driver certification.
- **E49 - Default layout bindings (2026-09-27):** IMPLEMENTED. AUTOMATED TESTED for compiled defaults, the sample file, and Core `layout-split`, `layout-stack`, `layout-full`, `layout-grid`, and `layout-scroll` on the focused sheet. PHYSICAL VALIDATION REQUIRED. Super+Alt+s/t/f/g/c select those layouts. Super+c and Super+space still cycle, and the cycle includes scroll. New sheets still start on grid. `hikaructl action` accepts the same layout names. Host check was `gcc -Wall -Wextra -Wpedantic -Werror` on the core and config tests. `hikaructl` itself was not rebuilt here. Not a daily-driver certification.
- **E48 - Session gaps except screen sharing (2026-09-27):** IMPLEMENTED. AUTOMATED TESTED for Core scratchpad focus, scroll columns, overview sheet exit, focus inset, gamma ramp, tearing predicate, and lerp, and for config parse of focus-border, animation-ms, blur, gamma-temperature, allow-tearing, layout scroll, and per-device input merge. PHYSICAL VALIDATION REQUIRED. A scratchpad is view flags plus return and recent ids. Scroll centers the focused tiled column. Overview grids the focused workspace. `focus-border` defaults to 1 inside the outer box; RESIZE uses the urgent color. `animation-ms` defaults to 0, so the 16 ms timer is not armed at idle. `blur dim` is buffer opacity 0.82, not a Gaussian. Gamma control is advertised for wlsunset; a static temperature is skipped at 0 and 6500 and while a client owns the output. Color management v1 is advertised from renderer lists and is not an HDR panel result. Tearing stays off unless `allow-tearing` is on and the focused view is fullscreen video or game. Input profiles field-merge over `*` and the global keys. Allowlisted names are `scratchpad`, `overview`, and `layout-*`. Firefox screen sharing was not added. See [ADR 0011](../ADR/0011-SESSION-GAPS.md). Host checks were `gcc -Wall -Wextra -Wpedantic -Werror` on `tests/test_core_state.c` and `tests/test_config.c` only. Meson, ASan, the protocol client, and `hikaru_input.c` / `hikaru_shell.c` / `hikaru_output.c` were not compiled: this environment has no wlroots 0.20. No GPU, hotplug, idle-CPU, or battery result is claimed. Not a daily-driver certification.
- **E47 - Session policies (2026-09-27):** IMPLEMENTED. AUTOMATED TESTED for Core map focus, launch credit, dialog parent focus, `app_id` window rules, EDID serial lookup, and the shortcut-inhibit helper. PHYSICAL VALIDATION REQUIRED. A new toplevel takes the keyboard only when nothing is focused, it is a dialog of the focused view, or its client spent a terminal/exec launch credit. Other maps set urgent. An `xdg-activation` token with no seat sets urgent and does not move focus; a token for this seat still uses `FOCUS_VIEW`. `output` `serial` matches before the connector name and does not apply to a different panel. `window-rule` places by `app_id` only. `pointer-accel` and `pointer-accel-profile` are optional and apply to libinput pointers that support acceleration. `shortcuts-inhibit` defaults to `on`. See [ADR 0010](../ADR/0010-SESSION-POLICIES.md). Host checks were `gcc -Wall -Wextra -Wpedantic -Werror` on `tests/test_core_state.c` and `tests/test_config.c` only. Meson, ASan, the protocol client, and `hikaru_input.c` were not run here: this environment has no wlroots 0.20. No GPU, hotplug, or idle-CPU result is claimed. Not a daily-driver certification.
- **E46 - Ultrawide grid column (2026-09-27):** IMPLEMENTED. AUTOMATED TESTED for Core presentation. PHYSICAL VALIDATION REQUIRED. A usable area wider than 16:9 centers one tiled window at 16:9. 3440×1440, 3840×1080, and 5120×1440 are covered. 1920×1080 and 2560×1440 still fill. Fullscreen and maximize still cover the output. Five tiled windows on 3440×1440 use two rows. Two tiled windows stay side by side at full height. The grid loop does not add a timer or a frame. No idle CPU, RAM, or panel result is claimed.
- **E45 - Desktop output profiles and idle without suspend (2026-09-27):** IMPLEMENTED. AUTOMATED TESTED for configuration parse, profile overlay, wildcard replacement, and the Core two-step disable. PHYSICAL VALIDATION REQUIRED. `output NAME` stores mode, position, scale, transform, enablement, and a workspace name. A named profile replaces `*`. Hotplug keeps preferred mode, backend transform, and valid backend scale unless a profile field overrides them. Reload overlays the current Core configuration. Disabling a new head, or disabling while changing mode, commits the mode enabled and then disables it. Unknown workspace names are logged. `data/stasis.desktop.rune` locks and blanks and does not suspend; `data/stasis.rune` still suspends and remains the autostart default. Volume keys spawn `wpctl`. Not a daily-driver certification. No GPU, hotplug, or desktop-panel result is claimed.
- **E44 - Multi-output focus and portrait logical geometry (2026-09-27):** IMPLEMENTED. AUTOMATED TESTED for Core focus and layout. PHYSICAL VALIDATION REQUIRED. The first output modeset keeps the backend transform and a valid backend scale, so a portrait panel is not committed as transform normal. Logical size swaps on quarter-turn transforms. Switching to a workspace already shown on another enabled output focuses that output and does not reassign the current one. A workspace nobody is showing is still placed on the focused output. Pointer motion focuses the output under the cursor while lock is NORMAL and no move/resize grab is active. Directional focus crosses outputs by edge, not by a lower center on a tall panel. Two tiled windows on a 1080×1920 logical box stack. An explicit `y` places one output below another. No laptop, hotplug, or GPU result is claimed.
- **E43 - Keyboard grid resize and wbg invocation (2026-09-23):** IMPLEMENTED. AUTOMATED TESTED for the Core actions and the autostart argument. PHYSICAL VALIDATION REQUIRED for the laptop image. Super+r then `h`/`j`/`k`/`l` changes a grid tile by 10 logical pixels against its neighbor, on both axes. A single tiled window detaches to floating and resizes, which is the keyboard equivalent of a pointer resize drag. Split `j`/`k` remains a no-op. `hikaru-autostart` starts `wbg <image>` with no `-m` and no `-s`. dnkl wbg exits on `-m`, so the previous `-m fit` invocation never mapped the wallpaper. The image is the layer-shell background; one tiled window still covers the usable area. Not daily-driver certified. No GPU or Ghostty run is claimed.
- **E42 - Floating geometry, borderless default, server-side decoration, adaptive grid (2026-09-22):** IMPLEMENTED and AUTOMATED TESTED. PHYSICAL VALIDATION REQUIRED. The official wallpaper is `data/wallpapers/hikaru-main.png` (supplied bytes, installed to `{datadir}/hikaru/wallpapers/`). A user wallpaper file still wins. Physical display of that image remains unvalidated. HIK-001: client content commits no longer replace an established outer floating box, so `border 2` does not shrink the window by `2 * border` on every commit. HIK-002: compiled defaults and `data/hikaru.conf` use `border 0`; a positive border still draws. HIK-003: xdg-decoration is answered with server-side mode; Hikaru draws no titlebar. HIK-004: hidden scene trees are disabled in place and are not moved to the layout origin; there is no animation system. HIK-005: `HIKARU_LAYOUT_GRID` is the default, with paged overflow at `HIKARU_GRID_MIN_TILE` 160 and fixed keyboard resize. See [ADR 0008](../ADR/0008-GEOMETRY-GRID-AND-DECORATION.md) and the laptop checklist in [HARDWARE.md](../RUN/HARDWARE.md). Host: Ubuntu 24.04, `pkg-config --modversion wlroots-0.20` = 0.20.2 from `/opt/wlroots-0.20`. Ubuntu `libwlroots-dev` 0.17.1 was not linked. Clang 18.1.3 debug `-Dxwayland=disabled -Dwarning_level=3 -Dwerror=true` passed 28/28. Clang 18.1.3 debug `-Dxwayland=enabled -Dwarning_level=3 -Dwerror=true` passed 31/31, including xeyes, xterm, and the XWayland clipboard bridge. GCC 13.3.0 ASan/UBSan (`-Db_sanitize=address,undefined -Db_lundef=false -Dxwayland=enabled -Dwarning_level=3 -Dwerror=true`) passed 31/31 with `LSAN_OPTIONS=detect_leaks=0`. GCC release and `-fanalyzer` were not rerun. GitHub Actions has not been observed for this commit. No GPU, Ghostty, or Firefox run is claimed. Not daily-driver certified.
- **E41 - wlroots 0.20.2 API migration (2026-09-22):** Meson discovers `wlroots-0.20` `>=0.20.2,<0.21`. `WLR_USE_UNSTABLE` remains. The host that ran the tests is Ubuntu 24.04 with official wlroots 0.20.2 installed under `/opt/wlroots-0.20` (`pkg-config --modversion wlroots-0.20` = 0.20.2). Ubuntu `libwlroots-dev` 0.17.1 was not linked. Native Clang 18.1.3 debug `-Dxwayland=disabled -Dwarning_level=3 -Dwerror=true` passed 28/28. GCC 13.3.0 `-Dxwayland=enabled -Dwarning_level=3 -Dwerror=true` passed 31/31, including xeyes, xterm, and the XWayland clipboard bridge. GCC 13.3.0 ASan/UBSan (`-Db_lundef=false -Dxwayland=enabled -Dwarning_level=3 -Dwerror=true`) passed 31/31. X11 sanitizer runs still set `LSAN_OPTIONS=detect_leaks=0`. Adapted surfaces include backend autocreate on the event loop, output-layout display argument, client-buffer scanout counting, texture screencopy readback, seat button/axis/touch signatures, tablet device type, xdg role signals and destroy ordering, decoration mode after `initialized`, presentation v2 without `wlr_scene_set_presentation`, and pointer-release delivery after a 0.20 focus change clears seat button state. `ext-idle-notify-v1` is now version 2; Stasis inhibitor-aware timeouts are unchanged. Output power remains separate from logical disable. Lock policy is unchanged. GCC release and `-fanalyzer` were not rerun. GitHub Actions is an Arch `wlroots0.20` job and has not been observed for this commit. Physical Arch laptop acceptance is not recorded.
- **E40 - Lock-before-suspend coordination (2026-09-22):** Stasis `prepare_sleep_command` is `None`. Hikaru owns `PrepareForSleep` lock through the login1 delay inhibitor and `LockedHint` after Core LOCKED. Resume logs and does not unlock. Display power off/on while LOCKED keeps `contents_exposed=0` and the content scene disabled. Core capacity exhaustion for clients, surfaces, views, marks, groups, workspaces, and sheets leaves valid state unchanged. Example logind drop-in documents `InhibitDelayMaxSec=15`. Clang 18.1.3 debug `meson test` passed 28/28. GCC 13.3 ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) passed 28/28. GitHub Actions `test` on `62805bd` succeeded (push run 35738323784 and pull_request run 35738329730: meson and sanitize). Lid, waylock, suspend/resume, TLP, greetd, and battery remain unvalidated on hardware.
- **E39 - Display power is not logical disable (2026-09-22):** Core keeps `powered` on each output. `zwlr_output_power_manager_v1` and `hikaructl output-power` toggle that flag without `HIKARU_OUTPUT_DISABLED`, workspace steal, or geometry loss. Backend enable is `ACTIVE && powered`. Multi-output power rolls back Core (and backend, when present) if a later head is rejected. Lock presentation treats a powered-off head as blank. Clang 18 debug `meson test` passed 28/28. GCC 13.3 ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) passed 28/28. GitHub Actions `test` on `b137d72` succeeded (push run 35737481823 and pull_request run 35737530503: meson and sanitize). Physical panel power, lid, and wlopm on DRM remain unvalidated.
- **E38 - Session helper test isolation (2026-09-22):** GitHub Actions sanitize on `ab2e46a` (push run 35734184576) failed `session lock and idle helpers` in 0.10s. The helper script inherited runner `INVOCATION_ID` / `HIKARU_WALLPAPER` and treated background wbg/stasis writes as instant. The test now unsets those variables, asserts the fake PATH binaries, waits for helper output files, and checks duplicate-skip via stderr. Local Clang debug `meson test` passed 28/28. Local GCC ASan/UBSan passed 28/28. GitHub Actions `test` on `46d3688` succeeded (push run 35735336264 and pull_request run 35735344430: meson and sanitize). Hardware lock, lid, suspend/resume, TLP, greetd, and battery remain unvalidated.
- **E37 - Stasis session and logind adapter (2026-09-22):** `hyprland-lock-notify-v1` and hypridle helpers are removed. Stasis 1.6 RUNE is installed as `/etc/hikaru/stasis.rune` with sequential 300/300/1200 s actions duplicated under `ac:`/`battery:`. Autostart launches wbg and `stasis -c`, skips duplicates, and runs `uwsm finalize` when `INVOCATION_ID` is set. `hikaru_logind` takes a login1 sleep delay inhibitor while NORMAL and publishes `LockedHint` only after Core LOCKED. Brightness keys spawn `brightnessctl`. greetd/tuigreet/uwsm/TLP/logind files remain examples. Clang 18.1.3 debug `meson test` passed 28/28. GCC 13.3 ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) passed 28/28, including the new logind adapter test and session helper checks. GitHub Actions `test` on `1c0e1ff` succeeded (push run 35733750083: meson and sanitize). GCC release and `-fanalyzer` were not run for this slice. waylock, wbg, Stasis, wlopm, lid, suspend/resume, TLP, greetd, and battery remain unvalidated on hardware.
- **E36 - Session idle and power stack (2026-09-22):** Historical hypridle / `hyprland-lock-notify-v1` slice. Superseded by E37 / ADR 0006. Clang 18.1.3 debug `meson test` passed 27/27. GCC 13.3 ASan/UBSan passed 27/27 on that tree.
- **E35 - No file-manager binding (2026-09-21):** The compiled defaults and `data/hikaru.conf` no longer define an `exec files` command or Super+e. Super+Return, Super+d, and Super+b remain. Named `exec` still accepts a user-defined command with arguments; the config test binds Super+e only inside that parser case. Clang 18.1.3 debug `meson test` passed 26/26 after the removal. No terminal file manager is special-cased.
- **E34 - External launch, spatial layout, layer shell, and controlled capture (2026-09-21):** Named `exec` argv uses `posix_spawnp`; absolute autostart uses `posix_spawn`. The unused double-fork helper is gone. IPC `action` cannot select `exec`. Missing executables log `cannot launch` and are not replaced. Core directional focus uses presentation centers; tiled movement swaps `tile_order`; floating movement steps 24 px. Resize mode changes floating geometry or split `tile_span` by 10 px (minimum 64). Tiled `j`/`k` return false. Layer shell v4, Hikaru-owned screencopy v3 (SHM, fail while lock is not NORMAL, `capture_advertised` stays 0), and output-power through Core enable are initialized. Security-context clients see layer shell and do not see screencopy or output power. `hikaructl output-power` works while locked; `output-disable` does not. `hikaru-suspend` refuses `systemctl suspend` unless `security` contains `lock=locked`. Sample `data/hikaru.conf` parses, including Catppuccin colors, gaps, and the daily bindings. Clang 18.1.3 debug `meson test` on this host passed 26/26, including core, config, ipc, processes, spawn environment, desktop-tools, screenshot helper, and suspend helper. GCC release `-Dwerror`, GCC ASan/UBSan, and GCC `-fanalyzer` were not run for this slice. This machine has no Ghostty package, no GPU, no Firefox, and no `/home/aiden` wallpaper. Nested Sway, wmenu, fuzzel, mako, swaybg, grim against a real output, lid close, suspend/resume, and battery measurements are not recorded.
- **E33 - Additional weston client map/teardown (2026-09-14):** Headless application harness mapped and tore down `weston-fullscreen`, `weston-subsurfaces`, and `weston-simple-egl` (EGL client against Pixman compositor). Map/teardown only. `weston-editor` connected then exited before mapping (`No text input manager global`; it wants text-input-v1, not v3) and is not in the suite. Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran the current 24-test suite. GCC `-fanalyzer -Dwerror=true` compiled. This machine still has no Ghostty package, no GPU, no Firefox, and no Qt client. Fullscreen scanout, subsurface interaction, and GLES presentation remain unvalidated.
- **E32 - Drag cancelled while locked (2026-09-14):** After a successful pointer drag, the input protocol test starts a second drag and locks with `ext-session-lock-v1`. Core lock reconciliation destroys the seat drag source (`cancelled`). A later `start_drag` while still locked (serial from a pre-lock button press) is also cancelled. Unlock restores view focus. Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran the current 21-test suite. GCC `-fanalyzer -Dwerror=true` compiled. This machine still has no Ghostty package, no GPU, no Firefox, and no Qt client. Application-level DnD remains unvalidated.

- **E31 - XWayland clipboard/primary bridge (2026-09-14):** Core `bridge_selection` / `bridge_primary_selection` let a connected XWayland client own clipboard or primary without native view focus; unknown IDs and non-NORMAL lock still refuse. Unfocused native `request_*` remains refused (unit-tested). Shell accepts XWM `request_set_selection` when the serial belongs to the XWayland `wl_client` or was never issued to a seat client. wlroots 0.17 XWM sets primary with `wlr_seat_set_primary_selection` directly; Core records that owner on `set_primary_selection`. Nested same-source requests are ignored. A live test compositor maps a native toplevel, sets Wayland clipboard/primary, maps xeyes so XWM will read/write, `xclip -o`s the Wayland payloads, `xclip -i`s X11 payloads, restores native keyboard focus, and `receive()`s both UTF-8 strings. Offers follow the focused client (Wayland protocol). Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran the current 21-test suite. GCC `-fanalyzer -Dwerror=true` compiled. X11 sanitizer runs disable LSAN because distribution wlroots/libxcb leak on XWM teardown. This machine still has no Ghostty package, no GPU, and no Firefox. Hardware paste remains unvalidated.


- **E29 - IM grab and pointer gestures skipped while locked (2026-09-14):** The input protocol compositor now initializes the session-lock adapter (the same path as `hikaru`). While an IM keyboard grab is active, a third connection locks with `ext-session-lock-v1`. Super+Tab does not increment IM grab `KEY_TAB` counts, compositor Super+Tab does not move Core focus (Core view focus is `-1` while locked), and a three-finger swipe is not forwarded. Unlock restores IM grab Super+Tab delivery. Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran the current 20-test suite. GCC `-fanalyzer -Dwerror=true` compiled. This machine still has no Ghostty package, no GPU, no Firefox, no Qt client, and no fcitx/ibus/maliit. Hardware lockers remain unvalidated.
- **E28 - IME deactivates while the session is locked (2026-09-14):** After text-input/IME pairing, a third connection locks with `ext-session-lock-v1`. The IM receives `deactivate`; `commit_string("locked")` is not relayed to the application. Unlock restores `activate`. IM keyboard grabs no longer receive keys or modifiers while lock is not NORMAL (keys go to the seat/lock client). IM popup scene nodes are disabled while locked. Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran the current 20-test suite. GCC `-fanalyzer -Dwerror=true` compiled. This machine still has no Ghostty package, no GPU, no Firefox, and no fcitx/ibus/maliit. Hardware lockers remain unvalidated.
- **E27 - Live primary-selection transfer (2026-09-14):** The input protocol test sets `zwp_primary_selection_v1` while the first mapped toplevel still has keyboard focus, using the same seat serial as clipboard. Core records `primary_selection_client_id`; an unfocused client cannot take ownership (unit-tested). The second focused client receives the offer and `receive()`s `"hikaru primary regression"`. After the second client disconnects, the first still owns primary. Test clients bind the manager only in input mode and destroy sources, devices, offers, and the manager on disconnect. Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran the current 20-test suite. GCC `-fanalyzer -Dwerror=true` compiled. This machine still has no Ghostty package, no GPU, and no Firefox. Hardware middle-click paste remains unvalidated.
- **E26 - DISPLAY isolation, GTK map/teardown, and X11 clients (2026-09-14):** Inherited `DISPLAY` is unset at session start so hikaru-spawned clients cannot attach to a parent X server. Lazy XWayland publishes `$DISPLAY` from the reserved socket at `wlr_xwayland_create` (`Hikaru: XWayland DISPLAY=`); `ready` follows the first X11 connection. `hikaructl security` reports `xwayland=disabled|unavailable|starting|ready`. Input no longer `waitpid(-1)` on SIGCHLD (that stole wlroots' XWayland intermediate fork). Named terminal/locker launches double-fork. The application harness unsets `DISPLAY` for Wayland clients and waits for the reserved X11 display before xeyes/xterm. Headless map/teardown: mousepad, xfce4-terminal, xeyes, and xterm. Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran the current 20-test suite. GCC `-fanalyzer -Dwerror=true` compiled. X11 sanitizer runs disable LSAN because distribution wlroots/libxcb leak on XWM teardown. This machine still has no Ghostty package, no GPU, and no Firefox. emacs-gtk was not added (stdin is not a tty in the harness). Interactive GTK/X11 and hardware remain unvalidated.
- **E25 - Input-method popup text-input rectangle (2026-09-14):** After IME pairing, the protocol client sets a `text-input-v3` cursor rectangle `(4,8,16,20)` and the IM creates a `zwp_input_popup_surface_v2`. Hikaru sends `text_input_rectangle` with those coordinates. Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran the then-current 16-test suite. GCC `-fanalyzer -Dwerror=true` compiled. This machine still has no Ghostty package, no GPU, and no fcitx/ibus/maliit. Popup visual placement on hardware is unvalidated.
- **E24 - Pointer-gesture pinch and hold forwarding (2026-09-14):** The input protocol test binds pinch and hold objects on `zwp_pointer_gestures_v1` (v3). A two-finger pinch begin/update/end (`scale=2`, `rotation=15`) and a one-finger hold begin/end emitted on the cursor are forwarded to the focused client. Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran the current 16-test suite. GCC `-fanalyzer -Dwerror=true` compiled. This machine still has no Ghostty package, no GPU, no `Xwayland` binary, and no hardware touchpad. IM popup surfaces remain adapter-level.
- **E23 - Input-method keyboard grab skips compositor bindings (2026-09-14):** The input protocol test binds `zwp_input_method_v2` on the focused client and `grab_keyboard`. Super+Tab is delivered to the grab (`KEY_TAB` press/release) and is not a compositor `FOCUS_NEXT` binding; Core focus stays put and the focused `wl_keyboard` does not receive TAB. Releasing the grab restores Super+Tab focus cycling. `hikaructl input` reports `ime=` and `ime_grab=`. Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran the current 16-test suite. GCC `-fanalyzer -Dwerror=true` compiled. This machine still has no Ghostty package, no GPU, no `Xwayland` binary, and no fcitx/ibus/maliit. IM popup surfaces remain adapter-level.
- **E22 - Live text-input-v3 / input-method-v2 pairing (2026-09-14):** The headless protocol client enables `zwp_text_input_v3` with surrounding text `"hello"` on the focused toplevel, then a second connection binds `zwp_input_method_manager_v2` (XML vendored from wlroots 0.17.1; not in wayland-protocols). The IM receives `activate`, surrounding `"hello"`, and `done`. A second `get_input_method` on the same seat receives `unavailable`. IM `commit_string("hikaru")` plus `commit(serial)` is relayed as `zwp_text_input_v3.commit_string`. `hikaructl input` reports `ime=` when an IM is bound. Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran the current 16-test suite. GCC `-fanalyzer -Dwerror=true` compiled. This machine still has no Ghostty package, no GPU, no `Xwayland` binary, and no fcitx/ibus/maliit client. IM keyboard grab and IM popup surfaces remain adapter-level.
- **E21 - Pointer-gesture swipe forwarding (2026-09-14):** The input protocol test binds `zwp_pointer_gestures_v1` and a swipe object on the focused pointer. A three-finger swipe begin/update/end emitted on the cursor is forwarded to the client (`fingers=3`, `dx=24`). Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran the current 16-test suite. GCC `-fanalyzer -Dwerror=true` compiled. This machine still has no Ghostty package, no GPU, and no `Xwayland` binary in PATH. Pinch/hold and hardware touchpads are unvalidated.
- **E20 - Confined pointer live client (2026-09-14):** The input protocol test confines the pointer to a mapped 64×64 toplevel. Relative `TEST_INPUT_MOTION` of +500,+500 moves Core coordinates by less than 80px (surface box clip) rather than 500. Destroying the confinement restores ordinary motion for the existing popup-grab path. Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran the current 16-test suite. GCC `-fanalyzer -Dwerror=true` compiled. This machine still has no Ghostty package, no GPU, and no `Xwayland` binary in PATH. Pointer-gestures remain adapter-level.
- **E19 - Locked pointer constraint and relative-pointer clients (2026-09-14):** The input protocol test locks the pointer on a mapped toplevel. Relative `TEST_INPUT_MOTION` of +80 does not change Core pointer coordinates, does not emit `wl_pointer.motion`, and is delivered as `zwp_relative_pointer_v1.relative_motion`. Locked constraints no longer call `wlr_seat_pointer_notify_motion` (the protocol forbids wl_pointer.motion while locked). Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran the current 16-test suite. GCC `-fanalyzer -Dwerror=true` compiled. This machine still has no Ghostty package, no GPU, and no `Xwayland` binary in PATH. Confined-pointer live clients and pointer-gestures remain adapter-level.
- **E18 - Shortcut-inhibit skips compositor bindings (2026-09-14):** The input protocol test maps two toplevels and proves Super+Tab is a compositor `FOCUS_NEXT` binding. With an active `zwp_keyboard_shortcuts_inhibitor_v1` on the focused surface, the same Super+Tab is forwarded to that client (`KEY_TAB` press/release) and Core focus does not move. Destroying the inhibitor restores Super+Tab focus cycling. `hikaructl input` reports `shortcut_inhibit=`. Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran the current 16-test suite. GCC `-fanalyzer -Dwerror=true` compiled. This machine still has no Ghostty package, no GPU, and no `Xwayland` binary in PATH.
- **E17 - Live idle-inhibit, shortcut-inhibit, and xdg-activation clients (2026-09-14):** The headless protocol client now binds the advertised idle-inhibit, keyboard-shortcuts-inhibit, and xdg-activation globals. A mapped idle inhibitor blocks `ext-idle-notify-v1` timeout 0; destroying it used to leave idle permanently inhibited because the dying object was still on the wlroots list during refresh. Destroy now refreshes excluding that inhibitor, and a replacement timeout-0 notification receives `idled`. A shortcut inhibitor on the focused surface receives `active`. An xdg-activation token committed without `set_serial` (no seat serial exists in this headless client) was accepted on this date, and `activate` on the unfocused toplevel applied Core `FOCUS_VIEW` and moved `XDG_TOPLEVEL_STATE_ACTIVATED`. E47 changes that path: a token with no seat sets urgent and does not move `XDG_TOPLEVEL_STATE_ACTIVATED`. Seat-backed tokens must still match this seat; activation is refused while lock is not NORMAL. Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran the current 16-test suite. GCC `-fanalyzer -Dwerror=true` compiled. This machine still has no Ghostty package, no GPU, and no `Xwayland` binary in PATH. Shortcut-inhibit skipping compositor key bindings is implemented in the input adapter but is not covered by this protocol client.
- **E16 - Mapped-client output migration and hikaructl output enable/disable (2026-09-14):** A headless session with two outputs and a mapped SHM toplevel moved the focused view with `hikaructl action move-output-next`. `hikaructl output-disable ID` / `output-enable ID` apply the same Core output transactions as `zwlr_output_manager_v1` apply, then reconcile the backend. Disabling the unused output keeps the mapped view; disabling the output that holds the view repairs focus onto the remaining output without destroying the client. Re-enabling an output that would share a workspace with another enabled output takes the lowest unused workspace. `MOVE_OUTPUT` now focuses the target output even when two heads share a workspace. `hikaructl outputs` reports `enabled=`. Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran 16/16 tests. GCC `-fanalyzer -Dwerror=true` compiled. This machine still has no Ghostty package, no GPU, and no `Xwayland` binary in PATH; physical DRM hotplug is not recorded.
- **E15 - Configuration reload result and search-path honesty (2026-09-14):** `hikaructl reload` applies configuration before the socket reply and reports `OK reload-applied` or `ERR reload-rejected`. hikaructl exits 1 when a reply begins with `ERR`. A present but invalid file in the search path is no longer skipped in favor of `/etc` or compiled defaults. The session client wrote `$XDG_CONFIG_HOME/hikaru/hikaru.conf`, reloaded to `workspace coding` / `layout stack`, then proved `layout spiral` was rejected without losing that session. Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran 16/16 tests. GCC `-fanalyzer -Dwerror=true` compiled. This machine still has no Ghostty package, no GPU, and no `Xwayland` binary in PATH.
- **E14 - Allowlisted hikaructl Core actions and group restore (2026-09-14):** `hikaructl action` applies the same Core actions as keyboard binds over the existing uid/0600/`SO_PEERCRED` socket. Typed tokens only; no shell. Mutations are refused while the session is locked. Bind names (`sheet-2`) and explicit forms (`sheet 2`, `mark-set a`, `focus-view ID`) are accepted. `lock`/`reload` remain dedicated commands; `action terminal`/`action stop` request the configured terminal or session stop. Shell reconciliation follows each successful mutation. `GROUP_TOGGLE` restores a hidden group when focus is not in that group, and `action group-toggle g` can name a group. `hikaructl clients`/`surfaces` dump Core lifecycle phases. [IPC unit tests](../../tests/test_ipc.c) cover apply, rejection, and lock refusal. The [session client](../../tests/test_session.c) mapped two SHM toplevels and drove focus, sheets, marks, layout, fullscreen, groups, and optional workspace switch through hikaructl. Clang 18 debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran 16/16 tests. GCC `-fanalyzer -Dwerror=true` compiled after a NULL guard on numeric IPC action arguments. This machine still has no Ghostty package, no GPU, and no `Xwayland` binary in PATH.
- **E12 - IME relay, FULL layout, application protocols (2026-09-14):** Core `HIKARU_LAYOUT_FULL` is exclusive (including floating views). Group hide repairs focus so a hidden view cannot remain focused. Move/resize grabs keep layout-absolute origins and store output-relative floating geometry, including workspace reassignment when the pointer crosses outputs. The shell relays `text-input-v3` to `input-method-v2` (activate/surrounding/content-type, commit/preedit/delete, keyboard grab, IM popups). Tablet-v2 is advertised; tablet tools attach to the cursor. Presentation-time is required at startup. Idle inhibitors listen to map/unmap. XWayland dissociate releases managed trees; maximize/fullscreen/move/resize are refused while locked. Headless [protocol client](../../tests/test_protocols.c) asserts advertised globals (including input-method and tablet), CSD, fractional-scale ≥120, presentation feedback, text-input enter, idle notify, and viewporter. Optional weston-terminal mapped and tore down under the existing application harness. Clang debug, GCC 13.3 release (`-Dwarning_level=3 -Dwerror=true`), and GCC ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran 15/15 tests. GCC `-fanalyzer -Dwerror=true` compiled after a NULL-check on wlr-output-management apply. This machine still has no Ghostty package, no GPU, and no `Xwayland` binary in PATH.
- **E11 - Arrangement, output layout, popup dismissal, optional XWayland (2026-09-14):** Core honors protocol maximize/fullscreen requested state (keyboard actions still toggle), restores floating geometry after leaving fullscreen/maximize, and supports explicit output layout coordinates alongside packed placement. `zwlr_output_manager_v1` is advertised; apply/test feed Core transactions. Headless input protocol test clicks outside a grabbed xdg popup after relative motion and expects `popup_done`. Touch devices attach to the seat; confined pointer constraints clip motion. IPC `accept` checks `SO_PEERCRED` uid. Optional XWayland adapter compiles when wlroots reports `have_xwayland`; `wlr_xwayland_create` is lazy and fail-soft if the `Xwayland` binary is absent. Clang debug and GCC 13.3 ASan/UBSan (`-Db_lundef=false -Dwarning_level=3 -Dwerror=true`) each ran 13/13 tests, including foot application tests. This machine still has no Ghostty package, no GPU, and no `Xwayland` binary in PATH, so Ghostty/hardware/X11-app evidence is not recorded.
- **E10 - Session lock protocol and sanitizer matrix (2026-09-13):** Headless `ext-session-lock-v1` client locked, unlocked, died fail-closed while LOCKED, and a replacement lock client unlocked. `hikaructl security` observed `lock=locked` / `contents_exposed=0` and restoration to `lock=normal`. GCC 13.3 ASan/UBSan (`-Db_lundef=false -Dwerror=true`) and GCC release `-Dwerror=true` each ran 13/13 tests. GCC `-fanalyzer -Dwerror=true` compiled. Clang 18 debug also ran 13/13. This machine has no Ghostty package and no GPU; physical lockers, nested sessions, and Ghostty-under-lock are not recorded.
- **E9 - xdg-shell v5 and tiled pointer hit-testing (2026-09-13):** xdg-shell is advertised at v5. `wm_capabilities` is sent only when the toplevel resource version is at least 5, so v3 test clients no longer abort the compositor. Input protocol pointer motions target tiled column geometry for 64×64 buffers. Trailing newlines were restored for `-Wnewline-eof`.
- **E8 - Config/IPC/lock model (2026-09-13):** Typed configuration, `hikaructl` command encoding, Core lock/layout/group/mark actions, and session-lock adapter code exist in-tree. Unit tests cover the config parser and IPC command replies. Super+o requests an external locker process; Core LOCKING begins when an `ext-session-lock-v1` client connects. IPC `lock`/`reload` flag bits are stripped before sending the reply. No physical lock/unlock or Ghostty-under-lock run is recorded here.
- **E7 - Managed applications (2026-09-13):** The shared shell adapter tracks real Wayland clients/surfaces and Core views. Tests cover multiple toplevels, transient parents, nested popups, map/unmap/remap, configure acknowledgement, frame callbacks, and rapid destruction. Ghostty 1.3.1 and foot 1.16.2 mapped and completed controlled termination against Hikaru headless/Pixman in an earlier slice. That is startup/map/teardown evidence only.
- **E1 - Core:** [model regression](../../tests/test_core_state.c) covers identities, focus repair, output transactions, derived split/stack/full/fullscreen layout, sheets, groups, marks, output-relative move grabs, and lock phases.
- **E2 - Runtime:** [independent client test](../../tests/test_runtime.c) covers discovery, seat/output metadata, SHM surfaces, SIGINT/SIGTERM, live-client shutdown, invalid backend, renderer fallback, and unsafe runtime directory rejection.
- **E3 - Outputs:** [headless adapter test](../../tests/test_output_lifecycle.c) using the same adapter as `hikaru`.
- **E4 - Build matrix:** Earlier five-test matrix passed in debug/release/ASan. Additional config/IPC tests and hikaructl help/version were added; rerun the matrix before treating E4 as current.
- **E5 - Analysis:** GCC 13.3 `-fanalyzer` previously compiled without diagnostics; rerun after this slice.
- **E6 - Installation:** Staged `hikaru --version` previously reported `Hikaru 0.1.0`. Session file and `/etc/hikaru/hikaru.conf` are now installed; hikaructl is a second installed binary.

Commands are in the [README](../../README.md). Raw test logs are generated under
`build/meson-logs`; they are local build artifacts, not committed evidence archives.
No Firefox, complete GTK/Qt matrix, physical monitor, nested session, suspend/resume,
GPU recovery, performance, or battery result is claimed.

## Slice Record

- **Basic managed-window lifecycle: SLICE COMPLETE** for client/surface/view association, map/unmap, transients, and ungrabbed popups. The full Client/Surface/View Gate remains IN PROGRESS.
- **Focus/input/clipboard: IN PROGRESS.** Keyboard/pointer devices, Core actions, clipboard transfer, live primary-selection transfer, live pointer drag-and-drop, XWayland xclip bridging, a KEY_E enter/release regression, serial-checked xdg popup grab, shortcut-inhibit compositor-binding skip, locked and confined pointer constraints, relative-pointer motion, and pointer-gesture swipe/pinch/hold forwarding exist in the input protocol test. Headless text-input-v3 / input-method-v2 pairing (activate, surrounding, commit_string, extra IM `unavailable`), IM keyboard-grab Super+Tab forwarding, IM popup `text_input_rectangle`, IME deactivate while `ext-session-lock-v1` is locked, and IM-grab Super+Tab plus swipe skipped while locked are covered. Hardware IME/touchpad/middle-click paste certification remains outstanding.
- **User model/layout: IN PROGRESS.** Sheets, groups, marks, grid/split/stack/full layout, float/maximize/fullscreen/minimize are Core-derived. Group hide repairs focus; group toggle from an ungrouped view restores a hidden group. Move/resize grabs are output-relative. Spatial focus and movement and keyboard resize mode are Core actions (E34). Grid keyboard resize changes both axes (E43). Split resize stays horizontal. Ghostty navigation on real outputs is not recorded.
- **IPC/config/lock: IN PROGRESS.** hikaructl inspects Core and applies allowlisted actions; reload reports apply/reject; data-only config and ext-session-lock exist. Headless protocol lock/unlock, fail-closed lock-client death, and replacement-locker unlock are tested. External locker spawn and hardware lock/unlock are not certified.
- **Mapped-client multi-output migration: SLICE COMPLETE** for two headless outputs, `move-output-next`/`move-output-previous`, and hikaructl disable/re-enable with a mapped xdg toplevel. Physical DRM unplug/reconnect and Ghostty-on-hardware remain unvalidated. The full Outputs gate remains IN PROGRESS.
- **Advertised application protocols: SLICE COMPLETE** for live idle-inhibit inhibit/uninhibit, shortcut-inhibit `active` plus compositor-binding skip, and xdg-activation token/activate focus transfer. Ghostty and GPU remain unvalidated. Application Compatibility is IN PROGRESS (map/teardown only).
- **IME pairing: SLICE COMPLETE** for a second-connection `input-method-v2` client against enabled `text-input-v3` (activate, surrounding, commit_string relay, extra IM `unavailable`). fcitx/ibus/maliit and Ghostty IME remain unvalidated. Gate 5 remains IN PROGRESS.
- **IME keyboard grab: SLICE COMPLETE** for `grab_keyboard` skipping compositor Super+Tab while forwarding `KEY_TAB` to the grab.
- **Pointer-gesture pinch/hold: SLICE COMPLETE** for cursor-emitted pinch and hold forwarding to `zwp_pointer_gestures_v1`. Hardware touchpads remain unvalidated.
- **IME popup rectangle: SLICE COMPLETE** for `zwp_input_popup_surface_v2.text_input_rectangle` matching the enabled text-input cursor rectangle. Visual placement on hardware is unvalidated.
- **DISPLAY isolation and first GTK/X11 map/teardown: SLICE COMPLETE** for unsetting inherited `DISPLAY`, publishing the reserved XWayland display, `hikaructl security xwayland=`, mousepad/xfce4-terminal Wayland map/teardown, and xeyes/xterm X11 map/teardown. Ghostty, Firefox, Qt, interactive GTK, and hardware remain unvalidated. Gate 11 is IN PROGRESS. Gate 18 remains IN PROGRESS.
- **Primary-selection live transfer: SLICE COMPLETE** for focused-client set, unfocused refusal, offer delivery, and `receive()` of a UTF-8 payload in the input protocol test. Hardware middle-click paste and application-level primary selection remain unvalidated. Gate 12 remains IN PROGRESS.
- **IME lock deactivate: SLICE COMPLETE** for `ext-session-lock-v1` deactivating an active input-method and dropping IM `commit_string` until unlock. IM grab forwarding and IM popup scene nodes are skipped/hidden while lock is not NORMAL. Gate 5 and Gate 14 remain IN PROGRESS.
- **IM grab and gestures while locked: SLICE COMPLETE** for Super+Tab IM-grab keys and three-finger swipe not reaching the client while locked, then IM-grab Super+Tab restoring after unlock. The input protocol compositor initializes the session-lock adapter. Hardware lockers remain unvalidated.
- **Live drag-and-drop transfer: SLICE COMPLETE** for pointer `start_drag` between two mapped SHM toplevels, `enter`/`drop`, and UTF-8 `receive()`. GTK/Firefox/application DnD remains unvalidated. Gate 12 remains IN PROGRESS.
- **XWayland clipboard/primary bridge: SLICE COMPLETE** for xclip UTF-8 both ways while an XWayland surface is focused, Core owner bridging without native focus, unfocused native refusal, and native `receive()` after focus return. wlroots XWM still requires an XWayland surface focused to read/write X11 selections. Gate 12 and Gate 18 remain IN PROGRESS.
- **Drag cancelled while locked: SLICE COMPLETE** for an in-progress pointer drag cancelled on `ext-session-lock-v1` lock and `start_drag` refused while locked. Application DnD remains unvalidated. Gate 12 and Gate 14 remain IN PROGRESS.
- **Additional weston map/teardown: SLICE COMPLETE** for weston-fullscreen, weston-subsurfaces, and weston-simple-egl under the existing application harness. weston-editor is not included (exits without mapping; wants text-input-v1). Gate 11 remains IN PROGRESS.
- **External launch and controlled protocols: SLICE COMPLETE** for named exec argv, autostart-once, spatial focus/move, resize mode, layer-shell configure, lock-gated SHM screencopy, and output-power IPC on the headless Pixman suite (E34). wmenu, fuzzel, grim, wbg, mako, Ghostty, Firefox, and hardware power remain unvalidated.
- **Session idle and power helpers: SLICE COMPLETE** for Stasis helper wiring, compositor delay inhibit / LockedHint, waylock/wbg/wlopm examples, and suspend refusal without polling (E37). Physical lock, lid, suspend/resume, TLP, greetd/uwsm, and PowerTOP remain unvalidated.
- **Display power vs logical disable: SLICE COMPLETE** for Core `powered`, wlopm `set_mode`, `hikaructl output-power` rollback, and lock-blank treatment of dark heads (E39). Physical panel power remains unvalidated.
- **Adaptive grid and floating geometry: AUTOMATED TESTED.** Outer floating size survives repeated content commits at border 0 and border 2. Grid pages do not overlap in the Core model. Sheet switches do not rewrite stored floating geometry. Server-side decoration is what the protocol client receives. The official wallpaper ships in the tree and is installed with Hikaru. Laptop pixels are PHYSICAL VALIDATION REQUIRED (E42). Gate 7 and Gate 22 remain IN PROGRESS / NOT STARTED.
- **Lock-before-suspend coordination: SLICE COMPLETE** for compositor-owned `PrepareForSleep` lock, Stasis `prepare_sleep_command None`, power restoration while locked, and Core capacity exhaustion (E40). Physical lid/suspend/resume remain unvalidated.
- **Next selected slice:** Physical acceptance of borderless grid, floating size, and sheet switches on the Arch laptop (see [HARDWARE.md](../RUN/HARDWARE.md)). Ghostty and Firefox on a real seat remain required. Hardware menus, middle-click paste, lid close, suspend/resume, and scanout remain unvalidated. The installed wallpaper still needs a screenshot on the laptop.

## Status Summary

| Gate | Name | Status | Evidence / blocker |
| --- | --- | --- | --- |
| 0 | Repository baseline | TESTED | [Baseline](../ARC/BASELINE.md). |
| 1 | Hikaru identity | IN PROGRESS | hikaru, hikaructl, session file, config path, logs, and version strings use Hikaru. Packaging beyond Meson install remains thin. |
| 2 | Build and test foundation | TESTED | Meson/Ninja tests exist; CI workflow added. E33: debug, GCC release werror, and GCC ASan/UBSan each ran the current 24-test suite. |
| 3 | Runtime foundation | IN PROGRESS | Display, backend, seat, adapters, IPC socket, shutdown; physical/nested unvalidated. |
| 4 | Client / surface / view | IN PROGRESS | Shell tracks clients/surfaces/views/popups/subsurfaces; popup grab serial-checked; click-outside `popup_done` in the input protocol test; hardware menus unvalidated. |
| 5 | Focus and input | IN PROGRESS | Action pipeline, XKB, repeat, cursor, modes, gestures, IME pairing; primary-selection live transfer; IME deactivates while locked; real-device/Ghostty matrix outstanding. |
| 6 | Core user model | IN PROGRESS | Workspaces, sheets, groups, marks, and actions exist; group hide repairs focus and group toggle can restore a hidden group; daily navigation unvalidated. |
| 7 | Layout | IN PROGRESS | Adaptive grid is the default, with paged overflow. Split, stack, and full remain. Floating outer geometry is separate from content commits. Physical overlap and sheet motion remain unvalidated. |
| 8 | Outputs and multi-monitor | IN PROGRESS | Headless transactions, packed and explicit layout, wlr-output-management apply/test, mapped-client disable/re-enable and move-output; physical hotplug unvalidated. |
| 9 | Scaling | IN PROGRESS | Output scale/transform plus fractional-scale notify; headless client received preferred-scale ≥120. Mixed-scale hardware unvalidated. |
| 10 | Rendering | IN PROGRESS | Scene damage path plus required presentation-time; session test observed idle submitted frames unchanged; scanout/video unvalidated. |
| 11 | Application compatibility | IN PROGRESS | Headless map/teardown for foot, weston-terminal, weston-fullscreen, weston-subsurfaces, weston-simple-egl, mousepad, xfce4-terminal, xeyes, and xterm. No Ghostty/Firefox interactive matrix. |
| 12 | Clipboard / popups / transients | IN PROGRESS | Clipboard, primary-selection, pointer DnD, and XWayland xclip bridging tested; popup grab serial-checked; click-outside dismissal asserted in the headless input protocol test; hardware menus/middle-click paste unvalidated. |
| 13 | Fullscreen / video | IN PROGRESS | Core fullscreen/maximize plus protocol requested-state; content-type hint in Core; video/scanout unvalidated. |
| 14 | Session lock | IN PROGRESS | Core phases + ext-session-lock adapter; headless lock/unlock/fail-closed/replacement tested (E10); IME deactivate (E28); IM grab and swipe skipped while locked (E29). Hardware lock/unlock and suspend/resume unvalidated. |
| 15 | Security hardening | IN PROGRESS | Directory checks, DISPLAY isolation, lock fail-closed, IPC 0600 + SO_PEERCRED, security-context filter, no capture global; no security audit. |
| 16 | IPC and diagnostics | IN PROGRESS | hikaructl inspects Core, applies allowlisted actions, and can enable/disable outputs by ID; uid check; command unit tests plus live two-window and two-output session actions. |
| 17 | Configuration | IN PROGRESS | Parse/validate/typed apply; present invalid files are not skipped; live headless reload apply/reject tested; daily session unvalidated. |
| 18 | XWayland | IN PROGRESS | Optional isolated adapter; inherited DISPLAY cleared; xeyes/xterm map/teardown; xclip clipboard/primary UTF-8 both ways. Interactive X11 unvalidated. |
| 19 | Performance | NOT STARTED | No representative measurements. |
| 20 | Battery | NOT STARTED | No laptop workload. |
| 21 | Failure recovery | IN PROGRESS | Model rollback and shutdown cleanup; GPU recovery absent. |
| 22 | Daily-driver candidate | NOT STARTED | Real-application and hardware acceptance incomplete. |
| 23 | Hardened daily driver | NOT STARTED | No candidate certification. |
| 24 | Release ready | NOT STARTED | 0.1.0 is a development identifier. |
| 25 | Long-term maintenance | NOT STARTED | No release yet. |

## Gate Checklists

## Gate 0: Repository Baseline

- **Status:** TESTED
- **Scope:** Existing C Core, runtime, output adapter, build, and tests.
- **Required implementation:** Source/dependency/identity/provenance inventory and architecture map maintained.
- **Required tests:** Current build and test matrix identified and run.
- **Required real-world validation:** Not applicable to this documentation gate.
- **Evidence:** [baseline](../ARC/BASELINE.md), E1-E6.
- **Known limitations:** Available source/history does not establish a substantial inherited compositor; provenance beyond it is not inferred.
- **Blocking issues:** None for baseline understanding.
- **Date:** 2026-09-13

## Gate 1: Hikaru Identity

- **Status:** IN PROGRESS
- **Scope:** Project-owned naming and public identity.
- **Required implementation:** Existing source/build/runtime identity uses Hikaru; complete future packaging, configuration, control CLI, and session naming.
- **Required tests:** Help/version, installed runtime, and future installed-product identity audit.
- **Required real-world validation:** Full installed session interaction remains outstanding.
- **Evidence:** E2/E6/E10; standard Wayland `wayland-N` socket naming intentionally retained.
- **Known limitations:** Historical Hikari references remain in engineering guidance where they describe provenance or assumptions.
- **Blocking issues:** Distribution packaging beyond Meson install remains thin.
- **Date:** 2026-09-13

## Gate 2: Build and Test Foundation

- **Status:** TESTED
- **Scope:** Current Core and runtime development pipeline.
- **Required implementation:** Meson setup, compile, and test paths.
- **Required tests:** Repeatable debug, release, ASan/UBSan, warning, and test commands documented and exercised.
- **Required real-world validation:** Reproduction on another supported installation remains outstanding.
- **Evidence:** E4/E5/E6/E10/E12/E13/E14/E15/E16/E17/E18/E19/E20/E21/E22/E23/E24/E25/E26/E27/E28/E29/E30/E31/E32/E33: current 24-test suite passed in Clang debug, GCC release werror, and GCC ASan/UBSan; GCC `-fanalyzer` compiled.
- **Known limitations:** CI is Ubuntu 24.04 only; distribution libraries are not sanitizer-instrumented; Clang ASan runtime was incomplete on one development image (GCC used for sanitizers).
- **Blocking issues:** No observed critical build failure in the validated environment.
- **Date:** 2026-09-14

## Gate 3: Runtime Foundation

- **Status:** IN PROGRESS
- **Scope:** Process, Wayland display/event loop, backend, seat, renderer, allocator, and output adapter.
- **Required implementation:** Startup, owned resource cleanup, shutdown signals, and fatal diagnostics exist; real device operation remains unvalidated.
- **Required tests:** Independent clients, startup rejection, live-client cleanup, backend lifecycle, and installed runtime.
- **Required real-world validation:** Nested and physical session startup/shutdown.
- **Evidence:** E2/E3/E4/E6; [ownership decision](../ADR/0001-RUNTIME-FOUNDATION.md).
- **Known limitations:** Seat capabilities follow attached keyboard/pointer/touch devices. Nested and physical sessions remain unvalidated.
- **Blocking issues:** Physical/nested acceptance outstanding.
- **Date:** 2026-09-14

## Gate 4: Client / Surface / View

- **Status:** IN PROGRESS
- **Scope:** Core view records and separate wlroots protocol surfaces.
- **Required implementation:** Connect stable Client/SurfaceTree/View lifetimes; add managed mapping, unmapping, toplevels, popups, and transients.
- **Required tests:** Existing ID/mark/focus and raw surface tests must be extended to complete client ownership and destruction.
- **Required real-world validation:** Multiple real application windows, abrupt exit, popups, and rapid open/close.
- **Evidence:** E1/E2; stable IDs and raw SHM/subsurface lifecycles tested separately.
- **Known limitations:** Popup click-outside is covered in a headless protocol test; real application menus and rapid open/close on hardware are not.
- **Blocking issues:** Ghostty/Firefox lifecycle on a GPU session outstanding.
- **Date:** 2026-09-14

## Gate 5: Focus and Input

- **Status:** IN PROGRESS
- **Scope:** Hierarchical Core focus and runtime seat.
- **Required implementation:** XKB, layouts/modifiers/repeat/compose, keyboard and pointer devices, grabs, cursor, action pipeline, and modal states.
- **Required tests:** Core ownership and output-focus tests exist; device, action, mode, and protocol input tests remain required.
- **Required real-world validation:** Ghostty keyboard/pointer workflows, multiple keyboards, layout switching, and popup focus.
- **Evidence:** E1/E11/E12/E17/E18/E19/E20/E21/E22/E23/E24/E25/E27/E28/E29/E47/E48/E50: Core focus repair including group-hidden views; input protocol plus live IME pairing in the headless protocol client. Seat keyboard group is attached even with zero physical keyboards; client KEYBOARD capability still follows attached devices. Idle inhibitors refresh on map/unmap/destroy. xdg-activation with this seat focuses a mapped view through Core `FOCUS_VIEW`. A token with no seat sets urgent and does not move keyboard focus (E47). An active shortcut inhibitor on the focused surface skips compositor bindings (Super+Tab forwarded to the client) and `hikaructl input` reports `shortcut_inhibit=`. A locked pointer constraint keeps Core pointer coordinates still, suppresses `wl_pointer.motion`, and delivers `zwp_relative_pointer_v1` motion. A confined pointer clips a +500,+500 motion to the surface box. A three-finger swipe begin/update/end is forwarded to `zwp_pointer_gestures_v1`. A two-finger pinch (`scale=2`) and a one-finger hold are forwarded the same way. Enabled text-input-v3 with surrounding text activates an external input-method-v2 client; `commit_string` is relayed back; a second IM receives `unavailable`. An IM keyboard grab receives Super+Tab instead of cycling focus. An IM popup surface receives `text_input_rectangle` matching the enabled text-input cursor rectangle. Locking with `ext-session-lock-v1` deactivates the IM and drops IM commit until unlock; IM grab Super+Tab and pointer-gesture swipe are not forwarded while locked, then IM grab Super+Tab resumes after unlock. `hikaructl input` reports `ime=` and `ime_grab=`. Primary selection uses the focused seat client and a valid serial; the input protocol test transfers UTF-8 between two mapped clients.
- **Known limitations:** Touch, tablet, and confined-pointer paths exist without hardware certification. Per-view focus flags remain a checked cache of the focus record. No in-process IME. No fcitx/ibus/maliit or Ghostty IME run is recorded. IM popup visual placement on hardware is unvalidated. Launch credit is one per connecting client; a splash can spend it, and a failed spawn can credit the next client. Per-device input is a field merge of global, `*`, and the libinput name (E48); the libinput apply path was not compiled here. The seat-matched activation path was not re-run without a keyboard serial. The focus border and RESIZE color are Core inset plus shell drawing; the shell was not compiled here. Urgent focus, view back, and output focus are Core actions (E50) without a physical seat run.
- **Blocking issues:** Real-device/Ghostty input matrix outstanding.
- **Date:** 2026-09-27

## Gate 6: Core User Model

- **Status:** IN PROGRESS
- **Scope:** Workspace, sheet, group, and mark semantics.
- **Required implementation:** Complete switching/movement, authoritative active sheets and derivation, group membership/operations, mark jump, and focus restoration.
- **Required tests:** Primitives and destruction cleanup tested; action sequences, groups, visibility, and layout derivation required.
- **Required real-world validation:** Ghostty/Firefox navigation and movement across all contexts.
- **Evidence:** E1/E12/E13/E14/E16/E50/E51; workspaces/views/marks survive output loss without identity renumbering. E51 caps a session at six workspaces and six sheets on each workspace. The sample workspace `research` remains the third named context. Group hide and minimize repair focus; GROUP_ASSIGN emits view/focus ChangeSets. Super+n and xdg `request_minimize` hide the view. GROUP_TOGGLE restores a hidden group when the focused view is not in that group. hikaructl can switch sheets/workspaces, set/jump marks, cycle layout, toggle fullscreen/groups, and move a mapped view to the next output. E50 adds focus-back, workspace-back, and focus of another output without moving the view.
- **Known limitations:** Groups, sheets, marks, and actions exist in Core; daily navigation unvalidated. Workspace and view return ids are Core state only.
- **Blocking issues:** Ghostty/Firefox navigation outstanding.
- **Date:** 2026-09-27

## Gate 7: Layout

- **Status:** IN PROGRESS
- **Scope:** Window geometry, placement, stacking, and layout policy.
- **Required implementation:** Deterministic window arrangement, resize/move, floating, fullscreen interaction, and workspace/sheet changes.
- **Required tests:** Renderer-independent layout cases and constraints.
- **Required real-world validation:** Arrange and navigate real windows predictably.
- **Evidence:** E1/E12/E46/E48/E49; split/stack/full, float, maximize, and fullscreen presentation are Core-derived. FULL hides non-focused on-sheet views including floating. Output-relative move grabs and cross-output workspace reassignment are unit-tested. E46 covers a centered 16:9 column on panels wider than 16:9. E48 adds scroll columns and an overview grid of the focused workspace.
- **Known limitations:** Daily navigation and mixed floating/tiled ergonomics unvalidated on hardware. A wide-panel column is Core geometry only. Scroll and overview have no physical seat run.
- **Blocking issues:** Ghostty/Firefox layout acceptance missing.
- **Date:** 2026-09-27

## Gate 8: Outputs and Multi-Monitor

- **Status:** IN PROGRESS
- **Scope:** Core output lifecycle and shared wlroots adapter.
- **Required implementation:** Stable IDs, transactions, mode/refresh/scale/transform, disable/re-enable, removal, context repair, and derived layout implemented for the tested headless path.
- **Required tests:** E1/E2/E3 cover current paths; E16 covers mapped-client disable/re-enable and move-output on two headless outputs. Physical backend rejection/failure injection and DRM hotplug sequences remain required.
- **Required real-world validation:** Laptop, external and multiple monitors, unplug/reconnect, modes, refresh, transforms, and application migration.
- **Evidence:** E1/E2/E3/E4/E16/E44/E45/E47/E48/E50; actual headless backend events, registry metadata, scene pixels, twenty reconnect cycles, and a mapped xdg toplevel surviving disable/re-enable plus `move-output-next`. E44 covers portrait logical geometry, workspace focus without stealing a workspace another enabled output already shows, pointer entry, and an output stacked with an explicit `y`. E45 covers connector profiles and the desktop idle file. E47 matches an EDID serial before the connector name. E48 adds the tearing predicate and a static gamma ramp in Core; the output commit path was not compiled here. E50 focuses the next or previous enabled output without moving views. None of these is a physical modeset.
- **Known limitations:** Eight-output bound; lifetime IDs are not persistent connector IDs. Outputs share a workspace only when none is free; views of a shared workspace follow the focused output. A named profile may pin that shared name. Modesets may temporarily clear before the scene frame. Packed layout remains left-to-right in logical coordinates; explicit positions come from wlr-output-management, an `output` profile, or Core config. A stand-rotated desktop monitor stays transform normal until a profile or output manager sets it. Disabling on first connect can flash the enabled mode. Re-enable uniqueness applies only when another unused workspace exists. Physical panel orientation and hotplug are unvalidated.
- **Blocking issues:** Physical/nested validation and GPU/backend failure recovery unimplemented or unvalidated.
- **Date:** 2026-09-27

## Gate 9: Scaling

- **Status:** IN PROGRESS
- **Scope:** Physical output modes versus logical geometry.
- **Required implementation:** Output scale and transforms exist; complete surface/buffer scale, viewports, fractional-scale protocol, and client movement.
- **Required tests:** Geometry agreement tested at fractional scales; mixed-scale real surfaces and output migration required.
- **Required real-world validation:** Ghostty/Firefox between differently scaled displays.
- **Evidence:** E1/E3/E12; 1.25/1.5 scales and rotated logical geometry. Headless protocol client received `wp_fractional_scale_v1.preferred_scale` ≥120 and set a viewporter destination.
- **Known limitations:** Scale bound 0.25-8; fractional-scale notify exists; mixed-scale hardware unvalidated.
- **Blocking issues:** Real application/hardware acceptance missing.
- **Date:** 2026-09-14

## Gate 10: Rendering

- **Status:** IN PROGRESS
- **Scope:** Scene, damage, output submission, and internal presentation events.
- **Required implementation:** Background rendering and demand-driven submission implemented; complete application scenes, frame callbacks, presentation protocol, buffer synchronization, and release behavior.
- **Required tests:** Pixel, no-op, and bounded idle tests exist; application damage, frame timing, synchronization, and release tests required.
- **Required real-world validation:** Normal desktop, video, fullscreen, and real GPU rendering.
- **Evidence:** E3/E4/E12/E13; nonblank scene pixels, separate submission/presentation observations, no idle/no-op submissions in the tested interval. Presentation-time is required at compositor startup; a client received presented or discarded feedback. The session client observed `hikaructl renderer submitted=` unchanged across 400ms with a mapped SHM toplevel.
- **Known limitations:** No complete application scene certification; modeset clear buffers are not scene frames; no latency or wakeup benchmark.
- **Blocking issues:** GPU rendering and remaining scanout/video work outstanding.
- **Date:** 2026-09-14

## Gate 11: Application Compatibility

- **Status:** IN PROGRESS
- **Scope:** Ghostty, Firefox, GTK, Qt, Neovim/editor, popup, fullscreen, video, and clipboard workloads.
- **Required implementation:** Complete the protocols and policies needed by ordinary applications without app-specific behavior.
- **Required tests:** Focus, resize, menus/dialogs, clipboard, fullscreen, scaling, keyboard, pointer, rapid creation/destruction.
- **Required real-world validation:** Run the application matrix; Ghostty is the primary terminal target, never a dependency.
- **Evidence:** E7 records earlier Ghostty 1.3.1 and foot map/teardown against headless/Pixman only. E12 adds a headless protocol client plus foot and weston-terminal map/teardown. E17 exercises idle-inhibit, shortcut-inhibit `active`, and xdg-activation focus transfer with SHM toplevels. E26 adds mousepad and xfce4-terminal Wayland map/teardown with inherited `DISPLAY` unset, plus xeyes and xterm X11 map/teardown through XWayland. E33 adds weston-fullscreen, weston-subsurfaces, and weston-simple-egl map/teardown. No interactive Ghostty/Firefox matrix.
- **Known limitations:** Interactive Ghostty/Firefox/GTK/Qt acceptance is not recorded on this machine. Ghostty is not installed here. emacs-gtk is not in the Meson suite (stdin is not a tty). weston-editor is not in the suite (exits without mapping; wants text-input-v1).
- **Blocking issues:** GPU session and interactive application matrix outstanding.
- **Date:** 2026-09-14

## Gate 12: Clipboard / Popups / Transients

- **Status:** IN PROGRESS
- **Scope:** Data transfer and transient surface relationships.
- **Required implementation:** Clipboard ownership/offers, drag/drop, popups/dialogs/menus/tooltips, grabs, positioning, and dismissal.
- **Required tests:** Basic subsurface lifecycle exists; cross-client transfer and full transient/grab destruction tests required.
- **Required real-world validation:** Ordinary Ghostty, GTK, Qt, and Firefox interaction without workarounds.
- **Evidence:** E2/E11/E12/E27/E30/E31/E32: clipboard transfer, primary-selection transfer, pointer drag-and-drop `enter`/`drop`/`receive`, in-progress drag cancelled on session lock, `start_drag` cancelled while locked, XWayland xclip UTF-8 both ways with native `receive()` after focus return, serial-checked popup grab, click-outside `popup_done`, and IME popup scene trees. Drag icons are attached to the scene when a drag starts. `hikaructl state` reports `primary=`.
- **Known limitations:** Hardware menus, middle-click paste, and application-specific transients unvalidated. wlroots XWM requires an XWayland surface focused to read or write X11 selections.
- **Blocking issues:** Daily-application popup/clipboard acceptance outstanding.
- **Date:** 2026-09-14

## Gate 13: Fullscreen / Video

- **Status:** IN PROGRESS
- **Scope:** Normal/maximized/fullscreen transitions and video workloads.
- **Required implementation:** Output selection, geometry/focus restoration, stacking, input, efficient damage, and a scanout-compatible design.
- **Required tests:** Entry/exit, output loss, focus/input, restoration, and playback scenarios.
- **Required real-world validation:** Fullscreen Ghostty/Firefox, video, and representative fullscreen applications.
- **Evidence:** E1/E11/E13/E33: Core arrangement restore and protocol `requested.fullscreen` / `requested.maximized` plus `requested.fullscreen_output`. Committed content-type is stored on the view; `scanout_candidate` is reported for fullscreen video/game. Pixman headless `scanout=` remains 0. weston-fullscreen mapped and tore down headlessly. No video or GPU scanout run.
- **Known limitations:** Using the wlroots scene API does not prove direct scanout or video support.
- **Blocking issues:** Video/scanout and hardware fullscreen acceptance outstanding.
- **Date:** 2026-09-14

## Gate 14: Session Lock

- **Status:** IN PROGRESS
- **Scope:** Security boundary NORMAL -> LOCKING -> LOCKED -> UNLOCKING -> NORMAL.
- **Required implementation:** Deny normal input/focus/content while locked, explicit unlock, and secure failure behavior.
- **Required tests:** Lock/unlock, client activity/destruction, output changes, focus events, and lock-client failure.
- **Required real-world validation:** Locking and suspend/resume on a real session.
- **Evidence:** E1/E10/E13/E28/E29/E32/E34/E39/E40: Core phases plus headless protocol lock/unlock, fail-closed death, replacement locker, and zero-output LOCKING until the lock client disconnects. Super+Shift+m/`hikaructl lock` spawn an external locker and do not Core-lock by themselves. An active input-method is deactivated while locked and IM `commit_string` is not relayed until unlock. The input protocol test proves IM-grab Super+Tab and pointer-gesture swipe do not reach the client while locked, and that an in-progress pointer drag is cancelled on lock. Screencopy copies fail while lock is not NORMAL. Display power off/on while LOCKED does not expose the content scene. Stasis idle lock remains a foreground `hikaru-lock`; lid/sleep lock is compositor delay inhibit, not a second Stasis locker.
- **Known limitations:** No hardware locker, nested session, or suspend/resume evidence. Fail-closed death leaves a blank locked session until a new lock client appears.
- **Blocking issues:** Do not treat this as a certified protected login session.
- **Date:** 2026-09-14

## Gate 15: Security Hardening

- **Status:** IN PROGRESS
- **Scope:** Memory ownership, privileges, IPC/configuration, client isolation, capture, XWayland, lock, and recovery.
- **Required implementation:** Complete security controls and a documented threat-model review for all exposed paths.
- **Required tests:** ASan/UBSan/static analysis exist; fault injection, relevant fuzz/property tests, and security regressions remain required.
- **Required real-world validation:** Review deployment privileges, dependencies, isolation, and locking on supported systems.
- **Evidence:** E2/E4/E5/E12/E13/E14/E16/E17/E18/E26/E28/E29/E31/E32/E33/E47; [current controls](../SEC/CONTROLS.md) and [protocol exposure](../DES/PROTOCOLS.md). GCC ASan/UBSan 24/24 and `-fanalyzer` compile on this slice. IPC mutations are allowlisted Core actions or typed output enable/disable by ID, refused while locked, and never execute a command string. xdg-activation with this seat is a focus path gated by lock phase. A token with no seat sets urgent and does not move focus (E47). Inherited `DISPLAY` is unset until XWayland publishes its reserved display. Compositor SIGCHLD does not `waitpid(-1)`. IME activate/commit and IM keyboard-grab forwarding are skipped while lock is not NORMAL; IM popups are hidden. Input protocol: IM-grab Super+Tab and swipe are not delivered while locked. An in-progress pointer drag is cancelled on lock. XWayland selection bridge stores owner IDs only; unfocused native clients cannot take clipboard ownership.
- **Known limitations:** System libraries uninstrumented; no complete security review or real lock.
- **Blocking issues:** Diagnostic trust, privileged-client policy and complete security acceptance remain open. E16/E18 close the reviewed transport and lock presentation/ordinary-scene defects; see SEC.
- **Date:** 2026-09-27

## Gate 16: IPC and Diagnostics

- **Status:** IN PROGRESS
- **Scope:** Local inspection and control, not remote administration.
- **Required implementation:** hikaructl over an authorized Unix socket for state, outputs, views, focus, contexts, clients, surfaces, input, renderer, security, lock, reload, and allowlisted Core actions; reject arbitrary shell execution.
- **Required tests:** Framing, malformed input, authorization, lifetime, and command behavior.
- **Required real-world validation:** Diagnose common session failures without a debugger.
- **Evidence:** E8/E10/E13/E14/E15/E16/E18/E22/E23/E26/E34/E39: command unit tests plus live `hikaructl` against a headless runtime during session-lock, session-diagnostics, two-window user-model actions, two-output mapped-view migration, and configuration reload. Socket mode 0600. Mutations go through `hikaru_state_apply_action` and shell reconciliation, or through Core output transactions for `output-disable`/`output-enable`. `output-power` toggles Core `powered` without logical disable and is allowed while locked. Reload applies before the reply (`reload-applied` / `reload-rejected`). hikaructl exits 1 when a reply begins with `ERR`. `input` reports `shortcut_inhibit=`, `ime=`, and `ime_grab=`. `security` reports `xwayland=` and `screencopy=controlled`. IPC cannot run `exec`.
- **Known limitations:** Authorization is Unix socket mode 0600 plus SO_PEERCRED uid match; not a remote admin API. Hardware daily-session diagnostic use unvalidated. Replies are one 512 KiB buffer. Titles and app_ids are percent-encoded. `hikaructl --redact` replaces them with `[redacted]`. A complete dump is not silently truncated.
- **Blocking issues:** Daily-session diagnostic acceptance remains open.
- **Date:** 2026-09-27

## Gate 17: Configuration

- **Status:** IN PROGRESS
- **Scope:** Parse -> validate -> typed configuration -> runtime.
- **Required implementation:** Startup and appropriately reloadable data-only configuration, atomic validation, and diagnostics.
- **Required tests:** Valid/invalid inputs, failure preservation, reload, and resource bounds.
- **Required real-world validation:** Install and reload configuration without losing a working session.
- **Evidence:** E8/E15/E17/E47/E48/E53; staged Core publication, late-failure preservation, bounded files/numbers, live reload rejection/recovery and held-key repeat tests. Sample `/etc/hikaru/hikaru.conf`. E47 adds serial profiles, window rules, pointer acceleration, and `shortcuts-inhibit` as typed configuration. An unknown window-rule workspace rejects the file. E48 adds focus-border, animation-ms, blur, gamma-temperature, allow-tearing, layout scroll, input profiles, and the scratchpad and overview bindings. E49 binds Super+Alt+s/t/f/g/c to split, stack, full, grid, and scroll. E50 binds Super+u, Super+`, Super+Shift+`, and Super+Ctrl+[/]. E53 adds adaptive-sync, resize-edge, title and type window rules, click method, drag lock, scroll factor, calibration, send-events, map-to-output, gestures, and live XKB reload when the keymap builds.
- **Known limitations:** A keymap name that does not build still rejects reload before Core mutation. Filesystem reads remain synchronous. Live reload on a daily hardware session unvalidated. Commands are unqualified names; `autostart` may also be one absolute path. The sample requests `xkb-layout eu`. Window rules are not reapplied to existing views on reload. Per-device input field-merges over the global keys. Reload calls the libinput and keymap helpers; those files were not compiled in this environment.
- **Blocking issues:** Hardware/session reload acceptance outstanding. E17 closes the reviewed partial Core mutation and falsely successful XKB reload paths.
- **Date:** 2026-09-28

## Gate 18: XWayland

- **Status:** IN PROGRESS
- **Scope:** Optional isolated X11 compatibility.
- **Required implementation:** Adapter to common clients/views for lifecycle, focus, stacking, fullscreen, input, clipboard, and failure isolation.
- **Required tests:** Native-only operation plus adapter lifecycle and XWayland failure tests when enabled.
- **Required real-world validation:** Representative X11 applications with XWayland enabled.
- **Evidence:** E11/E12/E26/E31: optional adapter is compiled when wlroots `have_xwayland` is true. Creation is lazy and fail-soft if `Xwayland` is missing. Inherited `DISPLAY` is unset until the reserved XWayland display is published. Native Wayland does not depend on it. Dissociate releases managed trees; maximize/fullscreen/move/resize are refused while the session is not NORMAL. Headless xeyes and xterm mapped and tore down through the application harness after waiting for `Hikaru: XWayland DISPLAY=`. xclip UTF-8 clipboard and primary copy both ways while xeyes is focused; the native client `receive()`s after keyboard focus returns.
- **Known limitations:** Interactive X11 applications and override-redirect menus are unvalidated. wlroots XWM requires an XWayland surface focused to read or write X11 selections. Sanitizer X11 tests disable LSAN because distribution wlroots/libxcb leak on teardown.
- **Blocking issues:** Interactive X11 compatibility and hardware paste certification remain outstanding.
- **Date:** 2026-09-14

## Gate 19: Performance

- **Status:** NOT STARTED
- **Scope:** Idle CPU/memory/wakeups, startup, render frequency, frame/input latency, and output changes.
- **Required implementation:** Representative benchmark workload and measurement procedure.
- **Required tests:** Idle, Ghostty, Neovim, Firefox, video/fullscreen, contexts, and external monitor comparisons.
- **Required real-world validation:** Measurements on supported graphics/input hardware.
- **Evidence:** E3 only checks submission counts in a bounded idle/no-op test; no performance result.
- **Known limitations:** Headless test duration is not a latency or CPU benchmark.
- **Blocking issues:** Application workloads and measurement baseline absent.
- **Date:** 2026-09-13

## Gate 20: Battery

- **Status:** NOT STARTED
- **Scope:** Laptop CPU/GPU activity, wakeups, timers, render frequency, and external displays.
- **Required implementation:** Established project energy/activity baseline and comparison process.
- **Required tests:** Idle, Ghostty, Neovim, Firefox, video, fullscreen, context switching, external monitor, and suspend/resume.
- **Required real-world validation:** Laptop hardware and power measurements against the baseline.
- **Evidence:** None; no battery claim derives from E3.
- **Known limitations:** Virtual/headless outputs do not represent laptop power behavior.
- **Blocking issues:** Real workloads, hardware measurements, and baseline absent.
- **Date:** 2026-09-13

## Gate 21: Failure Recovery

- **Status:** IN PROGRESS
- **Scope:** Detect, classify, isolate, recover, report, and continue when safe.
- **Required implementation:** Preserve valid state on failure; complete client, output, config/IPC, XWayland, resource exhaustion, and renderer/backend recovery paths.
- **Required tests:** Existing rejection/cleanup/output tests plus fault injection and all component failure scenarios.
- **Required real-world validation:** Recoverable failures during real application and monitor workflows.
- **Evidence:** E1/E2/E3: model rollback, stale-ID rejection, output loss, capacity rejection, startup failure, and client cleanup.
- **Known limitations:** Backend/renderer loss or frame commit failure terminates rather than recovers; GPU/allocator failure paths not fault-injection tested.
- **Blocking issues:** Full recovery policy and unimplemented component boundaries remain open.
- **Date:** 2026-09-13

## Gate 22: Daily-Driver Candidate

- **Status:** NOT STARTED
- **Scope:** Login -> Hikaru -> Ghostty/Neovim/Firefox -> work -> lock/suspend/resume -> logout.
- **Required implementation:** All ordinary input, context, layout, clipboard/transient, video, output/scaling, security, and recovery workflows.
- **Required tests:** Full application and system acceptance sequence.
- **Required real-world validation:** Substantial maintainer work without recurring compositor blockers.
- **Evidence:** None; headless runtime/output success is insufficient.
- **Known limitations:** Normal application workflow cannot currently be certified as daily-driver ready.
- **Blocking issues:** Hardware, Ghostty interactive, and remaining acceptance gates remain incomplete.
- **Date:** 2026-09-14

## Gate 23: Hardened Daily Driver

- **Status:** NOT STARTED
- **Scope:** Trustworthy daily operation with documented limitations.
- **Required implementation:** Regression suite, app/hardware matrix, recovery/install/diagnostic docs, performance baseline, limitations, and release notes for a usable candidate.
- **Required tests:** Full regression, sanitizer, hardware, compatibility, and recovery acceptance.
- **Required real-world validation:** Candidate use and no known critical blockers in the covered release scope.
- **Evidence:** E1-E6 are partial foundations only, not this gate.
- **Known limitations:** No daily-driver candidate, full security boundary, or operational matrix.
- **Blocking issues:** Gate 22 and preceding critical acceptance incomplete.
- **Date:** 2026-09-13

## Gate 24: Release Ready

- **Status:** NOT STARTED
- **Scope:** Source, tests, docs, build, installation, configuration, recovery, version, and release notes agree.
- **Required implementation:** Complete stable release packaging and truthful operational documentation.
- **Required tests:** Clean build/test/sanitizers, application/hardware/configuration acceptance, security and performance reviews.
- **Required real-world validation:** Clean installation and supported session operation.
- **Evidence:** E6 verifies executable staging only.
- **Known limitations:** Version 0.1.0 is a development identifier, not a stable release certification.
- **Blocking issues:** Critical gates through hardened daily driver remain incomplete; no stable publishing justified.
- **Date:** 2026-09-13

## Gate 25: Long-Term Maintenance

- **Status:** NOT STARTED
- **Scope:** Perpetual post-release correctness, stability, security, compatibility, maintainability, performance, and battery preservation.
- **Required implementation:** Maintain regression ownership and reopen gates affected by significant changes.
- **Required tests:** Relevant existing and newly affected gate suites for each change.
- **Required real-world validation:** Ongoing supported application and hardware validation.
- **Evidence:** No released product exists yet; present tests establish only an initial regression base.
- **Known limitations:** This gate has no permanent completion point.
- **Blocking issues:** Release and preceding acceptance have not been reached.
- **Date:** 2026-09-13

## Gate Advancement Rule

Continue on the existing runtime. Preserve Core, the ChangeSet boundary, and
headless tests. When acceptance regresses, record `REGRESSED`, add a reproducer
and regression test, fix the cause, and rerun the affected gate before restoring
any earlier status. No future feature may bypass these requirements.
