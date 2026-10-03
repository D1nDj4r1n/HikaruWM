#!/bin/sh
# Run scripts/hikaru-soak against a headless compositor: the CSV has the
# expected columns and numeric memory, CPU and descriptor values on this OS.
set -eu
hikaru=$1
# Meson passes build-relative paths; the symlink below needs an absolute one.
hikaructl=$(cd "$(dirname "$2")" && pwd)/$(basename "$2")
soak=$3
root=$(mktemp -d)
trap 'kill "$pid" 2>/dev/null || true; rm -rf "$root"' EXIT
chmod 700 "$root"
mkdir "$root/bin"
ln -s "$hikaructl" "$root/bin/hikaructl"
XDG_RUNTIME_DIR=$root XDG_CONFIG_HOME=$root HOME=$root HIKARU_SYSCONFDIR=$root \
    WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1 \
    "$hikaru" > "$root/ready" 2> "$root/log" &
pid=$!
tries=0
until grep -q '^WAYLAND_DISPLAY=' "$root/ready" 2>/dev/null; do
    tries=$((tries + 1))
    [ "$tries" -lt 100 ] || { cat "$root/log" >&2; exit 1; }
    sleep 0.1
done
display=$(sed -n 's/^WAYLAND_DISPLAY=//p' "$root/ready")
PATH="$root/bin:$PATH" XDG_RUNTIME_DIR=$root WAYLAND_DISPLAY=$display \
    sh "$soak" --interval 1 --samples 2 --pid "$pid" --output "$root/soak.csv" 2> "$root/summary"
test "$(head -n 1 "$root/soak.csv")" = \
    "time,rss_kb,cpu_s,fds,clients,surfaces,views,submitted,presented,lock,battery_mw"
test "$(wc -l < "$root/soak.csv" | tr -d ' ')" = 3
tail -n 2 "$root/soak.csv" | awk -F, '
    NF != 11 || $2 !~ /^[0-9]+$/ || $2 == 0 || $3 !~ /^[0-9.]+$/ || $4 !~ /^[0-9]+$/ || $4 == 0 ||
    $5 != "0" || $7 != "0" || $10 != "normal" { print "bad row: " $0; bad = 1 }
    END { exit bad }'
grep -q '^samples 2 over' "$root/summary"
grep -q 'no hourly rate' "$root/summary"
