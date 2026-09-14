#include "hikaru_lock.h"

#include <stdio.h>
#include <stdlib.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_session_lock_v1.h>
#include <wlr/types/wlr_seat.h>

struct hikaru_lock_surface {
    struct hikaru_lock_adapter *adapter;
    struct wlr_session_lock_surface_v1 *lock_surface;
    struct wlr_scene_tree *tree;
    struct wl_list link;
    struct wl_listener map;
    struct wl_listener destroy;
};

static void reset_listener(struct wl_listener *listener) {
    wl_list_remove(&listener->link);
    wl_list_init(&listener->link);
}

static int mapped_lock_surfaces(struct hikaru_lock_adapter *adapter) {
    int count = 0;
    struct hikaru_lock_surface *surface;
    wl_list_for_each(surface, &adapter->surfaces, link) {
        if (surface->lock_surface->surface->mapped) {
            count += 1;
        }
    }
    return count;
}

static int enabled_outputs(struct hikaru_lock_adapter *adapter) {
    int count = 0;
    for (int index = 0; index < adapter->shell->core->output_count; ++index) {
        struct hikaru_box geometry;
        if (hikaru_state_output_geometry(adapter->shell->core, adapter->shell->core->outputs[index].id, &geometry)) {
            count += 1;
        }
    }
    return count;
}

static void maybe_send_locked(struct hikaru_lock_adapter *adapter) {
    if (adapter->lock == NULL || adapter->locked_event_sent) {
        return;
    }
    const int outputs = enabled_outputs(adapter);
    if (outputs <= 0 || mapped_lock_surfaces(adapter) < outputs) {
        return;
    }
    hikaru_state *core = adapter->shell->core;
    if (core->lock == HIKARU_LOCK_LOCKING) {
        struct hikaru_change_set changes;
        if (!hikaru_state_apply_action(core,
                &(struct hikaru_action){ .type = HIKARU_ACTION_LOCK_READY }, &changes)) {
            return;
        }
        wlr_session_lock_v1_send_locked(adapter->lock);
        adapter->locked_event_sent = true;
        hikaru_shell_reconcile(adapter->shell, &changes);
        fprintf(stderr, "Hikaru: session locked\n");
        return;
    }
    if (core->lock == HIKARU_LOCK_LOCKED) {
        wlr_session_lock_v1_send_locked(adapter->lock);
        adapter->locked_event_sent = true;
        hikaru_lock_reconcile(adapter);
        fprintf(stderr, "Hikaru: session lock client replaced\n");
    }
}

static void handle_surface_map(struct wl_listener *listener, void *data) {
    struct hikaru_lock_surface *surface = wl_container_of(listener, surface, map);
    (void)data;
    maybe_send_locked(surface->adapter);
}

static void handle_surface_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_lock_surface *surface = wl_container_of(listener, surface, destroy);
    (void)data;
    reset_listener(&surface->map);
    reset_listener(&surface->destroy);
    wl_list_remove(&surface->link);
    if (surface->tree != NULL) {
        wlr_scene_node_destroy(&surface->tree->node);
    }
    free(surface);
}

static void handle_new_surface(struct wl_listener *listener, void *data) {
    struct hikaru_lock_adapter *adapter = wl_container_of(listener, adapter, lock_new_surface);
    struct wlr_session_lock_surface_v1 *lock_surface = data;
    struct hikaru_lock_surface *surface = calloc(1, sizeof(*surface));
    if (surface == NULL || adapter->tree == NULL) {
        free(surface);
        return;
    }
    surface->adapter = adapter;
    surface->lock_surface = lock_surface;
    surface->tree = wlr_scene_subsurface_tree_create(adapter->tree, lock_surface->surface);
    wl_list_init(&surface->map.link);
    wl_list_init(&surface->destroy.link);
    if (surface->tree == NULL) {
        free(surface);
        return;
    }
    struct hikaru_output_binding *binding;
    wl_list_for_each(binding, &adapter->shell->outputs->outputs, link) {
        if (binding->output == lock_surface->output) {
            struct hikaru_box geometry;
            if (hikaru_state_output_geometry(adapter->shell->core, binding->output_id, &geometry)) {
                wlr_scene_node_set_position(&surface->tree->node, geometry.x, geometry.y);
                wlr_session_lock_surface_v1_configure(lock_surface,
                    (uint32_t)geometry.width, (uint32_t)geometry.height);
            }
            break;
        }
    }
    surface->map.notify = handle_surface_map;
    surface->destroy.notify = handle_surface_destroy;
    wl_signal_add(&lock_surface->surface->events.map, &surface->map);
    wl_signal_add(&lock_surface->events.destroy, &surface->destroy);
    wl_list_insert(adapter->surfaces.prev, &surface->link);
    maybe_send_locked(adapter);
}

static void destroy_lock(struct hikaru_lock_adapter *adapter, bool unlocked) {
    struct hikaru_lock_surface *surface, *temporary;
    hikaru_state *core = adapter->shell->core;
    struct hikaru_change_set changes = {0};
    if (unlocked && core->lock == HIKARU_LOCK_LOCKED) {
        hikaru_state_apply_action(core, &(struct hikaru_action){ .type = HIKARU_ACTION_UNLOCK }, &changes);
        hikaru_shell_reconcile(adapter->shell, &changes);
    }
    wl_list_for_each_safe(surface, temporary, &adapter->surfaces, link) {
        handle_surface_destroy(&surface->destroy, NULL);
    }
    reset_listener(&adapter->lock_new_surface);
    reset_listener(&adapter->lock_unlock);
    reset_listener(&adapter->lock_destroy);
    adapter->lock = NULL;
    adapter->locked_event_sent = false;
    if (unlocked || core->lock == HIKARU_LOCK_LOCKING || core->lock == HIKARU_LOCK_UNLOCKING) {
        hikaru_state_apply_action(core, &(struct hikaru_action){ .type = HIKARU_ACTION_UNLOCK }, &changes);
        hikaru_shell_reconcile(adapter->shell, &changes);
    } else if (core->lock == HIKARU_LOCK_LOCKED) {
        fprintf(stderr, "Hikaru: lock client disappeared; session remains locked\n");
    }
}

static void handle_unlock(struct wl_listener *listener, void *data) {
    struct hikaru_lock_adapter *adapter = wl_container_of(listener, adapter, lock_unlock);
    (void)data;
    destroy_lock(adapter, true);
    fprintf(stderr, "Hikaru: session unlocked\n");
}

static void handle_lock_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_lock_adapter *adapter = wl_container_of(listener, adapter, lock_destroy);
    (void)data;
    destroy_lock(adapter, false);
}

static void handle_new_lock(struct wl_listener *listener, void *data) {
    struct hikaru_lock_adapter *adapter = wl_container_of(listener, adapter, new_lock);
    struct wlr_session_lock_v1 *lock = data;
    hikaru_state *core = adapter->shell->core;
    if (adapter->lock != NULL ||
        (core->lock != HIKARU_LOCK_NORMAL && core->lock != HIKARU_LOCK_LOCKED)) {
        wlr_session_lock_v1_destroy(lock);
        return;
    }
    struct hikaru_change_set changes = {0};
    if (core->lock == HIKARU_LOCK_NORMAL) {
        if (!hikaru_state_apply_action(core,
                &(struct hikaru_action){ .type = HIKARU_ACTION_LOCK }, &changes)) {
            wlr_session_lock_v1_destroy(lock);
            return;
        }
    }
    adapter->lock = lock;
    adapter->locked_event_sent = false;
    adapter->lock_new_surface.notify = handle_new_surface;
    adapter->lock_unlock.notify = handle_unlock;
    adapter->lock_destroy.notify = handle_lock_destroy;
    wl_signal_add(&lock->events.new_surface, &adapter->lock_new_surface);
    wl_signal_add(&lock->events.unlock, &adapter->lock_unlock);
    wl_signal_add(&lock->events.destroy, &adapter->lock_destroy);
    if (changes.flags != 0) {
        hikaru_shell_reconcile(adapter->shell, &changes);
    } else {
        hikaru_lock_reconcile(adapter);
    }
    fprintf(stderr, "Hikaru: session locking\n");
    maybe_send_locked(adapter);
}

static void handle_manager_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_lock_adapter *adapter = wl_container_of(listener, adapter, manager_destroy);
    (void)data;
    reset_listener(&adapter->new_lock);
    reset_listener(&adapter->manager_destroy);
    adapter->manager = NULL;
}

bool hikaru_lock_init(struct hikaru_lock_adapter *adapter, struct hikaru_shell_adapter *shell) {
    *adapter = (struct hikaru_lock_adapter){ .shell = shell };
    wl_list_init(&adapter->surfaces);
    wl_list_init(&adapter->new_lock.link);
    wl_list_init(&adapter->manager_destroy.link);
    wl_list_init(&adapter->lock_new_surface.link);
    wl_list_init(&adapter->lock_unlock.link);
    wl_list_init(&adapter->lock_destroy.link);
    adapter->tree = wlr_scene_tree_create(&shell->outputs->scene->tree);
    adapter->manager = wlr_session_lock_manager_v1_create(shell->display);
    if (adapter->tree == NULL || adapter->manager == NULL) {
        hikaru_lock_finish(adapter);
        return false;
    }
    wlr_scene_node_raise_to_top(&adapter->tree->node);
    adapter->new_lock.notify = handle_new_lock;
    adapter->manager_destroy.notify = handle_manager_destroy;
    wl_signal_add(&adapter->manager->events.new_lock, &adapter->new_lock);
    wl_signal_add(&adapter->manager->events.destroy, &adapter->manager_destroy);
    return true;
}

bool hikaru_lock_owns_surface(struct hikaru_lock_adapter *adapter, struct wlr_surface *surface) {
    if (adapter == NULL || surface == NULL) {
        return false;
    }
    surface = wlr_surface_get_root_surface(surface);
    struct hikaru_lock_surface *candidate;
    wl_list_for_each(candidate, &adapter->surfaces, link) {
        if (candidate->lock_surface != NULL && candidate->lock_surface->surface == surface) {
            return true;
        }
    }
    return false;
}

struct wlr_surface *hikaru_lock_focus_surface(struct hikaru_lock_adapter *adapter) {
    if (adapter == NULL) {
        return NULL;
    }
    struct hikaru_lock_surface *candidate;
    wl_list_for_each(candidate, &adapter->surfaces, link) {
        if (candidate->lock_surface != NULL && candidate->lock_surface->surface != NULL &&
            candidate->lock_surface->surface->mapped) {
            return candidate->lock_surface->surface;
        }
    }
    return NULL;
}

void hikaru_lock_reconcile(struct hikaru_lock_adapter *adapter) {
    if (adapter->tree != NULL) {
        wlr_scene_node_set_enabled(&adapter->tree->node, adapter->shell->core->lock != HIKARU_LOCK_NORMAL);
        wlr_scene_node_raise_to_top(&adapter->tree->node);
    }
    if (adapter->shell == NULL || adapter->shell->core->lock == HIKARU_LOCK_NORMAL) {
        return;
    }
    struct wlr_surface *surface = hikaru_lock_focus_surface(adapter);
    struct wlr_seat *seat = adapter->shell->seat;
    if (surface == NULL) {
        wlr_seat_keyboard_notify_clear_focus(seat);
        return;
    }
    if (seat->keyboard_state.focused_surface == surface) {
        return;
    }
    struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(seat);
    struct wlr_keyboard_modifiers modifiers = {0};
    wlr_seat_keyboard_notify_enter(seat, surface,
        adapter->shell->core->input.pressed_keys, adapter->shell->core->input.pressed_key_count,
        keyboard != NULL ? &keyboard->modifiers : &modifiers);
}

void hikaru_lock_finish(struct hikaru_lock_adapter *adapter) {
    if (adapter->lock != NULL) {
        destroy_lock(adapter, adapter->shell->core->lock != HIKARU_LOCK_LOCKED);
    }
    reset_listener(&adapter->new_lock);
    reset_listener(&adapter->manager_destroy);
    if (adapter->tree != NULL) {
        wlr_scene_node_destroy(&adapter->tree->node);
        adapter->tree = NULL;
    }
    adapter->manager = NULL;
}
