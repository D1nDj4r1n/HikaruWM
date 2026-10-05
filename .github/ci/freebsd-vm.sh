#!/bin/sh
# Runs inside the FreeBSD CI VM: packages, versions, native and XWayland builds,
# then the checkout installer and a start of the installed compositor.
# The workflow keeps this script's output in a file and reports it from the
# host, so a failure here is readable even when the VM step itself fails.
set -u

step() {
    echo "==> $*"
}

step "FreeBSD $(uname -r) on $(uname -m)"
# Switch the base ports repository to latest. FreeBSD 15 names it
# FreeBSD-ports; 14 names it FreeBSD. An override must reuse that name to
# inherit its mirror type and signature settings.
repo=FreeBSD
grep -q '^FreeBSD-ports:' /etc/pkg/FreeBSD.conf && repo=FreeBSD-ports
mkdir -p /usr/local/etc/pkg/repos
echo "$repo: { url: \"pkg+https://pkg.FreeBSD.org/\${ABI}/latest\" }" \
    > /usr/local/etc/pkg/repos/FreeBSD.conf

step "pkg update"
env ASSUME_ALWAYS_YES=yes pkg update -f || exit 10

# foot loads no primary font without one installed; dejavu is its monospace.
packages="meson ninja pkgconf python3 wayland wayland-protocols pixman \
    libxkbcommon libinput wlroots020 evdev-proto libxcb xcb-util-wm \
    xwayland xeyes xterm xclip foot tmux dejavu fcft tllist"
step "pkg install $packages"
# shellcheck disable=SC2086
if ! env ASSUME_ALWAYS_YES=yes pkg install -y $packages; then
    step "pkg search wlroots"
    pkg search -q wlroots || true
    exit 11
fi

step "session package names"
missing=
for name in $(sh scripts/hikaru-install --list-session-packages); do
    [ "$(pkg rquery %n "$name" 2>/dev/null)" = "$name" ] || missing="$missing $name"
done
if [ -n "$missing" ]; then
    echo "not in the FreeBSD repository:$missing"
    exit 17
fi

step "versions"
pkg-config --modversion wlroots-0.20 wayland-server pixman-1 xkbcommon || exit 12
cc --version | head -n 1
meson --version

step "native build and tests"
sh .github/ci/build-and-test.sh "FreeBSD native" build/freebsd \
    --buildtype=debug -Dxwayland=disabled -Dbar=enabled -Dwarning_level=3 -Dwerror=true || exit 13

step "XWayland build and tests (foot, xeyes, xterm, xclip)"
sh .github/ci/build-and-test.sh "FreeBSD XWayland" build/freebsd-xwayland \
    --buildtype=debug -Dxwayland=enabled -Dwarning_level=3 -Dwerror=true || exit 14
meson test -C build/freebsd-xwayland --list > xwayland-tests.txt
for name in 'foot application lifecycle' 'xeyes xwayland lifecycle' \
        'xterm xwayland lifecycle' 'xwayland clipboard bridge' 'manual page hikaru.1'; do
    grep -E -q "(^|:)$name\$" xwayland-tests.txt || { echo "missing test: $name"; exit 15; }
done

step "install from the checkout and start the installed compositor"
sh .github/ci/install-smoke.sh || exit 16
