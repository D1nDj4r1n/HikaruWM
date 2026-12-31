#!/bin/sh
# scripts/hikaru-freebsd-check against made-up machines: a complete one, a bare
# one, and single faults. The system's tools are stand-ins; the FreeBSD CI
# job runs the script on a real one.
set -eu
check=$1
make_socket=$2
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
export HIKARU_CHECK_ROOT="$root/machine"
export HIKARU_TEST_FACTS="$root/facts"
unset HIKARU_CONFIG
mkdir -p "$root/bin" "$HIKARU_TEST_FACTS" "$HIKARU_CHECK_ROOT/dev/dri" "$HIKARU_CHECK_ROOT/dev/input" \
    "$HIKARU_CHECK_ROOT/var/run" "$HIKARU_CHECK_ROOT/usr/local/libexec" "$HIKARU_CHECK_ROOT/usr/local/etc/pam.d" \
    "$root/runtime"

fail() {
    echo "Hikaru test: $*" >&2
    cat "$root/out" >&2
    exit 1
}
tool() {
    cat > "$root/bin/$1"
    chmod 755 "$root/bin/$1"
}
# "fact NAME" prints what the made-up machine says; no file, no answer.
tool fact <<'EOF'
#!/bin/sh
cat "$HIKARU_TEST_FACTS/$1" 2>/dev/null
EOF
tool uname <<'EOF'
#!/bin/sh
case $1 in -m) echo amd64 ;; *) echo FreeBSD ;; esac
EOF
tool freebsd-version <<'EOF'
#!/bin/sh
echo 15.0-RELEASE-p2
EOF
tool sysctl <<'EOF'
#!/bin/sh
fact "sysctl.$2"
EOF
tool sysrc <<'EOF'
#!/bin/sh
fact "rc.$2"
EOF
tool service <<'EOF'
#!/bin/sh
[ "$1 $2" = "hikaru_lock enabled" ] && [ "$(fact rc.hikaru_lock_enable)" = YES ]
EOF
tool pciconf <<'EOF'
#!/bin/sh
cat <<'X'
hostb0@pci0:0:0:0:	class=0x060000 rev=0x07 hdr=0x00 vendor=0x8086 device=0x3ec2 subvendor=0x1043 subdevice=0x8694
    vendor     = 'Intel Corporation'
    device     = '8th Gen Core Processor Host Bridge/DRAM Registers'
    class      = bridge
vgapci0@pci0:0:2:0:	class=0x030000 rev=0x00 hdr=0x00 vendor=0x8086 device=0x3e92 subvendor=0x1043 subdevice=0x8694
    vendor     = 'Intel Corporation'
    device     = 'CoffeeLake-S GT2 [UHD Graphics 630]'
    class      = display
xhci0@pci0:0:20:0:	class=0x0c0330 rev=0x10 hdr=0x00 vendor=0x8086 device=0xa36d subvendor=0x1043 subdevice=0x8694
    vendor     = 'Intel Corporation'
    device     = 'Cannon Lake PCH USB 3.1 xHCI Host Controller'
X
EOF
tool pkg <<'EOF'
#!/bin/sh
fact packages
EOF
tool dmesg <<'EOF'
#!/bin/sh
fact messages
EOF
tool id <<'EOF'
#!/bin/sh
case $1 in -u) fact uid ;; -Gn) fact groups ;; *) echo somebody ;; esac
EOF
tool mount <<'EOF'
#!/bin/sh
fact mounts
EOF
tool fc-list <<'EOF'
#!/bin/sh
echo "DejaVu Sans Mono"
EOF
tool hikaru <<'EOF'
#!/bin/sh
case $1 in
    --version) echo "Hikaru 0.1.0" ;;
    --check) fact config && exit 1
        echo "/home/somebody/.config/hikaru/hikaru.conf: locks after $(fact idle) s without input" | grep -v "after  s"
        echo "/home/somebody/.config/hikaru/hikaru.conf: $(fact capture)"
        fact jails
        echo "/home/somebody/.config/hikaru/hikaru.conf: OK" ;;
esac
EOF
uid=$(id -u)
session_programs="foot tmux wmenu swaybg mako dbus-run-session waylock seatd"
install_programs() {
    for program in $session_programs; do printf '#!/bin/sh\nexit 0\n' | tool "$program"; done
}
# Only the stand-ins and the few tools the script uses, so that nothing of the
# system running the test counts as installed.
mkdir "$root/tools"
for name in sh awk cat cut find grep head ls sed tr; do ln -s "$(command -v "$name")" "$root/tools/$name"; done

complete_machine() {
    install_programs
    : > "$HIKARU_CHECK_ROOT/dev/dri/card0"
    : > "$HIKARU_CHECK_ROOT/dev/input/event0"
    : > "$HIKARU_CHECK_ROOT/dev/acpi"
    [ -S "$HIKARU_CHECK_ROOT/var/run/seatd.sock" ] || "$make_socket" "$HIKARU_CHECK_ROOT/var/run/seatd.sock"
    : > "$HIKARU_CHECK_ROOT/usr/local/etc/pam.d/waylock"
    : > "$HIKARU_CHECK_ROOT/usr/local/libexec/unix-selfauth-helper"
    chmod 4755 "$HIKARU_CHECK_ROOT/usr/local/libexec/unix-selfauth-helper"
    chmod 700 "$root/runtime"
    echo "$uid" > "$HIKARU_TEST_FACTS/uid"
    echo 0 > "$HIKARU_TEST_FACTS/sysctl.security.jail.jailed"
    echo "i915 0x3e92" > "$HIKARU_TEST_FACTS/sysctl.hw.dri.0.name"
    echo "S3 S4 S5" > "$HIKARU_TEST_FACTS/sysctl.hw.acpi.supported_sleep_state"
    echo YES > "$HIKARU_TEST_FACTS/rc.seatd_enable"
    echo YES > "$HIKARU_TEST_FACTS/rc.hikaru_lock_enable"
    echo "$root/runtime/*.sock" > "$HIKARU_TEST_FACTS/rc.hikaru_lock_sockets"
    echo "somebody video" > "$HIKARU_TEST_FACTS/groups"
    printf 'zroot/ROOT/default\t/\tzfs\trw,noatime\t0 0\nzroot/tmp\t/tmp\tzfs\trw,nosuid\t0 0\n' \
        > "$HIKARU_TEST_FACTS/mounts"
    rm -f "$HIKARU_TEST_FACTS/config"
    echo 300 > "$HIKARU_TEST_FACTS/idle"
    echo "only these may copy the screen, started by their key: screenshot" > "$HIKARU_TEST_FACTS/capture"
}
run() {
    status=0
    env PATH="$root/bin:$root/tools" XDG_RUNTIME_DIR="${runtime-$root/runtime}" USER=somebody HOME=/home/somebody \
        sh "$check" > "$root/out" 2>&1 || status=$?
}
says() { grep -q -e "$1" "$root/out" || fail "expected: $1"; }
silent() { if grep -q -e "$1" "$root/out"; then fail "unexpected: $1"; fi; }

complete_machine
run
[ "$status" = 0 ] || fail "a complete machine misses something"
silent "^MISSING"
says "vgapci0 vendor=0x8086 device=0x3e92"
says "UHD Graphics 630"
silent "xHCI"
says "a DRM driver is attached (i915): /dev/dri/card0"
says "^OK .*locks after 300 s without input"
says "^OK       only these may copy the screen, started by their key: screenshot"
says "Nothing is missing"
# It is made to be pasted: no name of a user or a home directory.
silent "somebody"
silent "GELI"
: > "$HIKARU_CHECK_ROOT/dev/ada0p4.eli"
run
says "the GELI keys stay in memory"

# Single faults, each on the complete machine.
only() {
    [ "$status" = 1 ] || fail "exit status $status"
    [ "$(grep -c '^MISSING' "$root/out")" = 1 ] || fail "expected one fault"
    says "^MISSING .*$1"
}
rm "$HIKARU_CHECK_ROOT/dev/dri/card0"
echo "drm-612-kmod-6.12.110.1502000_4" > "$HIKARU_TEST_FACTS/packages"
echo 1502000 > "$HIKARU_TEST_FACTS/sysctl.kern.osreldate"
run
only "no DRM driver is loaded"
says "installed drivers: drm-612-kmod-6.12.110.1502000_4"
silent "take the kernel down"
# A driver that would take the kernel down is not one to load.
printf 'drm-612-kmod-6.12.110.1501000_4\ndrm-kmod-20261208\n' > "$HIKARU_TEST_FACTS/packages"
run
says "installed drivers: drm-612-kmod-6.12.110.1501000_4 drm-kmod-20261208"
[ "$status" = 1 ] || fail "a driver for another release passed"
says "drm-612-kmod-6.12.110.1501000_4 is for release 1501000 and this kernel is 1502000"
says "pkg install -f -r FreeBSD-ports-kmods drm-612-kmod$"
echo "drm-515-kmod-5.15.160.1404000_11" > "$HIKARU_TEST_FACTS/packages"
echo 1405000 > "$HIKARU_TEST_FACTS/sysctl.kern.osreldate"
run
says "pkg install -f -r FreeBSD-kmods drm-515-kmod$"
# One that is loaded already has not, but the next start may be another story.
: > "$HIKARU_CHECK_ROOT/dev/dri/card0"
run
[ "$status" = 0 ] || fail "a driver that works counts as missing"
says "^NOTE     drm-515-kmod-5.15.160.1404000_11 is for release 1404000"
silent "GPU hung"
printf 'drmn0: [drm] GPU HANG: ecode 9:1:85dffffb, in secretprogram [4711]\nother\n' > "$HIKARU_TEST_FACTS/messages"
run
says "times the GPU hung since the start: 1 "
silent "secretprogram"
rm "$HIKARU_TEST_FACTS/messages" "$HIKARU_TEST_FACTS/packages" "$HIKARU_CHECK_ROOT/dev/dri/card0"
complete_machine
echo "somebody wheel" > "$HIKARU_TEST_FACTS/groups"
run
only "not in the group video"
complete_machine
echo "somebody video operator" > "$HIKARU_TEST_FACTS/groups"
run
[ "$status" = 0 ] || fail "the group operator is a note, not a fault"
says "it can read every disk"
complete_machine
printf 'zroot/ROOT/default\t/\tzfs\trw,nosuid\t0 0\n' > "$HIKARU_TEST_FACTS/mounts"
run
only "mounted nosuid"
complete_machine
chmod 755 "$HIKARU_CHECK_ROOT/usr/local/libexec/unix-selfauth-helper"
run
only "not setuid"
complete_machine
chmod 750 "$root/runtime"
run
only "XDG_RUNTIME_DIR must be a directory of yours with mode 700"
complete_machine
runtime=
run
only "XDG_RUNTIME_DIR is not set"
unset runtime
complete_machine
echo "invalid configuration: line 3: unknown configuration key" > "$HIKARU_TEST_FACTS/config"
run
only "its configuration is not valid"
says "line 3: unknown configuration key"
complete_machine
tool tmux <<'EOF'
#!/bin/sh
echo 'ld-elf.so.1: /lib/libc.so.7: version FBSD_1.9 required by /usr/local/bin/tmux not found' >&2
exit 1
EOF
run
only "tmux is installed but does not start"
says "FBSD_1.9 required"
complete_machine
printf '#!/bin/sh\nexit 1\n' | tool waylock
run
only "waylock is installed but does not start"
complete_machine
rm "$HIKARU_TEST_FACTS/rc.hikaru_lock_sockets"
run
only "hikaru_lock does not look into your XDG_RUNTIME_DIR"
complete_machine
rm "$HIKARU_TEST_FACTS/rc.hikaru_lock_enable"
run
[ "$status" = 0 ] || fail "an unlocked suspend is a note"
says "it would sleep unlocked"
complete_machine
printf '%s\n' "x: windows from jail secret have a frame in #5f87af; its socket is in /home/somebody/s/secret" \
    "x: windows from jail other have a frame in #af875f; its socket is in /home/somebody/s/other" \
    > "$HIKARU_TEST_FACTS/jails"
echo "/home/somebody/s/secret on /jails/secret/hikaru (nullfs, local, read-only)" >> "$HIKARU_TEST_FACTS/mounts"
run
[ "$status" = 0 ] || fail "a jail without its socket is a note"
says "^NOTE     2 named in the configuration for windows from jails, 1 mounted into one"
silent "secret"
echo "/home/somebody/s/other on /jails/other/hikaru (nullfs, local, read-only)" >> "$HIKARU_TEST_FACTS/mounts"
run
says "^OK       all 2 jails named in the configuration have their socket"
silent "secret"
silent "clipboard"
echo "x: warning: each jail has a clipboard of its own, and no keys carry text to the others;" \
    "bind clipboard-take and clipboard-give" >> "$HIKARU_TEST_FACTS/jails"
run
[ "$status" = 0 ] || fail "keys that are missing are a note"
says "^NOTE     no keys carry a text between the clipboards of jails"
rm "$HIKARU_TEST_FACTS/jails"
complete_machine
echo "every program may copy the screen" > "$HIKARU_TEST_FACTS/capture"
run
[ "$status" = 0 ] || fail "an open screen copy is a note"
says "^NOTE .*every program of yours may copy the screen"
says "capture screenshot"
complete_machine
rm "$HIKARU_TEST_FACTS/idle"
run
[ "$status" = 0 ] || fail "an idle session that stays open is a note"
says "^NOTE .*nothing locks an idle session"
says "idle-lock 300"
complete_machine
echo 1 > "$HIKARU_TEST_FACTS/sysctl.security.jail.jailed"
run
only "this is a jail"

# A fresh system: every part is named, with the command that brings it.
rm -rf "$HIKARU_CHECK_ROOT" "$HIKARU_TEST_FACTS"
mkdir -p "$HIKARU_CHECK_ROOT" "$HIKARU_TEST_FACTS"
for program in $session_programs hikaru; do rm -f "$root/bin/$program"; done
echo "somebody" > "$HIKARU_TEST_FACTS/groups"
run
[ "$status" = 1 ] || fail "a bare machine passed"
for line in "pkg install drm-kmod" "pkg install seatd" "sysrc seatd_enable=YES" "service seatd start" \
        "pw groupmod video -m YOU" "scripts/hikaru-install" "pkg install foot" "pkg install waylock"; do
    says "$line"
done
echo "hikaru-freebsd-check names what is missing and nothing else."
