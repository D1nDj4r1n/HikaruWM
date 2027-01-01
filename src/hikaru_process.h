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

/* The locker, and a program that may copy the screen, each run in a session
 * of their own (setsid). No other process can enter it, so getsid() of a
 * process tells whether it belongs to one of them. */
enum hikaru_child_role {
    HIKARU_CHILD_PLAIN = 0,
    HIKARU_CHILD_LOCKER,
    HIKARU_CHILD_CAPTURE
};

struct hikaru_child {
    pid_t pid;
    enum hikaru_child_role role;
};

/* Runtime owns this table. wlroots/XWayland and test clients own other PIDs. */
struct hikaru_processes {
    struct wl_event_source *sigchld;
    struct hikaru_child children[HIKARU_MAX_CHILDREN + HIKARU_RESERVED_CHILDREN];
    size_t count;
};

bool hikaru_processes_init(struct hikaru_processes *processes, struct wl_event_loop *loop);
/* spawn starts a background helper (autostart, locker). launch starts what
 * the user asked for and hands it activation_token, when not NULL, as
 * XDG_ACTIVATION_TOKEN and DESKTOP_STARTUP_ID so its window may take the
 * keyboard. Neither passes on a token the compositor itself inherited. */
bool hikaru_process_spawn(struct hikaru_processes *processes, const char *command);
/* The locker. As spawn, but in a session of its own: getsid() of it and of
 * what it starts is the pid returned here. -1 when it cannot be started. It
 * finds HIKARU_LOCKER=1. */
pid_t hikaru_process_start(struct hikaru_processes *processes, const char *command);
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
/* As launch_argv, for a program that may copy the screen. It finds
 * HIKARU_CAPTURE=1. */
bool hikaru_process_launch_capture(struct hikaru_processes *processes, char *const argv[],
    const char *activation_token);
/* Whether session is that of such a program, and the program still runs. */
bool hikaru_process_session_may_capture(struct hikaru_processes *processes, pid_t session);
/* Absolute executable path. The file is executed directly; a shebang is the kernel's. */
bool hikaru_process_spawn_path(struct hikaru_processes *processes, const char *path);
void hikaru_processes_finish(struct hikaru_processes *processes);

#endif
