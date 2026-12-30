#include <assert.h>
#include <drm_fourcc.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hikaru_test_pdeath.h"
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wlr/backend/headless.h>
#include <wlr/render/allocator.h>
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_session_lock_v1.h>
#include <wlr/types/wlr_subcompositor.h>

#include "hikaru_lock.h"
#include "hikaru_process.h"

struct presentation_hold {
    struct wl_listener present;
    struct hikaru_output_binding *binding;
    uint32_t sequence;
    bool received;
};

struct pixel_probe {
    struct wl_listener commit;
    hikaru_state *core;
    unsigned normal_frames;
    unsigned protected_frames;
};

static int64_t now_ms(void) {
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static void pump(struct wl_display *display) {
    wl_display_flush_clients(display);
    assert(wl_event_loop_dispatch(wl_display_get_event_loop(display), 5) >= 0);
}

static void capture_present(struct wl_listener *listener, void *data) {
    struct presentation_hold *hold = wl_container_of(listener, hold, present);
    const struct wlr_output_event_present *event = data;
    if (hold->binding->protected_pending && event->presented &&
        event->commit_seq == hold->binding->protected_commit_seq) {
        hold->sequence = event->commit_seq;
        hold->received = true;
    }
}

static void deliver_present(struct presentation_hold *hold, uint32_t sequence, bool presented) {
    struct wlr_output_event_present event = {
        .output = hold->binding->output, .commit_seq = sequence, .presented = presented
    };
    hold->binding->present.notify(&hold->binding->present, &event);
}

static void inspect_pixels(struct wl_listener *listener, void *data) {
    struct pixel_probe *probe = wl_container_of(listener, probe, commit);
    const struct wlr_output_event_commit *event = data;
    if (!(event->state->committed & WLR_OUTPUT_STATE_BUFFER)) {
        return;
    }
    void *pixels;
    uint32_t format;
    size_t stride;
    assert(wlr_buffer_begin_data_ptr_access(event->state->buffer, WLR_BUFFER_DATA_PTR_ACCESS_READ,
        &pixels, &format, &stride));
    assert(format == DRM_FORMAT_XRGB8888 || format == DRM_FORMAT_ARGB8888);
    assert(stride >= 4);
    uint32_t pixel;
    memcpy(&pixel, pixels, sizeof(pixel));
    const bool ordinary_red = ((pixel >> 16) & 0xff) > 240 && (pixel & 0xffff) == 0;
    if (probe->core->lock == HIKARU_LOCK_NORMAL) {
        assert(ordinary_red);
        probe->normal_frames += 1;
    } else {
        assert(!ordinary_red);
        probe->protected_frames += 1;
    }
    wlr_buffer_end_data_ptr_access(event->state->buffer);
}

static pid_t spawn_locker(const char *executable, bool blank, int *ready_fd, int *release_fd) {
    int ready[2], release[2];
    assert(pipe(ready) == 0 && pipe(release) == 0);
    const pid_t parent = getpid();
    const pid_t child = fork();
    assert(child >= 0);
    if (child == 0) {
        assert(hikaru_test_arm_parent_death());
        if (getppid() != parent) _exit(127);
        close(ready[0]);
        close(release[1]);
        assert(dup2(ready[1], STDOUT_FILENO) >= 0);
        close(ready[1]);
        char descriptor[32];
        assert(snprintf(descriptor, sizeof(descriptor), "%d", release[0]) > 0);
        execl(executable, executable, blank ? "--blank-client" : "--presentation-client", descriptor, (char *)NULL);
        _exit(127);
    }
    close(ready[1]);
    close(release[0]);
    assert(fcntl(ready[0], F_SETFL, O_NONBLOCK) == 0);
    *ready_fd = ready[0];
    *release_fd = release[1];
    return child;
}

static void expect_locker_ready(struct wl_display *display, int ready_fd) {
    const int64_t deadline = now_ms() + 3000;
    struct pollfd ready = {.fd = ready_fd, .events = POLLIN};
    while (poll(&ready, 1, 0) == 0) {
        assert(now_ms() < deadline);
        pump(display);
    }
    char line[32] = {0};
    assert(read(ready_fd, line, sizeof(line) - 1) == 7 && strcmp(line, "LOCKED\n") == 0);
    close(ready_fd);
}

static void finish_locker(struct wl_display *display, pid_t child, int release_fd) {
    assert(write(release_fd, "x", 1) == 1);
    close(release_fd);
    const int64_t deadline = now_ms() + 3000;
    int status = 0;
    pid_t waited;
    while ((waited = waitpid(child, &status, WNOHANG)) == 0) {
        assert(now_ms() < deadline);
        pump(display);
    }
    assert(waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

static bool all_surfaces_mapped(struct hikaru_lock_adapter *lock, int count) {
    if (lock->lock == NULL || wl_list_length(&lock->lock->surfaces) != count) {
        return false;
    }
    struct wlr_session_lock_surface_v1 *surface;
    wl_list_for_each(surface, &lock->lock->surfaces, link) {
        if (!surface->surface->mapped) return false;
    }
    return true;
}

/* The locker Hikaru starts, by name, as a program on PATH. It inherits the
 * reading end of the pipe and unlocks after a byte in it. */
static void install_locker(const char *directory, const char *executable, const char *name, int release[2]) {
    char path[256];
    assert(pipe(release) == 0 && fcntl(release[1], F_SETFD, FD_CLOEXEC) == 0);
    assert(snprintf(path, sizeof(path), "%s/%s", directory, name) > 0);
    FILE *script = fopen(path, "w");
    assert(script != NULL);
    assert(fprintf(script, "#!/bin/sh\nexec '%s' --presentation-client %d > /dev/null\n",
        executable, release[0]) > 0);
    assert(fclose(script) == 0 && chmod(path, 0700) == 0);
    char search[4096];
    const int length = snprintf(search, sizeof(search), "%s:%s", directory, getenv("PATH"));
    assert(length > 0 && (size_t)length < sizeof(search) && setenv("PATH", search, 1) == 0);
}

/* The lock client dies while one output has yet to show its protected frame.
 * A client that began the lock by itself takes it along then, and the session
 * opens. Not when Hikaru began it, nor when Hikaru was asked for it since.
 * The lock completes without a locker, and the next is not waited for. */
static void test_locker_dies_while_locking(struct wl_display *display, struct hikaru_lock_adapter *lock,
        struct hikaru_output_adapter *outputs, struct presentation_hold *hold, struct hikaru_output_binding *other,
        const char *executable, bool client_begins, int release_fd) {
    hikaru_state *core = lock->shell->core;
    int client_ready = -1, client_release = -1;
    pid_t client = -1;
    hold->received = false;
    int64_t deadline = now_ms() + 3000;
    if (client_begins) {
        client = spawn_locker(executable, false, &client_ready, &client_release);
        while (lock->lock == NULL) {
            assert(now_ms() < deadline);
            pump(display);
        }
        assert(core->lock == HIKARU_LOCK_LOCKING && lock->locker_pid <= 0);
    }
    assert(hikaru_lock_request(lock, "test") && core->lock == HIKARU_LOCK_LOCKING);
    assert(!outputs->content->node.enabled && (lock->lock != NULL) == client_begins);
    deadline = now_ms() + 3000;
    while (!hold->received || !hikaru_output_is_protected(other) || !all_surfaces_mapped(lock, 2)) {
        assert(now_ms() < deadline);
        pump(display);
    }
    assert(core->lock == HIKARU_LOCK_LOCKING && !lock->locked_event_sent);
    const pid_t first = client_begins ? client : lock->locker_pid;
    assert(first > 0 && kill(first, SIGKILL) == 0);
    if (client_begins) {
        assert(waitpid(client, NULL, 0) == client);
        close(client_ready);
        close(client_release);
    }
    deadline = now_ms() + 3000;
    while (lock->lock != NULL) {
        assert(now_ms() < deadline);
        pump(display);
    }
    assert(core->lock == HIKARU_LOCK_LOCKING && !outputs->content->node.enabled);
    deadline = now_ms() + 3000;
    while (core->lock != HIKARU_LOCK_LOCKED) {
        assert(now_ms() < deadline);
        if (hold->received) {
            hold->received = false;
            deliver_present(hold, hold->sequence, true);
        }
        pump(display);
    }
    deadline = now_ms() + 3000;
    while (lock->lock == NULL) {
        assert(now_ms() < deadline && core->lock == HIKARU_LOCK_LOCKED);
        pump(display);
    }
    assert(lock->locker_pid != first && lock->locked_event_sent && !all_surfaces_mapped(lock, 2));
    assert(write(release_fd, "x", 1) == 1);
    deadline = now_ms() + 3000;
    while (core->lock != HIKARU_LOCK_NORMAL || lock->shell->processes->count > 0) {
        assert(now_ms() < deadline);
        pump(display);
    }
    assert(outputs->content->node.enabled && lock->locker_pid <= 0);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    alarm(14);
    char directory[] = "/tmp/hikaru-lock-present-XXXXXX";
    assert(mkdtemp(directory) != NULL && setenv("XDG_RUNTIME_DIR", directory, 1) == 0);
    assert(unsetenv("WAYLAND_SOCKET") == 0);
    hikaru_state core;
    hikaru_state_init(&core);
    struct wl_display *display = wl_display_create();
    assert(display != NULL);
    struct wlr_backend *backend = wlr_headless_backend_create(wl_display_get_event_loop(display));
    struct wlr_renderer *renderer = wlr_pixman_renderer_create();
    assert(backend != NULL && renderer != NULL && wlr_renderer_init_wl_display(renderer, display));
    struct wlr_allocator *allocator = wlr_allocator_autocreate(backend, renderer);
    assert(allocator != NULL);
    struct hikaru_output_adapter outputs;
    assert(hikaru_output_adapter_init(&outputs, &core, display, backend, allocator, renderer));
    struct wlr_compositor *compositor = wlr_compositor_create(display, 6, renderer);
    struct wlr_seat *seat = wlr_seat_create(display, "seat0");
    assert(compositor != NULL && seat != NULL && wlr_subcompositor_create(display) != NULL);
    struct hikaru_shell_adapter shell;
    assert(hikaru_shell_init(&shell, &core, display, compositor, seat, &outputs));
    struct hikaru_lock_adapter lock;
    assert(hikaru_lock_init(&lock, &shell));
    shell.lock = &lock;
    assert(wlr_backend_start(backend));
    struct wlr_output *first = wlr_headless_add_output(backend, 320, 240);
    struct wlr_output *second = wlr_headless_add_output(backend, 400, 300);
    assert(first != NULL && second != NULL);
    struct hikaru_output_binding *left = hikaru_output_binding_from_wlr(&outputs, first);
    struct hikaru_output_binding *right = hikaru_output_binding_from_wlr(&outputs, second);
    assert(left != NULL && right != NULL);
    /* Simulate ordinary content, including a late auxiliary surface, outside
     * the per-view policy. The shared content parent must still hide it. */
    const float red[] = {1.0f, 0.0f, 0.0f, 1.0f};
    struct wlr_scene_rect *ordinary = wlr_scene_rect_create(outputs.content, 1600, 900, red);
    assert(ordinary != NULL);
    struct pixel_probe probe = {.core = &core, .commit.notify = inspect_pixels};
    wl_signal_add(&first->events.commit, &probe.commit);
    int64_t deadline = now_ms() + 3000;
    while (probe.normal_frames == 0) {
        assert(now_ms() < deadline);
        pump(display);
    }
    const char *socket_name = wl_display_add_socket_auto(display);
    assert(socket_name != NULL && setenv("WAYLAND_DISPLAY", socket_name, 1) == 0);
    struct presentation_hold hold = {.binding = right, .present.notify = capture_present};
    wl_list_remove(&right->present.link);
    wl_list_init(&right->present.link);
    wl_signal_add(&second->events.present, &hold.present);
    int ready_fd, release_fd;
    pid_t child = spawn_locker(argv[1], false, &ready_fd, &release_fd);
    deadline = now_ms() + 3000;
    while (!hold.received || !hikaru_output_is_protected(left) || !all_surfaces_mapped(&lock, 2)) {
        assert(now_ms() < deadline);
        pump(display);
    }
    assert(core.lock == HIKARU_LOCK_LOCKING && !lock.locked_event_sent);
    assert(!outputs.content->node.enabled && !hikaru_output_is_protected(right));
    assert(first->software_cursor_locks > 0 && second->software_cursor_locks > 0);
    struct wlr_scene_rect *late = wlr_scene_rect_create(outputs.content, 1600, 900, red);
    assert(late != NULL);
    int x, y;
    assert(!wlr_scene_node_coords(&late->node, &x, &y));
    /* Even expiry of the blank-fallback wait cannot acknowledge an unpresented output. */
    deadline = now_ms() + 3000;
    while (!lock.fallback_ready) {
        assert(now_ms() < deadline);
        pump(display);
    }
    assert(core.lock == HIKARU_LOCK_LOCKING && !lock.locked_event_sent);
    const uint32_t discarded = hold.sequence;
    deliver_present(&hold, discarded - 1, true);
    assert(!lock.locked_event_sent);
    deliver_present(&hold, discarded, false);
    assert(!lock.locked_event_sent && !right->protected_pending);
    hold.received = false;
    deadline = now_ms() + 3000;
    while (!hold.received) {
        assert(now_ms() < deadline);
        pump(display);
    }
    assert(hold.sequence != discarded);
    deliver_present(&hold, discarded, true);
    assert(!lock.locked_event_sent);
    const uint32_t old_generation_sequence = hold.sequence;
    deliver_present(&hold, hold.sequence, true);
    assert(core.lock == HIKARU_LOCK_LOCKED && lock.locked_event_sent && lock.fallback_timer == NULL);
    assert(hikaru_output_is_protected(left) && hikaru_output_is_protected(right) && probe.protected_frames > 0);
    expect_locker_ready(display, ready_fd);
    struct wlr_output *hotplug = wlr_headless_add_output(backend, 320, 200);
    assert(hotplug != NULL);
    struct hikaru_output_binding *added = hikaru_output_binding_from_wlr(&outputs, hotplug);
    assert(added != NULL && !hikaru_output_is_protected(added) && hotplug->software_cursor_locks > 0);
    deadline = now_ms() + 3000;
    while (!hikaru_output_is_protected(added)) {
        assert(now_ms() < deadline);
        pump(display);
    }
    wlr_output_destroy(hotplug);
    const uint64_t generation = outputs.protection_generation;
    finish_locker(display, child, release_fd);
    assert(core.lock == HIKARU_LOCK_NORMAL && outputs.content->node.enabled);
    assert(first->software_cursor_locks == 0 && second->software_cursor_locks == 0);
    assert(!hikaru_output_is_protected(left) && !hikaru_output_is_protected(right));
    /* Next lock has no client surfaces: only the timed opaque fallback can
     * acknowledge, still requiring fresh presentation in the new generation. */
    hold.received = false;
    child = spawn_locker(argv[1], true, &ready_fd, &release_fd);
    deadline = now_ms() + 3000;
    while (!hold.received || !hikaru_output_is_protected(left)) {
        assert(now_ms() < deadline);
        pump(display);
    }
    assert(outputs.protection_generation == generation + 1 && core.lock == HIKARU_LOCK_LOCKING);
    deliver_present(&hold, old_generation_sequence, true);
    assert(!lock.locked_event_sent && !hikaru_output_is_protected(right));
    deliver_present(&hold, hold.sequence, true);
    deadline = now_ms() + 3000;
    while (!lock.locked_event_sent) {
        assert(now_ms() < deadline);
        pump(display);
    }
    assert(lock.fallback_ready && wl_list_empty(&lock.surfaces));
    expect_locker_ready(display, ready_fd);
    finish_locker(display, child, release_fd);
    assert(core.lock == HIKARU_LOCK_NORMAL);
    assert(!hikaru_lock_request(&lock, "without a locker") && core.lock == HIKARU_LOCK_NORMAL);
    struct hikaru_processes processes;
    assert(hikaru_processes_init(&processes, wl_display_get_event_loop(display)));
    int locker_release[2];
    install_locker(directory, argv[1], "hikaru-test-locker", locker_release);
    shell.processes = &processes;
    lock.locker = "hikaru-test-locker";
    test_locker_dies_while_locking(display, &lock, &outputs, &hold, left, argv[1], false, locker_release[1]);
    test_locker_dies_while_locking(display, &lock, &outputs, &hold, left, argv[1], true, locker_release[1]);
    close(locker_release[0]);
    close(locker_release[1]);
    shell.processes = NULL;
    lock.locker = NULL;
    hikaru_processes_finish(&processes);
    char locker_path[256];
    assert(snprintf(locker_path, sizeof(locker_path), "%s/hikaru-test-locker", directory) > 0 &&
        unlink(locker_path) == 0);
    /* Every output goes while one has yet to show its protected frame: the
     * monitor is switched off, or the seat goes to another console. Nothing
     * is shown then, so the lock completes, and an output that comes back
     * starts protected. */
    hold.received = false;
    child = spawn_locker(argv[1], false, &ready_fd, &release_fd);
    deadline = now_ms() + 3000;
    while (!hold.received || !hikaru_output_is_protected(left)) {
        assert(now_ms() < deadline);
        pump(display);
    }
    assert(core.lock == HIKARU_LOCK_LOCKING && !lock.locked_event_sent);
    wl_list_remove(&probe.commit.link);
    wl_list_remove(&hold.present.link);
    wlr_output_destroy(first);
    assert(core.lock == HIKARU_LOCK_LOCKING && !lock.locked_event_sent);
    wlr_output_destroy(second);
    assert(core.output_count == 0);
    assert(core.lock == HIKARU_LOCK_LOCKED && lock.locked_event_sent && lock.fallback_timer == NULL);
    expect_locker_ready(display, ready_fd);
    struct wlr_output *back = wlr_headless_add_output(backend, 320, 240);
    assert(back != NULL && !outputs.content->node.enabled && back->software_cursor_locks > 0);
    struct hikaru_output_binding *returned = hikaru_output_binding_from_wlr(&outputs, back);
    assert(returned != NULL);
    probe.protected_frames = 0;
    wl_signal_add(&back->events.commit, &probe.commit);
    wlr_scene_node_set_enabled(&ordinary->node, true);
    deadline = now_ms() + 3000;
    while (!hikaru_output_is_protected(returned) || probe.protected_frames == 0) {
        assert(now_ms() < deadline);
        pump(display);
    }
    finish_locker(display, child, release_fd);
    assert(core.lock == HIKARU_LOCK_NORMAL && back->software_cursor_locks == 0);
    wl_list_remove(&probe.commit.link);
    wlr_scene_node_destroy(&late->node);
    wlr_scene_node_destroy(&ordinary->node);
    wl_display_destroy_clients(display);
    hikaru_lock_finish(&lock);
    shell.lock = NULL;
    hikaru_shell_finish(&shell);
    wlr_seat_destroy(seat);
    hikaru_output_adapter_finish(&outputs);
    wlr_backend_destroy(backend);
    wlr_allocator_destroy(allocator);
    wlr_renderer_destroy(renderer);
    wl_display_destroy(display);
    hikaru_output_adapter_destroy_scene(&outputs);
    assert(rmdir(directory) == 0);
    return 0;
}
