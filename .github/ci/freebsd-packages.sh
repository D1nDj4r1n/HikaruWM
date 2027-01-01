#!/bin/sh
# Installs packages in a FreeBSD CI VM from the "latest" repository.
# Usage: freebsd-packages.sh PACKAGE...
set -u

# FreeBSD 15 names its ports repository FreeBSD-ports; 14 names it FreeBSD. An
# override must reuse that name to inherit its mirror type and signature
# settings.
repo=FreeBSD
grep -q '^FreeBSD-ports:' /etc/pkg/FreeBSD.conf && repo=FreeBSD-ports
mkdir -p /usr/local/etc/pkg/repos
echo "$repo: { url: \"pkg+https://pkg.FreeBSD.org/\${ABI}/latest\" }" \
    > /usr/local/etc/pkg/repos/FreeBSD.conf

echo "==> pkg update"
env ASSUME_ALWAYS_YES=yes pkg update -f || exit 10

echo "==> pkg install $*"
if ! env ASSUME_ALWAYS_YES=yes pkg install -y "$@"; then
    echo "==> pkg search wlroots"
    pkg search -q wlroots || true
    exit 11
fi
