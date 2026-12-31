#ifndef HIKARU_LOCK_H
#define HIKARU_LOCK_H

#include "hikaru_logind.h"
#include "hikaru_shell.h"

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
    struct hikaru_logind logind;
    struct wl_listener new_lock;
    struct wl_listener manager_destroy;
    struct wl_listener lock_new_surface;
    struct wl_listener lock_unlock;
    struct wl_listener lock_destroy;
    struct wl_listener output_presented;
    struct wl_event_source *fallback_timer;
    bool fallback_ready;
    bool locked_event_sent;
    /* The lock client began this lock. LOCKED waits a moment for its surfaces,
     * and until then it takes the lock along when it goes. A lock Hikaru
     * began waits for nobody and ends only with an unlock. */
    bool client_began;
    /* The program that asks for the password, set by the runtime. Without it,
     * or without the shell's process table (tests), only clients that come by
     * themselves lock. */
    const char *locker;
    /* Also the id of the process session it runs in, alone. */
    pid_t locker_pid;
    /* The last client that connected from there. While the session is locked
     * nobody else may take the lock: whoever has it can unlock. */
    struct wl_client *locker_client;
    struct wl_listener client_created;
    struct wl_listener locker_client_destroy;
    /* Starts since one last stayed, which space out the next, and when the
     * last one was started or had the lock. */
    unsigned int locker_starts;
    int64_t locker_changed_ms;
    struct wl_event_source *locker_timer;
    struct wl_event_source *idle_timer;
};

bool hikaru_lock_init(struct hikaru_lock_adapter *adapter, struct hikaru_shell_adapter *shell);
void hikaru_lock_finish(struct hikaru_lock_adapter *adapter);
void hikaru_lock_reconcile(struct hikaru_lock_adapter *adapter);
/* The picture of the lock screen was lost with the renderer. */
void hikaru_lock_ask_redraw(struct hikaru_lock_adapter *adapter);
bool hikaru_lock_owns_surface(struct hikaru_lock_adapter *adapter, struct wlr_surface *surface);
struct wlr_surface *hikaru_lock_focus_surface(struct hikaru_lock_adapter *adapter);
/* Locks the session, at once and whatever becomes of the locker: content is
 * hidden and input withheld before that program has started, and another is
 * started when it dies or never asks for the lock. False, with the session
 * left open, when it is not installed: nobody could unlock then. The reason
 * goes to the log. */
bool hikaru_lock_request(struct hikaru_lock_adapter *adapter, const char *reason);
/* The program that would have to be installed for that, or NULL. */
const char *hikaru_lock_missing_program(const struct hikaru_lock_adapter *adapter);
const char *hikaru_locker_missing(const char *locker);
/* Whether a process session (hikaru_shell_client_session) is the locker's. */
bool hikaru_lock_is_locker(const struct hikaru_lock_adapter *adapter, pid_t session);
/* Whether a lock client is attached. A session can be LOCKED without one,
 * while its locker starts or after it died. */
bool hikaru_lock_has_client(const struct hikaru_lock_adapter *adapter);
/* The lock without input: every input event, whether a window in sight asks
 * to keep the screen awake, and new settings in Core. */
void hikaru_lock_note_input(struct hikaru_lock_adapter *adapter);
void hikaru_lock_set_idle_inhibited(struct hikaru_lock_adapter *adapter, bool inhibited);
void hikaru_lock_arm_idle(struct hikaru_lock_adapter *adapter);

#endif
