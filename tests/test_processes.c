#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hikaru_test_pdeath.h"
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wayland-server-core.h>

#include "hikaru_process.h"

static int64_t now_ms(void) {
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static void drain(struct wl_event_loop *loop, struct hikaru_processes *processes) {
    const int64_t deadline = now_ms() + 5000;
    while (processes->count > 0) {
        assert(now_ms() < deadline);
        assert(wl_event_loop_dispatch(loop, 10) >= 0);
    }
}

static void pause_briefly(void) {
    const struct timespec pause = {.tv_nsec = 5000000};
    nanosleep(&pause, NULL);
}

static void probe_child(void) {
    assert(hikaru_test_arm_parent_death());
    assert(getppid() == (pid_t)strtol(getenv("HIKARU_TEST_PARENT"), NULL, 10));
    alarm(10);
    sigset_t mask;
    assert(sigprocmask(SIG_SETMASK, NULL, &mask) == 0);
    const int signals[] = {SIGINT, SIGTERM, SIGHUP, SIGPIPE, SIGCHLD};
    for (size_t index = 0; index < sizeof(signals) / sizeof(signals[0]); ++index) {
        struct sigaction action;
        assert(sigismember(&mask, signals[index]) == 0);
        assert(sigaction(signals[index], NULL, &action) == 0 && action.sa_handler == SIG_DFL);
    }
    const int ready = atoi(getenv("HIKARU_TEST_READY_FD"));
    const int release = atoi(getenv("HIKARU_TEST_RELEASE_FD"));
    /* The locker, and a program that may copy the screen, are each alone in
     * a session. Everything else shares ours. */
    const char *locker = getenv("HIKARU_LOCKER");
    const char *capture = getenv("HIKARU_CAPTURE");
    assert(locker == NULL || (strcmp(locker, "1") == 0 && capture == NULL));
    assert(capture == NULL || strcmp(capture, "1") == 0);
    assert((getsid(0) == getpid()) == (locker != NULL || capture != NULL));
    assert(write(ready, locker != NULL ? "l" : capture != NULL ? "c" : "r", 1) == 1);
    if (strcmp(getenv("HIKARU_TEST_HOLD"), "yes") == 0) {
        char byte;
        assert(read(release, &byte, 1) == 1);
    }
    _exit(0);
}

static void test_available(void) {
    assert(hikaru_process_available("hikaru-process-probe") && hikaru_process_available("sh"));
    assert(hikaru_process_available("/bin/sh") && !hikaru_process_available("/bin"));
    assert(!hikaru_process_available("hikaru-test-command-does-not-exist"));
    assert(!hikaru_process_available("/hikaru-test-command-does-not-exist"));
    assert(!hikaru_process_available("") && !hikaru_process_available(NULL));
}

static char next_answer(int ready) {
    const int64_t deadline = now_ms() + 5000;
    char byte = 0;
    while (read(ready, &byte, 1) != 1) {
        assert(now_ms() < deadline && (errno == EAGAIN || errno == EINTR));
        pause_briefly();
    }
    return byte;
}

/* A program that may copy the screen is known by its session, and only while
 * it runs. */
static void test_capture_session(struct hikaru_processes *processes, int ready, int release) {
    assert(processes->count == 0 && setenv("HIKARU_TEST_HOLD", "yes", 1) == 0);
    char *probe[] = {"hikaru-process-probe", NULL};
    assert(hikaru_process_launch_argv(processes, probe, NULL) && processes->count == 1);
    const pid_t plain = processes->children[0].pid;
    assert(next_answer(ready) == 'r');
    assert(hikaru_process_launch_capture(processes, probe, "token") && processes->count == 2);
    const pid_t capture = processes->children[1].pid;
    assert(next_answer(ready) == 'c' && getsid(capture) == capture);
    assert(hikaru_process_session_may_capture(processes, capture));
    assert(!hikaru_process_session_may_capture(processes, plain));
    assert(!hikaru_process_session_may_capture(processes, getsid(plain)));
    assert(!hikaru_process_session_may_capture(processes, -1) && !hikaru_process_session_may_capture(processes, 0));
    const pid_t locker = hikaru_process_start(processes, "hikaru-process-probe");
    assert(next_answer(ready) == 'l' && !hikaru_process_session_may_capture(processes, locker));
    assert(kill(capture, SIGKILL) == 0);
    const int64_t deadline = now_ms() + 5000;
    while (hikaru_process_session_may_capture(processes, capture)) {
        assert(now_ms() < deadline);
        pause_briefly();
    }
    assert(write(release, "xx", 2) == 2);
    char *invalid[] = {"/bin/sh", NULL};
    assert(!hikaru_process_launch_capture(processes, invalid, NULL));
}

/* A locked session needs its locker however many programs still run. */
static void test_locker_finds_room(struct hikaru_processes *processes, int ready) {
    assert(processes->count == HIKARU_MAX_CHILDREN);
    const pid_t locker = hikaru_process_start(processes, "hikaru-process-probe");
    assert(locker > 0 && hikaru_process_running(processes, locker) && !hikaru_process_running(processes, -1));
    assert(next_answer(ready) == 'l' && getsid(locker) == locker);
    assert(!hikaru_process_spawn(processes, "hikaru-process-probe"));
    assert(kill(locker, SIGKILL) == 0);
    const int64_t deadline = now_ms() + 5000;
    while (hikaru_process_running(processes, locker)) {
        assert(now_ms() < deadline);
        pause_briefly();
    }
    assert(processes->count == HIKARU_MAX_CHILDREN);
    assert(hikaru_process_start(processes, "hikaru-test-command-does-not-exist") == -1);
    assert(hikaru_process_start(processes, "/bin/true") == -1);
}

int main(int argc, char **argv) {
    assert(argc == 1);
    if (getenv("HIKARU_TEST_CHILD") != NULL) probe_child();
    alarm(20);
    char directory[] = "/tmp/hikaru-processes-XXXXXX";
    assert(mkdtemp(directory) != NULL);
    char *executable = realpath(argv[0], NULL);
    assert(executable != NULL);
    char path[512];
    assert(snprintf(path, sizeof(path), "%s/hikaru-process-probe", directory) > 0);
    assert(symlink(executable, path) == 0);
    free(executable);
    char search[8192];
    int length = snprintf(search, sizeof(search), "%s:%s", directory, getenv("PATH"));
    assert(length > 0 && (size_t)length < sizeof(search) && setenv("PATH", search, 1) == 0);
    int ready[2], release[2];
    assert(pipe(ready) == 0 && pipe(release) == 0);
    assert(fcntl(ready[0], F_SETFL, O_NONBLOCK) == 0);
    assert(fcntl(ready[0], F_SETFD, FD_CLOEXEC) == 0);
    assert(fcntl(release[1], F_SETFD, FD_CLOEXEC) == 0);
    char descriptor[32];
    assert(snprintf(descriptor, sizeof(descriptor), "%d", ready[1]) > 0);
    assert(setenv("HIKARU_TEST_READY_FD", descriptor, 1) == 0);
    assert(snprintf(descriptor, sizeof(descriptor), "%d", release[0]) > 0);
    assert(setenv("HIKARU_TEST_RELEASE_FD", descriptor, 1) == 0);
    assert(snprintf(descriptor, sizeof(descriptor), "%ld", (long)getpid()) > 0);
    assert(setenv("HIKARU_TEST_PARENT", descriptor, 1) == 0);
    assert(setenv("HIKARU_TEST_CHILD", "yes", 1) == 0 && setenv("HIKARU_TEST_HOLD", "no", 1) == 0);
    test_available();
    struct wl_event_loop *loop = wl_event_loop_create();
    struct hikaru_processes processes;
    assert(loop != NULL && hikaru_processes_init(&processes, loop));

    /* An unrelated owner must retain the wait status of its own child. */
    pid_t unrelated = fork();
    assert(unrelated >= 0);
    if (unrelated == 0) _exit(23);
    assert(!hikaru_process_spawn(&processes, ""));
    assert(!hikaru_process_spawn(&processes, "/bin/true"));
    assert(!hikaru_process_spawn(&processes, "true argument"));
    assert(!hikaru_process_spawn(&processes, "true\targument"));
    assert(!hikaru_process_spawn(&processes, "hikaru-test-command-does-not-exist"));
    assert(processes.count == 0);
    char *argv_ok[] = {"true", "literal-token", NULL};
    char *argv_slash[] = {"true", "a/b", NULL};
    char *argv_subst[] = {"true", "$(id)", NULL};
    assert(!hikaru_process_spawn_argv(&processes, argv_slash));
    assert(!hikaru_process_spawn_argv(&processes, argv_subst));
    assert(!hikaru_process_spawn_path(&processes, "true"));
    assert(!hikaru_process_spawn_path(&processes, "/tmp/../bin/true"));
    assert(hikaru_process_spawn_argv(&processes, argv_ok));
    /* Linux keeps true(1) in /bin; FreeBSD keeps it in /usr/bin. */
    const char *true_path = access("/bin/true", X_OK) == 0 ? "/bin/true" : "/usr/bin/true";
    assert(hikaru_process_spawn_path(&processes, true_path));
    drain(loop, &processes);
    assert(processes.count == 0);
    /* Parent dispositions and blocked signals must not leak into exec. */
    struct sigaction ignored = {.sa_handler = SIG_IGN}, old_int, old_pipe;
    sigemptyset(&ignored.sa_mask);
    assert(sigaction(SIGINT, &ignored, &old_int) == 0);
    assert(sigaction(SIGPIPE, &ignored, &old_pipe) == 0);
    sigset_t blocked, old_mask;
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGTERM);
    assert(sigprocmask(SIG_BLOCK, &blocked, &old_mask) == 0);
    assert(hikaru_process_spawn(&processes, "hikaru-process-probe"));
    drain(loop, &processes);
    char byte;
    assert(read(ready[0], &byte, 1) == 1 && byte == 'r');
    assert(sigprocmask(SIG_SETMASK, &old_mask, NULL) == 0);
    assert(sigaction(SIGINT, &old_int, NULL) == 0 && sigaction(SIGPIPE, &old_pipe, NULL) == 0);
    int status;
    assert(waitpid(unrelated, &status, 0) == unrelated);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 23);

    test_capture_session(&processes, ready[0], release[1]);
    drain(loop, &processes);

    /* Full capacity consists of real live children. Spawn and the Wayland
     * loop remain responsive until the test explicitly releases them. */
    assert(setenv("HIKARU_TEST_HOLD", "yes", 1) == 0);
    for (size_t index = 0; index < HIKARU_MAX_CHILDREN; ++index) {
        assert(hikaru_process_spawn(&processes, "hikaru-process-probe"));
    }
    assert(processes.count == HIKARU_MAX_CHILDREN);
    assert(!hikaru_process_spawn(&processes, "hikaru-process-probe"));
    assert(wl_event_loop_dispatch(loop, 0) >= 0 && processes.count == HIKARU_MAX_CHILDREN);
    const int64_t deadline = now_ms() + 5000;
    size_t observed = 0;
    while (observed < HIKARU_MAX_CHILDREN) {
        assert(now_ms() < deadline);
        char bytes[HIKARU_MAX_CHILDREN];
        ssize_t size = read(ready[0], bytes, sizeof(bytes));
        if (size > 0) observed += (size_t)size;
        else assert(size < 0 && (errno == EAGAIN || errno == EINTR));
        assert(wl_event_loop_dispatch(loop, 2) >= 0);
    }
    test_locker_finds_room(&processes, ready[0]);
    char releases[HIKARU_MAX_CHILDREN];
    memset(releases, 'x', sizeof(releases));
    assert(write(release[1], releases, sizeof(releases)) == sizeof(releases));
    drain(loop, &processes);
    assert(hikaru_process_spawn(&processes, "hikaru-process-probe"));
    const pid_t survivor = processes.children[0].pid;
    hikaru_processes_finish(&processes);
    assert(processes.count == 0 && processes.sigchld == NULL);
    assert(kill(survivor, 0) == 0 && !hikaru_process_spawn(&processes, "hikaru-process-probe"));
    assert(write(release[1], "x", 1) == 1);
    assert(waitpid(survivor, &status, 0) == survivor && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    hikaru_processes_finish(&processes);
    wl_event_loop_destroy(loop);
    close(ready[0]); close(ready[1]); close(release[0]); close(release[1]);
    assert(unlink(path) == 0 && rmdir(directory) == 0);
    return 0;
}
