#!/bin/sh
# The sockets of the jails in a real session: they come with the
# configuration, follow a reload, belong to one session at a time, and are in
# the same place again after a crash. What a client sees and draws there is in
# test_jail.c.
# Usage: test_jail_session.sh HIKARU HIKARUCTL CLIENT
set -eu
hikaru=$1
hikaructl=$2
client=$3
root=$(mktemp -d)
pids=
finish() {
    status=$?
    for pid in $pids; do kill "$pid" 2>/dev/null || true; done
    wait 2>/dev/null || true
    if [ "$status" != 0 ]; then tail -n 40 "$root"/log.* >&2; fi
    rm -rf "$root"
    exit "$status"
}
trap finish EXIT

fail() {
    echo "Hikaru test: $*" >&2
    exit 1
}

mkdir -p "$root/config/hikaru" "$root/one" "$root/two"
chmod 700 "$root/one" "$root/two"
export XDG_CONFIG_HOME="$root/config" XDG_STATE_HOME="$root/state" \
    WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1
unset WAYLAND_DISPLAY WAYLAND_SOCKET HIKARU_CONFIG || true
conf="$root/config/hikaru/hikaru.conf"
place="$root/state/hikaru/jails"

within() {
    tries=$1
    shift
    while [ "$tries" -gt 0 ]; do
        if "$@"; then return 0; fi
        tries=$((tries - 1))
        sleep 0.1
    done
    return 1
}

# start RUNTIME-DIR: a session there; its pid is in $session.
start() {
    : > "$root/$1/out"
    XDG_RUNTIME_DIR="$root/$1" "$hikaru" > "$root/$1/out" 2>> "$root/log.$1" &
    session=$!
    pids="$pids $session"
    within 50 test -s "$root/$1/out" || fail "no session in $1"
}

ctl() {
    dir=$1
    shift
    XDG_RUNTIME_DIR="$root/$dir" WAYLAND_DISPLAY="$(sed -n 's/^WAYLAND_DISPLAY=//p' "$root/$dir/out")" "$hikaructl" "$@"
}

has() {
    ctl "$1" "$2" | grep -q -- "$3"
}

# windows SOCKET: a client that opens two windows and stays.
windows() {
    rm -f "$root/ready"
    WAYLAND_DISPLAY=$1 "$client" "$root/ready" "$root/token" > /dev/null 2>> "$root/log.client" &
    window=$!
    pids="$pids $window"
    within 100 test -s "$root/ready" || fail "the client at $1 opened no windows"
}

printf 'jail browser #5f87af\n' > "$conf"
"$hikaru" --check | grep -qF "windows from jail browser have a frame in #5f87af; its socket is in $place/browser" ||
    fail "--check does not name the socket"

start one
first=$session
has one jails "^jail=browser jail_color=5f87af clients=0 views=0 socket=$place/browser/wayland-0\$" || fail "no socket"
has one security "jails=1\$" || fail "security does not count jails"
windows "$place/browser/wayland-0"
has one views "jail=browser jail_color=5f87af\$" || fail "the window is not from the jail"
has one jails "clients=1 views=2 " || fail "the jail has no client"
has one clients "jail=browser " || fail "the client is not from the jail"
if ctl one redacted views | grep -q browser; then fail "a redacted answer names the jail"; fi

# A second session leaves them alone.
start two
second=$session
has two jails "jail=browser .* socket=\$" || fail "a second session has the socket, too"
grep -q "another session has them" "$root/log.two" || fail "the second session does not say why"
kill "$second"
wait "$second" || fail "the second session failed"
test -S "$place/browser/wayland-0" || fail "the second session took the socket along"

# A reload adds and removes, and leaves windows alone.
printf 'jail bank #af875f\n' > "$conf"
ctl one reload > /dev/null
test -S "$place/bank/wayland-0" || fail "no socket after a reload"
test ! -e "$place/browser/wayland-0" || fail "the socket outlived its line"
has one views "jail=browser jail_color=e0283c\$" || fail "the window of a jail without a line is not red"
printf 'jail bank #af875f\njail browser #010203\n' > "$conf"
ctl one reload > /dev/null
has one views "jail=browser jail_color=010203\$" || fail "the window has not changed its color"
printf 'jail bank\n' > "$conf"
if ctl one reload > /dev/null 2>&1; then fail "a broken line was accepted"; fi
has one jails "jail=bank .*socket=$place/bank/wayland-0\$" || fail "a rejected reload closed a socket"
kill "$window"
wait "$window" 2>/dev/null || true

# After a crash the old socket is still there, and replaced.
printf 'jail browser #5f87af\n' > "$conf"
ctl one reload > /dev/null
kill -9 "$first"
wait "$first" 2>/dev/null || true
test -S "$place/browser/wayland-0" || fail "nothing was left to replace"
start one
windows "$place/browser/wayland-0"
has one views "jail=browser " || fail "no window after a crash"
kill "$window" "$session"
wait "$session" || fail "the session failed"
test ! -e "$place/browser/wayland-0" || fail "the socket outlived the session"
test -d "$place/browser" || fail "the directory, which a jail has mounted, is gone"
echo "Each jail had its socket, in one session at a time."
