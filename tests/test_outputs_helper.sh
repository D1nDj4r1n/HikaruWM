#!/bin/sh
# hikaru-outputs against a real headless Hikaru with two screens: the table,
# the current state as config lines, and "set" writing a checked line,
# keeping a backup, and applying it with a reload.
set -eu
# Meson passes built programs relative to the build directory.
absolute() {
    printf '%s/%s\n' "$(CDPATH='' cd -- "$(dirname -- "$1")" && pwd)" "$(basename -- "$1")"
}
runtime=$(absolute "$1")
ctl=$(absolute "$2")
helper=$(absolute "$3")

root=$(mktemp -d /tmp/hko.XXXXXX)
chmod 700 "$root"
server=
cleanup() {
    if [ -n "$server" ]; then
        kill "$server" 2>/dev/null || true
        wait "$server" 2>/dev/null || true
    fi
    rm -rf "$root"
}
trap cleanup EXIT HUP INT TERM

mkdir -p "$root/bin" "$root/run" "$root/home"
chmod 700 "$root/run"
ln -s "$runtime" "$root/bin/hikaru"
ln -s "$ctl" "$root/bin/hikaructl"
export PATH="$root/bin:$PATH"
export HOME="$root/home"
export XDG_CONFIG_HOME="$root/home/.config"
export XDG_RUNTIME_DIR="$root/run"
export HIKARU_CONFIG="$root/hikaru.conf"
export HIKARU_SYSCONFDIR="$root/no-sysconfdir"
unset WAYLAND_DISPLAY WAYLAND_SOCKET DISPLAY

printf 'layout split\n# my screens\noutput HEADLESS-1 scale 1\n' > "$HIKARU_CONFIG"
WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=2 \
    "$runtime" > "$root/out" 2> "$root/err" &
server=$!
n=0
while ! grep -q '^WAYLAND_DISPLAY=' "$root/out" 2>/dev/null; do
    n=$((n + 1))
    if [ "$n" -gt 200 ] || ! kill -0 "$server" 2>/dev/null; then
        cat "$root/err" >&2
        echo "Hikaru did not start" >&2
        exit 1
    fi
    sleep 0.05
done
WAYLAND_DISPLAY=$(sed -n 's/^WAYLAND_DISPLAY=//p' "$root/out")
export WAYLAND_DISPLAY

# hikaructl reports what the helper needs.
hikaructl outputs > "$root/ipc"
grep -q 'name=HEADLESS-1 .* refresh=[0-9]*\.[0-9][0-9][0-9] transform=normal orientation=landscape ' "$root/ipc"
hikaructl modes > "$root/modes"
grep -q '^modes output=[0-9]* name=HEADLESS-2 count=0 listed=0$' "$root/modes"

sh "$helper" > "$root/list"
grep -q '^SCREEN ' "$root/list"
grep -q '^HEADLESS-1 *yes *1280x720 .* normal *landscape ' "$root/list"
grep -q '^HEADLESS-2 *yes *1280x720 ' "$root/list"

sh "$helper" config > "$root/config"
grep -q '^output HEADLESS-1 mode 1280x720 position [0-9]*,0 scale 1 transform normal$' "$root/config"

sh "$helper" modes HEADLESS-1 > "$root/modes-1"
grep -q 'no list of modes' "$root/modes-1"
if sh "$helper" modes NOPE-1 2> "$root/err-modes"; then
    echo "an unknown screen must be refused" >&2
    exit 1
fi
grep -q 'no screen called NOPE-1' "$root/err-modes"

# Portrait, scale 2, left of HEADLESS-1: both get fixed positions from 0,0.
sh "$helper" set HEADLESS-2 portrait scale 2 left-of HEADLESS-1 2> "$root/err-set"
grep -q 'applied' "$root/err-set"
grep -qx 'output HEADLESS-2 position 0,0 scale 2 transform 90' "$HIKARU_CONFIG"
grep -qx 'output HEADLESS-1 position 360,0 scale 1' "$HIKARU_CONFIG"
test "$(grep -c '^output HEADLESS-1' "$HIKARU_CONFIG")" -eq 1
grep -qx '# my screens' "$HIKARU_CONFIG"
grep -qx 'layout split' "$HIKARU_CONFIG"
ls "$root"/hikaru.conf.hikaru-backup-* > /dev/null
hikaructl outputs > "$root/ipc"
grep -q 'name=HEADLESS-2 .* logical=0,0 360x640 .* transform=90 orientation=portrait ' "$root/ipc"
grep -q 'name=HEADLESS-1 .* logical=360,0 1280x720 ' "$root/ipc"

# Refused changes leave the file as it is.
cp "$HIKARU_CONFIG" "$root/before"
for bad in "scale 9" "mode 12x" "rotate 45" "position 1;2" "frob 1"; do
    # shellcheck disable=SC2086
    if sh "$helper" set HEADLESS-1 $bad 2>/dev/null; then
        echo "set HEADLESS-1 $bad must be refused" >&2
        exit 1
    fi
done
long=abcdefghijklmnopqrstuvwxyz0123456789
if sh "$helper" set HEADLESS-1 workspace "$long" 2> "$root/err-check"; then
    echo "a line hikaru --check rejects must not be written" >&2
    exit 1
fi
grep -q 'Hikaru rejects the change' "$root/err-check"
sh "$helper" set HEADLESS-1 rotate 180 --dry-run > "$root/dry" 2>/dev/null
grep -qx 'output HEADLESS-1 position 360,0 scale 1 transform 180' "$root/dry"
cmp -s "$HIKARU_CONFIG" "$root/before"

# The last screen that is on stays on.
sh "$helper" set HEADLESS-2 disable 2>/dev/null
hikaructl outputs | grep -q 'name=HEADLESS-2 state=[0-9]* enabled=0 '
if sh "$helper" set HEADLESS-1 disable 2> "$root/err-last"; then
    echo "disabling the last screen must be refused" >&2
    exit 1
fi
grep -q 'only screen that is on' "$root/err-last"
sh "$helper" set HEADLESS-2 enable 2>/dev/null
hikaructl outputs | grep -q 'name=HEADLESS-2 state=[0-9]* enabled=1 '

# Without a file of its own, the file Hikaru reads is copied first; without
# a running Hikaru the change waits for the next start.
mkdir -p "$root/sys/hikaru"
printf 'layout stack\n' > "$root/sys/hikaru/hikaru.conf"
(
    unset HIKARU_CONFIG
    export HIKARU_SYSCONFDIR="$root/sys"
    export WAYLAND_DISPLAY=wayland-none
    sh "$helper" set DP-9 mode 2560x1440@59.951 position 0,0 2> "$root/err-new"
)
grep -q "copied $root/sys/hikaru/hikaru.conf" "$root/err-new"
grep -q 'applies at the next start' "$root/err-new"
grep -qx 'layout stack' "$XDG_CONFIG_HOME/hikaru/hikaru.conf"
grep -qx 'output DP-9 mode 2560x1440@59.951 position 0,0' "$XDG_CONFIG_HOME/hikaru/hikaru.conf"
"$runtime" --check "$XDG_CONFIG_HOME/hikaru/hikaru.conf" > /dev/null

sh "$helper" --help | grep -q '^Usage: hikaru-outputs'
if sh "$helper" bogus 2>/dev/null; then
    exit 1
fi
