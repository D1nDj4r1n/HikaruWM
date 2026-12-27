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
  `hikaru-lock-before-suspend` is the external sleep hook, which an rc.d
  script runs. (The example `data/session/freebsd-rc.suspend` that did so
  first never locked anything; see [ADR 0027](0027-FREEBSD-HOST.md).)

## Non-goals

No ConsoleKit clone, no devd sleep hook inside the compositor, no TLP, and
no claim that Ghostty, Firefox, suspend, or a GPU session were run on
FreeBSD. Status stays NOT READY.

## Consequences

A FreeBSD machine with wlroots 0.20, seatd, evdev, and DRM can compile and
start Hikaru. The runbook is [docs/RUN/FREEBSD.md](../RUN/FREEBSD.md).

## Amendment: build and run on FreeBSD (2026-10-03)

The first FreeBSD build found that the decisions above were not enough.

- Meson defines `_POSIX_C_SOURCE=200809L` and `_XOPEN_SOURCE=700` only off
  the BSDs. On FreeBSD those macros hide `accept4`, `SOCK_CLOEXEC`,
  `MSG_NOSIGNAL`, and `getpeereid`, which the IPC code uses; the default BSD
  namespace already has the POSIX interfaces. Sources do not define those
  two macros themselves. `src/hikaru_ipc.c` defines `_GNU_SOURCE` for
  glibc's `struct ucred`, and so does `tests/test_ipc_transport.c`, which
  includes it.
- The IPC peer check reads the peer uid with `SO_PEERCRED` on Linux and
  `getpeereid(3)` elsewhere. The rule is unchanged: the peer uid must equal
  the compositor's uid.
- On a FreeBSD host Meson installs `data/hikaru.freebsd.conf` as
  `$sysconfdir/hikaru/hikaru.conf` and `data/stasis.freebsd.rune` as
  `stasis.rune`. `$sysconfdir` is `/usr/local/etc` for the default prefix,
  where FreeBSD packages keep their configuration, and `hikaru` reads it
  there.
- Tests take helper programs from `PATH` or check both locations: FreeBSD
  has `/bin/cat` and `/usr/bin/true`.
- Tests must not depend on which side of a unix(4) stream socket limits a
  writer. FreeBSD 15 limits it by the peer's receive buffer, Linux and
  FreeBSD 14 by the writer's send buffer; a test that needs backpressure
  shrinks both (E63).
- CI builds and tests the tree in FreeBSD 14.3 and 15.0 VMs with the base
  Clang and `-Dwerror=true`, native and with XWayland, and runs the checkout
  installer and the installed compositor. The VMs are headless and use
  Pixman; they have no DRM device and run no seatd session. That is evidence that the code builds
  and behaves on FreeBSD, not that a FreeBSD laptop session works.
