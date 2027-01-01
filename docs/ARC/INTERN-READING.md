# Reading Hikaru, one step at a time

This is a reading order for someone who knows C syntax and has not yet
owned a long-lived C program. It follows the real functions. It is not a
second specification. When this page and the code disagree, the code is
what runs.

Line numbers move. Search for the function name.

## 1. The C this tree actually uses

A `.c` file is one translation unit. The compiler reads it alone. Names
marked `static` exist only in that file. Names in a `.h` file are the
contract other files may call. If you need a helper in two files, it
belongs in a header. If you need it once, keep it `static`.

A `struct` is a layout of bytes, not an object. There is no hidden
constructor. `hikaru_state_init` is the constructor, written out as a
function. A pointer (`struct hikaru_state *state`) is an address. The
caller owns the struct. The function may read or write it. It must not
`free` it unless the name of the function says it destroys that object.

`calloc(1, sizeof *binding)` does two things `malloc` does not. It
allocates one object of that size, and it sets every byte to zero. Zero
means `NULL` for a pointer and `0` or `false` for a number. `free(NULL)`
is defined and does nothing, so a failure path can free a pointer that
was never allocated.

`||` and `&&` stop early. In `binding == NULL || !detect(...)` the call
on the right does not run when `binding` is `NULL`. That is how hotplug
avoids creating a Core output that no binding owns.

A designated initializer names the fields it sets. Every field it does
not name becomes zero. Forgetting `adaptive_sync` in such an initializer
stores `false` and can turn variable refresh off on the next commit.
Copy a whole existing config and change one field when that is the intent.

A block comment does not nest. A `}` typed after `*/` is real code and
ends the function. The compiler then treats the following lines as file
scope.

Wayland's `wl_list` is circular. `wl_list_insert(pos, elm)` places `elm`
immediately after `pos`. `outputs.prev` is the last element, so inserting
after it appends. `wl_list_init` makes a link point at itself.
`wl_list_remove` on that link is a no-op. `wl_list_remove` on a link that
was never initialised follows garbage. Initialise every link before any
path that might remove it.

`wl_container_of(listener, adapter, new_output)` is not a pointer the
signal stored. `new_output` is a member of `struct hikaru_output_adapter`.
The macro subtracts the member's offset from the listener's address and
gets the struct that contains it.

`goto fail` in `main` is one cleanup path. Each step records a `failure`
string, then jumps to the label that tears the session down. There is no
exception mechanism. Resources are released in `runtime_finish`, in the
reverse order they were created, and only if the matching `*_initialized`
flag is set.

## 2. Who owns the truth

Core, in `src/hikaru_core.c` and `src/hikaru_core.h`, owns policy: which
view is focused, which sheet is showing, where a window sits. wlroots
objects, scene nodes, and the renderer are realisations of that state.
Input code must not resize a window by poking a wlroots box. It builds a
`struct hikaru_action` and calls `hikaru_state_apply_action`. The shell
then reconciles the scene to whatever Core says.

That split is the whole architecture. If a change adds a second place
that "also knows" the focused view, it is wrong even when it compiles.

## 3. Boot, in order

`main` is in `src/hikaru_runtime.c`.

1. `argc` is the argument count, including the program name. `--help` and
   `--version` return before any session exists. Any other extra argument
   is a failure. `EXIT_SUCCESS` and `EXIT_FAILURE` come from `stdlib.h`.
2. `runtime_directory_is_valid` checks `XDG_RUNTIME_DIR`. The socket must
   live in a directory this user owns and that other users cannot write.
   `stat` fills a `struct stat`. The mode check `(st_mode & 0077) == 0`
   means no group or other permission bits.
3. `unsetenv("DISPLAY")` drops an inherited X11 display so a child cannot
   attach to a parent X server by accident.
4. `hikaru_state_init` zeroes Core and creates workspace 0 and sheet 0,
   both named `default`. The struct lives inside `struct hikaru_runtime`
   on the stack. It is not allocated with `malloc`. When `main` returns,
   it is gone. Adapters hold a pointer to it only while `main` is running.
5. `hikaru_config_load` then `hikaru_config_apply_state`. Configuration is
   data. A bad file is rejected. The previous Core is left unchanged
   because apply builds a copy and publishes it only when that copy is
   valid. See `src/hikaru_config.c`.
6. `wl_display_create` is the Wayland socket's event loop owner. From here
   on, failure uses `goto fail`.
7. `SIGINT` and `SIGTERM` are registered on that loop. The handlers set
   the phase to stopping. They do not exit the process themselves.
8. `hikaru_processes_init` records child processes so shutdown can reap
   them. The compositor does not start a shell.
9. `wlr_backend_autocreate` picks DRM, a nested Wayland window, or
   headless, from the environment. The backend is infrastructure.
10. The renderer and allocator are created from the backend, in
    `hikaru_renderer.c`, which also replaces them when the GPU is reset. If
    either is `NULL`, the function failed. In C, allocation and creation
    functions signal failure with `NULL`, not by throwing.
11. `hikaru_output_adapter_init` listens for `new_output`. The config
    pointer is stored after init so a monitor that appears during
    `wlr_backend_start` can see profiles. Night light is armed here. It
    schedules one timer. It does not spin.
12. The compositor global and the seat come next. The seat starts with no
    capabilities. Pointer and keyboard bits are added when a device
    appears, in the input adapter.
13. `hikaru_shell_init` is where client surfaces will be tracked.
    `hikaru_lock_init` and `hikaru_logind_init` follow. The lock is a
    state machine in Core, not a black window. Every lock that Hikaru
    begins starts in `hikaru_lock_request`; the program that asks for the
    password is started after that, and again when it dies.
14. `hikaru_xwayland_init` is optional. If the build has no XWayland, the
    function succeeds and does nothing. Native Wayland does not depend on
    it.
15. `hikaru_input_init` builds the keymap, the cursor, and the device
    listeners. A keymap that does not build fails startup.
16. `wl_display_add_socket_auto` chooses `wayland-N`. `wlr_backend_start`
    then opens the devices. Hotplug of the panel runs here, before
    `main` reaches the autostart line.
17. `WAYLAND_DISPLAY` is exported. `setenv` returns nonzero on failure.
    Autostart runs once: `hikaru-autostart`, which may start `wbg`,
    Stasis, and `mako`. Those are other processes. Hikaru does not draw
    their pixels itself, except by compositing the surfaces they create.
18. `hikaru_ipc_init` opens the `hikaructl` socket. The peer must be the
    same user. The command list is fixed. IPC cannot run a shell.
19. `wl_display_run` blocks. Every later event is a callback. When the
    loop stops, `runtime_finish` releases what the flags say was created.

## 4. A monitor appears

`handle_new_output` in `src/hikaru_output.c` runs from the backend signal.

`calloc` allocates the binding. The `||` guard is the one in section 1.
The binding stores the adapter, the `wlr_output`, and the Core id of the
output just detected. Listener links are initialised before any call that
might `release_binding`, because that function unlinks them.

Rendering is initialised, then a scene output and a background rectangle.
`listen_to_output` connects frame, commit, present, request, and destroy.
The list insert appends, as section 1 describes.

`hotplug_base_config` reads the preferred mode. A scale outside 0.25..8,
including a NaN, becomes 1, because a NaN fails every comparison.
`adaptive_sync` is left zero until a profile sets it.
`activate_hotplug` copies the EDID serial, looks up `output NAME` in the
config, and either commits that profile or prepares the backend mode.
Core is updated through `hikaru_state_prepare_output` and
`hikaru_output_reconcile`. The scene is told the result. It does not
decide the mode.

Enabling or disabling later copies the live config with
`output_base_config` and changes only `enabled`.

## 5. A client maps a window

The shell receives an xdg toplevel. It creates a Core surface and then
`hikaru_state_manage_view`. A view is not the client and not the surface.
One client has a tree: the toplevel, popups, subsurfaces.

Mapping calls into Core. Focus is explicit. A new view takes the keyboard
only when nothing is focused, it is a dialog whose parent is focused, or
its client spent a launch credit from `terminal` or `exec`. Otherwise it
is marked urgent. That policy is in Core, not in the shell callback.

Window rules run when `app_id`, title, or parent changes. A title
substring outranks a type, which outranks an `app_id`-only rule. A weaker
match is not applied again, so a later Firefox title does not move a
window that already matched a more specific rule.

Layout is a pure function of the workspace, the sheet, the views, and the
output box. It returns geometry. It does not render.

## 6. A key is pressed

`handle_key` in `src/hikaru_input.c` runs from the keyboard signal.

The keycode is translated to a keysym with the XKB state. The compositor
then decides, in order:

- If a non-normal mode is active, `resolve_mode` may consume the key.
  Escape leaves the mode. A bare letter becomes `MODE_SYMBOL` and is not
  delivered to the client. That is how resize `h`/`j`/`k`/`l` works.
- Otherwise `resolve_binding` looks up modifier plus keysym in the config
  table. `Super` is the logo modifier. A hit becomes an action.
- If neither matches, the key is forwarded to the focused client.

`hikaru_state_apply_action` mutates Core and fills a `struct
hikaru_change_set`. The bits in `flags` say what changed. The shell
reconciles only those parts. A key that changes nothing does not schedule
a frame by itself.

Locked sessions do not deliver ordinary keys to ordinary clients.

## 7. A frame

The output's frame listener asks the scene to render damaged output.
Damage comes from state changes and from client commits. An idle desktop
has no damage and should not render. The night-light timer and the
autostart helpers are not render loops.

Direct scanout remains a backend feature. Core does not assume it.

## 8. Shutdown

A signal sets the phase. `wl_display_run` returns. `runtime_finish`
destroys input, XWayland, lock, shell, outputs, the backend, the
renderer, and the display, in that order, each guarded by the flag set
when init succeeded. Destroying a `NULL` wlroots object is not assumed.
The flags exist so a failure halfway through `main` does not call a
destructor on an object that was never created.

## 9. What to read next

| Question | Start at |
| --- | --- |
| What is a valid session? | `hikaru_state_is_valid` |
| Where do key names become actions? | `hikaru_action_parse`, `hikaru_config_parse` |
| How does a drag move a window? | `handle_button` in `hikaru_input.c`, then `HIKARU_ACTION_POINTER_MOVE` |
| How does lock hide clients? | `hikaru_state_set_lock`, then the shell reconcile |
| When does an idle session lock? | `hikaru_state_idle_lock_delay`, asked by `handle_idle_timer` in `hikaru_lock.c` |
| Who may unlock? | `handle_new_lock` and `handle_client_created` in `hikaru_lock.c` |
| What can be pasted in this window? | `hikaru_shell_enter_keyboard` and `offer` in `hikaru_clipboard.c` |
| Which jail is a window from? | `handle_new_client` in `hikaru_shell.c` asks `hikaru_peer.c`; `hikaru_state_view_jail` |
| What may a jail see and do? | `jail_may_see` in `hikaru_shell.c`, `hikaru_state_view_may_take_focus` in Core |
| Who may copy the screen? | `hikaru_state_may_capture`; the grant is given in `handle_new_client` in `hikaru_shell.c` |
| What may `hikaructl` do? | `ipc_action_allowed` in `src/hikaru_ipc.c` |

Do not start by reading wlroots headers. Start at `main`, then the Core
function the adapter calls.
