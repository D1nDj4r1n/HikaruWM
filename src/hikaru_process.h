#ifndef HIKARU_PROCESS_H
#define HIKARU_PROCESS_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

struct wl_event_loop;
struct wl_event_source;

#define HIKARU_MAX_CHILDREN 64

/* Runtime owns this table. wlroots/XWayland and test clients own other PIDs. */
struct hikaru_processes {
    struct wl_event_source *sigchld;
    pid_t children[HIKARU_MAX_CHILDREN];
    size_t count;
};

bool hikaru_processes_init(struct hikaru_processes *processes, struct wl_event_loop *loop);
bool hikaru_process_spawn(struct hikaru_processes *processes, const char *command);
/* argv is a NULL-terminated list. argv[0] is an unqualified PATH name.
 * Later arguments are literal tokens. Nothing is passed through a shell. */
bool hikaru_process_spawn_argv(struct hikaru_processes *processes, char *const argv[]);
/* Absolute executable path. The file is executed directly; a shebang is the kernel's. */
bool hikaru_process_spawn_path(struct hikaru_processes *processes, const char *path);
void hikaru_processes_finish(struct hikaru_processes *processes);

#endif
