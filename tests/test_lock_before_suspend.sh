#!/bin/sh
# hikaru-lock-before-suspend: as a user it locks this user's session, as root
# every running one, and it fails whenever a running session is not locked.
# Then the rc.d script through which FreeBSD calls it. id, su, the process
# list, and rc.subr are stand-ins, so that this runs as any user on any
# system; .github/ci/freebsd-seat.sh uses the real ones. The sockets are real.
set -eu
helper=$1
make_socket=$2
rc_script=$3
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
mkdir -p "$root/bin" "$root/run/anna" "$root/run/ben" "$root/state"

fail() {
    echo "Hikaru test: $*" >&2
    cat "$root/out" >&2
    exit 1
}

# One state file per session: absent (nobody answers) or its lock phase.
# lock-delay counts the polls until a requested lock is there.
cat > "$root/bin/hikaructl" <<'EOF'
#!/bin/sh
session=own
if [ "$1" = --socket ]; then
    session=$(basename "$(dirname "$2")")
    shift 2
fi
state=$HIKARU_TEST_STATE/$session
echo "$session $1 as ${HIKARU_TEST_AS:-nobody}" >> "$HIKARU_TEST_STATE/log"
[ -f "$state" ] || exit 1
case $1 in
    lock) if [ -f "$state.nolocker" ]; then
            echo "ERR no-locker waylock"
            exit 1
        fi
        [ ! -f "$state.dead" ] || exit 0
        [ "$(cat "$state")" = locked ] || echo locking > "$state" ;;
    security)
        phase=$(cat "$state")
        if [ "$phase" = locking ]; then
            left=$(cat "$state.delay" 2>/dev/null || echo 0)
            if [ "$left" -gt 0 ]; then echo $((left - 1)) > "$state.delay"; else echo locked > "$state"; fi
        fi
        echo "lock=$phase locker=0 contents_exposed=0" ;;
esac
EOF
cat > "$root/bin/id" <<'EOF'
#!/bin/sh
case $* in
    -u) echo "${HIKARU_TEST_UID:-1001}" ;;
    "-un 1001") echo anna ;;
    "-un 1002") echo ben ;;
    *) exit 1 ;;
esac
EOF
# su -m USER -c COMMAND: the environment stays, the shell takes one string.
cat > "$root/bin/su" <<'EOF'
#!/bin/sh
[ "$1" = -m ] && [ "$3" = -c ] || exit 90
HIKARU_TEST_AS=$2 HIKARU_TEST_UID=1001 exec sh -c "$4"
EOF
# The owner is the third column; the test cannot create other users' files.
cat > "$root/bin/ls" <<'EOF'
#!/bin/sh
for path; do :; done
case $path in */anna/*) uid=1001 ;; */ben/*) uid=1002 ;; *) uid=1003 ;; esac
echo "srw------- 1 $uid 1001 0 Jan 1 00:00 $path"
EOF
cat > "$root/bin/pgrep" <<'EOF'
#!/bin/sh
case " $* " in *" -x hikaru "*) ;; *) exit 2 ;; esac
[ -s "$HIKARU_TEST_STATE/processes" ] || exit 1
cut -d: -f1 "$HIKARU_TEST_STATE/processes"
EOF
cat > "$root/bin/ps" <<'EOF'
#!/bin/sh
for pid; do :; done
sed -n "s/^$pid://p" "$HIKARU_TEST_STATE/processes"
EOF
printf '#!/bin/sh\necho Linux\n' > "$root/bin/uname"
printf '#!/bin/sh\nexit 1\n' > "$root/bin/lsns"
chmod 755 "$root/bin/"*
export PATH="$root/bin:$PATH" HIKARU_TEST_STATE="$root/state"
export HIKARU_LOCK_SOCKETS="$root/run/*/hikaru-*.sock"
: > "$root/out"

reset() {
    rm -f "$root"/state/*
    : > "$root/state/log"
    : > "$root/state/processes"
}
as_user() { HIKARU_TEST_UID=1001 "$helper" > "$root/out" 2>&1; }
as_root() { HIKARU_TEST_UID=0 "$helper" > "$root/out" 2>&1; }

# A machine without Hikaru sleeps.
PATH=/nonexistent "$helper" 2>/dev/null || fail "a missing hikaructl must not stop a suspend"

# A user's own session.
reset
as_user || fail "no session must not stop a suspend"
echo locked > "$root/state/own"
as_user || fail "a locked session was refused"
grep -q "own lock" "$root/state/log" && fail "a locked session was asked to lock"
reset
echo normal > "$root/state/own"
echo 3 > "$root/state/own.delay"
as_user || fail "a session that locked in time was refused"
test "$(cat "$root/state/own")" = locked || fail "the session was not asked to lock"
# Another program already asked for the lock: it only has to finish.
reset
echo locking > "$root/state/own"
echo 2 > "$root/state/own.delay"
as_user || fail "a session on its way to locked was refused"
# The locker never comes.
reset
echo normal > "$root/state/own"
: > "$root/state/own.dead"
if HIKARU_LOCK_WAIT_SECONDS=0 as_user; then fail "an unlocked session passed"; fi
grep -q "did not lock" "$root/out" || fail "the reason is missing"
if HIKARU_LOCK_WAIT_SECONDS=1 as_user; then fail "an unlocked session passed"; fi

# There is none, and Hikaru says so. Then there is nothing to wait for.
reset
echo normal > "$root/state/own"
: > "$root/state/own.nolocker"
if as_user; then fail "an unlocked session passed"; fi
grep -q "waylock is not installed" "$root/out" || fail "the missing program is not named"
test "$(grep -c "own security" "$root/state/log")" -le 2 || fail "it waited for a locker that is not installed"

# Root: the sockets of two users. A plain file is no socket and is passed
# over.
reset
: > "$root/run/anna/hikaru-note.sock"
as_root || fail "a plain file was taken for a session"
rm "$root/run/anna/hikaru-note.sock"
"$make_socket" "$root/run/anna/hikaru-wayland-0.sock"
"$make_socket" "$root/run/ben/hikaru-wayland-1.sock"
as_root || fail "sockets left behind by a crash must not stop a suspend"
echo normal > "$root/state/anna"
echo 2 > "$root/state/anna.delay"
echo normal > "$root/state/ben"
printf '100:1001\n200:1002\n' > "$root/state/processes"
as_root || fail "two sessions did not lock"
test "$(cat "$root/state/anna")" = locked || fail "anna's session was not locked"
test "$(cat "$root/state/ben")" = locked || fail "ben's session was not locked"
# The control socket serves its owner alone, so each is asked as its owner.
if grep -v "^anna .* as anna$\|^ben .* as ben$" "$root/state/log" | grep .; then
    fail "a session was asked as somebody else"
fi
# One of two stays open.
echo normal > "$root/state/ben"
: > "$root/state/ben.dead"
if HIKARU_LOCK_WAIT_SECONDS=0 as_root; then fail "ben's open session passed"; fi
grep -q "ben" "$root/out" || fail "the open session is not named"
# A compositor that hangs, or keeps its socket elsewhere, has not said that
# it is locked.
rm -f "$root/state/ben" "$root/state/ben.dead"
if as_root; then fail "a compositor that does not answer passed"; fi
grep -q "200" "$root/out" || fail "the silent compositor is not named"
printf '100:1001\n' > "$root/state/processes"
as_root || fail "anna's locked session was refused"

# The rc.d script. rc.suspend sources it with the argument "suspend" and then
# approves the sleep, whatever the script returned.
sed -e "s,^\. /etc/rc\.subr\$,. $root/rc.subr," \
    -e "s,/[^ ]*/hikaru-lock-before-suspend,$root/bin/helper," \
    -e "s,/var/run/rc\.suspend\.pid,$root/rc.suspend.pid,g" "$rc_script" > "$root/hikaru_lock"
grep -q "^\. $root/rc.subr" "$root/hikaru_lock" || fail "the script no longer sources rc.subr"
grep -q "$root/bin/helper" "$root/hikaru_lock" || fail "the script no longer calls the helper"
cat > "$root/rc.subr" <<'EOF'
load_rc_config() { hikaru_lock_wait=4; }
run_rc_command() { case " $extra_commands " in *" $1 "*) eval "\$${1}_cmd" ;; esac; }
EOF
cat > "$root/bin/helper" <<'EOF'
#!/bin/sh
echo "wait=$HIKARU_LOCK_WAIT_SECONDS"
exit "$HIKARU_TEST_STATUS"
EOF
cat > "$root/bin/acpiconf" <<'EOF'
#!/bin/sh
echo "acpiconf $*" >> "$HIKARU_TEST_STATE/calls"
EOF
cat > "$root/bin/logger" <<'EOF'
#!/bin/sh
echo "logger $*" >> "$HIKARU_TEST_STATE/calls"
EOF
chmod 755 "$root/bin/helper" "$root/bin/acpiconf" "$root/bin/logger"
cat > "$root/rc.suspend" <<'EOF'
echo $$ > "$HIKARU_TEST_ROOT/rc.suspend.pid"
( set suspend; . "$HIKARU_TEST_ROOT/hikaru_lock" )
acpiconf -k 0
EOF
export HIKARU_TEST_ROOT="$root"
reset
HIKARU_TEST_STATUS=0 sh "$root/rc.suspend" > "$root/out" 2>&1 || fail "rc.suspend failed"
test "$(cat "$root/state/calls")" = "acpiconf -k 0" || fail "a locked machine must sleep"
reset
if HIKARU_TEST_STATUS=1 sh "$root/rc.suspend" > "$root/out" 2>&1; then fail "rc.suspend went on"; fi
grep -q "^logger .*not locked: wait=4" "$root/state/calls" || fail "the reason is not logged"
grep -q "^acpiconf -k 1$" "$root/state/calls" || fail "the suspend was not cancelled"
if grep -q "^acpiconf -k 0$" "$root/state/calls"; then fail "the suspend was approved"; fi
test ! -e "$root/rc.suspend.pid" || fail "a left rc.suspend.pid blocks the next suspend"
echo "hikaru-lock-before-suspend locks what runs and refuses what does not lock."
