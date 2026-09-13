#include "hikaru_input.h"

#include <linux/input-event-codes.h>
#include <math.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <time.h>
#include <wlr/backend.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_keyboard_group.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <xkbcommon/xkbcommon.h>

extern char **environ;

struct hikaru_input_binding {
    struct hikaru_input_adapter *adapter;
    struct wlr_input_device *device;
    struct wl_list link;
    struct wl_listener destroy;
    uint32_t buttons[32];
    size_t button_count;
};

static void reset_listener(struct wl_listener *listener) {
    wl_list_remove(&listener->link);
    wl_list_init(&listener->link);
}

static uint32_t event_time(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        return 0;
    }
    return (uint32_t)((uint64_t)now.tv_sec * 1000 + (uint64_t)now.tv_nsec / 1000000);
}

static void spawn_terminal(void) {
    posix_spawnattr_t attributes;
    if (posix_spawnattr_init(&attributes) != 0) {
        return;
    }
    sigset_t empty, defaults;
    sigemptyset(&empty);
    sigemptyset(&defaults);
    sigaddset(&defaults, SIGINT);
    sigaddset(&defaults, SIGTERM);
    sigaddset(&defaults, SIGHUP);
    sigaddset(&defaults, SIGPIPE);
    sigaddset(&defaults, SIGCHLD);
    int result = posix_spawnattr_setsigmask(&attributes, &empty);
    if (result == 0) result = posix_spawnattr_setsigdefault(&attributes, &defaults);
    if (result == 0) result = posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    char *arguments[] = {"ghostty", NULL};
    pid_t child;
    if (result == 0) result = posix_spawnp(&child, arguments[0], NULL, &attributes, arguments, environ);
    posix_spawnattr_destroy(&attributes);
    if (result != 0) {
        fprintf(stderr, "Hikaru: cannot launch default terminal ghostty (error %d)\n", result);
    }
}

static int reap_children(int signal_number, void *data) {
    (void)signal_number;
    (void)data;
    while (waitpid(-1, NULL, WNOHANG) > 0) {}
    return 0;
}

static bool apply_action(struct hikaru_input_adapter *adapter, const struct hikaru_action *action) {
    struct hikaru_change_set changes;
    if (!hikaru_state_apply_action(adapter->shell->core, action, &changes)) {
        return false;
    }
    hikaru_shell_reconcile(adapter->shell, &changes);
    if (changes.flags & HIKARU_CHANGE_STOP) wl_display_terminate(adapter->shell->display);
    if (changes.flags & HIKARU_CHANGE_TERMINAL) spawn_terminal();
    return true;
}

static bool resolve_binding(uint32_t modifiers, xkb_keysym_t symbol, struct hikaru_action *action) {
    const uint32_t relevant = modifiers & (WLR_MODIFIER_LOGO | WLR_MODIFIER_SHIFT | WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT);
    if (relevant == WLR_MODIFIER_LOGO) {
        if (symbol == XKB_KEY_Tab) action->type = HIKARU_ACTION_FOCUS_NEXT;
        else if (symbol == XKB_KEY_q) action->type = HIKARU_ACTION_CLOSE;
        else if (symbol == XKB_KEY_Return) action->type = HIKARU_ACTION_TERMINAL;
        else return false;
        return true;
    }
    if (relevant == (WLR_MODIFIER_LOGO | WLR_MODIFIER_SHIFT)) {
        if (symbol == XKB_KEY_ISO_Left_Tab || symbol == XKB_KEY_Tab) action->type = HIKARU_ACTION_FOCUS_PREVIOUS;
        else if (symbol == XKB_KEY_Escape) action->type = HIKARU_ACTION_STOP;
        else return false;
        return true;
    }
    return false;
}

static void handle_key(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, key);
    const struct wlr_keyboard_key_event *event = data;
    if (event->keycode >= 768) {
        return;
    }
    const bool pressed = event->state == WL_KEYBOARD_KEY_STATE_PRESSED;
    if (!pressed && adapter->consumed_keys[event->keycode]) {
        adapter->consumed_keys[event->keycode] = false;
        return;
    }
    if (!pressed && !adapter->forwarded_keys[event->keycode]) {
        hikaru_state_input_key(adapter->shell->core, event->keycode, false);
        return;
    }
    struct wlr_keyboard *keyboard = &adapter->keyboards->keyboard;
    struct hikaru_action action = {0};
    if (pressed && !wlr_seat_keyboard_has_grab(adapter->shell->seat) &&
        resolve_binding(wlr_keyboard_get_modifiers(keyboard),
            xkb_state_key_get_one_sym(keyboard->xkb_state, event->keycode + 8), &action)) {
        adapter->consumed_keys[event->keycode] = true;
        apply_action(adapter, &action);
        return;
    }
    hikaru_state_input_key(adapter->shell->core, event->keycode, pressed);
    adapter->forwarded_keys[event->keycode] = pressed && adapter->shell->seat->keyboard_state.focused_surface != NULL;
    wlr_seat_keyboard_notify_key(adapter->shell->seat, event->time_msec, event->keycode, event->state);
}

static void handle_modifiers(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, modifiers);
    (void)data;
    wlr_seat_keyboard_notify_modifiers(adapter->shell->seat, &adapter->keyboards->keyboard.modifiers);
}

static void handle_keyboard_leave(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, keyboard_leave);
    struct wl_array *keys = data;
    uint32_t *keycode;
    wl_array_for_each(keycode, keys) {
        if (*keycode >= 768) continue;
        if (adapter->forwarded_keys[*keycode]) {
            wlr_seat_keyboard_notify_key(adapter->shell->seat, event_time(), *keycode, WL_KEYBOARD_KEY_STATE_RELEASED);
        }
        adapter->forwarded_keys[*keycode] = false;
        adapter->consumed_keys[*keycode] = false;
        hikaru_state_input_key(adapter->shell->core, *keycode, false);
    }
}

static void handle_keyboard_enter(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, keyboard_enter);
    struct wl_array *keys = data;
    uint32_t *keycode;
    wl_array_for_each(keycode, keys) {
        if (*keycode < 768) hikaru_state_input_key(adapter->shell->core, *keycode, true);
    }
}

struct surface_location {
    struct wlr_surface *surface;
    int x;
    int y;
    bool found;
};

static void locate_surface(struct wlr_scene_buffer *buffer, int position_x, int position_y, void *data) {
    struct surface_location *location = data;
    struct wlr_scene_surface *surface = wlr_scene_surface_try_from_buffer(buffer);
    if (surface != NULL && surface->surface == location->surface) {
        location->x = position_x;
        location->y = position_y;
        location->found = true;
    }
}

static void reconcile_pointer(struct hikaru_input_adapter *adapter, uint32_t time) {
    hikaru_state *core = adapter->shell->core;
    struct wlr_seat *seat = adapter->shell->seat;
    struct wlr_surface *surface = NULL;
    double surface_x = 0, surface_y = 0;
    if (core->input.pointer_count > 0 && core->focus.output_id >= 0) {
        wlr_cursor_warp_closest(adapter->cursor, NULL, core->input.pointer_x, core->input.pointer_y);
        struct wlr_scene_node *node = wlr_scene_node_at(&adapter->shell->outputs->scene->tree.node,
            core->input.pointer_x, core->input.pointer_y, &surface_x, &surface_y);
        if (node != NULL && node->type == WLR_SCENE_NODE_BUFFER) {
            struct wlr_scene_surface *scene_surface = wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(node));
            if (scene_surface != NULL) surface = scene_surface->surface;
        }
        if (seat->pointer_state.button_count > 0 && seat->drag == NULL && seat->pointer_state.focused_surface != NULL) {
            struct surface_location location = { .surface = seat->pointer_state.focused_surface };
            wlr_scene_node_for_each_buffer(&adapter->shell->outputs->scene->tree.node, locate_surface, &location);
            if (location.found) {
                surface = location.surface;
                surface_x = core->input.pointer_x - location.x;
                surface_y = core->input.pointer_y - location.y;
            }
        }
    }
    struct hikaru_action pointed = {
        .type = HIKARU_ACTION_POINTER_SURFACE, .target_id = hikaru_shell_surface_id(adapter->shell, surface)
    };
    if (!apply_action(adapter, &pointed)) surface = NULL;
    if (surface == NULL) {
        wlr_seat_pointer_notify_clear_focus(seat);
        if (core->input.pointer_count > 0) wlr_cursor_set_xcursor(adapter->cursor, adapter->cursor_manager, "default");
        else wlr_cursor_unset_image(adapter->cursor);
    } else {
        wlr_seat_pointer_notify_enter(seat, surface, surface_x, surface_y);
        wlr_seat_pointer_notify_motion(seat, time, surface_x, surface_y);
    }
}

static void handle_motion(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, motion);
    const struct wlr_pointer_motion_event *event = data;
    const struct hikaru_action action = { .type = HIKARU_ACTION_POINTER_MOVE,
        .x = adapter->shell->core->input.pointer_x + event->delta_x,
        .y = adapter->shell->core->input.pointer_y + event->delta_y };
    if (apply_action(adapter, &action)) reconcile_pointer(adapter, event->time_msec);
}

static void handle_absolute(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, absolute);
    const struct wlr_pointer_motion_absolute_event *event = data;
    if (!isfinite(event->x) || !isfinite(event->y)) return;
    struct hikaru_action action = { .type = HIKARU_ACTION_POINTER_MOVE };
    wlr_cursor_absolute_to_layout_coords(adapter->cursor, &event->pointer->base,
        event->x, event->y, &action.x, &action.y);
    if (apply_action(adapter, &action)) reconcile_pointer(adapter, event->time_msec);
}

static bool track_button(struct hikaru_input_binding *binding, uint32_t button, bool pressed) {
    size_t index = 0;
    while (index < binding->button_count && binding->buttons[index] != button) ++index;
    if (pressed) {
        if (index < binding->button_count || binding->button_count == 32) return false;
        binding->buttons[binding->button_count++] = button;
    } else {
        if (index == binding->button_count) return false;
        for (; index + 1 < binding->button_count; ++index) binding->buttons[index] = binding->buttons[index + 1];
        binding->buttons[--binding->button_count] = 0;
    }
    struct hikaru_input_binding *other;
    wl_list_for_each(other, &binding->adapter->devices, link) {
        if (other == binding) continue;
        for (size_t held = 0; held < other->button_count; ++held) {
            if (other->buttons[held] == button) return false;
        }
    }
    return true;
}

static void handle_button(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, button);
    const struct wlr_pointer_button_event *event = data;
    struct hikaru_input_binding *binding;
    bool deliver = false;
    wl_list_for_each(binding, &adapter->devices, link) {
        if (binding->device == &event->pointer->base) {
            deliver = track_button(binding, event->button, event->state == WLR_BUTTON_PRESSED);
            break;
        }
    }
    if (!deliver) return;
    if (event->state == WLR_BUTTON_PRESSED && !wlr_seat_pointer_has_grab(adapter->shell->seat)) {
        struct hikaru_surface_tree tree;
        if (hikaru_state_surface_tree(adapter->shell->core, adapter->shell->core->input.pointer_surface_id, &tree)) {
            const struct hikaru_action action = { .type = HIKARU_ACTION_FOCUS_VIEW, .target_id = tree.view_id };
            apply_action(adapter, &action);
        }
    }
    wlr_seat_pointer_notify_button(adapter->shell->seat, event->time_msec, event->button, event->state);
    if (event->state == WLR_BUTTON_RELEASED) reconcile_pointer(adapter, event->time_msec);
}

static void handle_axis(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, axis);
    const struct wlr_pointer_axis_event *event = data;
    if (!isfinite(event->delta)) return;
    wlr_seat_pointer_notify_axis(adapter->shell->seat, event->time_msec, event->orientation,
        event->delta, event->delta_discrete, event->source);
}

static void handle_frame(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, frame);
    (void)data;
    wlr_seat_pointer_notify_frame(adapter->shell->seat);
}

static void handle_cursor_request(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, request_cursor);
    const struct wlr_seat_pointer_request_set_cursor_event *event = data;
    if (event->seat_client == adapter->shell->seat->pointer_state.focused_client &&
        wlr_seat_client_validate_event_serial(event->seat_client, event->serial)) {
        wlr_cursor_set_surface(adapter->cursor, event->surface, event->hotspot_x, event->hotspot_y);
    }
}

static void handle_shell_changed(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, shell_changed);
    (void)data;
    for (int index = 0; index < adapter->shell->core->output_count; ++index) {
        const float scale = adapter->shell->core->outputs[index].scale;
        if (scale > 0) wlr_xcursor_manager_load(adapter->cursor_manager, scale);
    }
    reconcile_pointer(adapter, event_time());
    wlr_seat_pointer_notify_frame(adapter->shell->seat);
}

static void update_capabilities(struct hikaru_input_adapter *adapter) {
    int keyboards = 0, pointers = 0;
    struct hikaru_input_binding *binding;
    wl_list_for_each(binding, &adapter->devices, link) {
        if (binding->device->type == WLR_INPUT_DEVICE_KEYBOARD) ++keyboards;
        else if (binding->device->type == WLR_INPUT_DEVICE_POINTER) ++pointers;
    }
    hikaru_state_input_devices(adapter->shell->core, keyboards, pointers);
    wlr_seat_set_keyboard(adapter->shell->seat, keyboards > 0 ? &adapter->keyboards->keyboard : NULL);
    wlr_seat_set_capabilities(adapter->shell->seat,
        (keyboards > 0 ? WL_SEAT_CAPABILITY_KEYBOARD : 0) | (pointers > 0 ? WL_SEAT_CAPABILITY_POINTER : 0));
    fprintf(stderr, "Hikaru: seat devices keyboards=%d pointers=%d\n", keyboards, pointers);
    reconcile_pointer(adapter, event_time());
}

static void release_device(struct hikaru_input_binding *binding) {
    struct hikaru_input_adapter *adapter = binding->adapter;
    if (binding->device->type == WLR_INPUT_DEVICE_KEYBOARD) {
        struct wlr_keyboard *keyboard = wlr_keyboard_from_input_device(binding->device);
        if (keyboard->group == adapter->keyboards) wlr_keyboard_group_remove_keyboard(adapter->keyboards, keyboard);
    } else {
        while (binding->button_count > 0) {
            const uint32_t button = binding->buttons[0];
            if (track_button(binding, button, false)) {
                wlr_seat_pointer_notify_button(adapter->shell->seat, event_time(), button, WLR_BUTTON_RELEASED);
            }
        }
        wlr_seat_pointer_notify_frame(adapter->shell->seat);
        wlr_cursor_detach_input_device(adapter->cursor, binding->device);
    }
    wl_list_remove(&binding->destroy.link);
    wl_list_remove(&binding->link);
    free(binding);
    update_capabilities(adapter);
}

static void handle_device_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_input_binding *binding = wl_container_of(listener, binding, destroy);
    (void)data;
    release_device(binding);
}

static void handle_new_input(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, new_input);
    struct wlr_input_device *device = data;
    const bool keyboard = device->type == WLR_INPUT_DEVICE_KEYBOARD;
    if (!keyboard && device->type != WLR_INPUT_DEVICE_POINTER) return;
    const struct hikaru_input_state *input = &adapter->shell->core->input;
    if ((keyboard ? input->keyboard_count : input->pointer_count) >= 64) {
        fprintf(stderr, "Hikaru: input device capacity reached\n");
        return;
    }
    struct hikaru_input_binding *binding = calloc(1, sizeof(*binding));
    if (binding == NULL) return;
    binding->adapter = adapter;
    binding->device = device;
    if (keyboard) {
        struct wlr_keyboard *keyboard_device = wlr_keyboard_from_input_device(device);
        if (!wlr_keyboard_set_keymap(keyboard_device, adapter->keymap) ||
            !wlr_keyboard_group_add_keyboard(adapter->keyboards, keyboard_device)) {
            fprintf(stderr, "Hikaru: unable to initialize keyboard keymap/group\n");
            free(binding);
            return;
        }
        wlr_keyboard_set_repeat_info(keyboard_device, 30, 500);
    } else {
        wlr_cursor_attach_input_device(adapter->cursor, device);
    }
    binding->destroy.notify = handle_device_destroy;
    wl_signal_add(&device->events.destroy, &binding->destroy);
    wl_list_insert(adapter->devices.prev, &binding->link);
    update_capabilities(adapter);
}

static void handle_backend_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, backend_destroy);
    (void)data;
    reset_listener(&adapter->new_input);
    reset_listener(&adapter->backend_destroy);
}

bool hikaru_input_init(struct hikaru_input_adapter *adapter,
        struct hikaru_shell_adapter *shell, struct wlr_backend *backend) {
    *adapter = (struct hikaru_input_adapter){ .shell = shell };
    wl_list_init(&adapter->devices);
    struct wl_listener *listeners[] = { &adapter->new_input, &adapter->backend_destroy, &adapter->key,
        &adapter->modifiers, &adapter->keyboard_leave, &adapter->keyboard_enter, &adapter->motion, &adapter->absolute, &adapter->button,
        &adapter->axis, &adapter->frame, &adapter->request_cursor, &adapter->shell_changed };
    for (size_t index = 0; index < sizeof(listeners) / sizeof(listeners[0]); ++index) wl_list_init(&listeners[index]->link);
    struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (context != NULL) {
        adapter->keymap = xkb_keymap_new_from_names(context, NULL, XKB_KEYMAP_COMPILE_NO_FLAGS);
        xkb_context_unref(context);
    }
    adapter->keyboards = wlr_keyboard_group_create();
    adapter->cursor = wlr_cursor_create();
    adapter->cursor_manager = wlr_xcursor_manager_create(NULL, 24);
    if (adapter->keymap == NULL || adapter->keyboards == NULL || adapter->cursor == NULL || adapter->cursor_manager == NULL ||
        !wlr_keyboard_set_keymap(&adapter->keyboards->keyboard, adapter->keymap) ||
        !wlr_xcursor_manager_load(adapter->cursor_manager, 1)) {
        hikaru_input_finish(adapter);
        return false;
    }
    wlr_keyboard_set_repeat_info(&adapter->keyboards->keyboard, 30, 500);
    wlr_cursor_attach_output_layout(adapter->cursor, shell->outputs->layout);
    adapter->new_input.notify = handle_new_input;
    adapter->backend_destroy.notify = handle_backend_destroy;
    adapter->key.notify = handle_key;
    adapter->modifiers.notify = handle_modifiers;
    adapter->keyboard_leave.notify = handle_keyboard_leave;
    adapter->keyboard_enter.notify = handle_keyboard_enter;
    adapter->motion.notify = handle_motion;
    adapter->absolute.notify = handle_absolute;
    adapter->button.notify = handle_button;
    adapter->axis.notify = handle_axis;
    adapter->frame.notify = handle_frame;
    adapter->request_cursor.notify = handle_cursor_request;
    adapter->shell_changed.notify = handle_shell_changed;
    wl_signal_add(&backend->events.new_input, &adapter->new_input);
    wl_signal_add(&backend->events.destroy, &adapter->backend_destroy);
    wl_signal_add(&adapter->keyboards->keyboard.events.key, &adapter->key);
    wl_signal_add(&adapter->keyboards->keyboard.events.modifiers, &adapter->modifiers);
    wl_signal_add(&adapter->keyboards->events.leave, &adapter->keyboard_leave);
    wl_signal_add(&adapter->keyboards->events.enter, &adapter->keyboard_enter);
    wl_signal_add(&adapter->cursor->events.motion, &adapter->motion);
    wl_signal_add(&adapter->cursor->events.motion_absolute, &adapter->absolute);
    wl_signal_add(&adapter->cursor->events.button, &adapter->button);
    wl_signal_add(&adapter->cursor->events.axis, &adapter->axis);
    wl_signal_add(&adapter->cursor->events.frame, &adapter->frame);
    wl_signal_add(&shell->seat->events.request_set_cursor, &adapter->request_cursor);
    wl_signal_add(&shell->changed, &adapter->shell_changed);
    adapter->children = wl_event_loop_add_signal(wl_display_get_event_loop(shell->display), SIGCHLD, reap_children, adapter);
    if (adapter->children == NULL) {
        hikaru_input_finish(adapter);
        return false;
    }
    return true;
}

void hikaru_input_finish(struct hikaru_input_adapter *adapter) {
    reset_listener(&adapter->new_input);
    reset_listener(&adapter->backend_destroy);
    reset_listener(&adapter->shell_changed);
    struct hikaru_input_binding *binding, *temporary;
    wl_list_for_each_safe(binding, temporary, &adapter->devices, link) release_device(binding);
    reset_listener(&adapter->key);
    reset_listener(&adapter->modifiers);
    reset_listener(&adapter->keyboard_leave);
    reset_listener(&adapter->keyboard_enter);
    reset_listener(&adapter->motion);
    reset_listener(&adapter->absolute);
    reset_listener(&adapter->button);
    reset_listener(&adapter->axis);
    reset_listener(&adapter->frame);
    reset_listener(&adapter->request_cursor);
    if (adapter->children != NULL) wl_event_source_remove(adapter->children);
    if (adapter->cursor != NULL) wlr_cursor_destroy(adapter->cursor);
    if (adapter->cursor_manager != NULL) wlr_xcursor_manager_destroy(adapter->cursor_manager);
    if (adapter->keyboards != NULL) wlr_keyboard_group_destroy(adapter->keyboards);
    if (adapter->keymap != NULL) xkb_keymap_unref(adapter->keymap);
}