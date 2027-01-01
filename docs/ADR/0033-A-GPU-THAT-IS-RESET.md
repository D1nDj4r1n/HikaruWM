# A GPU that is reset

Date: 2026-12-31
Status: Accepted for the current implementation, not a release certification.
Replaces: the end of the session when the renderer is lost
([ADR 0001](0001-RUNTIME-FOUNDATION.md), [ADR 0028](0028-CONSOLES-AND-RETURNING-OUTPUTS.md)).

## Context

A GPU can hang. The driver notices after a while and resets it, and what
programs had on it may be lost. Hikaru need not be at fault: it is enough that
a web page draws something the GPU trips over.

wlroots finds out with the next frame, says so (`renderer.events.lost`), and
wants the compositor to make a new renderer. Hikaru ended the session
instead, and with it every program and everything unsaved in them.

That is not as rare as it sounds. FreeBSD's [PR
298279](https://bugs.freebsd.org/bugzilla/show_bug.cgi?id=298279) reports random
hangs of a common Intel GPU with the driver of FreeBSD 15.

## Decision

- **The session goes on.** Hikaru makes a new renderer and draws every output
  with it.
- **Every window draws itself again.** Their pictures were on the GPU. A program
  that has nothing new to show would not do it: a wallpaper, a panel, a
  terminal nobody types in. wlroots would also draw all the time while a window
  has no picture. Wayland has no way to say "draw again", but every program
  draws everything when its size changes. So each window and panel gets one row
  less, and that row back as soon as it has drawn.
- **Open menus close, and a drag ends.** Nobody could see what is in the menu, and
  it would still have the keyboard.
- **A locked session stays locked.** The lock screen is asked to draw again as well.
  What shows for a moment is the background behind it, and no window.
- **A dark screen comes on.** Nothing is drawn while the monitors are off, so it is
  only when they are turned on that the loss is noticed. Turning them on is
  tried again at once with the new renderer. Otherwise they would stay dark.
- **Without the GPU when it does not come back.** A new renderer that is lost, too,
  before it has shown one frame gets no third chance. The processor draws from
  then on, until the end of the session. That is slow, but one can save and
  leave. Only when that fails as well does the session end.
- The log says what happened, and `hikaructl renderer` has `drawing=gpu` or
  `drawing=software` and `gpu_resets=`.

## How

`src/hikaru_renderer.c` owns the renderer and the allocator. The loss comes in
the middle of a frame that still uses the old one, so the event loop replaces
it right after. The outputs get a new scene output each: the old one may keep
fences that a renderer without them never signals. Then windows
(`hikaru_shell_ask_redraw`), panels, the lock screen, and the cursor are asked.

A window counts as redrawn when it commits a buffer for the configure that asked.
Until then nothing gives it the row back, because a program that gets both sizes
at once draws only the last, which is the one it has. X11 windows get both at
once: the X server does one after the other.

## Limits

- A program that draws with the GPU itself may have lost its own part. Firefox
  starts anew what it needs; others may end.
- A window that cannot change its size, as some dialogs, may stay empty until
  something in it changes, for instance when the pointer comes to it.
- The colors that wlsunset gave the display stay, but turning the monitor off and
  on after a reset forgets them until wlsunset sets them again. `night-light`
  does not have this.
- What makes the GPU hang is in the driver, or in Mesa, and stays there.

## Tests

No machine of the project has a GPU, and none can be made to hang on request.
`tests/software_gpu.c` stands in for one. wlroots draws with the renderer it uses
on a real card (GLES2), Mesa does that with the processor, and when a test asks
for it, OpenGL reports a reset the way a driver does. `tests/test_gpu_reset.c`
compares the whole screen before and after: windows, panels, a hidden workspace,
a second monitor, a menu, the cursor, the lock screen, a dark monitor, and a GPU
that never comes back. `tests/test_gpu_session.sh` does it to `hikaru` itself.

The session tests now run a second time with that renderer. They found no
difference. Before, no test had ever used it. All of this runs on Linux: Mesa on
FreeBSD does not draw into plain memory, and the tests are skipped there.

A real reset on real hardware remains to be seen ([HARDWARE.md](../RUN/HARDWARE.md)).

## Rejected

- **Keep a copy of every picture** in main memory, to put it back. That is a second
  copy of each frame of each window, all the time, for an event that may never
  come.
- **Restore the windows from what the programs still have.** wlroots gives a
  buffer back to its program right after the upload, so by then it may hold half
  of the next picture.
- **A restart of Hikaru that keeps the programs.** Wayland connections do not
  survive the compositor.
