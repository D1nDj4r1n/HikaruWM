# FreeBSD

Date: 2026-12-31

How to set up Hikaru as the daily session of a FreeBSD workstation, what
differs from Linux, and what nobody has tried yet.

## What is tested

CI runs these in VMs with the newest FreeBSD 14 and 15:

- the build with the base Clang, native and with XWayland, the whole suite,
  and the installer (`.github/ci/freebsd-vm.sh`);
- a session as a person has it (`.github/ci/freebsd-seat.sh`): login on a
  console through getty and PAM, seatd, a keyboard through evdev and
  libinput, typing in foot with tmux, Neovim, and Firefox, a session left alone
  that locks but not while a page keeps the screen awake, waylock with a
  wrong and the right password, a locker that dies, another console and back,
  the system's `/etc/rc.suspend`, with bsdinstall's hardening options on and a
  jail running.

A VM has no DRM device that FreeBSD drives, so the picture is headless there
and drawn by the processor. Two things run in CI only on Linux: console switches
with a real DRM device (vkms), and the renderer for a GPU, with Mesa in the place
of the card. FreeBSD's Mesa cannot do that without one, so those tests are skipped
here. **A GPU under drm-kmod, a real suspend, and a touchpad have not been run on
FreeBSD.** [HARDWARE.md](HARDWARE.md) lists the steps to record. Status stays NOT
READY until then.

## Set up

`sh scripts/hikaru-freebsd-check` looks at the machine and prints what is
still missing, with the command for each gap. It changes nothing. Run it at
any point below, as your user.

### 1. Graphics driver

```sh
pciconf -lv | grep -A3 class=0x03      # which GPU
bectl create before-graphics           # with the system on ZFS: a way back
pkg install drm-kmod                   # Intel and AMD
```

| GPU | Module |
| --- | --- |
| Intel from HD 3000 on, UHD too | `i915kms` |
| AMD from HD 7000 on | `amdgpu` |
| older AMD | `radeonkms` |
| NVIDIA | `nvidia-drm`, from `nvidia-drm-kmod`, with `hw.nvidiadrm.modeset=1` in `/boot/loader.conf` |

`drm-kmod` brings the driver for your release (`drm-515-kmod` on 14.x,
`drm-612-kmod` from 15.1 on) and the firmware. Mesa, which draws with the GPU,
comes with wlroots in step 3.

Try the module by hand before it is loaded at every start: a wrong one can hang
the console, and from `rc.conf` it would do so each time.

```sh
kldload i915kms                        # your module
ls /dev/dri                            # card0 is there
sysrc kld_list+=i915kms
```

`evdev`, which delivers the keys, is part of the GENERIC kernel.

- **The module has to be for your release.** One for another can take the kernel down,
  as its package warns. The repository of kernel modules has one for each release
  (`FreeBSD-ports-kmods`, on 14.x `FreeBSD-kmods`; both are on by default), and
  `hikaru-freebsd-check` says when yours is for another. Before you upgrade
  FreeBSD itself, take the module out with `sysrc kld_list-=i915kms`, and put it
  back when `pkg upgrade` has brought the new one.
- **The screen stays black at a start?** Press Esc in the boot menu, then type
  `set kld_disable=1` and `boot`. That start loads nothing from `kld_list`, so
  you can take the module out, or go back with `bectl activate`.
- `kld_list` in `/etc/rc.conf` is the place for it, not `/boot/loader.conf`.
- With `kern.securelevel` above 0 nobody loads a module by hand any more.
  `kld_list` still works: FreeBSD reads it long before it raises the level.

**Intel UHD 630 and its relatives on FreeBSD 15.** [PR
298279](https://bugs.freebsd.org/bugzilla/show_bug.cgi?id=298279) reports that a
UHD 630 hangs at random times on 15.0, 15.1, and 16-CURRENT; it was open in
December 2026. `dmesg` then says `GPU HANG`. Hikaru goes on after that
([ADR 0033](../ADR/0033-A-GPU-THAT-IS-RESET.md)), though a program that draws with
the GPU may have to be started again. When it happens often, try the driver
before it: `pkg install drm-66-kmod gpu-firmware-kmod`, which takes the place of
`drm-612-kmod`, and restart the machine.

### 2. The seat

seatd opens the screen and the keyboard for you, so that you need no rights
on them yourself.

```sh
sysrc seatd_enable=YES
service seatd start
pw groupmod video -m YOU               # then log out and in again
```

Do not join `operator` for any of this: that group can read every disk, the
decrypted GELI providers included.

### 3. Hikaru

```sh
git clone https://github.com/D1nDj4r1n/HikaruWM && cd HikaruWM
sh scripts/hikaru-install --session --user-config
sh scripts/hikaru-freebsd-check
```

`--session` installs foot, tmux, wmenu, waylock, mako, and the other programs
of a session. `--user-config` copies the configuration, the idle plan, and
the theme where you have none. `--update` later pulls, rebuilds, and
installs. `--dry-run` only prints the commands.

### 4. Try it, then start it at login

Log in on the second console (Ctrl+Alt+F2, `ttyv1`) and type:

```sh
dbus-run-session hikaru 2> ~/hikaru.log
```

`dbus-run-session` gives mako the message bus it needs; FreeBSD starts none
for a login. Try the lock screen now, while nothing depends on it:
Super+Shift+m, a wrong password, then the right one. If it takes neither, go
to another console (Ctrl+Alt+F3), log in, and `pkill -x hikaru`.

To start it with the login on that console, add this to `~/.profile`:

```sh
if [ "$(tty)" = /dev/ttyv1 ]; then
    exec dbus-run-session hikaru 2> "$HOME/hikaru.log"
fi
```

- `exec` matters. The login ends with Hikaru. Without it, a crash while the
  screen is locked would leave a shell of yours open on the console.
- `ttyv1` and not `ttyv0`: the kernel switches to `ttyv0` before it suspends,
  which is how Hikaru learns to give the GPU up. On `ttyv0` itself nobody
  would tell it. The kernel also writes its messages there.

Ly works too: `sh scripts/hikaru-install --ly`, or `hikaru-ly-session` later,
copies the session entry; restart ly from another console. The entry runs
plain `hikaru`, so mako needs `dbus-run-session hikaru` in its `Exec` line.

### 5. Lock before suspend

```sh
sysrc hikaru_lock_enable=YES
service hikaru_lock suspend            # try it: this only locks the screen
```

From then on every suspend locks first, whether the lid, the sleep key,
`acpiconf -s 3`, or `zzz` asks for it. The system's `/etc/rc.suspend` runs the
service; no file in `/etc` changes. (Whoever copied the old example
`freebsd-rc.suspend` over it should put the system's file back.)

When a session does not lock within five seconds, the suspend is cancelled and
`/var/log/messages` says so (`hikaru_lock: suspend cancelled, ...`). Usual
reasons: waylock is not installed, or `XDG_RUNTIME_DIR` is not under
`/var/run/xdg`; then `sysrc hikaru_lock_sockets='/its/place/hikaru-*.sock'`.

**It locks the screen and no more.** The GELI keys stay in memory while the
machine sleeps. Switch it off when somebody could take it. More limits are in
[ADR 0027](../ADR/0027-FREEBSD-HOST.md).

`hikaru-suspend` and `acpiconf -s 3` need write access to `/dev/acpi`, which
belongs to `operator`. To suspend as yourself without that group, give the
device to `video`, whose members can then also switch the machine off:

```sh
cat >> /etc/devfs.rules <<'EOF'
[localrules=10]
add path acpi mode 0664 group video
EOF
sysrc devfs_system_ruleset=localrules
service devfs restart
```

(With rules of your own in that file already, add only the `add path` line to
them.)

## The lock screen

waylock runs as you, and only root may read the password file. The package
brings `unix-selfauth-helper`, a small setuid program that checks one
password: that of the user who runs it. So `/usr/local` must not be mounted
`nosuid` (ZFS: `setuid=off`), or no password is ever right.

`in _pam_exec(): pam_sm_setcred: ... authentication token not available` in
`/var/log/messages` appears at each unlock and is harmless.

**A session left alone locks after five minutes.** Hikaru does that by itself;
the sample has `idle-lock 300`. A `hikaru.conf` of yours from before needs the
line, for installing never changes it:

```sh
echo 'idle-lock 300' >> ~/.config/hikaru/hikaru.conf    # then Super+Shift+c
hikaru --check                                          # "locks after 300 s without input"
```

A film holds the lock off while its window is in sight, if its program asks
to keep the screen awake. Firefox does. Three hours after the last key press
the session locks even so ([CONFIGURATION.md](CONFIGURATION.md) 7.12). Time on
another console counts as time without input. The monitors stay on; nothing
in this setup switches them off.

**When waylock dies,** the session stays locked and Hikaru starts another.
Nobody else may take its place, no program in a jail either. **Without
waylock,** the session does not lock at all, because nobody could unlock it:
then `hikaru_lock` cancels a suspend, and the log says `not locking`.

How it works and what it does not hold off:
[ADR 0029](../ADR/0029-LOCK-WITHOUT-ITS-LOCKER.md).

## Consoles

Ctrl+Alt+F1 to F12 leave Hikaru for that console, also from the lock screen.
The same keys return, and each monitor shows what it showed before.

## Jails and guests

- Hikaru runs on the host. Its helpers ignore processes in jails, whatever
  they are called.
- The default device rules for jails (`devfsrules_jail`, `devfsrules_jail_vnet`)
  hide `/dev/dri` and `/dev/input`. Keep it so. A jail that can read
  `/dev/input` reads every key you press, your password included.
- A jail that needs windows gets a socket of its own from Hikaru, and its
  windows a colored frame. The frame shows you where a window is from. It
  protects nothing; that is the jail's work
  ([ADR 0031](../ADR/0031-WINDOWS-FROM-JAILS.md)).

### Windows from a jail

1. Name the jail as `jls name` does, and pick a color, in
   `~/.config/hikaru/hikaru.conf`:

   ```text
   jail browser #5f87af
   ```

   Then `hikaructl reload` and `hikaructl jails`. The second shows the socket,
   which is alone in `~/.local/state/hikaru/jails/browser/`. (Where the kernel
   names the jail of a process, that name counts. With another one here the
   frame is red.)

2. Give the jail this directory, read-only. In its `jail.conf`, with the paths
   of your home and your jail:

   ```text
   browser {
       # what it has already
       mount += "/home/YOU/.local/state/hikaru/jails/browser /jails/browser/hikaru nullfs ro 0 0";
   }
   ```

   Run `mkdir /jails/browser/hikaru` once and restart the jail. The mount stays
   right when you log out and in again.

3. Start the program, as root on the host:

   ```sh
   jexec -U USER browser env WAYLAND_DISPLAY=/hikaru/wayland-0 \
       XDG_RUNTIME_DIR=/home/USER/.run HOME=/home/USER firefox
   ```

   `USER` is a user in the jail and need not have your uid. `.run` is a directory
   of theirs with mode 700, for the sockets of their programs.

A new window from a jail does not take the keyboard unless no other window
has it. Its border turns red; go there with a key or a click.

What to leave alone:

- Do not mount `/var/run/xdg` or the socket in it into a jail. Hikaru would mark
  the windows all the same and refuse the jail its control socket, but other
  programs' sockets are there, too.
- Do not share `/tmp/.X11-unix`. X11 programs cannot be told apart.
- `/dev/dri` in a jail is a choice: programs draw faster, and the jail reaches
  the GPU driver in the kernel. Without it they draw in software.

**Copy and paste.** Each jail has a clipboard of its own, and what you drag stays
in its place. To carry a text from one to another, also from or to the host:

1. Copy as usual (Ctrl+C), then press **Super+Ctrl+C** in the same window. The
   bar shows a clipboard with the name of the jail and the number of characters.
2. Go to the other window, press **Super+Ctrl+V**, and paste as usual (Ctrl+V).

With `bind` lines of your own, add these two, or nothing gets across:

```text
bind Super+Ctrl+c clipboard-take
bind Super+Ctrl+v clipboard-give
```

What you give to a jail, its programs can read from then on, pasted or not. What
you take out of one is the word of that jail: look at a command before you press
Return. Pictures and files do not cross; mount a directory for those
([ADR 0032](../ADR/0032-A-CLIPBOARD-FOR-EACH-JAIL.md)).

What else a window from a jail can and cannot do is in
[CONTROLS.md](../SEC/CONTROLS.md#windows-from-jails).

### Windows from a bhyve guest

A guest has no directory to mount. What you see of it is a program on the
host: a terminal with `ssh`, or a VNC viewer on the screen that bhyve offers
(`fbuf`). Name the guest with a `jail` line, too, and start that program through
the socket of that name:

```sh
guest=$HOME/.local/state/hikaru/jails/work/wayland-0
WAYLAND_DISPLAY=$guest foot ssh USER@GUEST
WAYLAND_DISPLAY=$guest wlvncc GUEST
```

The viewer has to be a Wayland program, as `wlvncc` is; an X11 one goes around
the socket. Started this way it also has the clipboard of that name, and passes
only that on to the guest. Single windows of a guest could come through `waypipe`. It is in the
ports tree without a package for FreeBSD 14 and 15 (December 2026), and has not
been tried with Hikaru.

## What differs from Linux

- **No logind.** seatd owns the devices. `LockedHint` is not published, and
  no program is told of a coming suspend; `hikaru_lock` does that part.
- **Programs in the sample configuration** (`data/hikaru.freebsd.conf`; do not
  use the Linux sample, which calls `brightnessctl` and `wpctl`):

| Key | Command | Meaning |
| --- | --- | --- |
| terminal | `foot -e tmux new-session -A -s main` | foot running tmux; foot needs a font (`dejavu`) |
| brighter / dimmer | `backlight incr 5` / `backlight decr 5` | `backlight(8)`; its device belongs to `video` |
| louder / quieter | `mixer vol=+5%` / `mixer vol=-5%` | `mixer(8)` |
| mute | `mixer vol.mute=toggle` | `mixer(8)` |
| xkb-layout | `us` | change it to yours, such as `pl` |

- **Bar.** `hikaru-bar` asks `route -n get default` every 30 s for the
  network, without a shell, and calls `wlanN` Wi-Fi. `zpool list` runs every
  60 s with a limit of 5 s, so a hung pool cannot stop the bar; its ring shows
  the fullest pool and turns red when one is not ONLINE or is 90 % full.
  CONFIGURATION.md 7.15 has the rest. On FreeBSD 14 the build links
  `/usr/local/lib/libfcft` directly when pkg-config misses `bzip2.pc`.
- **Examples in `data/session/`** (greetd, TLP, logind) are for Linux.

## Build by hand

The packages are those of `sh scripts/hikaru-install --dry-run`. Then:

```sh
meson setup build --buildtype=debug -Dwarning_level=3 -Dwerror=true
meson compile -C build
meson test -C build --print-errorlogs
```

Without a screen:

```sh
runtime_dir=$(mktemp -d)
chmod 700 "$runtime_dir"
XDG_RUNTIME_DIR="$runtime_dir" \
    WLR_BACKENDS=headless WLR_HEADLESS_OUTPUTS=2 WLR_RENDERER=pixman \
    ./build/src/hikaru
```

## When something is wrong

| What you see | Look at | Usually |
| --- | --- | --- |
| Back at the login prompt at once | `~/hikaru.log` | `failed creating backend`: seatd is not running, or you are not in `video` in this login yet |
| `XDG_RUNTIME_DIR must be an absolute, private directory` | `echo $XDG_RUNTIME_DIR` | you came by `su` or ssh; log in on the console, where `pam_xdg` makes it |
| A picture, but no key works | `ls /dev/input`; over ssh, `hikaructl --socket /var/run/xdg/$USER/hikaru-wayland-0.sock input` counts the keyboards | a kernel of your own without `device evdev` |
| The lock screen takes no password | `sh scripts/hikaru-freebsd-check` from another console (Ctrl+Alt+F2) | the setuid helper is missing or on a `nosuid` file system. If nothing is missing: `pkill -x waylock` there, and Hikaru starts another |
| It does not lock by itself | `hikaructl security` | `idle_lock=0`: the line is missing in your `hikaru.conf`. `idle_inhibited=1`: a window in sight keeps the screen awake |
| It does not lock at all | `grep 'not locking' ~/hikaru.log` | waylock is not installed |
| It does not suspend | `grep hikaru_lock /var/log/messages` | a session did not lock in time |
| No notifications | `pgrep -x mako` | the session was started without `dbus-run-session` |
| One monitor stays dark | `grep refused ~/hikaru.log`, `dmesg` | the driver refuses frames; Hikaru keeps trying. Go to another console and back |
