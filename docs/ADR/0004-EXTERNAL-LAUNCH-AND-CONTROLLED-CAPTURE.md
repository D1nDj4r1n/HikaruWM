# External Launch and Controlled Capture

Date: 2026-09-21
Status: Accepted for the current implementation, not a release certification.

## Context

The daily session needs a launcher, a browser, screenshots, a wallpaper, and
notifications. Those programs are external. Terminal applications are started
from the terminal. Hikaru does not special-case them.
Hikaru must start them from trusted local configuration without turning IPC
or the configuration file into a shell.

wlroots 0.20 provides `wlr_screencopy_manager_v1_create` and
`wlr_output_power_manager_v1_create`. The screencopy manager copies frames
with no authorization hook, so advertising it would let any same-user client
capture, including while the session is locked. Hikaru's owned screencopy path
reads pixels with `wlr_texture_from_buffer` and `wlr_texture_read_pixels`.
Output power can blank a panel without destroying its workspace, which is
distinct from `output-disable`.

An earlier spawn path double-forked the terminal and locker so the grandchild
was reparented. That path is unused once every launch goes through the tracked
process table. Leaving both paths in the input adapter made the reaping rule
ambiguous.

## Decision

- One spawn implementation owns compositor-started children. `posix_spawnp`
  searches `PATH` for an unqualified basename and a bounded argv.
  `posix_spawn` executes one absolute path with no `..` segment; the kernel
  applies a shebang. Hikaru records at most 64 of those PIDs and reaps each
  with `waitpid` on that PID. It does not call `waitpid(-1)`, `system()`, or
  `/bin/sh`. (Since [ADR 0029](0029-LOCK-WITHOUT-ITS-LOCKER.md) and
  [ADR 0030](0030-WHO-MAY-COPY-THE-SCREEN.md) the locker and commands that may
  copy the screen are started with `fork`, `setsid`, and `execve`, and the
  locker has eight places of its own.)
- Configuration stores named commands (`exec NAME argv...`). A binding selects
  a name. The input adapter resolves the stored argv. IPC may request the
  configured terminal or locker through the existing dedicated commands. IPC
  `action` cannot select `exec` and cannot pass an arbitrary command string.
- A missing executable is logged as `Hikaru: cannot launch %s (%s)` and is not
  replaced with another launcher.
- Autostart runs once, after `WAYLAND_DISPLAY` is exported. Reload does not
  start it again. Compiled defaults leave it empty. The sample file comments
  the line out.
- Layer shell version 4 is the wlroots global. Layer trees sit under the
  ordinary content tree so lock disables them with other client content.
- Screencopy is a Hikaru-owned `zwlr_screencopy_manager_v1` version 3, SHM
  only. Copies fail immediately when lock is not NORMAL. Core
  `capture_advertised` stays false. Security-context clients cannot bind it.
  The cursor is not composited. This is not a portal and not DMA-BUF capture.
  (Which of the other clients may copy is
  [ADR 0030](0030-WHO-MAY-COPY-THE-SCREEN.md).)
- Output power uses the wlroots manager. `set_mode` and `hikaructl output-power`
  toggle Core `powered` without logical disable and are allowed while locked.
  `output-disable` stays refused while locked. See
  [ADR 0007](0007-OUTPUT-POWER-VS-ENABLE.md).
- Idle timeouts and suspend stay in external Stasis, wlopm, and logind.
  `hikaru-suspend` runs only after `hikaructl security` reports `lock=locked`.
  Spawning waylock is not that report. When libsystemd is present, Hikaru takes
  a logind delay inhibitor while unlocked and publishes `LockedHint` only after
  Core LOCKED. logind handles the lid switch. See
  [ADR 0006](0006-STASIS-AND-LOGIND.md).
- Compiled defaults keep border width and gaps at 0 so existing geometry tests
  stay valid. The sample configuration sets Catppuccin Mocha colors, a 2 px
  border, 8 px inner gaps, and 4 px outer gaps. Keyboard layout remains
  startup-only; the compiled default stays `us` and the sample requests `eu`.

## Consequences

- wmenu, fuzzel, mako, wbg, and grim can be ordinary Wayland clients.
  Headless tests cover layer configure, an unlocked SHM copy, and a locked
  copy failure. They do not certify those programs on a GPU.
- Firefox screen sharing still needs a portal outside Hikaru. Advertising
  screencopy does not provide that portal.
- `hikaru-suspend` can refuse suspend when the session is not already LOCKED.
  That refusal is intentional. Lid close, real suspend/resume, and battery
  comparisons remain untested.
- Sheet shortcuts follow keysyms. A layout other than `us` can move the
  shifted symbols; the sample's `eu` layout must be installed or startup
  keymap creation fails.
