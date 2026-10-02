/* Child processes started by terminal, exec, and autostart. posix_spawn,
 * not a shell. Shutdown reaps what this table still tracks.
 * See docs/ARC/INTERN-READING.md section 3 step 8.
 */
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

static bool token_is_basename(const char *token) {
    if (token == NULL || token[0] == '\0' || strcmp(token, ".") == 0 || strcmp(token, "..") == 0) {
        return false;
    }
    for (const unsigned char *letter = (const unsigned char *)token; *letter != '\0'; ++letter) {
        if (*letter <= ' ' || *letter == '/' || *letter == 0x7f || *letter == '$' || *letter == '`' ||
            *letter == ';' || *letter == '|' || *letter == '&' || *letter == '<' || *letter == '>' ||
            *letter == '\\' || *letter == '\'' || *letter == '"' || *letter == '(' || *letter == ')') {
            return false;
        }
    }
    return true;
}

static bool spawn_recorded(struct hikaru_processes *processes, const char *file, char *const argv[],
        bool search_path) {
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
    pid_t child = -1;
    if (result == 0) {
        result = search_path ? posix_spawnp(&child, file, NULL, &attributes, argv, environ) :
            posix_spawn(&child, file, NULL, &attributes, argv, environ);
    }
    posix_spawnattr_destroy(&attributes);
    if (result != 0) {
        fprintf(stderr, "Hikaru: cannot launch %s (%s)\n", file, strerror(result));
        return false;
    }
    processes->children[processes->count++] = child;
    return true;
}

bool hikaru_process_spawn(struct hikaru_processes *processes, const char *command) {
    if (processes == NULL || processes->sigchld == NULL || !token_is_basename(command)) {
        if (command != NULL && command[0] != '\0') {
            fprintf(stderr, "Hikaru: refused to launch an invalid command name\n");
        }
        return false;
    }
    char *arguments[] = {(char *)command, NULL};
    return spawn_recorded(processes, command, arguments, true);
}

bool hikaru_process_spawn_argv(struct hikaru_processes *processes, char *const argv[]) {
    if (processes == NULL || processes->sigchld == NULL || argv == NULL || !token_is_basename(argv[0])) {
        fprintf(stderr, "Hikaru: refused to launch an invalid command\n");
        return false;
    }
    int argc = 0;
    for (; argv[argc] != NULL; ++argc) {
        if (argc >= 16 || !token_is_basename(argv[argc])) {
            fprintf(stderr, "Hikaru: refused to launch an invalid command argument\n");
            return false;
        }
    }
    if (argc < 1) {
        return false;
    }
    return spawn_recorded(processes, argv[0], argv, true);
}

static bool path_is_absolute_executable(const char *path) {
    if (path == NULL || path[0] != '/') {
        return false;
    }
    bool dotdot = false;
    for (const unsigned char *letter = (const unsigned char *)path; *letter != '\0'; ++letter) {
        if (*letter <= ' ' || *letter == 0x7f || *letter == '$' || *letter == '`' || *letter == ';' ||
            *letter == '|' || *letter == '&' || *letter == '<' || *letter == '>' || *letter == '\\' ||
            *letter == '\'' || *letter == '"') {
            return false;
        }
        if (*letter == '.' && letter[1] == '.' && (letter == (const unsigned char *)path || letter[-1] == '/') &&
            (letter[2] == '/' || letter[2] == '\0')) {
            dotdot = true;
        }
    }
    return !dotdot;
}

bool hikaru_process_spawn_path(struct hikaru_processes *processes, const char *path) {
    if (processes == NULL || processes->sigchld == NULL || !path_is_absolute_executable(path)) {
        fprintf(stderr, "Hikaru: refused to launch an invalid executable path\n");
        return false;
    }
    char *arguments[] = {(char *)path, NULL};
    return spawn_recorded(processes, path, arguments, false);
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
