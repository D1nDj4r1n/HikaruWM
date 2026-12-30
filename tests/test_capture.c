/* Who may copy the screen (ADR 0030). Keys pressed on a real input adapter
 * start real programs (capture_probe.c), and these ask for copies of a real
 * headless output. */
#include <assert.h>
#include <fcntl.h>
#include "hikaru_evdev.h"
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wlr/backend/headless.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/render/allocator.h>
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_subcompositor.h>

#include "hikaru_input.h"
#include "hikaru_process.h"

struct session {
    hikaru_state core;
    struct wl_display *display;
    struct hikaru_config config;
    struct hikaru_processes processes;
    struct hikaru_output_adapter outputs;
    struct hikaru_shell_adapter shell;
    struct hikaru_input_adapter input;
    struct wlr_keyboard keyboard;
};

/* The test's ends of a probe's pipes. */
struct probe {
    int control;
    int answers;
};

static const struct wlr_keyboard_impl keyboard_impl = { .name = "Hikaru test keyboard" };

static int64_t now_ms(void) {
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static void pump(struct session *session) {
    wl_display_flush_clients(session->display);
    assert(wl_event_loop_dispatch(wl_display_get_event_loop(session->display), 5) >= 0);
}

static void configure(struct session *session, const char *capture) {
    char text[1024];
    assert(snprintf(text, sizeof(text),
        "exec shot hikaru-capture-probe\n"
        "exec wrapped hikaru-capture-wrapper\n"
        "exec left hikaru-capture-leaver\n"
        "exec other hikaru-capture-probe\n"
        "terminal hikaru-capture-probe\n"
        "%s"
        "bind Super+1 exec shot\n"
        "bind Super+2 exec wrapped\n"
        "bind Super+3 exec left\n"
        "bind Super+4 exec other\n"
        "bind Super+5 terminal\n", capture) > 0);
    assert(hikaru_config_parse(&session->config, text));
    assert(hikaru_config_apply_state(&session->config, &session->core));
}

static void key(struct session *session, uint32_t keycode, bool pressed) {
    struct wlr_keyboard_key_event event = {
        .time_msec = 10, .keycode = keycode, .update_state = true,
        .state = pressed ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED
    };
    wlr_keyboard_notify_key(&session->keyboard, &event);
}

/* Pipes for the next probe that starts, which finds its ends by number. */
static struct probe open_probe(int ends[2]) {
    int control[2], answers[2];
    char number[16];
    assert(pipe(control) == 0 && pipe(answers) == 0);
    assert(fcntl(control[1], F_SETFD, FD_CLOEXEC) == 0 && fcntl(answers[0], F_SETFD, FD_CLOEXEC) == 0);
    assert(snprintf(number, sizeof(number), "%d", control[0]) > 0 && setenv("HIKARU_TEST_CONTROL", number, 1) == 0);
    assert(snprintf(number, sizeof(number), "%d", answers[1]) > 0 && setenv("HIKARU_TEST_ANSWERS", number, 1) == 0);
    ends[0] = control[0];
    ends[1] = answers[1];
    return (struct probe){ .control = control[1], .answers = answers[0] };
}

static struct probe start_by_key(struct session *session, uint32_t keycode) {
    int ends[2];
    const struct probe probe = open_probe(ends);
    /* Others may end at any moment, so not the count but the last entry
     * tells that something was started. */
    const struct hikaru_processes *processes = &session->processes;
    const pid_t last = processes->count > 0 ? processes->children[processes->count - 1].pid : -1;
    key(session, KEY_LEFTMETA, true);
    key(session, keycode, true);
    key(session, keycode, false);
    key(session, KEY_LEFTMETA, false);
    assert(processes->count > 0 && processes->children[processes->count - 1].pid != last);
    close(ends[0]);
    close(ends[1]);
    return probe;
}

/* As from a shell, or by a program that puts it into a session of its own. */
static struct probe start_by_hand(bool own_session, pid_t *child) {
    int ends[2];
    const struct probe probe = open_probe(ends);
    *child = fork();
    assert(*child >= 0);
    if (*child == 0) {
        if (own_session) {
            assert(setsid() >= 0);
        }
        assert(setenv("HIKARU_CAPTURE", "1", 1) == 0);
        execlp("hikaru-capture-probe", "hikaru-capture-probe", (char *)NULL);
        _exit(127);
    }
    close(ends[0]);
    close(ends[1]);
    return probe;
}

/* Whether the probe gets what it asks for: see capture_probe.c. */
static bool gets(struct session *session, const struct probe *probe, char what) {
    assert(write(probe->control, &what, 1) == 1);
    const int64_t deadline = now_ms() + 5000;
    struct pollfd answer = { .fd = probe->answers, .events = POLLIN };
    while (poll(&answer, 1, 0) == 0) {
        assert(now_ms() < deadline);
        pump(session);
    }
    char byte;
    assert(read(probe->answers, &byte, 1) == 1 && (byte == 'y' || byte == 'n'));
    return byte == 'y';
}

/* Whether the probe gets a copy of the screen now. */
static bool copies(struct session *session, const struct probe *probe) {
    return gets(session, probe, 'c');
}

static void end_probe(struct probe *probe) {
    close(probe->control);
    close(probe->answers);
}

static void reap(struct session *session, pid_t child) {
    const int64_t deadline = now_ms() + 5000;
    int status;
    pid_t done;
    while ((done = waitpid(child, &status, WNOHANG)) == 0) {
        assert(now_ms() < deadline);
        pump(session);
    }
    assert(done == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

static void test_named_commands(struct session *session) {
    configure(session, "capture shot wrapped left\n");
    struct probe shot = start_by_key(session, KEY_1);
    assert(copies(session, &shot) && copies(session, &shot));
    struct probe wrapped = start_by_key(session, KEY_2);
    assert(copies(session, &wrapped));
    /* Everybody else, while the two above run and may. */
    struct probe other = start_by_key(session, KEY_4);
    assert(!copies(session, &other) && !copies(session, &other));
    struct probe terminal = start_by_key(session, KEY_5);
    assert(!copies(session, &terminal));
    pid_t shell, session_leader;
    struct probe by_hand = start_by_hand(false, &shell);
    assert(!copies(session, &by_hand));
    struct probe own_session = start_by_hand(true, &session_leader);
    assert(!copies(session, &own_session));
    /* It outlives the program that the key started. */
    struct probe left = start_by_key(session, KEY_3);
    assert(!copies(session, &left));

    /* Nobody while the session is locked, not even with a frame from before. */
    struct hikaru_change_set changes;
    assert(gets(session, &shot, 'f'));
    assert(hikaru_state_set_lock(&session->core, HIKARU_LOCK_LOCKING, &changes));
    hikaru_shell_reconcile(&session->shell, &changes);
    assert(!gets(session, &shot, 'p') && !copies(session, &shot));
    assert(hikaru_state_set_lock(&session->core, HIKARU_LOCK_NORMAL, &changes));
    hikaru_shell_reconcile(&session->shell, &changes);
    assert(copies(session, &shot));

    /* A new configuration counts at once, for programs that run already. */
    assert(gets(session, &shot, 'f'));
    configure(session, "capture off\n");
    assert(!gets(session, &shot, 'p') && !copies(session, &shot) && !copies(session, &by_hand));
    configure(session, "capture any\n");
    assert(copies(session, &shot) && copies(session, &other) && copies(session, &by_hand));
    configure(session, "capture shot\n");
    assert(copies(session, &shot) && !copies(session, &other) && !copies(session, &by_hand));

    struct probe *all[] = { &shot, &wrapped, &other, &terminal, &by_hand, &own_session, &left };
    for (size_t index = 0; index < sizeof(all) / sizeof(all[0]); ++index) {
        end_probe(all[index]);
    }
    reap(session, shell);
    reap(session, session_leader);
}

static void test_off_and_default(struct session *session) {
    configure(session, "capture off\n");
    struct probe shot = start_by_key(session, KEY_1);
    assert(!copies(session, &shot));
    end_probe(&shot);
    configure(session, "");
    pid_t shell;
    struct probe by_hand = start_by_hand(false, &shell);
    assert(copies(session, &by_hand));
    end_probe(&by_hand);
    reap(session, shell);
}

static void install(const char *directory, const char *name, const char *script) {
    char path[256];
    assert(snprintf(path, sizeof(path), "%s/%s", directory, name) > 0);
    FILE *file = fopen(path, "w");
    assert(file != NULL && fputs(script, file) >= 0 && fclose(file) == 0 && chmod(path, 0700) == 0);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    alarm(25);
    char directory[] = "/tmp/hikaru-capture-XXXXXX";
    assert(mkdtemp(directory) != NULL && setenv("XDG_RUNTIME_DIR", directory, 1) == 0);
    assert(unsetenv("WAYLAND_SOCKET") == 0 && unsetenv("HIKARU_CAPTURE") == 0);
    char path[4096], search[8192];
    char *probe_path = realpath(argv[1], NULL);
    assert(probe_path != NULL && snprintf(path, sizeof(path), "%s/hikaru-capture-probe", directory) > 0);
    assert(symlink(probe_path, path) == 0);
    free(probe_path);
    install(directory, "hikaru-capture-wrapper", "#!/bin/sh\nhikaru-capture-probe\n");
    install(directory, "hikaru-capture-leaver", "#!/bin/sh\n( sleep 0.3; exec hikaru-capture-probe ) &\nexit 0\n");
    assert(snprintf(search, sizeof(search), "%s:%s", directory, getenv("PATH")) > 0 && setenv("PATH", search, 1) == 0);

    static struct session session;
    hikaru_state_init(&session.core);
    configure(&session, "");
    session.display = wl_display_create();
    assert(session.display != NULL);
    struct wl_event_loop *loop = wl_display_get_event_loop(session.display);
    assert(hikaru_processes_init(&session.processes, loop));
    struct wlr_backend *backend = wlr_headless_backend_create(loop);
    struct wlr_renderer *renderer = wlr_pixman_renderer_create();
    assert(backend != NULL && renderer != NULL && wlr_renderer_init_wl_display(renderer, session.display));
    struct wlr_allocator *allocator = wlr_allocator_autocreate(backend, renderer);
    assert(allocator != NULL);
    assert(hikaru_output_adapter_init(&session.outputs, &session.core, session.display, backend, allocator, renderer));
    struct wlr_compositor *compositor = wlr_compositor_create(session.display, 6, renderer);
    struct wlr_seat *seat = wlr_seat_create(session.display, "seat0");
    assert(compositor != NULL && seat != NULL && wlr_subcompositor_create(session.display) != NULL);
    assert(hikaru_shell_init(&session.shell, &session.core, session.display, compositor, seat, &session.outputs));
    session.shell.processes = &session.processes;
    assert(hikaru_input_init(&session.input, &session.shell, backend, &session.config, &session.processes));
    assert(wlr_backend_start(backend) && wlr_headless_add_output(backend, 320, 240) != NULL);
    wlr_keyboard_init(&session.keyboard, &keyboard_impl, "Hikaru test keyboard");
    wl_signal_emit_mutable(&backend->events.new_input, &session.keyboard.base);
    const char *socket = wl_display_add_socket_auto(session.display);
    assert(socket != NULL && setenv("WAYLAND_DISPLAY", socket, 1) == 0);

    test_named_commands(&session);
    test_off_and_default(&session);

    const int64_t deadline = now_ms() + 5000;
    while (session.processes.count > 0 || session.core.client_count > 0) {
        assert(now_ms() < deadline);
        pump(&session);
    }
    wl_display_destroy_clients(session.display);
    wlr_keyboard_finish(&session.keyboard);
    hikaru_input_finish(&session.input);
    hikaru_shell_finish(&session.shell);
    hikaru_processes_finish(&session.processes);
    wlr_seat_destroy(seat);
    hikaru_output_adapter_finish(&session.outputs);
    wlr_backend_destroy(backend);
    wlr_allocator_destroy(allocator);
    wlr_renderer_destroy(renderer);
    wl_display_destroy(session.display);
    hikaru_output_adapter_destroy_scene(&session.outputs);
    const char *names[] = { "hikaru-capture-probe", "hikaru-capture-wrapper", "hikaru-capture-leaver" };
    for (size_t index = 0; index < sizeof(names) / sizeof(names[0]); ++index) {
        assert(snprintf(path, sizeof(path), "%s/%s", directory, names[index]) > 0 && unlink(path) == 0);
    }
    rmdir(directory);
    puts("Only the named commands, started by their key, copied the screen.");
    return 0;
}
