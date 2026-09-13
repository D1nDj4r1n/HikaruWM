#include "hikaru_core.h"
#include "hikaru_output.h"
#include "hikaru_shell.h"
#include "hikaru_input.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/util/log.h>

enum hikaru_runtime_phase {
    HIKARU_RUNTIME_STARTING,
    HIKARU_RUNTIME_RUNNING,
    HIKARU_RUNTIME_STOPPING,
    HIKARU_RUNTIME_STOPPED
};

struct hikaru_runtime {
    hikaru_state core;
    enum hikaru_runtime_phase phase;
    struct wl_display *display;
    struct wlr_backend *backend;
    struct wlr_renderer *renderer;
    struct wlr_allocator *allocator;
    struct hikaru_output_adapter outputs;
    bool outputs_initialized;
    struct hikaru_shell_adapter shell;
    bool shell_initialized;
    struct hikaru_input_adapter input;
    bool input_initialized;
    struct wlr_seat *seat;
    struct wl_event_source *interrupt;
    struct wl_event_source *terminate;
    struct wl_listener backend_destroy;
    struct wl_listener renderer_lost;
    int exit_status;
};

static int handle_signal(int signal_number, void *data) {
    struct hikaru_runtime *runtime = data;
    fprintf(stderr, "Hikaru: stopping on signal %d\n", signal_number);
    wl_display_terminate(runtime->display);
    return 0;
}

static void handle_backend_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_runtime *runtime = wl_container_of(listener, runtime, backend_destroy);
    (void)data;
    wl_list_remove(&runtime->backend_destroy.link);
    runtime->backend = NULL;
    if (runtime->phase != HIKARU_RUNTIME_STOPPING) {
        fprintf(stderr, "Hikaru: backend disappeared; terminating session\n");
        runtime->exit_status = EXIT_FAILURE;
        wl_display_terminate(runtime->display);
    }
}

static void handle_renderer_lost(struct wl_listener *listener, void *data) {
    struct hikaru_runtime *runtime = wl_container_of(listener, runtime, renderer_lost);
    (void)data;
    fprintf(stderr, "Hikaru: renderer lost; recovery unavailable, terminating session\n");
    runtime->exit_status = EXIT_FAILURE;
    wl_display_terminate(runtime->display);
}

static void runtime_finish(struct hikaru_runtime *runtime) {
    runtime->phase = HIKARU_RUNTIME_STOPPING;
    if (runtime->display != NULL) {
        wl_display_destroy_clients(runtime->display);
    }
    if (runtime->input_initialized) {
        hikaru_input_finish(&runtime->input);
    }
    if (runtime->shell_initialized) {
        hikaru_shell_finish(&runtime->shell);
        if (runtime->core.client_count != 0 || runtime->core.surface_count != 0 ||
            runtime->core.view_count != 0 || runtime->core.mark_count != 0 || !hikaru_state_is_valid(&runtime->core)) {
            fprintf(stderr, "Hikaru: managed lifecycle invariant failed during shutdown\n");
            runtime->exit_status = EXIT_FAILURE;
        }
    }
    if (runtime->interrupt != NULL) {
        wl_event_source_remove(runtime->interrupt);
    }
    if (runtime->terminate != NULL) {
        wl_event_source_remove(runtime->terminate);
    }
    if (runtime->seat != NULL) {
        wlr_seat_destroy(runtime->seat);
    }
    if (runtime->outputs_initialized) {
        hikaru_output_adapter_finish(&runtime->outputs);
    }
    if (runtime->backend != NULL) {
        wlr_backend_destroy(runtime->backend);
    }
    if (runtime->allocator != NULL) {
        wlr_allocator_destroy(runtime->allocator);
    }
    if (runtime->renderer != NULL) {
        wl_list_remove(&runtime->renderer_lost.link);
        wlr_renderer_destroy(runtime->renderer);
    }
    if (runtime->display != NULL) {
        wl_display_destroy(runtime->display);
    }
    runtime->phase = HIKARU_RUNTIME_STOPPED;
}

static bool runtime_directory_is_valid(void) {
    const char *path = getenv("XDG_RUNTIME_DIR");
    struct stat directory;
    return path != NULL && path[0] == '/' && stat(path, &directory) == 0 &&
        S_ISDIR(directory.st_mode) && directory.st_uid == getuid() &&
        (directory.st_mode & 0077) == 0;
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        puts("Hikaru " HIKARU_VERSION);
        return EXIT_SUCCESS;
    }
    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        puts("Usage: hikaru [--help | --version]\n"
             "Development compositor with xdg-shell and headless-tested outputs.\n"
             "Requires a private XDG_RUNTIME_DIR. SIGINT/SIGTERM stop the session.");
        return EXIT_SUCCESS;
    }
    if (argc != 1) {
        fprintf(stderr, "Hikaru: unknown arguments; use --help\n");
        return EXIT_FAILURE;
    }
    if (!runtime_directory_is_valid()) {
        fprintf(stderr, "Hikaru: XDG_RUNTIME_DIR must be an absolute, private directory owned by this user\n");
        return EXIT_FAILURE;
    }

    wlr_log_init(WLR_INFO, NULL);
    struct hikaru_runtime runtime = { .phase = HIKARU_RUNTIME_STARTING };
    hikaru_state_init(&runtime.core);
    const char *failure = "creating Wayland display";
    runtime.display = wl_display_create();
    if (runtime.display == NULL) {
        goto fail;
    }
    struct wl_event_loop *loop = wl_display_get_event_loop(runtime.display);
    failure = "registering shutdown signals";
    runtime.interrupt = wl_event_loop_add_signal(loop, SIGINT, handle_signal, &runtime);
    runtime.terminate = wl_event_loop_add_signal(loop, SIGTERM, handle_signal, &runtime);
    if (runtime.interrupt == NULL || runtime.terminate == NULL) {
        goto fail;
    }
    failure = "creating backend";
    runtime.backend = wlr_backend_autocreate(runtime.display, NULL);
    if (runtime.backend == NULL) {
        goto fail;
    }
    runtime.backend_destroy.notify = handle_backend_destroy;
    wl_signal_add(&runtime.backend->events.destroy, &runtime.backend_destroy);

    failure = "creating renderer";
    runtime.renderer = wlr_renderer_autocreate(runtime.backend);
    if (runtime.renderer == NULL) {
        goto fail;
    }
    runtime.renderer_lost.notify = handle_renderer_lost;
    wl_signal_add(&runtime.renderer->events.lost, &runtime.renderer_lost);
    failure = "initializing buffer protocols";
    if (!wlr_renderer_init_wl_display(runtime.renderer, runtime.display)) {
        goto fail;
    }
    failure = "creating buffer allocator";
    runtime.allocator = wlr_allocator_autocreate(runtime.backend, runtime.renderer);
    if (runtime.allocator == NULL) {
        goto fail;
    }
    failure = "initializing output adapter";
    if (!hikaru_output_adapter_init(&runtime.outputs, &runtime.core, runtime.display,
            runtime.backend, runtime.allocator, runtime.renderer)) {
        goto fail;
    }
    runtime.outputs_initialized = true;
    failure = "creating surface globals";
    struct wlr_compositor *compositor = wlr_compositor_create(runtime.display, 6, runtime.renderer);
    if (compositor == NULL ||
        wlr_subcompositor_create(runtime.display) == NULL) {
        goto fail;
    }
    failure = "creating seat";
    runtime.seat = wlr_seat_create(runtime.display, "seat0");
    if (runtime.seat == NULL) {
        goto fail;
    }
    wlr_seat_set_capabilities(runtime.seat, 0);
    failure = "initializing managed shell";
    if (!hikaru_shell_init(&runtime.shell, &runtime.core, runtime.display, compositor, runtime.seat, &runtime.outputs)) {
        goto fail;
    }
    runtime.shell_initialized = true;
    failure = "initializing input adapter";
    if (!hikaru_input_init(&runtime.input, &runtime.shell, runtime.backend)) {
        goto fail;
    }
    runtime.input_initialized = true;
    failure = "creating Wayland socket";
    const char *socket_name = wl_display_add_socket_auto(runtime.display);
    if (socket_name == NULL) {
        goto fail;
    }
    failure = "starting backend";
    if (!wlr_backend_start(runtime.backend) || runtime.backend == NULL || runtime.outputs.failed) {
        goto fail;
    }
    failure = "exporting Wayland socket to child applications";
    if (setenv("WAYLAND_DISPLAY", socket_name, 1) != 0) goto fail;
    runtime.phase = HIKARU_RUNTIME_RUNNING;
    fprintf(stderr, "Hikaru: runtime ready; session locking is not yet available\n");
    printf("WAYLAND_DISPLAY=%s\n", socket_name);
    fflush(stdout);
    wl_display_run(runtime.display);
    if (runtime.outputs.failed) {
        runtime.exit_status = EXIT_FAILURE;
    }
    runtime_finish(&runtime);
    return runtime.exit_status;

fail:
    fprintf(stderr, "Hikaru: failed %s\n", failure);
    runtime_finish(&runtime);
    return EXIT_FAILURE;
}