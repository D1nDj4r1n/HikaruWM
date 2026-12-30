#ifndef HIKARU_PROCESS_H
#define HIKARU_PROCESS_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

struct wl_event_loop;
struct wl_event_source;

#define HIKARU_MAX_CHILDREN 64
/* Room that only hikaru_process_start may use. However many programs still
 * run, a locked session gets its locker. */
#define HIKARU_RESERVED_CHILDREN 8

/* Runtime owns this table. wlroots/XWayland and test clients own other PIDs. */
struct hikaru_processes {
    struct wl_event_source *sigchld;
    pid_t children[HIKARU_MAX_CHILDREN + HIKARU_RESERVED_CHILDREN];
    size_t count;
};

bool hikaru_processes_init(struct hikaru_processes *processes, struct wl_event_loop *loop);
/* spawn starts a background helper (autostart, locker). launch starts what
 * the user asked for and hands it activation_token, when not NULL, as
 * XDG_ACTIVATION_TOKEN and DESKTOP_STARTUP_ID so its window may take the
 * keyboard. Neither passes on a token the compositor itself inherited. */
bool hikaru_process_spawn(struct hikaru_processes *processes, const char *command);
/* As spawn, for a caller that wants to know what becomes of it: the pid, or
 * -1. The child gets wayland_fd as its connection to Hikaru (WAYLAND_SOCKET),
 * which tells it from every other client. The caller closes its own copy. */
pid_t hikaru_process_start(struct hikaru_processes *processes, const char *command, int wayland_fd);
/* Whether a child started here still runs. Its pid is not reused until then. */
bool hikaru_process_running(struct hikaru_processes *processes, pid_t pid);
/* Whether command is a program: a name on PATH, or an absolute path. */
bool hikaru_process_available(const char *command);
bool hikaru_process_launch(struct hikaru_processes *processes, const char *command,
    const char *activation_token);
/* argv is a NULL-terminated list. argv[0] is an unqualified PATH name.
 * Later arguments are literal tokens. Nothing is passed through a shell. */
bool hikaru_process_spawn_argv(struct hikaru_processes *processes, char *const argv[]);
bool hikaru_process_launch_argv(struct hikaru_processes *processes, char *const argv[],
    const char *activation_token);
/* Absolute executable path. The file is executed directly; a shebang is the kernel's. */
bool hikaru_process_spawn_path(struct hikaru_processes *processes, const char *path);
void hikaru_processes_finish(struct hikaru_processes *processes);

#endif
