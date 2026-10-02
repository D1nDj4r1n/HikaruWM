#include <assert.h>
#include <ftw.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hikaru_test_pdeath.h"
#include <sys/wait.h>
#include <unistd.h>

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
    alarm(25);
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
    FILE *logs = fdopen(log_pipe[0], "r");
    assert(ready != NULL && logs != NULL);
    char line[512];
    assert(fgets(line, sizeof(line), ready) != NULL);
    assert(strncmp(line, "WAYLAND_DISPLAY=", 16) == 0);
    line[strcspn(line, "\n")] = '\0';
    assert(setenv("WAYLAND_DISPLAY", line + 16, 1) == 0);
    fclose(ready);
    if (x11) {
        bool xwayland_display = false;
        while (fgets(line, sizeof(line), logs) != NULL) {
            fputs(line, stderr);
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
    while (fgets(line, sizeof(line), logs) != NULL) {
        fputs(line, stderr);
        if (strstr(line, "Hikaru: view ") != NULL && strstr(line, " mapped\n") != NULL) {
            mapped = true;
            break;
        }
        if (strstr(line, "disconnected") != NULL) {
            break;
        }
    }
    kill(application, SIGTERM);
    int application_status;
    assert(waitpid(application, &application_status, 0) == application);
    assert(kill(server, SIGTERM) == 0);
    while (fgets(line, sizeof(line), logs) != NULL) fputs(line, stderr);
    fclose(logs);
    int server_status;
    assert(waitpid(server, &server_status, 0) == server);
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
