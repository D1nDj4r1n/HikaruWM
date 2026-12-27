#!/bin/sh
# The session theme: hikaru-theme writes only where the user has no file,
# adapts foot's file to the installed foot, keeps a backup with --force, and
# hikaru-menu hands the session colors to wmenu without a shell. A real foot
# and tmux, when installed, must accept the shipped files.
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
theme=$root/data/scripts/hikaru-theme
menu=$root/data/scripts/hikaru-menu
work=$(mktemp -d "${TMPDIR:-/tmp}/hikaru-themes.XXXXXX")
trap 'tmux -L hikaru-theme-test kill-server >/dev/null 2>&1 || true; rm -rf "$work"' EXIT
fail() {
    echo "test_themes: $*" >&2
    exit 1
}

mkdir -p "$work/bin" "$work/home"
cat > "$work/bin/gsettings" <<'EOF'
#!/bin/sh
case "$1" in
    get) echo "'default'" ;;
    set) echo "$*" >> "$HIKARU_TEST_GSETTINGS" ;;
esac
EOF
chmod 755 "$work/bin/gsettings"
export HIKARU_TEST_GSETTINGS="$work/gsettings.log"

run_theme() {
    home=$1
    shift
    env -u XDG_CONFIG_HOME HOME="$home" PATH="$work/bin:$PATH" sh "$theme" "$@"
}

# A first run writes foot, tmux, and GTK, and sets the color scheme.
config=$work/home/.config
run_theme "$work/home" > "$work/out"
test -f "$config/foot/foot.ini" || fail "foot.ini was not written"
grep -q '^background=0b0b0c$' "$config/foot/foot.ini" || fail "foot.ini lacks the palette"
cmp -s "$config/tmux/tmux.conf" "$root/data/themes/tmux.conf" || fail "tmux.conf differs"
cmp -s "$config/gtk-3.0/settings.ini" "$root/data/themes/gtk.ini" || fail "gtk-3.0 settings differ"
cmp -s "$config/gtk-4.0/settings.ini" "$root/data/themes/gtk.ini" || fail "gtk-4.0 settings differ"
test ! -e "$config/mako/config" || fail "mako was copied without being asked"
grep -qx 'set org.gnome.desktop.interface color-scheme prefer-dark' "$HIKARU_TEST_GSETTINGS" ||
    fail "color-scheme was not set"
if command -v foot >/dev/null 2>&1; then
    foot --check-config --config="$config/foot/foot.ini" || fail "the installed foot rejects the written theme"
fi

# A second run leaves the user's files as they are.
echo "# mine" >> "$config/tmux/tmux.conf"
run_theme "$work/home" > "$work/out"
grep -q "leaving your $config/tmux/tmux.conf" "$work/out" || fail "an existing tmux.conf was not reported"
grep -q '^# mine$' "$config/tmux/tmux.conf" || fail "an existing tmux.conf was replaced"

# --force replaces it after keeping the old file.
run_theme "$work/home" --force tmux > "$work/out"
cmp -s "$config/tmux/tmux.conf" "$root/data/themes/tmux.conf" || fail "--force did not write the theme"
for backup in "$config/tmux/tmux.conf.hikaru-backup-"*; do
    grep -q '^# mine$' "$backup" || fail "--force lost the user's file"
done

# mako only on request, from the checkout's data/mako.
run_theme "$work/home" mako > "$work/out"
cmp -s "$config/mako/config" "$root/data/mako/config" || fail "mako config differs"

# tmux reads ~/.tmux.conf first; then the theme is not written.
mkdir -p "$work/home2"
: > "$work/home2/.tmux.conf"
run_theme "$work/home2" tmux > "$work/out"
test ! -e "$work/home2/.config/tmux/tmux.conf" || fail "tmux theme written beside ~/.tmux.conf"

# --dry-run writes nothing.
mkdir -p "$work/home3"
run_theme "$work/home3" --dry-run foot tmux gtk mako > "$work/out"
test ! -e "$work/home3/.config" || fail "--dry-run wrote files"
grep -q 'would write' "$work/out" || fail "--dry-run did not say what it would write"

# A foot like 1.21: no [colors-dark], and the cursor color under [cursor].
mkdir -p "$work/oldfoot" "$work/home4"
cat > "$work/oldfoot/foot" <<'EOF'
#!/bin/sh
for argument in "$@"; do
    case "$argument" in --config=*) file=${argument#--config=} ;; esac
done
awk '
    /^\[/ { section = $0 }
    $0 == "[colors-dark]" { bad = 1 }
    section == "[colors]" && /^cursor=/ { bad = 1 }
    END { exit bad }
' "$file"
EOF
chmod 755 "$work/oldfoot/foot"
env -u XDG_CONFIG_HOME HOME="$work/home4" PATH="$work/oldfoot:$work/bin:$PATH" sh "$theme" foot > "$work/out"
old=$work/home4/.config/foot/foot.ini
grep -qx '\[colors\]' "$old" || fail "old foot did not get [colors]"
grep -qx 'color=0b0b0c f1eee8' "$old" || fail "old foot did not get [cursor] color="
grep -q '^cursor=' "$old" && fail "old foot kept colors.cursor"
grep -q 'level 2' "$work/out" || fail "the adaptation was not reported"

# A foot that rejects everything: nothing is written and the run fails.
mkdir -p "$work/nofoot" "$work/home5"
printf '#!/bin/sh\necho "invalid" >&2\nexit 230\n' > "$work/nofoot/foot"
chmod 755 "$work/nofoot/foot"
status=0
env -u XDG_CONFIG_HOME HOME="$work/home5" PATH="$work/nofoot:$work/bin:$PATH" sh "$theme" foot \
    > "$work/out" 2>&1 || status=$?
test "$status" -eq 1 || fail "a rejected theme did not fail"
test ! -e "$work/home5/.config/foot/foot.ini" || fail "a rejected theme was written"

# The shipped tmux theme loads in a real tmux.
if command -v tmux >/dev/null 2>&1; then
    TMUX_TMPDIR=$work tmux -L hikaru-theme-test -f /dev/null start-server \; \
        source-file "$root/data/themes/tmux.conf" || fail "tmux rejects the theme"
    TMUX_TMPDIR=$work tmux -L hikaru-theme-test kill-server >/dev/null 2>&1 || true
fi

# hikaru-menu: colors and a font to wmenu-run; extra arguments last.
mkdir -p "$work/menu"
cat > "$work/menu/wmenu-run" <<'EOF'
#!/bin/sh
printf '%s\n' "$@" > "$HIKARU_TEST_MENU"
EOF
chmod 755 "$work/menu/wmenu-run"
export HIKARU_TEST_MENU="$work/menu.args"
HIKARU_MENU_FONT="Test Mono 12" PATH="$work/menu:$PATH" sh "$menu" -b
printf '%s\n' -i -f "Test Mono 12" -N 0b0b0c -n b6b6bb -M f1eee8 -m 0b0b0c -S 2c2c30 -s f1eee8 -b \
    > "$work/menu.expected"
cmp -s "$work/menu.args" "$work/menu.expected" || fail "hikaru-menu passed other arguments"

# Without wmenu-run, wmenu chooses and the words run as given: no shell.
mkdir -p "$work/wmenu"
cat > "$work/wmenu/wmenu" <<'EOF'
#!/bin/sh
cat > /dev/null
printf '%s\n' 'echo $(touch HIKARU_EXPANDED) plain'
EOF
chmod 755 "$work/wmenu/wmenu"
# Only what this needs: a wmenu-run installed in /usr/bin must stay out.
for tool in cat echo sort; do
    for directory in /bin /usr/bin; do
        [ ! -x "$directory/$tool" ] || ln -sf "$directory/$tool" "$work/wmenu/$tool"
    done
done
out=$(cd "$work" && PATH="$work/wmenu" /bin/sh "$menu")
test "$out" = '$(touch HIKARU_EXPANDED) plain' || fail "the choice was not run as words: $out"
test ! -e "$work/HIKARU_EXPANDED" || fail "the choice went through a shell"

echo "session theme helpers: ok"
