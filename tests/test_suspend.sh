#!/bin/sh
set -eu
helper=$1
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
mkdir -p "$root/bin"
cat > "$root/bin/hikaructl" <<'EOF'
#!/bin/sh
if [ "$1" = "lock" ]; then
    echo lock-called >> "$HIKARU_LOCK_LOG"
    exit 0
fi
if [ "$1" = "security" ]; then
    echo "lock=${HIKARU_TEST_LOCK} contents_exposed=0 capture_advertised=0"
    exit 0
fi
exit 1
EOF
cat > "$root/bin/systemctl" <<'EOF'
#!/bin/sh
printf '%s\n' "$*" > "$HIKARU_SYSTEMCTL_OUT"
exit 0
EOF
chmod 755 "$root/bin/hikaructl" "$root/bin/systemctl"
export PATH="$root/bin:$PATH"
export HIKARU_SYSTEMCTL_OUT=$root/systemctl-out
export HIKARU_LOCK_LOG=$root/lock-log

HIKARU_TEST_LOCK=normal "$helper" && exit 1
test ! -e "$root/systemctl-out"
test ! -e "$root/lock-log"

HIKARU_TEST_LOCK=locked "$helper"
test "$(cat "$root/systemctl-out")" = "suspend"
test ! -e "$root/lock-log"
