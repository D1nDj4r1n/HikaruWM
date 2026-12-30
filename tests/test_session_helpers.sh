#!/bin/sh
set -eu
lock_helper=$1
autostart_helper=$2
stasis_conf=$3
official_wallpaper=$4
test -s "$official_wallpaper"
magic=$(od -An -t x1 -N 8 "$official_wallpaper" | tr -d ' \n')
test "$magic" = "89504e470d0a1a0a"
official_size=$(wc -c < "$official_wallpaper")
test "$official_size" -gt 1000000
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
mkdir -p "$root/bin" "$root/bin-swaybg" "$root/config/hikaru" "$root/run"

wait_for_file() {
    path=$1
    n=0
    while [ "$n" -lt 100 ]; do
        if [ -f "$path" ]; then
            return 0
        fi
        n=$((n + 1))
        sleep 0.02
    done
    echo "timeout waiting for $path" >&2
    return 1
}

cat > "$root/bin/waylock" <<'EOF'
#!/bin/sh
printf '%s\n' "$*" > "$HIKARU_WAYLOCK_OUT"
exit 0
EOF
# HIKARU_PGREP_MATCH names programs this user runs here. HIKARU_PGREP_FOREIGN
# names processes of another user, a jail, or a container: a search by name
# alone finds them, a search for this user's (-u) does not.
cat > "$root/bin/pgrep" <<'EOF'
#!/bin/sh
[ -z "${HIKARU_PGREP_LOG:-}" ] || printf '%s\n' "$*" >> "$HIKARU_PGREP_LOG"
if [ "$1" = --help ]; then
    printf '%s\n' "${HIKARU_PGREP_HELP:-}"
    exit 0
fi
mine=0
for arg in "$@"; do
    [ "$arg" != -u ] || mine=1
    case " ${HIKARU_PGREP_MATCH:-} " in
        *" $arg "*) exit 0 ;;
    esac
    case " ${HIKARU_PGREP_FOREIGN:-} " in
        *" $arg "*) [ "$mine" = 1 ] || exit 0 ;;
    esac
done
exit 1
EOF
# The compositor's own word on the lock. Without one there is no session to ask.
cat > "$root/bin/hikaructl" <<'EOF'
#!/bin/sh
if [ "$1" = lock ]; then
    echo asked >> "$HIKARU_LOCK_LOG"
    exit 0
fi
[ "$1" = security ] && [ -n "${HIKARU_TEST_SECURITY:-}" ] || exit 1
printf '%s\nOK\n' "$HIKARU_TEST_SECURITY"
EOF
cat > "$root/bin/wbg" <<'EOF'
#!/bin/sh
printf '%s\n' "$*" > "$HIKARU_WBG_OUT"
exit 0
EOF
cat > "$root/bin/stasis" <<'EOF'
#!/bin/sh
printf '%s\n' "$*" > "$HIKARU_STASIS_OUT"
exit 0
EOF
cat > "$root/bin/uwsm" <<'EOF'
#!/bin/sh
printf '%s\n' "$*" > "$HIKARU_UWSM_OUT"
exit 0
EOF
cat > "$root/bin/mako" <<'EOF'
#!/bin/sh
printf '%s\n' "$*" > "$HIKARU_MAKO_OUT"
exit 0
EOF
cat > "$root/bin-swaybg/swaybg" <<'EOF'
#!/bin/sh
printf '%s\n' "$*" > "$HIKARU_SWAYBG_OUT"
exit 0
EOF
# The bar: a stub hikaru-bar, so one installed on the test machine never
# starts.
# Written whole and renamed, so the test never reads a half-written file.
cat > "$root/bin/hikaru-bar" <<'EOF'
#!/bin/sh
[ -n "${HIKARU_BAR_OUT:-}" ] || exit 0
printf 'started %s\n' "$*" > "$HIKARU_BAR_OUT.tmp"
mv "$HIKARU_BAR_OUT.tmp" "$HIKARU_BAR_OUT"
exit 0
EOF
chmod 755 "$root/bin/waylock" "$root/bin/pgrep" "$root/bin/wbg" "$root/bin/stasis" "$root/bin/uwsm" "$root/bin/mako" "$root/bin-swaybg/swaybg" \
    "$root/bin/hikaru-bar" "$root/bin/hikaructl"
# The autostart helper finds the official wallpaper beside the hikaru on PATH.
# This stub has no share/ beside it, so an installed Hikaru cannot leak in.
printf '#!/bin/sh\nexit 0\n' > "$root/bin/hikaru"
chmod 755 "$root/bin/hikaru"
# Some cases run with only these directories on PATH; hikaru-wallpaper
# removes its pid file with rm.
ln -s "$(command -v rm)" "$root/bin/rm"

# Isolate from host/CI environment (GitHub runners may export INVOCATION_ID).
unset HIKARU_WALLPAPER HIKARU_STASIS_CONF HIKARU_MAKO_CONF HIKARU_PGREP_MATCH INVOCATION_ID
unset HIKARU_PGREP_FOREIGN HIKARU_PGREP_LOG HIKARU_PGREP_HELP HIKARU_TEST_SECURITY
export PATH="$root/bin:$PATH"
export HOME=$root
export XDG_CONFIG_HOME=$root/config
export HIKARU_WAYLOCK_OUT=$root/waylock-out
export HIKARU_LOCK_LOG=$root/lock-log
unset WAYLAND_SOCKET
test "$(command -v pgrep)" = "$root/bin/pgrep"
test "$(command -v waylock)" = "$root/bin/waylock"
test "$(command -v wbg)" = "$root/bin/wbg"
test "$(command -v stasis)" = "$root/bin/stasis"
test "$(command -v uwsm)" = "$root/bin/uwsm"
test "$(command -v hikaru)" = "$root/bin/hikaru"

"$lock_helper"
test "$(cat "$root/waylock-out")" = "-init-color 0x0b0b0c -input-color 0x2c2c30 -fail-color 0xe0283c"

# A process called waylock says nothing about this session: another user, a
# jail, or a container may run one. The locker must start all the same.
export HIKARU_PGREP_MATCH="waylock"
rm -f "$root/waylock-out"
"$lock_helper"
test -e "$root/waylock-out"
unset HIKARU_PGREP_MATCH

# The compositor says whether this session has a locker. One that has is left
# alone. A locked session without one accepts only the locker that Hikaru
# starts, which finds its connection in WAYLAND_SOCKET; any other start asks
# Hikaru for it.
rm -f "$root/waylock-out"
HIKARU_TEST_SECURITY='lock=locked locker=1 contents_exposed=0' "$lock_helper" 2>"$root/lock-skip"
grep -q 'this session already has a locker' "$root/lock-skip"
test ! -e "$root/waylock-out"
for phase in locking locked; do
    rm -f "$root/lock-log"
    HIKARU_TEST_SECURITY="lock=$phase locker=0 contents_exposed=0" "$lock_helper"
    test ! -e "$root/waylock-out"
    test "$(cat "$root/lock-log")" = asked
    rm -f "$root/lock-log"
    WAYLAND_SOCKET=3 HIKARU_TEST_SECURITY="lock=$phase locker=0 contents_exposed=0" "$lock_helper"
    test ! -e "$root/lock-log"
    rm "$root/waylock-out"
done
HIKARU_TEST_SECURITY='lock=normal locker=0 contents_exposed=1' "$lock_helper"
test -e "$root/waylock-out"

PATH="/nonexistent" "$lock_helper" && exit 1

unset HIKARU_PGREP_MATCH
export WAYLAND_DISPLAY=wayland-test
export XDG_RUNTIME_DIR=$root/run
export HIKARU_WALLPAPER_WAIT=0
export HIKARU_SWAYBG_OUT=$root/swaybg-out
export HIKARU_WBG_OUT=$root/wbg-out
export HIKARU_STASIS_OUT=$root/stasis-out
export HIKARU_UWSM_OUT=$root/uwsm-out
export HIKARU_MAKO_OUT=$root/mako-out
printf 'image\n' > "$root/config/hikaru/wallpaper"
cp "$stasis_conf" "$root/config/hikaru/stasis.rune"
INVOCATION_ID=test-session "$autostart_helper"
wait_for_file "$root/wbg-out"
wait_for_file "$root/stasis-out"
wait_for_file "$root/uwsm-out"
test "$(cat "$root/wbg-out")" = "$root/config/hikaru/wallpaper"
test "$(cat "$root/stasis-out")" = "-c $root/config/hikaru/stasis.rune"
test "$(cat "$root/uwsm-out")" = "finalize WAYLAND_DISPLAY XDG_CURRENT_DESKTOP XDG_SESSION_TYPE XCURSOR_THEME XCURSOR_SIZE"

rm -f "$root/wbg-out" "$root/stasis-out" "$root/uwsm-out"
rm -f "$root/config/hikaru/wallpaper"
"$autostart_helper"
wait_for_file "$root/stasis-out"
test ! -e "$root/wbg-out"
test "$(cat "$root/stasis-out")" = "-c $root/config/hikaru/stasis.rune"

printf 'override\n' > "$root/override.png"
printf 'user\n' > "$root/config/hikaru/wallpaper"
rm -f "$root/wbg-out"
export HIKARU_WALLPAPER=$root/override.png
"$autostart_helper"
wait_for_file "$root/wbg-out"
test "$(cat "$root/wbg-out")" = "$root/override.png"

export HIKARU_WALLPAPER=$root/missing.png
rm -f "$root/wbg-out"
"$autostart_helper"
wait_for_file "$root/wbg-out"
test "$(cat "$root/wbg-out")" = "$root/config/hikaru/wallpaper"
unset HIKARU_WALLPAPER

rm -f "$root/config/hikaru/wallpaper" "$root/wbg-out"
printf 'official\n' > "$root/official.png"
export HIKARU_INSTALLED_WALLPAPER=$root/official.png
"$autostart_helper"
wait_for_file "$root/wbg-out"
test "$(cat "$root/wbg-out")" = "$root/official.png"
rm -f "$root/official.png" "$root/wbg-out"
"$autostart_helper"
test ! -e "$root/wbg-out"
unset HIKARU_INSTALLED_WALLPAPER

mkdir -p "$root/prefix/bin" "$root/prefix/share/hikaru/wallpapers"
printf '#!/bin/sh\nexit 0\n' > "$root/prefix/bin/hikaru"
chmod 755 "$root/prefix/bin/hikaru"
printf 'official-beside\n' > "$root/prefix/share/hikaru/wallpapers/hikaru-main.png"
rm -f "$root/config/hikaru/wallpaper" "$root/wbg-out"
PATH="$root/prefix/bin:$root/bin" "$autostart_helper"
wait_for_file "$root/wbg-out"
test "$(cat "$root/wbg-out")" = "$root/prefix/share/hikaru/wallpapers/hikaru-main.png"

mkdir -p "$root/bin-nowbg"
for tool in pgrep stasis uwsm waylock; do
    ln -s "$root/bin/$tool" "$root/bin-nowbg/$tool"
done
printf 'image\n' > "$root/config/hikaru/wallpaper"
rm -f "$root/wbg-out"
PATH="$root/bin-nowbg" "$autostart_helper" 2>"$root/nowbg-err"
grep -q 'neither wbg nor swaybg is installed' "$root/nowbg-err"
grep -q 'Run hikaru-wallpaper to see why' "$root/nowbg-err"
grep -q 'mako is unavailable' "$root/nowbg-err"
# Without stasis an idle session stays open, unless Hikaru locks it itself.
rm "$root/bin-nowbg/stasis"
ln -s "$root/bin/hikaructl" "$root/bin-nowbg/hikaructl"
HIKARU_TEST_SECURITY='lock=normal locker=0 idle_lock=0 idle_lock_limit=10800 idle_inhibited=0' \
    PATH="$root/bin-nowbg" "$autostart_helper" 2>"$root/idle-err"
grep -q 'nothing locks an idle session.*idle-lock' "$root/idle-err"
HIKARU_TEST_SECURITY='lock=normal locker=0 idle_lock=300 idle_lock_limit=10800 idle_inhibited=0' \
    PATH="$root/bin-nowbg" "$autostart_helper" 2>"$root/idle-err"
if grep -q 'nothing locks an idle session' "$root/idle-err"; then
    echo "Hikaru locks an idle session, and the autostart denies it" >&2
    exit 1
fi
grep -q 'stasis is unavailable' "$root/idle-err"
ln -s "$root/bin/stasis" "$root/bin-nowbg/stasis"
rm "$root/bin-nowbg/hikaructl"
test ! -e "$root/wbg-out"

# Without wbg, swaybg shows the same image, filling the screen.
ln -s "$root/bin-swaybg/swaybg" "$root/bin-nowbg/swaybg"
ln -s "$root/bin/rm" "$root/bin-nowbg/rm"
rm -f "$root/swaybg-out"
PATH="$root/bin-nowbg" "$autostart_helper" 2>"$root/swaybg-err"
wait_for_file "$root/swaybg-out"
test "$(cat "$root/swaybg-out")" = "-m fill -i $root/config/hikaru/wallpaper"
test ! -e "$root/wbg-out"

export HIKARU_PGREP_MATCH="wbg stasis"
rm -f "$root/wbg-out" "$root/stasis-out"
printf 'image\n' > "$root/config/hikaru/wallpaper"
"$autostart_helper" 2>"$root/skip-err"
grep -q 'a wallpaper program is already running' "$root/skip-err"
grep -q 'stasis is already running' "$root/skip-err"
test ! -e "$root/wbg-out"
test ! -e "$root/stasis-out"

# The same names run by another user, in a jail, or in a container keep
# nothing from starting: above all not stasis, which locks an idle session.
unset HIKARU_PGREP_MATCH
export HIKARU_PGREP_FOREIGN="wbg stasis mako"
rm -f "$root/wbg-out" "$root/stasis-out" "$root/mako-out"
"$autostart_helper" 2>"$root/foreign-err"
wait_for_file "$root/wbg-out"
wait_for_file "$root/stasis-out"
wait_for_file "$root/mako-out"
if grep -q 'already running' "$root/foreign-err"; then
    echo "a foreign process was taken for this session's" >&2
    exit 1
fi
unset HIKARU_PGREP_FOREIGN

# How "this user's, here" is asked: not jailed on a FreeBSD host, the same pid
# namespace on Linux. With stubs, so each system checks both.
mkdir -p "$root/bin-os"
cat > "$root/bin-os/uname" <<'EOF'
#!/bin/sh
echo "$HIKARU_TEST_OS"
EOF
cat > "$root/bin-os/sysctl" <<'EOF'
#!/bin/sh
echo "$HIKARU_TEST_JAILED"
EOF
chmod 755 "$root/bin-os/uname" "$root/bin-os/sysctl"
uid=$(id -u)
expect_pgrep() {
    rm -f "$root/pgrep-log"
    HIKARU_TEST_OS=$1 HIKARU_TEST_JAILED=$2 HIKARU_PGREP_HELP=$3 HIKARU_PGREP_LOG=$root/pgrep-log \
        PATH="$root/bin-os:$PATH" "$autostart_helper" 2>/dev/null
    if ! grep -E -q -e "$4" "$root/pgrep-log"; then
        echo "on $1 (jailed=$2) pgrep was asked:" >&2
        cat "$root/pgrep-log" >&2
        exit 1
    fi
}
expect_pgrep FreeBSD 0 '' "^-j none -u $uid -x stasis\$"
expect_pgrep FreeBSD 1 '' "^-u $uid -x stasis\$"
expect_pgrep Linux 0 ' --nslist <ns,...>' "^--ns [0-9]+ --nslist pid -u $uid -x stasis\$"
expect_pgrep Linux 0 'a pgrep without namespaces' "^-u $uid -x stasis\$"

grep -q 'timeout 300' "$stasis_conf"
grep -q 'timeout 1200' "$stasis_conf"
grep -q 'command "hikaru-lock"' "$stasis_conf"
grep -q 'command "hikaru-suspend"' "$stasis_conf"
grep -q "wlopm --off '*'" "$stasis_conf"
grep -q 'prepare_sleep_command None' "$stasis_conf"
grep -vq 'prepare_sleep_command "hikaru-lock"' "$stasis_conf"
grep -q 'inhibit_apps \[ \]' "$stasis_conf"
grep -vq swayidle "$stasis_conf"
grep -vq swaylock "$stasis_conf"
grep -vq hypridle "$stasis_conf"
grep -vq hyprlock "$stasis_conf"
grep -vq hyprctl "$stasis_conf"
grep -vq lid_close_action "$stasis_conf"

desktop_conf=$(dirname "$stasis_conf")/stasis.desktop.rune
test -f "$desktop_conf"
grep -q 'timeout 300' "$desktop_conf"
grep -q 'command "hikaru-lock"' "$desktop_conf"
grep -q "wlopm --off '*'" "$desktop_conf"
grep -q 'prepare_sleep_command None' "$desktop_conf"
grep -vq 'hikaru-suspend' "$desktop_conf"
grep -vq 'timeout 1200' "$desktop_conf"

rm -f "$root/mako-out"
printf 'installed\n' > "$root/mako-config"
export HIKARU_MAKO_CONF=$root/mako-config
"$autostart_helper"
wait_for_file "$root/mako-out"
test "$(cat "$root/mako-out")" = "-c $root/mako-config"

unset HIKARU_MAKO_CONF
mkdir -p "$root/config/mako"
printf 'user\n' > "$root/config/mako/config"
rm -f "$root/mako-out"
"$autostart_helper"
wait_for_file "$root/mako-out"
test "$(cat "$root/mako-out")" = "-c $root/config/mako/config"

export HIKARU_PGREP_MATCH="mako"
rm -f "$root/mako-out"
"$autostart_helper" 2>"$root/mako-skip"
grep -q 'mako is already running' "$root/mako-skip"
test ! -e "$root/mako-out"
unset HIKARU_PGREP_MATCH

# hikaru-wallpaper itself: status, a new image, and a program that dies.
wallpaper_helper=${autostart_helper%/*}/hikaru-wallpaper
printf 'image\n' > "$root/config/hikaru/wallpaper"
"$wallpaper_helper" --stop 2>/dev/null
test ! -e "$root/run/hikaru-wallpaper-wayland-test.pid"
"$wallpaper_helper" --status > "$root/wp-status"
grep -qx "image: $root/config/hikaru/wallpaper" "$root/wp-status"
grep -qx 'program: wbg' "$root/wp-status"
grep -qx 'running: no' "$root/wp-status"

printf 'new\n' > "$root/new.png"
rm -f "$root/wbg-out"
"$wallpaper_helper" "$root/new.png" 2>"$root/wp-new"
wait_for_file "$root/wbg-out"
test "$(cat "$root/wbg-out")" = "$root/config/hikaru/wallpaper"
test "$(cat "$root/config/hikaru/wallpaper")" = new
grep -q 'wbg shows' "$root/wp-new"

mkdir -p "$root/bin-dying"
cat > "$root/bin-dying/wbg" <<'STUB'
#!/bin/sh
echo "cannot open the image" >&2
exit 1
STUB
chmod 755 "$root/bin-dying/wbg"
if PATH="$root/bin-dying:$PATH" HIKARU_WALLPAPER_WAIT=1 "$wallpaper_helper" 2>"$root/wp-dying"; then
    echo "a wallpaper program that exits at once must be reported" >&2
    exit 1
fi
grep -q 'wbg stopped at once' "$root/wp-dying"
grep -q 'cannot open the image' "$root/wp-dying"
test ! -e "$root/run/hikaru-wallpaper-wayland-test.pid"

"$wallpaper_helper" --bogus 2>/dev/null && exit 1
"$wallpaper_helper" "$root/missing.png" 2>/dev/null && exit 1
"$wallpaper_helper" --help | grep -q 'Usage: hikaru-wallpaper'

# hikaru-autostart starts hikaru-bar, without arguments.
export HIKARU_BAR_OUT=$root/bar-out
rm -f "$root/bar-out"
"$autostart_helper" 2>/dev/null
wait_for_file "$root/bar-out"
test "$(cat "$root/bar-out")" = "started "
# A running bar is left alone.
export HIKARU_PGREP_MATCH=hikaru-bar
rm -f "$root/bar-out"
"$autostart_helper" 2>"$root/bar-skip"
grep -q 'hikaru-bar is already running' "$root/bar-skip"
test ! -e "$root/bar-out"
unset HIKARU_PGREP_MATCH
