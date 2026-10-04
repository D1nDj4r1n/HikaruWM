/* Layer surfaces follow lock, output disable, and output removal.
 * argv[1]: test_layer_client. */
#include <assert.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hikaru_test_pdeath.h"
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wlr/backend/headless.h>
#include <wlr/render/allocator.h>
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_subcompositor.h>

#include "hikaru_shell.h"

static int64_t now_ms(void) {
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static void pump(struct wl_display *display) {
    wl_display_flush_clients(display);
    assert(wl_event_loop_dispatch(wl_display_get_event_loop(display), 5) >= 0);
}

/* The one scene node in a layer tree, or NULL when it is empty. */
static struct wlr_scene_node *only_node(struct wlr_scene_tree *tree) {
    const int count = wl_list_length(&tree->children);
    assert(count <= 1);
    if (count == 0) {
        return NULL;
    }
    struct wlr_scene_node *node = wl_container_of(tree->children.next, node, link);
    return node;
}

static void wait_for_line(struct wl_display *display, int fd, const char *expected) {
    const int64_t deadline = now_ms() + 5000;
    struct pollfd ready = { .fd = fd, .events = POLLIN };
    while (poll(&ready, 1, 0) == 0) {
        assert(now_ms() < deadline);
        pump(display);
    }
    char line[32] = {0};
    const size_t length = strlen(expected);
    assert(read(fd, line, length) == (ssize_t)length && strcmp(line, expected) == 0);
}

static void set_lock(hikaru_state *core, struct hikaru_shell_adapter *shell, enum hikaru_lock_phase phase) {
    struct hikaru_change_set changes;
    assert(hikaru_state_set_lock(core, phase, &changes));
    hikaru_shell_reconcile(shell, &changes);
}

static void set_enabled(hikaru_state *core, struct hikaru_output_adapter *outputs, int output_id, bool enabled) {
    const int index = hikaru_state_output_index_from_id(core, output_id);
    assert(index >= 0);
    const struct hikaru_output *output = &core->outputs[index];
    struct hikaru_output_config config = {
        .width = output->width, .height = output->height, .refresh_mhz = output->refresh_mhz,
        .scale = output->scale, .transform = output->transform, .enabled = enabled
    };
    struct hikaru_change_set changes;
    assert(hikaru_state_prepare_output(core, output_id, &config, &changes));
    assert(hikaru_output_reconcile(outputs, &changes));
}

int main(int argc, char **argv) {
    assert(argc == 2);
    alarm(15);
    char directory[] = "/tmp/hikaru-layer-XXXXXX";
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
    assert(wlr_backend_start(backend));
    struct wlr_output *output_a = wlr_headless_add_output(backend, 320, 240);
    struct wlr_output *output_b = wlr_headless_add_output(backend, 400, 300);
    assert(output_a != NULL && output_b != NULL);
    const int output_a_id = hikaru_output_binding_from_wlr(&outputs, output_a)->output_id;
    const int output_a_index = hikaru_state_output_index_from_id(&core, output_a_id);
    const char *socket_name = wl_display_add_socket_auto(display);
    assert(socket_name != NULL && setenv("WAYLAND_DISPLAY", socket_name, 1) == 0);

    int report[2];
    assert(pipe(report) == 0);
    const pid_t parent = getpid();
    const pid_t child = fork();
    assert(child >= 0);
    if (child == 0) {
        assert(hikaru_test_arm_parent_death());
        if (getppid() != parent) _exit(127);
        close(report[0]);
        assert(dup2(report[1], STDOUT_FILENO) >= 0);
        close(report[1]);
        execl(argv[1], argv[1], output_a->name, output_b->name, (char *)NULL);
        _exit(127);
    }
    close(report[1]);
    assert(fcntl(report[0], F_SETFL, O_NONBLOCK) == 0);

    /* Mapping the bar arranges every layer surface, including the one on B
     * that never committed. Configuring that one aborts in wlroots. */
    /* The popup opens 30 high from the top of the 20-high bar at the bottom
     * of the 240-high output: it slides up by 10 to stay on the output. */
    wait_for_line(display, report[0], "MAPPED 135 -10\n");
    struct wlr_scene_tree *top = shell.layer_trees[ZWLR_LAYER_SHELL_V1_LAYER_TOP];
    struct wlr_scene_tree *bottom = shell.layer_trees[ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM];
    struct wlr_scene_node *bar = only_node(top);
    assert(bar != NULL && bar->enabled && only_node(bottom) != NULL);
    assert(core.outputs[output_a_index].inset_bottom == 20);
    /* The popup is drawn with the bar: its surface and the popup tree. */
    assert(wl_list_length(&wlr_scene_tree_from_node(bar)->children) == 2);

    /* Lock hides the bar; unlock must show it again. */
    set_lock(&core, &shell, HIKARU_LOCK_LOCKING);
    set_lock(&core, &shell, HIKARU_LOCK_LOCKED);
    assert(!bar->enabled);
    set_lock(&core, &shell, HIKARU_LOCK_UNLOCKING);
    set_lock(&core, &shell, HIKARU_LOCK_NORMAL);
    assert(bar->enabled);

    /* A disabled output shows none of its layer surfaces. */
    set_enabled(&core, &outputs, output_a_id, false);
    assert(!bar->enabled && core.outputs[output_a_index].inset_bottom == 0);
    set_enabled(&core, &outputs, output_a_id, true);
    assert(bar->enabled && core.outputs[output_a_index].inset_bottom == 20);

    /* Removing an output closes its layer surfaces. */
    wlr_output_destroy(output_a);
    assert(only_node(top) == NULL && only_node(bottom) != NULL);
    wlr_output_destroy(output_b);
    assert(only_node(bottom) == NULL && wl_list_empty(&shell.layers));
    assert(hikaru_state_is_valid(&core));
    wait_for_line(display, report[0], "CLOSED\n");
    const int64_t deadline = now_ms() + 5000;
    int status = 0;
    pid_t waited;
    while ((waited = waitpid(child, &status, WNOHANG)) == 0) {
        assert(now_ms() < deadline);
        pump(display);
    }
    assert(waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    close(report[0]);

    wl_display_destroy_clients(display);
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
