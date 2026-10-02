#!/bin/sh
# Placement of hikaru.desktop into a directory Ly scans as a Wayland session.
# Ly itself is not started.
set -eu

helper=$1
desktop=$2
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT

grep -F -x -q '# hikaru-ly-session' "$desktop"
grep -F -x -q 'Name=Hikaru' "$desktop"
grep -F -x -q 'Exec=hikaru' "$desktop"
grep -F -x -q 'Type=Application' "$desktop"
grep -F -x -q 'DesktopNames=Hikaru' "$desktop"
if grep -F -q 'TryExec=' "$desktop"; then
    echo "TryExec would hide the entry when Ly's PATH misses the binary" >&2
    exit 1
fi
if grep -E -q 'systemctl|rc-service|sysrc|service[[:space:]]+ly' "$helper"; then
    echo "helper invokes a service manager" >&2
    exit 1
fi

"$helper" --help >/dev/null
if "$helper" --no-such-flag >/dev/null 2>&1; then
    echo "unknown flag should fail" >&2
    exit 1
fi

mkdir -p "$root/sessions" "$root/other"
cat > "$root/ly.lua" <<EOF
-- waylandsessions = "$root/other"
-- e.g. \$PREFIX_DIRECTORY/share/wayland-sessions
waylandsessions = "$root/sessions",
EOF
out=$("$helper" --desktop "$desktop" --config "$root/ly.lua")
printf '%s\n' "$out" | grep -F -x "dest=$root/sessions" >/dev/null
printf '%s\n' "$out" | grep -F -x "action=installed" >/dev/null
printf '%s\n' "$out" | grep -F -x "config=config" >/dev/null
cmp -s "$desktop" "$root/sessions/hikaru.desktop"
test ! -e "$root/other/hikaru.desktop"

out=$("$helper" --desktop "$desktop" --config "$root/ly.lua")
printf '%s\n' "$out" | grep -F -x "action=present" >/dev/null
printf '%s\n' "$out" | grep -F -x "dest=$root/sessions" >/dev/null
out=$("$helper" --desktop "$desktop" --config "$root/ly.lua" --dry-run)
printf '%s\n' "$out" | grep -F -x "action=present" >/dev/null
cmp -s "$desktop" "$root/sessions/hikaru.desktop"

mkdir -p "$root/second"
rm -rf "$root/sessions"
mkdir -p "$root/sessions"
cp "$desktop" "$root/second/hikaru.desktop"
cat > "$root/colon.lua" <<EOF
waylandsessions = "$root/sessions:$root/second"
EOF
out=$("$helper" --desktop "$desktop" --config "$root/colon.lua")
printf '%s\n' "$out" | grep -F -x "action=present" >/dev/null
printf '%s\n' "$out" | grep -F -x "dest=$root/second" >/dev/null
test ! -e "$root/sessions/hikaru.desktop"

mkdir -p "$root/ini-dest"
cat > "$root/ly.ini" <<EOF
# waylandsessions = $root/other
waylandsessions = $root/ini-dest
EOF
out=$("$helper" --desktop "$desktop" --config "$root/ly.ini")
printf '%s\n' "$out" | grep -F -x "action=installed" >/dev/null
cmp -s "$desktop" "$root/ini-dest/hikaru.desktop"

mkdir -p "$root/prefix"
cat > "$root/token.lua" <<EOF
waylandsessions = "\$PREFIX_DIRECTORY/share/wayland-sessions",
EOF
out=$("$helper" --desktop "$desktop" --config "$root/token.lua" --prefix "$root/prefix")
printf '%s\n' "$out" | grep -F -x "dest=$root/prefix/share/wayland-sessions" >/dev/null
cmp -s "$desktop" "$root/prefix/share/wayland-sessions/hikaru.desktop"

cat > "$root/nil.lua" <<EOF
waylandsessions = nil,
EOF
if "$helper" --desktop "$desktop" --config "$root/nil.lua" >/dev/null 2>&1; then
    echo "null waylandsessions should fail" >&2
    exit 1
fi

cat > "$root/missing.lua" <<EOF
animation = "none",
EOF
if "$helper" --desktop "$desktop" --config "$root/missing.lua" >/dev/null 2>&1; then
    echo "missing key should fail" >&2
    exit 1
fi

mkdir -p "$root/foreign"
printf '%s\n' '[Desktop Entry]' 'Name=Other' > "$root/foreign/hikaru.desktop"
cp "$root/foreign/hikaru.desktop" "$root/foreign/before"
cat > "$root/foreign.lua" <<EOF
waylandsessions = "$root/foreign"
EOF
if "$helper" --desktop "$desktop" --config "$root/foreign.lua" >/dev/null 2>&1; then
    echo "foreign desktop should be kept" >&2
    exit 1
fi
cmp -s "$root/foreign/before" "$root/foreign/hikaru.desktop"

mkdir -p "$root/owned"
printf '%s\n' '# hikaru-ly-session' 'Name=Old' > "$root/owned/hikaru.desktop"
cat > "$root/owned.lua" <<EOF
waylandsessions = "$root/owned",
EOF
out=$("$helper" --desktop "$desktop" --config "$root/owned.lua")
printf '%s\n' "$out" | grep -F -x "action=updated" >/dev/null
cmp -s "$desktop" "$root/owned/hikaru.desktop"

mkdir -p "$root/dry-dest"
cat > "$root/dry.lua" <<EOF
waylandsessions = "$root/dry-dest"
EOF
out=$("$helper" --desktop "$desktop" --config "$root/dry.lua" --dry-run)
printf '%s\n' "$out" | grep -F -x "action=dry-run" >/dev/null
printf '%s\n' "$out" | grep -F -x "dest=$root/dry-dest" >/dev/null
test ! -e "$root/dry-dest/hikaru.desktop"

out=$("$helper" --desktop "$desktop" --config "$root/nil.lua" --dest "$root/dry-dest")
printf '%s\n' "$out" | grep -F -x "action=installed" >/dev/null
printf '%s\n' "$out" | grep -F -x "config=dest" >/dev/null
cmp -s "$desktop" "$root/dry-dest/hikaru.desktop"

mkdir -p "$root/quoted"
cat > "$root/quoted.lua" <<EOF
waylandsessions = '$root/quoted',
EOF
out=$("$helper" --desktop "$desktop" --config "$root/quoted.lua")
printf '%s\n' "$out" | grep -F -x "dest=$root/quoted" >/dev/null
cmp -s "$desktop" "$root/quoted/hikaru.desktop"

if "$helper" --desktop "$root/missing-desktop" --dest "$root/dry-dest" >/dev/null 2>&1; then
    echo "missing desktop should fail" >&2
    exit 1
fi

mkdir -p "$root/spaced" "$root/fake/bin" "$root/fake/share/wayland-sessions"
cp "$desktop" "$root/spaced/hikaru.desktop"
rm -f "$root/sessions/hikaru.desktop"
cat > "$root/spaced.lua" <<EOF
waylandsessions = "$root/sessions: $root/spaced"
EOF
out=$("$helper" --desktop "$desktop" --config "$root/spaced.lua")
printf '%s\n' "$out" | grep -F -x "action=present" >/dev/null
printf '%s\n' "$out" | grep -F -x "dest=$root/spaced" >/dev/null
test ! -e "$root/sessions/hikaru.desktop"

cp "$helper" "$root/fake/bin/hikaru-ly-session"
cp "$desktop" "$root/fake/share/wayland-sessions/hikaru.desktop"
chmod 755 "$root/fake/bin/hikaru-ly-session"
mkdir -p "$root/from-prefix"
cat > "$root/from-prefix.lua" <<EOF
waylandsessions = "$root/from-prefix"
EOF
out=$("$root/fake/bin/hikaru-ly-session" --config "$root/from-prefix.lua")
printf '%s\n' "$out" | grep -F -x "action=installed" >/dev/null
cmp -s "$desktop" "$root/from-prefix/hikaru.desktop"

echo OK
