#include "scene_client.h"

#include <assert.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include "wlr-screencopy-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"

#define MAX_GLOBALS 96
#define MAX_OFFERS 32

struct buffer {
    struct wl_buffer *proxy;
    struct wl_list link;
};

struct client {
    struct wl_display *display;
    struct wl_registry *registry;
    void (*pump)(void *data);
    void *data;
    char *globals[MAX_GLOBALS];
    int global_count;
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct wl_seat *seat;
    struct wl_pointer *pointer;
    uint32_t button_serial;
    struct wl_output *output;
    struct xdg_wm_base *wm_base;
    struct wl_data_device_manager *data_manager;
    struct wl_data_device *data_device;
    struct wl_data_source *drag_source;
    struct wl_surface *drag_icon;
    struct wl_data_offer *offers[MAX_OFFERS];
    int offer_count;
    struct zwlr_screencopy_manager_v1 *screencopy;
    struct wl_list buffers;
    struct wl_list windows;
};

struct window {
    struct client *client;
    struct wl_surface *surface;
    struct xdg_surface *xdg;
    struct xdg_toplevel *toplevel;
    uint32_t color;
    bool configured;
    int pending_width, pending_height;
    int given_width, given_height;
    int width, height;
    struct wl_list link;
};

static int64_t now_ms(void) {
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

/* One turn for the compositor and one for the client. */
static bool turn(struct client *client) {
    while (wl_display_prepare_read(client->display) != 0) {
        if (wl_display_dispatch_pending(client->display) < 0) {
            return false;
        }
    }
    wl_display_flush(client->display);
    client->pump(client->data);
    struct pollfd readable = { .fd = wl_display_get_fd(client->display), .events = POLLIN };
    if (poll(&readable, 1, 0) > 0) {
        if (wl_display_read_events(client->display) < 0) {
            return false;
        }
    } else {
        wl_display_cancel_read(client->display);
    }
    return wl_display_dispatch_pending(client->display) >= 0;
}

static void sync_done(void *data, struct wl_callback *callback, uint32_t serial) {
    (void)callback;
    (void)serial;
    *(bool *)data = true;
}

static const struct wl_callback_listener sync_listener = { .done = sync_done };

bool client_sync(struct client *client) {
    bool alive = true;
    /* Twice: the answer to the first may make the client say something. */
    for (int round = 0; alive && round < 2; ++round) {
        bool done = false;
        struct wl_callback *callback = wl_display_sync(client->display);
        assert(wl_callback_add_listener(callback, &sync_listener, &done) == 0);
        const int64_t deadline = now_ms() + 5000;
        while (alive && !done) {
            assert(now_ms() < deadline);
            alive = turn(client);
        }
        wl_callback_destroy(callback);
    }
    return alive;
}

/* ---- buffers of one color ---- */

static void buffer_release(void *data, struct wl_buffer *proxy) {
    struct buffer *buffer = data;
    (void)proxy;
    wl_buffer_destroy(buffer->proxy);
    wl_list_remove(&buffer->link);
    free(buffer);
}

static const struct wl_buffer_listener buffer_listener = { .release = buffer_release };

static struct wl_buffer *shared_buffer(struct client *client, int width, int height, int stride,
        uint32_t format, uint32_t **pixels) {
    char name[] = "/tmp/hikaru-scene-XXXXXX";
    const int fd = mkstemp(name);
    const int size = stride * height;
    assert(fd >= 0 && unlink(name) == 0 && ftruncate(fd, size) == 0);
    *pixels = mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    assert(*pixels != MAP_FAILED);
    struct wl_shm_pool *pool = wl_shm_create_pool(client->shm, fd, size);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, width, height, stride, format);
    wl_shm_pool_destroy(pool);
    close(fd);
    return buffer;
}

static void fill(struct client *client, struct wl_surface *surface, int width, int height, uint32_t color) {
    struct buffer *buffer = calloc(1, sizeof(*buffer));
    uint32_t *pixels;
    assert(buffer != NULL);
    buffer->proxy = shared_buffer(client, width, height, width * 4, WL_SHM_FORMAT_ARGB8888, &pixels);
    for (int index = 0; index < width * height; ++index) {
        pixels[index] = 0xff000000u | color;
    }
    assert(munmap(pixels, (size_t)width * 4 * (size_t)height) == 0);
    assert(wl_buffer_add_listener(buffer->proxy, &buffer_listener, buffer) == 0);
    wl_list_insert(&client->buffers, &buffer->link);
    wl_surface_attach(surface, buffer->proxy, 0, 0);
    wl_surface_damage_buffer(surface, 0, 0, width, height);
    wl_surface_commit(surface);
}

/* ---- windows ---- */

static void redraw(struct window *window) {
    const int width = window->width > 0 ? window->width : window->given_width > 0 ? window->given_width : 200;
    const int height = window->height > 0 ? window->height : window->given_height > 0 ? window->given_height : 150;
    fill(window->client, window->surface, width, height, window->color);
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

static const struct xdg_toplevel_listener toplevel_listener = {
    .configure = toplevel_configure, .close = toplevel_close
};

static void surface_configure(void *data, struct xdg_surface *xdg, uint32_t serial) {
    struct window *window = data;
    xdg_surface_ack_configure(xdg, serial);
    window->given_width = window->pending_width;
    window->given_height = window->pending_height;
    window->configured = true;
    redraw(window);
}

static const struct xdg_surface_listener surface_listener = { .configure = surface_configure };

static void wm_ping(void *data, struct xdg_wm_base *base, uint32_t serial) {
    (void)data;
    xdg_wm_base_pong(base, serial);
}

static const struct xdg_wm_base_listener wm_listener = { .ping = wm_ping };

struct window *window_open(struct client *client, const char *app_id, uint32_t color) {
    struct window *window = calloc(1, sizeof(*window));
    assert(window != NULL);
    window->client = client;
    window->color = color;
    window->surface = wl_compositor_create_surface(client->compositor);
    window->xdg = xdg_wm_base_get_xdg_surface(client->wm_base, window->surface);
    assert(xdg_surface_add_listener(window->xdg, &surface_listener, window) == 0);
    window->toplevel = xdg_surface_get_toplevel(window->xdg);
    assert(xdg_toplevel_add_listener(window->toplevel, &toplevel_listener, window) == 0);
    xdg_toplevel_set_app_id(window->toplevel, app_id);
    wl_list_insert(&client->windows, &window->link);
    wl_surface_commit(window->surface);
    assert(client_sync(client) && window->configured && client_sync(client));
    return window;
}

void window_close(struct window *window) {
    xdg_toplevel_destroy(window->toplevel);
    xdg_surface_destroy(window->xdg);
    wl_surface_destroy(window->surface);
    wl_list_remove(&window->link);
    free(window);
}

void window_draw(struct window *window, int width, int height) {
    window->width = width;
    window->height = height;
    redraw(window);
    assert(client_sync(window->client));
}

/* ---- pointer and drags ---- */

static void pointer_enter(void *data, struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface,
        wl_fixed_t x, wl_fixed_t y) {
    (void)data;
    (void)pointer;
    (void)serial;
    (void)surface;
    (void)x;
    (void)y;
}

static void pointer_leave(void *data, struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface) {
    (void)data;
    (void)pointer;
    (void)serial;
    (void)surface;
}

static void pointer_motion(void *data, struct wl_pointer *pointer, uint32_t time, wl_fixed_t x, wl_fixed_t y) {
    (void)data;
    (void)pointer;
    (void)time;
    (void)x;
    (void)y;
}

static void pointer_button(void *data, struct wl_pointer *pointer, uint32_t serial, uint32_t time,
        uint32_t button, uint32_t state) {
    struct client *client = data;
    (void)pointer;
    (void)time;
    (void)button;
    if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
        client->button_serial = serial;
    }
}

static void pointer_axis(void *data, struct wl_pointer *pointer, uint32_t time, uint32_t axis, wl_fixed_t value) {
    (void)data;
    (void)pointer;
    (void)time;
    (void)axis;
    (void)value;
}

static const struct wl_pointer_listener pointer_listener = {
    .enter = pointer_enter, .leave = pointer_leave, .motion = pointer_motion,
    .button = pointer_button, .axis = pointer_axis
};

static void source_target(void *data, struct wl_data_source *source, const char *mime) {
    (void)data;
    (void)source;
    (void)mime;
}

static void source_send(void *data, struct wl_data_source *source, const char *mime, int32_t fd) {
    (void)data;
    (void)source;
    (void)mime;
    close(fd);
}

static void end_drag(struct client *client) {
    if (client->drag_source != NULL) {
        wl_data_source_destroy(client->drag_source);
        wl_surface_destroy(client->drag_icon);
        client->drag_source = NULL;
        client->drag_icon = NULL;
    }
}

static void source_cancelled(void *data, struct wl_data_source *source) {
    (void)source;
    end_drag(data);
}

static void source_dropped(void *data, struct wl_data_source *source) {
    (void)data;
    (void)source;
}

static void source_finished(void *data, struct wl_data_source *source) {
    (void)source;
    end_drag(data);
}

static void source_action(void *data, struct wl_data_source *source, uint32_t action) {
    (void)data;
    (void)source;
    (void)action;
}

static const struct wl_data_source_listener source_listener = {
    .target = source_target, .send = source_send, .cancelled = source_cancelled,
    .dnd_drop_performed = source_dropped, .dnd_finished = source_finished, .action = source_action
};

/* Kept until the end: destroying the offer of a drag cancels the drag. */
static void device_offer(void *data, struct wl_data_device *device, struct wl_data_offer *offer) {
    struct client *client = data;
    (void)device;
    assert(client->offer_count < MAX_OFFERS);
    client->offers[client->offer_count++] = offer;
}

static void device_enter(void *data, struct wl_data_device *device, uint32_t serial, struct wl_surface *surface,
        wl_fixed_t x, wl_fixed_t y, struct wl_data_offer *offer) {
    (void)data;
    (void)device;
    (void)serial;
    (void)surface;
    (void)x;
    (void)y;
    (void)offer;
}

static void device_leave(void *data, struct wl_data_device *device) {
    (void)data;
    (void)device;
}

static void device_motion(void *data, struct wl_data_device *device, uint32_t time, wl_fixed_t x, wl_fixed_t y) {
    (void)data;
    (void)device;
    (void)time;
    (void)x;
    (void)y;
}

static void device_drop(void *data, struct wl_data_device *device) {
    (void)data;
    (void)device;
}

static void device_selection(void *data, struct wl_data_device *device, struct wl_data_offer *offer) {
    (void)data;
    (void)device;
    (void)offer;
}

static const struct wl_data_device_listener device_listener = {
    .data_offer = device_offer, .enter = device_enter, .leave = device_leave, .motion = device_motion,
    .drop = device_drop, .selection = device_selection
};

uint32_t client_button_serial(const struct client *client) {
    return client->button_serial;
}

void client_drag(struct client *client, struct window *from, int width, int height, uint32_t color) {
    assert(client->button_serial != 0 && client->drag_source == NULL);
    client->drag_source = wl_data_device_manager_create_data_source(client->data_manager);
    assert(wl_data_source_add_listener(client->drag_source, &source_listener, client) == 0);
    wl_data_source_offer(client->drag_source, "text/plain");
    client->drag_icon = wl_compositor_create_surface(client->compositor);
    wl_data_device_start_drag(client->data_device, client->drag_source, from->surface, client->drag_icon,
        client->button_serial);
    fill(client, client->drag_icon, width, height, color);
    assert(client_sync(client));
}

/* ---- pictures of the screen ---- */

struct copy {
    uint32_t format, width, height, stride;
    bool described, ready, failed;
};

static void frame_buffer(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t format, uint32_t width,
        uint32_t height, uint32_t stride) {
    struct copy *copy = data;
    (void)frame;
    copy->format = format;
    copy->width = width;
    copy->height = height;
    copy->stride = stride;
    copy->described = true;
}

static void frame_flags(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t flags) {
    (void)data;
    (void)frame;
    (void)flags;
}

static void frame_ready(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t high, uint32_t low,
        uint32_t nanoseconds) {
    struct copy *copy = data;
    (void)frame;
    (void)high;
    (void)low;
    (void)nanoseconds;
    copy->ready = true;
}

static void frame_failed(void *data, struct zwlr_screencopy_frame_v1 *frame) {
    struct copy *copy = data;
    (void)frame;
    copy->failed = true;
}

static const struct zwlr_screencopy_frame_v1_listener frame_listener = {
    .buffer = frame_buffer, .flags = frame_flags, .ready = frame_ready, .failed = frame_failed
};

struct picture client_capture(struct client *client) {
    struct copy copy = {0};
    assert(client->screencopy != NULL && client->output != NULL && client_sync(client));
    struct zwlr_screencopy_frame_v1 *frame =
        zwlr_screencopy_manager_v1_capture_output(client->screencopy, 0, client->output);
    assert(zwlr_screencopy_frame_v1_add_listener(frame, &frame_listener, &copy) == 0);
    assert(client_sync(client) && copy.described);
    assert(copy.format == WL_SHM_FORMAT_XRGB8888 || copy.format == WL_SHM_FORMAT_ARGB8888);
    uint32_t *shared;
    struct wl_buffer *buffer = shared_buffer(client, (int)copy.width, (int)copy.height, (int)copy.stride,
        copy.format, &shared);
    zwlr_screencopy_frame_v1_copy(frame, buffer);
    const int64_t deadline = now_ms() + 5000;
    while (!copy.ready && !copy.failed) {
        assert(now_ms() < deadline && turn(client));
    }
    assert(copy.ready);
    struct picture picture = { .width = (int)copy.width, .height = (int)copy.height };
    picture.pixels = malloc((size_t)picture.width * (size_t)picture.height * sizeof(*picture.pixels));
    assert(picture.pixels != NULL);
    for (int y = 0; y < picture.height; ++y) {
        for (int x = 0; x < picture.width; ++x) {
            picture.pixels[y * picture.width + x] = shared[(size_t)y * (copy.stride / 4) + (size_t)x] & 0xffffffu;
        }
    }
    assert(munmap(shared, (size_t)copy.stride * copy.height) == 0);
    zwlr_screencopy_frame_v1_destroy(frame);
    wl_buffer_destroy(buffer);
    return picture;
}

uint32_t picture_at(const struct picture *picture, int x, int y) {
    assert(x >= 0 && y >= 0 && x < picture->width && y < picture->height);
    return picture->pixels[y * picture->width + x];
}

void picture_free(struct picture *picture) {
    free(picture->pixels);
    picture->pixels = NULL;
}

/* ---- the connection ---- */

static void global_added(void *data, struct wl_registry *registry, uint32_t name, const char *interface,
        uint32_t version) {
    struct client *client = data;
    (void)version;
    assert(client->global_count < MAX_GLOBALS);
    client->globals[client->global_count] = strdup(interface);
    assert(client->globals[client->global_count++] != NULL);
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        client->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        client->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, wl_seat_interface.name) == 0) {
        client->seat = wl_registry_bind(registry, name, &wl_seat_interface, 1);
    } else if (strcmp(interface, wl_output_interface.name) == 0 && client->output == NULL) {
        client->output = wl_registry_bind(registry, name, &wl_output_interface, 1);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
        client->wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
        assert(xdg_wm_base_add_listener(client->wm_base, &wm_listener, NULL) == 0);
    } else if (strcmp(interface, wl_data_device_manager_interface.name) == 0) {
        client->data_manager = wl_registry_bind(registry, name, &wl_data_device_manager_interface, 3);
    } else if (strcmp(interface, zwlr_screencopy_manager_v1_interface.name) == 0) {
        client->screencopy = wl_registry_bind(registry, name, &zwlr_screencopy_manager_v1_interface, 1);
    }
}

static void global_removed(void *data, struct wl_registry *registry, uint32_t name) {
    (void)data;
    (void)registry;
    (void)name;
}

static const struct wl_registry_listener registry_listener = {
    .global = global_added, .global_remove = global_removed
};

struct client *client_connect(const char *socket, void (*pump)(void *data), void *data) {
    struct client *client = calloc(1, sizeof(*client));
    assert(client != NULL);
    client->display = wl_display_connect(socket);
    if (client->display == NULL) {
        free(client);
        return NULL;
    }
    client->pump = pump;
    client->data = data;
    wl_list_init(&client->buffers);
    wl_list_init(&client->windows);
    client->registry = wl_display_get_registry(client->display);
    assert(wl_registry_add_listener(client->registry, &registry_listener, client) == 0);
    if (client_sync(client) && client->seat != NULL) {
        client->pointer = wl_seat_get_pointer(client->seat);
        assert(wl_pointer_add_listener(client->pointer, &pointer_listener, client) == 0);
        if (client->data_manager != NULL) {
            client->data_device = wl_data_device_manager_get_data_device(client->data_manager, client->seat);
            assert(wl_data_device_add_listener(client->data_device, &device_listener, client) == 0);
        }
        client_sync(client);
    }
    return client;
}

void client_disconnect(struct client *client) {
    struct window *window, *next_window;
    wl_list_for_each_safe(window, next_window, &client->windows, link) {
        window_close(window);
    }
    end_drag(client);
    for (int index = 0; index < client->offer_count; ++index) {
        wl_data_offer_destroy(client->offers[index]);
    }
    struct buffer *buffer, *next_buffer;
    wl_list_for_each_safe(buffer, next_buffer, &client->buffers, link) {
        buffer_release(buffer, buffer->proxy);
    }
    if (client->data_device != NULL) wl_data_device_destroy(client->data_device);
    if (client->data_manager != NULL) wl_data_device_manager_destroy(client->data_manager);
    if (client->screencopy != NULL) zwlr_screencopy_manager_v1_destroy(client->screencopy);
    if (client->wm_base != NULL) xdg_wm_base_destroy(client->wm_base);
    if (client->pointer != NULL) wl_pointer_destroy(client->pointer);
    if (client->seat != NULL) wl_seat_destroy(client->seat);
    if (client->output != NULL) wl_output_destroy(client->output);
    if (client->shm != NULL) wl_shm_destroy(client->shm);
    if (client->compositor != NULL) wl_compositor_destroy(client->compositor);
    wl_registry_destroy(client->registry);
    wl_display_flush(client->display);
    wl_display_disconnect(client->display);
    for (int index = 0; index < client->global_count; ++index) {
        free(client->globals[index]);
    }
    client->pump(client->data);
    free(client);
}

int client_global_count(const struct client *client) {
    return client->global_count;
}

const char *client_global(const struct client *client, int index) {
    assert(index >= 0 && index < client->global_count);
    return client->globals[index];
}

bool client_sees(const struct client *client, const char *interface) {
    for (int index = 0; index < client->global_count; ++index) {
        if (strcmp(client->globals[index], interface) == 0) {
            return true;
        }
    }
    return false;
}
