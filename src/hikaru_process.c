/* Child processes started by terminal, exec, and autostart. posix_spawn,
 * not a shell. Shutdown reaps what this table still tracks.
 * See docs/ARC/INTERN-READING.md section 3 step 8.
 */
#include "hikaru_process.h"

#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-server-core.h>

extern char **environ;

static int reap_owned(int signal_number, void *data) {
    struct hikaru_processes *processes = data;
    (void)signal_number;
    for (size_t index = 0; index < processes->count;) {
        const pid_t child = processes->children[index].pid;
        const pid_t result = waitpid(child, NULL, WNOHANG);
        if (result == child || (result < 0 && errno == ECHILD)) {
            processes->children[index] = processes->children[--processes->count];
            processes->children[processes->count] = (struct hikaru_child){0};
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

static bool is_activation_variable(const char *entry) {
    return strncmp(entry, "XDG_ACTIVATION_TOKEN=", 21) == 0 || strncmp(entry, "DESKTOP_STARTUP_ID=", 19) == 0;
}

/* The compositor's environment, minus any activation token it inherited, plus
 * the launch token when there is one, and the mark of its role. A stale
 * token must never reach a child: it would let that child take the keyboard.
 * Free the result with free(). */
static char **child_environment(const char *activation_token, enum hikaru_child_role role, char *activation,
        char *startup, size_t size) {
    size_t count = 0;
    while (environ[count] != NULL) {
        count += 1;
    }
    char **envp = calloc(count + 4, sizeof(*envp));
    if (envp == NULL) {
        return NULL;
    }
    size_t used = 0;
    for (size_t index = 0; index < count; ++index) {
        if (!is_activation_variable(environ[index])) {
            envp[used++] = environ[index];
        }
    }
    if (activation_token != NULL) {
        const int a = snprintf(activation, size, "XDG_ACTIVATION_TOKEN=%s", activation_token);
        const int s = snprintf(startup, size, "DESKTOP_STARTUP_ID=%s", activation_token);
        if (a < 0 || (size_t)a >= size || s < 0 || (size_t)s >= size) {
            free(envp);
            return NULL;
        }
        envp[used++] = activation;
        envp[used++] = startup;
    }
    static char locker[] = "HIKARU_LOCKER=1", capture[] = "HIKARU_CAPTURE=1";
    if (role != HIKARU_CHILD_PLAIN) {
        envp[used++] = role == HIKARU_CHILD_LOCKER ? locker : capture;
    }
    envp[used] = NULL;
    return envp;
}

static bool is_program(const char *path) {
    struct stat metadata;
    return stat(path, &metadata) == 0 && S_ISREG(metadata.st_mode) && access(path, X_OK) == 0;
}

/* The program that command names, on PATH or by an absolute path. */
static bool find_program(const char *command, char *path, size_t size) {
    if (command == NULL || command[0] == '\0') {
        return false;
    }
    if (command[0] == '/') {
        const int written = snprintf(path, size, "%s", command);
        return written > 0 && (size_t)written < size && is_program(path);
    }
    const char *search = getenv("PATH");
    if (search == NULL || search[0] == '\0') {
        search = "/bin:/usr/bin";
    }
    for (;;) {
        const char *end = strchr(search, ':');
        const size_t length = end != NULL ? (size_t)(end - search) : strlen(search);
        if (length > 0 && length < size) {
            const int written = snprintf(path, size, "%.*s/%s", (int)length, search, command);
            if (written > 0 && (size_t)written < size && is_program(path)) {
                return true;
            }
        }
        if (end == NULL) {
            return false;
        }
        search = end + 1;
    }
}

/* What a child must not inherit from the compositor's signal handling. */
static const int child_signals[] = {SIGINT, SIGTERM, SIGHUP, SIGPIPE, SIGCHLD};

static int spawn_in_our_session(pid_t *child, const char *file, char *const argv[], char *const envp[],
        bool search_path) {
    posix_spawnattr_t attributes;
    int result = posix_spawnattr_init(&attributes);
    if (result != 0) {
        return result;
    }
    sigset_t empty, defaults;
    sigemptyset(&empty);
    sigemptyset(&defaults);
    for (size_t index = 0; index < sizeof(child_signals) / sizeof(child_signals[0]); ++index) {
        sigaddset(&defaults, child_signals[index]);
    }
    result = posix_spawnattr_setsigmask(&attributes, &empty);
    if (result == 0) result = posix_spawnattr_setsigdefault(&attributes, &defaults);
    if (result == 0) result = posix_spawnattr_setflags(&attributes,
        POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    if (result == 0) {
        result = search_path ? posix_spawnp(child, file, NULL, &attributes, argv, envp) :
            posix_spawn(child, file, NULL, &attributes, argv, envp);
    }
    posix_spawnattr_destroy(&attributes);
    return result;
}

/* The same in a new session. Not every posix_spawn can do that: FreeBSD's has
 * no POSIX_SPAWN_SETSID. After fork the child, a copy of a program that may
 * have threads, makes only calls that are async-signal-safe. */
static int spawn_in_new_session(pid_t *child, const char *file, char *const argv[], char *const envp[]) {
    char path[1024];
    if (!find_program(file, path, sizeof(path))) {
        return ENOENT;
    }
    *child = fork();
    if (*child < 0) {
        return errno;
    }
    if (*child == 0) {
        struct sigaction action = {.sa_handler = SIG_DFL};
        sigemptyset(&action.sa_mask);
        for (size_t index = 0; index < sizeof(child_signals) / sizeof(child_signals[0]); ++index) {
            sigaction(child_signals[index], &action, NULL);
        }
        sigprocmask(SIG_SETMASK, &action.sa_mask, NULL);
        if (setsid() >= 0) {
            execve(path, argv, envp);
        }
        _exit(127);
    }
    return 0;
}

static bool spawn_recorded(struct hikaru_processes *processes, const char *file, char *const argv[],
        bool search_path, const char *activation_token, enum hikaru_child_role role) {
    reap_owned(SIGCHLD, processes);
    if (processes->count >= HIKARU_MAX_CHILDREN +
            (role == HIKARU_CHILD_LOCKER ? HIKARU_RESERVED_CHILDREN : 0)) {
        fprintf(stderr, "Hikaru: child process capacity reached\n");
        return false;
    }
    char activation[160];
    char startup[160];
    char **envp = child_environment(activation_token, role, activation, startup, sizeof(activation));
    if (envp == NULL) {
        fprintf(stderr, "Hikaru: cannot prepare the environment for %s\n", file);
        return false;
    }
    pid_t child = -1;
    const int result = role != HIKARU_CHILD_PLAIN ? spawn_in_new_session(&child, file, argv, envp) :
        spawn_in_our_session(&child, file, argv, envp, search_path);
    free(envp);
    if (result != 0) {
        fprintf(stderr, "Hikaru: cannot launch %s (%s)\n", file, strerror(result));
        return false;
    }
    processes->children[processes->count++] = (struct hikaru_child){ .pid = child, .role = role };
    return true;
}

static bool launch_command(struct hikaru_processes *processes, const char *command,
        const char *activation_token, enum hikaru_child_role role) {
    if (processes == NULL || processes->sigchld == NULL || !token_is_basename(command)) {
        if (command != NULL && command[0] != '\0') {
            fprintf(stderr, "Hikaru: refused to launch an invalid command name\n");
        }
        return false;
    }
    char *arguments[] = {(char *)command, NULL};
    return spawn_recorded(processes, command, arguments, true, activation_token, role);
}

bool hikaru_process_launch(struct hikaru_processes *processes, const char *command,
        const char *activation_token) {
    return launch_command(processes, command, activation_token, HIKARU_CHILD_PLAIN);
}

bool hikaru_process_spawn(struct hikaru_processes *processes, const char *command) {
    return hikaru_process_launch(processes, command, NULL);
}

pid_t hikaru_process_start(struct hikaru_processes *processes, const char *command) {
    return launch_command(processes, command, NULL, HIKARU_CHILD_LOCKER) ?
        processes->children[processes->count - 1].pid : -1;
}

static const struct hikaru_child *running_child(struct hikaru_processes *processes, pid_t pid) {
    if (processes == NULL || pid <= 0) {
        return NULL;
    }
    reap_owned(SIGCHLD, processes);
    for (size_t index = 0; index < processes->count; ++index) {
        if (processes->children[index].pid == pid) {
            return &processes->children[index];
        }
    }
    return NULL;
}

bool hikaru_process_running(struct hikaru_processes *processes, pid_t pid) {
    return running_child(processes, pid) != NULL;
}

bool hikaru_process_session_may_capture(struct hikaru_processes *processes, pid_t session) {
    const struct hikaru_child *leader = running_child(processes, session);
    return leader != NULL && leader->role == HIKARU_CHILD_CAPTURE;
}

bool hikaru_process_available(const char *command) {
    char path[1024];
    return find_program(command, path, sizeof(path));
}

bool hikaru_process_spawn_argv(struct hikaru_processes *processes, char *const argv[]) {
    return hikaru_process_launch_argv(processes, argv, NULL);
}

static bool launch_argv(struct hikaru_processes *processes, char *const argv[],
        const char *activation_token, enum hikaru_child_role role) {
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
    return spawn_recorded(processes, argv[0], argv, true, activation_token, role);
}

bool hikaru_process_launch_argv(struct hikaru_processes *processes, char *const argv[],
        const char *activation_token) {
    return launch_argv(processes, argv, activation_token, HIKARU_CHILD_PLAIN);
}

bool hikaru_process_launch_capture(struct hikaru_processes *processes, char *const argv[],
        const char *activation_token) {
    return launch_argv(processes, argv, activation_token, HIKARU_CHILD_CAPTURE);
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
    return spawn_recorded(processes, path, arguments, false, NULL, HIKARU_CHILD_PLAIN);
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
