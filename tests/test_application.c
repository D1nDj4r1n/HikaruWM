#include <assert.h>
#include <errno.h>
#include <ftw.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "hikaru_test_pdeath.h"
#include <sys/wait.h>
#include <unistd.h>

/* Each phase has its own deadline and says which one expired, instead of a
 * single alarm that kills the test without saying what it was waiting for. */
static int64_t now_ms(void) {
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

struct line_reader {
    int fd;
    char buffer[8192];
    size_t used;
    bool eof;
};

/* 1: a line (echoed to stderr), 0: end of file, -1: deadline passed. */
static int read_line(struct line_reader *reader, char *line, size_t size, int64_t deadline) {
    for (;;) {
        char *newline = memchr(reader->buffer, '\n', reader->used);
        if (newline != NULL || (reader->eof && reader->used > 0) || reader->used == sizeof(reader->buffer)) {
            size_t length = newline != NULL ? (size_t)(newline - reader->buffer) + 1 : reader->used;
            const size_t copied = length < size - 1 ? length : size - 1;
            memcpy(line, reader->buffer, copied);
            line[copied] = '\0';
            memmove(reader->buffer, reader->buffer + length, reader->used - length);
            reader->used -= length;
            fputs(line, stderr);
            return 1;
        }
        if (reader->eof) {
            return 0;
        }
        const int64_t left = deadline - now_ms();
        if (left <= 0) {
            return -1;
        }
        struct pollfd fd = { .fd = reader->fd, .events = POLLIN };
        const int ready = poll(&fd, 1, (int)left);
        if (ready < 0 && errno == EINTR) {
            continue;
        }
        assert(ready >= 0);
        if (ready == 0) {
            continue;
        }
        const ssize_t got = read(reader->fd, reader->buffer + reader->used, sizeof(reader->buffer) - reader->used);
        if (got < 0 && errno == EINTR) {
            continue;
        }
        assert(got >= 0);
        if (got == 0) {
            reader->eof = true;
        }
        reader->used += (size_t)got;
    }
}

/* true when the child exited before the deadline; status is filled in. */
static bool wait_child(pid_t child, int *status, int64_t deadline) {
    for (;;) {
        const pid_t result = waitpid(child, status, WNOHANG);
        if (result == child) {
            return true;
        }
        assert(result == 0 || (result < 0 && errno == EINTR));
        if (now_ms() >= deadline) {
            return false;
        }
        struct timespec pause = { .tv_sec = 0, .tv_nsec = 20 * 1000000 };
        nanosleep(&pause, NULL);
    }
}

static _Noreturn void phase_failed(const char *phase) {
    fprintf(stderr, "Hikaru application test: timed out %s\n", phase);
    abort();
}

static void child_lifetime(pid_t parent) {
    assert(hikaru_test_arm_parent_death());
    if (getppid() != parent) {
        _exit(127);
    }
}

static int remove_test_entry(const char *path, const struct stat *metadata, int type, struct FTW *walk) {
    (void)metadata;
    (void)type;
    (void)walk;
    return remove(path);
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "--input-sink") == 0) {
        const char *result_path = getenv("HIKARU_TEST_INPUT_RESULT");
        assert(result_path != NULL);
        char text[64];
        assert(fgets(text, sizeof(text), stdin) != NULL);
        assert(strcmp(text, "hikaru\n") == 0);
        FILE *result = fopen(result_path, "wx");
        assert(result != NULL && fputs(text, result) >= 0 && fclose(result) == 0);
        return 0;
    }
    int argi = 1;
    const bool x11 = argc > 1 && strcmp(argv[1], "--x11") == 0;
    if (x11) {
        argi = 2;
    }
    assert(argc >= argi + 3);
    char *status_end;
    const long expected_exit = strtol(argv[argi + 1], &status_end, 10);
    assert(*status_end == '\0' && status_end != argv[argi + 1] && expected_exit >= 0 && expected_exit <= 255);
    alarm(38);
    char directory[] = "/tmp/hikaru-application-XXXXXX";
    assert(mkdtemp(directory) != NULL);
    assert(setenv("XDG_RUNTIME_DIR", directory, 1) == 0);
    assert(setenv("XDG_CONFIG_HOME", directory, 1) == 0);
    assert(setenv("XDG_CACHE_HOME", directory, 1) == 0);
    assert(setenv("WLR_BACKENDS", "headless", 1) == 0);
    assert(setenv("WLR_RENDERER", "pixman", 1) == 0);
    assert(setenv("WLR_HEADLESS_OUTPUTS", "1", 1) == 0);
    assert(setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1) == 0);
    assert(unsetenv("WAYLAND_SOCKET") == 0);
    /* Isolate from a parent X server. X11 clients wait for Hikaru's XWayland DISPLAY. */
    assert(unsetenv("DISPLAY") == 0);
    if (x11) {
        assert(unsetenv("GDK_BACKEND") == 0);
        assert(unsetenv("QT_QPA_PLATFORM") == 0);
        /* wlroots XWM/libxcb leak on teardown; do not fail the compositor on LSAN. */
        assert(setenv("LSAN_OPTIONS", "detect_leaks=0", 1) == 0);
    } else {
        assert(setenv("GDK_BACKEND", "wayland", 1) == 0);
    }
    int ready_pipe[2], log_pipe[2];
    assert(pipe(ready_pipe) == 0 && pipe(log_pipe) == 0);
    const pid_t parent = getpid();
    pid_t server = fork();
    assert(server >= 0);
    if (server == 0) {
        child_lifetime(parent);
        close(ready_pipe[0]);
        close(log_pipe[0]);
        assert(dup2(ready_pipe[1], STDOUT_FILENO) >= 0);
        assert(dup2(log_pipe[1], STDERR_FILENO) >= 0);
        close(ready_pipe[1]);
        close(log_pipe[1]);
        execl(argv[argi], argv[argi], (char *)NULL);
        _exit(127);
    }
    close(ready_pipe[1]);
    close(log_pipe[1]);
    FILE *ready = fdopen(ready_pipe[0], "r");
    assert(ready != NULL);
    struct line_reader logs = { .fd = log_pipe[0] };
    char line[512];
    assert(fgets(line, sizeof(line), ready) != NULL);
    assert(strncmp(line, "WAYLAND_DISPLAY=", 16) == 0);
    line[strcspn(line, "\n")] = '\0';
    assert(setenv("WAYLAND_DISPLAY", line + 16, 1) == 0);
    fclose(ready);
    if (x11) {
        bool xwayland_display = false;
        const int64_t deadline = now_ms() + 10000;
        int got;
        while ((got = read_line(&logs, line, sizeof(line), deadline)) == 1) {
            static const char prefix[] = "Hikaru: XWayland DISPLAY=";
            static const char ready_prefix[] = "Hikaru: XWayland ready on DISPLAY=";
            const char *display = NULL;
            if (strncmp(line, ready_prefix, sizeof(ready_prefix) - 1) == 0) {
                display = line + sizeof(ready_prefix) - 1;
            } else if (strncmp(line, prefix, sizeof(prefix) - 1) == 0) {
                display = line + sizeof(prefix) - 1;
            }
            if (display != NULL) {
                char name[16];
                size_t n = strcspn(display, " \n");
                assert(n > 0 && n < sizeof(name));
                memcpy(name, display, n);
                name[n] = '\0';
                assert(setenv("DISPLAY", name, 1) == 0);
                xwayland_display = true;
                break;
            }
            if (strstr(line, "XWayland unavailable") != NULL ||
                strstr(line, "built without XWayland") != NULL) {
                break;
            }
        }
        if (got < 0) {
            phase_failed("waiting for the XWayland DISPLAY");
        }
        assert(xwayland_display);
    }
    pid_t application = fork();
    assert(application >= 0);
    if (application == 0) {
        child_lifetime(parent);
        close(log_pipe[0]);
        execvp(argv[argi + 2], &argv[argi + 2]);
        _exit(127);
    }
    bool mapped = false;
    const int64_t map_deadline = now_ms() + 15000;
    int got;
    while ((got = read_line(&logs, line, sizeof(line), map_deadline)) == 1) {
        if (strstr(line, "Hikaru: view ") != NULL && strstr(line, " mapped\n") != NULL) {
            mapped = true;
            break;
        }
        if (strstr(line, "disconnected") != NULL) {
            break;
        }
    }
    if (got < 0) {
        /* Say whether the client died (a missing font, library, or display)
         * or ran without the compositor mapping its window. */
        int early_status = 0;
        const pid_t early = waitpid(application, &early_status, WNOHANG);
        if (early == application && WIFEXITED(early_status)) {
            fprintf(stderr, "Hikaru application test: the application exited with status %d before mapping\n",
                WEXITSTATUS(early_status));
        } else if (early == application && WIFSIGNALED(early_status)) {
            fprintf(stderr, "Hikaru application test: the application died by signal %d before mapping\n",
                WTERMSIG(early_status));
        } else {
            fprintf(stderr, "Hikaru application test: the application is running but no view mapped\n");
        }
        kill(application, SIGKILL);
        kill(server, SIGKILL);
        phase_failed("waiting for the application to map a view");
    }
    kill(application, SIGTERM);
    int application_status;
    if (!wait_child(application, &application_status, now_ms() + 5000)) {
        fprintf(stderr, "Hikaru application test: the application ignored SIGTERM; killing it\n");
        kill(application, SIGKILL);
        assert(waitpid(application, &application_status, 0) == application);
    }
    assert(kill(server, SIGTERM) == 0);
    int server_status;
    const int64_t stop_deadline = now_ms() + 10000;
    while (!wait_child(server, &server_status, now_ms() + 50)) {
        /* Keep draining so a full pipe cannot block the compositor's own exit. */
        while (read_line(&logs, line, sizeof(line), now_ms() + 10) == 1) {
        }
        if (now_ms() >= stop_deadline) {
            kill(server, SIGKILL);
            phase_failed("waiting for the compositor to exit after SIGTERM");
        }
    }
    /* XWayland and its helpers inherit the compositor's stderr and may close it
     * a little later. Print what arrives soon; do not wait for every holder. */
    const int64_t drain_deadline = now_ms() + 2000;
    while (read_line(&logs, line, sizeof(line), drain_deadline) == 1) {
    }
    close(log_pipe[0]);
    assert(nftw(directory, remove_test_entry, 32, FTW_DEPTH | FTW_PHYS) == 0);
    assert(mapped);
    assert(WIFEXITED(server_status) && WEXITSTATUS(server_status) == 0);
    if (WIFEXITED(application_status)) {
        fprintf(stderr, "Application exit status after requested termination: %d (expected %ld)\n",
            WEXITSTATUS(application_status), expected_exit);
    } else if (WIFSIGNALED(application_status)) {
        fprintf(stderr, "Application terminated by signal %d after requested termination\n", WTERMSIG(application_status));
    }
    puts("Real application mapped; client and compositor teardown completed.");
    alarm(0);
    return EXIT_SUCCESS;
}
