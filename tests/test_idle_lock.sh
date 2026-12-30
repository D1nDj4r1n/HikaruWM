#!/bin/sh
# The lock does not depend on the program that asks for the password. A real
# Hikaru locks without input, at once and by itself, and starts that program;
# when it dies, crashes on each start, or hangs, the session stays locked and
# another is started.
# Usage: test_idle_lock.sh MODE HIKARU HIKARUCTL TEST_LOCK
set -eu
mode=$1
hikaru=$2
hikaructl=$3
export HIKARU_TEST_LOCK="$4"
root=$(mktemp -d)
export HIKARU_TEST_ROOT="$root"
pid=
finish() {
    status=$?
    if [ -n "$pid" ]; then
        kill "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
    fi
    if [ "$status" != 0 ]; then cat "$root/log" >&2; fi
    rm -rf "$root"
    exit "$status"
}
trap finish EXIT

mkdir -p "$root/bin" "$root/run" "$root/config/hikaru"
chmod 700 "$root/run"
mkfifo "$root/unlock"
echo works > "$root/locker"
: > "$root/starts"
# What the locker does is in $root/locker; each start leaves its pid. A byte
# in the fifo is the right password.
cat > "$root/bin/test-locker" <<'EOF'
#!/bin/sh
echo $$ >> "$HIKARU_TEST_ROOT/starts"
case $(cat "$HIKARU_TEST_ROOT/locker") in
    crashes) exit 1 ;;
    hangs) exec sleep 60 ;;
    wraps)
        "$HIKARU_TEST_LOCK" --presentation-client 9 9<> "$HIKARU_TEST_ROOT/unlock" > /dev/null 2>&1 &
        echo $! >> "$HIKARU_TEST_ROOT/starts"
        wait
        exit
        ;;
    lingers)
        "$HIKARU_TEST_LOCK" --presentation-client 9 9<> "$HIKARU_TEST_ROOT/unlock" > /dev/null 2>&1
        exec sleep 60
        ;;
esac
exec 9<> "$HIKARU_TEST_ROOT/unlock"
exec "$HIKARU_TEST_LOCK" --presentation-client 9 > /dev/null 2>&1
EOF
chmod 755 "$root/bin/test-locker"
export PATH="$root/bin:$PATH" XDG_RUNTIME_DIR="$root/run" XDG_CONFIG_HOME="$root/config" \
    WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1
unset WAYLAND_DISPLAY WAYLAND_SOCKET HIKARU_CONFIG || true

fail() {
    echo "Hikaru test: $*" >&2
    "$hikaructl" security >&2 || true
    exit 1
}
configure() { printf '%s\n' "$@" > "$root/config/hikaru/hikaru.conf"; }
start() {
    "$hikaru" > "$root/out" 2> "$root/log" &
    pid=$!
    tries=50
    until grep -q '^WAYLAND_DISPLAY=' "$root/out" 2>/dev/null; do
        tries=$((tries - 1))
        [ "$tries" -gt 0 ] || fail "hikaru did not start"
        sleep 0.1
    done
    WAYLAND_DISPLAY=$(sed -n 's/^WAYLAND_DISPLAY=//p' "$root/out")
    export WAYLAND_DISPLAY
}
session_is() { "$hikaructl" security | grep -q -e "$1"; }
# Within $1 tenths of a second.
within() {
    tries=$1
    shift
    until "$@"; do
        tries=$((tries - 1))
        [ "$tries" -gt 0 ] || return 1
        sleep 0.1
    done
}
# As within, and never unlocked meanwhile.
locked_until() {
    tries=$1
    shift
    until "$@"; do
        session_is 'lock=locked .*contents_exposed=0' || fail "the session was open for a moment"
        tries=$((tries - 1))
        [ "$tries" -gt 0 ] || return 1
        sleep 0.1
    done
}
starts() { wc -l < "$root/starts" | tr -d ' '; }
started() { [ "$(starts)" -ge "$1" ]; }
kill_locker() { kill -9 "$(tail -n 1 "$root/starts")"; }
unlock() { printf x > "$root/unlock"; }
reload() { "$hikaructl" reload > /dev/null 2>&1; }

with_a_locker='lock=locked locker=1 '
without_one='lock=locked locker=0 '

case $mode in
lifecycle)
    configure 'idle-lock 1' 'locker test-locker'
    "$hikaru" --check | grep -q 'locks after 1 s without input$' || fail "--check does not say when it locks"
    start
    session_is 'lock=normal ' || fail "it starts unlocked"
    session_is ' idle_lock=1 idle_lock_limit=10800 idle_inhibited=0$' || fail "security does not say when it locks"
    within 40 session_is "$with_a_locker" || fail "a session without input did not lock"
    grep -q 'locking (no input for [0-9]* s)' "$root/log" || fail "the log does not say why"
    [ "$(starts)" = 1 ] || fail "one locker is enough"
    unlock
    within 20 session_is 'lock=normal ' || fail "the password did not unlock"
    within 40 session_is "$with_a_locker" || fail "it did not lock again"
    configure 'idle-lock off' 'locker test-locker'
    unlock
    within 20 reload || fail "an open session refuses its configuration"
    session_is '^lock=normal .* idle_lock=0 ' || fail "a reload did not switch the idle lock off"
    sleep 1.5
    session_is 'lock=normal ' || fail "it locked although it is switched off"
    configure 'idle-lock 1' 'locker test-locker'
    reload || fail "an open session refuses its configuration"
    within 40 session_is "$with_a_locker" || fail "a reload did not switch the idle lock on"
    configure 'locker test-locker'
    unlock
    within 20 reload || fail "an open session refuses its configuration"

    # A locker dies: another takes its place, and nothing shows meanwhile.
    before=$(starts)
    "$hikaructl" lock > /dev/null
    within 20 session_is "$with_a_locker" || fail "hikaructl lock did not lock"
    kill_locker
    locked_until 30 started $((before + 2)) || fail "no other locker was started"
    locked_until 30 session_is "$with_a_locker" || fail "the other locker did not take over"
    unlock
    within 20 session_is 'lock=normal ' || fail "the other locker could not unlock"

    # It unlocks and then does not end. The next lock gets its own all the same.
    echo lingers > "$root/locker"
    "$hikaructl" lock > /dev/null
    within 20 session_is "$with_a_locker" || fail "hikaructl lock did not lock"
    old=$(tail -n 1 "$root/starts")
    unlock
    within 20 session_is 'lock=normal ' || fail "the password did not unlock"
    echo works > "$root/locker"
    "$hikaructl" lock > /dev/null
    within 5 session_is 'lock=locked ' || fail "the lock waited for its locker"
    kill -0 "$old" || fail "the test needs the old locker to run"
    locked_until 20 session_is "$with_a_locker" || fail "an old locker kept the new one away"
    kill "$old"
    unlock
    within 20 session_is 'lock=normal ' || fail "the password did not unlock"

    # It crashes at every start. The lock was there before it, and stays.
    # The starts are spaced out and go on, so a repair is enough.
    echo crashes > "$root/locker"
    before=$(starts)
    "$hikaructl" lock > /dev/null
    within 5 session_is "$without_one" || fail "the lock waited for its locker"
    locked_until 35 false || true
    tries=$(($(starts) - before))
    [ "$tries" -ge 3 ] && [ "$tries" -le 5 ] || fail "$tries starts in 3.5 s"
    echo works > "$root/locker"
    locked_until 60 session_is "$with_a_locker" || fail "the repaired locker was not started"
    unlock
    within 20 session_is 'lock=normal ' || fail "the repaired locker could not unlock"
    grep -q 'invariant failed' "$root/log" && fail "an invariant broke"
    ;;
takeover)
    # The protocol lets any program take over a locked session whose locker is
    # gone, and unlock it without a password. Only the one Hikaru started may.
    # Nor does it help to look like it, or to have its name.
    configure 'locker test-locker'
    start
    echo crashes > "$root/locker"
    "$hikaructl" lock > /dev/null
    within 5 session_is "$without_one" || fail "the lock waited for its locker"
    export HIKARU_LOCKER=1
    mkfifo "$root/foreign"
    exec 8<> "$root/foreign"
    printf x >&8
    if "$HIKARU_TEST_LOCK" --presentation-client 8 > "$root/reply" 2>&1; then
        fail "a program of the user unlocked the session"
    fi
    session_is "$without_one" || fail "a program of the user took the lock"
    grep -q 'refused the lock to a program' "$root/log" || fail "the log does not name the attempt"
    unset HIKARU_LOCKER
    # A wrapper that starts its locker as a child is the locker all the same.
    echo wraps > "$root/locker"
    "$hikaructl" lock > /dev/null
    locked_until 20 session_is "$with_a_locker" || fail "a locker behind a wrapper was refused"
    echo crashes > "$root/locker"
    kill_locker
    locked_until 20 session_is "$without_one" || fail "the locker is gone and still attached"
    # Nor by a detour: the next locker is not the attacker's choice.
    configure 'locker sh'
    if "$hikaructl" reload > "$root/reply" 2>&1; then fail "a locked session took a new configuration"; fi
    grep -q 'ERR reload-locked' "$root/reply" || fail "the reply does not say why"
    # The pauses between starts are long by now. Asking again ends the wait.
    echo works > "$root/locker"
    "$hikaructl" lock > /dev/null
    locked_until 20 session_is "$with_a_locker" || fail "the right locker was not started"
    unlock
    within 20 session_is 'lock=normal ' || fail "the right locker could not unlock"
    configure 'locker test-locker'
    reload || fail "an open session refuses its configuration"

    # From an open session any program may lock, as before. Asked to lock
    # meanwhile, Hikaru keeps the session locked when that program goes.
    mkfifo "$root/quiet"
    exec 7<> "$root/quiet"
    "$HIKARU_TEST_LOCK" --presentation-client 7 > "$root/reply" 2>&1 &
    foreign=$!
    within 20 session_is "$with_a_locker" || fail "a program could not lock an open session"
    "$hikaructl" lock > /dev/null
    kill -9 "$foreign"
    wait "$foreign" 2>/dev/null || true
    locked_until 30 session_is "$without_one" || true
    locked_until 60 session_is "$with_a_locker" || fail "Hikaru did not start its own locker"
    unlock
    within 20 session_is 'lock=normal ' || fail "it could not unlock"
    ;;
hung)
    # A locker that starts and never asks for the lock is ended after ten
    # seconds. Until then the session is locked without one.
    echo hangs > "$root/locker"
    configure 'locker test-locker'
    start
    "$hikaructl" lock > /dev/null
    within 5 session_is "$without_one" || fail "the lock waited for its locker"
    locked_until 60 false || true
    [ "$(starts)" = 1 ] || fail "a second locker was started beside a slow one"
    first=$(tail -n 1 "$root/starts")
    echo works > "$root/locker"
    locked_until 80 session_is "$with_a_locker" || fail "the hung locker was not replaced"
    kill -0 "$first" 2>/dev/null && fail "the hung locker still runs"
    unlock
    within 20 session_is 'lock=normal ' || fail "the new locker could not unlock"
    ;;
missing)
    # Nobody could unlock a session whose locker is not installed. So it does
    # not lock, and says so wherever somebody would look.
    configure 'idle-lock 1' 'locker no-such-locker'
    "$hikaru" --check > "$root/check" 2>&1
    grep -q "warning: locker program 'no-such-locker' is not installed" "$root/check" || fail "--check does not warn"
    start
    grep -q 'this session cannot lock: no-such-locker is not installed' "$root/log" || fail "the start does not warn"
    if "$hikaructl" lock > "$root/reply" 2>&1; then fail "hikaructl lock claims success"; fi
    grep -q 'ERR no-locker no-such-locker' "$root/reply" || fail "the reply does not name the program"
    sleep 1.5
    session_is 'lock=normal ' || fail "locked with nobody to unlock"
    grep -q 'not locking (no input for [0-9]* s): no-such-locker is not installed' "$root/log" ||
        fail "the log does not say why it stays open"
    # It is installed later, while the session runs.
    ln -s test-locker "$root/bin/no-such-locker"
    within 40 session_is "$with_a_locker" || fail "it did not lock once the locker was there"
    # And removed while the session is locked. Its lock holds, and then any
    # locker may take over: Hikaru has none, and nobody could unlock.
    rm "$root/bin/no-such-locker"
    kill_locker
    locked_until 20 session_is "$without_one" || fail "the locker is gone and still attached"
    if "$hikaructl" lock > "$root/reply" 2>&1; then fail "hikaructl lock claims to have a locker"; fi
    "$root/bin/test-locker" &
    locked_until 20 session_is "$with_a_locker" || fail "no locker could take over"
    unlock
    within 20 session_is 'lock=normal ' || fail "the password did not unlock"
    # hikaru-lock alone is not a locker: it only dresses waylock.
    printf '#!/bin/sh\nexit 1\n' > "$root/bin/hikaru-lock"
    chmod 755 "$root/bin/hikaru-lock"
    configure 'locker hikaru-lock'
    PATH="$root/bin" "$hikaru" --check > "$root/check" 2>&1 || true
    grep -q "warning: locker program 'waylock' is not installed" "$root/check" || fail "--check does not miss waylock"
    ;;
*) fail "unknown mode $mode" ;;
esac
echo "$mode: the session stayed locked for as long as it should."
