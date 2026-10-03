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
mkdir -p "$root/bin" "$root/config/hikaru"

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
chmod 755 "$root/bin/waylock" "$root/bin/pgrep" "$root/bin/wbg" "$root/bin/stasis" "$root/bin/uwsm" "$root/bin/mako"
# The autostart helper finds the official wallpaper beside the hikaru on PATH.
# This stub has no share/ beside it, so an installed Hikaru cannot leak in.
printf '#!/bin/sh\nexit 0\n' > "$root/bin/hikaru"
chmod 755 "$root/bin/hikaru"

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
test "$(cat "$root/waylock-out")" = "-init-color 0x000000 -input-color 0x202020 -fail-color 0x8b0000"

export HIKARU_PGREP_MATCH="waylock"
rm -f "$root/waylock-out"
"$lock_helper"
test ! -e "$root/waylock-out"

PATH="/nonexistent" "$lock_helper" && exit 1

unset HIKARU_PGREP_MATCH
export WAYLAND_DISPLAY=wayland-test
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
grep -q 'wbg is unavailable' "$root/nowbg-err"
grep -q 'mako is unavailable' "$root/nowbg-err"
test ! -e "$root/wbg-out"

export HIKARU_PGREP_MATCH="wbg stasis"
rm -f "$root/wbg-out" "$root/stasis-out"
printf 'image\n' > "$root/config/hikaru/wallpaper"
"$autostart_helper" 2>"$root/skip-err"
grep -q 'wbg is already running' "$root/skip-err"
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
