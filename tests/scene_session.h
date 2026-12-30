/* A whole Hikaru session in the test's own process: one headless output, a
 * keyboard, a pointer, and a touch screen, driven by the test. Its clients:
 * scene_client.h. */
#ifndef HIKARU_SCENE_SESSION_H
#define HIKARU_SCENE_SESSION_H

#include "hikaru_input.h"
#include "hikaru_jail.h"
#include "hikaru_lock.h"
#include "hikaru_process.h"
#include "hikaru_xwayland.h"

#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_touch.h>

struct session {
    hikaru_state core;
    struct wl_display *display;
    struct wlr_backend *backend;
    struct wlr_renderer *renderer;
    struct wlr_allocator *allocator;
    struct wlr_seat *seat;
    struct hikaru_config config;
    struct hikaru_processes processes;
    struct hikaru_output_adapter outputs;
    struct hikaru_shell_adapter shell;
    struct hikaru_lock_adapter lock;
    struct hikaru_input_adapter input;
    struct hikaru_jail_adapter jails;
    struct hikaru_xwayland_adapter x11;
    struct wlr_keyboard keyboard;
    struct wlr_pointer pointer;
    struct wlr_touch touch;
    /* Private to the test, and its XDG_RUNTIME_DIR and XDG_STATE_HOME. */
    char directory[64];
    const char *socket;
};

void session_start(struct session *session, const char *config, int width, int height);
/* X11 programs find the session in DISPLAY from here on. */
void session_start_x11(struct session *session);
void session_finish(struct session *session);
/* One turn of the event loop. data is the session. */
void session_pump(void *data);
void session_configure(struct session *session, const char *config);
/* The same in a running session, as after hikaructl reload. */
void session_reload(struct session *session, const char *config);
/* A key binding's action, and what follows from it. */
void session_act(struct session *session, enum hikaru_action_type type, int target);
/* Moves the pointer there, and presses or releases its left button. */
void session_point(struct session *session, double x, double y);
void session_press(struct session *session, bool pressed);
/* A finger that comes down, moves, or, at (-1, -1), leaves. */
void session_touch(struct session *session, double x, double y);
void session_key(struct session *session, uint32_t keycode, bool pressed);
/* Presses and releases a key, alone, with Super, or with Super and Ctrl held. */
void session_type(struct session *session, uint32_t keycode);
void session_type_super(struct session *session, uint32_t keycode);
void session_type_super_ctrl(struct session *session, uint32_t keycode);

#endif
