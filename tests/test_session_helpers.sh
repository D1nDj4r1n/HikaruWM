#!/bin/sh
set -eu
lock_helper=$1
autostart_helper=$2
stasis_conf=$3
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
mkdir -p "$root/bin" "$root/config/hikaru"

cat > "$root/bin/waylock" <<'EOF'
#!/bin/sh
printf '%s\n' "$*" > "$HIKARU_WAYLOCK_OUT"
exit 0
EOF
cat > "$root/bin/pgrep" <<'EOF'
#!/bin/sh
name=$1
if [ "$1" = "-x" ]; then
    name=$2
fi
case " ${HIKARU_PGREP_MATCH:-} " in
    *" $name "*) exit 0 ;;
esac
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
chmod 755 "$root/bin/waylock" "$root/bin/pgrep" "$root/bin/wbg" "$root/bin/stasis" "$root/bin/uwsm"

export PATH="$root/bin:$PATH"
export HIKARU_WAYLOCK_OUT=$root/waylock-out
unset HIKARU_PGREP_MATCH
HOME=$root "$lock_helper"
test "$(cat "$root/waylock-out")" = "-init-color 0x000000 -input-color 0x202020 -fail-color 0x8b0000"

export HIKARU_PGREP_MATCH="waylock"
rm -f "$root/waylock-out"
HOME=$root "$lock_helper"
test ! -e "$root/waylock-out"

PATH="/nonexistent" "$lock_helper" && exit 1

unset HIKARU_PGREP_MATCH
export WAYLAND_DISPLAY=wayland-test
export HIKARU_WBG_OUT=$root/wbg-out
export HIKARU_STASIS_OUT=$root/stasis-out
export HIKARU_UWSM_OUT=$root/uwsm-out
export XDG_CONFIG_HOME=$root/config
printf 'image\n' > "$root/config/hikaru/wallpaper"
cp "$stasis_conf" "$root/config/hikaru/stasis.rune"
INVOCATION_ID=test-session HOME=$root "$autostart_helper"
i=0
while [ "$i" -lt 50 ]; do
    if [ -f "$root/wbg-out" ] && [ -f "$root/stasis-out" ]; then
        break
    fi
    i=$((i + 1))
    sleep 0.02
done
test "$(cat "$root/wbg-out")" = "$root/config/hikaru/wallpaper"
test "$(cat "$root/stasis-out")" = "-c $root/config/hikaru/stasis.rune"
test "$(cat "$root/uwsm-out")" = "finalize WAYLAND_DISPLAY XDG_CURRENT_DESKTOP XDG_SESSION_TYPE XCURSOR_THEME XCURSOR_SIZE"

rm -f "$root/wbg-out" "$root/stasis-out" "$root/uwsm-out"
rm -f "$root/config/hikaru/wallpaper"
HOME=$root "$autostart_helper"
i=0
while [ "$i" -lt 50 ]; do
    if [ -f "$root/stasis-out" ]; then
        break
    fi
    i=$((i + 1))
    sleep 0.02
done
test ! -e "$root/wbg-out"
test "$(cat "$root/stasis-out")" = "-c $root/config/hikaru/stasis.rune"

export HIKARU_PGREP_MATCH="wbg stasis"
rm -f "$root/wbg-out" "$root/stasis-out"
printf 'image\n' > "$root/config/hikaru/wallpaper"
HOME=$root "$autostart_helper"
sleep 0.05
test ! -e "$root/wbg-out"
test ! -e "$root/stasis-out"

grep -q 'timeout 300' "$stasis_conf"
grep -q 'timeout 1200' "$stasis_conf"
grep -q 'command "hikaru-lock"' "$stasis_conf"
grep -q 'command "hikaru-suspend"' "$stasis_conf"
grep -q "wlopm --off '*'" "$stasis_conf"
grep -q 'prepare_sleep_command "hikaru-lock"' "$stasis_conf"
grep -q 'inhibit_apps \[ \]' "$stasis_conf"
grep -vq swayidle "$stasis_conf"
grep -vq swaylock "$stasis_conf"
grep -vq hypridle "$stasis_conf"
grep -vq hyprlock "$stasis_conf"
grep -vq hyprctl "$stasis_conf"
grep -vq lid_close_action "$stasis_conf"
