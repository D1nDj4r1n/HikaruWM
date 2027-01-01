#!/bin/sh
# Runs as root in a privileged Arch container on a machine with the vkms and
# uinput modules loaded: Hikaru on a DRM device of the kernel, not headless.
# Usage: linux-drm.sh /dev/dri/cardN
#
# freebsd-seat.sh has a real login but no DRM device; here it is the other way
# round. What counts is what only the DRM backend does: it takes every output
# away when the seat goes to another console and announces new ones after.
# Hikaru is built with ASan and UBSan, because this is where outputs and
# everything on them are destroyed in a living session.
set -u

card=$1
here=$(cd "$(dirname "$0")" && pwd)
user=hikaruci
password=right1
home=/home/$user
run=/run/user/hikaruci
failures=0

step() { echo "==> $*"; }
check() {
    description=$1
    shift
    if "$@"; then
        echo "ok      $description"
    else
        echo "FAILED  $description"
        failures=$((failures + 1))
    fi
}
within() {
    tries=$(($1 * 5))
    shift
    until "$@"; do
        tries=$((tries - 1))
        [ "$tries" -gt 0 ] || return 1
        sleep 0.2
    done
}
not() { ! "$@"; }

in_session() {
    su -s /bin/sh "$user" -c "cd; export HOME=$home XDG_RUNTIME_DIR=$run WAYLAND_DISPLAY=wayland-0 \
ASAN_OPTIONS=detect_leaks=0; exec $*"
}
outputs_are() { [ "$(in_session hikaructl outputs 2>/dev/null | grep -c '^output ')" = "$1" ]; }
powered() { in_session hikaructl outputs 2>/dev/null | grep -q "powered=$1 "; }
security_has() { in_session hikaructl security 2>/dev/null | grep -q -e "$1"; }
locked() { security_has 'lock=locked locker=1 '; }
unlocked() { security_has 'lock=normal '; }
views_are() { [ "$(in_session hikaructl state 2>/dev/null | sed -n 's/.* views=\([0-9]*\) .*/\1/p')" = "$1" ]; }
console_is() { [ "$(fgconsole)" = "$1" ]; }
alive() { pgrep -u "$user" -x hikaru >/dev/null; }

# What a person would notice if it changed: mode, scale, place, workspace,
# sheet, and the focused window. The output's id does change.
screen() {
    in_session hikaructl outputs |
        sed -n 's/^output id=[0-9]* \(name=[^ ]*\) .* \([0-9]*x[0-9]* scale=[^ ]* workspace=[^ ]* logical=[^ ]* [^ ]*\) .*/\1 \2/p'
}
focus() { in_session hikaructl focus | sed -n 's/^output=[^ ]* \(workspace=[^ ]* sheet=[^ ]* view=[^ ]*\).*/\1/p'; }
same_as_before() {
    screen > /root/screen.now
    focus > /root/focus.now
    cmp -s /root/screen.now /root/screen.before && cmp -s /root/focus.now /root/focus.before && return 0
    diff /root/screen.before /root/screen.now
    diff /root/focus.before /root/focus.now
    return 1
}
same_screen() { screen | cmp -s - /root/screen.before; }

logged() { grep -q -e "$1" "$home/hikaru.log"; }
# A whole PNG among the screenshots that the Print key takes.
screenshot_saved() {
    for file in "$home/Pictures/Screenshots/"*.png; do
        [ -f "$file" ] && [ "$(tail -c 8 "$file" | head -c 4)" = IEND ] && return 0
    done
    return 1
}

# Evdev codes: 125 Super, 42 Shift, 29 Ctrl, 56 Alt, 28 Return, 61 F3, 1 Escape,
# 99 Print.
play() { for token; do echo "$token" >&3; done; }
press_console_3() { play +29 +56 +61 -61 -56 -29; }
type_password() { play "=$1" +28 -28; }

report() {
    step "hikaru.log"
    cat "$home/hikaru.log" 2>/dev/null
}

step "packages"
pacman -Syu --noconfirm --needed base-devel meson ninja pkgconf wayland wlroots0.20 pixman libxkbcommon \
    libinput wayland-protocols fcft tllist foot ttf-dejavu seatd waylock wlr-randr grim dbus kbd procps-ng \
    diffutils > pacman.log 2>&1 || { tail -40 pacman.log; exit 10; }

step "build with sanitizers and install"
{
    meson setup build/drm --prefix /usr/local --buildtype=debug -Dxwayland=disabled -Dbar=enabled \
        -Dwarning_level=3 -Dwerror=true -Db_sanitize=address,undefined -Db_lundef=false &&
        meson compile -C build/drm && meson install -C build/drm
} > drm-build.log 2>&1 || { tail -60 drm-build.log; exit 11; }
cc -Wall -Wextra -Werror -o /root/uinput-keyboard "$here/uinput-keyboard.c" || exit 12

step "the user, the keyboard, the seat, $card"
useradd -m -s /bin/sh -G video "$user" || exit 13
echo "$user:$password" | chpasswd
install -d -m 700 -o "$user" -g "$user" "$run"
mkfifo /root/keys
/root/uinput-keyboard < /root/keys > /root/keyboard.out 2>&1 &
exec 3> /root/keys
check "the test keyboard exists" within 5 grep -q ready /root/keyboard.out
sleep 1
seatd -g video > /root/seatd.log 2>&1 &
within 5 test -S /run/seatd.sock || { cat /root/seatd.log; exit 14; }

step "a session on console 2"
cat > "$home/start" <<EOF
export XDG_RUNTIME_DIR=$run LIBSEAT_BACKEND=seatd WLR_BACKENDS=drm,libinput WLR_DRM_DEVICES=$card
export WLR_RENDERER=pixman ASAN_OPTIONS=detect_leaks=0:abort_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1
exec dbus-run-session hikaru > $home/hikaru.out 2> $home/hikaru.log
EOF
chown "$user" "$home/start"
openvt -c 2 -s -- su -l "$user" -c "sh $home/start"
if ! within 20 test -S "$run/hikaru-wayland-0.sock"; then
    echo "FAILED  the session did not start"
    report
    cat /root/seatd.log
    exit 15
fi
check "one monitor is on" within 10 outputs_are 1
in_session hikaructl outputs

step "work that must still be there later"
connector=$(in_session hikaructl outputs | sed -n 's/^output .* name=\([^ ]*\) .*/\1/p')
in_session wlr-randr --output "$connector" --mode 1280x720 --scale 1.25
in_session hikaructl action workspace 2
in_session hikaructl action sheet 3
in_session foot -e sleep 900 > /root/foot1.log 2>&1 &
check "the first window opened" within 15 views_are 1
in_session foot -e sleep 900 > /root/foot2.log 2>&1 &
check "the second window opened" within 15 views_are 2
in_session hikaructl action focus-previous
sleep 1
screen > /root/screen.before
focus > /root/focus.before
cat /root/screen.before /root/focus.before
check "the mode was taken" grep -q '1280x720 scale=1.25 workspace=1 ' /root/screen.before
check "a window has the focus" grep -q 'view=[0-9]' /root/focus.before

step "who may copy the screen"
check "the installed configuration leaves it to a key" security_has ' capture=commands'
check "grim from a shell gets no copy" not in_session grim "$home/by-hand.png"
check "and leaves no picture" not test -s "$home/by-hand.png"
check "the log names the process" logged 'process [0-9]*) may not copy the screen'
in_session hikaru-screenshot > /root/screenshot.log 2>&1
check "hikaru-screenshot from a shell says why" grep -q 'press Print' /root/screenshot.log
check "and leaves no picture either" not screenshot_saved
play +99 -99
check "the Print key saves a screenshot" within 15 screenshot_saved
check "the log has that, too" logged 'process [0-9]*) copied the screen'

step "another console and back"
press_console_3
check "Ctrl+Alt+F3 shows console 3" within 5 console_is 3
check "the backend took the monitor away" within 5 outputs_are 0
check "the windows are still open" views_are 2
chvt 2
check "the monitor is back" within 5 outputs_are 1
check "as it was: mode, scale, workspace, sheet, focus" within 3 same_as_before

step "locked while another console is shown"
press_console_3
check "console 3 again" within 5 console_is 3
in_session hikaructl lock
check "the lock completes without a monitor" within 10 locked
chvt 2
check "the monitor comes back" within 5 outputs_are 1
sleep 1
check "still locked" locked
check "with the same mode and workspace" same_screen
type_password "$password"
check "the password unlocks" within 10 unlocked
check "and everything is as it was" within 3 same_as_before

# Arch has the newest waylock, FreeBSD in freebsd-seat.sh an older one.
step "a wrong password, and a locker that dies"
in_session hikaructl lock
check "locked" within 10 locked
type_password wrong1
sleep 4
check "a wrong password does not unlock" locked
old_locker=$(pgrep -o -u "$user" -x waylock)
another_locker() { locked && ! kill -0 "$old_locker" 2>/dev/null; }
pkill -9 -u "$user" -x waylock
check "the session stays locked" security_has 'lock=locked '
check "Hikaru starts another" within 10 another_locker
type_password "$password"
check "and that one unlocks" within 10 unlocked
check "and everything is as it was" within 3 same_as_before

step "back and forth, ten times"
for round in 1 2 3 4 5 6 7 8 9 10; do
    chvt 3
    sleep "0.$round"
    chvt 2
    sleep "0.$round"
done
check "the session lives" alive
check "one monitor is on" within 5 outputs_are 1
check "as it was" within 3 same_as_before

step "the monitor's power"
in_session hikaructl output-power off
check "off" within 5 powered 0
in_session hikaructl output-power on
check "on" within 5 powered 1
check "as it was" within 3 same_as_before

step "leave"
play +125 +42 +1 -1 -42 -125
check "Super+Shift+Escape ends the session" within 10 not alive
check "no sanitizer report" not grep -q 'AddressSanitizer\|runtime error' "$home/hikaru.log"
check "no invariant broken" not grep -q 'invariant failed\|infrastructure failed' "$home/hikaru.log"

report
exec 3>&-
if [ "$failures" -gt 0 ]; then
    echo "$failures checks failed"
    exit 30
fi
echo "the DRM session works"
