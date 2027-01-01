#ifndef HIKARU_INPUT_H
#define HIKARU_INPUT_H

#include "hikaru_config.h"
#include "hikaru_process.h"
#include "hikaru_shell.h"

struct wlr_cursor;
struct wlr_keyboard_group;
struct wlr_pointer_constraint_v1;
struct wlr_xcursor_manager;
struct xkb_keymap;

struct hikaru_input_adapter {
    struct hikaru_shell_adapter *shell;
    struct hikaru_processes *processes;
    struct hikaru_config *config;
    struct hikaru_config owned_config;
    void (*on_reload)(void *data);
    void *on_reload_data;
    /* Asks the seat for virtual terminal 1..12. NULL without a seat of our
     * own (nested, headless): the keys then go on like any other. */
    void (*on_switch_vt)(void *data, unsigned int vt);
    void *on_switch_vt_data;
    struct wlr_cursor *cursor;
    struct wlr_xcursor_manager *cursor_manager;
    struct wlr_keyboard_group *keyboards;
    struct xkb_keymap *keymap;
    struct wlr_pointer_constraint_v1 *constraint;
    struct wl_list devices;
    /* Runs while clients are still offered a kind of device that is gone, and
     * the seat's switches counted when it was started. */
    struct wl_event_source *withdraw_timer;
    unsigned int withdraw_switches;
    struct wl_listener new_input;
    struct wl_listener backend_destroy;
    struct wl_listener key;
    struct wl_listener modifiers;
    struct wl_listener keyboard_leave;
    struct wl_listener keyboard_enter;
    struct wl_listener motion;
    struct wl_listener absolute;
    struct wl_listener button;
    struct wl_listener axis;
    struct wl_listener frame;
    struct wl_listener swipe_begin;
    struct wl_listener swipe_update;
    struct wl_listener swipe_end;
    struct wl_listener pinch_begin;
    struct wl_listener pinch_update;
    struct wl_listener pinch_end;
    struct wl_listener hold_begin;
    struct wl_listener hold_end;
    struct wl_listener touch_down;
    struct wl_listener touch_up;
    struct wl_listener touch_motion;
    struct wl_listener touch_cancel;
    struct wl_listener touch_frame;
    struct wl_listener request_cursor;
    struct wl_listener cursor_shape;
    /* The cursor that a client from a jail set, while it may change. */
    struct wlr_surface *jail_cursor;
    int32_t jail_hotspot_x;
    int32_t jail_hotspot_y;
    struct wl_listener jail_cursor_commit;
    struct wl_listener jail_cursor_destroy;
    struct wl_listener shell_changed;
    struct wl_listener new_constraint;
    struct wl_listener constraint_destroy;
    double last_sx;
    double last_sy;
    int touch_pointer_id;
    bool touch_pointer_valid;
    bool cursor_locked;
    bool consumed_keys[768];
    bool forwarded_keys[768];
    bool gesture_active;
    int gesture_fingers;
    enum hikaru_gesture_kind gesture_kind;
    double gesture_dx;
    double gesture_dy;
    double gesture_scale;
};

/* A new reference, or NULL when the names do not compile. */
struct xkb_keymap *hikaru_input_build_keymap(const struct hikaru_config *config);
/* Consumes `keymap` on success and on failure. Failure leaves the previous map. */
bool hikaru_input_install_keymap(struct hikaru_input_adapter *adapter, struct xkb_keymap *keymap);
/* Starts the configured terminal command with a launch token. */
void hikaru_input_launch_terminal(struct hikaru_input_adapter *adapter);

bool hikaru_input_init(struct hikaru_input_adapter *adapter,
    struct hikaru_shell_adapter *shell, struct wlr_backend *backend,
    struct hikaru_config *config, struct hikaru_processes *processes);
void hikaru_input_finish(struct hikaru_input_adapter *adapter);
void hikaru_input_apply_repeat(struct hikaru_input_adapter *adapter);
void hikaru_input_apply_pointer(struct hikaru_input_adapter *adapter);
void hikaru_input_apply_cursor(struct hikaru_input_adapter *adapter);
/* The picture of the cursor was lost with the renderer. */
void hikaru_input_redraw_cursor(struct hikaru_input_adapter *adapter);

#endif
