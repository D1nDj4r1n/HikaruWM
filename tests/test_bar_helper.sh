#!/bin/sh
# hikaru-bar: the waybar modules' JSON from stubbed tools (FreeBSD and Linux
# network, ZFS states, Hikaru state), repeat suppression, and the desk module
# following a real headless Hikaru through hikaructl subscribe.
set -eu

absolute() {
    printf '%s/%s\n' "$(CDPATH='' cd -- "$(dirname -- "$1")" && pwd)" "$(basename -- "$1")"
}
helper=$(absolute "$1")
runtime=$(absolute "$2")
ctl=$(absolute "$3")
python=${PYTHON:-python3}

root=$(mktemp -d /tmp/hkb.XXXXXX)
chmod 700 "$root"
server=
follower=
cleanup() {
    [ -z "$follower" ] || kill "$follower" 2>/dev/null || true
    if [ -n "$server" ]; then
        kill "$server" 2>/dev/null || true
        wait "$server" 2>/dev/null || true
    fi
    rm -rf "$root"
}
trap cleanup EXIT HUP INT TERM

# Prints the JSON field $2 of the single JSON line in file $1 (classes joined
# by spaces). Fails on invalid JSON.
json_field() {
    "$python" - "$1" "$2" <<'EOF'
import json, sys
with open(sys.argv[1], encoding="utf-8") as handle:
    data = json.loads(handle.read())
value = data.get(sys.argv[2], "")
print(" ".join(value) if isinstance(value, list) else value)
EOF
}

mkdir -p "$root/stub" "$root/state"

# --- Hikaru state from a stub hikaructl -------------------------------------
cat > "$root/stub/hikaructl" <<'EOF'
#!/bin/sh
dir=${HIKARU_STUB_DIR:?}
case "$1" in
    state) echo "name=Hikaru valid=1 lock=normal mode=$(cat "$dir/mode") clients=3"; echo OK ;;
    focus) echo "output=0 workspace=0 sheet=$(cat "$dir/sheet") view=$(cat "$dir/view") back=-1 workspace_back=-1"; echo OK ;;
    outputs)
        echo "output id=0 name=eDP-1 state=3 enabled=1 powered=1 1920x1080 scale=1.00 workspace=0 logical=0,0 1920x1080"
        echo "output id=1 name=DP-1 state=3 enabled=1 powered=1 2560x1440 scale=1.00 workspace=1 logical=1920,0 2560x1440"
        echo OK ;;
    workspaces)
        echo "workspace id=0 name=default last_sheet=0"
        echo "workspace id=1 name=development last_sheet=3"
        echo "workspace id=2 name=lab last_sheet=-1"
        echo OK ;;
    sheets)
        echo "sheet id=0 name=1 workspace=0 layout=split last_view=0"
        echo "sheet id=1 name=2 workspace=0 layout=split last_view=-1"
        echo "sheet id=2 name=3 workspace=0 layout=split last_view=-1"
        echo "sheet id=3 name=1 workspace=1 layout=split last_view=2"
        echo OK ;;
    views)
        echo "view id=0 title=nvim%20notes%20%C5%BC%C3%B3%C5%82w%20%3Cb%3E%26 app=foot mapped=1 focused=1 minimized=0 ws=0 sheet=0 group=-1 arrange=1 geom=0,0 10x10 visible=1 content=none scanout_candidate=0 scratch=0 scratch_member=0"
        echo "view id=1 title=Mozilla%20Firefox app=firefox mapped=1 focused=0 minimized=0 ws=0 sheet=2 group=-1 arrange=0 geom=0,0 10x10 visible=0 content=none scanout_candidate=0 scratch=0 scratch_member=0"
        echo "view id=2 title=build app=foot mapped=1 focused=0 minimized=0 ws=1 sheet=3 group=-1 arrange=0 geom=0,0 10x10 visible=1 content=none scanout_candidate=0 scratch=0 scratch_member=0"
        echo "view id=3 title=scratch app=foot mapped=1 focused=0 minimized=0 ws=0 sheet=0 group=-1 arrange=1 geom=0,0 10x10 visible=0 content=none scanout_candidate=0 scratch=1 scratch_member=1"
        echo OK ;;
    subscribe)
        # Waits for the follower's lines in HIKARU_STUB_OUT, so each change
        # comes after the line before it was printed.
        lines() { wc -l < "$HIKARU_STUB_OUT"; }
        wait_for() {
            n=0
            while [ "$(lines)" -lt "$1" ] && [ "$n" -lt 100 ]; do n=$((n + 1)); sleep 0.05; done
        }
        echo "OK subscribed"
        wait_for 1
        # Two changes that leave the bar as it was, then one that does not.
        echo changed
        echo changed
        sleep 0.3
        echo 1 > "$dir/sheet"
        echo changed
        wait_for 2 ;;
    *) echo "ERR unknown-command"; exit 1 ;;
esac
EOF
chmod 755 "$root/stub/hikaructl"
export HIKARU_STUB_DIR="$root/state"
echo normal > "$root/state/mode"
echo 0 > "$root/state/sheet"
echo 0 > "$root/state/view"

PATH="$root/stub:$PATH" sh "$helper" desk-once > "$root/desk.json"
text=$(json_field "$root/desk.json" text)
case "$text" in *"default"*) ;; *) echo "desk: no focused workspace name: $text" >&2; exit 1 ;; esac
# Sheet 1 is focused (filled), sheet 3 has Firefox (medium), sheet 2 is empty.
case "$text" in *"#f5c2e7"*"󰄯"*"#585b70"*"󰧟"*"#cdd6f4"*"󰧞"*) ;; *) echo "desk: sheet dots wrong: $text" >&2; exit 1 ;; esac
# development is shown on DP-1; lab has nothing.
case "$text" in *"#89dceb\">󰅩"*) ;; *) echo "desk: other screen not marked: $text" >&2; exit 1 ;; esac
case "$text" in *"󰊠 1"*) ;; *) echo "desk: hidden scratchpad not counted: $text" >&2; exit 1 ;; esac
test "$(json_field "$root/desk.json" class)" = "mode-normal"
json_field "$root/desk.json" tooltip | grep -q 'development  1 window  (on another screen)'

echo resize > "$root/state/mode"
PATH="$root/stub:$PATH" sh "$helper" desk-once > "$root/desk-mode.json"
json_field "$root/desk-mode.json" text | grep -q 'RESIZE'
test "$(json_field "$root/desk-mode.json" class)" = "mode-resize"
echo normal > "$root/state/mode"

PATH="$root/stub:$PATH" sh "$helper" title-once > "$root/title.json"
# Percent-decoded UTF-8, markup escaped, floating badge, class from app_id.
json_field "$root/title.json" text | grep -q 'nvim notes żółw &lt;b&gt;&amp;'
json_field "$root/title.json" text | grep -q '󰆾'
test "$(json_field "$root/title.json" class)" = "app-foot"
echo -1 > "$root/state/view"
PATH="$root/stub:$PATH" sh "$helper" title-once > "$root/title-empty.json"
test "$(json_field "$root/title-empty.json" class)" = "empty"
json_field "$root/title-empty.json" text | grep -q 'default · sheet 1'
echo 0 > "$root/state/view"

# follow: the first state, nothing for unchanged states, one line per change.
: > "$root/follow.out"
# shellcheck disable=SC2094 # the stub only counts the lines written so far
HIKARU_STUB_OUT="$root/follow.out" PATH="$root/stub:$PATH" sh "$helper" desk > "$root/follow.out"
test "$(wc -l < "$root/follow.out")" -eq 2
head -n 1 "$root/follow.out" > "$root/follow-1.json"
tail -n 1 "$root/follow.out" > "$root/follow-2.json"
json_field "$root/follow-1.json" text > /dev/null
json_field "$root/follow-2.json" text > /dev/null
cmp -s "$root/follow-1.json" "$root/follow-2.json" && exit 1

# --- network ---------------------------------------------------------------
mkdir -p "$root/bsd" "$root/linux"
cat > "$root/bsd/uname" <<'EOF'
#!/bin/sh
echo FreeBSD
EOF
cat > "$root/bsd/route" <<'EOF'
#!/bin/sh
[ "$*" = "-n get default" ] || exit 1
cat <<'OUT'
   route to: default
destination: default
       mask: default
    gateway: 192.168.1.1
        fib: 0
  interface: wlan0
      flags: <UP,GATEWAY,DONE,STATIC>
OUT
EOF
cat > "$root/bsd/ifconfig" <<'EOF'
#!/bin/sh
[ "$1" = wlan0 ] || exit 1
printf 'wlan0: flags=8843<UP,BROADCAST,RUNNING,SIMPLEX,MULTICAST> metric 0 mtu 1500\n'
printf '\tether 00:11:22:33:44:55\n'
printf '\tinet 192.168.1.42 netmask 0xffffff00 broadcast 192.168.1.255\n'
printf '\tgroups: wlan\n'
printf '\tssid Hikaru Net channel 36 (5180 MHz 11a ht/40+) bssid 66:77:88:99:aa:bb\n'
printf '\tmedia: IEEE 802.11 Wireless Ethernet autoselect mode 11na\n'
printf '\tstatus: associated\n'
EOF
chmod 755 "$root/bsd/uname" "$root/bsd/route" "$root/bsd/ifconfig"
PATH="$root/bsd:$PATH" sh "$helper" net > "$root/net-bsd.json"
test "$(json_field "$root/net-bsd.json" class)" = "wifi"
json_field "$root/net-bsd.json" text | grep -q 'Hikaru Net'
json_field "$root/net-bsd.json" text | grep -q '192.168.1.42'
json_field "$root/net-bsd.json" tooltip | grep -q 'gateway 192.168.1.1'

cat > "$root/bsd/route" <<'EOF'
#!/bin/sh
echo "route: route has not been found" >&2
exit 1
EOF
PATH="$root/bsd:$PATH" sh "$helper" net > "$root/net-off.json"
test "$(json_field "$root/net-off.json" class)" = "offline"

cat > "$root/linux/uname" <<'EOF'
#!/bin/sh
echo Linux
EOF
cat > "$root/linux/ip" <<'EOF'
#!/bin/sh
case "$*" in
    "-4 route show default") echo "default via 10.0.0.1 dev eth0 proto dhcp src 10.0.0.7 metric 100" ;;
    "-4 -o addr show dev eth0") echo "2: eth0    inet 10.0.0.7/24 brd 10.0.0.255 scope global eth0" ;;
esac
EOF
chmod 755 "$root/linux/uname" "$root/linux/ip"
PATH="$root/linux:$PATH" sh "$helper" net > "$root/net-linux.json"
test "$(json_field "$root/net-linux.json" class)" = "ethernet"
json_field "$root/net-linux.json" text | grep -q '10.0.0.7'

# --- ZFS -------------------------------------------------------------------
mkdir -p "$root/zfs"
cat > "$root/zfs/zpool" <<'EOF'
#!/bin/sh
case "$1" in
    list) printf 'zroot\tONLINE\t42%%\nbackup\t%s\t81%%\n' "${HIKARU_STUB_HEALTH:-ONLINE}" ;;
    status) if [ "${HIKARU_STUB_HEALTH:-ONLINE}" = ONLINE ]; then echo "all pools are healthy"; else echo "  pool: backup"; echo " state: DEGRADED"; fi ;;
esac
EOF
chmod 755 "$root/zfs/zpool"
PATH="$root/zfs:$PATH" sh "$helper" zfs > "$root/zfs.json"
test "$(json_field "$root/zfs.json" class)" = "filling"
json_field "$root/zfs.json" text | grep -q '2 pools 81%'
json_field "$root/zfs.json" tooltip | grep -q 'all pools are healthy'
HIKARU_STUB_HEALTH=DEGRADED PATH="$root/zfs:$PATH" sh "$helper" zfs > "$root/zfs-bad.json"
test "$(json_field "$root/zfs-bad.json" class)" = "degraded"
json_field "$root/zfs-bad.json" text | grep -q 'backup DEGRADED'
# Without zpool the module is empty, and waybar hides it.
mkdir -p "$root/nozfs"
for tool in sh awk head; do
    ln -s "$(command -v "$tool")" "$root/nozfs/$tool"
done
PATH="$root/nozfs" "$root/nozfs/sh" "$helper" zfs > "$root/zfs-none.json"
test "$(json_field "$root/zfs-none.json" text)" = ""

# --- a real headless Hikaru ------------------------------------------------
mkdir -p "$root/bin" "$root/run"
chmod 700 "$root/run"
ln -s "$ctl" "$root/bin/hikaructl"
printf 'layout split\nsheets 3\nworkspace default\nworkspace development\n' > "$root/hikaru.conf"
XDG_RUNTIME_DIR="$root/run" HIKARU_CONFIG="$root/hikaru.conf" HIKARU_SYSCONFDIR="$root/none" \
    WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1 \
    "$runtime" > "$root/out" 2> "$root/err" &
server=$!
n=0
while ! grep -q '^WAYLAND_DISPLAY=' "$root/out" 2>/dev/null; do
    n=$((n + 1))
    if [ "$n" -gt 200 ] || ! kill -0 "$server" 2>/dev/null; then
        cat "$root/err" >&2
        exit 1
    fi
    sleep 0.05
done
export XDG_RUNTIME_DIR="$root/run"
WAYLAND_DISPLAY=$(sed -n 's/^WAYLAND_DISPLAY=//p' "$root/out")
export WAYLAND_DISPLAY
: > "$root/live.out"
PATH="$root/bin:$PATH" sh "$helper" desk > "$root/live.out" 2> "$root/live.err" &
follower=$!
wait_lines() {
    n=0
    while [ "$(wc -l < "$root/live.out")" -lt "$1" ]; do
        n=$((n + 1))
        if [ "$n" -gt 200 ]; then
            cat "$root/live.err" >&2
            echo "hikaru-bar desk printed $(wc -l < "$root/live.out") lines, wanted $1" >&2
            exit 1
        fi
        sleep 0.05
    done
}
wait_lines 1
"$ctl" action sheet-2 > /dev/null
wait_lines 2
sed -n 2p "$root/live.out" > "$root/live-2.json"
json_field "$root/live-2.json" tooltip | grep -q 'default  0 windows  (here, sheet 2)'
# A refused request (no window to focus) changes nothing and adds no line.
"$ctl" action focus-next > /dev/null 2>&1 || true
sleep 0.3
test "$(wc -l < "$root/live.out")" -eq 2
