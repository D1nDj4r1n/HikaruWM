"""Read-only build/session prerequisites. Does not start, lock, or reconfigure a session."""

import argparse
import os
from pathlib import Path
import platform
import shutil
import stat
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--profile", choices=("build", "nested", "hardware"), default="build")
    parser.add_argument("--build-dir", type=Path, default=Path("build"))
    args = parser.parse_args()
    if args.profile != "build" and platform.system() == "FreeBSD":
        # Other programs, seatd, PAM, and suspend: a check of its own.
        print("FreeBSD: run sh scripts/hikaru-freebsd-check (docs/RUN/FREEBSD.md)")
        return 2
    failures = 0

    def check(ok, message):
        nonlocal failures
        print(f"{'OK' if ok else 'MISSING'}: {message}")
        failures += not ok
        return ok

    def command_ok(command):
        try:
            return subprocess.run(command, stdout=subprocess.DEVNULL,
                                  stderr=subprocess.DEVNULL, timeout=5, check=False).returncode == 0
        except (OSError, subprocess.TimeoutExpired):
            return False

    for program in ("cc", "meson", "ninja", "pkg-config", "wayland-scanner"):
        check(shutil.which(program) is not None, f"{program} available")
    if shutil.which("pkg-config"):
        # Match the checked-in adapter, not an assumed distro package version.
        # Versioned Arch module. An unversioned wlroots.pc is not this tree's dependency.
        for requirement in ("wlroots-0.20 >= 0.20.2", "wlroots-0.20 < 0.21",
                            "wayland-server >= 1.24", "wayland-client >= 1.24",
                            "pixman-1 >= 0.43", "xkbcommon >= 1.8", "wayland-protocols"):
            check(command_ok(["pkg-config", "--exists", requirement]), requirement)

    if args.profile != "build":
        for program in ("hikaru", "hikaructl"):
            path = args.build_dir / "src" / program
            check(path.is_file() and os.access(path, os.X_OK), f"built {path}")
        for program in ("foot", "tmux", "nvim", "firefox", "waylock", "stasis", "wbg", "wlopm", "brightnessctl"):
            check(shutil.which(program) is not None, f"daily-use target {program} available")
        runtime = os.environ.get("XDG_RUNTIME_DIR", "")
        try:
            info = Path(runtime).stat()
            private = (runtime.startswith("/") and stat.S_ISDIR(info.st_mode)
                       and info.st_uid == os.getuid() and info.st_mode & 0o077 == 0)
        except OSError:
            private = False
        check(private, "XDG_RUNTIME_DIR is absolute, private, and owned by this user")
        if args.profile == "nested":
            display = os.environ.get("WAYLAND_DISPLAY", "")
            path = Path(display) if display.startswith("/") else Path(runtime) / display
            try:
                parent_exists = bool(display and private) and stat.S_ISSOCK(path.stat().st_mode)
            except OSError:
                parent_exists = False
            check(parent_exists, "parent Wayland socket exists (connection not attempted)")
            print("NOTE: nested Hikaru cannot lock or certify the parent desktop.")
        else:
            cards = list(Path("/dev/dri").glob("card*"))
            check(bool(cards), "DRM card nodes exist (seat access not exercised)")
            print("NOTE: DRM access through logind/seatd and real lock/suspend remain manual checks.")
        print("NOTE: terminal/locker checks use compiled defaults; review custom command names separately.")

    print("Scope: prerequisite presence only; no IPC, display, lock, GPU, or battery test was run.")
    print("Daily-driver status: NOT CERTIFIED. See docs/DES/DAILY-DRIVER.md and docs/STATUS/GATES.md.")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
