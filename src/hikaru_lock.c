/* ext-session-lock-v1 adapter. Core owns the lock phase. This file shows
 * only the lock surface while the session is not NORMAL.
 * See docs/ARC/INTERN-READING.md section 3 step 13.
 */
#include "hikaru_lock.h"
#include "hikaru_process.h"

#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_session_lock_v1.h>
#include <wlr/types/wlr_seat.h>

/* A locker that has not asked for the lock after this time hangs, and one that
 * had it this long did not just fail to start. */
#define HIKARU_LOCKER_PATIENCE_MS 10000
/* Between starts that lead to nothing: half a second, then twice as long each
 * time, at most this. */
#define HIKARU_LOCKER_PAUSE_MS 30000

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

static int64_t monotonic_ms(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        return 0;
    }
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static int locker_pause(const struct hikaru_lock_adapter *adapter) {
    const unsigned int doublings = adapter->locker_starts > 1 ? adapter->locker_starts - 1 : 0;
    const int pause = doublings < 7 ? 500 << doublings : HIKARU_LOCKER_PAUSE_MS;
    return pause < HIKARU_LOCKER_PAUSE_MS ? pause : HIKARU_LOCKER_PAUSE_MS;
}

static void forget_locker_client(struct hikaru_lock_adapter *adapter) {
    reset_listener(&adapter->locker_client_destroy);
    adapter->locker_client = NULL;
}

static void handle_locker_client_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_lock_adapter *adapter = wl_container_of(listener, adapter, locker_client_destroy);
    (void)data;
    forget_locker_client(adapter);
}

/* No process can enter the locker's session from outside, so the session of
 * the process that connects says whether this is the locker, or a program it
 * started. Giving the locker a connection of its own (WAYLAND_SOCKET) would
 * be simpler, but waylock 1.6 and 1.7 crash with it before they unlock (ADR
 * 0029). */
static void handle_client_created(struct wl_listener *listener, void *data) {
    struct hikaru_lock_adapter *adapter = wl_container_of(listener, adapter, client_created);
    struct wl_client *client = data;
    if (adapter->locker_pid <= 0 || hikaru_shell_client_session(client) != adapter->locker_pid) {
        return;
    }
    forget_locker_client(adapter);
    adapter->locker_client = client;
    adapter->locker_client_destroy.notify = handle_locker_client_destroy;
    wl_client_add_destroy_listener(client, &adapter->locker_client_destroy);
}

/* Runs while the session is locked and has no lock client. */
static void start_locker(struct hikaru_lock_adapter *adapter) {
    if (adapter->shell->processes == NULL || adapter->locker == NULL) {
        return;
    }
    adapter->locker_starts += adapter->locker_starts < UINT_MAX ? 1 : 0;
    /* A night of failures is one story, not a thousand lines. */
    if (adapter->locker_starts == 8) {
        fprintf(stderr, "Hikaru: %s still does not take the lock; trying on every %d s\n",
            adapter->locker, HIKARU_LOCKER_PAUSE_MS / 1000);
    }
    forget_locker_client(adapter);
    const char *missing = hikaru_locker_missing(adapter->locker);
    if (missing != NULL) {
        if (adapter->locker_starts < 8) {
            fprintf(stderr, "Hikaru: locked, and %s is not installed to unlock\n", missing);
        }
        adapter->locker_pid = -1;
    } else {
        if (adapter->locker_starts > 1 && adapter->locker_starts < 8) {
            fprintf(stderr, "Hikaru: starting %s again\n", adapter->locker);
        }
        adapter->locker_pid = hikaru_process_start(adapter->shell->processes, adapter->locker);
    }
    adapter->locker_changed_ms = monotonic_ms();
    wl_event_source_timer_update(adapter->locker_timer, locker_pause(adapter));
}

static int handle_locker_timer(void *data) {
    struct hikaru_lock_adapter *adapter = data;
    if (adapter->shell->core->lock == HIKARU_LOCK_NORMAL || adapter->lock != NULL) {
        return 0;
    }
    if (hikaru_process_running(adapter->shell->processes, adapter->locker_pid)) {
        const int64_t left = adapter->locker_changed_ms + HIKARU_LOCKER_PATIENCE_MS - monotonic_ms();
        if (left > 0) {
            wl_event_source_timer_update(adapter->locker_timer, left < 500 ? (int)left : 500);
            return 0;
        }
        fprintf(stderr, "Hikaru: %s runs and does not ask for the lock; ending it\n", adapter->locker);
        /* With what it started: the group, whose id it still holds. */
        kill(-adapter->locker_pid, SIGKILL);
    }
    start_locker(adapter);
    return 0;
}

/* The lock client is gone and the session stays locked. */
static void replace_locker(struct hikaru_lock_adapter *adapter) {
    if (monotonic_ms() - adapter->locker_changed_ms >= HIKARU_LOCKER_PATIENCE_MS) {
        adapter->locker_starts = 0;
    }
    /* Not from here: this may be a protocol event of the client that goes. */
    wl_event_source_timer_update(adapter->locker_timer, adapter->locker_starts == 0 ? 1 : locker_pause(adapter));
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
    return surfaces_ready || adapter->fallback_ready || !adapter->client_began;
}

/* Completes the lock once every output is protected, and tells the client. */
static void complete_lock(struct hikaru_lock_adapter *adapter) {
    hikaru_state *core = adapter->shell->core;
    const bool locking = core->lock == HIKARU_LOCK_LOCKING;
    const bool untold = adapter->lock != NULL && !adapter->locked_event_sent;
    if ((!locking && (!untold || core->lock != HIKARU_LOCK_LOCKED)) || !outputs_protected(adapter)) {
        return;
    }
    struct hikaru_change_set changes = {0};
    if (locking && !hikaru_state_apply_action(core,
            &(struct hikaru_action){ .type = HIKARU_ACTION_LOCK_READY }, &changes)) {
        return;
    }
    if (untold) {
        stop_fallback_timer(adapter);
        wlr_session_lock_v1_send_locked(adapter->lock);
        adapter->locked_event_sent = true;
    }
    hikaru_logind_sync(&adapter->logind, HIKARU_LOCK_LOCKED);
    if (locking) {
        hikaru_shell_reconcile(adapter->shell, &changes);
        fprintf(stderr, "Hikaru: session locked\n");
    } else {
        hikaru_lock_reconcile(adapter);
        fprintf(stderr, "Hikaru: a locker has the locked session\n");
    }
}

static void handle_output_presented(struct wl_listener *listener, void *data) {
    struct hikaru_lock_adapter *adapter = wl_container_of(listener, adapter, output_presented);
    (void)data;
    complete_lock(adapter);
}

static int handle_fallback_timeout(void *data) {
    struct hikaru_lock_adapter *adapter = data;
    /* A slow locker may use the opaque compositor background, but a timer
     * never substitutes for successful presentation on every active output. */
    adapter->fallback_ready = true;
    complete_lock(adapter);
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
    complete_lock(adapter);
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
    if (unlocked || core->lock == HIKARU_LOCK_UNLOCKING ||
        (core->lock == HIKARU_LOCK_LOCKING && adapter->client_began)) {
        hikaru_state_apply_action(core, &(struct hikaru_action){ .type = HIKARU_ACTION_UNLOCK }, &changes);
        /* The locker may still be on its way out. The next lock does not wait
         * for it, nor for one that hangs there. */
        adapter->locker_pid = -1;
        adapter->locker_starts = 0;
        wl_event_source_timer_update(adapter->locker_timer, 0);
        /* Whoever unlocked is there. */
        hikaru_lock_note_input(adapter);
        hikaru_lock_arm_idle(adapter);
        hikaru_shell_reconcile(adapter->shell, &changes);
    } else if (core->lock != HIKARU_LOCK_NORMAL) {
        fprintf(stderr, "Hikaru: lock client disappeared; session remains locked\n");
        replace_locker(adapter);
    }
    adapter->client_began = false;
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
    /* LOCKING without a client is a lock that Hikaru began. */
    if (adapter->lock != NULL || core->lock == HIKARU_LOCK_UNLOCKING) {
        wlr_session_lock_v1_destroy(lock);
        return;
    }
    /* Whoever takes over a locked session can unlock it without a password.
     * That is the locker Hikaru started, and somebody else only when it has
     * none to start and the session could never be unlocked again. */
    if (core->lock != HIKARU_LOCK_NORMAL && hikaru_lock_missing_program(adapter) == NULL &&
        (adapter->locker_client == NULL || wl_resource_get_client(lock->resource) != adapter->locker_client)) {
        fprintf(stderr, "Hikaru: refused the lock to a program that is not the locker it started\n");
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
        adapter->client_began = true;
    }
    wl_event_source_timer_update(adapter->locker_timer, 0);
    adapter->locker_changed_ms = monotonic_ms();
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
    complete_lock(adapter);
}

static void handle_manager_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_lock_adapter *adapter = wl_container_of(listener, adapter, manager_destroy);
    (void)data;
    reset_listener(&adapter->new_lock);
    reset_listener(&adapter->manager_destroy);
    adapter->manager = NULL;
}

const char *hikaru_locker_missing(const char *locker) {
    if (locker == NULL || !hikaru_process_available(locker)) {
        return locker != NULL ? locker : "a locker";
    }
    /* hikaru-lock only dresses waylock. */
    return strcmp(locker, "hikaru-lock") == 0 && !hikaru_process_available("waylock") ? "waylock" : NULL;
}

const char *hikaru_lock_missing_program(const struct hikaru_lock_adapter *adapter) {
    return adapter->shell->processes != NULL ? hikaru_locker_missing(adapter->locker) : "a locker";
}

bool hikaru_lock_request(struct hikaru_lock_adapter *adapter, const char *reason) {
    hikaru_state *core = adapter->shell->core;
    if (core->lock == HIKARU_LOCK_NORMAL) {
        const char *missing = hikaru_lock_missing_program(adapter);
        if (missing != NULL) {
            fprintf(stderr, "Hikaru: not locking (%s): %s is not installed, and nothing else could unlock\n",
                reason, missing);
            return false;
        }
        struct hikaru_change_set changes;
        if (!hikaru_state_apply_action(core, &(struct hikaru_action){ .type = HIKARU_ACTION_LOCK }, &changes)) {
            return false;
        }
        fprintf(stderr, "Hikaru: locking (%s)\n", reason);
        hikaru_shell_reconcile(adapter->shell, &changes);
        complete_lock(adapter);
    }
    /* A client that began the lock may not call it off any more. */
    adapter->client_began = false;
    if (adapter->lock == NULL && !hikaru_process_running(adapter->shell->processes, adapter->locker_pid)) {
        start_locker(adapter);
    }
    return true;
}

void hikaru_lock_note_input(struct hikaru_lock_adapter *adapter) {
    hikaru_state_note_input(adapter->shell->core, monotonic_ms());
}

void hikaru_lock_set_idle_inhibited(struct hikaru_lock_adapter *adapter, bool inhibited) {
    if (hikaru_state_set_idle_inhibited(adapter->shell->core, inhibited, monotonic_ms())) {
        hikaru_lock_arm_idle(adapter);
    }
}

void hikaru_lock_arm_idle(struct hikaru_lock_adapter *adapter) {
    const int64_t delay = hikaru_state_idle_lock_delay(adapter->shell->core, monotonic_ms());
    wl_event_source_timer_update(adapter->idle_timer,
        delay < 0 ? 0 : delay < 1 ? 1 : delay < INT_MAX ? (int)delay : INT_MAX);
}

/* Input only moves the time in Core, not this timer: it asks when it fires. */
static int handle_idle_timer(void *data) {
    struct hikaru_lock_adapter *adapter = data;
    const hikaru_state *core = adapter->shell->core;
    if (hikaru_state_idle_lock_delay(core, monotonic_ms()) != 0) {
        hikaru_lock_arm_idle(adapter);
        return 0;
    }
    char reason[64];
    snprintf(reason, sizeof(reason), "no input for %lld s",
        (long long)(monotonic_ms() - core->idle.last_input_ms) / 1000);
    if (!hikaru_lock_request(adapter, reason)) {
        /* The locker may be installed while the session runs. */
        wl_event_source_timer_update(adapter->idle_timer, core->idle.lock_after * 1000);
    }
    return 0;
}

bool hikaru_lock_has_client(const struct hikaru_lock_adapter *adapter) {
    return adapter != NULL && adapter->lock != NULL;
}

static struct wlr_seat_client *touched_program(struct hikaru_lock_adapter *adapter) {
    struct wlr_touch_point *point;
    wl_list_for_each(point, &adapter->shell->seat->touch_state.touch_points, link) {
        if (point->client != NULL && !hikaru_lock_owns_surface(adapter, point->surface)) {
            return point->client;
        }
    }
    return NULL;
}

/* An open menu (xdg_popup.grab) or a drag holds the seat, and wlroots asks it
 * before it moves the focus or sends a key: what is typed to unlock would go
 * to that program. So no grab outlives the start of a lock, and none begins
 * during one. Hikaru starts no drag then (handle_request_drag); a menu takes
 * its grab without asking. A finger stays with what it came down on, too. */
static void end_grabs(struct hikaru_lock_adapter *adapter) {
    struct wlr_seat *seat = adapter->shell->seat;
    wlr_seat_pointer_end_grab(seat);
    wlr_seat_keyboard_end_grab(seat);
    wlr_seat_touch_end_grab(seat);
    struct wlr_seat_client *program;
    while ((program = touched_program(adapter)) != NULL) {
        /* Also forgets its fingers. */
        wlr_seat_touch_notify_cancel(seat, program);
    }
}

static void grab_begins(struct hikaru_lock_adapter *adapter) {
    if (adapter->shell->core->lock != HIKARU_LOCK_NORMAL) {
        end_grabs(adapter);
    }
}

static void handle_pointer_grab(struct wl_listener *listener, void *data) {
    struct hikaru_lock_adapter *adapter = wl_container_of(listener, adapter, grab_begin[0]);
    (void)data;
    grab_begins(adapter);
}

static void handle_keyboard_grab(struct wl_listener *listener, void *data) {
    struct hikaru_lock_adapter *adapter = wl_container_of(listener, adapter, grab_begin[1]);
    (void)data;
    grab_begins(adapter);
}

static void handle_touch_grab(struct wl_listener *listener, void *data) {
    struct hikaru_lock_adapter *adapter = wl_container_of(listener, adapter, grab_begin[2]);
    (void)data;
    grab_begins(adapter);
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
    wl_list_init(&adapter->client_created.link);
    wl_list_init(&adapter->locker_client_destroy.link);
    adapter->grab_begin[0].notify = handle_pointer_grab;
    adapter->grab_begin[1].notify = handle_keyboard_grab;
    adapter->grab_begin[2].notify = handle_touch_grab;
    wl_signal_add(&shell->seat->events.pointer_grab_begin, &adapter->grab_begin[0]);
    wl_signal_add(&shell->seat->events.keyboard_grab_begin, &adapter->grab_begin[1]);
    wl_signal_add(&shell->seat->events.touch_grab_begin, &adapter->grab_begin[2]);
    adapter->tree = wlr_scene_tree_create(&shell->outputs->scene->tree);
    adapter->manager = wlr_session_lock_manager_v1_create(shell->display);
    struct wl_event_loop *loop = wl_display_get_event_loop(shell->display);
    adapter->locker_timer = wl_event_loop_add_timer(loop, handle_locker_timer, adapter);
    adapter->idle_timer = wl_event_loop_add_timer(loop, handle_idle_timer, adapter);
    if (adapter->tree == NULL || adapter->manager == NULL || adapter->locker_timer == NULL ||
        adapter->idle_timer == NULL) {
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
    adapter->client_created.notify = handle_client_created;
    wl_display_add_client_created_listener(shell->display, &adapter->client_created);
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
    end_grabs(adapter);
    struct hikaru_lock_surface *candidate;
    wl_list_for_each(candidate, &adapter->surfaces, link) {
        configure_surface(candidate);
    }
    complete_lock(adapter);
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
    for (int index = 0; index < 3; ++index) {
        reset_listener(&adapter->grab_begin[index]);
    }
    reset_listener(&adapter->output_presented);
    if (adapter->lock != NULL) {
        destroy_lock(adapter, adapter->shell->core->lock != HIKARU_LOCK_LOCKED);
    }
    if (adapter->locker_timer != NULL) {
        wl_event_source_remove(adapter->locker_timer);
        adapter->locker_timer = NULL;
    }
    if (adapter->idle_timer != NULL) {
        wl_event_source_remove(adapter->idle_timer);
        adapter->idle_timer = NULL;
    }
    hikaru_logind_finish(&adapter->logind);
    forget_locker_client(adapter);
    reset_listener(&adapter->client_created);
    reset_listener(&adapter->new_lock);
    reset_listener(&adapter->manager_destroy);
    if (adapter->tree != NULL) {
        wlr_scene_node_destroy(&adapter->tree->node);
        adapter->tree = NULL;
    }
    adapter->manager = NULL;
}
