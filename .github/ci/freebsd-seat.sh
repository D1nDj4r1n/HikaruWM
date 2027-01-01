#!/bin/sh
# Runs inside a disposable FreeBSD CI VM, as root: a Hikaru session the way a
# person has one, on a host that is hardened and has a jail.
#
# An ordinary user logs in on the console ttyv1 (getty, login, PAM, pam_xdg)
# and their profile starts Hikaru, which takes the seat from seatd. Keys come
# from a uinput keyboard through evdev and libinput, and waylock checks the
# password through PAM. Only the picture is not real: the VM has no DRM
# device, so the output is headless and Pixman draws it.
set -u

here=$(cd "$(dirname "$0")" && pwd)
user=hikaruci
password=right1
home=/home/$user
run=/var/run/xdg/$user
socket=$run/hikaru-wayland-0.sock
bin=/usr/local/bin
failures=0

step() { echo "==> $*"; }

# check DESCRIPTION COMMAND...: every check runs, so that one report shows all.
check() {
    description=$1
    shift
    if "$@"; then
        echo "ok      $description"
    else
        echo "FAILED  $description"
        failures=$((failures + 1))
    fi
}

# Waits up to $1 seconds for a command to succeed.
within() {
    tries=$(($1 * 5))
    shift
    until "$@"; do
        tries=$((tries - 1))
        [ "$tries" -gt 0 ] || return 1
        sleep 0.2
    done
}

not() { ! "$@"; }

# In the session, as its user.
in_session() {
    su -m "$user" -c "/usr/bin/env HOME=$home XDG_RUNTIME_DIR=$run WAYLAND_DISPLAY=wayland-0 \
PATH=/sbin:/bin:/usr/sbin:/usr/bin:/usr/local/sbin:$bin $*"
}
security_has() { in_session hikaructl security 2>/dev/null | grep -q -e "$1"; }
locked() { security_has 'lock=locked locker=1 '; }
unlocked() { security_has 'lock=normal '; }
logged() { grep -q -e "$1" "$home/hikaru.log"; }
logged_times() { [ "$(grep -c -e "$1" "$home/hikaru.log")" -ge "$2" ]; }
modifiers_are() { in_session hikaructl input 2>/dev/null | grep -q " modifiers=$1\$"; }
has_keyboard() { in_session hikaructl input 2>/dev/null | grep -q 'keyboards=[1-9]'; }
marks() { wc -l < "$home/marks" | tr -d ' '; }
views_are() { in_session hikaructl state 2>/dev/null | grep -q " views=$1 "; }
title_is() { in_session hikaructl views 2>/dev/null | grep -q " title=$1%20"; }
holds() { [ "$(cat "$1" 2>/dev/null)" = "$2" ]; }
marks_are() { [ "$(marks)" = "$1" ]; }
logins_are() { [ "$(grep -c "login on ttyv1 as $user" /var/log/auth.log)" = "$1" ]; }
running() { pgrep -u "$user" -x "$1" >/dev/null; }
console_is() { [ "$(vidcontrol -i active < /dev/ttyv0)" = "$1" ]; }

# A whole PNG among the screenshots that the Print key takes.
screenshot_saved() {
    for file in "$home/Pictures/Screenshots/"*.png; do
        [ -f "$file" ] && [ "$(tail -c 8 "$file" | head -c 4)" = IEND ] && return 0
    done
    return 1
}

# Keys, by evdev code: 125 Super, 42 Shift, 29 Ctrl, 56 Alt, 28 Return, 57 Space,
# 59 F1, 66 F8, 67 F9, 68 F10, 50 M, 30 A, 46 C, 47 V, 39 semicolon, 1 Escape,
# 99 Print.
play() { for token; do echo "$token" >&3; done; }
press_mark() { play +125 +67 -67 -125; }
press_lock() { play +125 +42 +50 -50 -42 -125; }
press_console_1() { play +29 +56 +59 -59 -56 -29; }
# All of the page, and the two keys that carry a text between clipboards.
press_copy() { play +29 +30 -30 +46 -46 -29; }
press_paste() { play +29 +47 -47 -29; }
press_take() { play +125 +29 +46 -46 -29 -125; }
press_give() { play +125 +29 +47 -47 -29 -125; }
type_password() { play "=$1" +28 -28; }
# Back to Hikaru's console, and a moment before the next key, as with a person.
return_to_session() {
    vidcontrol -s 2 < /dev/ttyv0
    sleep 1
}

report() {
    step "hikaru.log"
    cat "$home/hikaru.log" 2>/dev/null
    step "firefox.log"
    tail -20 "$home/firefox.log" 2>/dev/null
    step "seatd and system messages"
    grep -E 'seatd|hikaru|waylock|unix-selfauth' /var/log/messages /var/log/auth.log 2>/dev/null | tail -40
}

[ -c /dev/ttyv1 ] || { echo "this VM has no vt(4) console"; exit 20; }
[ -c /dev/uinput ] || { echo "this kernel has no uinput"; exit 21; }

sh "$here/freebsd-packages.sh" meson ninja pkgconf wayland wayland-protocols pixman libxkbcommon \
    libinput wlroots020 evdev-proto fcft tllist dejavu seatd waylock dbus foot tmux wmenu mako swaybg \
    neovim firefox grim wl-clipboard || exit

step "build and install"
sh scripts/hikaru-install --skip-packages --skip-tests --xwayland disabled \
    --build-dir build/seat > seat-install.log 2>&1 || { tail -60 seat-install.log; exit 22; }
cc -Wall -Wextra -Werror -o /root/uinput-keyboard "$here/uinput-keyboard.c" || exit 23

step "what the packages bring for the lock screen"
ls -l /usr/local/libexec/unix-selfauth-helper
for file in waylock unix-selfauth; do echo "-- /usr/local/etc/pam.d/$file"; cat "/usr/local/etc/pam.d/$file"; done

step "a hardened host, as bsdinstall offers it"
sysctl security.bsd.see_other_uids=0 security.bsd.see_other_gids=0 security.bsd.see_jail_proc=0 \
    security.bsd.unprivileged_read_msgbuf=0 security.bsd.unprivileged_proc_debug=0 kern.randompid=1

step "the user, the keyboard, the seat"
pw useradd -n "$user" -m -s /bin/sh -G video || exit 24
echo "$password" | pw usermod "$user" -h 0
mkdir -p "$home/.config/hikaru"
{
    cat /usr/local/etc/hikaru/hikaru.conf
    echo 'exec mark hikaru-seat-mark'
    echo 'bind Super+F9 exec mark'
    echo 'exec web hikaru-seat-web'
    echo 'bind Super+F8 exec web'
    echo 'jail guest #5f87af'
    echo 'jail machine #af875f'
} > "$home/.config/hikaru/hikaru.conf"
printf '#!/bin/sh\necho mark >> "$HOME/marks"\n' > "$bin/hikaru-seat-mark"
chmod 755 "$bin/hikaru-seat-mark"
: > "$home/marks"
# A page that shows in its title what is typed, and after a space what was
# pasted last, in a Firefox that asks nothing. At 9 it keeps the screen awake,
# as a film does, and at 0 it stops that.
mkdir -p "$home/firefox"
cat > "$home/firefox/user.js" <<'EOF'
user_pref("browser.aboutwelcome.enabled", false);
user_pref("browser.shell.checkDefaultBrowser", false);
user_pref("browser.startup.homepage_override.mstone", "ignore");
user_pref("datareporting.policy.dataSubmissionEnabled", false);
user_pref("toolkit.telemetry.reportingpolicy.firstRun", false);
user_pref("app.normandy.enabled", false);
EOF
cat > "$home/page.html" <<'EOF'
<!doctype html><title>ready</title><p>ready text</p><script>
let awake, typed = "", pasted = "";
function show() {
    document.title = typed + (pasted ? " " + pasted : "");
}
addEventListener("keydown", event => {
    if (event.key === "9") {
        navigator.wakeLock.request("screen").then(lock => { awake = lock; }, error => { document.title = error.name; });
    } else if (event.key === "0") {
        awake.release();
    } else if (event.key.length === 1 && !event.ctrlKey) {
        typed += event.key;
        show();
    }
});
addEventListener("paste", event => {
    pasted = event.clipboardData.getData("text/plain").trim();
    show();
});
</script>
EOF
cat > "$bin/hikaru-seat-web" <<'EOF'
#!/bin/sh
exec firefox --profile "$HOME/firefox" "file://$HOME/page.html" > "$HOME/firefox.log" 2>&1
EOF
chmod 755 "$bin/hikaru-seat-web"
# As docs/RUN/FREEBSD.md has it, but for the headless output, a log that keeps
# every session, and an end: getty logs the user in again and again.
cat > "$home/.profile" <<'EOF'
if [ "$(tty)" = /dev/ttyv1 ] && [ ! -e "$HOME/stop" ]; then
    env > "$HOME/environment"
    exec env WLR_BACKENDS=headless,libinput WLR_RENDERER=pixman \
        dbus-run-session hikaru > "$HOME/hikaru.out" 2>> "$HOME/hikaru.log"
fi
EOF
chown -R "$user" "$home"
mkfifo /root/keys
/root/uinput-keyboard < /root/keys > /root/keyboard.out 2>&1 &
exec 3> /root/keys
check "the test keyboard exists" within 5 grep -q ready /root/keyboard.out
sysrc seatd_enable=YES
service seatd start || exit 25

step "login on ttyv1"
printf '%s:\\\n\t:al=%s:tc=Pc:\n' "$user" "$user" >> /etc/gettytab
sed -i '' "s,^ttyv1.*,ttyv1 \"/usr/libexec/getty $user\" xterm onifexists secure," /etc/ttys
vidcontrol -s 2 < /dev/ttyv0
kill -HUP 1
if ! within 30 test -S "$socket"; then
    echo "FAILED  the session did not start"
    cat "$home/environment" 2>/dev/null
    ps -axo user,tt,command | head -60
    report
    exit 26
fi
check "login made the runtime directory" grep -qx "XDG_RUNTIME_DIR=$run" "$home/environment"
check "Hikaru is ready" within 10 logged 'runtime ready'
check "the seat brought the keyboard" within 10 has_keyboard
check "the session is not locked" unlocked
check "no window yet" views_are 0

check "mako has its message bus" within 10 running mako
check "the wallpaper is up" within 10 running swaybg

step "the control socket serves its user alone"
check "root is refused" not hikaructl --socket "$socket" security
check "another user is refused" not su -m nobody -c "hikaructl --socket $socket security"

step "keys reach the configuration's bindings"
press_mark
check "Super+F9 ran its program" within 5 marks_are 1

step "a terminal, an editor, and a browser"
play +125 +28 -28 -125
check "Super+Return opens foot with tmux" within 20 views_are 1
sleep 3
play '=touch' +57 -57 '=made1' +28 -28
check "the shell in it gets what is typed" within 10 test -e "$home/made1"
play '=nvim' +57 -57 '=made2' +28 -28 '~3000' '=iword1' +1 -1 '~300' +42 +39 -39 -42 '=wq' +28 -28
check "Neovim writes what is typed" within 10 holds "$home/made2" word1
play +125 +66 -66 -125
check "Firefox opens its window and the page" within 90 title_is ready
sleep 2
play '=word1'
check "the page gets what is typed" within 10 title_is word1

step "nobody there"
lock_after() {
    sed -i '' "s/^idle-lock .*/idle-lock $1/" "$home/.config/hikaru/hikaru.conf"
    in_session hikaructl reload
}
check "the installed configuration locks after five minutes" security_has ' idle_lock=300 idle_lock_limit=10800 '
play '=9'
check "Firefox keeps the screen awake" within 10 security_has ' idle_inhibited=1 '
lock_after 5
sleep 8
check "and the session open" unlocked
play '=0'
check "Firefox lets go" within 10 security_has ' idle_inhibited=0 '
check "then the session locks by itself" within 15 locked
check "the log says why" logged 'locking (no input for [0-9]* s)'
type_password "$password"
check "the password unlocks" within 10 unlocked
lock_after 300

step "who may copy the screen"
check "the installed configuration leaves it to a key" security_has ' capture=commands'
check "grim from a shell gets no copy" not in_session grim "$home/by-hand.png"
check "and leaves no picture" not test -s "$home/by-hand.png"
check "the log names the process" logged 'process [0-9]*) may not copy the screen'
in_session hikaru-screenshot > /root/screenshot.log 2>&1
check "hikaru-screenshot from a shell says why" grep -q 'press Print' /root/screenshot.log
check "and leaves no picture either" not screenshot_saved
play +99 -99
check "the Print key saves a screenshot" within 15 screenshot_saved
check "the log has that, too" logged 'process [0-9]*) copied the screen'

step "a lock over an open menu"
# Shift+F10 opens the context menu, which holds the keyboard for Firefox.
menu_open() { in_session hikaructl surfaces 2>/dev/null | grep -q 'role=popup phase=mapped'; }
play +42 +68 -68 -42
check "Firefox has a menu open" within 10 menu_open
in_session hikaructl lock
check "the session locks over it" within 10 locked
type_password "$password"
check "the password goes to waylock" within 10 unlocked
check "and not to Firefox" title_is word1
check "whose menu has closed" within 10 not menu_open
play +42 +68 -68 -42
within 10 menu_open
press_lock
check "the key locks over a menu, too" within 10 locked
type_password "$password"
check "and the password unlocks again" within 10 unlocked

step "windows from a jail"
# As docs/RUN/FREEBSD.md has it: a jail with a network stack of its own, and
# the directory with its socket mounted read-only. Its programs are those of
# the host here, and run as nobody, a user that is not the session's.
place=$home/.local/state/hikaru/jails
jail_root=/jails/guest
in_jail() {
    jexec -U nobody guest /usr/bin/env -i HOME=/tmp XDG_RUNTIME_DIR=/tmp TERM=xterm LANG=C.UTF-8 \
        WAYLAND_DISPLAY=/hikaru/wayland-0 PATH=/bin:/usr/bin:/usr/local/bin "$@"
}
# view_of JAIL TITLE: such a window is there.
view_of() { in_session hikaructl views 2>/dev/null | grep " title=$2" | grep -q " jail=$1 "; }
view_id() { in_session hikaructl views | sed -n "s/^view id=\([0-9]*\) title=$1.*/\1/p" | head -n 1; }
focus_view() { in_session hikaructl action focus-view "$(view_id "$1")"; }
has_focus() { in_session hikaructl views | grep " title=$1" | grep -q ' focused=1 '; }
make_jail() {
    for dir in bin lib libexec sbin usr dev tmp var/run hikaru session; do mkdir -p "/jails/$1/$dir"; done
    chmod 1777 "/jails/$1/tmp"
    cp -Rp /etc "/jails/$1/etc"
    cp -p /var/run/ld-elf.so.hints "/jails/$1/var/run/"
    {
        echo "$1 {"
        echo "    path = \"/jails/$1\";"
        echo "    host.hostname = \"$1\";"
        echo "    vnet;"
        echo "    persist;"
        echo "    mount.devfs;"
        echo "    devfs_ruleset = 5;"
        # waylock wants it for the password, and is to get as far as the lock.
        echo "    allow.mlock;"
        for dir in bin lib libexec sbin usr; do
            echo "    mount += \"/$dir /jails/$1/$dir nullfs ro 0 0\";"
        done
        echo "    mount += \"$2 nullfs ro 0 0\";"
        echo "}"
    } >> /root/jail.conf
}
: > /root/jail.conf
make_jail guest "$place/guest $jail_root/hikaru"
cat /root/jail.conf
check "each jail in the configuration has its socket" test -S "$place/guest/wayland-0"
check "the host's other users do not get there" not su -m nobody -c "ls $place/guest"
check "the jail starts with it" jail -f /root/jail.conf -c guest
mount | grep /jails/guest/hikaru
check "it sees the socket and nothing else" sh -c "[ \"\$(jexec guest ls -A /hikaru)\" = wayland-0 ]"
check "and cannot change that, not even as root" not jexec guest rm /hikaru/wayland-0
in_jail foot --title jailed sh -c '/sbin/sysctl -n security.jail.jailed > /tmp/jailed; id -un > /tmp/who; sleep 900' \
    > /root/jail-foot.log 2>&1 &
check "foot in the jail opens a window with its frame" within 30 view_of guest jailed
check "it does run in the jail" within 5 holds "$jail_root/tmp/jailed" 1
check "as somebody else" holds "$jail_root/tmp/who" nobody
check "the log says where it is from" logged 'connected from jail guest'
check "and the window has the color of the jail" \
    sh -c "su -m $user -c '$bin/hikaructl --socket $socket views' | grep -q 'jail=guest jail_color=5f87af\$'"
cp /usr/local/bin/grim "$jail_root/tmp/grim"
check "a jail copies no screen" not in_jail /tmp/grim /tmp/stolen.png
check "and gets no picture" not test -s "$jail_root/tmp/stolen.png"
in_jail waylock > /root/jail-waylock.log 2>&1
cat /root/jail-waylock.log
check "nor is it offered the lock" grep -q 'ext_session_lock_manager_v1 not advertised' /root/jail-waylock.log
check "so the session is not locked" unlocked
cp "$home/page.html" "$jail_root/tmp/page.html"
mkdir -p "$jail_root/tmp/firefox"
cp "$home/firefox/user.js" "$jail_root/tmp/firefox/"
sed -i '' 's/ready/jailpage/g' "$jail_root/tmp/page.html"
chown -R nobody "$jail_root/tmp/firefox" "$jail_root/tmp/page.html"
in_jail firefox --profile /tmp/firefox file:///tmp/page.html > /root/jail-firefox.log 2>&1 &
check "Firefox in the jail opens the page" within 120 view_of guest jailpage
check "which does not take the focus by itself" not has_focus jailpage
focus_view jailpage
sleep 1
play '=word1'
check "with the focus it gets them" within 10 view_of guest word1
tail -5 /root/jail-firefox.log

step "a clipboard for each"
# Two Firefoxes with the same page, but for one word: on the host, where it
# says "ready text", and in the jail, where it says "jailpage text".
firefox_in() { in_session hikaructl views 2>/dev/null | grep ' title=word1' | grep " jail=$1 "; }
focus_firefox() {
    in_session hikaructl action focus-view "$(firefox_in "$1" | sed 's/^view id=\([0-9]*\) .*/\1/')"
    sleep 1
}
# Whether that Firefox shows this text as pasted, with %20 for a space.
pasted() { firefox_in "$1" | grep -q " title=word1%20$2%20"; }
carries() { in_session hikaructl state 2>/dev/null | grep -q " carry=$1 "; }
copied() { in_session hikaructl state 2>/dev/null | grep -q ' selection=[0-9]'; }
focus_firefox ""
press_copy
check "Firefox on the host copies" within 10 copied
press_paste
check "and pastes that" within 10 pasted "" ready%20text
focus_firefox guest
check "nothing is copied in the jail" not copied
press_paste
sleep 2
check "and its Firefox does not get the text of the host" not pasted guest ready%20text
focus_firefox ""
press_take
check "Super+Ctrl+C takes it" within 5 carries taken
focus_firefox guest
press_give
check "Super+Ctrl+V gives it to the jail" within 5 carries given
press_paste
check "where Firefox pastes it" within 10 pasted guest ready%20text
press_copy
sleep 1
press_paste
check "what the jail copies" within 10 pasted guest jailpage%20text
focus_firefox ""
press_paste
sleep 2
check "does not get to the host" pasted "" ready%20text
focus_firefox guest
press_take
within 5 carries taken
focus_firefox ""
press_give
press_paste
check "but with the keys it does" within 10 pasted "" jailpage%20text
check "the log says what went where" logged 'took a text from the clipboard of jail guest'
check "and not what it was" not logged 'jailpage text'
check "a program cannot do the same" not in_session hikaructl action clipboard-take
# These two borrow the keyboard for a moment, and Neovim runs them. wl-copy
# stays in the background with the text: timeout(1) is not to wait for that.
printf 'from a script' > "$home/clip"
in_session sh -c "'timeout --foreground 10 wl-copy < $home/clip'"
check "wl-copy and wl-paste reach the clipboard" \
    sh -c "[ \"\$(su -m $user -c 'env XDG_RUNTIME_DIR=$run WAYLAND_DISPLAY=wayland-0 timeout 10 $bin/wl-paste -n')\" = 'from a script' ]"
in_session timeout --foreground 20 nvim --headless -u NONE "'+let @+ = \"from Neovim\"'" "'+sleep 1'" +quit
press_paste
check "and so does Neovim" within 10 pasted "" from%20Neovim
firefox_is_back() { firefox_in "" | grep -q ' focused=1 '; }
check "Firefox has the keyboard again" within 5 firefox_is_back
# In the jail wl-copy has to wait until the user is there.
in_jail sh -c 'printf waited | wl-copy' > /root/jail-wl-copy.log 2>&1 &
sleep 2
check "a tool in the jail does not take it" firefox_is_back
focus_firefox guest
press_paste
check "and has its turn when the user is in the jail" within 10 pasted guest waited
cat /root/jail-wl-copy.log
focus_firefox ""

step "a jail that was given more than its socket"
# The mistake that the guide warns of: all of the runtime directory.
make_jail leaky "$run /jails/leaky/session"
jail -f /root/jail.conf -c leaky
as_leaky() {
    jexec -u "$user" leaky /usr/bin/env -i HOME=/tmp XDG_RUNTIME_DIR=/tmp TERM=xterm LANG=C.UTF-8 \
        WAYLAND_DISPLAY=/session/wayland-0 PATH=/bin:/usr/bin:/usr/local/bin "$@"
}
check "it reaches the session's sockets" jexec leaky test -S /session/wayland-0
control=/session/hikaru-wayland-0.sock
check "but not the control of the session, as the same user" not as_leaky hikaructl --socket $control security
check "the log says so" logged 'refused the control socket to process'
as_leaky foot --title hidden sleep 900 > /root/leaky-foot.log 2>&1 &
check "its window is marked, though the kernel hides its process" within 30 view_of unknown hidden
check "it copies no screen there either" not as_leaky grim /tmp/stolen.png
sysctl security.bsd.see_jail_proc=1
check "nor with the kernel's word" not as_leaky hikaructl --socket $control security
as_leaky foot --title named sleep 900 > /root/leaky-foot2.log 2>&1 &
check "which names the jail" within 30 view_of leaky named
in_jail foot --title again sleep 900 > /root/jail-foot2.log 2>&1 &
check "and agrees with the socket" within 30 view_of guest again
sysctl security.bsd.see_jail_proc=0
jail -f /root/jail.conf -r leaky

step "a terminal for a guest"
in_session env WAYLAND_DISPLAY="$place/machine/wayland-0" foot --title remote sleep 900 > /root/guest-foot.log 2>&1 &
check "a program of the host has the frame of the guest it shows" within 30 view_of machine remote
in_session hikaructl jails
in_session hikaructl views
jexec guest pkill foot
jexec guest pkill firefox
pkill -u "$user" -f 'title remote'
check "all of them are gone again" within 20 sh -c \
    "! su -m $user -c '$bin/hikaructl --socket $socket views' | grep -q 'jail=[a-z]'"
focus_view word1

step "the host check, as the session's user"
cp scripts/hikaru-freebsd-check /tmp/hikaru-freebsd-check
in_session sh /tmp/hikaru-freebsd-check > /root/host-check.log 2>&1
cat /root/host-check.log
only_the_gpu_is_missing() {
    [ "$(grep -c '^MISSING' /root/host-check.log)" = 1 ] && grep -q '^MISSING  no /dev/dri/card' /root/host-check.log
}
check "it misses the GPU and nothing else" only_the_gpu_is_missing

step "lock and unlock, next to foreign processes called waylock"
cp /bin/sleep /tmp/waylock
jail -c name=box path=/ host.hostname=box ip4=disable ip6=disable command=/tmp/waylock 900 &
su -m nobody -c '/tmp/waylock 900' &
check "a jail and another user run a waylock" within 5 sh -c '[ "$(pgrep -x waylock | wc -l)" -ge 2 ]'
press_lock
check "Super+Shift+m locks all the same" within 10 locked
press_mark
sleep 1
check "a locked session runs no binding" marks_are 1
type_password wrong1
sleep 4
check "a wrong password does not unlock" locked
type_password "$password"
check "the right password unlocks" within 10 unlocked

step "the locker dies"
press_lock
check "locked again" within 10 locked
# Two processes: one shows the lock, the other checks the password.
old_locker=$(pgrep -o -u "$user" -x waylock)
another_locker() { locked && ! kill -0 "$old_locker" 2>/dev/null; }
pkill -9 -u "$user" -x waylock
check "the session stays locked" security_has 'lock=locked '
check "Hikaru starts another" within 10 another_locker
type_password "$password"
check "and that one unlocks" within 10 unlocked

step "another console and back"
press_console_1
check "Ctrl+Alt+F1 shows ttyv0" within 5 console_is 1
check "Hikaru gave the seat up" within 5 logged 'the seat was given up'
press_mark
sleep 1
check "keys typed there do not reach the session" marks_are 1
return_to_session
check "Hikaru has the seat again" within 5 logged 'the seat is back'
play '=word2'
check "Firefox gets every key, the first included" within 10 title_is word1word2
press_mark
check "and Hikaru its bindings" within 5 marks_are 2
press_lock
check "locked before leaving" within 10 locked
press_console_1
check "the console keys work while locked" within 5 console_is 1
return_to_session
check "back again" within 5 logged_times 'the seat is back' 2
check "still locked" locked
in_session hikaructl input
check "no modifier is stuck" modifiers_are none
type_password "$password"
check "the password unlocks after the return" within 10 unlocked
in_session hikaructl input

step "suspend locks first (/etc/rc.suspend of the base system)"
/etc/rc.suspend acpi 3 > /root/suspend0.log 2>&1
check "the service does nothing until it is enabled" unlocked
sysrc hikaru_lock_enable=YES
/etc/rc.suspend acpi 3 > /root/suspend1.log 2>&1
check "the open session was locked" security_has 'lock=locked '
check "and the suspend approved" not grep -q 'suspend cancelled' /var/log/messages
check "the locker is there on return" within 10 locked
type_password "$password"
check "unlocked" within 10 unlocked
mv "$bin/waylock" "$bin/waylock.away"
/etc/rc.suspend acpi 3 > /root/suspend2.log 2>&1
check "without a locker the suspend is cancelled" within 5 \
    grep -q 'hikaru_lock.*suspend cancelled.*waylock is not installed' /var/log/messages
check "and the session stays open: nobody could unlock it" unlocked
check "nothing blocks the next suspend" not test -e /var/run/rc.suspend.pid
mv "$bin/waylock.away" "$bin/waylock"
cat /root/suspend0.log /root/suspend1.log /root/suspend2.log

step "suspend as the user, by the devfs rule of docs/RUN/FREEBSD.md"
may_suspend() { in_session test -w /dev/acpi; }
check "not without the rule" not may_suspend
printf '[localrules=10]\nadd path acpi mode 0664 group video\n' >> /etc/devfs.rules
sysrc devfs_system_ruleset=localrules
service devfs restart
check "with it, the group video may" may_suspend

step "leave, and come again"
check "one login so far" logins_are 1
play +125 +42 +1 -1 -42 -125
check "Super+Shift+Escape ends the session" within 10 logged_times 'output 0 removed' 1
check "and the login with it" within 10 logins_are 2
check "the next login starts Hikaru" within 20 logged_times 'runtime ready' 2
# The socket is a new one, in the directory that the jail has had all along.
in_jail foot --title later sleep 900 > /root/jail-foot3.log 2>&1 &
check "the jail reaches the new session" within 30 view_of guest later
sleep 1
press_lock
check "it locks" within 10 locked

step "a crash while locked"
: > "$home/stop"
pkill -9 -u "$user" -x hikaru
check "ends the login: no shell is left behind the lock" within 10 logins_are 3
check "and Hikaru is gone" not running hikaru

report
exec 3>&-
if [ "$failures" -gt 0 ]; then
    echo "$failures checks failed"
    exit 30
fi
echo "the FreeBSD seat session works"
