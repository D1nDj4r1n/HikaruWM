# Wallpaper through hikaru-wallpaper, with swaybg where wbg is missing

Date: 2026-10-04
Status: Accepted for the current implementation, not a hardware certification.
Supersedes: the "swaybg ... Removed, do not restore" row of
[SESSION-POWER.md](../DES/SESSION-POWER.md) for swaybg only, and the
wallpaper part of `hikaru-autostart` described in
[ADR 0005](0005-SESSION-IDLE-AND-POWER.md).

## Context

The owner reported that the wallpaper does not appear. Hikaru draws only its
background colour; the image comes from an external layer-shell program that
`hikaru-autostart` started, and that program was `wbg` only.

Facts checked before the decision:

- The compositor side works. Hikaru ran headless with the Ubuntu build of
  swaybg 1.2.0 and the shipped `hikaru-main.png`; a grim capture went from one
  colour (the background) to 1821 sampled colours. The background layer is
  drawn above the compositor's background rectangle.
- `wbg` is not in the Arch official repositories (`pacman -Si` in CI), Debian,
  Ubuntu, or FreeBSD ports. It is in Void. `hikaru-install --session` could
  therefore not install it on three of the four systems, and on those the
  session showed only the background colour.
- `hikaru-autostart` reported a missing `wbg` only on its standard error, which
  a login manager does not show.
- `swaybg` is packaged by Ubuntu and Debian (`swaybg`, universe), FreeBSD
  (`x11/swaybg`), Void (`srcpkgs/swaybg`), and Arch (`swaybg`, checked by the
  CI `pacman -Si` of the session list). Its manual: without `-o` the image
  applies to all outputs, including ones that appear later; `-m fill` scales
  the image to cover the output and keeps its aspect ratio.

## Decision

- A new installed script, `hikaru-wallpaper`, owns the wallpaper.
  `hikaru-autostart` runs `hikaru-wallpaper --if-none` once per session.
- It uses `wbg IMAGE` when wbg is installed, else `swaybg -m fill -i IMAGE`.
  The image order is unchanged: `HIKARU_WALLPAPER`,
  `~/.config/hikaru/wallpaper`, `HIKARU_INSTALLED_WALLPAPER`, the installed
  `hikaru-main.png` beside `hikaru`.
- Run in a terminal it says what is wrong (no program, no image, the program
  exited at once, with the program's own messages). `--status` reports image,
  program, and whether it runs; `FILE` copies the image to
  `~/.config/hikaru/wallpaper` and shows it at once; `--stop` stops the
  program it started. A pid file in `XDG_RUNTIME_DIR` per Wayland display
  lets it replace its own program without touching another session's.
- swaybg joins the session package lists for Arch, Debian/Ubuntu, and FreeBSD.
  Void keeps wbg.
- swayidle, swaylock, and hypridle stay removed; only swaybg returns, as a
  wallpaper program and nothing else.

## Alternatives rejected

- Drawing the image in the compositor: an image decoder (PNG, JPEG) in the
  compositor adds untrusted-file parsing to the most privileged process and a
  dependency, for a feature a client does well.
- Only documenting the AUR for wbg: leaves the default install without a
  wallpaper on three systems.
- Polling or restarting the program: a wallpaper program that dies stays
  dead until the next `hikaru-wallpaper`; no timer or watcher wakes the
  system.

## Consequences

- A `hikaru-install --session` install shows the wallpaper on all four
  systems.
- `tests/test_session_helpers.sh` covers wbg first, swaybg as the fallback
  (`-m fill -i IMAGE`), the visible error with neither, a program that exits at
  once, `--status`, `--stop`, and `FILE`. The install smoke test checks that
  the installed helper finds the installed image.
- Not validated: the image on a GPU session (RUN/HARDWARE.md step 13).
