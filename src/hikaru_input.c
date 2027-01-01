/* Devices to actions. A key is a keysym plus modifiers, then either a mode
 * symbol or a binding. Unmatched keys go to the focused client.
 * See docs/ARC/INTERN-READING.md section 6.
 */
#include "hikaru_input.h"
#include "hikaru_lock.h"

#include "hikaru_evdev.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <wlr/backend.h>
#include <wlr/backend/libinput.h>
#include <wlr/backend/session.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_cursor_shape_v1.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include <wlr/types/wlr_input_method_v2.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_keyboard_group.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_pointer_constraints_v1.h>
#include <wlr/types/wlr_pointer_gestures_v1.h>
#include <wlr/types/wlr_relative_pointer_v1.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_tablet_v2.h>
#include <wlr/types/wlr_touch.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/util/box.h>
#include <wlr/util/region.h>
#include <xkbcommon/xkbcommon.h>

struct hikaru_input_binding {
    struct hikaru_input_adapter *adapter;
    struct wlr_input_device *device;
    struct wl_list link;
    struct wl_listener destroy;
    uint32_t buttons[32];
    size_t button_count;
};

static void apply_touchpad(struct hikaru_input_adapter *adapter, struct wlr_input_device *device);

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

static void notify_idle(struct hikaru_input_adapter *adapter) {
    if (adapter->shell->lock != NULL) {
        hikaru_lock_note_input(adapter->shell->lock);
    }
    if (adapter->shell->idle != NULL) {
        wlr_idle_notifier_v1_notify_activity(adapter->shell->idle, adapter->shell->seat);
    }
}

static char symbol_character(xkb_keysym_t symbol) {
    if (symbol >= XKB_KEY_a && symbol <= XKB_KEY_z) {
        return (char)('a' + (symbol - XKB_KEY_a));
    }
    if (symbol >= XKB_KEY_A && symbol <= XKB_KEY_Z) {
        return (char)('a' + (symbol - XKB_KEY_A));
    }
    if (symbol >= XKB_KEY_1 && symbol <= XKB_KEY_9) {
        return (char)('1' + (symbol - XKB_KEY_1));
    }
    if (symbol == XKB_KEY_0) {
        return '0';
    }
    return 0;
}

static void clear_constraint(struct hikaru_input_adapter *adapter);
static void set_constraint(struct hikaru_input_adapter *adapter, struct wlr_surface *surface);
static void handle_constraint_destroy(struct wl_listener *listener, void *data);

static void clear_constraint(struct hikaru_input_adapter *adapter) {
    if (adapter->constraint == NULL) {
        return;
    }
    reset_listener(&adapter->constraint_destroy);
    wlr_pointer_constraint_v1_send_deactivated(adapter->constraint);
    adapter->constraint = NULL;
}

static void handle_new_constraint(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, new_constraint);
    struct wlr_pointer_constraint_v1 *constraint = data;
    if (constraint == NULL || adapter->shell->seat == NULL) {
        return;
    }
    if (constraint->surface == adapter->shell->seat->pointer_state.focused_surface) {
        set_constraint(adapter, constraint->surface);
    }
}

static void handle_constraint_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, constraint_destroy);
    (void)data;
    reset_listener(&adapter->constraint_destroy);
    adapter->constraint = NULL;
}

static void set_constraint(struct hikaru_input_adapter *adapter, struct wlr_surface *surface) {
    if (adapter->shell->constraints == NULL) {
        return;
    }
    /* A window holds the pointer while it has the keyboard. A key that moves
     * the focus on sets the pointer free. */
    const struct wlr_seat_client *keyboard = adapter->shell->seat->keyboard_state.focused_client;
    if (surface != NULL && (keyboard == NULL || keyboard->client != wl_resource_get_client(surface->resource))) {
        surface = NULL;
    }
    struct wlr_pointer_constraint_v1 *next = surface != NULL ?
        wlr_pointer_constraints_v1_constraint_for_surface(adapter->shell->constraints, surface,
            adapter->shell->seat) : NULL;
    if (adapter->constraint == next) {
        return;
    }
    clear_constraint(adapter);
    if (next == NULL) {
        return;
    }
    adapter->constraint = next;
    adapter->constraint_destroy.notify = handle_constraint_destroy;
    wl_signal_add(&next->events.destroy, &adapter->constraint_destroy);
    wlr_pointer_constraint_v1_send_activated(next);
}

static void spawn_command(struct hikaru_input_adapter *adapter, const struct hikaru_exec *command) {
    char *argv[HIKARU_MAX_ARGV + 1];
    if (command->argc < 1 || command->argc > HIKARU_MAX_ARGV) {
        fprintf(stderr, "Hikaru: configured command %s has no executable\n", command->name);
        return;
    }
    for (int index = 0; index < command->argc; ++index) {
        argv[index] = (char *)command->argv[index];
    }
    argv[command->argc] = NULL;
    const char *token = hikaru_shell_launch_token(adapter->shell);
    if (command->capture) {
        hikaru_process_launch_capture(adapter->processes, argv, token);
    } else {
        hikaru_process_launch_argv(adapter->processes, argv, token);
    }
}

static void spawn_configured(struct hikaru_input_adapter *adapter, int command_index) {
    if (adapter->config == NULL || command_index < 0 || command_index >= adapter->config->command_count) {
        fprintf(stderr, "Hikaru: unknown configured command\n");
        return;
    }
    spawn_command(adapter, &adapter->config->commands[command_index]);
}

void hikaru_input_launch_terminal(struct hikaru_input_adapter *adapter) {
    static const struct hikaru_exec fallback = { .name = "terminal", .argv = {"foot"}, .argc = 1 };
    if (adapter == NULL) {
        return;
    }
    spawn_command(adapter, adapter->config != NULL ? &adapter->config->terminal_command : &fallback);
}

static bool apply_action(struct hikaru_input_adapter *adapter, const struct hikaru_action *requested) {
    struct hikaru_action action = *requested;
    struct hikaru_change_set changes;
    if (action.type == HIKARU_ACTION_CLIPBOARD_TAKE || action.type == HIKARU_ACTION_CLIPBOARD_GIVE) {
        /* The program that Ctrl+C and Ctrl+V go to, also if that is a menu of
         * the desktop. */
        const struct wlr_seat_client *focused = adapter->shell->seat->keyboard_state.focused_client;
        action.target_id = focused != NULL ? hikaru_shell_client_id(adapter->shell, focused->client) : -1;
    }
    if (!hikaru_state_apply_action(adapter->shell->core, &action, &changes)) {
        return false;
    }
    hikaru_shell_reconcile(adapter->shell, &changes);
    if (changes.flags & HIKARU_CHANGE_STOP) wl_display_terminate(adapter->shell->display);
    if (changes.flags & HIKARU_CHANGE_TERMINAL) {
        hikaru_input_launch_terminal(adapter);
    }
    if (changes.flags & HIKARU_CHANGE_LOCKER) {
        if (adapter->shell->lock != NULL) {
            hikaru_lock_request(adapter->shell->lock, "by key");
        }
    }
    if (changes.flags & HIKARU_CHANGE_EXEC) {
        spawn_configured(adapter, changes.command_index);
    }
    if ((changes.flags & HIKARU_CHANGE_RELOAD) && adapter->on_reload != NULL) {
        adapter->on_reload(adapter->on_reload_data);
    }
    return true;
}

static bool resolve_binding(struct hikaru_input_adapter *adapter, uint32_t modifiers,
        xkb_keysym_t symbol, struct hikaru_action *action) {
    if (adapter->config != NULL &&
        hikaru_config_resolve_binding(adapter->config, modifiers, symbol, action)) {
        return true;
    }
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

static bool resolve_mode(struct hikaru_input_adapter *adapter, uint32_t modifiers,
        xkb_keysym_t symbol, struct hikaru_action *action) {
    const enum hikaru_input_mode mode = adapter->shell->core->mode;
    if (mode == HIKARU_MODE_NORMAL) {
        return false;
    }
    if (symbol == XKB_KEY_Escape) {
        *action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_NORMAL };
        return true;
    }
    const uint32_t relevant = modifiers & (WLR_MODIFIER_LOGO | WLR_MODIFIER_SHIFT | WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT);
    if (relevant != 0 && relevant != WLR_MODIFIER_SHIFT) {
        return false;
    }
    const char character = symbol_character(symbol);
    if (character == 0) {
        return false;
    }
    *action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE_SYMBOL, .target_id = (int)character };
    return true;
}

static void handle_key(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, key);
    const struct wlr_keyboard_key_event *event = data;
    if (event->keycode >= 768) {
        return;
    }
    if (!event->update_state) {
        /* The keyboard that held this key is gone. wlroots leaves the xkb
         * state of the group to us then: settle_modifiers. */
        xkb_state_update_key(adapter->keyboards->keyboard.xkb_state, event->keycode + 8,
            event->state == WL_KEYBOARD_KEY_STATE_PRESSED ? XKB_KEY_DOWN : XKB_KEY_UP);
    }
    notify_idle(adapter);
    const bool pressed = event->state == WL_KEYBOARD_KEY_STATE_PRESSED;
    if (!pressed && adapter->consumed_keys[event->keycode]) {
        adapter->consumed_keys[event->keycode] = false;
        hikaru_state_input_key(adapter->shell->core, event->keycode, false);
        return;
    }
    if (!pressed && !adapter->forwarded_keys[event->keycode]) {
        hikaru_state_input_key(adapter->shell->core, event->keycode, false);
        return;
    }
    struct wlr_keyboard *keyboard = &adapter->keyboards->keyboard;
    const xkb_keysym_t symbol = xkb_state_key_get_one_sym(keyboard->xkb_state, event->keycode + 8);
    const uint32_t modifiers = wlr_keyboard_get_modifiers(keyboard);
    /* Ctrl+Alt+F1..F12, which keymaps turn into these symbols, leaves for
     * another console: first of all, also while locked, and whatever a client
     * inhibits, an input method grabs, or the configuration binds. It is the
     * way out when the screen is stuck or the locker died. The other console
     * asks for its own login, and a locked session stays locked. */
    if (pressed && symbol >= XKB_KEY_XF86Switch_VT_1 && symbol <= XKB_KEY_XF86Switch_VT_12 &&
        adapter->on_switch_vt != NULL) {
        adapter->consumed_keys[event->keycode] = true;
        adapter->on_switch_vt(adapter->on_switch_vt_data, symbol - XKB_KEY_XF86Switch_VT_1 + 1);
        return;
    }
    struct hikaru_action action = {0};
    const bool locked = adapter->shell->core->lock != HIKARU_LOCK_NORMAL;
    if (pressed && adapter->shell->seat->drag == NULL && !locked &&
        hikaru_shell_im_keyboard_grab(adapter->shell) == NULL &&
        !hikaru_shell_shortcuts_inhibited(adapter->shell) &&
        (resolve_mode(adapter, modifiers, symbol, &action) ||
            resolve_binding(adapter, modifiers, symbol, &action))) {
        adapter->consumed_keys[event->keycode] = true;
        apply_action(adapter, &action);
        return;
    }
    hikaru_state_input_key(adapter->shell->core, event->keycode, pressed);
    struct wlr_input_method_keyboard_grab_v2 *grab = hikaru_shell_im_keyboard_grab(adapter->shell);
    if (grab != NULL && !locked) {
        adapter->forwarded_keys[event->keycode] = pressed;
        wlr_input_method_keyboard_grab_v2_send_key(grab, event->time_msec, event->keycode, event->state);
        return;
    }
    adapter->forwarded_keys[event->keycode] = pressed && adapter->shell->seat->keyboard_state.focused_surface != NULL;
    wlr_seat_keyboard_notify_key(adapter->shell->seat, event->time_msec, event->keycode, event->state);
}

static void handle_modifiers(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, modifiers);
    (void)data;
    struct wlr_input_method_keyboard_grab_v2 *grab = hikaru_shell_im_keyboard_grab(adapter->shell);
    if (grab != NULL && adapter->shell->core->lock == HIKARU_LOCK_NORMAL) {
        wlr_input_method_keyboard_grab_v2_send_modifiers(grab, &adapter->keyboards->keyboard.modifiers);
        return;
    }
    wlr_seat_keyboard_notify_modifiers(adapter->shell->seat, &adapter->keyboards->keyboard.modifiers);
}

static void handle_keyboard_leave(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, keyboard_leave);
    struct wl_array *keys = data;
    uint32_t *keycode;
    wl_array_for_each(keycode, keys) {
        if (*keycode >= 768) continue;
        xkb_state_update_key(adapter->keyboards->keyboard.xkb_state, *keycode + 8, XKB_KEY_UP);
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
        if (*keycode >= 768) continue;
        xkb_state_update_key(adapter->keyboards->keyboard.xkb_state, *keycode + 8, XKB_KEY_DOWN);
        hikaru_state_input_key(adapter->shell->core, *keycode, true);
    }
}

/* After a keyboard came or went, for the group's own state and for each of
 * its keyboards, whose next modifier the group copies together with what that
 * keyboard believes of the others. wlroots 0.20 keeps the group's list of
 * pressed keys right in that case, but not its xkb state: Ctrl and Alt, held
 * to leave for another console, would stay down after the return. A lock such
 * as Caps Lock is no held key; it stays, and a new keyboard learns of it. */
static void settle_modifiers(struct hikaru_input_adapter *adapter) {
    struct wlr_keyboard *group = &adapter->keyboards->keyboard;
    const xkb_mod_mask_t depressed = xkb_state_serialize_mods(group->xkb_state, XKB_STATE_MODS_DEPRESSED);
    const xkb_mod_mask_t latched = xkb_state_serialize_mods(group->xkb_state, XKB_STATE_MODS_LATCHED);
    const xkb_mod_mask_t locked = xkb_state_serialize_mods(group->xkb_state, XKB_STATE_MODS_LOCKED);
    const xkb_layout_index_t layout = xkb_state_serialize_layout(group->xkb_state, XKB_STATE_LAYOUT_EFFECTIVE);
    struct hikaru_input_binding *binding;
    wl_list_for_each(binding, &adapter->devices, link) {
        if (binding->device->type == WLR_INPUT_DEVICE_KEYBOARD) {
            wlr_keyboard_notify_modifiers(wlr_keyboard_from_input_device(binding->device),
                depressed, latched, locked, layout);
        }
    }
    wlr_keyboard_notify_modifiers(group, depressed, latched, locked, layout);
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

static struct wlr_surface *surface_at(struct hikaru_input_adapter *adapter,
        double lx, double ly, double *sx, double *sy) {
    struct wlr_scene_node *node = wlr_scene_node_at(&adapter->shell->outputs->scene->tree.node,
        lx, ly, sx, sy);
    if (node == NULL || node->type != WLR_SCENE_NODE_BUFFER) {
        return NULL;
    }
    struct wlr_scene_surface *scene_surface = wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(node));
    return scene_surface != NULL ? scene_surface->surface : NULL;
}

static void apply_confine(struct hikaru_input_adapter *adapter, double *lx, double *ly) {
    struct wlr_pointer_constraint_v1 *constraint = adapter->constraint;
    double sx;
    double sy;
    if (constraint == NULL || constraint->type != WLR_POINTER_CONSTRAINT_V1_CONFINED ||
        constraint->surface == NULL) {
        return;
    }
    sx = adapter->last_sx + (*lx - adapter->shell->core->input.pointer_x);
    sy = adapter->last_sy + (*ly - adapter->shell->core->input.pointer_y);
    if (pixman_region32_not_empty(&constraint->region)) {
        wlr_region_confine(&constraint->region, adapter->last_sx, adapter->last_sy, sx, sy, &sx, &sy);
    } else {
        const struct wlr_box box = {
            .width = constraint->surface->current.width,
            .height = constraint->surface->current.height
        };
        wlr_box_closest_point(&box, sx, sy, &sx, &sy);
    }
    *lx = adapter->shell->core->input.pointer_x + (sx - adapter->last_sx);
    *ly = adapter->shell->core->input.pointer_y + (sy - adapter->last_sy);
}

static void reconcile_pointer(struct hikaru_input_adapter *adapter, uint32_t time) {
    hikaru_state *core = adapter->shell->core;
    struct wlr_seat *seat = adapter->shell->seat;
    struct wlr_surface *surface = NULL;
    double surface_x = 0, surface_y = 0;
    hikaru_shell_place_drag_icon(adapter->shell);
    if (core->input.pointer_count > 0 || core->input.touch_count > 0) {
        if (core->focus.output_id >= 0) {
        wlr_cursor_warp_closest(adapter->cursor, NULL, core->input.pointer_x, core->input.pointer_y);
        surface = surface_at(adapter, core->input.pointer_x, core->input.pointer_y, &surface_x, &surface_y);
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
    }
    if (surface != NULL && hikaru_shell_pointer_withheld(adapter->shell, surface)) {
        surface = NULL;
    }
    if (core->lock != HIKARU_LOCK_NORMAL) {
        if (surface == NULL || adapter->shell->lock == NULL ||
            !hikaru_lock_owns_surface(adapter->shell->lock, surface)) {
            surface = hikaru_lock_focus_surface(adapter->shell->lock);
            surface_x = 0;
            surface_y = 0;
            if (surface != NULL) {
                struct surface_location location = { .surface = surface };
                wlr_scene_node_for_each_buffer(&adapter->shell->outputs->scene->tree.node, locate_surface, &location);
                if (location.found) {
                    surface_x = core->input.pointer_x - location.x;
                    surface_y = core->input.pointer_y - location.y;
                }
            }
        }
    }
    const bool layer_surface = surface != NULL && hikaru_shell_is_layer_surface(adapter->shell, surface);
    struct hikaru_action pointed = {
        .type = HIKARU_ACTION_POINTER_SURFACE, .target_id = hikaru_shell_surface_id(adapter->shell, surface)
    };
    if (core->lock == HIKARU_LOCK_NORMAL && layer_surface) {
        pointed.target_id = -1;
        apply_action(adapter, &pointed);
    } else if (core->lock == HIKARU_LOCK_NORMAL && !apply_action(adapter, &pointed)) {
        surface = NULL;
    }
    adapter->last_sx = surface_x;
    adapter->last_sy = surface_y;
    set_constraint(adapter, surface);
    if (surface == NULL) {
        wlr_seat_pointer_notify_clear_focus(seat);
        if (core->input.pointer_count > 0) wlr_cursor_set_xcursor(adapter->cursor, adapter->cursor_manager, "default");
        else wlr_cursor_unset_image(adapter->cursor);
    } else {
        wlr_seat_pointer_notify_enter(seat, surface, surface_x, surface_y);
        wlr_seat_pointer_notify_motion(seat, time, surface_x, surface_y);
    }
}

static bool pointer_interactive(const hikaru_state *core) {
    return core->mode == HIKARU_MODE_MOVE || core->mode == HIKARU_MODE_RESIZE;
}

static const char *edges_cursor_name(uint32_t edges, bool resize) {
    const bool left = (edges & HIKARU_EDGE_LEFT) != 0;
    const bool right = (edges & HIKARU_EDGE_RIGHT) != 0;
    const bool top = (edges & HIKARU_EDGE_TOP) != 0;
    const bool bottom = (edges & HIKARU_EDGE_BOTTOM) != 0;
    if (!resize) {
        return "fleur";
    }
    if (top && left) return "top_left_corner";
    if (top && right) return "top_right_corner";
    if (bottom && left) return "bottom_left_corner";
    if (bottom && right) return "bottom_right_corner";
    if (left || right) return "left_side";
    if (top || bottom) return "top_side";
    return "fleur";
}

static const char *grab_cursor_name(const hikaru_state *core) {
    return edges_cursor_name(core->input.resize_edges, core->mode == HIKARU_MODE_RESIZE);
}

static void position_grab_cursor(struct hikaru_input_adapter *adapter) {
    hikaru_state *core = adapter->shell->core;
    if (core->input.pointer_count > 0 || core->input.touch_count > 0) {
        wlr_cursor_warp_closest(adapter->cursor, NULL, core->input.pointer_x, core->input.pointer_y);
    }
    wlr_seat_pointer_notify_clear_focus(adapter->shell->seat);
    if (core->input.pointer_count > 0) {
        wlr_cursor_set_xcursor(adapter->cursor, adapter->cursor_manager, grab_cursor_name(core));
    }
}

static bool logo_drag_modifier(struct hikaru_input_adapter *adapter) {
    struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(adapter->shell->seat);
    uint32_t modifiers;
    if (keyboard == NULL) {
        return false;
    }
    modifiers = wlr_keyboard_get_modifiers(keyboard);
    modifiers &= WLR_MODIFIER_LOGO | WLR_MODIFIER_SHIFT | WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT;
    return (modifiers & WLR_MODIFIER_LOGO) != 0 &&
        (modifiers & (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT)) == 0;
}

static bool begin_pointer_drag(struct hikaru_input_adapter *adapter) {
    hikaru_state *core = adapter->shell->core;
    struct hikaru_surface_tree tree;
    int index;
    struct hikaru_action action;
    if (core->lock != HIKARU_LOCK_NORMAL || core->input.pointer_surface_id < 0 ||
        !hikaru_state_surface_tree(core, core->input.pointer_surface_id, &tree)) {
        return false;
    }
    index = hikaru_state_view_index_from_id(core, tree.view_id);
    if (index < 0 || !core->views[index].mapped || core->views[index].scratchpad_stashed ||
        core->views[index].arrangement == HIKARU_ARRANGE_FULLSCREEN) {
        return false;
    }
    action = (struct hikaru_action){ .type = HIKARU_ACTION_FOCUS_VIEW, .target_id = tree.view_id };
    if (!apply_action(adapter, &action)) {
        return false;
    }
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_MOVE };
    return apply_action(adapter, &action) && core->mode == HIKARU_MODE_MOVE;
}

static bool edge_resize_candidate(const hikaru_state *core, int *view_index, uint32_t *edges) {
    struct hikaru_surface_tree tree;
    struct hikaru_view_presentation presentation;
    const int margin = core->appearance.resize_edge_px;
    if (view_index != NULL) {
        *view_index = -1;
    }
    if (edges != NULL) {
        *edges = 0;
    }
    if (margin <= 0 || core->lock != HIKARU_LOCK_NORMAL || core->mode != HIKARU_MODE_NORMAL ||
        core->input.pointer_surface_id < 0 ||
        !hikaru_state_surface_tree(core, core->input.pointer_surface_id, &tree)) {
        return false;
    }
    const int index = hikaru_state_view_index_from_id(core, tree.view_id);
    if (index < 0) {
        return false;
    }
    const struct hikaru_view *view = &core->views[index];
    if (!view->mapped || view->scratchpad_stashed || view->surface_id != core->input.pointer_surface_id ||
        (view->arrangement != HIKARU_ARRANGE_FLOATING && view->arrangement != HIKARU_ARRANGE_MAXIMIZED) ||
        !hikaru_state_view_presentation(core, view->id, &presentation) || !presentation.visible) {
        return false;
    }
    const uint32_t found = hikaru_pointer_resize_edges(&presentation.geometry,
        core->input.pointer_x, core->input.pointer_y, margin);
    if (found == 0) {
        return false;
    }
    if (view_index != NULL) {
        *view_index = index;
    }
    if (edges != NULL) {
        *edges = found;
    }
    return true;
}

static bool begin_edge_resize(struct hikaru_input_adapter *adapter) {
    hikaru_state *core = adapter->shell->core;
    int index = -1;
    uint32_t edges = 0;
    struct hikaru_action action;
    if (!edge_resize_candidate(core, &index, &edges)) {
        return false;
    }
    action = (struct hikaru_action){ .type = HIKARU_ACTION_FOCUS_VIEW, .target_id = core->views[index].id };
    if (!apply_action(adapter, &action)) {
        return false;
    }
    action = (struct hikaru_action){
        .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_RESIZE, .edges = edges
    };
    return apply_action(adapter, &action) && core->mode == HIKARU_MODE_RESIZE;
}

static void hint_resize_cursor(struct hikaru_input_adapter *adapter) {
    uint32_t edges = 0;
    if (adapter->shell->seat->pointer_state.button_count > 0 ||
        adapter->shell->core->input.pointer_count <= 0 ||
        !edge_resize_candidate(adapter->shell->core, NULL, &edges)) {
        return;
    }
    wlr_cursor_set_xcursor(adapter->cursor, adapter->cursor_manager, edges_cursor_name(edges, true));
}

static void focus_follows_pointer(struct hikaru_input_adapter *adapter) {
    hikaru_state *core = adapter->shell->core;
    struct hikaru_surface_tree tree;
    struct hikaru_action action;
    if (!core->focus_follows_mouse || core->mode != HIKARU_MODE_NORMAL ||
        core->lock != HIKARU_LOCK_NORMAL ||
        adapter->shell->seat->pointer_state.button_count > 0 ||
        core->input.pointer_surface_id < 0 ||
        !hikaru_state_surface_tree(core, core->input.pointer_surface_id, &tree)) {
        return;
    }
    action = (struct hikaru_action){ .type = HIKARU_ACTION_POINTER_FOCUS, .target_id = tree.view_id };
    apply_action(adapter, &action);
}

static void handle_motion(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, motion);
    const struct wlr_pointer_motion_event *event = data;
    notify_idle(adapter);
    if (adapter->shell->relative_pointer != NULL) {
        wlr_relative_pointer_manager_v1_send_relative_motion(adapter->shell->relative_pointer,
            adapter->shell->seat, (uint64_t)event->time_msec * 1000,
            event->delta_x, event->delta_y, event->unaccel_dx, event->unaccel_dy);
    }
    if (adapter->constraint != NULL && adapter->constraint->type == WLR_POINTER_CONSTRAINT_V1_LOCKED) {
        return;
    }
    struct hikaru_action action = { .type = HIKARU_ACTION_POINTER_MOVE,
        .x = adapter->shell->core->input.pointer_x + event->delta_x,
        .y = adapter->shell->core->input.pointer_y + event->delta_y };
    apply_confine(adapter, &action.x, &action.y);
    if (!apply_action(adapter, &action)) {
        return;
    }
    if (pointer_interactive(adapter->shell->core)) {
        position_grab_cursor(adapter);
        return;
    }
    reconcile_pointer(adapter, event->time_msec);
    focus_follows_pointer(adapter);
    hint_resize_cursor(adapter);
}

static void handle_absolute(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, absolute);
    const struct wlr_pointer_motion_absolute_event *event = data;
    if (!isfinite(event->x) || !isfinite(event->y)) return;
    notify_idle(adapter);
    struct hikaru_action action = { .type = HIKARU_ACTION_POINTER_MOVE };
    wlr_cursor_absolute_to_layout_coords(adapter->cursor, &event->pointer->base,
        event->x, event->y, &action.x, &action.y);
    apply_confine(adapter, &action.x, &action.y);
    if (!apply_action(adapter, &action)) {
        return;
    }
    if (pointer_interactive(adapter->shell->core)) {
        position_grab_cursor(adapter);
        return;
    }
    reconcile_pointer(adapter, event->time_msec);
    focus_follows_pointer(adapter);
    hint_resize_cursor(adapter);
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
            deliver = track_button(binding, event->button,
                event->state == WL_POINTER_BUTTON_STATE_PRESSED);
            break;
        }
    }
    if (!deliver) return;
    notify_idle(adapter);
    const enum hikaru_input_mode mode = adapter->shell->core->mode;
    if (mode == HIKARU_MODE_MOVE || mode == HIKARU_MODE_RESIZE) {
        if (event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
            const struct hikaru_action action = { .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_NORMAL };
            adapter->shell->pointer_pressed = false;
            apply_action(adapter, &action);
            reconcile_pointer(adapter, event->time_msec);
        }
        return;
    }
    if (event->state == WL_POINTER_BUTTON_STATE_PRESSED && event->button == BTN_LEFT &&
        logo_drag_modifier(adapter) && begin_pointer_drag(adapter)) {
        position_grab_cursor(adapter);
        return;
    }
    if (event->state == WL_POINTER_BUTTON_STATE_PRESSED && event->button == BTN_LEFT &&
        begin_edge_resize(adapter)) {
        position_grab_cursor(adapter);
        return;
    }
    /* What is under a still pointer may have changed since it last moved: a
     * window closed and its neighbor grew. */
    if (event->state == WL_POINTER_BUTTON_STATE_PRESSED &&
        adapter->shell->seat->pointer_state.button_count == 0) {
        reconcile_pointer(adapter, event->time_msec);
    }
    if (adapter->shell->core->lock != HIKARU_LOCK_NORMAL) {
        wlr_seat_pointer_notify_button(adapter->shell->seat, event->time_msec, event->button, event->state);
        if (event->state == WL_POINTER_BUTTON_STATE_RELEASED) reconcile_pointer(adapter, event->time_msec);
        return;
    }
    if (event->state == WL_POINTER_BUTTON_STATE_PRESSED && !wlr_seat_pointer_has_grab(adapter->shell->seat)) {
        struct wlr_surface *under = adapter->shell->seat->pointer_state.focused_surface;
        if (hikaru_shell_is_layer_surface(adapter->shell, under)) {
            if (hikaru_shell_layer_wants_keyboard(adapter->shell, under) &&
                hikaru_shell_layer_keyboard(adapter->shell) == NULL) {
                hikaru_shell_enter_keyboard(adapter->shell, under);
            }
        } else {
            struct hikaru_surface_tree tree;
            if (hikaru_state_surface_tree(adapter->shell->core, adapter->shell->core->input.pointer_surface_id, &tree)) {
                const struct hikaru_action action = { .type = HIKARU_ACTION_FOCUS_VIEW, .target_id = tree.view_id };
                apply_action(adapter, &action);
            }
        }
    }
    /* A focus change in wlroots 0.20 clears pointer button state without a
     * release. The client that received the press still needs that release. */
    const uint32_t serial = wlr_seat_pointer_notify_button(adapter->shell->seat, event->time_msec,
        event->button, event->state);
    if (event->state == WL_POINTER_BUTTON_STATE_PRESSED && serial != 0) {
        adapter->shell->pointer_press_serial = serial;
        adapter->shell->pointer_pressed = true;
    } else if (event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
        adapter->shell->pointer_pressed = false;
    }
    if (serial == 0 && event->state == WL_POINTER_BUTTON_STATE_RELEASED &&
        adapter->shell->seat->pointer_state.focused_client != NULL) {
        bool tracked = false;
        const struct wlr_seat_pointer_state *pointer = &adapter->shell->seat->pointer_state;
        for (size_t index = 0; index < pointer->button_count; ++index) {
            if (pointer->buttons[index].button == event->button) {
                tracked = true;
                break;
            }
        }
        if (!tracked && adapter->shell->seat->drag == NULL) {
            wlr_seat_pointer_send_button(adapter->shell->seat, event->time_msec, event->button, event->state);
        }
    }
    if (event->state == WL_POINTER_BUTTON_STATE_RELEASED) reconcile_pointer(adapter, event->time_msec);
}

static void handle_axis(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, axis);
    const struct wlr_pointer_axis_event *event = data;
    if (!isfinite(event->delta)) return;
    notify_idle(adapter);
    if (pointer_interactive(adapter->shell->core)) {
        return;
    }
    double delta = event->delta;
    int32_t discrete = event->delta_discrete;
    if (adapter->config != NULL && wlr_input_device_is_libinput(&event->pointer->base)) {
        struct libinput_device *libinput_device = wlr_libinput_get_device_handle(&event->pointer->base);
        if (libinput_device != NULL) {
            struct hikaru_input_settings settings;
            hikaru_config_input_effective(adapter->config,
                libinput_device_get_name(libinput_device), &settings);
            if (settings.has_scroll_factor) {
                delta *= settings.scroll_factor;
                if (discrete != 0) {
                    const double scaled = (double)discrete * settings.scroll_factor;
                    if (scaled > 0.0 && scaled < 1.0) discrete = 1;
                    else if (scaled < 0.0 && scaled > -1.0) discrete = -1;
                    else discrete = (int32_t)scaled;
                }
            }
        }
    }
    wlr_seat_pointer_notify_axis(adapter->shell->seat, event->time_msec, event->orientation,
        delta, discrete, event->source, event->relative_direction);
}

static void handle_frame(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, frame);
    (void)data;
    wlr_seat_pointer_notify_frame(adapter->shell->seat);
}

static bool gesture_forward_ok(const struct hikaru_input_adapter *adapter) {
    return adapter->shell->gestures != NULL && adapter->shell->core->lock == HIKARU_LOCK_NORMAL;
}

static bool gesture_capture(struct hikaru_input_adapter *adapter, int fingers, enum hikaru_gesture_kind kind) {
    const hikaru_state *core = adapter->shell->core;
    if (core->lock != HIKARU_LOCK_NORMAL || core->mode == HIKARU_MODE_MOVE || core->mode == HIKARU_MODE_RESIZE) {
        return false;
    }
    return hikaru_config_gesture_binds(adapter->config, fingers, kind);
}

static void gesture_begin(struct hikaru_input_adapter *adapter, int fingers, enum hikaru_gesture_kind kind) {
    adapter->gesture_active = true;
    adapter->gesture_fingers = fingers;
    adapter->gesture_kind = kind;
    adapter->gesture_dx = 0;
    adapter->gesture_dy = 0;
    adapter->gesture_scale = 1;
}

static void gesture_finish(struct hikaru_input_adapter *adapter, bool cancelled) {
    const enum hikaru_gesture_kind kind = adapter->gesture_kind;
    const int fingers = adapter->gesture_fingers;
    enum hikaru_gesture_direction direction = HIKARU_GESTURE_NONE;
    struct hikaru_action action;
    adapter->gesture_active = false;
    if (cancelled) {
        return;
    }
    if (kind == HIKARU_GESTURE_SWIPE) {
        direction = hikaru_gesture_direction(adapter->gesture_dx, adapter->gesture_dy);
    } else if (kind == HIKARU_GESTURE_PINCH) {
        if (adapter->gesture_scale >= 1.15) {
            direction = HIKARU_GESTURE_OUT;
        } else if (adapter->gesture_scale <= 0.85) {
            direction = HIKARU_GESTURE_IN;
        }
    }
    if (kind != HIKARU_GESTURE_HOLD && direction == HIKARU_GESTURE_NONE) {
        return;
    }
    if (hikaru_config_resolve_gesture(adapter->config, fingers, kind, direction, &action)) {
        apply_action(adapter, &action);
    }
}

static void handle_swipe_begin(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, swipe_begin);
    const struct wlr_pointer_swipe_begin_event *event = data;
    if (gesture_capture(adapter, event->fingers, HIKARU_GESTURE_SWIPE)) {
        notify_idle(adapter);
        gesture_begin(adapter, event->fingers, HIKARU_GESTURE_SWIPE);
        return;
    }
    if (!gesture_forward_ok(adapter)) {
        return;
    }
    notify_idle(adapter);
    wlr_pointer_gestures_v1_send_swipe_begin(adapter->shell->gestures, adapter->shell->seat,
        event->time_msec, event->fingers);
}

static void handle_swipe_update(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, swipe_update);
    const struct wlr_pointer_swipe_update_event *event = data;
    if (adapter->gesture_active && adapter->gesture_kind == HIKARU_GESTURE_SWIPE) {
        adapter->gesture_dx += event->dx;
        adapter->gesture_dy += event->dy;
        return;
    }
    if (!gesture_forward_ok(adapter)) {
        return;
    }
    wlr_pointer_gestures_v1_send_swipe_update(adapter->shell->gestures, adapter->shell->seat,
        event->time_msec, event->dx, event->dy);
}

static void handle_swipe_end(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, swipe_end);
    const struct wlr_pointer_swipe_end_event *event = data;
    if (adapter->gesture_active && adapter->gesture_kind == HIKARU_GESTURE_SWIPE) {
        gesture_finish(adapter, event->cancelled);
        return;
    }
    if (!gesture_forward_ok(adapter)) {
        return;
    }
    wlr_pointer_gestures_v1_send_swipe_end(adapter->shell->gestures, adapter->shell->seat,
        event->time_msec, event->cancelled);
}

static void handle_pinch_begin(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, pinch_begin);
    const struct wlr_pointer_pinch_begin_event *event = data;
    if (gesture_capture(adapter, event->fingers, HIKARU_GESTURE_PINCH)) {
        notify_idle(adapter);
        gesture_begin(adapter, event->fingers, HIKARU_GESTURE_PINCH);
        return;
    }
    if (!gesture_forward_ok(adapter)) {
        return;
    }
    notify_idle(adapter);
    wlr_pointer_gestures_v1_send_pinch_begin(adapter->shell->gestures, adapter->shell->seat,
        event->time_msec, event->fingers);
}

static void handle_pinch_update(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, pinch_update);
    const struct wlr_pointer_pinch_update_event *event = data;
    if (adapter->gesture_active && adapter->gesture_kind == HIKARU_GESTURE_PINCH) {
        adapter->gesture_scale = event->scale;
        return;
    }
    if (!gesture_forward_ok(adapter)) {
        return;
    }
    wlr_pointer_gestures_v1_send_pinch_update(adapter->shell->gestures, adapter->shell->seat,
        event->time_msec, event->dx, event->dy, event->scale, event->rotation);
}

static void handle_pinch_end(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, pinch_end);
    const struct wlr_pointer_pinch_end_event *event = data;
    if (adapter->gesture_active && adapter->gesture_kind == HIKARU_GESTURE_PINCH) {
        gesture_finish(adapter, event->cancelled);
        return;
    }
    if (!gesture_forward_ok(adapter)) {
        return;
    }
    wlr_pointer_gestures_v1_send_pinch_end(adapter->shell->gestures, adapter->shell->seat,
        event->time_msec, event->cancelled);
}

static void handle_hold_begin(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, hold_begin);
    const struct wlr_pointer_hold_begin_event *event = data;
    if (gesture_capture(adapter, event->fingers, HIKARU_GESTURE_HOLD)) {
        notify_idle(adapter);
        gesture_begin(adapter, event->fingers, HIKARU_GESTURE_HOLD);
        return;
    }
    if (!gesture_forward_ok(adapter)) {
        return;
    }
    notify_idle(adapter);
    wlr_pointer_gestures_v1_send_hold_begin(adapter->shell->gestures, adapter->shell->seat,
        event->time_msec, event->fingers);
}

static void handle_hold_end(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, hold_end);
    const struct wlr_pointer_hold_end_event *event = data;
    if (adapter->gesture_active && adapter->gesture_kind == HIKARU_GESTURE_HOLD) {
        gesture_finish(adapter, event->cancelled);
        return;
    }
    if (!gesture_forward_ok(adapter)) {
        return;
    }
    wlr_pointer_gestures_v1_send_hold_end(adapter->shell->gestures, adapter->shell->seat,
        event->time_msec, event->cancelled);
}

static void touch_to_layout(struct hikaru_input_adapter *adapter, struct wlr_input_device *device,
        double x, double y, double *lx, double *ly) {
    wlr_cursor_absolute_to_layout_coords(adapter->cursor, device, x, y, lx, ly);
}

static void handle_touch_down(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, touch_down);
    const struct wlr_touch_down_event *event = data;
    double lx = 0, ly = 0, sx = 0, sy = 0;
    struct wlr_surface *surface;
    notify_idle(adapter);
    touch_to_layout(adapter, &event->touch->base, event->x, event->y, &lx, &ly);
    if (!adapter->touch_pointer_valid) {
        struct hikaru_action action = { .type = HIKARU_ACTION_POINTER_MOVE, .x = lx, .y = ly };
        adapter->touch_pointer_id = event->touch_id;
        adapter->touch_pointer_valid = true;
        if (apply_action(adapter, &action)) {
            reconcile_pointer(adapter, event->time_msec);
        }
    }
    surface = surface_at(adapter, lx, ly, &sx, &sy);
    if (adapter->shell->core->lock != HIKARU_LOCK_NORMAL &&
        (surface == NULL || adapter->shell->lock == NULL ||
            !hikaru_lock_owns_surface(adapter->shell->lock, surface))) {
        surface = hikaru_lock_focus_surface(adapter->shell->lock);
        sx = 0;
        sy = 0;
    }
    if (surface != NULL) {
        wlr_seat_touch_notify_down(adapter->shell->seat, surface, event->time_msec,
            event->touch_id, sx, sy);
    }
}

static void handle_touch_up(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, touch_up);
    const struct wlr_touch_up_event *event = data;
    notify_idle(adapter);
    wlr_seat_touch_notify_up(adapter->shell->seat, event->time_msec, event->touch_id);
    if (adapter->touch_pointer_valid && adapter->touch_pointer_id == event->touch_id) {
        adapter->touch_pointer_valid = false;
    }
}

static void handle_touch_motion(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, touch_motion);
    const struct wlr_touch_motion_event *event = data;
    double lx = 0, ly = 0, sx = 0, sy = 0;
    notify_idle(adapter);
    touch_to_layout(adapter, &event->touch->base, event->x, event->y, &lx, &ly);
    if (adapter->touch_pointer_valid && adapter->touch_pointer_id == event->touch_id) {
        struct hikaru_action action = { .type = HIKARU_ACTION_POINTER_MOVE, .x = lx, .y = ly };
        if (apply_action(adapter, &action)) {
            reconcile_pointer(adapter, event->time_msec);
        }
    }
    surface_at(adapter, lx, ly, &sx, &sy);
    wlr_seat_touch_notify_motion(adapter->shell->seat, event->time_msec, event->touch_id, sx, sy);
}

static void handle_touch_cancel(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, touch_cancel);
    const struct wlr_touch_cancel_event *event = data;
    struct wlr_touch_point *point = wlr_seat_touch_get_point(adapter->shell->seat, event->touch_id);
    if (point != NULL && point->client != NULL) {
        wlr_seat_touch_notify_cancel(adapter->shell->seat, point->client);
    }
    if (adapter->touch_pointer_valid && adapter->touch_pointer_id == event->touch_id) {
        adapter->touch_pointer_valid = false;
    }
}

static void handle_touch_frame(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, touch_frame);
    (void)data;
    wlr_seat_touch_notify_frame(adapter->shell->seat);
}

static void forget_jail_cursor(struct hikaru_input_adapter *adapter) {
    if (adapter->jail_cursor != NULL) {
        reset_listener(&adapter->jail_cursor_commit);
        reset_listener(&adapter->jail_cursor_destroy);
        adapter->jail_cursor = NULL;
    }
}

/* A cursor is drawn over everything and without a frame. One from a jail is
 * small and at the pointer: a large one, or one with its hotspot far away,
 * could put a picture anywhere on the screen. */
static bool jail_cursor_is_one(const struct hikaru_input_adapter *adapter) {
    const struct wlr_surface_state *state = &adapter->jail_cursor->current;
    return state->width <= HIKARU_JAIL_CURSOR_MAX && state->height <= HIKARU_JAIL_CURSOR_MAX &&
        adapter->jail_hotspot_x >= 0 && adapter->jail_hotspot_x <= HIKARU_JAIL_CURSOR_MAX &&
        adapter->jail_hotspot_y >= 0 && adapter->jail_hotspot_y <= HIKARU_JAIL_CURSOR_MAX;
}

static void handle_jail_cursor_commit(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, jail_cursor_commit);
    (void)data;
    adapter->jail_hotspot_x -= adapter->jail_cursor->current.dx;
    adapter->jail_hotspot_y -= adapter->jail_cursor->current.dy;
    if (!jail_cursor_is_one(adapter)) {
        forget_jail_cursor(adapter);
        wlr_cursor_set_xcursor(adapter->cursor, adapter->cursor_manager, "default");
    }
}

static void handle_jail_cursor_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, jail_cursor_destroy);
    (void)data;
    forget_jail_cursor(adapter);
}

static void handle_cursor_request(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, request_cursor);
    const struct wlr_seat_pointer_request_set_cursor_event *event = data;
    if (pointer_interactive(adapter->shell->core)) {
        return;
    }
    if (event->seat_client != adapter->shell->seat->pointer_state.focused_client ||
        !wlr_seat_client_validate_event_serial(event->seat_client, event->serial)) {
        return;
    }
    forget_jail_cursor(adapter);
    if (event->surface != NULL && hikaru_shell_client_jail(adapter->shell, event->seat_client->client) != NULL) {
        adapter->jail_cursor = event->surface;
        adapter->jail_hotspot_x = event->hotspot_x;
        adapter->jail_hotspot_y = event->hotspot_y;
        wl_signal_add(&event->surface->events.commit, &adapter->jail_cursor_commit);
        wl_signal_add(&event->surface->events.destroy, &adapter->jail_cursor_destroy);
        if (!jail_cursor_is_one(adapter)) {
            forget_jail_cursor(adapter);
            wlr_cursor_set_xcursor(adapter->cursor, adapter->cursor_manager, "default");
            return;
        }
    }
    wlr_cursor_set_surface(adapter->cursor, event->surface, event->hotspot_x, event->hotspot_y);
}

static void handle_cursor_shape(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, cursor_shape);
    const struct wlr_cursor_shape_manager_v1_request_set_shape_event *event = data;
    if (pointer_interactive(adapter->shell->core)) {
        return;
    }
    if (event->seat_client == adapter->shell->seat->pointer_state.focused_client &&
        wlr_seat_client_validate_event_serial(event->seat_client, event->serial)) {
        wlr_cursor_set_xcursor(adapter->cursor, adapter->cursor_manager, wlr_cursor_shape_v1_name(event->shape));
    }
}

static void handle_shell_changed(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, shell_changed);
    (void)data;
    const bool locked = adapter->shell->core->lock != HIKARU_LOCK_NORMAL;
    if (adapter->cursor_locked != locked) {
        /* Retire client-provided cursor content before the protected frame. */
        wlr_cursor_unset_image(adapter->cursor);
        adapter->cursor_locked = locked;
    }
    if (pointer_interactive(adapter->shell->core)) {
        position_grab_cursor(adapter);
        return;
    }
    for (int index = 0; index < adapter->shell->core->output_count; ++index) {
        const float scale = adapter->shell->core->outputs[index].scale;
        if (scale > 0) wlr_xcursor_manager_load(adapter->cursor_manager, scale);
    }
    if (adapter->shell->seat->keyboard_state.focused_surface != NULL) {
        for (size_t index = 0; index < adapter->shell->core->input.pressed_key_count; ++index) {
            const uint32_t keycode = adapter->shell->core->input.pressed_keys[index];
            if (keycode < 768) adapter->forwarded_keys[keycode] = true;
        }
    }
    reconcile_pointer(adapter, event_time());
    wlr_seat_pointer_notify_frame(adapter->shell->seat);
}

/* A program shows its cursor when the pointer comes to its window. So the
 * pointer leaves the window and comes back, unless a button is held there:
 * then the normal cursor has to do until it moves on. */
void hikaru_input_redraw_cursor(struct hikaru_input_adapter *adapter) {
    struct wlr_seat *seat = adapter->shell->seat;
    forget_jail_cursor(adapter);
    wlr_cursor_unset_image(adapter->cursor);
    if (pointer_interactive(adapter->shell->core)) {
        position_grab_cursor(adapter);
        return;
    }
    if (adapter->shell->core->input.pointer_count > 0) {
        wlr_cursor_set_xcursor(adapter->cursor, adapter->cursor_manager, "default");
    }
    if (seat->pointer_state.button_count == 0) {
        wlr_seat_pointer_notify_clear_focus(seat);
        reconcile_pointer(adapter, event_time());
        wlr_seat_pointer_notify_frame(seat);
    }
}

static uint32_t present_capabilities(const struct hikaru_input_adapter *adapter) {
    uint32_t capabilities = 0;
    struct hikaru_input_binding *binding;
    wl_list_for_each(binding, &adapter->devices, link) {
        switch (binding->device->type) {
        case WLR_INPUT_DEVICE_KEYBOARD: capabilities |= WL_SEAT_CAPABILITY_KEYBOARD; break;
        case WLR_INPUT_DEVICE_POINTER:
        case WLR_INPUT_DEVICE_TABLET: capabilities |= WL_SEAT_CAPABILITY_POINTER; break;
        case WLR_INPUT_DEVICE_TOUCH: capabilities |= WL_SEAT_CAPABILITY_TOUCH; break;
        default: break;
        }
    }
    return capabilities;
}

static int withdraw_capabilities(void *data) {
    struct hikaru_input_adapter *adapter = data;
    /* Did they go with the seat, they come back with it. */
    if (adapter->withdraw_switches == adapter->shell->outputs->session_switches) {
        wlr_seat_set_capabilities(adapter->shell->seat, present_capabilities(adapter));
    }
    return 0;
}

/* Offers clients a new kind of device at once, and takes back one that is gone
 * a moment later, unless the seat went or came meanwhile. A client that loses
 * its keyboard and is given another has to ask for it, and the keys until
 * then are nobody's. With the seat that would be the first key after every
 * return from another console or from suspend, on the lock screen the first
 * letter of the password: wlroots 0.20 reads libinput's queue only when a
 * device wakes it, so the devices that went, those that came, and that key
 * arrive together. On Linux the devices go just before Hikaru hears that the
 * seat does, hence the moment. */
static void offer_capabilities(struct hikaru_input_adapter *adapter) {
    struct wlr_seat *seat = adapter->shell->seat;
    const uint32_t present = present_capabilities(adapter);
    if (adapter->withdraw_timer == NULL) {
        wlr_seat_set_capabilities(seat, present);
        return;
    }
    const struct wlr_session *session = adapter->shell->outputs->session;
    const bool withdraw = (seat->capabilities & ~present) != 0 && (session == NULL || session->active);
    adapter->withdraw_switches = adapter->shell->outputs->session_switches;
    wl_event_source_timer_update(adapter->withdraw_timer, withdraw ? 250 : 0);
    wlr_seat_set_capabilities(seat, seat->capabilities | present);
}

static void update_capabilities(struct hikaru_input_adapter *adapter) {
    int keyboards = 0, pointers = 0, touches = 0;
    struct hikaru_input_binding *binding;
    wl_list_for_each(binding, &adapter->devices, link) {
        if (binding->device->type == WLR_INPUT_DEVICE_KEYBOARD) ++keyboards;
        else if (binding->device->type == WLR_INPUT_DEVICE_POINTER ||
            binding->device->type == WLR_INPUT_DEVICE_TABLET) ++pointers;
        else if (binding->device->type == WLR_INPUT_DEVICE_TOUCH) ++touches;
    }
    hikaru_state_input_devices(adapter->shell->core, keyboards, pointers);
    hikaru_state_input_touches(adapter->shell->core, touches);
    wlr_seat_set_keyboard(adapter->shell->seat, &adapter->keyboards->keyboard);
    offer_capabilities(adapter);
    fprintf(stderr, "Hikaru: seat devices keyboards=%d pointers=%d touches=%d\n",
        keyboards, pointers, touches);
    reconcile_pointer(adapter, event_time());
}

static void release_device(struct hikaru_input_binding *binding) {
    struct hikaru_input_adapter *adapter = binding->adapter;
    if (binding->device->type == WLR_INPUT_DEVICE_KEYBOARD) {
        struct wlr_keyboard *keyboard = wlr_keyboard_from_input_device(binding->device);
        if (keyboard->group == adapter->keyboards) wlr_keyboard_group_remove_keyboard(adapter->keyboards, keyboard);
    } else if (binding->device->type == WLR_INPUT_DEVICE_POINTER) {
        while (binding->button_count > 0) {
            const uint32_t button = binding->buttons[0];
            if (track_button(binding, button, false)) {
                wlr_seat_pointer_notify_button(adapter->shell->seat, event_time(), button,
                    WL_POINTER_BUTTON_STATE_RELEASED);
            }
        }
        wlr_seat_pointer_notify_frame(adapter->shell->seat);
        wlr_cursor_detach_input_device(adapter->cursor, binding->device);
    } else {
        wlr_cursor_detach_input_device(adapter->cursor, binding->device);
    }
    const bool keyboard = binding->device->type == WLR_INPUT_DEVICE_KEYBOARD;
    wl_list_remove(&binding->destroy.link);
    wl_list_remove(&binding->link);
    free(binding);
    if (keyboard) settle_modifiers(adapter);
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
    const bool pointer = device->type == WLR_INPUT_DEVICE_POINTER;
    const bool touch = device->type == WLR_INPUT_DEVICE_TOUCH;
    const bool tablet = device->type == WLR_INPUT_DEVICE_TABLET;
    const bool pad = device->type == WLR_INPUT_DEVICE_TABLET_PAD;
    if (!keyboard && !pointer && !touch && !tablet && !pad) return;
    if ((tablet || pad) && adapter->shell->tablet_manager != NULL) {
        if (tablet) {
            wlr_tablet_create(adapter->shell->tablet_manager, adapter->shell->seat, device);
        } else {
            wlr_tablet_pad_create(adapter->shell->tablet_manager, adapter->shell->seat, device);
        }
    }
    if (pad) {
        return;
    }
    const struct hikaru_input_state *input = &adapter->shell->core->input;
    if ((keyboard && input->keyboard_count >= 64) ||
        ((pointer || tablet) && input->pointer_count >= 64) ||
        (touch && input->touch_count >= 64)) {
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
        wlr_keyboard_set_repeat_info(keyboard_device,
            adapter->config != NULL ? adapter->config->repeat_rate : 30,
            adapter->config != NULL ? adapter->config->repeat_delay : 500);
    } else {
        wlr_cursor_attach_input_device(adapter->cursor, device);
        apply_touchpad(adapter, device);
    }
    binding->destroy.notify = handle_device_destroy;
    wl_signal_add(&device->events.destroy, &binding->destroy);
    wl_list_insert(adapter->devices.prev, &binding->link);
    if (keyboard) settle_modifiers(adapter);
    update_capabilities(adapter);
}

static void handle_backend_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_input_adapter *adapter = wl_container_of(listener, adapter, backend_destroy);
    (void)data;
    reset_listener(&adapter->new_input);
    reset_listener(&adapter->backend_destroy);
}

static struct wlr_output *output_named(struct hikaru_input_adapter *adapter, const char *name) {
    struct hikaru_output_binding *binding;
    if (adapter->shell == NULL || adapter->shell->outputs == NULL || name == NULL || name[0] == '\0') {
        return NULL;
    }
    wl_list_for_each(binding, &adapter->shell->outputs->outputs, link) {
        const int index = hikaru_state_output_index_from_id(adapter->shell->core, binding->output_id);
        if (index >= 0 && strcmp(adapter->shell->core->outputs[index].name, name) == 0) {
            return binding->output;
        }
    }
    return NULL;
}

static void apply_touchpad(struct hikaru_input_adapter *adapter, struct wlr_input_device *device) {
    struct libinput_device *libinput_device;
    if (adapter == NULL || adapter->config == NULL || device == NULL ||
        !wlr_input_device_is_libinput(device)) {
        return;
    }
    libinput_device = wlr_libinput_get_device_handle(device);
    if (libinput_device == NULL) {
        return;
    }
    struct hikaru_input_settings settings;
    hikaru_config_input_effective(adapter->config, libinput_device_get_name(libinput_device), &settings);
    if (libinput_device_config_accel_is_available(libinput_device)) {
        if (settings.has_pointer_accel) {
            libinput_device_config_accel_set_speed(libinput_device, settings.pointer_accel);
        }
        if (settings.pointer_accel_profile == HIKARU_POINTER_ACCEL_ADAPTIVE ||
            settings.pointer_accel_profile == HIKARU_POINTER_ACCEL_FLAT) {
            const enum libinput_config_accel_profile profile =
                settings.pointer_accel_profile == HIKARU_POINTER_ACCEL_FLAT ?
                LIBINPUT_CONFIG_ACCEL_PROFILE_FLAT : LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE;
            if ((libinput_device_config_accel_get_profiles(libinput_device) & profile) != 0) {
                libinput_device_config_accel_set_profile(libinput_device, profile);
            }
        }
    }
    if (settings.has_left_handed && libinput_device_config_left_handed_is_available(libinput_device)) {
        libinput_device_config_left_handed_set(libinput_device, settings.left_handed ? 1 : 0);
    }
    if (settings.send_events != HIKARU_SEND_EVENTS_DEFAULT) {
        const uint32_t mode = settings.send_events == HIKARU_SEND_EVENTS_DISABLED ?
            LIBINPUT_CONFIG_SEND_EVENTS_DISABLED : LIBINPUT_CONFIG_SEND_EVENTS_ENABLED;
        if ((libinput_device_config_send_events_get_modes(libinput_device) & mode) != 0) {
            libinput_device_config_send_events_set_mode(libinput_device, mode);
        }
    }
    if (settings.has_calibration && libinput_device_config_calibration_has_matrix(libinput_device)) {
        float matrix[6];
        for (int index = 0; index < 6; ++index) {
            matrix[index] = (float)settings.calibration[index];
        }
        libinput_device_config_calibration_set_matrix(libinput_device, matrix);
    }
    if (settings.has_map_output && adapter->cursor != NULL) {
        if (settings.map_output[0] == '\0') {
            wlr_cursor_map_input_to_output(adapter->cursor, device, NULL);
        } else {
            struct wlr_output *mapped = output_named(adapter, settings.map_output);
            if (mapped == NULL) {
                fprintf(stderr, "Hikaru: input map-to-output %s is not connected\n", settings.map_output);
            } else {
                wlr_cursor_map_input_to_output(adapter->cursor, device, mapped);
            }
        }
    }
    /* Mice report no tap fingers. Leave their tap, click, and drag-lock settings alone. */
    if (libinput_device_config_tap_get_finger_count(libinput_device) <= 0) {
        return;
    }
    libinput_device_config_tap_set_enabled(libinput_device, settings.tap_to_click ?
        LIBINPUT_CONFIG_TAP_ENABLED : LIBINPUT_CONFIG_TAP_DISABLED);
    if (libinput_device_config_scroll_has_natural_scroll(libinput_device)) {
        libinput_device_config_scroll_set_natural_scroll_enabled(libinput_device,
            settings.natural_scroll ? 1 : 0);
    }
    if (libinput_device_config_dwt_is_available(libinput_device)) {
        libinput_device_config_dwt_set_enabled(libinput_device, settings.disable_while_typing ?
            LIBINPUT_CONFIG_DWT_ENABLED : LIBINPUT_CONFIG_DWT_DISABLED);
    }
    if (libinput_device_config_middle_emulation_is_available(libinput_device)) {
        libinput_device_config_middle_emulation_set_enabled(libinput_device,
            settings.middle_emulation ? LIBINPUT_CONFIG_MIDDLE_EMULATION_ENABLED :
            LIBINPUT_CONFIG_MIDDLE_EMULATION_DISABLED);
    }
    if (settings.click_method != HIKARU_CLICK_DEFAULT) {
        enum libinput_config_click_method method = LIBINPUT_CONFIG_CLICK_METHOD_NONE;
        if (settings.click_method == HIKARU_CLICK_BUTTON_AREAS) {
            method = LIBINPUT_CONFIG_CLICK_METHOD_BUTTON_AREAS;
        } else if (settings.click_method == HIKARU_CLICK_CLICKFINGER) {
            method = LIBINPUT_CONFIG_CLICK_METHOD_CLICKFINGER;
        }
        if ((libinput_device_config_click_get_methods(libinput_device) & (uint32_t)method) != 0) {
            libinput_device_config_click_set_method(libinput_device, method);
        }
    }
    if (settings.has_drag_lock) {
        libinput_device_config_tap_set_drag_lock_enabled(libinput_device, settings.drag_lock ?
            LIBINPUT_CONFIG_DRAG_LOCK_ENABLED : LIBINPUT_CONFIG_DRAG_LOCK_DISABLED);
    }
}

void hikaru_input_apply_pointer(struct hikaru_input_adapter *adapter) {
    struct hikaru_input_binding *binding;
    if (adapter == NULL) {
        return;
    }
    wl_list_for_each(binding, &adapter->devices, link) {
        apply_touchpad(adapter, binding->device);
    }
}

static bool load_cursor_theme(struct hikaru_input_adapter *adapter, bool required) {
    const char *theme = adapter->config != NULL && adapter->config->cursor_theme[0] != '\0' ?
        adapter->config->cursor_theme : NULL;
    const uint32_t size = adapter->config != NULL && adapter->config->cursor_size > 0 ?
        (uint32_t)adapter->config->cursor_size : 24;
    struct wlr_xcursor_manager *manager = wlr_xcursor_manager_create(theme, size);
    if (manager == NULL) {
        return !required && adapter->cursor_manager != NULL;
    }
    if (!wlr_xcursor_manager_load(manager, 1) && theme != NULL) {
        fprintf(stderr, "Hikaru: cursor theme %s is unavailable; using the default theme\n", theme);
        wlr_xcursor_manager_destroy(manager);
        manager = wlr_xcursor_manager_create(NULL, size);
    }
    if (manager == NULL || !wlr_xcursor_manager_load(manager, 1)) {
        if (manager != NULL) {
            wlr_xcursor_manager_destroy(manager);
        }
        if (!required && adapter->cursor_manager != NULL) {
            return true;
        }
        fprintf(stderr, "Hikaru: default cursor theme is unavailable\n");
        return false;
    }
    if (adapter->cursor_manager != NULL) {
        wlr_xcursor_manager_destroy(adapter->cursor_manager);
    }
    adapter->cursor_manager = manager;
    return true;
}

void hikaru_input_apply_cursor(struct hikaru_input_adapter *adapter) {
    if (adapter == NULL) {
        return;
    }
    (void)load_cursor_theme(adapter, false);
}

void hikaru_input_apply_repeat(struct hikaru_input_adapter *adapter) {
    if (adapter == NULL || adapter->config == NULL) {
        return;
    }
    struct hikaru_input_binding *binding;
    wl_list_for_each(binding, &adapter->devices, link) {
        if (binding->device->type == WLR_INPUT_DEVICE_KEYBOARD) {
            wlr_keyboard_set_repeat_info(wlr_keyboard_from_input_device(binding->device),
                adapter->config->repeat_rate, adapter->config->repeat_delay);
        }
    }
    if (adapter->keyboards != NULL) {
        wlr_keyboard_set_repeat_info(&adapter->keyboards->keyboard,
            adapter->config->repeat_rate, adapter->config->repeat_delay);
    }
}

struct xkb_keymap *hikaru_input_build_keymap(const struct hikaru_config *config) {
    if (config == NULL) {
        return NULL;
    }
    struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (context == NULL) {
        return NULL;
    }
    struct xkb_rule_names names = {
        .layout = config->xkb_layout[0] != '\0' ? config->xkb_layout : NULL,
        .variant = config->xkb_variant[0] != '\0' ? config->xkb_variant : NULL,
        .options = config->xkb_options[0] != '\0' ? config->xkb_options : NULL
    };
    struct xkb_keymap *keymap = xkb_keymap_new_from_names(context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
    xkb_context_unref(context);
    return keymap;
}

bool hikaru_input_install_keymap(struct hikaru_input_adapter *adapter, struct xkb_keymap *keymap) {
    if (adapter == NULL || keymap == NULL) {
        if (keymap != NULL) {
            xkb_keymap_unref(keymap);
        }
        return false;
    }
    if (adapter->keyboards != NULL && !wlr_keyboard_set_keymap(&adapter->keyboards->keyboard, keymap)) {
        xkb_keymap_unref(keymap);
        return false;
    }
    if (adapter->keymap != NULL) {
        xkb_keymap_unref(adapter->keymap);
    }
    adapter->keymap = keymap;
    hikaru_input_apply_repeat(adapter);
    return true;
}

static bool initialize_keymap(struct hikaru_input_adapter *adapter) {
    if (adapter == NULL || adapter->config == NULL) {
        return false;
    }
    struct xkb_keymap *keymap = hikaru_input_build_keymap(adapter->config);
    if (keymap == NULL) {
        return false;
    }
    return hikaru_input_install_keymap(adapter, keymap);
}

bool hikaru_input_init(struct hikaru_input_adapter *adapter,
        struct hikaru_shell_adapter *shell, struct wlr_backend *backend,
        struct hikaru_config *config, struct hikaru_processes *processes) {
    *adapter = (struct hikaru_input_adapter){ .shell = shell, .processes = processes };
    if (config != NULL) {
        adapter->config = config;
    } else {
        hikaru_config_defaults(&adapter->owned_config);
        adapter->config = &adapter->owned_config;
    }
    wl_list_init(&adapter->devices);
    struct wl_listener *listeners[] = { &adapter->new_input, &adapter->backend_destroy, &adapter->key,
        &adapter->modifiers, &adapter->keyboard_leave, &adapter->keyboard_enter, &adapter->motion, &adapter->absolute, &adapter->button,
        &adapter->axis, &adapter->frame, &adapter->swipe_begin, &adapter->swipe_update, &adapter->swipe_end,
        &adapter->pinch_begin, &adapter->pinch_update, &adapter->pinch_end, &adapter->hold_begin, &adapter->hold_end,
        &adapter->touch_down, &adapter->touch_up, &adapter->touch_motion, &adapter->touch_cancel, &adapter->touch_frame,
        &adapter->request_cursor, &adapter->cursor_shape, &adapter->shell_changed,
        &adapter->new_constraint, &adapter->constraint_destroy };
    for (size_t index = 0; index < sizeof(listeners) / sizeof(listeners[0]); ++index) wl_list_init(&listeners[index]->link);
    adapter->keyboards = wlr_keyboard_group_create();
    adapter->cursor = wlr_cursor_create();
    if (adapter->keyboards == NULL || adapter->cursor == NULL ||
        !initialize_keymap(adapter) || !load_cursor_theme(adapter, true)) {
        hikaru_input_finish(adapter);
        return false;
    }
    /* Without it, what is gone is taken back at once. */
    adapter->withdraw_timer = wl_event_loop_add_timer(
        wl_display_get_event_loop(shell->display), withdraw_capabilities, adapter);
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
    adapter->swipe_begin.notify = handle_swipe_begin;
    adapter->swipe_update.notify = handle_swipe_update;
    adapter->swipe_end.notify = handle_swipe_end;
    adapter->pinch_begin.notify = handle_pinch_begin;
    adapter->pinch_update.notify = handle_pinch_update;
    adapter->pinch_end.notify = handle_pinch_end;
    adapter->hold_begin.notify = handle_hold_begin;
    adapter->hold_end.notify = handle_hold_end;
    adapter->touch_down.notify = handle_touch_down;
    adapter->touch_up.notify = handle_touch_up;
    adapter->touch_motion.notify = handle_touch_motion;
    adapter->touch_cancel.notify = handle_touch_cancel;
    adapter->touch_frame.notify = handle_touch_frame;
    adapter->request_cursor.notify = handle_cursor_request;
    adapter->jail_cursor_commit.notify = handle_jail_cursor_commit;
    adapter->jail_cursor_destroy.notify = handle_jail_cursor_destroy;
    adapter->cursor_shape.notify = handle_cursor_shape;
    adapter->shell_changed.notify = handle_shell_changed;
    adapter->new_constraint.notify = handle_new_constraint;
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
    wl_signal_add(&adapter->cursor->events.swipe_begin, &adapter->swipe_begin);
    wl_signal_add(&adapter->cursor->events.swipe_update, &adapter->swipe_update);
    wl_signal_add(&adapter->cursor->events.swipe_end, &adapter->swipe_end);
    wl_signal_add(&adapter->cursor->events.pinch_begin, &adapter->pinch_begin);
    wl_signal_add(&adapter->cursor->events.pinch_update, &adapter->pinch_update);
    wl_signal_add(&adapter->cursor->events.pinch_end, &adapter->pinch_end);
    wl_signal_add(&adapter->cursor->events.hold_begin, &adapter->hold_begin);
    wl_signal_add(&adapter->cursor->events.hold_end, &adapter->hold_end);
    wl_signal_add(&adapter->cursor->events.touch_down, &adapter->touch_down);
    wl_signal_add(&adapter->cursor->events.touch_up, &adapter->touch_up);
    wl_signal_add(&adapter->cursor->events.touch_motion, &adapter->touch_motion);
    wl_signal_add(&adapter->cursor->events.touch_cancel, &adapter->touch_cancel);
    wl_signal_add(&adapter->cursor->events.touch_frame, &adapter->touch_frame);
    wl_signal_add(&shell->seat->events.request_set_cursor, &adapter->request_cursor);
    wl_signal_add(&shell->changed, &adapter->shell_changed);
    if (shell->cursor_shape != NULL) {
        wl_signal_add(&shell->cursor_shape->events.request_set_shape, &adapter->cursor_shape);
    }
    if (shell->constraints != NULL) {
        wl_signal_add(&shell->constraints->events.new_constraint, &adapter->new_constraint);
    }
    update_capabilities(adapter);
    return true;
}

void hikaru_input_finish(struct hikaru_input_adapter *adapter) {
    clear_constraint(adapter);
    reset_listener(&adapter->new_constraint);
    reset_listener(&adapter->new_input);
    reset_listener(&adapter->backend_destroy);
    reset_listener(&adapter->shell_changed);
    reset_listener(&adapter->cursor_shape);
    if (adapter->withdraw_timer != NULL) {
        wl_event_source_remove(adapter->withdraw_timer);
        adapter->withdraw_timer = NULL;
    }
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
    reset_listener(&adapter->swipe_begin);
    reset_listener(&adapter->swipe_update);
    reset_listener(&adapter->swipe_end);
    reset_listener(&adapter->pinch_begin);
    reset_listener(&adapter->pinch_update);
    reset_listener(&adapter->pinch_end);
    reset_listener(&adapter->hold_begin);
    reset_listener(&adapter->hold_end);
    reset_listener(&adapter->touch_down);
    reset_listener(&adapter->touch_up);
    reset_listener(&adapter->touch_motion);
    reset_listener(&adapter->touch_cancel);
    reset_listener(&adapter->touch_frame);
    reset_listener(&adapter->request_cursor);
    forget_jail_cursor(adapter);
    if (adapter->cursor != NULL) wlr_cursor_destroy(adapter->cursor);
    if (adapter->cursor_manager != NULL) wlr_xcursor_manager_destroy(adapter->cursor_manager);
    if (adapter->keyboards != NULL) wlr_keyboard_group_destroy(adapter->keyboards);
    if (adapter->keymap != NULL) xkb_keymap_unref(adapter->keymap);
}
