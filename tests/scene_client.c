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
#include "ext-session-lock-v1-client-protocol.h"
#include "pointer-constraints-unstable-v1-client-protocol.h"
#define namespace name_space
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace
#include "wlr-screencopy-unstable-v1-client-protocol.h"
#include "xdg-activation-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"

#define MAX_GLOBALS 96
#define MAX_OFFERS 32
#define MAX_OUTPUTS 4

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
    uint32_t global_numbers[MAX_GLOBALS];
    int global_count;
    struct wl_compositor *compositor;
    struct wl_subcompositor *subcompositor;
    struct xdg_activation_v1 *activation;
    struct wl_shm *shm;
    struct wl_seat *seat;
    struct wl_pointer *pointer;
    struct wl_keyboard *keyboard;
    struct wl_touch *touch;
    int touch_events;
    int touch_cancels;
    bool has_pointer;
    struct zwp_pointer_constraints_v1 *constraints;
    struct zwp_locked_pointer_v1 *held;
    bool holds_pointer;
    uint32_t enter_serial;
    struct wl_surface *cursor;
    bool has_keyboard;
    int key_events;
    uint32_t button_serial;
    struct wl_output *outputs[MAX_OUTPUTS];
    int output_count;
    struct xdg_wm_base *wm_base;
    struct wl_data_device_manager *data_manager;
    struct wl_data_device *data_device;
    struct wl_data_source *drag_source;
    struct wl_surface *drag_icon;
    struct wl_data_offer *offers[MAX_OFFERS];
    int offer_count;
    struct ext_session_lock_manager_v1 *lock_manager;
    struct ext_session_lock_v1 *lock;
    bool locked;
    struct wl_surface *cover;
    struct ext_session_lock_surface_v1 *lock_surface;
    uint32_t cover_color;
    struct zwlr_screencopy_manager_v1 *screencopy;
    struct zwlr_layer_shell_v1 *layer_shell;
    struct wl_list buffers;
    struct wl_list windows;
};

struct window {
    struct client *client;
    struct wl_surface *surface;
    struct xdg_surface *xdg;
    struct xdg_toplevel *toplevel;
    struct xdg_popup *popup;
    struct zwlr_layer_surface_v1 *layer;
    bool dismissed;
    struct wl_surface *attached;
    struct wl_subsurface *attached_role;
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

bool client_alive(const struct client *client) {
    return wl_display_get_error(client->display) == 0;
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

static void fill_at(struct client *client, struct wl_surface *surface, int width, int height, uint32_t color,
        int dx, int dy) {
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
    wl_surface_attach(surface, buffer->proxy, dx, dy);
    wl_surface_damage_buffer(surface, 0, 0, width, height);
    wl_surface_commit(surface);
}

static void fill(struct client *client, struct wl_surface *surface, int width, int height, uint32_t color) {
    fill_at(client, surface, width, height, color, 0, 0);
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

static struct window *new_surface(struct client *client, uint32_t color) {
    struct window *window = calloc(1, sizeof(*window));
    assert(window != NULL);
    window->client = client;
    window->color = color;
    window->surface = wl_compositor_create_surface(client->compositor);
    /* The newest first, so that menus close before what they are on. */
    wl_list_insert(&client->windows, &window->link);
    return window;
}

static struct window *new_window(struct client *client, uint32_t color) {
    struct window *window = new_surface(client, color);
    window->xdg = xdg_wm_base_get_xdg_surface(client->wm_base, window->surface);
    assert(xdg_surface_add_listener(window->xdg, &surface_listener, window) == 0);
    return window;
}

static void layer_configure(void *data, struct zwlr_layer_surface_v1 *layer, uint32_t serial, uint32_t width,
        uint32_t height) {
    struct window *window = data;
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    window->given_width = (int)width;
    window->given_height = (int)height;
    window->configured = true;
    redraw(window);
}

static void layer_closed(void *data, struct zwlr_layer_surface_v1 *layer) {
    (void)data;
    (void)layer;
}

static const struct zwlr_layer_surface_v1_listener layer_listener = {
    .configure = layer_configure, .closed = layer_closed
};

struct window *window_panel(struct client *client, enum panel_kind kind, int height, uint32_t color) {
    struct window *window = new_surface(client, color);
    window->layer = zwlr_layer_shell_v1_get_layer_surface(client->layer_shell, window->surface, client->outputs[0],
        kind == PANEL_NOTIFICATION ? ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY : ZWLR_LAYER_SHELL_V1_LAYER_TOP, "test");
    assert(zwlr_layer_surface_v1_add_listener(window->layer, &layer_listener, window) == 0);
    zwlr_layer_surface_v1_set_size(window->layer, 0, (uint32_t)height);
    zwlr_layer_surface_v1_set_anchor(window->layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
        ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_exclusive_zone(window->layer, kind == PANEL_BAR ? height : -1);
    zwlr_layer_surface_v1_set_keyboard_interactivity(window->layer, kind == PANEL_MENU ? 1 : 0);
    wl_surface_commit(window->surface);
    assert(client_sync(client) && window->configured && client_sync(client));
    return window;
}

struct window *window_open(struct client *client, const char *app_id, uint32_t color) {
    struct window *window = new_window(client, color);
    window->toplevel = xdg_surface_get_toplevel(window->xdg);
    assert(xdg_toplevel_add_listener(window->toplevel, &toplevel_listener, window) == 0);
    xdg_toplevel_set_app_id(window->toplevel, app_id);
    wl_surface_commit(window->surface);
    assert(client_sync(client) && window->configured && client_sync(client));
    return window;
}

void window_geometry(struct window *window, int x, int y, int width, int height) {
    xdg_surface_set_window_geometry(window->xdg, x, y, width, height);
    redraw(window);
    assert(client_sync(window->client));
}

void window_attach(struct window *window, int x, int y, int width, int height, uint32_t color) {
    struct client *client = window->client;
    window->attached = wl_compositor_create_surface(client->compositor);
    window->attached_role = wl_subcompositor_get_subsurface(client->subcompositor, window->attached, window->surface);
    wl_subsurface_set_position(window->attached_role, x, y);
    wl_subsurface_set_desync(window->attached_role);
    fill(client, window->attached, width, height, color);
    redraw(window);
    assert(client_sync(client));
}

void window_fullscreen(struct window *window, bool on) {
    if (on) {
        xdg_toplevel_set_fullscreen(window->toplevel, NULL);
    } else {
        xdg_toplevel_unset_fullscreen(window->toplevel);
    }
    assert(client_sync(window->client) && client_sync(window->client));
}

void window_maximize(struct window *window, bool on) {
    if (on) {
        xdg_toplevel_set_maximized(window->toplevel);
    } else {
        xdg_toplevel_unset_maximized(window->toplevel);
    }
    assert(client_sync(window->client) && client_sync(window->client));
}

void window_given_size(const struct window *window, int *width, int *height) {
    *width = window->given_width;
    *height = window->given_height;
}

static void token_done(void *data, struct xdg_activation_token_v1 *token, const char *name) {
    struct window *window = data;
    xdg_activation_v1_activate(window->client->activation, name, window->surface);
    xdg_activation_token_v1_destroy(token);
}

static const struct xdg_activation_token_v1_listener token_listener = { .done = token_done };

void window_activate(struct window *window) {
    struct client *client = window->client;
    struct xdg_activation_token_v1 *token = xdg_activation_v1_get_activation_token(client->activation);
    assert(xdg_activation_token_v1_add_listener(token, &token_listener, window) == 0);
    xdg_activation_token_v1_set_serial(token, client->button_serial, client->seat);
    xdg_activation_token_v1_commit(token);
    assert(client_sync(client) && client_sync(client));
}

static void popup_configure(void *data, struct xdg_popup *popup, int32_t x, int32_t y, int32_t width,
        int32_t height) {
    struct window *window = data;
    (void)popup;
    (void)x;
    (void)y;
    window->pending_width = width;
    window->pending_height = height;
}

static void popup_done(void *data, struct xdg_popup *popup) {
    struct window *window = data;
    (void)popup;
    window->dismissed = true;
}

static const struct xdg_popup_listener popup_listener = { .configure = popup_configure, .popup_done = popup_done };

static struct window *new_popup(struct window *parent, int x, int y, int width, int height, uint32_t color,
        bool grab, bool slide) {
    struct client *client = parent->client;
    struct window *window = new_window(client, color);
    struct xdg_positioner *positioner = xdg_wm_base_create_positioner(client->wm_base);
    xdg_positioner_set_size(positioner, width, height);
    xdg_positioner_set_anchor_rect(positioner, x, y, 1, 1);
    xdg_positioner_set_anchor(positioner, XDG_POSITIONER_ANCHOR_TOP_LEFT);
    xdg_positioner_set_gravity(positioner, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
    if (slide) {
        xdg_positioner_set_constraint_adjustment(positioner,
            XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y);
    }
    window->popup = xdg_surface_get_popup(window->xdg, parent->xdg, positioner);
    assert(xdg_popup_add_listener(window->popup, &popup_listener, window) == 0);
    xdg_positioner_destroy(positioner);
    if (grab) {
        xdg_popup_grab(window->popup, client->seat, client->button_serial);
    }
    return window;
}

static struct window *show_popup(struct window *window) {
    wl_surface_commit(window->surface);
    assert(client_sync(window->client) && client_sync(window->client));
    return window;
}

struct window *window_popup(struct window *parent, int x, int y, int width, int height, uint32_t color, bool grab) {
    return show_popup(new_popup(parent, x, y, width, height, color, grab, false));
}

struct window *window_sliding_popup(struct window *parent, int x, int y, int width, int height, uint32_t color) {
    return show_popup(new_popup(parent, x, y, width, height, color, false, true));
}

struct window *window_hidden_popup(struct window *parent) {
    struct window *window = new_popup(parent, 0, 0, 10, 10, 0, true, false);
    assert(client_sync(window->client));
    return window;
}

bool window_dismissed(const struct window *window) {
    return window->dismissed;
}

void window_close(struct window *window) {
    if (window->popup != NULL) {
        xdg_popup_destroy(window->popup);
    }
    if (window->toplevel != NULL) {
        xdg_toplevel_destroy(window->toplevel);
    }
    if (window->attached != NULL) {
        wl_subsurface_destroy(window->attached_role);
        wl_surface_destroy(window->attached);
    }
    if (window->layer != NULL) {
        zwlr_layer_surface_v1_destroy(window->layer);
    } else {
        xdg_surface_destroy(window->xdg);
    }
    wl_surface_destroy(window->surface);
    wl_list_remove(&window->link);
    wl_display_flush(window->client->display);
    window->client->pump(window->client->data);
    free(window);
}

void window_draw(struct window *window, int width, int height) {
    window->width = width;
    window->height = height;
    redraw(window);
    assert(client_sync(window->client));
}

/* ---- keyboard, pointer, and drags ---- */

static void keyboard_keymap(void *data, struct wl_keyboard *keyboard, uint32_t format, int32_t fd, uint32_t size) {
    (void)data;
    (void)keyboard;
    (void)format;
    (void)size;
    close(fd);
}

static void keyboard_enter(void *data, struct wl_keyboard *keyboard, uint32_t serial, struct wl_surface *surface,
        struct wl_array *keys) {
    struct client *client = data;
    (void)keyboard;
    (void)serial;
    (void)surface;
    (void)keys;
    client->has_keyboard = true;
}

static void keyboard_leave(void *data, struct wl_keyboard *keyboard, uint32_t serial, struct wl_surface *surface) {
    struct client *client = data;
    (void)keyboard;
    (void)serial;
    (void)surface;
    client->has_keyboard = false;
}

static void keyboard_key(void *data, struct wl_keyboard *keyboard, uint32_t serial, uint32_t time, uint32_t key,
        uint32_t state) {
    struct client *client = data;
    (void)keyboard;
    (void)serial;
    (void)time;
    (void)key;
    (void)state;
    client->key_events += 1;
}

static void keyboard_modifiers(void *data, struct wl_keyboard *keyboard, uint32_t serial, uint32_t depressed,
        uint32_t latched, uint32_t locked, uint32_t group) {
    (void)data;
    (void)keyboard;
    (void)serial;
    (void)depressed;
    (void)latched;
    (void)locked;
    (void)group;
}

static const struct wl_keyboard_listener keyboard_listener = {
    .keymap = keyboard_keymap, .enter = keyboard_enter, .leave = keyboard_leave,
    .key = keyboard_key, .modifiers = keyboard_modifiers
};

bool client_has_keyboard(const struct client *client) {
    return client->has_keyboard;
}

bool client_has_pointer(const struct client *client) {
    return client->has_pointer;
}

int client_key_events(const struct client *client) {
    return client->key_events;
}

static void pointer_enter(void *data, struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface,
        wl_fixed_t x, wl_fixed_t y) {
    ((struct client *)data)->has_pointer = true;
    ((struct client *)data)->enter_serial = serial;
    (void)pointer;
    (void)surface;
    (void)x;
    (void)y;
}

static void pointer_leave(void *data, struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface) {
    ((struct client *)data)->has_pointer = false;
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

static void touch_down(void *data, struct wl_touch *touch, uint32_t serial, uint32_t time,
        struct wl_surface *surface, int32_t id, wl_fixed_t x, wl_fixed_t y) {
    (void)touch;
    (void)serial;
    (void)time;
    (void)surface;
    (void)id;
    (void)x;
    (void)y;
    ((struct client *)data)->touch_events += 1;
}

static void touch_up(void *data, struct wl_touch *touch, uint32_t serial, uint32_t time, int32_t id) {
    (void)touch;
    (void)serial;
    (void)time;
    (void)id;
    ((struct client *)data)->touch_events += 1;
}

static void touch_motion(void *data, struct wl_touch *touch, uint32_t time, int32_t id, wl_fixed_t x, wl_fixed_t y) {
    (void)touch;
    (void)time;
    (void)id;
    (void)x;
    (void)y;
    ((struct client *)data)->touch_events += 1;
}

static void touch_frame(void *data, struct wl_touch *touch) {
    (void)data;
    (void)touch;
}

static void touch_cancel(void *data, struct wl_touch *touch) {
    (void)touch;
    ((struct client *)data)->touch_cancels += 1;
}

static const struct wl_touch_listener touch_listener = {
    .down = touch_down, .up = touch_up, .motion = touch_motion, .frame = touch_frame, .cancel = touch_cancel
};

int client_touch_events(const struct client *client) {
    return client->touch_events;
}

int client_touch_cancels(const struct client *client) {
    return client->touch_cancels;
}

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
        client->drag_source = NULL;
    }
    if (client->drag_icon != NULL) {
        wl_surface_destroy(client->drag_icon);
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

void client_cursor(struct client *client, int width, int height, int hotspot_x, int hotspot_y) {
    assert(client->has_pointer);
    if (client->cursor == NULL) {
        client->cursor = wl_compositor_create_surface(client->compositor);
    }
    fill(client, client->cursor, width, height, 0xff00ffu);
    wl_pointer_set_cursor(client->pointer, client->enter_serial, client->cursor, hotspot_x, hotspot_y);
    assert(client_sync(client));
}

void client_cursor_change(struct client *client, int width, int height, int dx, int dy) {
    fill_at(client, client->cursor, width, height, 0xff00ffu, dx, dy);
    assert(client_sync(client));
}

static void pointer_held(void *data, struct zwp_locked_pointer_v1 *held) {
    (void)held;
    ((struct client *)data)->holds_pointer = true;
}

static void pointer_freed(void *data, struct zwp_locked_pointer_v1 *held) {
    (void)held;
    ((struct client *)data)->holds_pointer = false;
}

static const struct zwp_locked_pointer_v1_listener held_listener = { .locked = pointer_held, .unlocked = pointer_freed };

void window_hold_pointer(struct window *window) {
    struct client *client = window->client;
    client->held = zwp_pointer_constraints_v1_lock_pointer(client->constraints, window->surface, client->pointer,
        NULL, ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT);
    assert(zwp_locked_pointer_v1_add_listener(client->held, &held_listener, client) == 0);
    assert(client_sync(client));
}

bool client_holds_pointer(const struct client *client) {
    return client->holds_pointer;
}

uint32_t client_button_serial(const struct client *client) {
    return client->button_serial;
}

void client_drag(struct client *client, struct window *from, bool data, int width, int height, uint32_t color) {
    assert(client->button_serial != 0 && client->drag_source == NULL && client->drag_icon == NULL);
    if (data) {
        client->drag_source = wl_data_device_manager_create_data_source(client->data_manager);
        assert(wl_data_source_add_listener(client->drag_source, &source_listener, client) == 0);
        wl_data_source_offer(client->drag_source, "text/plain");
    }
    client->drag_icon = wl_compositor_create_surface(client->compositor);
    wl_data_device_start_drag(client->data_device, client->drag_source, from->surface, client->drag_icon,
        client->button_serial);
    fill(client, client->drag_icon, width, height, color);
    assert(client_sync(client));
}

void client_end_drag(struct client *client) {
    end_drag(client);
    assert(client_sync(client));
}

/* ---- the lock ---- */

static void lock_locked(void *data, struct ext_session_lock_v1 *lock) {
    (void)lock;
    ((struct client *)data)->locked = true;
}

static void lock_finished(void *data, struct ext_session_lock_v1 *lock) {
    (void)data;
    (void)lock;
}

static const struct ext_session_lock_v1_listener lock_listener = { .locked = lock_locked, .finished = lock_finished };

static void cover_configure(void *data, struct ext_session_lock_surface_v1 *surface, uint32_t serial,
        uint32_t width, uint32_t height) {
    struct client *client = data;
    ext_session_lock_surface_v1_ack_configure(surface, serial);
    fill(client, client->cover, (int)width, (int)height, client->cover_color);
}

static const struct ext_session_lock_surface_v1_listener cover_listener = { .configure = cover_configure };

void client_lock(struct client *client) {
    assert(client->lock_manager != NULL && client->lock == NULL);
    client->locked = false;
    client->lock = ext_session_lock_manager_v1_lock(client->lock_manager);
    assert(ext_session_lock_v1_add_listener(client->lock, &lock_listener, client) == 0);
    assert(client_sync(client));
}

void client_cover(struct client *client, uint32_t color) {
    client->cover_color = color;
    client->cover = wl_compositor_create_surface(client->compositor);
    client->lock_surface = ext_session_lock_v1_get_lock_surface(client->lock, client->cover, client->outputs[0]);
    assert(ext_session_lock_surface_v1_add_listener(client->lock_surface, &cover_listener, client) == 0);
    /* Once every output shows it. Unlocking before that is an error. */
    const int64_t deadline = now_ms() + 5000;
    while (!client->locked) {
        assert(now_ms() < deadline && client_sync(client));
    }
}

void client_unlock(struct client *client) {
    ext_session_lock_v1_unlock_and_destroy(client->lock);
    client->lock = NULL;
    if (client->cover != NULL) {
        ext_session_lock_surface_v1_destroy(client->lock_surface);
        wl_surface_destroy(client->cover);
        client->cover = NULL;
    }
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
    return client_capture_output(client, 0);
}

struct picture client_capture_output(struct client *client, int output) {
    struct copy copy = {0};
    assert(client->screencopy != NULL && client_sync(client) && output < client->output_count);
    struct zwlr_screencopy_frame_v1 *frame =
        zwlr_screencopy_manager_v1_capture_output(client->screencopy, 0, client->outputs[output]);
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
    client->global_numbers[client->global_count] = name;
    client->globals[client->global_count] = strdup(interface);
    assert(client->globals[client->global_count++] != NULL);
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        client->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, wl_subcompositor_interface.name) == 0) {
        client->subcompositor = wl_registry_bind(registry, name, &wl_subcompositor_interface, 1);
    } else if (strcmp(interface, xdg_activation_v1_interface.name) == 0) {
        client->activation = wl_registry_bind(registry, name, &xdg_activation_v1_interface, 1);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        client->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, wl_seat_interface.name) == 0) {
        client->seat = wl_registry_bind(registry, name, &wl_seat_interface, 1);
    } else if (strcmp(interface, wl_output_interface.name) == 0 && client->output_count < MAX_OUTPUTS) {
        client->outputs[client->output_count++] = wl_registry_bind(registry, name, &wl_output_interface, 1);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
        client->wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
        assert(xdg_wm_base_add_listener(client->wm_base, &wm_listener, NULL) == 0);
    } else if (strcmp(interface, wl_data_device_manager_interface.name) == 0) {
        client->data_manager = wl_registry_bind(registry, name, &wl_data_device_manager_interface, 3);
    } else if (strcmp(interface, ext_session_lock_manager_v1_interface.name) == 0) {
        client->lock_manager = wl_registry_bind(registry, name, &ext_session_lock_manager_v1_interface, 1);
    } else if (strcmp(interface, zwp_pointer_constraints_v1_interface.name) == 0) {
        client->constraints = wl_registry_bind(registry, name, &zwp_pointer_constraints_v1_interface, 1);
    } else if (strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0) {
        client->layer_shell = wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, 1);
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
        client->keyboard = wl_seat_get_keyboard(client->seat);
        assert(wl_keyboard_add_listener(client->keyboard, &keyboard_listener, client) == 0);
        client->touch = wl_seat_get_touch(client->seat);
        assert(wl_touch_add_listener(client->touch, &touch_listener, client) == 0);
        if (client->data_manager != NULL) {
            client->data_device = wl_data_device_manager_get_data_device(client->data_manager, client->seat);
            assert(wl_data_device_add_listener(client->data_device, &device_listener, client) == 0);
        }
        client_sync(client);
    }
    return client;
}

void client_disconnect(struct client *client) {
    if (client->held != NULL) zwp_locked_pointer_v1_destroy(client->held);
    if (client->constraints != NULL) zwp_pointer_constraints_v1_destroy(client->constraints);
    struct window *window, *next_window;
    wl_list_for_each_safe(window, next_window, &client->windows, link) {
        window_close(window);
    }
    end_drag(client);
    if (client->cursor != NULL) wl_surface_destroy(client->cursor);
    if (client->activation != NULL) xdg_activation_v1_destroy(client->activation);
    if (client->subcompositor != NULL) wl_subcompositor_destroy(client->subcompositor);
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
    if (client->layer_shell != NULL) zwlr_layer_shell_v1_destroy(client->layer_shell);
    if (client->wm_base != NULL) xdg_wm_base_destroy(client->wm_base);
    if (client->lock_manager != NULL) ext_session_lock_manager_v1_destroy(client->lock_manager);
    if (client->touch != NULL) wl_touch_destroy(client->touch);
    if (client->keyboard != NULL) wl_keyboard_destroy(client->keyboard);
    if (client->pointer != NULL) wl_pointer_destroy(client->pointer);
    if (client->seat != NULL) wl_seat_destroy(client->seat);
    for (int index = 0; index < client->output_count; ++index) {
        wl_output_destroy(client->outputs[index]);
    }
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

uint32_t client_global_number(const struct client *client, const char *interface) {
    for (int index = 0; index < client->global_count; ++index) {
        if (strcmp(client->globals[index], interface) == 0) {
            return client->global_numbers[index];
        }
    }
    return 0;
}

void client_bind_screencopy(struct client *client, uint32_t number) {
    client->screencopy = wl_registry_bind(client->registry, number, &zwlr_screencopy_manager_v1_interface, 1);
}

bool client_sees(const struct client *client, const char *interface) {
    for (int index = 0; index < client->global_count; ++index) {
        if (strcmp(client->globals[index], interface) == 0) {
            return true;
        }
    }
    return false;
}
