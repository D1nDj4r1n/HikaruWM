#!/bin/sh
# Runs inside the FreeBSD CI VM: packages, versions, then the native build.
# The workflow keeps this script's output in a file and reports it from the
# host, so a failure here is readable even when the VM step itself fails.
set -u

step() {
    echo "==> $*"
}

step "FreeBSD $(uname -r) on $(uname -m)"
mkdir -p /usr/local/etc/pkg/repos
echo 'FreeBSD: { url: "pkg+https://pkg.FreeBSD.org/${ABI}/latest" }' \
    > /usr/local/etc/pkg/repos/FreeBSD.conf

step "pkg update"
env ASSUME_ALWAYS_YES=yes pkg update -f || exit 10

packages="meson ninja pkgconf python3 wayland wayland-protocols pixman \
    libxkbcommon libinput wlroots020 evdev-proto libxcb xcb-util-wm"
step "pkg install $packages"
# shellcheck disable=SC2086
if ! env ASSUME_ALWAYS_YES=yes pkg install -y $packages; then
    step "pkg search wlroots"
    pkg search -q wlroots || true
    exit 11
fi

step "versions"
pkg-config --modversion wlroots-0.20 wayland-server pixman-1 xkbcommon || exit 12
cc --version | head -n 1
meson --version

step "native build and tests"
sh .github/ci/build-and-test.sh "FreeBSD native" build/freebsd \
    --buildtype=debug -Dxwayland=disabled -Dwarning_level=3 -Dwerror=true || exit 13
