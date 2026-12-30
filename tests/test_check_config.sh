#!/bin/sh
# hikaru --check: validates without a display, names the file and line, and
# exits 1 only for a file that would stop startup.
set -eu
hikaru=$1
source_root=$2
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
mkdir -p "$root/home/.config/hikaru" "$root/system"

check() {
    env -u HIKARU_CONFIG HOME="$root/home" XDG_CONFIG_HOME="$root/home/.config" \
        HIKARU_SYSCONFDIR="$root/system" PATH="$PATH" "$hikaru" --check "$@" \
        > "$root/out" 2> "$root/err"
}

expect_fail() {
    if check "$@"; then
        echo "--check accepted $*"; cat "$root/out"; exit 1
    fi
}

# No file anywhere: compiled defaults.
check
grep -q 'no configuration file found' "$root/out"

# The search finds the user file and names it.
printf 'terminal sh\nlocker sh\n' > "$root/home/.config/hikaru/hikaru.conf"
check
grep -qx "$root/home/.config/hikaru/hikaru.conf: OK" "$root/out"
# sh exists; the compiled exec defaults (firefox, wpctl, ...) may not.
# A bare "! cmd" never stops a set -e script; fail explicitly.
if grep -q "terminal program\|locker program" "$root/err"; then
    echo "--check reported an existing terminal or locker as missing" >&2
    exit 1
fi

# An explicit file; errors carry the line number.
printf 'terminal sh\n\n# note\nbnd Super+x close\n' > "$root/bad.conf"
expect_fail "$root/bad.conf"
grep -qx "$root/bad.conf: line 4: unknown configuration key" "$root/err"

printf 'xkb-layout no-such-layout\n' > "$root/keymap.conf"
expect_fail "$root/keymap.conf"
grep -q "$root/keymap.conf: keyboard layout does not build" "$root/err"

expect_fail "$root/missing.conf"
grep -q "$root/missing.conf: unable to open configuration" "$root/err"

# A program that is not installed is a warning, not a failure.
printf 'terminal hikaru-no-such-terminal\nlocker sh\nexec launcher hikaru-no-such-launcher\n' > "$root/warn.conf"
check "$root/warn.conf"
grep -qx "$root/warn.conf: OK" "$root/out"
grep -q "terminal program 'hikaru-no-such-terminal' is not installed" "$root/err"
grep -q "exec launcher program 'hikaru-no-such-launcher' is not installed" "$root/err"

# Jails without a way to get text out of them, or into them, are pointed out.
# Without bind lines the compiled keys apply, and the samples have both.
printf 'terminal sh\nlocker sh\njail browser #5f87af\n' > "$root/jails.conf"
check "$root/jails.conf"
grep -q "windows from jail browser have a frame in #5f87af" "$root/out"
if grep -q "clipboard" "$root/err"; then echo "--check missed the compiled keys"; exit 1; fi
printf 'bind Super+Ctrl+c clipboard-take\n' >> "$root/jails.conf"
check "$root/jails.conf"
grep -q "bind clipboard-take and clipboard-give" "$root/err"
printf 'bind Super+Ctrl+v clipboard-give\n' >> "$root/jails.conf"
check "$root/jails.conf"
if grep -q "clipboard" "$root/err"; then echo "--check missed the keys"; exit 1; fi

# Both shipped samples pass (their programs may be missing here).
for sample in hikaru.conf hikaru.freebsd.conf; do
    check "$source_root/data/$sample"
    { cat "$source_root/data/$sample"; echo "jail browser #5f87af"; } > "$root/$sample"
    check "$root/$sample"
    if grep -q "clipboard" "$root/err"; then echo "$sample has no keys for the clipboards"; exit 1; fi
done
echo "hikaru --check passed"
