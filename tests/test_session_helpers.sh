#!/bin/sh
set -eu
lock_helper=$1
autostart_helper=$2
hypridle_conf=$3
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
exit 1
EOF
cat > "$root/bin/wbg" <<'EOF'
#!/bin/sh
printf '%s\n' "$*" > "$HIKARU_WBG_OUT"
exit 0
EOF
cat > "$root/bin/hypridle" <<'EOF'
#!/bin/sh
printf '%s\n' "$*" > "$HIKARU_HYPRIDLE_OUT"
exit 0
EOF
chmod 755 "$root/bin/waylock" "$root/bin/pgrep" "$root/bin/wbg" "$root/bin/hypridle"

export PATH="$root/bin:$PATH"
export HIKARU_WAYLOCK_OUT=$root/waylock-out
HOME=$root "$lock_helper"
test "$(cat "$root/waylock-out")" = "-init-color 0x000000 -input-color 0x202020 -fail-color 0x8b0000"

cat > "$root/bin/pgrep" <<'EOF'
#!/bin/sh
exit 0
EOF
chmod 755 "$root/bin/pgrep"
rm -f "$root/waylock-out"
HOME=$root "$lock_helper"
test ! -e "$root/waylock-out"

PATH="/nonexistent" "$lock_helper" && exit 1

export WAYLAND_DISPLAY=wayland-test
export HIKARU_WBG_OUT=$root/wbg-out
export HIKARU_HYPRIDLE_OUT=$root/hypridle-out
export XDG_CONFIG_HOME=$root/config
printf 'image\n' > "$root/config/hikaru/wallpaper"
cp "$hypridle_conf" "$root/config/hikaru/hypridle.conf"
HOME=$root "$autostart_helper"
i=0
while [ "$i" -lt 50 ]; do
    if [ -f "$root/wbg-out" ] && [ -f "$root/hypridle-out" ]; then
        break
    fi
    i=$((i + 1))
    sleep 0.02
done
test "$(cat "$root/wbg-out")" = "$root/config/hikaru/wallpaper"
test "$(cat "$root/hypridle-out")" = "-c $root/config/hikaru/hypridle.conf"

rm -f "$root/wbg-out" "$root/hypridle-out"
rm -f "$root/config/hikaru/wallpaper"
HOME=$root "$autostart_helper"
i=0
while [ "$i" -lt 50 ]; do
    if [ -f "$root/hypridle-out" ]; then
        break
    fi
    i=$((i + 1))
    sleep 0.02
done
test ! -e "$root/wbg-out"
test "$(cat "$root/hypridle-out")" = "-c $root/config/hikaru/hypridle.conf"

grep -q 'inhibit_sleep = 3' "$hypridle_conf"
grep -q "wlopm --off '*'" "$hypridle_conf"
grep -q 'systemctl suspend' "$hypridle_conf"
grep -vq swayidle "$hypridle_conf"
grep -vq swaylock "$hypridle_conf"
grep -vq hyprlock "$hypridle_conf"
grep -vq hyprctl "$hypridle_conf"
