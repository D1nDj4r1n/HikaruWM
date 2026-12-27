/* ext-session-lock-v1 adapter. Core owns the lock phase. This file shows
 * only the lock surface while the session is not NORMAL.
 * See docs/ARC/INTERN-READING.md section 3 step 13.
 */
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
    uint32_t configured_width, configured_height;
    struct wl_list link;
    struct wl_listener map;
    struct wl_listener destroy;
};

static void reset_listener(struct wl_listener *listener) {
    wl_list_remove(&listener->link);
    wl_list_init(&listener->link);
}

static void configure_surface(struct hikaru_lock_surface *surface) {
    struct hikaru_lock_adapter *adapter = surface->adapter;
    struct hikaru_output_binding *binding = hikaru_output_binding_from_wlr(
        adapter->shell->outputs, surface->lock_surface->output);
    struct hikaru_box geometry;
    const bool active = binding != NULL && hikaru_state_output_geometry(
        adapter->shell->core, binding->output_id, &geometry);
    wlr_scene_node_set_enabled(&surface->tree->node, active);
    if (!active) return;
    wlr_scene_node_set_position(&surface->tree->node, geometry.x, geometry.y);
    const uint32_t width = (uint32_t)geometry.width, height = (uint32_t)geometry.height;
    if (surface->configured_width != width || surface->configured_height != height) {
        wlr_session_lock_surface_v1_configure(surface->lock_surface, width, height);
        surface->configured_width = width;
        surface->configured_height = height;
    }
}

static void stop_fallback_timer(struct hikaru_lock_adapter *adapter) {
    if (adapter->fallback_timer != NULL) {
        wl_event_source_remove(adapter->fallback_timer);
        adapter->fallback_timer = NULL;
    }
}

static bool outputs_protected(struct hikaru_lock_adapter *adapter) {
    int presenting = 0;
    bool surfaces_ready = true;
    hikaru_state *core = adapter->shell->core;
    for (int index = 0; index < core->output_count; ++index) {
        struct hikaru_box geometry;
        if (!hikaru_state_output_geometry(core, core->outputs[index].id, &geometry) ||
            !core->outputs[index].powered) {
            continue;
        }
        presenting += 1;
        struct hikaru_output_binding *binding = hikaru_output_binding_from_id(
            adapter->shell->outputs, core->outputs[index].id);
        if (!hikaru_output_is_protected(binding)) {
            return false;
        }
        bool mapped = false;
        struct hikaru_lock_surface *surface;
        wl_list_for_each(surface, &adapter->surfaces, link) {
            if (surface->lock_surface->output == binding->output &&
                surface->lock_surface->surface->mapped) {
                mapped = true;
                break;
            }
        }
        surfaces_ready &= mapped;
    }
    if (presenting == 0) {
        /* Nothing is shown: no monitor, all of them off, or the seat given to
         * another console. Whatever comes later starts protected. Waiting
         * for it in LOCKING would be the weaker state: there the locker's
         * death unlocks. */
        return true;
    }
    return surfaces_ready || adapter->fallback_ready;
}

static void maybe_send_locked(struct hikaru_lock_adapter *adapter) {
    if (adapter->lock == NULL || adapter->locked_event_sent) {
        return;
    }
    if (!outputs_protected(adapter)) {
        return;
    }
    hikaru_state *core = adapter->shell->core;
    if (core->lock == HIKARU_LOCK_LOCKING) {
        struct hikaru_change_set changes;
        if (!hikaru_state_apply_action(core,
                &(struct hikaru_action){ .type = HIKARU_ACTION_LOCK_READY }, &changes)) {
            return;
        }
        stop_fallback_timer(adapter);
        wlr_session_lock_v1_send_locked(adapter->lock);
        adapter->locked_event_sent = true;
        hikaru_logind_sync(&adapter->logind, HIKARU_LOCK_LOCKED);
        hikaru_shell_reconcile(adapter->shell, &changes);
        fprintf(stderr, "Hikaru: session locked\n");
        return;
    }
    if (core->lock == HIKARU_LOCK_LOCKED) {
        stop_fallback_timer(adapter);
        wlr_session_lock_v1_send_locked(adapter->lock);
        adapter->locked_event_sent = true;
        hikaru_logind_sync(&adapter->logind, HIKARU_LOCK_LOCKED);
        hikaru_lock_reconcile(adapter);
        fprintf(stderr, "Hikaru: session lock client replaced\n");
    }
}

static void handle_output_presented(struct wl_listener *listener, void *data) {
    struct hikaru_lock_adapter *adapter = wl_container_of(listener, adapter, output_presented);
    (void)data;
    maybe_send_locked(adapter);
}

static int handle_fallback_timeout(void *data) {
    struct hikaru_lock_adapter *adapter = data;
    /* A slow locker may use the opaque compositor background, but a timer
     * never substitutes for successful presentation on every active output. */
    adapter->fallback_ready = true;
    maybe_send_locked(adapter);
    return 0;
}

static void handle_surface_map(struct wl_listener *listener, void *data) {
    struct hikaru_lock_surface *surface = wl_container_of(listener, surface, map);
    (void)data;
    /* A slow locker can map after the opaque fallback was acknowledged. */
    hikaru_lock_reconcile(surface->adapter);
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
    configure_surface(surface);
    surface->map.notify = handle_surface_map;
    surface->destroy.notify = handle_surface_destroy;
    wl_signal_add(&lock_surface->surface->events.map, &surface->map);
    wl_signal_add(&lock_surface->events.destroy, &surface->destroy);
    wl_list_insert(adapter->surfaces.prev, &surface->link);
    maybe_send_locked(adapter);
}

static void destroy_lock(struct hikaru_lock_adapter *adapter, bool unlocked) {
    stop_fallback_timer(adapter);
    adapter->fallback_ready = false;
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
    hikaru_logind_sync(&adapter->logind, core->lock);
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
    adapter->fallback_ready = false;
    adapter->fallback_timer = wl_event_loop_add_timer(wl_display_get_event_loop(adapter->shell->display),
        handle_fallback_timeout, adapter);
    if (adapter->fallback_timer == NULL || wl_event_source_timer_update(adapter->fallback_timer, 1000) < 0) {
        stop_fallback_timer(adapter);
        wlr_session_lock_v1_destroy(lock);
        return;
    }
    struct hikaru_change_set changes = {0};
    if (core->lock == HIKARU_LOCK_NORMAL) {
        if (!hikaru_state_apply_action(core,
                &(struct hikaru_action){ .type = HIKARU_ACTION_LOCK }, &changes)) {
            stop_fallback_timer(adapter);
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
    fprintf(stderr, "Hikaru: session locking\n");
    if (changes.flags != 0) {
        hikaru_shell_reconcile(adapter->shell, &changes);
    } else {
        hikaru_lock_reconcile(adapter);
    }
    maybe_send_locked(adapter);
}

static void handle_manager_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_lock_adapter *adapter = wl_container_of(listener, adapter, manager_destroy);
    (void)data;
    reset_listener(&adapter->new_lock);
    reset_listener(&adapter->manager_destroy);
    adapter->manager = NULL;
}

bool hikaru_lock_allows_locker_spawn(const struct hikaru_lock_adapter *adapter) {
    return adapter != NULL && adapter->shell != NULL && adapter->shell->core != NULL &&
        adapter->shell->core->lock == HIKARU_LOCK_NORMAL;
}

bool hikaru_lock_has_client(const struct hikaru_lock_adapter *adapter) {
    return adapter != NULL && adapter->lock != NULL;
}

bool hikaru_lock_init(struct hikaru_lock_adapter *adapter, struct hikaru_shell_adapter *shell) {
    *adapter = (struct hikaru_lock_adapter){ .shell = shell };
    adapter->logind.inhibit_fd = -1;
    wl_list_init(&adapter->surfaces);
    wl_list_init(&adapter->new_lock.link);
    wl_list_init(&adapter->manager_destroy.link);
    wl_list_init(&adapter->lock_new_surface.link);
    wl_list_init(&adapter->lock_unlock.link);
    wl_list_init(&adapter->lock_destroy.link);
    wl_list_init(&adapter->output_presented.link);
    adapter->tree = wlr_scene_tree_create(&shell->outputs->scene->tree);
    adapter->manager = wlr_session_lock_manager_v1_create(shell->display);
    if (adapter->tree == NULL || adapter->manager == NULL) {
        hikaru_lock_finish(adapter);
        return false;
    }
    wlr_scene_node_raise_to_top(&adapter->tree->node);
    adapter->output_presented.notify = handle_output_presented;
    wl_signal_add(&shell->outputs->protected_presented, &adapter->output_presented);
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
        if (candidate->tree->node.enabled && candidate->lock_surface != NULL && candidate->lock_surface->surface != NULL &&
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
    struct hikaru_lock_surface *candidate;
    wl_list_for_each(candidate, &adapter->surfaces, link) {
        configure_surface(candidate);
    }
    maybe_send_locked(adapter);
    hikaru_logind_sync(&adapter->logind, adapter->shell->core->lock);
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
    stop_fallback_timer(adapter);
    reset_listener(&adapter->output_presented);
    if (adapter->lock != NULL) {
        destroy_lock(adapter, adapter->shell->core->lock != HIKARU_LOCK_LOCKED);
    }
    hikaru_logind_finish(&adapter->logind);
    reset_listener(&adapter->new_lock);
    reset_listener(&adapter->manager_destroy);
    if (adapter->tree != NULL) {
        wlr_scene_node_destroy(&adapter->tree->node);
        adapter->tree = NULL;
    }
    adapter->manager = NULL;
}
