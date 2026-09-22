#ifndef HIKARU_LOCK_H
#define HIKARU_LOCK_H

#include "hikaru_shell.h"

struct wl_global;
struct wlr_surface;
struct wlr_session_lock_manager_v1;
struct wlr_session_lock_v1;
struct wlr_scene_tree;

struct hikaru_lock_adapter {
    struct hikaru_shell_adapter *shell;
    struct wlr_session_lock_manager_v1 *manager;
    struct wlr_session_lock_v1 *lock;
    struct wlr_scene_tree *tree;
    struct wl_list surfaces;
    struct wl_global *notify_global;
    struct wl_list notifications;
    struct wl_listener new_lock;
    struct wl_listener manager_destroy;
    struct wl_listener lock_new_surface;
    struct wl_listener lock_unlock;
    struct wl_listener lock_destroy;
    struct wl_listener output_presented;
    struct wl_event_source *fallback_timer;
    bool fallback_ready;
    bool locked_event_sent;
};

bool hikaru_lock_init(struct hikaru_lock_adapter *adapter, struct hikaru_shell_adapter *shell);
void hikaru_lock_finish(struct hikaru_lock_adapter *adapter);
void hikaru_lock_reconcile(struct hikaru_lock_adapter *adapter);
bool hikaru_lock_owns_surface(struct hikaru_lock_adapter *adapter, struct wlr_surface *surface);
struct wlr_surface *hikaru_lock_focus_surface(struct hikaru_lock_adapter *adapter);
bool hikaru_lock_allows_locker_spawn(const struct hikaru_lock_adapter *adapter);
bool hikaru_lock_notify_init(struct hikaru_lock_adapter *adapter);
void hikaru_lock_notify_finish(struct hikaru_lock_adapter *adapter);
void hikaru_lock_notify_sync(struct hikaru_lock_adapter *adapter);

#endif
