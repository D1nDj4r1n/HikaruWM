#!/bin/sh
set -eu
helper=$1
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
mkdir -p "$root/bin"
cat > "$root/bin/grim" <<'EOF'
#!/bin/sh
printf '%s\n' "$1" > "$HIKARU_GRIM_OUT"
EOF
cat > "$root/bin/hikaructl" <<'EOF'
#!/bin/sh
[ "$1" = security ] && [ -n "${HIKARU_TEST_CAPTURE:-}" ] || exit 1
printf 'lock=normal locker=0 capture=%s\nOK\n' "$HIKARU_TEST_CAPTURE"
EOF
chmod 755 "$root/bin/grim" "$root/bin/hikaructl"
out=$root/grim-out
export HOME="$root" XDG_PICTURES_DIR="$root/pictures" HIKARU_GRIM_OUT="$out" PATH="$root/bin:$PATH"
unset HIKARU_CAPTURE
"$helper"
recorded=$(cat "$out")
case "$recorded" in
    "$root/pictures/Screenshots"/hikaru-*.png) ;;
    *) echo "unexpected screenshot path: $recorded" >&2; exit 1 ;;
esac
test -d "$root/pictures/Screenshots"

# Whom hikaru.conf lets copy the screen (capture). By hand the helper says so
# instead of letting grim fail; by its key it just takes the picture.
rm "$out"
HIKARU_TEST_CAPTURE=any "$helper"
test -e "$out"
rm "$out"
HIKARU_CAPTURE=1 HIKARU_TEST_CAPTURE=commands "$helper"
test -e "$out"
rm "$out"
for policy in commands off; do
    if HIKARU_TEST_CAPTURE=$policy "$helper" 2>"$root/err"; then
        echo "capture=$policy: the helper claims success" >&2
        exit 1
    fi
    grep -q 'capture in hikaru.conf' "$root/err"
    test ! -e "$out"
done
