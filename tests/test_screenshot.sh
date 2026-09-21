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
chmod 755 "$root/bin/grim"
out=$root/grim-out
HOME=$root XDG_PICTURES_DIR=$root/pictures HIKARU_GRIM_OUT=$out PATH="$root/bin:$PATH" "$helper"
recorded=$(cat "$out")
case "$recorded" in
    "$root/pictures/Screenshots"/hikaru-*.png) ;;
    *) echo "unexpected screenshot path: $recorded" >&2; exit 1 ;;
esac
test -d "$root/pictures/Screenshots"
