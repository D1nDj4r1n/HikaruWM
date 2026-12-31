#!/bin/sh
# Hikaru itself outlives a GPU that is reset, twice in a row, and says so. What
# becomes of its windows is in test_gpu_reset.c.
# Usage: test_gpu_session.sh HIKARU HIKARUCTL SOFTWARE_GPU_MODULE
set -eu
hikaru=$1
hikaructl=$2
module=$3
root=$(mktemp -d)
pid=
finish() {
    status=$?
    if [ -n "$pid" ]; then
        kill "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
    fi
    if [ "$status" != 0 ] && [ "$status" != 77 ]; then cat "$root/log" >&2; fi
    rm -rf "$root"
    exit "$status"
}
trap finish EXIT
fail() {
    echo "Hikaru test: $*" >&2
    exit 1
}

mkdir -p "$root/run" "$root/config/hikaru"
chmod 700 "$root/run"
echo 'autostart none' > "$root/config/hikaru/hikaru.conf"
export XDG_RUNTIME_DIR="$root/run" XDG_CONFIG_HOME="$root/config" XDG_STATE_HOME="$root/run" \
    WLR_BACKENDS=headless WLR_HEADLESS_OUTPUTS=1
unset WAYLAND_DISPLAY WAYLAND_SOCKET HIKARU_CONFIG || true
# As software_gpu_use() does. The sanitizers mind a library before theirs, and
# Mesa keeps some of its memory until the end.
env WLR_RENDERER=gles2 WLR_RENDERER_FORCE_SOFTWARE=1 LP_NUM_THREADS=0 \
    LD_PRELOAD="$module" SOFTWARE_GPU_RESET="$root/reset" \
    ASAN_OPTIONS=verify_asan_link_order=0:detect_leaks=0 \
    "$hikaru" > "$root/out" 2> "$root/log" &
pid=$!
# Not every Mesa can. CI says where it has to.
skip() {
    [ -z "${HIKARU_TEST_GPU_REQUIRED:-}" ] || fail "Mesa does not draw with OpenGL here"
    echo "skipped: Mesa does not draw with OpenGL here"
    exit 77
}
tries=100
until grep -q '^WAYLAND_DISPLAY=' "$root/out"; do
    if ! kill -0 "$pid" 2>/dev/null && grep -q 'failed creating renderer' "$root/log"; then
        pid=
        skip
    fi
    tries=$((tries - 1))
    [ "$tries" -gt 0 ] || fail "hikaru did not start"
    sleep 0.1
done
WAYLAND_DISPLAY=$(sed -n 's/^WAYLAND_DISPLAY=//p' "$root/out")
export WAYLAND_DISPLAY

sleep 0.3
if grep -q 'refused a frame' "$root/log"; then skip; fi
renderer() { "$hikaructl" renderer; }
renderer | grep -q ' drawing=gpu gpu_resets=0$' || fail "it does not draw as on a GPU"
for resets in 1 2; do
    : > "$root/reset"
    # A monitor that is turned on again needs a frame.
    "$hikaructl" output-power off > /dev/null
    "$hikaructl" output-power on > /dev/null
    tries=50
    until renderer | grep -q " failed=0 drawing=gpu gpu_resets=$resets\$"; do
        tries=$((tries - 1))
        [ "$tries" -gt 0 ] || fail "reset $resets: $(renderer | head -n 1)"
        sleep 0.1
    done
    [ ! -e "$root/reset" ] || fail "the GPU was not reset"
done
grep -q 'the GPU was reset; drawing everything again' "$root/log" || fail "the log does not tell"

kill "$pid"
wait "$pid" || fail "hikaru ended with $?"
pid=
echo "Hikaru went on after two GPU resets."
