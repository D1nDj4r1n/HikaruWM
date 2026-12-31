#include "scene_session.h"
#include "software_gpu.h"

#include <assert.h>
#include "hikaru_evdev.h"
#include <ftw.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wlr/backend/headless.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/interfaces/wlr_pointer.h>
#include <wlr/interfaces/wlr_touch.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_subcompositor.h>

static const struct wlr_keyboard_impl keyboard_impl = { .name = "Hikaru test keyboard" };
static const struct wlr_pointer_impl pointer_impl = { .name = "Hikaru test pointer" };
static const struct wlr_touch_impl touch_impl = { .name = "Hikaru test touch screen" };

void session_pump(void *data) {
    struct session *session = data;
    wl_display_flush_clients(session->display);
    assert(wl_event_loop_dispatch(wl_display_get_event_loop(session->display), 2) >= 0);
    wl_display_flush_clients(session->display);
}

void session_configure(struct session *session, const char *config) {
    if (!hikaru_config_parse(&session->config, config)) {
        fprintf(stderr, "configuration: %s\n", session->config.error);
        abort();
    }
    assert(hikaru_config_apply_state(&session->config, &session->core));
}

void session_reload(struct session *session, const char *config) {
    const struct hikaru_change_set changes = { .flags = HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS };
    session_configure(session, config);
    hikaru_shell_reconcile(&session->shell, &changes);
    hikaru_jails_follow(&session->jails);
}

void session_act(struct session *session, enum hikaru_action_type type, int target) {
    const struct hikaru_action action = { .type = type, .target_id = target };
    struct hikaru_change_set changes;
    if (!hikaru_state_apply_action(&session->core, &action, &changes)) {
        fprintf(stderr, "Core refused action %d with target %d\n", (int)type, target);
        abort();
    }
    hikaru_shell_reconcile(&session->shell, &changes);
}

void session_point(struct session *session, double x, double y) {
    const double dx = x - session->core.input.pointer_x, dy = y - session->core.input.pointer_y;
    struct wlr_pointer_motion_event event = {
        .pointer = &session->pointer, .time_msec = 10,
        .delta_x = dx, .delta_y = dy, .unaccel_dx = dx, .unaccel_dy = dy
    };
    wl_signal_emit_mutable(&session->pointer.events.motion, &event);
    wl_signal_emit_mutable(&session->pointer.events.frame, &session->pointer);
}

void session_press(struct session *session, bool pressed) {
    struct wlr_pointer_button_event event = {
        .pointer = &session->pointer, .time_msec = 10, .button = BTN_LEFT,
        .state = pressed ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED
    };
    wl_signal_emit_mutable(&session->pointer.events.button, &event);
    wl_signal_emit_mutable(&session->pointer.events.frame, &session->pointer);
}

void session_touch(struct session *session, double x, double y) {
    struct hikaru_box output;
    assert(hikaru_state_output_geometry(&session->core, session->core.outputs[0].id, &output));
    x /= output.width;
    y /= output.height;
    if (x < 0) {
        struct wlr_touch_up_event event = { .touch = &session->touch, .time_msec = 10, .touch_id = 1 };
        wl_signal_emit_mutable(&session->touch.events.up, &event);
    } else if (!session->input.touch_pointer_valid) {
        struct wlr_touch_down_event event = { .touch = &session->touch, .time_msec = 10, .touch_id = 1, .x = x, .y = y };
        wl_signal_emit_mutable(&session->touch.events.down, &event);
    } else {
        struct wlr_touch_motion_event event = { .touch = &session->touch, .time_msec = 10, .touch_id = 1, .x = x, .y = y };
        wl_signal_emit_mutable(&session->touch.events.motion, &event);
    }
    wl_signal_emit_mutable(&session->touch.events.frame, NULL);
}

void session_key(struct session *session, uint32_t keycode, bool pressed) {
    struct wlr_keyboard_key_event event = {
        .time_msec = 10, .keycode = keycode, .update_state = true,
        .state = pressed ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED
    };
    wlr_keyboard_notify_key(&session->keyboard, &event);
}

void session_type(struct session *session, uint32_t keycode) {
    session_key(session, keycode, true);
    session_key(session, keycode, false);
}

void session_type_super(struct session *session, uint32_t keycode) {
    session_key(session, KEY_LEFTMETA, true);
    session_type(session, keycode);
    session_key(session, KEY_LEFTMETA, false);
}

void session_type_super_ctrl(struct session *session, uint32_t keycode) {
    session_key(session, KEY_LEFTCTRL, true);
    session_type_super(session, keycode);
    session_key(session, KEY_LEFTCTRL, false);
}

void session_start(struct session *session, const char *config, int width, int height) {
    memset(session, 0, sizeof(*session));
    /* As in hikaru_runtime.c. */
    signal(SIGPIPE, SIG_IGN);
    if (getenv("HIKARU_TEST_GPU") != NULL) {
        software_gpu_use();
    } else {
        assert(setenv("WLR_RENDERER", "pixman", 1) == 0);
    }
    snprintf(session->directory, sizeof(session->directory), "/tmp/hikaru-scene-XXXXXX");
    assert(mkdtemp(session->directory) != NULL && setenv("XDG_RUNTIME_DIR", session->directory, 1) == 0);
    assert(setenv("XDG_STATE_HOME", session->directory, 1) == 0);
    assert(unsetenv("WAYLAND_DISPLAY") == 0 && unsetenv("WAYLAND_SOCKET") == 0);
    hikaru_state_init(&session->core);
    session_configure(session, config);
    session->display = wl_display_create();
    assert(session->display != NULL);
    struct wl_event_loop *loop = wl_display_get_event_loop(session->display);
    assert(hikaru_processes_init(&session->processes, loop));
    session->backend = wlr_headless_backend_create(loop);
    assert(session->backend != NULL);
    const bool renderer = hikaru_renderer_init(&session->renderer, session->display, session->backend);
    if (software_gpu_used() && !(renderer && software_gpu_draws(session->renderer.renderer, session->renderer.allocator))) {
        /* Not every Mesa can. CI says where it has to. */
        fprintf(stderr, "skipped: Mesa does not draw with OpenGL here\n");
        assert(getenv("HIKARU_TEST_GPU_REQUIRED") == NULL);
        remove(session->directory);
        exit(77);
    }
    assert(renderer);
    assert(hikaru_output_adapter_init(&session->outputs, &session->core, session->display, session->backend,
        session->renderer.allocator, session->renderer.renderer));
    struct wlr_compositor *compositor = wlr_compositor_create(session->display, 6, session->renderer.renderer);
    session->seat = wlr_seat_create(session->display, "seat0");
    assert(compositor != NULL && session->seat != NULL && wlr_subcompositor_create(session->display) != NULL);
    assert(hikaru_shell_init(&session->shell, &session->core, session->display, compositor, session->seat,
        &session->outputs));
    session->shell.processes = &session->processes;
    assert(hikaru_lock_init(&session->lock, &session->shell));
    session->shell.lock = &session->lock;
    assert(hikaru_input_init(&session->input, &session->shell, session->backend, &session->config,
        &session->processes));
    hikaru_renderer_follow(&session->renderer, &session->shell, &session->input);
    assert(wlr_backend_start(session->backend) &&
        wlr_headless_add_output(session->backend, (unsigned)width, (unsigned)height) != NULL);
    wlr_keyboard_init(&session->keyboard, &keyboard_impl, keyboard_impl.name);
    wl_signal_emit_mutable(&session->backend->events.new_input, &session->keyboard.base);
    wlr_pointer_init(&session->pointer, &pointer_impl, pointer_impl.name);
    wl_signal_emit_mutable(&session->backend->events.new_input, &session->pointer.base);
    wlr_touch_init(&session->touch, &touch_impl, touch_impl.name);
    wl_signal_emit_mutable(&session->backend->events.new_input, &session->touch.base);
    session->socket = wl_display_add_socket_auto(session->display);
    assert(session->socket != NULL);
    hikaru_jails_init(&session->jails, &session->shell);
    session->shell.jails = &session->jails;
    hikaru_jails_follow(&session->jails);
}

void session_start_x11(struct session *session) {
    assert(hikaru_xwayland_init(&session->x11, &session->shell) && session->x11.server != NULL);
}

static int remove_entry(const char *path, const struct stat *metadata, int kind, struct FTW *walk) {
    (void)metadata;
    (void)kind;
    (void)walk;
    return remove(path);
}

void session_finish(struct session *session) {
    wl_display_destroy_clients(session->display);
    wlr_touch_finish(&session->touch);
    wlr_pointer_finish(&session->pointer);
    wlr_keyboard_finish(&session->keyboard);
    hikaru_input_finish(&session->input);
    if (session->x11.server != NULL) {
        hikaru_xwayland_finish(&session->x11);
    }
    hikaru_lock_finish(&session->lock);
    hikaru_jails_finish(&session->jails);
    hikaru_shell_finish(&session->shell);
    hikaru_processes_finish(&session->processes);
    assert(session->core.client_count == 0 && session->core.surface_count == 0 && session->core.view_count == 0);
    wlr_seat_destroy(session->seat);
    hikaru_output_adapter_finish(&session->outputs);
    wlr_backend_destroy(session->backend);
    hikaru_renderer_finish(&session->renderer);
    wl_display_destroy(session->display);
    hikaru_output_adapter_destroy_scene(&session->outputs);
    assert(nftw(session->directory, remove_entry, 16, FTW_DEPTH | FTW_PHYS) == 0);
}
