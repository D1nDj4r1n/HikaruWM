/* Two real xdg windows on a headless Hikaru, read back with screencopy:
 * - a floating window stays above tiled ones, even when a tiled window was
 *   opened (and so ranked) after the floating one last had focus;
 * - a tiled window that draws wider than its tile, as a client with a large
 *   minimum size does, is cut at its tile and does not cover its neighbor.
 * Before ADR 0022 both showed the wrong window's color. */
#include <assert.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include "hikaru_test_pdeath.h"
#include "wlr-screencopy-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"

#define RED 0xffcc2020u
#define GREEN 0xff20cc20u

struct window {
    struct wl_surface *surface;
    struct xdg_surface *xdg;
    struct xdg_toplevel *toplevel;
    struct wl_buffer *attached;
    uint32_t color;
    int extra_width;
    int pending_width;
    int pending_height;
    int width;
    int height;
    bool configured;
};

struct client {
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct wl_output *output;
    struct xdg_wm_base *wm_base;
    struct zwlr_screencopy_manager_v1 *screencopy;
    bool buffer_done;
    bool copied;
    bool failed;
    uint32_t format;
    uint32_t capture_width;
    uint32_t capture_height;
    uint32_t stride;
};

static struct client client;
static char runtime_dir[] = "/tmp/hikaru-stack-XXXXXX";
static char display_name[128];
static const char *ctl_path;

static void child_lifetime(pid_t parent) {
    assert(hikaru_test_arm_parent_death());
    if (getppid() != parent) {
        _exit(127);
    }
}

static void *map_shm(int width, int height, int stride, uint32_t format, struct wl_buffer **buffer) {
    char filename[] = "/tmp/hikaru-stack-buffer-XXXXXX";
    const int descriptor = mkstemp(filename);
    const int bytes = stride * height;
    assert(descriptor >= 0 && unlink(filename) == 0 && ftruncate(descriptor, bytes) == 0);
    void *pixels = mmap(NULL, (size_t)bytes, PROT_READ | PROT_WRITE, MAP_SHARED, descriptor, 0);
    assert(pixels != MAP_FAILED);
    struct wl_shm_pool *pool = wl_shm_create_pool(client.shm, descriptor, bytes);
    *buffer = wl_shm_pool_create_buffer(pool, 0, width, height, stride, format);
    wl_shm_pool_destroy(pool);
    close(descriptor);
    return pixels;
}

static void buffer_release(void *data, struct wl_buffer *buffer) {
    struct window *window = data;
    if (window->attached == buffer) {
        window->attached = NULL;
    }
    wl_buffer_destroy(buffer);
}

static const struct wl_buffer_listener buffer_listener = { .release = buffer_release };

/* Draws the window at its configured size plus extra_width: a client that
 * cannot shrink to its tile. */
static void draw(struct window *window) {
    const int width = (window->width > 0 ? window->width : 400) + window->extra_width;
    const int height = window->height > 0 ? window->height : 300;
    struct wl_buffer *buffer;
    uint32_t *pixels = map_shm(width, height, width * 4, WL_SHM_FORMAT_ARGB8888, &buffer);
    for (int index = 0; index < width * height; ++index) {
        pixels[index] = window->color;
    }
    assert(munmap(pixels, (size_t)width * 4 * (size_t)height) == 0);
    wl_buffer_add_listener(buffer, &buffer_listener, window);
    window->attached = buffer;
    wl_surface_attach(window->surface, buffer, 0, 0);
    wl_surface_damage_buffer(window->surface, 0, 0, width, height);
    wl_surface_commit(window->surface);
}

static void toplevel_configure(void *data, struct xdg_toplevel *toplevel, int32_t width, int32_t height,
        struct wl_array *states) {
    struct window *window = data;
    (void)toplevel;
    (void)states;
    window->pending_width = width;
    window->pending_height = height;
}

static void toplevel_close(void *data, struct xdg_toplevel *toplevel) {
    (void)data;
    (void)toplevel;
}

static void toplevel_bounds(void *data, struct xdg_toplevel *toplevel, int32_t width, int32_t height) {
    (void)data;
    (void)toplevel;
    (void)width;
    (void)height;
}

static void toplevel_capabilities(void *data, struct xdg_toplevel *toplevel, struct wl_array *capabilities) {
    (void)data;
    (void)toplevel;
    (void)capabilities;
}

static const struct xdg_toplevel_listener toplevel_listener = {
    .configure = toplevel_configure, .close = toplevel_close,
    .configure_bounds = toplevel_bounds, .wm_capabilities = toplevel_capabilities
};

static void surface_configure(void *data, struct xdg_surface *xdg, uint32_t serial) {
    struct window *window = data;
    xdg_surface_ack_configure(xdg, serial);
    window->width = window->pending_width;
    window->height = window->pending_height;
    window->configured = true;
    draw(window);
}

static const struct xdg_surface_listener surface_listener = { .configure = surface_configure };

static void wm_ping(void *data, struct xdg_wm_base *base, uint32_t serial) {
    (void)data;
    xdg_wm_base_pong(base, serial);
}

static const struct xdg_wm_base_listener wm_listener = { .ping = wm_ping };

static void frame_buffer(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t format,
        uint32_t width, uint32_t height, uint32_t stride) {
    (void)data;
    (void)frame;
    client.format = format;
    client.capture_width = width;
    client.capture_height = height;
    client.stride = stride;
}

static void frame_flags(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t flags) {
    (void)data;
    (void)frame;
    (void)flags;
}

static void frame_ready(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t hi, uint32_t lo,
        uint32_t nsec) {
    (void)data;
    (void)frame;
    (void)hi;
    (void)lo;
    (void)nsec;
    client.copied = true;
}

static void frame_failed(void *data, struct zwlr_screencopy_frame_v1 *frame) {
    (void)data;
    (void)frame;
    client.failed = true;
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

static void frame_dmabuf(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t format,
        uint32_t width, uint32_t height) {
    (void)data;
    (void)frame;
    (void)format;
    (void)width;
    (void)height;
}

static void frame_buffer_done(void *data, struct zwlr_screencopy_frame_v1 *frame) {
    (void)data;
    (void)frame;
    client.buffer_done = true;
}

static const struct zwlr_screencopy_frame_v1_listener frame_listener = {
    .buffer = frame_buffer, .flags = frame_flags, .ready = frame_ready, .failed = frame_failed,
    .damage = frame_damage, .linux_dmabuf = frame_dmabuf, .buffer_done = frame_buffer_done
};

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
        const char *interface, uint32_t version) {
    (void)data;
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        client.compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        client.shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, wl_output_interface.name) == 0 && client.output == NULL) {
        client.output = wl_registry_bind(registry, name, &wl_output_interface, version >= 4 ? 4 : version);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
        client.wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
    } else if (strcmp(interface, zwlr_screencopy_manager_v1_interface.name) == 0) {
        client.screencopy = wl_registry_bind(registry, name, &zwlr_screencopy_manager_v1_interface, 3);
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

/* Lets configures and commits settle: Hikaru answers each commit, and the
 * window answers each configure with a new buffer. */
static void settle(struct wl_display *display) {
    for (int round = 0; round < 10; ++round) {
        assert(wl_display_roundtrip(display) >= 0);
        const struct timespec pause = { .tv_sec = 0, .tv_nsec = 10 * 1000000 };
        nanosleep(&pause, NULL);
    }
}

static void open_window(struct wl_display *display, struct window *window, uint32_t color) {
    window->color = color;
    window->surface = wl_compositor_create_surface(client.compositor);
    window->xdg = xdg_wm_base_get_xdg_surface(client.wm_base, window->surface);
    assert(xdg_surface_add_listener(window->xdg, &surface_listener, window) == 0);
    window->toplevel = xdg_surface_get_toplevel(window->xdg);
    assert(xdg_toplevel_add_listener(window->toplevel, &toplevel_listener, window) == 0);
    wl_surface_commit(window->surface);
    settle(display);
    assert(window->configured);
}

static void ctl(const char *argument, const char *value) {
    const pid_t child = fork();
    assert(child >= 0);
    if (child == 0) {
        assert(setenv("XDG_RUNTIME_DIR", runtime_dir, 1) == 0);
        assert(setenv("WAYLAND_DISPLAY", display_name, 1) == 0);
        const int null = open("/dev/null", O_WRONLY);
        if (null >= 0) {
            dup2(null, STDOUT_FILENO);
        }
        execl(ctl_path, ctl_path, "action", argument, value, (char *)NULL);
        _exit(127);
    }
    int status = 0;
    assert(waitpid(child, &status, 0) == child);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

/* The 0xRRGGBB at logical (x, y) of the single unscaled output. */
static uint32_t pixel_at(struct wl_display *display, int x, int y) {
    client.buffer_done = client.copied = client.failed = false;
    struct zwlr_screencopy_frame_v1 *frame =
        zwlr_screencopy_manager_v1_capture_output(client.screencopy, 0, client.output);
    assert(zwlr_screencopy_frame_v1_add_listener(frame, &frame_listener, NULL) == 0);
    while (!client.buffer_done) {
        assert(wl_display_dispatch(display) >= 0);
    }
    assert(client.format == WL_SHM_FORMAT_XRGB8888 || client.format == WL_SHM_FORMAT_ARGB8888);
    struct wl_buffer *buffer;
    uint32_t *pixels = map_shm((int)client.capture_width, (int)client.capture_height, (int)client.stride,
        client.format, &buffer);
    zwlr_screencopy_frame_v1_copy(frame, buffer);
    while (!client.copied && !client.failed) {
        assert(wl_display_dispatch(display) >= 0);
    }
    assert(!client.failed);
    assert(x >= 0 && y >= 0 && (uint32_t)x < client.capture_width && (uint32_t)y < client.capture_height);
    const uint32_t value = pixels[(size_t)y * (client.stride / 4) + (size_t)x] & 0xffffffu;
    assert(munmap(pixels, (size_t)client.stride * client.capture_height) == 0);
    wl_buffer_destroy(buffer);
    zwlr_screencopy_frame_v1_destroy(frame);
    return value;
}

/* The first pixel of row y, walking from x by step, that is not the
 * background colour. */
static uint32_t first_drawn(struct wl_display *display, int y, int x, int step, uint32_t background) {
    for (int count = 0; count < 40; ++count, x += step) {
        const uint32_t value = pixel_at(display, x, y);
        if (value != background) {
            return value;
        }
    }
    fprintf(stderr, "row %d: only background from the edge\n", y);
    abort();
}

int main(int argc, char **argv) {
    assert(argc == 3);
    ctl_path = argv[2];
    alarm(30);
    assert(mkdtemp(runtime_dir) != NULL && chmod(runtime_dir, 0700) == 0);
    char config_path[256];
    assert(snprintf(config_path, sizeof(config_path), "%s/hikaru.conf", runtime_dir) > 0);
    FILE *config = fopen(config_path, "w");
    assert(config != NULL);
    assert(fputs("layout split\nborder 2\ngap-inner 8\ngap-outer 4\nanimation-ms 0\n"
        "focus-follows-mouse off\nblur off\ncolor-background #000000\n", config) >= 0 && fclose(config) == 0);
    int ready_pipe[2];
    assert(pipe(ready_pipe) == 0);
    const pid_t parent = getpid();
    const pid_t server = fork();
    assert(server >= 0);
    if (server == 0) {
        child_lifetime(parent);
        close(ready_pipe[0]);
        assert(dup2(ready_pipe[1], STDOUT_FILENO) >= 0);
        close(ready_pipe[1]);
        assert(setenv("XDG_RUNTIME_DIR", runtime_dir, 1) == 0);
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
    snprintf(display_name, sizeof(display_name), "%s", line + 16);
    char socket_path[256];
    assert(snprintf(socket_path, sizeof(socket_path), "%s/%s", runtime_dir, display_name) > 0);
    struct wl_display *display = wl_display_connect(socket_path);
    assert(display != NULL);
    struct wl_registry *registry = wl_display_get_registry(display);
    assert(wl_registry_add_listener(registry, &registry_listener, NULL) == 0);
    assert(wl_display_roundtrip(display) >= 0);
    assert(client.compositor && client.shm && client.output && client.wm_base && client.screencopy);
    assert(xdg_wm_base_add_listener(client.wm_base, &wm_listener, NULL) == 0);

    /* A opens first and takes focus; B opens later, ranks higher, and is
     * only marked urgent. Split: A left, B right of a 1280x720 output. */
    struct window a = {0};
    struct window b = {0};
    open_window(display, &a, RED);
    open_window(display, &b, GREEN);
    settle(display);
    assert(pixel_at(display, 200, 360) == (RED & 0xffffffu));
    assert(pixel_at(display, 1000, 360) == (GREEN & 0xffffffu));
    /* Colours (ADR 0026): color-background #000000 is black, not replaced
     * by a default; the borders are the compiled noir colours, paper white
     * around the focused A and red around the urgent B. */
    assert(pixel_at(display, 1, 360) == 0x000000u);
    assert(first_drawn(display, 360, 0, 1, 0x000000u) == 0xf1eee8u);
    assert(first_drawn(display, 360, 1279, -1, 0x000000u) == 0xe0283cu);

    /* A floats where its tile was; B takes the whole width under it. */
    ctl("toggle-float", NULL);
    settle(display);
    assert(pixel_at(display, 1000, 360) == (GREEN & 0xffffffu));
    assert(pixel_at(display, 200, 360) == (RED & 0xffffffu));

    /* Back to tiles; A now draws 300 px wider than its tile and is on top
     * (focused last). B's tile must still show B. */
    ctl("toggle-float", NULL);
    a.extra_width = 300;
    settle(display);
    ctl("focus-right", NULL);
    ctl("focus-left", NULL);
    settle(display);
    assert(pixel_at(display, 200, 360) == (RED & 0xffffffu));
    assert(pixel_at(display, 700, 360) == (GREEN & 0xffffffu));
    assert(pixel_at(display, 900, 360) == (GREEN & 0xffffffu));

    struct window *windows[] = { &a, &b };
    for (size_t index = 0; index < 2; ++index) {
        xdg_toplevel_destroy(windows[index]->toplevel);
        xdg_surface_destroy(windows[index]->xdg);
        wl_surface_destroy(windows[index]->surface);
        if (windows[index]->attached != NULL) {
            wl_buffer_destroy(windows[index]->attached);
        }
    }
    zwlr_screencopy_manager_v1_destroy(client.screencopy);
    xdg_wm_base_destroy(client.wm_base);
    wl_output_destroy(client.output);
    wl_shm_destroy(client.shm);
    wl_compositor_destroy(client.compositor);
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    kill(server, SIGTERM);
    int status = 0;
    assert(waitpid(server, &status, 0) == server);
    char command[300];
    assert(snprintf(command, sizeof(command), "rm -rf %s", runtime_dir) > 0);
    return system(command) == 0 ? 0 : 1;
}
