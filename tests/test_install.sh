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

refuse() {
    if grep -E -q "$1" "$plan"; then
        echo "unexpected: $1" >&2
        exit 1
    fi
}

assert_services_stay_off() {
    refuse 'systemctl|rc-service|sysrc|service[[:space:]]+ly|sv[[:space:]]'
    refuse 'pacman -Syu'
    refuse 'apt-get upgrade'
    refuse 'apt upgrade'
}

assert_ly_off() {
    refuse 'hikaru-ly-session --desktop'
    grep -q 'Ly was left unchanged' "$plan"
    refuse 'waylandsessions'
    assert_services_stay_off
}

assert_ly_on() {
    grep -q 'hikaru-ly-session --desktop' "$plan"
    grep -q 'waylandsessions' "$plan"
    grep -q 'Restart ly from another TTY' "$plan"
    grep -q 'Ly is not started' "$plan"
    grep -q 'config is not rewritten' "$plan"
    assert_services_stay_off
}

run_id arch
grep -q 'pacman -S --needed --noconfirm' "$plan"
grep -q 'wlroots0.20' "$plan"
grep -q 'libwlroots-dev' "$plan" && exit 1
grep -q 'No display manager' "$plan"
assert_ly_off

run_id arch --ly
grep -q 'pacman -S --needed --noconfirm' "$plan"
grep -q 'wlroots0.20' "$plan"
grep -q 'libwlroots-dev' "$plan" && exit 1
assert_ly_on

run_id debian
grep -q 'apt-get install -y' "$plan"
grep -q 'libwlroots-0.20-dev' "$plan"
grep -F -q ' libwlroots-dev ' "$plan" && exit 1
grep -q 'apt-get upgrade' "$plan" && exit 1
assert_ly_off

run_id debian --ly
grep -q 'apt-get install -y' "$plan"
grep -q 'libwlroots-0.20-dev' "$plan"
grep -F -q ' libwlroots-dev ' "$plan" && exit 1
grep -q 'apt-get upgrade' "$plan" && exit 1
assert_ly_on

run_id void
grep -q 'xbps-install -S -y' "$plan"
grep -q 'wlroots0.20-devel' "$plan"
assert_ly_off

run_id void --ly
grep -q 'xbps-install -S -y' "$plan"
grep -q 'wlroots0.20-devel' "$plan"
assert_ly_on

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
assert_ly_off

HOME=$home HIKARU_INSTALL_ID=freebsd "$install" --dry-run --user-config --ly >"$plan"
grep -q 'pkg install -y' "$plan"
grep -q 'wlroots020' "$plan"
grep -q 'evdev-proto' "$plan"
grep -q 'seatd' "$plan"
grep -q 'hikaru.freebsd.conf' "$plan"
grep -q 'sysrc' "$plan" && exit 1
grep -q 'service seatd' "$plan" && exit 1
assert_ly_on

HIKARU_INSTALL_ID=gentoo "$install" --dry-run && exit 1
"$install" --help | grep -q -- '--ly'
echo OK
