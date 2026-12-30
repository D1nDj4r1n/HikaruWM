#include <assert.h>
#include "hikaru_evdev.h"
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "hikaru_test_pdeath.h"
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-client.h>
#include "xdg-shell-client-protocol.h"
#include "keyboard-shortcuts-inhibit-unstable-v1-client-protocol.h"
#include "pointer-constraints-unstable-v1-client-protocol.h"
#include "relative-pointer-unstable-v1-client-protocol.h"
#include "pointer-gestures-unstable-v1-client-protocol.h"
#include "input-method-unstable-v2-client-protocol.h"
#include "primary-selection-unstable-v1-client-protocol.h"
#include "ext-session-lock-v1-client-protocol.h"
#include "test_input_protocol.h"
#include <xkbcommon/xkbcommon.h>

struct test_output {
    struct wl_output *output;
    int32_t transform, scale, width, height;
    bool geometry_received;
    bool mode_received;
    bool done_received;
    bool scale_received;
    bool name_received;
};

struct test_client {
    struct wl_compositor *compositor;
    struct wl_subcompositor *subcompositor;
    struct wl_shm *shm;
    struct wl_seat *seat;
    struct xdg_wm_base *wm_base;
    struct wl_data_device_manager *data_manager;
    bool has_output_manager;
    bool has_xdg_output;
    bool seat_name_received;
    bool capabilities_received;
    bool argb_received;
    struct test_output outputs[8];
    int output_count;
    bool input_mode;
    uint32_t capabilities;
    struct wl_keyboard *keyboard;
    struct wl_pointer *pointer;
    struct xkb_keymap *keymap;
    struct xkb_state *xkb_state;
    struct wl_surface *keyboard_surface;
    struct wl_surface *pointer_surface;
    uint32_t last_serial;
    unsigned presses[768];
    unsigned releases[768];
    bool keys_down[768];
    bool repeat_received;
    unsigned pointer_buttons;
    unsigned pointer_releases;
    unsigned pointer_axes;
    double pointer_x, pointer_y;
    unsigned pointer_motions;
    struct wl_data_device *data_device;
    struct wl_data_offer *offers[32];
    int offer_count;
    struct wl_data_offer *selection;
    bool selection_received;
    bool drag_entered;
    bool drag_dropped;
    struct wl_data_offer *drag_offer;
    struct zwp_primary_selection_device_manager_v1 *primary_manager;
    struct zwp_primary_selection_device_v1 *primary_device;
    struct zwp_primary_selection_source_v1 *primary_source;
    struct zwp_primary_selection_offer_v1 *primary_offers[32];
    int primary_offer_count;
    struct zwp_primary_selection_offer_v1 *primary_selection;
    bool primary_received;
    struct zwp_keyboard_shortcuts_inhibit_manager_v1 *shortcuts;
    bool shortcuts_active;
    struct zwp_pointer_constraints_v1 *constraints;
    struct zwp_relative_pointer_manager_v1 *relative_manager;
    struct zwp_pointer_gestures_v1 *gestures;
    struct zwp_input_method_manager_v2 *im_manager;
    bool im_keymap_received;
    bool im_repeat_received;
    unsigned im_presses[768];
    unsigned im_releases[768];
    bool pointer_locked;
    bool pointer_confined;
    double relative_dx;
    double relative_dy;
    unsigned swipe_begins;
    unsigned swipe_updates;
    unsigned swipe_ends;
    unsigned pinch_begins;
    unsigned pinch_updates;
    unsigned pinch_ends;
    unsigned hold_begins;
    unsigned hold_ends;
};

static void keyboard_keymap(void *data, struct wl_keyboard *keyboard,
        uint32_t format, int32_t descriptor, uint32_t size) {
    struct test_client *client = data;
    (void)keyboard;
    assert(format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 && size > 0);
    char *mapping = mmap(NULL, size, PROT_READ, MAP_PRIVATE, descriptor, 0);
    assert(mapping != MAP_FAILED && mapping[size - 1] == '\0');
    struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    assert(context != NULL);
    xkb_state_unref(client->xkb_state);
    xkb_keymap_unref(client->keymap);
    client->keymap = xkb_keymap_new_from_string(context, mapping, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
    assert(client->keymap != NULL);
    client->xkb_state = xkb_state_new(client->keymap);
    assert(client->xkb_state != NULL);
    xkb_context_unref(context);
    assert(munmap(mapping, size) == 0);
    close(descriptor);
}

static void keyboard_enter(void *data, struct wl_keyboard *keyboard, uint32_t serial,
        struct wl_surface *surface, struct wl_array *keys) {
    struct test_client *client = data;
    (void)keyboard;
    client->keyboard_surface = surface;
    client->last_serial = serial;
    memset(client->keys_down, 0, sizeof(client->keys_down));
    uint32_t *keycode;
    wl_array_for_each(keycode, keys) {
        assert(*keycode < 768 && *keycode != KEY_TAB);
        client->keys_down[*keycode] = true;
    }
}

static void keyboard_leave(void *data, struct wl_keyboard *keyboard, uint32_t serial, struct wl_surface *surface) {
    struct test_client *client = data;
    (void)keyboard;
    (void)serial;
    (void)surface;
    client->keyboard_surface = NULL;
    memset(client->keys_down, 0, sizeof(client->keys_down));
}

static void keyboard_key(void *data, struct wl_keyboard *keyboard, uint32_t serial,
        uint32_t time, uint32_t keycode, uint32_t state) {
    struct test_client *client = data;
    (void)keyboard;
    (void)time;
    assert(keycode < 768);
    client->last_serial = serial;
    if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
        assert(!client->keys_down[keycode]);
        client->presses[keycode] += 1;
        client->keys_down[keycode] = true;
    } else {
        assert(client->keys_down[keycode]);
        client->releases[keycode] += 1;
        client->keys_down[keycode] = false;
    }
}

static void keyboard_modifiers(void *data, struct wl_keyboard *keyboard, uint32_t serial,
        uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group) {
    struct test_client *client = data;
    (void)keyboard;
    client->last_serial = serial;
    assert(client->xkb_state != NULL);
    xkb_state_update_mask(client->xkb_state, depressed, latched, locked, 0, 0, group);
}

static void keyboard_repeat(void *data, struct wl_keyboard *keyboard, int32_t rate, int32_t delay) {
    struct test_client *client = data;
    (void)keyboard;
    assert(rate == 30 && delay == 500);
    client->repeat_received = true;
}

static const struct wl_keyboard_listener keyboard_listener = {
    .keymap = keyboard_keymap, .enter = keyboard_enter, .leave = keyboard_leave,
    .key = keyboard_key, .modifiers = keyboard_modifiers, .repeat_info = keyboard_repeat
};

static void pointer_enter(void *data, struct wl_pointer *pointer, uint32_t serial,
        struct wl_surface *surface, wl_fixed_t position_x, wl_fixed_t position_y) {
    struct test_client *client = data;
    (void)pointer;
    client->pointer_x = wl_fixed_to_double(position_x);
    client->pointer_y = wl_fixed_to_double(position_y);
    client->pointer_surface = surface;
    client->last_serial = serial;
}

static void pointer_leave(void *data, struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface) {
    struct test_client *client = data;
    (void)pointer;
    (void)serial;
    (void)surface;
    client->pointer_surface = NULL;
}

static void pointer_motion(void *data, struct wl_pointer *pointer, uint32_t time,
        wl_fixed_t position_x, wl_fixed_t position_y) {
    struct test_client *client = data;
    (void)pointer;
    (void)time;
    client->pointer_x = wl_fixed_to_double(position_x);
    client->pointer_y = wl_fixed_to_double(position_y);
    client->pointer_motions += 1;
}

static void pointer_button(void *data, struct wl_pointer *pointer, uint32_t serial,
        uint32_t time, uint32_t button, uint32_t state) {
    struct test_client *client = data;
    (void)pointer; (void)time;
    assert(button == BTN_LEFT);
    client->last_serial = serial;
    if (state == WL_POINTER_BUTTON_STATE_PRESSED) client->pointer_buttons += 1;
    else client->pointer_releases += 1;
}

static void pointer_axis(void *data, struct wl_pointer *pointer, uint32_t time, uint32_t axis, wl_fixed_t value) {
    struct test_client *client = data;
    (void)pointer; (void)time;
    assert(axis == WL_POINTER_AXIS_VERTICAL_SCROLL && wl_fixed_to_double(value) == 10);
    client->pointer_axes += 1;
}

static void pointer_frame(void *data, struct wl_pointer *pointer) { (void)data; (void)pointer; }
static void pointer_axis_source(void *data, struct wl_pointer *pointer, uint32_t source) {
    (void)data; (void)pointer; assert(source == WL_POINTER_AXIS_SOURCE_WHEEL);
}
static void pointer_axis_stop(void *data, struct wl_pointer *pointer, uint32_t time, uint32_t axis) {
    (void)data; (void)pointer; (void)time; (void)axis;
}
static void pointer_discrete(void *data, struct wl_pointer *pointer, uint32_t axis, int32_t discrete) {
    (void)data; (void)pointer; (void)axis; assert(discrete == 1);
}
static const struct wl_pointer_listener pointer_listener = {
    .enter = pointer_enter, .leave = pointer_leave, .motion = pointer_motion, .button = pointer_button,
    .axis = pointer_axis, .frame = pointer_frame, .axis_source = pointer_axis_source,
    .axis_stop = pointer_axis_stop, .axis_discrete = pointer_discrete
};

static void output_geometry(void *data, struct wl_output *output, int32_t position_x,
        int32_t position_y, int32_t physical_width, int32_t physical_height,
        int32_t subpixel, const char *make, const char *model, int32_t transform) {
    struct test_output *record = data;
    (void)output;
    (void)position_x;
    (void)position_y;
    (void)physical_width;
    (void)physical_height;
    (void)subpixel;
    (void)make;
    (void)model;
    assert(transform >= WL_OUTPUT_TRANSFORM_NORMAL && transform <= WL_OUTPUT_TRANSFORM_FLIPPED_270);
    record->transform = transform;
    record->geometry_received = true;
}

static void output_mode(void *data, struct wl_output *output, uint32_t flags,
        int32_t width, int32_t height, int32_t refresh) {
    struct test_output *record = data;
    (void)output;
    if (flags & WL_OUTPUT_MODE_CURRENT) {
        assert(width > 0 && height > 0 && refresh >= 0);
        record->width = width; record->height = height;
        record->mode_received = true;
    }
}

static void output_done(void *data, struct wl_output *output) {
    struct test_output *record = data;
    (void)output;
    record->done_received = true;
}

static void output_scale(void *data, struct wl_output *output, int32_t scale) {
    struct test_output *record = data;
    (void)output;
    assert(scale > 0);
    record->scale = scale;
    record->scale_received = true;
}

static void output_name(void *data, struct wl_output *output, const char *name) {
    struct test_output *record = data;
    (void)output;
    assert(name != NULL && name[0] != '\0');
    record->name_received = true;
}

static void output_description(void *data, struct wl_output *output, const char *description) {
    (void)data;
    (void)output;
    (void)description;
}

static const struct wl_output_listener output_listener = {
    .geometry = output_geometry, .mode = output_mode, .done = output_done,
    .scale = output_scale, .name = output_name, .description = output_description
};

static void seat_capabilities(void *data, struct wl_seat *seat, uint32_t capabilities) {
    struct test_client *client = data;
    if (!client->input_mode) assert(capabilities == 0);
    client->capabilities = capabilities;
    if ((capabilities & WL_SEAT_CAPABILITY_KEYBOARD) && client->keyboard == NULL) {
        client->keyboard = wl_seat_get_keyboard(seat);
        assert(wl_keyboard_add_listener(client->keyboard, &keyboard_listener, client) == 0);
    }
    if ((capabilities & WL_SEAT_CAPABILITY_POINTER) && client->pointer == NULL) {
        client->pointer = wl_seat_get_pointer(seat);
        assert(wl_pointer_add_listener(client->pointer, &pointer_listener, client) == 0);
    }
    client->capabilities_received = true;
}

static void seat_name(void *data, struct wl_seat *seat, const char *name) {
    struct test_client *client = data;
    (void)seat;
    assert(strcmp(name, "seat0") == 0);
    client->seat_name_received = true;
}

static const struct wl_seat_listener seat_listener = {
    .capabilities = seat_capabilities,
    .name = seat_name
};

static void shm_format(void *data, struct wl_shm *shm, uint32_t format) {
    struct test_client *client = data;
    (void)shm;
    if (format == WL_SHM_FORMAT_ARGB8888) {
        client->argb_received = true;
    }
}

static const struct wl_shm_listener shm_listener = { .format = shm_format };

static void xdg_ping(void *data, struct xdg_wm_base *wm_base, uint32_t serial) {
    (void)data;
    xdg_wm_base_pong(wm_base, serial);
}

static const struct xdg_wm_base_listener wm_listener = { .ping = xdg_ping };

static void offer_mime(void *data, struct wl_data_offer *offer, const char *mime) {
    (void)data; (void)offer;
    assert(strcmp(mime, "text/plain;charset=utf-8") == 0);
}
static void offer_source_actions(void *data, struct wl_data_offer *offer, uint32_t actions) {
    (void)data; (void)offer; (void)actions;
}
static void offer_action(void *data, struct wl_data_offer *offer, uint32_t action) {
    (void)data; (void)offer; (void)action;
}
static const struct wl_data_offer_listener offer_listener = {
    .offer = offer_mime, .source_actions = offer_source_actions, .action = offer_action
};
static void data_offer(void *data, struct wl_data_device *device, struct wl_data_offer *offer) {
    struct test_client *client = data;
    (void)device;
    assert(client->offer_count < 32);
    client->offers[client->offer_count++] = offer;
    assert(wl_data_offer_add_listener(offer, &offer_listener, client) == 0);
}
static void data_enter(void *data, struct wl_data_device *device, uint32_t serial,
        struct wl_surface *surface, wl_fixed_t position_x, wl_fixed_t position_y, struct wl_data_offer *offer) {
    struct test_client *client = data;
    (void)device;
    (void)position_x;
    (void)position_y;
    client->drag_entered = true;
    client->drag_offer = offer;
    if (offer != NULL) {
        wl_data_offer_set_actions(offer, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY,
            WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
        wl_data_offer_accept(offer, serial, "text/plain;charset=utf-8");
    }
    (void)surface;
}
static void data_leave(void *data, struct wl_data_device *device) { (void)data; (void)device; }
static void data_motion(void *data, struct wl_data_device *device, uint32_t time, wl_fixed_t position_x, wl_fixed_t position_y) {
    (void)data; (void)device; (void)time; (void)position_x; (void)position_y;
}
static void data_drop(void *data, struct wl_data_device *device) {
    struct test_client *client = data;
    (void)device;
    client->drag_dropped = true;
}
static void data_selection(void *data, struct wl_data_device *device, struct wl_data_offer *offer) {
    struct test_client *client = data;
    (void)device;
    client->selection = offer;
    client->selection_received = true;
}
static const struct wl_data_device_listener data_listener = {
    .data_offer = data_offer, .enter = data_enter, .leave = data_leave,
    .motion = data_motion, .drop = data_drop, .selection = data_selection
};
static void source_target(void *data, struct wl_data_source *source, const char *mime) {
    (void)data; (void)source; (void)mime;
}
static void source_send(void *data, struct wl_data_source *source, const char *mime, int32_t descriptor) {
    (void)data; (void)source;
    assert(strcmp(mime, "text/plain;charset=utf-8") == 0);
    const char payload[] = "hikaru clipboard regression";
    assert(write(descriptor, payload, sizeof(payload)) == sizeof(payload));
    close(descriptor);
}
static void source_cancel(void *data, struct wl_data_source *source) {
    bool *cancelled = data;
    (void)source;
    *cancelled = true;
}
static const struct wl_data_source_listener source_listener = {
    .target = source_target, .send = source_send, .cancelled = source_cancel
};

static void drag_source_send(void *data, struct wl_data_source *source, const char *mime, int32_t descriptor) {
    (void)data;
    (void)source;
    assert(strcmp(mime, "text/plain;charset=utf-8") == 0);
    const char payload[] = "hikaru drag regression";
    assert(write(descriptor, payload, sizeof(payload)) == sizeof(payload));
    close(descriptor);
}

static void drag_source_cancelled(void *data, struct wl_data_source *source) {
    bool *cancelled = data;
    (void)source;
    *cancelled = true;
}

static void drag_source_drop_performed(void *data, struct wl_data_source *source) {
    (void)data;
    (void)source;
}

static void drag_source_finished(void *data, struct wl_data_source *source) {
    (void)data;
    (void)source;
}

static void drag_source_action(void *data, struct wl_data_source *source, uint32_t action) {
    (void)data;
    (void)source;
    (void)action;
}

static const struct wl_data_source_listener drag_source_listener = {
    .target = source_target, .send = drag_source_send, .cancelled = drag_source_cancelled,
    .dnd_drop_performed = drag_source_drop_performed, .dnd_finished = drag_source_finished,
    .action = drag_source_action
};

static void primary_offer_offer(void *data, struct zwp_primary_selection_offer_v1 *offer, const char *mime) {
    (void)data;
    (void)offer;
    (void)mime;
}

static const struct zwp_primary_selection_offer_v1_listener primary_offer_listener = {
    .offer = primary_offer_offer
};

static void primary_data_offer(void *data, struct zwp_primary_selection_device_v1 *device,
        struct zwp_primary_selection_offer_v1 *offer) {
    (void)device;
    struct test_client *client = data;
    assert(client->primary_offer_count < 32);
    client->primary_offers[client->primary_offer_count++] = offer;
    assert(zwp_primary_selection_offer_v1_add_listener(offer, &primary_offer_listener, client) == 0);
}

static void primary_selection(void *data, struct zwp_primary_selection_device_v1 *device,
        struct zwp_primary_selection_offer_v1 *offer) {
    (void)device;
    struct test_client *client = data;
    client->primary_selection = offer;
    client->primary_received = offer != NULL;
}

static const struct zwp_primary_selection_device_v1_listener primary_device_listener = {
    .data_offer = primary_data_offer, .selection = primary_selection
};

static void primary_source_send(void *data, struct zwp_primary_selection_source_v1 *source,
        const char *mime, int32_t descriptor) {
    (void)data;
    (void)source;
    assert(strcmp(mime, "text/plain;charset=utf-8") == 0);
    const char payload[] = "hikaru primary regression";
    assert(write(descriptor, payload, sizeof(payload)) == sizeof(payload));
    close(descriptor);
}

static void primary_source_cancelled(void *data, struct zwp_primary_selection_source_v1 *source) {
    bool *cancelled = data;
    (void)source;
    *cancelled = true;
}

static const struct zwp_primary_selection_source_v1_listener primary_source_listener = {
    .send = primary_source_send, .cancelled = primary_source_cancelled
};

struct input_locker {
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct wl_output *output;
    struct ext_session_lock_manager_v1 *manager;
};

struct input_lock_surface {
    struct wl_surface *surface;
    struct ext_session_lock_surface_v1 *lock_surface;
    struct wl_buffer *buffer;
    uint32_t width;
    uint32_t height;
    uint32_t serial;
    bool configured;
};

struct input_lock_state {
    bool locked;
    bool finished;
};

static void input_lock_surface_configure(void *data, struct ext_session_lock_surface_v1 *surface,
        uint32_t serial, uint32_t width, uint32_t height) {
    struct input_lock_surface *output = data;
    (void)surface;
    assert(width > 0 && height > 0);
    output->serial = serial;
    output->width = width;
    output->height = height;
    output->configured = true;
}

static const struct ext_session_lock_surface_v1_listener input_lock_surface_listener = {
    .configure = input_lock_surface_configure
};

static void input_lock_locked(void *data, struct ext_session_lock_v1 *lock) {
    struct input_lock_state *state = data;
    (void)lock;
    state->locked = true;
}

static void input_lock_finished(void *data, struct ext_session_lock_v1 *lock) {
    struct input_lock_state *state = data;
    (void)lock;
    state->finished = true;
}

static const struct ext_session_lock_v1_listener input_lock_listener = {
    .locked = input_lock_locked, .finished = input_lock_finished
};

static void input_lock_registry(void *data, struct wl_registry *registry, uint32_t name,
        const char *interface, uint32_t version) {
    struct input_locker *locker = data;
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        locker->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        locker->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, wl_output_interface.name) == 0 && locker->output == NULL) {
        locker->output = wl_registry_bind(registry, name, &wl_output_interface, version >= 4 ? 4 : version);
    } else if (strcmp(interface, ext_session_lock_manager_v1_interface.name) == 0) {
        locker->manager = wl_registry_bind(registry, name, &ext_session_lock_manager_v1_interface, 1);
    }
}

static void input_lock_registry_remove(void *data, struct wl_registry *registry, uint32_t name) {
    (void)data;
    (void)registry;
    (void)name;
}

static const struct wl_registry_listener input_lock_registry_listener = {
    .global = input_lock_registry, .global_remove = input_lock_registry_remove
};

static struct wl_buffer *lock_buffer(struct wl_shm *shm, int width, int height) {
    char filename[] = "/tmp/hikaru-input-lock-XXXXXX";
    const int descriptor = mkstemp(filename);
    const int stride = width * 4;
    const int bytes = stride * height;
    assert(descriptor >= 0 && unlink(filename) == 0 && ftruncate(descriptor, bytes) == 0);
    void *pixels = mmap(NULL, (size_t)bytes, PROT_READ | PROT_WRITE, MAP_SHARED, descriptor, 0);
    assert(pixels != MAP_FAILED);
    memset(pixels, 0x33, (size_t)bytes);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, descriptor, bytes);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, width, height, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(descriptor);
    assert(munmap(pixels, (size_t)bytes) == 0);
    return buffer;
}

struct input_lock_session {
    struct wl_display *display;
    struct wl_registry *registry;
    struct input_locker locker;
    struct input_lock_state state;
    struct input_lock_surface surface;
    struct ext_session_lock_v1 *lock;
};

static void input_lock_session_begin(struct input_lock_session *session, const char *socket) {
    *session = (struct input_lock_session){0};
    session->display = wl_display_connect(socket);
    assert(session->display != NULL);
    session->registry = wl_display_get_registry(session->display);
    assert(wl_registry_add_listener(session->registry, &input_lock_registry_listener, &session->locker) == 0);
    assert(wl_display_roundtrip(session->display) >= 0);
    assert(session->locker.compositor != NULL && session->locker.shm != NULL);
    assert(session->locker.output != NULL && session->locker.manager != NULL);
    session->lock = ext_session_lock_manager_v1_lock(session->locker.manager);
    assert(ext_session_lock_v1_add_listener(session->lock, &input_lock_listener, &session->state) == 0);
    session->surface.surface = wl_compositor_create_surface(session->locker.compositor);
    session->surface.lock_surface = ext_session_lock_v1_get_lock_surface(session->lock,
        session->surface.surface, session->locker.output);
    assert(ext_session_lock_surface_v1_add_listener(session->surface.lock_surface,
        &input_lock_surface_listener, &session->surface) == 0);
    while (!session->surface.configured) {
        assert(wl_display_dispatch(session->display) >= 0);
    }
    ext_session_lock_surface_v1_ack_configure(session->surface.lock_surface, session->surface.serial);
    session->surface.buffer = lock_buffer(session->locker.shm, (int)session->surface.width,
        (int)session->surface.height);
    wl_surface_attach(session->surface.surface, session->surface.buffer, 0, 0);
    wl_surface_damage_buffer(session->surface.surface, 0, 0, (int)session->surface.width,
        (int)session->surface.height);
    wl_surface_commit(session->surface.surface);
    while (!session->state.locked && !session->state.finished) {
        assert(wl_display_dispatch(session->display) >= 0);
    }
    assert(session->state.locked && !session->state.finished);
}

static void input_lock_session_end(struct input_lock_session *session) {
    ext_session_lock_v1_unlock_and_destroy(session->lock);
    assert(wl_display_roundtrip(session->display) >= 0);
    ext_session_lock_surface_v1_destroy(session->surface.lock_surface);
    wl_surface_destroy(session->surface.surface);
    wl_buffer_destroy(session->surface.buffer);
    ext_session_lock_manager_v1_destroy(session->locker.manager);
    wl_output_destroy(session->locker.output);
    wl_shm_destroy(session->locker.shm);
    wl_compositor_destroy(session->locker.compositor);
    wl_registry_destroy(session->registry);
    wl_display_disconnect(session->display);
}

static void shortcuts_active(void *data, struct zwp_keyboard_shortcuts_inhibitor_v1 *inhibitor) {
    struct test_client *client = data;
    (void)inhibitor;
    client->shortcuts_active = true;
}

static void shortcuts_inactive(void *data, struct zwp_keyboard_shortcuts_inhibitor_v1 *inhibitor) {
    struct test_client *client = data;
    (void)inhibitor;
    client->shortcuts_active = false;
}

static const struct zwp_keyboard_shortcuts_inhibitor_v1_listener shortcuts_listener = {
    .active = shortcuts_active, .inactive = shortcuts_inactive
};

static void im_grab_keymap(void *data, struct zwp_input_method_keyboard_grab_v2 *grab,
        uint32_t format, int32_t descriptor, uint32_t size) {
    struct test_client *client = data;
    (void)grab;
    (void)format;
    (void)size;
    assert(descriptor >= 0);
    close(descriptor);
    client->im_keymap_received = true;
}

static void im_grab_key(void *data, struct zwp_input_method_keyboard_grab_v2 *grab,
        uint32_t serial, uint32_t time, uint32_t key, uint32_t state) {
    struct test_client *client = data;
    (void)grab;
    (void)serial;
    (void)time;
    assert(key < 768);
    if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
        client->im_presses[key] += 1;
    } else {
        client->im_releases[key] += 1;
    }
}

static void im_grab_modifiers(void *data, struct zwp_input_method_keyboard_grab_v2 *grab,
        uint32_t serial, uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group) {
    (void)data;
    (void)grab;
    (void)serial;
    (void)depressed;
    (void)latched;
    (void)locked;
    (void)group;
}

static void im_grab_repeat(void *data, struct zwp_input_method_keyboard_grab_v2 *grab,
        int32_t rate, int32_t delay) {
    struct test_client *client = data;
    (void)grab;
    (void)rate;
    (void)delay;
    client->im_repeat_received = true;
}

static const struct zwp_input_method_keyboard_grab_v2_listener im_grab_listener = {
    .keymap = im_grab_keymap,
    .key = im_grab_key,
    .modifiers = im_grab_modifiers,
    .repeat_info = im_grab_repeat
};

static void pointer_locked(void *data, struct zwp_locked_pointer_v1 *locked) {
    struct test_client *client = data;
    (void)locked;
    client->pointer_locked = true;
}

static void pointer_unlocked(void *data, struct zwp_locked_pointer_v1 *locked) {
    struct test_client *client = data;
    (void)locked;
    client->pointer_locked = false;
}

static const struct zwp_locked_pointer_v1_listener locked_pointer_listener = {
    .locked = pointer_locked, .unlocked = pointer_unlocked
};

static void pointer_confined(void *data, struct zwp_confined_pointer_v1 *confined) {
    struct test_client *client = data;
    (void)confined;
    client->pointer_confined = true;
}

static void pointer_unconfined(void *data, struct zwp_confined_pointer_v1 *confined) {
    struct test_client *client = data;
    (void)confined;
    client->pointer_confined = false;
}

static const struct zwp_confined_pointer_v1_listener confined_pointer_listener = {
    .confined = pointer_confined, .unconfined = pointer_unconfined
};

static void relative_motion(void *data, struct zwp_relative_pointer_v1 *pointer,
        uint32_t utime_hi, uint32_t utime_lo, wl_fixed_t dx, wl_fixed_t dy,
        wl_fixed_t dx_unaccel, wl_fixed_t dy_unaccel) {
    struct test_client *client = data;
    (void)pointer;
    (void)utime_hi;
    (void)utime_lo;
    (void)dx_unaccel;
    (void)dy_unaccel;
    client->relative_dx += wl_fixed_to_double(dx);
    client->relative_dy += wl_fixed_to_double(dy);
}

static const struct zwp_relative_pointer_v1_listener relative_listener = {
    .relative_motion = relative_motion
};

static void swipe_begin(void *data, struct zwp_pointer_gesture_swipe_v1 *gesture, uint32_t serial,
        uint32_t time, struct wl_surface *surface, uint32_t fingers) {
    struct test_client *client = data;
    (void)gesture;
    (void)serial;
    (void)time;
    (void)surface;
    assert(fingers == 2);
    client->swipe_begins += 1;
}

static void swipe_update(void *data, struct zwp_pointer_gesture_swipe_v1 *gesture, uint32_t time,
        wl_fixed_t dx, wl_fixed_t dy) {
    struct test_client *client = data;
    (void)gesture;
    (void)time;
    (void)dy;
    assert(wl_fixed_to_double(dx) == 24);
    client->swipe_updates += 1;
}

static void swipe_end(void *data, struct zwp_pointer_gesture_swipe_v1 *gesture, uint32_t serial,
        uint32_t time, int32_t cancelled) {
    struct test_client *client = data;
    (void)gesture;
    (void)serial;
    (void)time;
    assert(cancelled == 0);
    client->swipe_ends += 1;
}

static const struct zwp_pointer_gesture_swipe_v1_listener swipe_listener = {
    .begin = swipe_begin, .update = swipe_update, .end = swipe_end
};

static void pinch_begin(void *data, struct zwp_pointer_gesture_pinch_v1 *gesture, uint32_t serial,
        uint32_t time, struct wl_surface *surface, uint32_t fingers) {
    struct test_client *client = data;
    (void)gesture;
    (void)serial;
    (void)time;
    (void)surface;
    assert(fingers == 2);
    client->pinch_begins += 1;
}

static void pinch_update(void *data, struct zwp_pointer_gesture_pinch_v1 *gesture, uint32_t time,
        wl_fixed_t dx, wl_fixed_t dy, wl_fixed_t scale, wl_fixed_t rotation) {
    struct test_client *client = data;
    (void)gesture;
    (void)time;
    (void)dx;
    (void)dy;
    assert(wl_fixed_to_double(scale) == 2);
    assert(wl_fixed_to_double(rotation) == 15);
    client->pinch_updates += 1;
}

static void pinch_end(void *data, struct zwp_pointer_gesture_pinch_v1 *gesture, uint32_t serial,
        uint32_t time, int32_t cancelled) {
    struct test_client *client = data;
    (void)gesture;
    (void)serial;
    (void)time;
    assert(cancelled == 0);
    client->pinch_ends += 1;
}

static const struct zwp_pointer_gesture_pinch_v1_listener pinch_listener = {
    .begin = pinch_begin, .update = pinch_update, .end = pinch_end
};

static void hold_begin(void *data, struct zwp_pointer_gesture_hold_v1 *gesture, uint32_t serial,
        uint32_t time, struct wl_surface *surface, uint32_t fingers) {
    struct test_client *client = data;
    (void)gesture;
    (void)serial;
    (void)time;
    (void)surface;
    assert(fingers == 1);
    client->hold_begins += 1;
}

static void hold_end(void *data, struct zwp_pointer_gesture_hold_v1 *gesture, uint32_t serial,
        uint32_t time, int32_t cancelled) {
    struct test_client *client = data;
    (void)gesture;
    (void)serial;
    (void)time;
    assert(cancelled == 0);
    client->hold_ends += 1;
}

static const struct zwp_pointer_gesture_hold_v1_listener hold_listener = {
    .begin = hold_begin, .end = hold_end
};

static void registry_global(void *data, struct wl_registry *registry,
        uint32_t name, const char *interface, uint32_t version) {
    struct test_client *client = data;
    if (strcmp(interface, "wl_compositor") == 0) {
        assert(version >= 4);
        client->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, "wl_subcompositor") == 0) {
        client->subcompositor = wl_registry_bind(registry, name, &wl_subcompositor_interface, 1);
    } else if (strcmp(interface, "wl_shm") == 0) {
        client->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
        assert(wl_shm_add_listener(client->shm, &shm_listener, client) == 0);
    } else if (strcmp(interface, "wl_seat") == 0) {
        assert(version >= 5);
        client->seat = wl_registry_bind(registry, name, &wl_seat_interface, 5);
        assert(wl_seat_add_listener(client->seat, &seat_listener, client) == 0);
    } else if (strcmp(interface, "wl_output") == 0) {
        assert(version >= 4 && client->output_count < 8);
        struct test_output *record = &client->outputs[client->output_count++];
        record->output = wl_registry_bind(registry, name, &wl_output_interface, 4);
        assert(wl_output_add_listener(record->output, &output_listener, record) == 0);
    } else if (strcmp(interface, "xdg_wm_base") == 0) {
        assert(version >= 3);
        client->wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 3);
        assert(xdg_wm_base_add_listener(client->wm_base, &wm_listener, client) == 0);
    } else if (strcmp(interface, "wl_data_device_manager") == 0) {
        assert(version >= 3);
        client->data_manager = wl_registry_bind(registry, name, &wl_data_device_manager_interface, 3);
    } else if (client->input_mode &&
        strcmp(interface, zwp_primary_selection_device_manager_v1_interface.name) == 0) {
        client->primary_manager = wl_registry_bind(registry, name,
            &zwp_primary_selection_device_manager_v1_interface, 1);
    } else if (strcmp(interface, "zwlr_output_manager_v1") == 0) {
        client->has_output_manager = true;
    } else if (strcmp(interface, "zxdg_output_manager_v1") == 0) {
        client->has_xdg_output = true;
    } else if (client->input_mode &&
        strcmp(interface, zwp_keyboard_shortcuts_inhibit_manager_v1_interface.name) == 0) {
        client->shortcuts = wl_registry_bind(registry, name,
            &zwp_keyboard_shortcuts_inhibit_manager_v1_interface, 1);
    } else if (client->input_mode &&
        strcmp(interface, zwp_pointer_constraints_v1_interface.name) == 0) {
        client->constraints = wl_registry_bind(registry, name, &zwp_pointer_constraints_v1_interface, 1);
    } else if (client->input_mode &&
        strcmp(interface, zwp_relative_pointer_manager_v1_interface.name) == 0) {
        client->relative_manager = wl_registry_bind(registry, name,
            &zwp_relative_pointer_manager_v1_interface, 1);
    } else if (client->input_mode &&
        strcmp(interface, zwp_pointer_gestures_v1_interface.name) == 0) {
        client->gestures = wl_registry_bind(registry, name, &zwp_pointer_gestures_v1_interface,
            version >= 3 ? 3 : version);
    } else if (client->input_mode &&
        strcmp(interface, zwp_input_method_manager_v2_interface.name) == 0) {
        client->im_manager = wl_registry_bind(registry, name, &zwp_input_method_manager_v2_interface, 1);
    }
}

static void registry_remove(void *data, struct wl_registry *registry, uint32_t name) {
    (void)data;
    (void)registry;
    (void)name;
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_remove
};

static pid_t start_runtime(const char *executable, const char *directory,
    const char *backend, const char *renderer, int output_count, int *readiness_fd) {
    int ready_pipe[2];
    assert(pipe(ready_pipe) == 0);
    const pid_t parent = getpid();
    pid_t child = fork();
    assert(child >= 0);
    if (child == 0) {
        assert(hikaru_test_arm_parent_death());
        if (getppid() != parent) {
            _exit(127);
        }
        close(ready_pipe[0]);
        assert(dup2(ready_pipe[1], STDOUT_FILENO) >= 0);
        close(ready_pipe[1]);
        assert(setenv("XDG_RUNTIME_DIR", directory, 1) == 0);
        assert(setenv("WLR_BACKENDS", backend, 1) == 0);
        assert(setenv("WLR_RENDERER", renderer, 1) == 0);
        char count[16];
        assert(snprintf(count, sizeof(count), "%d", output_count) > 0);
        assert(setenv("WLR_HEADLESS_OUTPUTS", count, 1) == 0);
        assert(unsetenv("WAYLAND_SOCKET") == 0);
        execl(executable, executable, (char *)NULL);
        _exit(127);
    }
    close(ready_pipe[1]);
    *readiness_fd = ready_pipe[0];
    return child;
}

static void expect_exit(pid_t child, int expected_status) {
    int status;
    assert(waitpid(child, &status, 0) == child);
    assert(WIFEXITED(status));
    assert(WEXITSTATUS(status) == expected_status);
}

static void exercise_surfaces(struct wl_display *display, struct test_client *client,
        const char *directory) {
    char filename[256];
    assert(snprintf(filename, sizeof(filename), "%s/buffer-XXXXXX", directory) > 0);
    int buffer_fd = mkstemp(filename);
    assert(buffer_fd >= 0);
    assert(unlink(filename) == 0);
    const size_t buffer_size = 64 * 64 * 4;
    assert(ftruncate(buffer_fd, (off_t)buffer_size) == 0);
    void *pixels = mmap(NULL, buffer_size, PROT_READ | PROT_WRITE, MAP_SHARED, buffer_fd, 0);
    assert(pixels != MAP_FAILED);
    memset(pixels, 0xff, buffer_size);
    struct wl_shm_pool *pool = wl_shm_create_pool(client->shm, buffer_fd, (int)buffer_size);
    assert(pool != NULL);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, 64, 64, 64 * 4,
        WL_SHM_FORMAT_ARGB8888);
    assert(buffer != NULL);
    wl_shm_pool_destroy(pool);
    close(buffer_fd);
    for (int iteration = 0; iteration < 100; ++iteration) {
        struct wl_surface *parent = wl_compositor_create_surface(client->compositor);
        struct wl_surface *child = wl_compositor_create_surface(client->compositor);
        assert(parent != NULL && child != NULL);
        struct wl_subsurface *subsurface = wl_subcompositor_get_subsurface(
            client->subcompositor, child, parent);
        assert(subsurface != NULL);
        wl_subsurface_set_position(subsurface, 4, 8);
        wl_surface_attach(child, buffer, 0, 0);
        wl_surface_damage_buffer(child, 0, 0, 64, 64);
        wl_surface_commit(child);
        wl_surface_commit(parent);
        assert(wl_display_roundtrip(display) >= 0);
        wl_subsurface_destroy(subsurface);
        wl_surface_destroy(child);
        wl_surface_destroy(parent);
        assert(wl_display_roundtrip(display) >= 0);
    }
    wl_buffer_destroy(buffer);
    assert(wl_display_roundtrip(display) >= 0);
    assert(munmap(pixels, buffer_size) == 0);
}

struct test_window {
    struct wl_surface *surface;
    struct xdg_surface *xdg;
    struct xdg_toplevel *toplevel;
    struct xdg_popup *popup;
    unsigned configures;
    bool frame_done;
    bool popup_configured;
    bool popup_done;
};

static void window_configure(void *data, struct xdg_surface *xdg, uint32_t serial) {
    struct test_window *window = data;
    xdg_surface_ack_configure(xdg, serial);
    window->configures += 1;
}

static const struct xdg_surface_listener window_listener = { .configure = window_configure };

static void toplevel_configure(void *data, struct xdg_toplevel *toplevel,
        int32_t width, int32_t height, struct wl_array *states) {
    (void)data;
    (void)toplevel;
    (void)states;
    assert(width >= 0 && height >= 0);
}

static void toplevel_close(void *data, struct xdg_toplevel *toplevel) {
    (void)data;
    (void)toplevel;
}

static const struct xdg_toplevel_listener toplevel_listener = {
    .configure = toplevel_configure, .close = toplevel_close
};

static void popup_configure(void *data, struct xdg_popup *popup,
        int32_t position_x, int32_t position_y, int32_t width, int32_t height) {
    struct test_window *window = data;
    (void)popup;
    (void)position_x;
    (void)position_y;
    assert(width == 32 && height == 32);
    window->popup_configured = true;
}

static void popup_done(void *data, struct xdg_popup *popup) {
    struct test_window *window = data;
    (void)popup;
    window->popup_done = true;
}

static void popup_repositioned(void *data, struct xdg_popup *popup, uint32_t token) {
    (void)data;
    (void)popup;
    assert(token == 42);
}

static const struct xdg_popup_listener popup_listener = {
    .configure = popup_configure, .popup_done = popup_done, .repositioned = popup_repositioned
};

static void frame_done(void *data, struct wl_callback *callback, uint32_t time) {
    struct test_window *window = data;
    (void)time;
    window->frame_done = true;
    wl_callback_destroy(callback);
}

static const struct wl_callback_listener frame_listener = { .done = frame_done };

static void create_window(struct wl_display *display, struct test_client *client,
        struct test_window *window, struct test_window *parent, bool popup, bool grab) {
    *window = (struct test_window){0};
    window->surface = wl_compositor_create_surface(client->compositor);
    window->xdg = xdg_wm_base_get_xdg_surface(client->wm_base, window->surface);
    assert(xdg_surface_add_listener(window->xdg, &window_listener, window) == 0);
    if (popup) {
        struct xdg_positioner *positioner = xdg_wm_base_create_positioner(client->wm_base);
        xdg_positioner_set_size(positioner, 32, 32);
        xdg_positioner_set_anchor_rect(positioner, 0, 0, 16, 16);
        xdg_positioner_set_anchor(positioner, XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT);
        xdg_positioner_set_gravity(positioner, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
        xdg_positioner_set_constraint_adjustment(positioner,
            XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y);
        window->popup = xdg_surface_get_popup(window->xdg, parent->xdg, positioner);
        assert(xdg_popup_add_listener(window->popup, &popup_listener, window) == 0);
        if (grab) {
            assert(client->seat != NULL && client->last_serial != 0);
            xdg_popup_grab(window->popup, client->seat, client->last_serial);
        }
        xdg_positioner_destroy(positioner);
    } else {
        window->toplevel = xdg_surface_get_toplevel(window->xdg);
        assert(xdg_toplevel_add_listener(window->toplevel, &toplevel_listener, window) == 0);
        if (parent != NULL) {
            xdg_toplevel_set_parent(window->toplevel, parent->toplevel);
        }
        xdg_toplevel_set_title(window->toplevel, "Hikaru lifecycle test");
    }
    wl_surface_commit(window->surface);
    while (window->configures == 0) {
        assert(wl_display_dispatch(display) >= 0);
    }
    if (popup) {
        assert(window->popup_configured);
    }
}

static void map_window(struct wl_display *display, struct test_window *window,
        struct wl_buffer *buffer, bool visible) {
    window->frame_done = false;
    if (visible) {
        struct wl_callback *callback = wl_surface_frame(window->surface);
        assert(wl_callback_add_listener(callback, &frame_listener, window) == 0);
    }
    wl_surface_attach(window->surface, buffer, 0, 0);
    wl_surface_damage_buffer(window->surface, 0, 0, 64, 64);
    wl_surface_commit(window->surface);
    assert(wl_display_roundtrip(display) >= 0);
    while (visible && !window->frame_done) {
        assert(wl_display_dispatch(display) >= 0);
    }
}

static void destroy_window(struct test_window *window, bool leave_server_resources) {
    if (leave_server_resources) {
        if (window->toplevel != NULL) wl_proxy_destroy((struct wl_proxy *)window->toplevel);
        if (window->popup != NULL) wl_proxy_destroy((struct wl_proxy *)window->popup);
        wl_proxy_destroy((struct wl_proxy *)window->xdg);
        wl_proxy_destroy((struct wl_proxy *)window->surface);
    } else {
        if (window->toplevel != NULL) xdg_toplevel_destroy(window->toplevel);
        if (window->popup != NULL) xdg_popup_destroy(window->popup);
        xdg_surface_destroy(window->xdg);
        wl_surface_destroy(window->surface);
    }
}

static void exercise_xdg(struct wl_display *display, struct test_client *client,
        const char *directory, bool visible) {
    char filename[256];
    assert(snprintf(filename, sizeof(filename), "%s/xdg-buffer-XXXXXX", directory) > 0);
    int buffer_fd = mkstemp(filename);
    assert(buffer_fd >= 0 && unlink(filename) == 0);
    const int buffer_size = 64 * 64 * 4;
    assert(ftruncate(buffer_fd, buffer_size) == 0);
    void *pixels = mmap(NULL, (size_t)buffer_size, PROT_READ | PROT_WRITE, MAP_SHARED, buffer_fd, 0);
    assert(pixels != MAP_FAILED);
    memset(pixels, 0xff, (size_t)buffer_size);
    struct wl_shm_pool *pool = wl_shm_create_pool(client->shm, buffer_fd, buffer_size);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, 64, 64, 64 * 4, WL_SHM_FORMAT_ARGB8888);
    struct wl_buffer *popup_buffer = wl_shm_pool_create_buffer(pool, 0, 32, 32, 64 * 4, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(buffer_fd);
    struct test_window parent, dialog, popup, nested;
    create_window(display, client, &parent, NULL, false, false);
    map_window(display, &parent, buffer, visible);
    create_window(display, client, &dialog, &parent, false, false);
    map_window(display, &dialog, buffer, visible);
    const unsigned previous_configures = dialog.configures;
    xdg_toplevel_set_fullscreen(dialog.toplevel, NULL);
    assert(wl_display_roundtrip(display) >= 0);
    while (dialog.configures == previous_configures) assert(wl_display_dispatch(display) >= 0);
    xdg_toplevel_unset_fullscreen(dialog.toplevel);
    xdg_toplevel_set_maximized(dialog.toplevel);
    assert(wl_display_roundtrip(display) >= 0);
    wl_surface_attach(dialog.surface, NULL, 0, 0);
    wl_surface_commit(dialog.surface);
    assert(wl_display_roundtrip(display) >= 0);
    const unsigned before_remap = dialog.configures;
    wl_surface_commit(dialog.surface);
    while (dialog.configures == before_remap) assert(wl_display_dispatch(display) >= 0);
    map_window(display, &dialog, buffer, visible);
    destroy_window(&dialog, false);
    assert(wl_display_roundtrip(display) >= 0);
    /* The maximized dialog occludes the parent's popups, so test their frames
     * only after the parent is visible again. */
    create_window(display, client, &popup, &parent, true, false);
    map_window(display, &popup, popup_buffer, visible);
    create_window(display, client, &nested, &popup, true, false);
    map_window(display, &nested, popup_buffer, visible);
    destroy_window(&nested, false);
    destroy_window(&popup, false);
    destroy_window(&parent, false);
    assert(wl_display_roundtrip(display) >= 0);
    for (int cycle = 0; cycle < 20; ++cycle) {
        create_window(display, client, &parent, NULL, false, false);
        map_window(display, &parent, buffer, visible);
        destroy_window(&parent, false);
        assert(wl_display_roundtrip(display) >= 0);
    }
    create_window(display, client, &parent, NULL, false, false);
    map_window(display, &parent, buffer, visible);
    destroy_window(&parent, true);
    wl_buffer_destroy(popup_buffer);
    wl_buffer_destroy(buffer);
    assert(munmap(pixels, (size_t)buffer_size) == 0);
    assert(wl_display_roundtrip(display) >= 0);
}

static void test_shutdown(const char *executable, int stop_signal, bool live_client,
    const char *renderer, int output_count) {
    char directory[] = "/tmp/hikaru-runtime-XXXXXX";
    assert(mkdtemp(directory) != NULL);
    int readiness_fd;
    pid_t child = start_runtime(executable, directory, "headless", renderer, output_count, &readiness_fd);
    FILE *readiness = fdopen(readiness_fd, "r");
    assert(readiness != NULL);
    char line[128];
    assert(fgets(line, sizeof(line), readiness) != NULL);
    assert(strncmp(line, "WAYLAND_DISPLAY=", 16) == 0);
    line[strcspn(line, "\n")] = '\0';
    fclose(readiness);
    char socket_path[256];
    assert(snprintf(socket_path, sizeof(socket_path), "%s/%s", directory, line + 16) > 0);
    struct stat socket_stat;
    assert(stat(socket_path, &socket_stat) == 0 && S_ISSOCK(socket_stat.st_mode));
    /* A silent IPC peer must not stop Wayland roundtrips, mapping or frames. */
    struct sockaddr_un ipc_address = { .sun_family = AF_UNIX };
    const int ipc_length = snprintf(ipc_address.sun_path, sizeof(ipc_address.sun_path),
        "%s/hikaru-%s.sock", directory, line + 16);
    assert(ipc_length > 0 && (size_t)ipc_length < sizeof(ipc_address.sun_path));
    const int silent_ipc = socket(AF_UNIX, SOCK_STREAM, 0);
    assert(silent_ipc >= 0);
    assert(connect(silent_ipc, (struct sockaddr *)&ipc_address, sizeof(ipc_address)) == 0);
    assert(unsetenv("WAYLAND_SOCKET") == 0);
    struct wl_display *display = wl_display_connect(socket_path);
    assert(display != NULL);
    struct wl_registry *registry = wl_display_get_registry(display);
    struct test_client client = {0};
    assert(wl_registry_add_listener(registry, &registry_listener, &client) == 0);
    assert(wl_display_roundtrip(display) >= 0);
    assert(wl_display_roundtrip(display) >= 0);
    assert(client.compositor && client.subcompositor && client.shm && client.seat && client.wm_base);
    assert(client.data_manager != NULL);
    assert(client.has_output_manager && client.has_xdg_output);
    assert(client.seat_name_received && client.capabilities_received && client.argb_received);
    assert(client.output_count == output_count);
    for (int index = 0; index < client.output_count; ++index) {
        const struct test_output *record = &client.outputs[index];
        assert(record->geometry_received && record->mode_received && record->done_received);
        assert(record->scale_received && record->name_received);
        assert(record->transform == WL_OUTPUT_TRANSFORM_NORMAL && record->scale == 1);
    }
    exercise_surfaces(display, &client, directory);
    exercise_xdg(display, &client, directory, output_count > 0);
    close(silent_ipc);
    struct wl_surface *surface = wl_compositor_create_surface(client.compositor);
    assert(surface != NULL);
    wl_surface_commit(surface);
    assert(wl_display_roundtrip(display) >= 0);
    if (live_client) {
        assert(kill(child, stop_signal) == 0);
        expect_exit(child, EXIT_SUCCESS);
        assert(wl_display_roundtrip(display) < 0);
    }
    wl_proxy_destroy((struct wl_proxy *)surface);
    wl_proxy_destroy((struct wl_proxy *)client.seat);
    wl_proxy_destroy((struct wl_proxy *)client.shm);
    wl_proxy_destroy((struct wl_proxy *)client.subcompositor);
    wl_proxy_destroy((struct wl_proxy *)client.compositor);
    wl_proxy_destroy((struct wl_proxy *)client.wm_base);
    wl_proxy_destroy((struct wl_proxy *)client.data_manager);
    for (int index = 0; index < client.output_count; ++index) {
        wl_proxy_destroy((struct wl_proxy *)client.outputs[index].output);
    }
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    if (!live_client) {
        assert(kill(child, stop_signal) == 0);
        expect_exit(child, EXIT_SUCCESS);
    }
    assert(access(socket_path, F_OK) == -1);
    assert(rmdir(directory) == 0);
}

static void test_failure(const char *executable, const char *backend,
        const char *renderer, bool unsafe_directory) {
    char directory[] = "/tmp/hikaru-failure-XXXXXX";
    assert(mkdtemp(directory) != NULL);
    if (unsafe_directory) {
        assert(chmod(directory, 0777) == 0);
    }
    int readiness_fd;
    pid_t child = start_runtime(executable, directory, backend, renderer, 0, &readiness_fd);
    char unexpected;
    assert(read(readiness_fd, &unexpected, 1) == 0);
    close(readiness_fd);
    expect_exit(child, EXIT_FAILURE);
    assert(rmdir(directory) == 0);
}

static struct test_input_reply input_request(int descriptor, struct test_input_request request) {
    assert(send(descriptor, &request, sizeof(request), MSG_NOSIGNAL) == sizeof(request));
    struct test_input_reply reply;
    assert(recv(descriptor, &reply, sizeof(reply), 0) == sizeof(reply));
    return reply;
}

static void send_key(int descriptor, int device, uint32_t keycode, bool pressed) {
    input_request(descriptor, (struct test_input_request){ .command = TEST_INPUT_KEY,
        .device = device, .code = keycode, .state = pressed ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED });
}

/* Ctrl+Alt+keycode asks the seat for virtual terminal vt, exactly once. */
static void expect_virtual_terminal(int descriptor, uint32_t keycode, int vt) {
    const struct test_input_request snapshot = { .command = TEST_INPUT_SNAPSHOT };
    const int before = input_request(descriptor, snapshot).vt_requests;
    send_key(descriptor, 0, KEY_LEFTCTRL, true);
    send_key(descriptor, 0, KEY_LEFTALT, true);
    send_key(descriptor, 0, keycode, true);
    send_key(descriptor, 0, keycode, false);
    send_key(descriptor, 0, KEY_LEFTALT, false);
    send_key(descriptor, 0, KEY_LEFTCTRL, false);
    const struct test_input_reply reply = input_request(descriptor, snapshot);
    assert(reply.vt_requests == before + 1 && reply.last_vt == vt && reply.pressed_keys == 0);
}

static struct wl_display *connect_input_client(const char *socket, struct test_client *client,
        struct wl_registry **registry) {
    *client = (struct test_client){ .input_mode = true };
    struct wl_display *display = wl_display_connect(socket);
    assert(display != NULL);
    *registry = wl_display_get_registry(display);
    assert(wl_registry_add_listener(*registry, &registry_listener, client) == 0);
    assert(wl_display_roundtrip(display) >= 0 && wl_display_roundtrip(display) >= 0);
    assert(wl_display_roundtrip(display) >= 0);
    assert(client->keymap != NULL && client->repeat_received && client->pointer != NULL);
    client->data_device = wl_data_device_manager_get_data_device(client->data_manager, client->seat);
    assert(wl_data_device_add_listener(client->data_device, &data_listener, client) == 0);
    assert(client->primary_manager != NULL);
    client->primary_device = zwp_primary_selection_device_manager_v1_get_device(client->primary_manager, client->seat);
    assert(zwp_primary_selection_device_v1_add_listener(client->primary_device, &primary_device_listener, client) == 0);
    return display;
}

static struct wl_buffer *input_buffer_size(struct test_client *client, int width, int height) {
    char filename[] = "/tmp/hikaru-input-buffer-XXXXXX";
    const int descriptor = mkstemp(filename);
    const int stride = width * 4;
    const int bytes = stride * height;
    assert(descriptor >= 0 && unlink(filename) == 0 && ftruncate(descriptor, bytes) == 0);
    void *pixels = mmap(NULL, (size_t)bytes, PROT_READ | PROT_WRITE, MAP_SHARED, descriptor, 0);
    assert(pixels != MAP_FAILED);
    memset(pixels, 0xff, (size_t)bytes);
    struct wl_shm_pool *pool = wl_shm_create_pool(client->shm, descriptor, bytes);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, width, height, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(descriptor);
    assert(munmap(pixels, (size_t)bytes) == 0);
    return buffer;
}

static struct wl_buffer *input_buffer(struct test_client *client) {
    return input_buffer_size(client, 64, 64);
}

static void disconnect_input_client(struct wl_display *display, struct wl_registry *registry,
        struct test_client *client, struct test_window *window, struct wl_buffer *buffer) {
    if (window != NULL) destroy_window(window, true);
    if (buffer != NULL) wl_proxy_destroy((struct wl_proxy *)buffer);
    for (int index = 0; index < client->offer_count; ++index) wl_proxy_destroy((struct wl_proxy *)client->offers[index]);
    wl_proxy_destroy((struct wl_proxy *)client->data_device);
    wl_proxy_destroy((struct wl_proxy *)client->data_manager);
    for (int index = 0; index < client->primary_offer_count; ++index) {
        zwp_primary_selection_offer_v1_destroy(client->primary_offers[index]);
    }
    if (client->primary_source != NULL) {
        zwp_primary_selection_source_v1_destroy(client->primary_source);
        client->primary_source = NULL;
    }
    if (client->primary_device != NULL) {
        zwp_primary_selection_device_v1_destroy(client->primary_device);
        client->primary_device = NULL;
    }
    if (client->primary_manager != NULL) {
        zwp_primary_selection_device_manager_v1_destroy(client->primary_manager);
        client->primary_manager = NULL;
    }
    if (client->shortcuts != NULL) {
        zwp_keyboard_shortcuts_inhibit_manager_v1_destroy(client->shortcuts);
    }
    if (client->constraints != NULL) {
        zwp_pointer_constraints_v1_destroy(client->constraints);
    }
    if (client->relative_manager != NULL) {
        zwp_relative_pointer_manager_v1_destroy(client->relative_manager);
    }
    if (client->gestures != NULL) {
        zwp_pointer_gestures_v1_release(client->gestures);
    }
    if (client->im_manager != NULL) {
        zwp_input_method_manager_v2_destroy(client->im_manager);
    }
    wl_proxy_destroy((struct wl_proxy *)client->keyboard);
    wl_proxy_destroy((struct wl_proxy *)client->pointer);
    wl_proxy_destroy((struct wl_proxy *)client->seat);
    wl_proxy_destroy((struct wl_proxy *)client->shm);
    wl_proxy_destroy((struct wl_proxy *)client->subcompositor);
    wl_proxy_destroy((struct wl_proxy *)client->compositor);
    wl_proxy_destroy((struct wl_proxy *)client->wm_base);
    for (int index = 0; index < client->output_count; ++index) wl_proxy_destroy((struct wl_proxy *)client->outputs[index].output);
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    xkb_state_unref(client->xkb_state);
    xkb_keymap_unref(client->keymap);
}

static int test_input_client(const char *socket, int control) {
    struct test_client first, second;
    struct wl_registry *first_registry, *second_registry;
    struct wl_display *first_display = connect_input_client(socket, &first, &first_registry);
    struct wl_buffer *first_buffer = input_buffer(&first);
    struct test_window first_window, second_window;
    create_window(first_display, &first, &first_window, NULL, false, false);
    map_window(first_display, &first_window, first_buffer, true);
    struct test_input_reply reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    const int first_view = reply.focus_view_id;
    assert(reply.keyboards == 2 && reply.pointers == 1 && reply.views == 1);
    assert(first.keyboard_surface == first_window.surface);
    send_key(control, 0, KEY_A, true);
    send_key(control, 1, KEY_A, true);
    send_key(control, 0, KEY_A, false);
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(first.presses[KEY_A] == 1 && first.releases[KEY_A] == 0);
    send_key(control, 1, KEY_A, false);
    send_key(control, 0, KEY_LEFTSHIFT, true);
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(xkb_state_key_get_one_sym(first.xkb_state, KEY_A + 8) == XKB_KEY_A);
    send_key(control, 0, KEY_LEFTSHIFT, false);
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(first.releases[KEY_A] == 1);
    const uint32_t first_serial = first.last_serial;
    bool first_cancelled = false;
    struct wl_data_source *first_source = wl_data_device_manager_create_data_source(first.data_manager);
    assert(wl_data_source_add_listener(first_source, &source_listener, &first_cancelled) == 0);
    wl_data_source_offer(first_source, "text/plain;charset=utf-8");
    wl_data_device_set_selection(first.data_device, first_source, first_serial);
    assert(wl_display_roundtrip(first_display) >= 0);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    const int selection_owner = reply.selection_client_id;
    assert(selection_owner >= 0 && first.selection_received && first.selection != NULL);

    bool primary_cancelled = false;
    first.primary_source = zwp_primary_selection_device_manager_v1_create_source(first.primary_manager);
    assert(zwp_primary_selection_source_v1_add_listener(first.primary_source, &primary_source_listener, &primary_cancelled) == 0);
    zwp_primary_selection_source_v1_offer(first.primary_source, "text/plain;charset=utf-8");
    zwp_primary_selection_device_v1_set_selection(first.primary_device, first.primary_source, first_serial);
    assert(wl_display_roundtrip(first_display) >= 0);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    const int primary_owner = reply.primary_selection_client_id;
    assert(primary_owner >= 0 && first.primary_received && first.primary_selection != NULL);

    struct wl_display *second_display = connect_input_client(socket, &second, &second_registry);
    struct wl_buffer *second_buffer = input_buffer(&second);
    create_window(second_display, &second, &second_window, NULL, false, false);
    map_window(second_display, &second_window, second_buffer, true);
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_roundtrip(second_display) >= 0);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    assert(reply.focus_view_id == first_view && first.keyboard_surface == first_window.surface);
    assert(second.keyboard_surface == NULL && second.selection == NULL && second.primary_selection == NULL);
    send_key(control, 0, KEY_LEFTMETA, true);
    send_key(control, 0, KEY_TAB, true);
    send_key(control, 0, KEY_TAB, false);
    send_key(control, 0, KEY_LEFTMETA, false);
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_roundtrip(second_display) >= 0);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    const int second_view = reply.focus_view_id;
    assert(second_view != first_view && second.selection != NULL && first.keyboard_surface == NULL);
    assert(second.primary_selection != NULL);
    wl_data_device_set_selection(first.data_device, NULL, first_serial);
    assert(wl_display_roundtrip(first_display) >= 0);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    assert(reply.selection_client_id == selection_owner && !first_cancelled);
    int transfer[2];
    assert(pipe(transfer) == 0);
    wl_data_offer_receive(second.selection, "text/plain;charset=utf-8", transfer[1]);
    close(transfer[1]);
    assert(wl_display_roundtrip(second_display) >= 0 && wl_display_roundtrip(first_display) >= 0);
    char payload[64];
    const ssize_t size = read(transfer[0], payload, sizeof(payload));
    close(transfer[0]);
    assert(size == sizeof("hikaru clipboard regression") && strcmp(payload, "hikaru clipboard regression") == 0);

    int primary_transfer[2];
    assert(pipe(primary_transfer) == 0);
    zwp_primary_selection_offer_v1_receive(second.primary_selection, "text/plain;charset=utf-8", primary_transfer[1]);
    close(primary_transfer[1]);
    assert(wl_display_roundtrip(second_display) >= 0 && wl_display_roundtrip(first_display) >= 0);
    char primary_payload[64];
    const ssize_t primary_size = read(primary_transfer[0], primary_payload, sizeof(primary_payload));
    close(primary_transfer[0]);
    assert(primary_size == sizeof("hikaru primary regression") &&
        strcmp(primary_payload, "hikaru primary regression") == 0);
    assert(!primary_cancelled);

    send_key(control, 0, KEY_LEFTMETA, true);
    send_key(control, 0, KEY_TAB, true);
    send_key(control, 0, KEY_TAB, false);
    send_key(control, 0, KEY_LEFTMETA, false);
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_roundtrip(second_display) >= 0);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    assert(reply.focus_view_id == first_view && reply.pressed_keys == 0);
    assert(first.presses[KEY_TAB] == 0 && first.releases[KEY_TAB] == 0);
    assert(second.presses[KEY_TAB] == 0 && second.releases[KEY_TAB] == 0);

    assert(first.im_manager != NULL);
    struct zwp_input_method_v2 *input_method =
        zwp_input_method_manager_v2_get_input_method(first.im_manager, first.seat);
    struct zwp_input_method_keyboard_grab_v2 *im_grab =
        zwp_input_method_v2_grab_keyboard(input_method);
    assert(zwp_input_method_keyboard_grab_v2_add_listener(im_grab, &im_grab_listener, &first) == 0);
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(first.im_keymap_received && first.im_repeat_received);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    assert(reply.ime == 1 && reply.ime_grab == 1);
    send_key(control, 0, KEY_LEFTMETA, true);
    send_key(control, 0, KEY_TAB, true);
    send_key(control, 0, KEY_TAB, false);
    send_key(control, 0, KEY_LEFTMETA, false);
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_roundtrip(second_display) >= 0);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    assert(reply.focus_view_id == first_view && reply.pressed_keys == 0);
    assert(first.im_presses[KEY_TAB] == 1 && first.im_releases[KEY_TAB] == 1);
    /* An input method takes every key but the way to another console. */
    expect_virtual_terminal(control, KEY_F3, 3);
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(first.im_presses[KEY_F3] == 0 && first.presses[KEY_F3] == 0);
    assert(first.presses[KEY_TAB] == 0 && first.releases[KEY_TAB] == 0);
    assert(second.presses[KEY_TAB] == 0 && second.releases[KEY_TAB] == 0);

    assert(first.gestures != NULL && first.pointer != NULL);
    struct zwp_pointer_gesture_swipe_v1 *locked_swipe =
        zwp_pointer_gestures_v1_get_swipe_gesture(first.gestures, first.pointer);
    assert(zwp_pointer_gesture_swipe_v1_add_listener(locked_swipe, &swipe_listener, &first) == 0);
    assert(wl_display_roundtrip(first_display) >= 0);

    struct wl_display *lock_display = wl_display_connect(socket);
    assert(lock_display != NULL);
    struct input_locker locker = {0};
    struct wl_registry *lock_registry = wl_display_get_registry(lock_display);
    assert(wl_registry_add_listener(lock_registry, &input_lock_registry_listener, &locker) == 0);
    assert(wl_display_roundtrip(lock_display) >= 0);
    assert(locker.compositor != NULL && locker.shm != NULL && locker.output != NULL);
    assert(locker.manager != NULL);
    struct input_lock_state lock_state = {0};
    struct ext_session_lock_v1 *session_lock = ext_session_lock_manager_v1_lock(locker.manager);
    assert(ext_session_lock_v1_add_listener(session_lock, &input_lock_listener, &lock_state) == 0);
    struct input_lock_surface lock_output = {0};
    lock_output.surface = wl_compositor_create_surface(locker.compositor);
    lock_output.lock_surface = ext_session_lock_v1_get_lock_surface(session_lock,
        lock_output.surface, locker.output);
    assert(ext_session_lock_surface_v1_add_listener(lock_output.lock_surface,
        &input_lock_surface_listener, &lock_output) == 0);
    while (!lock_output.configured) {
        assert(wl_display_dispatch(lock_display) >= 0);
    }
    ext_session_lock_surface_v1_ack_configure(lock_output.lock_surface, lock_output.serial);
    lock_output.buffer = lock_buffer(locker.shm, (int)lock_output.width, (int)lock_output.height);
    wl_surface_attach(lock_output.surface, lock_output.buffer, 0, 0);
    wl_surface_damage_buffer(lock_output.surface, 0, 0, (int)lock_output.width, (int)lock_output.height);
    wl_surface_commit(lock_output.surface);
    while (!lock_state.locked && !lock_state.finished) {
        assert(wl_display_dispatch(lock_display) >= 0);
    }
    assert(lock_state.locked && !lock_state.finished);

    const unsigned im_tab = first.im_presses[KEY_TAB];
    const unsigned swipe_before = first.swipe_begins;
    send_key(control, 0, KEY_LEFTMETA, true);
    send_key(control, 0, KEY_TAB, true);
    send_key(control, 0, KEY_TAB, false);
    send_key(control, 0, KEY_LEFTMETA, false);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_SWIPE, .code = 2 });
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_roundtrip(second_display) >= 0);
    assert(wl_display_roundtrip(lock_display) >= 0);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    assert(reply.focus_view_id == -1);
    assert(first.im_presses[KEY_TAB] == im_tab && first.im_releases[KEY_TAB] == im_tab);
    assert(first.presses[KEY_TAB] == 0 && first.releases[KEY_TAB] == 0);
    assert(first.swipe_begins == swipe_before && first.swipe_updates == swipe_before &&
        first.swipe_ends == swipe_before);

    ext_session_lock_v1_unlock_and_destroy(session_lock);
    assert(wl_display_roundtrip(lock_display) >= 0);
    ext_session_lock_surface_v1_destroy(lock_output.lock_surface);
    wl_surface_destroy(lock_output.surface);
    wl_buffer_destroy(lock_output.buffer);
    ext_session_lock_manager_v1_destroy(locker.manager);
    wl_output_destroy(locker.output);
    wl_shm_destroy(locker.shm);
    wl_compositor_destroy(locker.compositor);
    wl_registry_destroy(lock_registry);
    wl_display_disconnect(lock_display);

    send_key(control, 0, KEY_LEFTMETA, true);
    send_key(control, 0, KEY_TAB, true);
    send_key(control, 0, KEY_TAB, false);
    send_key(control, 0, KEY_LEFTMETA, false);
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_roundtrip(second_display) >= 0);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    assert(reply.focus_view_id == first_view);
    assert(first.im_presses[KEY_TAB] == im_tab + 1 && first.im_releases[KEY_TAB] == im_tab + 1);
    zwp_pointer_gesture_swipe_v1_destroy(locked_swipe);
    zwp_input_method_keyboard_grab_v2_release(im_grab);
    zwp_input_method_v2_destroy(input_method);
    assert(wl_display_roundtrip(first_display) >= 0);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    assert(reply.ime == 0 && reply.ime_grab == 0);

    assert(first.shortcuts != NULL && first.keyboard_surface == first_window.surface);
    struct zwp_keyboard_shortcuts_inhibitor_v1 *shortcut_inhibitor =
        zwp_keyboard_shortcuts_inhibit_manager_v1_inhibit_shortcuts(
            first.shortcuts, first_window.surface, first.seat);
    assert(zwp_keyboard_shortcuts_inhibitor_v1_add_listener(shortcut_inhibitor, &shortcuts_listener, &first) == 0);
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(first.shortcuts_active);
    send_key(control, 0, KEY_LEFTMETA, true);
    send_key(control, 0, KEY_TAB, true);
    send_key(control, 0, KEY_TAB, false);
    send_key(control, 0, KEY_LEFTMETA, false);
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_roundtrip(second_display) >= 0);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    assert(reply.focus_view_id == first_view && reply.shortcut_inhibit == 1);
    assert(first.presses[KEY_TAB] == 1 && first.releases[KEY_TAB] == 1);
    assert(second.presses[KEY_TAB] == 0 && second.releases[KEY_TAB] == 0);
    /* Nor does a client that inhibits the compositor's shortcuts. */
    expect_virtual_terminal(control, KEY_F4, 4);
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(first.presses[KEY_F4] == 0 && first.releases[KEY_F4] == 0);
    zwp_keyboard_shortcuts_inhibitor_v1_destroy(shortcut_inhibitor);
    assert(wl_display_roundtrip(first_display) >= 0);

    /* The seat goes to another console and returns. The program in front
     * keeps its keyboard and gets the first key: were it taken away and given
     * back, that key would come before the program had asked for the new one,
     * and a lock screen would refuse the right password. The devices go only
     * when the seat is back, with it, or just before. */
    for (int order = 0; order < 3; ++order) {
        const unsigned presses = first.presses[KEY_K];
        if (order == 2) {
            input_request(control, (struct test_input_request){ .command = TEST_INPUT_REMOVE_KEYBOARD, .device = 0 });
            input_request(control, (struct test_input_request){ .command = TEST_INPUT_REMOVE_KEYBOARD, .device = 1 });
            input_request(control, (struct test_input_request){ .command = TEST_INPUT_REMOVE_POINTER });
        }
        input_request(control, (struct test_input_request){ .command = TEST_INPUT_SEAT_AWAY, .state = order == 1 });
        /* Longer than a device that is only unplugged stays on offer. */
        (void)poll(NULL, 0, 400);
        assert(wl_display_roundtrip(first_display) >= 0);
        assert(first.capabilities == (WL_SEAT_CAPABILITY_KEYBOARD | WL_SEAT_CAPABILITY_POINTER));
        reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SEAT_BACK, .code = KEY_K });
        assert(reply.keyboards == 2 && reply.pointers == 1 && reply.pressed_keys == 0);
        assert(wl_display_roundtrip(first_display) >= 0 && wl_display_roundtrip(second_display) >= 0);
        assert(first.capabilities == (WL_SEAT_CAPABILITY_KEYBOARD | WL_SEAT_CAPABILITY_POINTER));
        assert(first.keyboard_surface == first_window.surface);
        assert(first.presses[KEY_K] == presses + 1 && first.releases[KEY_K] == presses + 1);
    }
    send_key(control, 0, KEY_LEFTMETA, true);
    send_key(control, 0, KEY_TAB, true);
    send_key(control, 0, KEY_TAB, false);
    send_key(control, 0, KEY_LEFTMETA, false);
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_roundtrip(second_display) >= 0);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    assert(reply.focus_view_id == second_view && reply.shortcut_inhibit == 0);
    send_key(control, 0, KEY_LEFTMETA, true);
    send_key(control, 0, KEY_TAB, true);
    send_key(control, 0, KEY_TAB, false);
    send_key(control, 0, KEY_LEFTMETA, false);
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_roundtrip(second_display) >= 0);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    assert(reply.focus_view_id == first_view);

    input_request(control, (struct test_input_request){ .command = TEST_INPUT_MOTION, .x = 32, .y = 32 });
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(first.pointer_surface == first_window.surface);

    input_request(control, (struct test_input_request){ .command = TEST_INPUT_BUTTON, .code = BTN_LEFT,
        .state = WL_POINTER_BUTTON_STATE_PRESSED });
    assert(wl_display_roundtrip(first_display) >= 0);
    const uint32_t drag_serial = first.last_serial;
    assert(drag_serial != 0);
    bool drag_cancelled = false;
    struct wl_data_source *drag_source = wl_data_device_manager_create_data_source(first.data_manager);
    assert(wl_data_source_add_listener(drag_source, &drag_source_listener, &drag_cancelled) == 0);
    wl_data_source_offer(drag_source, "text/plain;charset=utf-8");
    wl_data_source_set_actions(drag_source, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
    wl_data_device_start_drag(first.data_device, drag_source, first_window.surface, NULL, drag_serial);
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_get_error(first_display) == 0);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_MOTION, .x = 400, .y = 0 });
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_roundtrip(second_display) >= 0);
    assert(second.drag_entered && second.drag_offer != NULL);
    /* data_enter answers with accept and set_actions. When the roundtrip's
     * done came with the enter, those requests are still in the client's
     * buffer; deliver them before the release, or wlroots cancels the drag. */
    assert(wl_display_roundtrip(second_display) >= 0);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_BUTTON, .code = BTN_LEFT,
        .state = WL_POINTER_BUTTON_STATE_RELEASED });
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_roundtrip(second_display) >= 0);
    assert(second.drag_dropped && second.drag_offer != NULL);
    int drag_transfer[2];
    assert(pipe(drag_transfer) == 0);
    wl_data_offer_receive(second.drag_offer, "text/plain;charset=utf-8", drag_transfer[1]);
    close(drag_transfer[1]);
    assert(wl_display_roundtrip(second_display) >= 0 && wl_display_roundtrip(first_display) >= 0);
    char drag_payload[64];
    const ssize_t drag_size = read(drag_transfer[0], drag_payload, sizeof(drag_payload));
    close(drag_transfer[0]);
    assert(drag_size == sizeof("hikaru drag regression") && strcmp(drag_payload, "hikaru drag regression") == 0);
    wl_data_offer_finish(second.drag_offer);
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(!drag_cancelled);
    wl_data_source_destroy(drag_source);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_MOTION, .x = -400, .y = 0 });
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(first.pointer_surface == first_window.surface);

    second.drag_entered = false;
    second.drag_dropped = false;
    second.drag_offer = NULL;
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_BUTTON, .code = BTN_LEFT,
        .state = WL_POINTER_BUTTON_STATE_PRESSED });
    assert(wl_display_roundtrip(first_display) >= 0);
    const uint32_t locked_drag_serial = first.last_serial;
    assert(locked_drag_serial != 0);
    bool locked_drag_cancelled = false;
    struct wl_data_source *locked_drag_source = wl_data_device_manager_create_data_source(first.data_manager);
    assert(wl_data_source_add_listener(locked_drag_source, &drag_source_listener, &locked_drag_cancelled) == 0);
    wl_data_source_offer(locked_drag_source, "text/plain;charset=utf-8");
    wl_data_source_set_actions(locked_drag_source, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
    wl_data_device_start_drag(first.data_device, locked_drag_source, first_window.surface, NULL, locked_drag_serial);
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_get_error(first_display) == 0);
    assert(!locked_drag_cancelled);
    struct input_lock_session drag_lock = {0};
    input_lock_session_begin(&drag_lock, socket);
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_roundtrip(second_display) >= 0);
    assert(locked_drag_cancelled);
    assert(!second.drag_entered && !second.drag_dropped);
    wl_data_source_destroy(locked_drag_source);
    input_lock_session_end(&drag_lock);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_BUTTON, .code = BTN_LEFT,
        .state = WL_POINTER_BUTTON_STATE_RELEASED });
    assert(wl_display_roundtrip(first_display) >= 0);

    input_request(control, (struct test_input_request){ .command = TEST_INPUT_BUTTON, .code = BTN_LEFT,
        .state = WL_POINTER_BUTTON_STATE_PRESSED });
    assert(wl_display_roundtrip(first_display) >= 0);
    const uint32_t refused_drag_serial = first.last_serial;
    assert(refused_drag_serial != 0);
    struct input_lock_session refuse_lock = {0};
    input_lock_session_begin(&refuse_lock, socket);
    bool refused_drag_cancelled = false;
    struct wl_data_source *refused_drag_source = wl_data_device_manager_create_data_source(first.data_manager);
    assert(wl_data_source_add_listener(refused_drag_source, &drag_source_listener, &refused_drag_cancelled) == 0);
    wl_data_source_offer(refused_drag_source, "text/plain;charset=utf-8");
    wl_data_source_set_actions(refused_drag_source, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
    wl_data_device_start_drag(first.data_device, refused_drag_source, first_window.surface, NULL, refused_drag_serial);
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_get_error(first_display) == 0);
    assert(refused_drag_cancelled);
    wl_data_source_destroy(refused_drag_source);
    input_lock_session_end(&refuse_lock);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_BUTTON, .code = BTN_LEFT,
        .state = WL_POINTER_BUTTON_STATE_RELEASED });
    assert(wl_display_roundtrip(first_display) >= 0);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    assert(reply.focus_view_id == first_view);

    assert(first.constraints != NULL && first.relative_manager != NULL && first.pointer != NULL);
    struct zwp_relative_pointer_v1 *relative =
        zwp_relative_pointer_manager_v1_get_relative_pointer(first.relative_manager, first.pointer);
    assert(zwp_relative_pointer_v1_add_listener(relative, &relative_listener, &first) == 0);
    struct zwp_locked_pointer_v1 *locked = zwp_pointer_constraints_v1_lock_pointer(
        first.constraints, first_window.surface, first.pointer, NULL,
        ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT);
    assert(zwp_locked_pointer_v1_add_listener(locked, &locked_pointer_listener, &first) == 0);
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(first.pointer_locked);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    assert(reply.pointer_locked == 1);
    const int locked_x = reply.pointer_x;
    const int locked_y = reply.pointer_y;
    const unsigned motions_before_lock = first.pointer_motions;
    first.relative_dx = 0;
    first.relative_dy = 0;
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_MOTION, .x = 80, .y = 0 });
    assert(wl_display_roundtrip(first_display) >= 0);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    assert(reply.pointer_x == locked_x && reply.pointer_y == locked_y && reply.pointer_locked == 1);
    assert(first.relative_dx == 80 && first.relative_dy == 0);
    assert(first.pointer_motions == motions_before_lock);
    zwp_locked_pointer_v1_destroy(locked);
    zwp_relative_pointer_v1_destroy(relative);
    assert(wl_display_roundtrip(first_display) >= 0);
    struct zwp_confined_pointer_v1 *confined = zwp_pointer_constraints_v1_confine_pointer(
        first.constraints, first_window.surface, first.pointer, NULL,
        ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT);
    assert(zwp_confined_pointer_v1_add_listener(confined, &confined_pointer_listener, &first) == 0);
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(first.pointer_confined);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    assert(reply.pointer_confined == 1 && reply.pointer_locked == 0);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_MOTION, .x = 500, .y = 500 });
    assert(wl_display_roundtrip(first_display) >= 0);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    assert(reply.pointer_confined == 1);
    assert(reply.pointer_x - locked_x < 80 && reply.pointer_y - locked_y < 80);
    input_request(control, (struct test_input_request){
        .command = TEST_INPUT_MOTION, .x = (double)(locked_x - reply.pointer_x),
        .y = (double)(locked_y - reply.pointer_y) });
    assert(wl_display_roundtrip(first_display) >= 0);
    zwp_confined_pointer_v1_destroy(confined);
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(first.gestures != NULL);
    struct zwp_pointer_gesture_swipe_v1 *swipe =
        zwp_pointer_gestures_v1_get_swipe_gesture(first.gestures, first.pointer);
    assert(zwp_pointer_gesture_swipe_v1_add_listener(swipe, &swipe_listener, &first) == 0);
    assert(wl_display_roundtrip(first_display) >= 0);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_SWIPE, .code = 2 });
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(first.swipe_begins == 1 && first.swipe_updates == 1 && first.swipe_ends == 1);
    /* The default three-finger workspace/sheet bindings consume the entire swipe. */
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_SWIPE, .code = 3 });
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(first.swipe_begins == 1 && first.swipe_updates == 1 && first.swipe_ends == 1);
    zwp_pointer_gesture_swipe_v1_destroy(swipe);
    struct zwp_pointer_gesture_pinch_v1 *pinch =
        zwp_pointer_gestures_v1_get_pinch_gesture(first.gestures, first.pointer);
    assert(zwp_pointer_gesture_pinch_v1_add_listener(pinch, &pinch_listener, &first) == 0);
    assert(wl_display_roundtrip(first_display) >= 0);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_PINCH });
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(first.pinch_begins == 1 && first.pinch_updates == 1 && first.pinch_ends == 1);
    zwp_pointer_gesture_pinch_v1_destroy(pinch);
    struct zwp_pointer_gesture_hold_v1 *hold =
        zwp_pointer_gestures_v1_get_hold_gesture(first.gestures, first.pointer);
    assert(zwp_pointer_gesture_hold_v1_add_listener(hold, &hold_listener, &first) == 0);
    assert(wl_display_roundtrip(first_display) >= 0);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_HOLD });
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(first.hold_begins == 1 && first.hold_ends == 1);
    zwp_pointer_gesture_hold_v1_destroy(hold);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_BUTTON, .code = BTN_LEFT,
        .state = WL_POINTER_BUTTON_STATE_PRESSED });
    assert(wl_display_roundtrip(first_display) >= 0);
    const uint32_t grab_serial = first.last_serial;
    assert(grab_serial != 0);
    first.last_serial = grab_serial;
    struct wl_buffer *menu_buffer = input_buffer_size(&first, 32, 32);
    struct test_window menu;
    create_window(first_display, &first, &menu, &first_window, true, true);
    map_window(first_display, &menu, menu_buffer, true);
    assert(!menu.popup_done);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_BUTTON, .code = BTN_LEFT,
        .state = WL_POINTER_BUTTON_STATE_RELEASED });
    assert(wl_display_roundtrip(first_display) >= 0);
    send_key(control, 0, KEY_LEFTMETA, true);
    send_key(control, 0, KEY_TAB, true);
    send_key(control, 0, KEY_TAB, false);
    send_key(control, 0, KEY_LEFTMETA, false);
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_roundtrip(second_display) >= 0);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    assert(reply.focus_view_id == first_view);
    /* Click outside the grab. TEST_INPUT_MOTION is relative. After the grab
     * click the pointer is at 32,32 on the 32x32 popup; move far below it. */
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_MOTION, .x = 0, .y = 400 });
    assert(wl_display_roundtrip(first_display) >= 0);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_BUTTON, .code = BTN_LEFT,
        .state = WL_POINTER_BUTTON_STATE_PRESSED });
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(menu.popup_done);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_BUTTON, .code = BTN_LEFT,
        .state = WL_POINTER_BUTTON_STATE_RELEASED });
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_MOTION, .x = 0, .y = -400 });
    assert(wl_display_roundtrip(first_display) >= 0);
    destroy_window(&menu, false);
    wl_proxy_destroy((struct wl_proxy *)menu_buffer);
    assert(wl_display_roundtrip(first_display) >= 0);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_MOTION, .x = -32, .y = -32 });

    /* Split layout places the second tiled view in the right column; the test
     * client commits a 64x64 buffer, so aim at that buffer rather than the
     * historical floating cascade. */
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_MOTION, .x = 432, .y = 32 });
    assert(wl_display_roundtrip(second_display) >= 0);
    assert(second.pointer_surface == second_window.surface);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    const int second_pointer_x = reply.pointer_x;
    const int second_pointer_y = reply.pointer_y;
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_BUTTON, .code = BTN_LEFT,
        .state = WL_POINTER_BUTTON_STATE_PRESSED });
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_MOTION, .x = 500, .y = 400 });
    assert(wl_display_roundtrip(second_display) >= 0);
    assert(second.pointer_surface == second_window.surface);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_BUTTON, .code = BTN_LEFT,
        .state = WL_POINTER_BUTTON_STATE_RELEASED });
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_MOTION,
        .x = second_pointer_x - reply.pointer_x, .y = second_pointer_y - reply.pointer_y });
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_AXIS });
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_roundtrip(second_display) >= 0);
    assert(second.pointer_buttons == 1 && second.pointer_releases == 1 && second.pointer_axes == 1);

    send_key(control, 0, KEY_LEFTCTRL, true);
    send_key(control, 0, KEY_B, true);
    assert(wl_display_roundtrip(second_display) >= 0);
    assert(xkb_state_mod_name_is_active(second.xkb_state, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) == 1);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_REMOVE_KEYBOARD, .device = 0 });
    assert(reply.keyboards == 1 && reply.pressed_keys == 0);
    assert(wl_display_roundtrip(second_display) >= 0);
    assert(second.presses[KEY_B] == 1 && second.releases[KEY_B] == 1);
    /* The client hears that Ctrl went with the keyboard, too. */
    assert(second.releases[KEY_LEFTCTRL] == second.presses[KEY_LEFTCTRL]);
    assert(xkb_state_mod_name_is_active(second.xkb_state, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) == 0);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_ADD_HELD_KEYBOARD,
        .device = 0, .code = KEY_D });
    send_key(control, 0, KEY_D, false);
    assert(wl_display_roundtrip(second_display) >= 0);
    assert(second.presses[KEY_D] == 0 && second.releases[KEY_D] == 0);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_REMOVE_KEYBOARD, .device = 0 });
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_ADD_HELD_KEYBOARD,
        .device = 0, .code = KEY_E });
    send_key(control, 1, KEY_LEFTMETA, true);
    send_key(control, 1, KEY_TAB, true);
    send_key(control, 1, KEY_TAB, false);
    send_key(control, 1, KEY_LEFTMETA, false);
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_roundtrip(second_display) >= 0);
    assert(first.keyboard_surface == first_window.surface && first.keys_down[KEY_E]);
    send_key(control, 0, KEY_E, false);
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(!first.keys_down[KEY_E] && first.releases[KEY_E] == 1 && first.presses[KEY_E] == 0);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_REMOVE_KEYBOARD, .device = 0 });
    send_key(control, 1, KEY_LEFTMETA, true);
    send_key(control, 1, KEY_TAB, true);
    send_key(control, 1, KEY_TAB, false);
    send_key(control, 1, KEY_LEFTMETA, false);
    assert(wl_display_roundtrip(first_display) >= 0 && wl_display_roundtrip(second_display) >= 0);
    assert(second.keyboard_surface == second_window.surface);
    send_key(control, 1, KEY_C, true);
    send_key(control, 1, KEY_C, false);
    assert(wl_display_roundtrip(second_display) >= 0);
    bool second_cancelled = false;
    struct wl_data_source *second_source = wl_data_device_manager_create_data_source(second.data_manager);
    assert(wl_data_source_add_listener(second_source, &source_listener, &second_cancelled) == 0);
    wl_data_source_offer(second_source, "text/plain;charset=utf-8");
    wl_data_device_set_selection(second.data_device, second_source, second.last_serial);
    assert(wl_display_roundtrip(second_display) >= 0 && wl_display_roundtrip(first_display) >= 0);
    assert(first_cancelled);
    wl_proxy_destroy((struct wl_proxy *)second_source);
    disconnect_input_client(second_display, second_registry, &second, &second_window, second_buffer);
    assert(wl_display_roundtrip(first_display) >= 0);
    reply = input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT });
    assert(reply.clients == 1 && reply.views == 1 && reply.focus_view_id == first_view && reply.selection_client_id == -1);
    assert(reply.primary_selection_client_id == primary_owner);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_REMOVE_KEYBOARD, .device = 1 });
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_MOTION, .x = -400, .y = 0 });
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_BUTTON, .code = BTN_LEFT,
        .state = WL_POINTER_BUTTON_STATE_PRESSED });
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_REMOVE_POINTER });
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(first.pointer_buttons == 5 && first.pointer_releases == 4);
    /* Pulled while Hikaru has the seat, they are off the offer a moment later. */
    (void)poll(NULL, 0, 400);
    assert(wl_display_roundtrip(first_display) >= 0);
    assert(first.capabilities == 0);
    wl_data_source_destroy(first_source);
    disconnect_input_client(first_display, first_registry, &first, &first_window, first_buffer);
    close(control);
    return 0;
}

#include "test_lock_input.h"

int main(int argc, char **argv) {
    if (argc == 4 && (strcmp(argv[1], "--input-client") == 0 ||
        strcmp(argv[1], "--lock-input-client") == 0)) {
        alarm(15);
        char *end;
        const long descriptor = strtol(argv[3], &end, 10);
        assert(end != argv[3] && *end == '\0' && descriptor >= 0 && descriptor <= 1024);
        return strcmp(argv[1], "--lock-input-client") == 0 ?
            test_lock_input_client(argv[2], (int)descriptor) : test_input_client(argv[2], (int)descriptor);
    }
    assert(argc == 2);
    alarm(20);
    test_shutdown(argv[1], SIGTERM, false, "pixman", 0);
    test_shutdown(argv[1], SIGINT, true, "pixman", 2);
    test_shutdown(argv[1], SIGTERM, false, "invalid-renderer", 1);
    test_failure(argv[1], "invalid-backend", "pixman", false);
    test_failure(argv[1], "headless", "pixman", true);
    alarm(0);
    return EXIT_SUCCESS;
}
