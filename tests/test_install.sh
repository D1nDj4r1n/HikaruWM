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

# Session programs: one list per system, each a name that system packages.
for id in arch debian void freebsd; do
    HIKARU_INSTALL_ID=$id "$install" --list-session-packages > "$plan"
    for name in foot tmux wmenu grim neovim; do
        grep -qw "$name" "$plan" || { echo "$id session list lacks $name" >&2; exit 1; }
    done
done
HIKARU_INSTALL_ID=debian "$install" --list-session-packages | grep -qw mako-notifier
HIKARU_INSTALL_ID=debian "$install" --list-session-packages | grep -qw waylock && exit 1
HIKARU_INSTALL_ID=arch "$install" --list-session-packages | grep -qw waylock
run_id arch --session
grep -q 'install the ones your repositories have of: foot tmux' "$plan"
run_id arch
grep -q 'install the ones your repositories have of' "$plan" && exit 1

# Update: pull first, then the same build, install, and config check.
HOME=$home HIKARU_INSTALL_ID=arch "$install" --dry-run --update > "$plan"
grep -q "git -C $root pull --ff-only" "$plan"
head -n 2 "$plan" | grep -q 'pull --ff-only'
grep -q 'meson install' "$plan"

# The theme is applied with the sample config, never over the user's files.
mkdir -p "$home/.config/foot"
echo '# mine' > "$home/.config/foot/foot.ini"
HOME=$home HIKARU_INSTALL_ID=arch "$install" --dry-run --user-config > "$plan"
grep -q "hikaru-theme: leaving your $home/.config/foot/foot.ini" "$plan"
grep -q "hikaru-theme: would write $home/.config/tmux/tmux.conf" "$plan"
grep -qx '# mine' "$home/.config/foot/foot.ini"
test ! -e "$home/.config/tmux"
mkdir -p "$home/.config/hikaru"
cp "$root/data/hikaru.conf" "$home/.config/hikaru/hikaru.conf"
HOME=$home HIKARU_INSTALL_ID=arch "$install" --dry-run > "$plan"
grep -q "/usr/local/bin/hikaru --check $home/.config/hikaru/hikaru.conf" "$plan"

HIKARU_INSTALL_ID=gentoo "$install" --dry-run && exit 1
"$install" --help | grep -q -- '--ly'
"$install" --help | grep -q -- '--update'
echo OK
