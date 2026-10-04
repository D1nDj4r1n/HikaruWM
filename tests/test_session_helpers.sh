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
cat > "$root/bin/pgrep" <<'EOF'
#!/bin/sh
for arg in "$@"; do
    case " ${HIKARU_PGREP_MATCH:-} " in
        *" $arg "*) exit 0 ;;
    esac
done
exit 1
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
# The bar: waybar through hikaru-bar run. A stub, so a waybar installed on
# the test machine never starts, and a set bus address, so no dbus-daemon.
cat > "$root/bin/waybar" <<'EOF'
#!/bin/sh
printf '%s\n' "$*" > "${HIKARU_WAYBAR_OUT:-/dev/null}"
exit 0
EOF
cat > "$root/bin/dbus-run-session" <<'EOF'
#!/bin/sh
printf 'dbus-run-session\n' > "${HIKARU_DBUS_OUT:-/dev/null}"
[ "$1" = -- ] && shift
exec "$@"
EOF
chmod 755 "$root/bin/waylock" "$root/bin/pgrep" "$root/bin/wbg" "$root/bin/stasis" "$root/bin/uwsm" "$root/bin/mako" "$root/bin-swaybg/swaybg" \
    "$root/bin/waybar" "$root/bin/dbus-run-session"
export DBUS_SESSION_BUS_ADDRESS=unix:path=$root/no-bus
# The autostart helper finds the official wallpaper beside the hikaru on PATH.
# This stub has no share/ beside it, so an installed Hikaru cannot leak in.
printf '#!/bin/sh\nexit 0\n' > "$root/bin/hikaru"
chmod 755 "$root/bin/hikaru"
# Some cases run with only these directories on PATH; hikaru-wallpaper
# removes its pid file with rm.
ln -s "$(command -v rm)" "$root/bin/rm"

# Isolate from host/CI environment (GitHub runners may export INVOCATION_ID).
unset HIKARU_WALLPAPER HIKARU_STASIS_CONF HIKARU_MAKO_CONF HIKARU_PGREP_MATCH INVOCATION_ID
export PATH="$root/bin:$PATH"
export HOME=$root
export XDG_CONFIG_HOME=$root/config
export HIKARU_WAYLOCK_OUT=$root/waylock-out
test "$(command -v pgrep)" = "$root/bin/pgrep"
test "$(command -v waylock)" = "$root/bin/waylock"
test "$(command -v wbg)" = "$root/bin/wbg"
test "$(command -v stasis)" = "$root/bin/stasis"
test "$(command -v uwsm)" = "$root/bin/uwsm"
test "$(command -v hikaru)" = "$root/bin/hikaru"

"$lock_helper"
test "$(cat "$root/waylock-out")" = "-init-color 0x1e1e2e -input-color 0x313244 -fail-color 0xf38ba8"

export HIKARU_PGREP_MATCH="waylock"
rm -f "$root/waylock-out"
"$lock_helper"
test ! -e "$root/waylock-out"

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

# hikaru-autostart starts Hikaru's bar through hikaru-bar run.
bar_dir=$(CDPATH='' cd -- "${autostart_helper%/*}/../waybar" && pwd)
export HIKARU_WAYBAR_OUT=$root/waybar-out HIKARU_DBUS_OUT=$root/dbus-out
rm -f "$root/waybar-out" "$root/dbus-out"
"$autostart_helper" 2>/dev/null
wait_for_file "$root/waybar-out"
test "$(cat "$root/waybar-out")" = "-c ${autostart_helper%/*}/../waybar/config.jsonc -s ${autostart_helper%/*}/../waybar/style.css" ||
    test "$(cat "$root/waybar-out")" = "-c $bar_dir/config.jsonc -s $bar_dir/style.css"
test ! -e "$root/dbus-out"
# Without a session bus, waybar gets a private one.
rm -f "$root/waybar-out"
env -u DBUS_SESSION_BUS_ADDRESS "${autostart_helper%/*}/hikaru-bar" run
test "$(cat "$root/dbus-out")" = dbus-run-session
test -s "$root/waybar-out"
# Your own waybar config wins.
mkdir -p "$root/config/waybar"
printf '{}\n' > "$root/config/waybar/config.jsonc"
rm -f "$root/waybar-out"
"${autostart_helper%/*}/hikaru-bar" run
test "$(cat "$root/waybar-out")" = ""
# A running waybar is left alone.
export HIKARU_PGREP_MATCH=waybar
rm -f "$root/waybar-out"
"$autostart_helper" 2>"$root/bar-skip"
grep -q 'waybar is already running' "$root/bar-skip"
test ! -e "$root/waybar-out"
unset HIKARU_PGREP_MATCH
