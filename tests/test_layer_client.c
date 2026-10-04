/* Layer-shell client for test_layer_lifecycle. argv: the names of output A
 * and output B. A bar maps at the bottom of A with a popup; a second surface
 * on B never commits. Prints "MAPPED x y" (the popup position the compositor
 * chose) once both are shown and CLOSED once the compositor closed both layer
 * surfaces, then exits 0. */
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"

struct named_output {
    struct wl_output *output;
    char name[64];
};

struct layer_client {
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct zwlr_layer_shell_v1 *layer_shell;
    struct xdg_wm_base *wm_base;
    struct named_output outputs[4];
    int output_count;
    bool configured;
    uint32_t configure_serial;
    int closed;
    bool popup_configured;
    bool popup_surface_configured;
    uint32_t popup_serial;
    int32_t popup_x;
    int32_t popup_y;
    bool popup_done;
};

static void output_geometry(void *data, struct wl_output *output, int32_t x, int32_t y, int32_t physical_width,
        int32_t physical_height, int32_t subpixel, const char *make, const char *model, int32_t transform) {
    (void)data, (void)output, (void)x, (void)y, (void)physical_width, (void)physical_height;
    (void)subpixel, (void)make, (void)model, (void)transform;
}

static void output_mode(void *data, struct wl_output *output, uint32_t flags, int32_t width, int32_t height,
        int32_t refresh) {
    (void)data, (void)output, (void)flags, (void)width, (void)height, (void)refresh;
}

static void output_done(void *data, struct wl_output *output) {
    (void)data, (void)output;
}

static void output_scale(void *data, struct wl_output *output, int32_t factor) {
    (void)data, (void)output, (void)factor;
}

static void output_name(void *data, struct wl_output *output, const char *name) {
    struct named_output *named = data;
    (void)output;
    assert(strlen(name) < sizeof(named->name));
    strcpy(named->name, name);
}

static void output_description(void *data, struct wl_output *output, const char *description) {
    (void)data, (void)output, (void)description;
}

static const struct wl_output_listener output_listener = {
    .geometry = output_geometry, .mode = output_mode, .done = output_done, .scale = output_scale,
    .name = output_name, .description = output_description
};

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
        const char *interface, uint32_t version) {
    struct layer_client *client = data;
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        client->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        client->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
        client->wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 3);
    } else if (strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0) {
        client->layer_shell = wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, 4);
    } else if (strcmp(interface, wl_output_interface.name) == 0 && version >= 4 &&
            client->output_count < (int)(sizeof(client->outputs) / sizeof(client->outputs[0]))) {
        struct named_output *named = &client->outputs[client->output_count++];
        named->output = wl_registry_bind(registry, name, &wl_output_interface, 4);
        assert(wl_output_add_listener(named->output, &output_listener, named) == 0);
    }
}

static void registry_remove(void *data, struct wl_registry *registry, uint32_t name) {
    (void)data, (void)registry, (void)name;
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global, .global_remove = registry_remove
};

static void layer_configure(void *data, struct zwlr_layer_surface_v1 *surface, uint32_t serial,
        uint32_t width, uint32_t height) {
    struct layer_client *client = data;
    (void)surface, (void)width, (void)height;
    client->configured = true;
    client->configure_serial = serial;
}

static void layer_closed(void *data, struct zwlr_layer_surface_v1 *surface) {
    struct layer_client *client = data;
    (void)surface;
    client->closed += 1;
}

static const struct zwlr_layer_surface_v1_listener layer_listener = {
    .configure = layer_configure, .closed = layer_closed
};

static void popup_configure(void *data, struct xdg_popup *popup, int32_t x, int32_t y,
        int32_t width, int32_t height) {
    struct layer_client *client = data;
    (void)popup, (void)width, (void)height;
    client->popup_configured = true;
    client->popup_x = x;
    client->popup_y = y;
}

static void popup_done(void *data, struct xdg_popup *popup) {
    struct layer_client *client = data;
    (void)popup;
    client->popup_done = true;
}

static void popup_repositioned(void *data, struct xdg_popup *popup, uint32_t token) {
    (void)data, (void)popup, (void)token;
}

static const struct xdg_popup_listener popup_listener = {
    .configure = popup_configure, .popup_done = popup_done, .repositioned = popup_repositioned
};

static void popup_surface_configure(void *data, struct xdg_surface *surface, uint32_t serial) {
    struct layer_client *client = data;
    (void)surface;
    client->popup_surface_configured = true;
    client->popup_serial = serial;
}

static const struct xdg_surface_listener popup_surface_listener = {
    .configure = popup_surface_configure
};

static void wm_base_ping(void *data, struct xdg_wm_base *wm_base, uint32_t serial) {
    (void)data;
    xdg_wm_base_pong(wm_base, serial);
}

static const struct xdg_wm_base_listener wm_base_listener = { .ping = wm_base_ping };

static struct wl_output *output_named(struct layer_client *client, const char *name) {
    for (int index = 0; index < client->output_count; ++index) {
        if (strcmp(client->outputs[index].name, name) == 0) {
            return client->outputs[index].output;
        }
    }
    return NULL;
}

static struct wl_buffer *make_buffer(struct wl_shm *shm, int width, int height) {
    char filename[] = "/tmp/hikaru-layer-buffer-XXXXXX";
    const int descriptor = mkstemp(filename);
    const int stride = width * 4;
    assert(descriptor >= 0 && unlink(filename) == 0 && ftruncate(descriptor, stride * height) == 0);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, descriptor, stride * height);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, width, height, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(descriptor);
    return buffer;
}

int main(int argc, char **argv) {
    assert(argc == 3);
    alarm(10);
    struct wl_display *display = wl_display_connect(NULL);
    assert(display != NULL);
    struct layer_client client = {0};
    struct wl_registry *registry = wl_display_get_registry(display);
    assert(wl_registry_add_listener(registry, &registry_listener, &client) == 0);
    assert(wl_display_roundtrip(display) >= 0 && wl_display_roundtrip(display) >= 0);
    assert(client.compositor != NULL && client.shm != NULL && client.layer_shell != NULL &&
        client.wm_base != NULL);
    assert(xdg_wm_base_add_listener(client.wm_base, &wm_base_listener, &client) == 0);
    struct wl_output *output_a = output_named(&client, argv[1]);
    struct wl_output *output_b = output_named(&client, argv[2]);
    assert(output_a != NULL && output_b != NULL);

    /* Created and never committed: the compositor must not configure it
     * while it arranges the other surfaces. */
    struct wl_surface *waiting_surface = wl_compositor_create_surface(client.compositor);
    struct zwlr_layer_surface_v1 *waiting = zwlr_layer_shell_v1_get_layer_surface(client.layer_shell,
        waiting_surface, output_b, ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM, "waiting");
    assert(zwlr_layer_surface_v1_add_listener(waiting, &layer_listener, &client) == 0);

    struct wl_surface *bar_surface = wl_compositor_create_surface(client.compositor);
    struct zwlr_layer_surface_v1 *bar = zwlr_layer_shell_v1_get_layer_surface(client.layer_shell,
        bar_surface, output_a, ZWLR_LAYER_SHELL_V1_LAYER_TOP, "bar");
    assert(zwlr_layer_surface_v1_add_listener(bar, &layer_listener, &client) == 0);
    zwlr_layer_surface_v1_set_size(bar, 0, 20);
    zwlr_layer_surface_v1_set_anchor(bar, ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
        ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_exclusive_zone(bar, 20);
    wl_surface_commit(bar_surface);
    while (!client.configured) {
        assert(wl_display_dispatch(display) >= 0);
    }
    zwlr_layer_surface_v1_ack_configure(bar, client.configure_serial);
    struct wl_buffer *buffer = make_buffer(client.shm, 320, 20);
    wl_surface_attach(bar_surface, buffer, 0, 0);
    wl_surface_commit(bar_surface);
    assert(wl_display_roundtrip(display) >= 0);
    assert(client.closed == 0);

    /* A layer popup is made without a parent and given one by the layer
     * surface. It opens downward from the top edge of a bar at the bottom of
     * the output, so it must slide up to stay on that output. */
    struct xdg_positioner *positioner = xdg_wm_base_create_positioner(client.wm_base);
    xdg_positioner_set_size(positioner, 50, 30);
    xdg_positioner_set_anchor_rect(positioner, 0, 0, 320, 20);
    xdg_positioner_set_anchor(positioner, XDG_POSITIONER_ANCHOR_TOP);
    xdg_positioner_set_gravity(positioner, XDG_POSITIONER_GRAVITY_BOTTOM);
    xdg_positioner_set_constraint_adjustment(positioner, XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y);
    struct wl_surface *popup_surface = wl_compositor_create_surface(client.compositor);
    struct xdg_surface *popup_xdg = xdg_wm_base_get_xdg_surface(client.wm_base, popup_surface);
    assert(xdg_surface_add_listener(popup_xdg, &popup_surface_listener, &client) == 0);
    struct xdg_popup *popup = xdg_surface_get_popup(popup_xdg, NULL, positioner);
    assert(xdg_popup_add_listener(popup, &popup_listener, &client) == 0);
    zwlr_layer_surface_v1_get_popup(bar, popup);
    xdg_positioner_destroy(positioner);
    wl_surface_commit(popup_surface);
    while (!client.popup_surface_configured && !client.popup_done) {
        assert(wl_display_dispatch(display) >= 0);
    }
    assert(!client.popup_done && client.popup_configured);
    xdg_surface_ack_configure(popup_xdg, client.popup_serial);
    struct wl_buffer *popup_buffer = make_buffer(client.shm, 50, 30);
    wl_surface_attach(popup_surface, popup_buffer, 0, 0);
    wl_surface_commit(popup_surface);
    assert(wl_display_roundtrip(display) >= 0);
    assert(!client.popup_done);
    printf("MAPPED %d %d\n", client.popup_x, client.popup_y);
    fflush(stdout);

    while (client.closed < 2) {
        assert(wl_display_dispatch(display) >= 0);
    }
    /* Closing the bar dismissed its popup. */
    assert(client.popup_done);
    puts("CLOSED");
    fflush(stdout);
    xdg_popup_destroy(popup);
    xdg_surface_destroy(popup_xdg);
    wl_surface_destroy(popup_surface);
    wl_buffer_destroy(popup_buffer);
    xdg_wm_base_destroy(client.wm_base);
    zwlr_layer_surface_v1_destroy(bar);
    zwlr_layer_surface_v1_destroy(waiting);
    wl_surface_destroy(bar_surface);
    wl_surface_destroy(waiting_surface);
    wl_buffer_destroy(buffer);
    zwlr_layer_shell_v1_destroy(client.layer_shell);
    for (int index = 0; index < client.output_count; ++index) {
        wl_output_destroy(client.outputs[index].output);
    }
    wl_shm_destroy(client.shm);
    wl_compositor_destroy(client.compositor);
    wl_registry_destroy(registry);
    wl_display_roundtrip(display);
    wl_display_disconnect(display);
    return 0;
}
