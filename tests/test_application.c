#include <assert.h>
#include <ftw.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

static void child_lifetime(pid_t parent) {
    assert(prctl(PR_SET_PDEATHSIG, SIGKILL) == 0);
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
    assert(argc >= 4);
    char *status_end;
    const long expected_exit = strtol(argv[2], &status_end, 10);
    assert(*status_end == '\0' && status_end != argv[2] && expected_exit >= 0 && expected_exit <= 255);
    alarm(20);
    char directory[] = "/tmp/hikaru-application-XXXXXX";
    assert(mkdtemp(directory) != NULL);
    assert(setenv("XDG_RUNTIME_DIR", directory, 1) == 0);
    assert(setenv("XDG_CONFIG_HOME", directory, 1) == 0);
    assert(setenv("XDG_CACHE_HOME", directory, 1) == 0);
    assert(setenv("WLR_BACKENDS", "headless", 1) == 0);
    assert(setenv("WLR_RENDERER", "pixman", 1) == 0);
    assert(setenv("WLR_HEADLESS_OUTPUTS", "1", 1) == 0);
    assert(setenv("GDK_BACKEND", "wayland", 1) == 0);
    assert(setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1) == 0);
    assert(unsetenv("WAYLAND_SOCKET") == 0);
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
        execl(argv[1], argv[1], (char *)NULL);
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
    pid_t application = fork();
    assert(application >= 0);
    if (application == 0) {
        child_lifetime(parent);
        close(log_pipe[0]);
        execvp(argv[3], &argv[3]);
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
        fprintf(stderr, "Application exit status after requested termination: %d\n", WEXITSTATUS(application_status));
    }
    assert((WIFEXITED(application_status) && (WEXITSTATUS(application_status) == 0 || WEXITSTATUS(application_status) == expected_exit)) ||
        (WIFSIGNALED(application_status) && WTERMSIG(application_status) == SIGTERM));
    puts("Real application mapped; client and compositor teardown completed.");
    alarm(0);
    return EXIT_SUCCESS;
}
