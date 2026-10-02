#!/bin/sh
# The installer must name the right packages and must not run them.
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
install=$root/scripts/hikaru-install
plan=$(mktemp)
trap 'rm -f "$plan"' EXIT

run_id() {
    id=$1
    shift
    HIKARU_INSTALL_ID=$id "$install" --dry-run "$@" >"$plan"
}

run_id arch
grep -q 'pacman -S --needed --noconfirm' "$plan"
grep -q 'wlroots0.20' "$plan"
grep -q 'libwlroots-dev' "$plan" && exit 1
grep -q 'No display manager' "$plan"

run_id debian
grep -q 'apt-get install -y' "$plan"
grep -q 'libwlroots-0.20-dev' "$plan"
grep -F -q ' libwlroots-dev ' "$plan" && exit 1
grep -q 'apt-get upgrade' "$plan" && exit 1

run_id void
grep -q 'xbps-install -S -y' "$plan"
grep -q 'wlroots0.20-devel' "$plan"

home=$(mktemp -d)
trap 'rm -rf "$home"; rm -f "$plan"' EXIT
run_id freebsd --user-config
HOME=$home HIKARU_INSTALL_ID=freebsd "$install" --dry-run --user-config >"$plan"
grep -q 'pkg install -y' "$plan"
grep -q 'wlroots020' "$plan"
grep -q 'evdev-proto' "$plan"
grep -q 'seatd' "$plan"
grep -q 'sysrc' "$plan" && exit 1
grep -q 'service seatd' "$plan" && exit 1
grep -q 'hikaru.freebsd.conf' "$plan"

HIKARU_INSTALL_ID=gentoo "$install" --dry-run && exit 1
"$install" --help >/dev/null
echo OK
