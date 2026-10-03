/* A long-running client that opens a second window the way a single-instance
 * application does: the launched process hands it an activation token and it
 * activates its own new window with that token. Only a token Hikaru minted for
 * a user launch may move the keyboard; a made-up token must not.
 * Usage: test_activation_client READY_FILE TOKEN_FILE
 */
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

#include "xdg-activation-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"

struct window {
    struct wl_surface *surface;
    struct xdg_surface *xdg;
    struct xdg_toplevel *toplevel;
    struct wl_buffer *buffer;
    bool configured;
    bool activated;
    bool mapped;
};

struct client {
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct xdg_wm_base *wm_base;
    struct xdg_activation_v1 *activation;
};

static int64_t now_ms(void) {
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static void dispatch_for(struct wl_display *display, int milliseconds) {
    const int64_t deadline = now_ms() + milliseconds;
    for (;;) {
        assert(wl_display_flush(display) >= 0);
        const int64_t left = deadline - now_ms();
        if (left <= 0) {
            break;
        }
        struct pollfd fd = { .fd = wl_display_get_fd(display), .events = POLLIN };
        const int ready = poll(&fd, 1, (int)left);
        assert(ready >= 0 || errno == EINTR);
        if (ready > 0) {
            assert(wl_display_dispatch(display) >= 0);
        }
    }
}

static bool wait_for(struct wl_display *display, const bool *flag, bool value, int milliseconds) {
    const int64_t deadline = now_ms() + milliseconds;
    while (*flag != value && now_ms() < deadline) {
        dispatch_for(display, 20);
    }
    return *flag == value;
}

static void wm_ping(void *data, struct xdg_wm_base *wm_base, uint32_t serial) {
    (void)data;
    xdg_wm_base_pong(wm_base, serial);
}

static const struct xdg_wm_base_listener wm_listener = { .ping = wm_ping };

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
        const char *interface, uint32_t version) {
    struct client *client = data;
    (void)version;
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        client->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        client->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
        client->wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
        assert(xdg_wm_base_add_listener(client->wm_base, &wm_listener, client) == 0);
    } else if (strcmp(interface, xdg_activation_v1_interface.name) == 0) {
        client->activation = wl_registry_bind(registry, name, &xdg_activation_v1_interface, 1);
    }
}

static void registry_remove(void *data, struct wl_registry *registry, uint32_t name) {
    (void)data; (void)registry; (void)name;
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global, .global_remove = registry_remove
};

static void xdg_surface_configure(void *data, struct xdg_surface *xdg, uint32_t serial) {
    struct window *window = data;
    xdg_surface_ack_configure(xdg, serial);
    window->configured = true;
    if (window->mapped) {
        wl_surface_commit(window->surface);
    }
}

static const struct xdg_surface_listener xdg_surface_listener = { .configure = xdg_surface_configure };

static void toplevel_configure(void *data, struct xdg_toplevel *toplevel, int32_t width, int32_t height,
        struct wl_array *states) {
    struct window *window = data;
    (void)toplevel; (void)width; (void)height;
    bool activated = false;
    const uint32_t *state;
    wl_array_for_each(state, states) {
        if (*state == XDG_TOPLEVEL_STATE_ACTIVATED) {
            activated = true;
        }
    }
    window->activated = activated;
}

static void toplevel_close(void *data, struct xdg_toplevel *toplevel) {
    (void)data; (void)toplevel;
}

static const struct xdg_toplevel_listener toplevel_listener = {
    .configure = toplevel_configure, .close = toplevel_close
};

static struct wl_buffer *make_buffer(struct wl_shm *shm) {
    const int width = 64, height = 64, stride = width * 4, bytes = stride * height;
    char path[] = "/tmp/hikaru-activation-XXXXXX";
    const int fd = mkstemp(path);
    assert(fd >= 0 && unlink(path) == 0 && ftruncate(fd, bytes) == 0);
    void *pixels = mmap(NULL, (size_t)bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    assert(pixels != MAP_FAILED);
    memset(pixels, 0x7f, (size_t)bytes);
    assert(munmap(pixels, (size_t)bytes) == 0);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, bytes);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, width, height, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    return buffer;
}

static void map_window(struct wl_display *display, struct client *client, struct window *window,
        const char *title) {
    window->surface = wl_compositor_create_surface(client->compositor);
    window->xdg = xdg_wm_base_get_xdg_surface(client->wm_base, window->surface);
    window->toplevel = xdg_surface_get_toplevel(window->xdg);
    assert(xdg_surface_add_listener(window->xdg, &xdg_surface_listener, window) == 0);
    assert(xdg_toplevel_add_listener(window->toplevel, &toplevel_listener, window) == 0);
    xdg_toplevel_set_title(window->toplevel, title);
    wl_surface_commit(window->surface);
    assert(wait_for(display, &window->configured, true, 5000));
    window->buffer = make_buffer(client->shm);
    wl_surface_attach(window->surface, window->buffer, 0, 0);
    wl_surface_damage_buffer(window->surface, 0, 0, 64, 64);
    window->mapped = true;
    wl_surface_commit(window->surface);
    dispatch_for(display, 100);
}

static bool read_token(const char *path, char *token, size_t size) {
    FILE *file = fopen(path, "r");
    if (file == NULL) {
        return false;
    }
    const bool read = fgets(token, (int)size, file) != NULL;
    fclose(file);
    if (!read) {
        return false;
    }
    token[strcspn(token, "\r\n")] = '\0';
    return token[0] != '\0';
}

int main(int argc, char **argv) {
    assert(argc == 3);
    alarm(30);
    struct wl_display *display = wl_display_connect(NULL);
    assert(display != NULL);
    struct client client = {0};
    struct wl_registry *registry = wl_display_get_registry(display);
    assert(wl_registry_add_listener(registry, &registry_listener, &client) == 0);
    assert(wl_display_roundtrip(display) >= 0);
    assert(client.compositor && client.shm && client.wm_base && client.activation);

    /* An empty seat gives the first window the keyboard. */
    struct window first = {0};
    map_window(display, &client, &first, "activation-first");
    assert(wait_for(display, &first.activated, true, 5000));

    /* A second window of the same, already running client does not steal it. */
    struct window second = {0};
    map_window(display, &client, &second, "activation-second");
    dispatch_for(display, 300);
    assert(first.activated && !second.activated);

    /* Neither does a token Hikaru never issued. */
    xdg_activation_v1_activate(client.activation, "hikaru-test-not-a-token", second.surface);
    dispatch_for(display, 300);
    assert(first.activated && !second.activated);

    FILE *ready = fopen(argv[1], "w");
    assert(ready != NULL && fputs("ready\n", ready) >= 0 && fclose(ready) == 0);

    /* The launched process passes on the token from its environment. */
    char token[256];
    const int64_t deadline = now_ms() + 10000;
    while (!read_token(argv[2], token, sizeof(token))) {
        assert(now_ms() < deadline);
        dispatch_for(display, 20);
    }
    xdg_activation_v1_activate(client.activation, token, second.surface);
    assert(wait_for(display, &second.activated, true, 5000));
    assert(wait_for(display, &first.activated, false, 5000));

    for (struct window *window = &first; window != NULL; window = window == &first ? &second : NULL) {
        xdg_toplevel_destroy(window->toplevel);
        xdg_surface_destroy(window->xdg);
        wl_surface_destroy(window->surface);
        wl_buffer_destroy(window->buffer);
    }
    xdg_activation_v1_destroy(client.activation);
    xdg_wm_base_destroy(client.wm_base);
    wl_shm_destroy(client.shm);
    wl_compositor_destroy(client.compositor);
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    return 0;
}
