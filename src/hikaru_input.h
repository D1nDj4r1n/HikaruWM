#ifndef HIKARU_INPUT_H
#define HIKARU_INPUT_H

#include "hikaru_shell.h"

struct wlr_cursor;
struct wlr_keyboard_group;
struct wlr_xcursor_manager;
struct xkb_keymap;

struct hikaru_input_adapter {
    struct hikaru_shell_adapter *shell;
    struct wlr_cursor *cursor;
    struct wlr_xcursor_manager *cursor_manager;
    struct wlr_keyboard_group *keyboards;
    struct xkb_keymap *keymap;
    struct wl_list devices;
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
    struct wl_listener request_cursor;
    struct wl_listener shell_changed;
    struct wl_event_source *children;
    bool consumed_keys[768];
    bool forwarded_keys[768];
};

bool hikaru_input_init(struct hikaru_input_adapter *adapter,
    struct hikaru_shell_adapter *shell, struct wlr_backend *backend);
void hikaru_input_finish(struct hikaru_input_adapter *adapter);

#endif