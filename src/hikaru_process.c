#include "hikaru_process.h"

#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <wayland-server-core.h>

extern char **environ;

static int reap_owned(int signal_number, void *data) {
    struct hikaru_processes *processes = data;
    (void)signal_number;
    for (size_t index = 0; index < processes->count;) {
        const pid_t child = processes->children[index];
        const pid_t result = waitpid(child, NULL, WNOHANG);
        if (result == child || (result < 0 && errno == ECHILD)) {
            processes->children[index] = processes->children[--processes->count];
            processes->children[processes->count] = 0;
        } else {
            /* EINTR is retried on the next dispatch/spawn, never as an
             * unbounded signal-driven loop in the compositor callback. */
            index += 1;
        }
    }
    return 0;
}

bool hikaru_processes_init(struct hikaru_processes *processes, struct wl_event_loop *loop) {
    if (processes == NULL || loop == NULL) return false;
    memset(processes, 0, sizeof(*processes));
    processes->sigchld = wl_event_loop_add_signal(loop, SIGCHLD, reap_owned, processes);
    return processes->sigchld != NULL;
}

bool hikaru_process_spawn(struct hikaru_processes *processes, const char *command) {
    if (processes == NULL || processes->sigchld == NULL || command == NULL || command[0] == '\0' ||
        strcmp(command, ".") == 0 || strcmp(command, "..") == 0) {
        return false;
    }
    /* A single PATH basename, never arguments or an evaluated command string. */
    for (const unsigned char *letter = (const unsigned char *)command; *letter != '\0'; ++letter) {
        if (*letter <= ' ' || *letter == '/' || *letter == 0x7f) {
            fprintf(stderr, "Hikaru: refused to launch an invalid command name\n");
            return false;
        }
    }
    reap_owned(SIGCHLD, processes);
    if (processes->count == HIKARU_MAX_CHILDREN) {
        fprintf(stderr, "Hikaru: child process capacity reached\n");
        return false;
    }
    posix_spawnattr_t attributes;
    int result = posix_spawnattr_init(&attributes);
    if (result != 0) return false;
    sigset_t empty, defaults;
    sigemptyset(&empty);
    sigemptyset(&defaults);
    const int signals[] = {SIGINT, SIGTERM, SIGHUP, SIGPIPE, SIGCHLD};
    for (size_t index = 0; index < sizeof(signals) / sizeof(signals[0]); ++index) {
        sigaddset(&defaults, signals[index]);
    }
    result = posix_spawnattr_setsigmask(&attributes, &empty);
    if (result == 0) result = posix_spawnattr_setsigdefault(&attributes, &defaults);
    if (result == 0) result = posix_spawnattr_setflags(&attributes,
        POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    char *arguments[] = {(char *)command, NULL};
    pid_t child = -1;
    if (result == 0) result = posix_spawnp(&child, command, NULL, &attributes, arguments, environ);
    posix_spawnattr_destroy(&attributes);
    if (result != 0) {
        fprintf(stderr, "Hikaru: cannot launch %s (error %d)\n", command, result);
        return false;
    }
    processes->children[processes->count++] = child;
    return true;
}

void hikaru_processes_finish(struct hikaru_processes *processes) {
    if (processes == NULL) return;
    if (processes->sigchld != NULL) {
        wl_event_source_remove(processes->sigchld);
        processes->sigchld = NULL;
    }
    reap_owned(SIGCHLD, processes);
    /* Session teardown disconnects Wayland clients. Do not block waiting for
     * arbitrary applications or signal descendants/other owners' children. */
    processes->count = 0;
    memset(processes->children, 0, sizeof(processes->children));
}
