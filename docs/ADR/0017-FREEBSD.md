# FreeBSD session

Date: 2026-10-02
Status: Source portability. Not a FreeBSD boot certification.

## Context

Hikaru is a wlroots compositor. wlroots and libseat already run on FreeBSD
when seatd owns the DRM and evdev devices. The tree still included three
Linux-only compile breaks: `linux/input-event-codes.h`, `prctl` in the
tests, and `systemctl` as the only suspend command. logind and TLP do not
exist on FreeBSD. Reimplementing them inside Hikaru would invent a second
session manager.

## Decision

- Button codes come from `src/hikaru_evdev.h`. FreeBSD includes
  `dev/evdev/input-event-codes.h`. Every other system includes the Linux
  header. The numeric values are the evdev codes either way.
- Test children ask the kernel to die with their parent through
  `tests/hikaru_test_pdeath.h`. Linux uses `prctl`. FreeBSD uses
  `procctl(PROC_PDEATHSIG_CTL)`.
- `hikaru-suspend` still refuses unless `hikaructl security` contains
  `lock=locked`. It then runs `systemctl suspend` when that exists, and
  `acpiconf -s 3` otherwise. There is no delay inhibit on the ACPI path.
- Without libsystemd the logind adapter stays off. On FreeBSD the log says
  seatd owns the device seat. Sleep lock and `LockedHint` are not published.
- The Linux sample stays `data/hikaru.conf`. FreeBSD uses
  `data/hikaru.freebsd.conf`: `foot`, `backlight incr`/`decr`, and
  `mixer` volume and mute. The compositor does not detect the operating
  system and does not rewrite keys.
- `data/stasis.freebsd.rune` is the idle plan with logind integration off.
  `hikaru-lock-before-suspend` is the external sleep hook. The example
  `data/session/freebsd-rc.suspend` calls it. Meson does not install that
  example over `/etc/rc.suspend`.

## Non-goals

No ConsoleKit clone, no devd sleep hook inside the compositor, no TLP, and
no claim that Ghostty, Firefox, suspend, or a GPU session were run on
FreeBSD. Status stays NOT READY.

## Consequences

A FreeBSD machine with wlroots 0.20, seatd, evdev, and DRM can compile and
start Hikaru. This environment did not. The runbook is
[docs/RUN/FREEBSD.md](../RUN/FREEBSD.md).
