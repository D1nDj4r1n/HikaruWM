#!/bin/sh
# Install with the documented checkout installer, then start the installed
# compositor headless with no user configuration. It must read the installed
# sample from $prefix/etc/hikaru and start with it; a deliberately broken
# copy of that file must stop it. Run as root in a disposable CI machine.
set -eu
prefix=/usr/local
here=$(cd "$(dirname "$0")" && pwd)

sh scripts/hikaru-install --skip-packages --skip-tests --xwayland disabled \
    --build-dir build/install-smoke --prefix "$prefix"

"$prefix/bin/hikaru" --version
"$prefix/bin/hikaructl" --version
for page in man1/hikaru.1 man1/hikaructl.1 man5/hikaru.conf.5; do
    test -f "$prefix/share/man/$page" || { echo "missing $prefix/share/man/$page"; exit 1; }
done
if [ ! -x "$prefix/bin/hikaru-bar" ]; then
    # meson skips the bar when pkg-config cannot resolve fcft; say why.
    pkg-config --print-errors --cflags --libs fcft || true
    pkg-config --print-requires-private fcft || true
fi
for helper in hikaru-menu hikaru-theme hikaru-wallpaper hikaru-outputs hikaru-bar hikaru-lock; do
    test -x "$prefix/bin/$helper" || { echo "missing $prefix/bin/$helper"; exit 1; }
done
for file in foot.ini tmux.conf gtk.ini mako.conf; do
    test -f "$prefix/share/hikaru/themes/$file" || { echo "missing theme $file"; exit 1; }
done
# The installed helper finds the installed theme and writes nothing in a dry run.
themehome=$(mktemp -d)
if ! env -u XDG_CONFIG_HOME HOME="$themehome" "$prefix/bin/hikaru-theme" --dry-run foot tmux gtk mako \
        > "$themehome.out" 2>&1 ||
    ! grep -q "would write $themehome/.config/mako/config" "$themehome.out" ||
    [ -e "$themehome/.config" ]; then
    cat "$themehome.out"
    find "$themehome" | head -n 20
    echo "installed hikaru-theme failed its dry run"
    exit 1
fi
rm -rf "$themehome" "$themehome.out"
# The installed wallpaper helper finds the installed image beside hikaru.
wallhome=$(mktemp -d)
if ! env -u XDG_CONFIG_HOME -u HIKARU_WALLPAPER -u HIKARU_INSTALLED_WALLPAPER \
        HOME="$wallhome" XDG_RUNTIME_DIR="$wallhome" PATH="$prefix/bin:$PATH" \
        "$prefix/bin/hikaru-wallpaper" --status > "$wallhome.out" 2>&1 ||
    ! grep -qx "image: $prefix/share/hikaru/wallpapers/hikaru-main.png" "$wallhome.out"; then
    cat "$wallhome.out"
    echo "installed hikaru-wallpaper did not find the installed wallpaper"
    exit 1
fi
rm -rf "$wallhome" "$wallhome.out"

conf=$prefix/etc/hikaru/hikaru.conf
test -f "$conf"
case $(uname -s) in
    FreeBSD) cmp -s "$conf" data/hikaru.freebsd.conf || { echo "$conf is not the FreeBSD sample"; exit 1; } ;;
    *) cmp -s "$conf" data/hikaru.conf || { echo "$conf is not the Linux sample"; exit 1; } ;;
esac

root=$(mktemp -d)
chmod 700 "$root"
start() {
    env -u HIKARU_CONFIG -u HIKARU_SYSCONFDIR HOME="$root" XDG_CONFIG_HOME="$root" \
        XDG_RUNTIME_DIR="$root" WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1 \
        "$prefix/bin/hikaru" > "$root/ready" 2> "$root/log" &
    pid=$!
}

# A broken installed sample must stop startup: proof that it is the file read.
cp "$conf" "$root/saved.conf"
echo "hikaru-ci-unknown-key 1" >> "$conf"
start
status=0
wait "$pid" || status=$?
cp "$root/saved.conf" "$conf"
if [ "$status" -eq 0 ] || ! grep -q 'invalid configuration' "$root/log"; then
    cat "$root/log"
    echo "hikaru did not read $conf"
    exit 1
fi

# The shipped sample itself starts a session.
start
tries=0
until grep -q '^WAYLAND_DISPLAY=' "$root/ready" 2>/dev/null; do
    tries=$((tries + 1))
    if [ "$tries" -ge 100 ] || ! kill -0 "$pid" 2>/dev/null; then
        cat "$root/log"
        sh "$here/annotate-failure.sh" "installed sample did not start" "$root/log" 3500
        exit 1
    fi
    sleep 0.1
done
display=$(sed -n 's/^WAYLAND_DISPLAY=//p' "$root/ready")
XDG_RUNTIME_DIR=$root WAYLAND_DISPLAY=$display "$prefix/bin/hikaructl" state
kill "$pid"
wait "$pid"
rm -rf "$root"
echo "installed hikaru started with $conf"
