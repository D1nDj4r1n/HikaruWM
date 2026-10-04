#include <assert.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "hikaru_test_pdeath.h"
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-client.h>
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include "wlr-screencopy-unstable-v1-client-protocol.h"
#include "ext-session-lock-v1-client-protocol.h"

struct tool_client {
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct wl_output *output;
    struct zwlr_layer_shell_v1 *layer_shell;
    struct zwlr_screencopy_manager_v1 *screencopy;
    struct ext_session_lock_manager_v1 *lock_manager;
    bool configured;
    uint32_t configure_serial;
    uint32_t configure_width;
    uint32_t configure_height;
    bool closed;
    bool buffer_info;
    bool buffer_done;
    bool copied;
    bool failed;
    uint32_t capture_format;
    uint32_t capture_width;
    uint32_t capture_height;
    uint32_t capture_stride;
    bool locked;
    uint32_t lock_serial;
    uint32_t lock_width;
    uint32_t lock_height;
    bool lock_configured;
};

static void child_lifetime(pid_t parent) {
    assert(hikaru_test_arm_parent_death());
    if (getppid() != parent) {
        _exit(127);
    }
}

static void layer_configure(void *data, struct zwlr_layer_surface_v1 *surface, uint32_t serial,
        uint32_t width, uint32_t height) {
    struct tool_client *client = data;
    (void)surface;
    client->configured = true;
    client->configure_serial = serial;
    client->configure_width = width;
    client->configure_height = height;
}

static void layer_closed(void *data, struct zwlr_layer_surface_v1 *surface) {
    struct tool_client *client = data;
    (void)surface;
    client->closed = true;
}

static const struct zwlr_layer_surface_v1_listener layer_listener = {
    .configure = layer_configure, .closed = layer_closed
};

static void frame_buffer(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t format,
        uint32_t width, uint32_t height, uint32_t stride) {
    struct tool_client *client = data;
    (void)frame;
    client->buffer_info = true;
    client->capture_format = format;
    client->capture_width = width;
    client->capture_height = height;
    client->capture_stride = stride;
}

static void frame_flags(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t flags) {
    (void)data;
    (void)frame;
    (void)flags;
}

static void frame_ready(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t tv_sec_hi,
        uint32_t tv_sec_lo, uint32_t tv_nsec) {
    struct tool_client *client = data;
    (void)frame;
    (void)tv_sec_hi;
    (void)tv_sec_lo;
    (void)tv_nsec;
    client->copied = true;
}

static void frame_failed(void *data, struct zwlr_screencopy_frame_v1 *frame) {
    struct tool_client *client = data;
    (void)frame;
    client->failed = true;
}

static void frame_damage(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t x, uint32_t y,
        uint32_t width, uint32_t height) {
    (void)data;
    (void)frame;
    (void)x;
    (void)y;
    (void)width;
    (void)height;
}

static void frame_linux_dmabuf(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t format,
        uint32_t width, uint32_t height) {
    (void)data;
    (void)frame;
    (void)format;
    (void)width;
    (void)height;
}

static void frame_buffer_done(void *data, struct zwlr_screencopy_frame_v1 *frame) {
    struct tool_client *client = data;
    (void)frame;
    client->buffer_done = true;
}

static const struct zwlr_screencopy_frame_v1_listener frame_listener = {
    .buffer = frame_buffer, .flags = frame_flags, .ready = frame_ready, .failed = frame_failed,
    .damage = frame_damage, .linux_dmabuf = frame_linux_dmabuf, .buffer_done = frame_buffer_done
};

static void session_locked(void *data, struct ext_session_lock_v1 *lock) {
    struct tool_client *client = data;
    (void)lock;
    client->locked = true;
}

static void session_finished(void *data, struct ext_session_lock_v1 *lock) {
    (void)data;
    (void)lock;
}

static const struct ext_session_lock_v1_listener lock_listener = {
    .locked = session_locked, .finished = session_finished
};

static void lock_surface_configure(void *data, struct ext_session_lock_surface_v1 *surface,
        uint32_t serial, uint32_t width, uint32_t height) {
    struct tool_client *client = data;
    (void)surface;
    client->lock_serial = serial;
    client->lock_width = width;
    client->lock_height = height;
    client->lock_configured = true;
}

static const struct ext_session_lock_surface_v1_listener lock_surface_listener = {
    .configure = lock_surface_configure
};

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
        const char *interface, uint32_t version) {
    struct tool_client *client = data;
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        client->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        client->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, wl_output_interface.name) == 0 && client->output == NULL) {
        client->output = wl_registry_bind(registry, name, &wl_output_interface, version >= 4 ? 4 : version);
    } else if (strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0) {
        client->layer_shell = wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, 4);
    } else if (strcmp(interface, zwlr_screencopy_manager_v1_interface.name) == 0) {
        client->screencopy = wl_registry_bind(registry, name, &zwlr_screencopy_manager_v1_interface, 3);
    } else if (strcmp(interface, ext_session_lock_manager_v1_interface.name) == 0) {
        client->lock_manager = wl_registry_bind(registry, name, &ext_session_lock_manager_v1_interface, 1);
    }
}

static void registry_remove(void *data, struct wl_registry *registry, uint32_t name) {
    (void)data;
    (void)registry;
    (void)name;
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global, .global_remove = registry_remove
};

static struct wl_buffer *make_buffer(struct wl_shm *shm, int width, int height, uint32_t format, int stride) {
    char filename[] = "/tmp/hikaru-desktop-buffer-XXXXXX";
    const int descriptor = mkstemp(filename);
    const int bytes = stride * height;
    assert(descriptor >= 0 && unlink(filename) == 0 && ftruncate(descriptor, bytes) == 0);
    void *pixels = mmap(NULL, (size_t)bytes, PROT_READ | PROT_WRITE, MAP_SHARED, descriptor, 0);
    assert(pixels != MAP_FAILED);
    memset(pixels, 0x44, (size_t)bytes);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, descriptor, bytes);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, width, height, stride, format);
    wl_shm_pool_destroy(pool);
    close(descriptor);
    assert(munmap(pixels, (size_t)bytes) == 0);
    return buffer;
}

static void dispatch_until(struct wl_display *display, const bool *flag) {
    int spins = 0;
    while (!*flag && spins++ < 400) {
        assert(wl_display_dispatch(display) >= 0);
    }
    assert(*flag);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    alarm(25);
    char directory[] = "/tmp/hikaru-desktop-XXXXXX";
    assert(mkdtemp(directory) != NULL);
    assert(chmod(directory, 0700) == 0);
    /* Scale 2, so capture_output_region shows the logical-to-buffer mapping. */
    char config_path[256];
    assert(snprintf(config_path, sizeof(config_path), "%s/hikaru.conf", directory) > 0);
    FILE *config = fopen(config_path, "w");
    assert(config != NULL && fputs("output * scale 2\n", config) >= 0 && fclose(config) == 0);
    int ready_pipe[2];
    assert(pipe(ready_pipe) == 0);
    const pid_t parent = getpid();
    pid_t child = fork();
    assert(child >= 0);
    if (child == 0) {
        child_lifetime(parent);
        close(ready_pipe[0]);
        assert(dup2(ready_pipe[1], STDOUT_FILENO) >= 0);
        close(ready_pipe[1]);
        assert(setenv("XDG_RUNTIME_DIR", directory, 1) == 0);
        assert(setenv("WLR_BACKENDS", "headless", 1) == 0);
        assert(setenv("WLR_RENDERER", "pixman", 1) == 0);
        assert(setenv("WLR_HEADLESS_OUTPUTS", "1", 1) == 0);
        assert(setenv("HIKARU_CONFIG", config_path, 1) == 0);
        assert(unsetenv("WAYLAND_SOCKET") == 0);
        execl(argv[1], argv[1], (char *)NULL);
        _exit(127);
    }
    close(ready_pipe[1]);
    FILE *ready = fdopen(ready_pipe[0], "r");
    char line[128];
    assert(ready != NULL && fgets(line, sizeof(line), ready) != NULL);
    assert(strncmp(line, "WAYLAND_DISPLAY=", 16) == 0);
    line[strcspn(line, "\n")] = '\0';
    fclose(ready);
    char socket_path[256];
    assert(snprintf(socket_path, sizeof(socket_path), "%s/%s", directory, line + 16) > 0);
    struct wl_display *display = wl_display_connect(socket_path);
    assert(display != NULL);
    struct tool_client client = {0};
    struct wl_registry *registry = wl_display_get_registry(display);
    assert(wl_registry_add_listener(registry, &registry_listener, &client) == 0);
    assert(wl_display_roundtrip(display) >= 0);
    assert(client.compositor && client.shm && client.output && client.layer_shell);
    assert(client.screencopy && client.lock_manager);

    struct wl_surface *surface = wl_compositor_create_surface(client.compositor);
    struct zwlr_layer_surface_v1 *layer = zwlr_layer_shell_v1_get_layer_surface(client.layer_shell,
        surface, client.output, ZWLR_LAYER_SHELL_V1_LAYER_TOP, "hikaru-test");
    assert(zwlr_layer_surface_v1_add_listener(layer, &layer_listener, &client) == 0);
    zwlr_layer_surface_v1_set_size(layer, 320, 48);
    zwlr_layer_surface_v1_set_keyboard_interactivity(layer,
        ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
    wl_surface_commit(surface);
    dispatch_until(display, &client.configured);
    assert(client.configure_width == 320 && client.configure_height == 48);
    zwlr_layer_surface_v1_ack_configure(layer, client.configure_serial);
    struct wl_buffer *layer_buffer = make_buffer(client.shm, 320, 48, WL_SHM_FORMAT_ARGB8888, 320 * 4);
    wl_surface_attach(surface, layer_buffer, 0, 0);
    wl_surface_commit(surface);
    assert(wl_display_roundtrip(display) >= 0);
    assert(!client.closed);

    struct zwlr_screencopy_frame_v1 *frame =
        zwlr_screencopy_manager_v1_capture_output(client.screencopy, 0, client.output);
    assert(zwlr_screencopy_frame_v1_add_listener(frame, &frame_listener, &client) == 0);
    dispatch_until(display, &client.buffer_done);
    assert(client.buffer_info && client.capture_width > 0 && client.capture_height > 0);
    struct wl_buffer *capture = make_buffer(client.shm, (int)client.capture_width, (int)client.capture_height,
        client.capture_format, (int)client.capture_stride);
    zwlr_screencopy_frame_v1_copy(frame, capture);
    dispatch_until(display, &client.copied);
    assert(!client.failed);

    /* Nothing changed since the first capture. The compositor must still
     * commit a frame for this one, or grim waits until the screen changes. */
    client.buffer_info = false;
    client.buffer_done = false;
    client.copied = false;
    client.failed = false;
    struct zwlr_screencopy_frame_v1 *still =
        zwlr_screencopy_manager_v1_capture_output(client.screencopy, 0, client.output);
    assert(zwlr_screencopy_frame_v1_add_listener(still, &frame_listener, &client) == 0);
    dispatch_until(display, &client.buffer_done);
    zwlr_screencopy_frame_v1_copy(still, capture);
    dispatch_until(display, &client.copied);
    assert(!client.failed);
    zwlr_screencopy_frame_v1_destroy(still);

    /* capture_output_region is in logical coordinates: at scale 2 a 100x50
     * region is a 200x100 buffer, not a 100x50 piece of the top left. */
    client.buffer_info = false;
    client.buffer_done = false;
    struct zwlr_screencopy_frame_v1 *region = zwlr_screencopy_manager_v1_capture_output_region(
        client.screencopy, 0, client.output, 10, 20, 100, 50);
    assert(zwlr_screencopy_frame_v1_add_listener(region, &frame_listener, &client) == 0);
    dispatch_until(display, &client.buffer_done);
    assert(client.buffer_info && client.capture_width == 200 && client.capture_height == 100);
    zwlr_screencopy_frame_v1_destroy(region);

    client.buffer_info = false;
    client.buffer_done = false;
    client.copied = false;
    client.failed = false;
    struct ext_session_lock_v1 *lock = ext_session_lock_manager_v1_lock(client.lock_manager);
    assert(ext_session_lock_v1_add_listener(lock, &lock_listener, &client) == 0);
    struct wl_surface *lock_surface = wl_compositor_create_surface(client.compositor);
    struct ext_session_lock_surface_v1 *lock_view =
        ext_session_lock_v1_get_lock_surface(lock, lock_surface, client.output);
    assert(ext_session_lock_surface_v1_add_listener(lock_view, &lock_surface_listener, &client) == 0);
    dispatch_until(display, &client.lock_configured);
    assert(client.lock_width > 0 && client.lock_height > 0);
    ext_session_lock_surface_v1_ack_configure(lock_view, client.lock_serial);
    struct wl_buffer *lock_buffer = make_buffer(client.shm, (int)client.lock_width, (int)client.lock_height,
        WL_SHM_FORMAT_ARGB8888, (int)client.lock_width * 4);
    wl_surface_attach(lock_surface, lock_buffer, 0, 0);
    wl_surface_commit(lock_surface);
    dispatch_until(display, &client.locked);
    struct zwlr_screencopy_frame_v1 *denied =
        zwlr_screencopy_manager_v1_capture_output(client.screencopy, 0, client.output);
    assert(zwlr_screencopy_frame_v1_add_listener(denied, &frame_listener, &client) == 0);
    dispatch_until(display, &client.failed);
    assert(!client.copied);

    ext_session_lock_v1_unlock_and_destroy(lock);
    ext_session_lock_surface_v1_destroy(lock_view);
    wl_surface_destroy(lock_surface);
    wl_buffer_destroy(lock_buffer);
    zwlr_screencopy_frame_v1_destroy(denied);
    zwlr_screencopy_frame_v1_destroy(frame);
    wl_buffer_destroy(capture);
    zwlr_layer_surface_v1_destroy(layer);
    wl_surface_destroy(surface);
    wl_buffer_destroy(layer_buffer);
    zwlr_screencopy_manager_v1_destroy(client.screencopy);
    ext_session_lock_manager_v1_destroy(client.lock_manager);
    zwlr_layer_shell_v1_destroy(client.layer_shell);
    wl_output_destroy(client.output);
    wl_shm_destroy(client.shm);
    wl_compositor_destroy(client.compositor);
    wl_registry_destroy(registry);
    wl_display_roundtrip(display);
    wl_display_disconnect(display);
    kill(child, SIGTERM);
    int status = 0;
    assert(waitpid(child, &status, 0) == child);
    unlink(config_path);
    rmdir(directory);
    return 0;
}
