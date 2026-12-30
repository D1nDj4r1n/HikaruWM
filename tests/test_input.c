#include <assert.h>
#include <fcntl.h>
#include <ftw.h>
#include "hikaru_evdev.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hikaru_test_pdeath.h"
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wlr/backend/headless.h>
#include <wlr/backend/session.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/interfaces/wlr_pointer.h>
#include <wlr/types/wlr_keyboard_group.h>
#include <wlr/render/allocator.h>
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_pointer_constraints_v1.h>

#include "hikaru_input.h"
#include "hikaru_lock.h"
#include "test_input_protocol.h"

struct test_runtime {
    hikaru_state core;
    struct wl_display *display;
    struct hikaru_output_adapter outputs;
    struct hikaru_shell_adapter shell;
    struct hikaru_lock_adapter lock;
    struct hikaru_input_adapter input;
    struct wlr_keyboard keyboards[2];
    struct wlr_pointer pointer;
    bool keyboard_alive[2];
    bool pointer_alive;
    pid_t application;
    int application_status;
    bool application_finished;
    struct wl_event_source *typing;
    size_t typing_step;
    unsigned typed_keys;
    int vt_requests;
    int last_vt;
    struct wlr_backend *backend;
    struct wlr_session session;
};

static const struct wlr_keyboard_impl keyboard_impl = { .name = "Hikaru test keyboard" };
static const struct wlr_pointer_impl pointer_impl = { .name = "Hikaru test pointer" };

static void record_vt(void *data, unsigned int vt) {
    struct test_runtime *runtime = data;
    runtime->vt_requests += 1;
    runtime->last_vt = (int)vt;
}

static void press_on(struct test_runtime *runtime, int keyboard, uint32_t keycode, bool pressed) {
    struct wlr_keyboard_key_event event = {
        .time_msec = 10, .keycode = keycode, .update_state = true,
        .state = pressed ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED
    };
    wlr_keyboard_notify_key(&runtime->keyboards[keyboard], &event);
}

static void press(struct test_runtime *runtime, uint32_t keycode, bool pressed) {
    press_on(runtime, 0, keycode, pressed);
}

static void find_keyboard(struct test_runtime *runtime, struct wlr_backend *backend, int keyboard) {
    wlr_keyboard_init(&runtime->keyboards[keyboard], &keyboard_impl, "Hikaru test keyboard");
    runtime->keyboard_alive[keyboard] = true;
    wl_signal_emit_mutable(&backend->events.new_input, &runtime->keyboards[keyboard].base);
}

static void lose_keyboard(struct test_runtime *runtime, int keyboard) {
    wlr_keyboard_finish(&runtime->keyboards[keyboard]);
    runtime->keyboard_alive[keyboard] = false;
}

static void find_pointer(struct test_runtime *runtime) {
    wlr_pointer_init(&runtime->pointer, &pointer_impl, "Hikaru test pointer");
    runtime->pointer_alive = true;
    wl_signal_emit_mutable(&runtime->backend->events.new_input, &runtime->pointer.base);
}

static void lose_devices(struct test_runtime *runtime) {
    for (int index = 0; index < 2; ++index) {
        if (runtime->keyboard_alive[index]) lose_keyboard(runtime, index);
    }
    if (runtime->pointer_alive) {
        wlr_pointer_finish(&runtime->pointer);
        runtime->pointer_alive = false;
    }
}

/* The lock of an idle session counts from here: any key, motion, or button. */
static void test_input_counts_as_activity(struct test_runtime *runtime) {
    const int64_t *last = &runtime->core.idle.last_input_ms;
    hikaru_state_note_input(&runtime->core, 1);
    press(runtime, KEY_F2, true);
    assert(*last > 1 && runtime->core.idle.waiting_since_ms == *last);
    press(runtime, KEY_F2, false);
    hikaru_state_note_input(&runtime->core, 1);
    /* No distance: the tests that follow know where the pointer is. */
    struct wlr_pointer_motion_event motion = {.pointer = &runtime->pointer, .time_msec = 10};
    wl_signal_emit_mutable(&runtime->pointer.events.motion, &motion);
    assert(*last > 1);
    hikaru_state_note_input(&runtime->core, 1);
    struct wlr_pointer_axis_event axis = {.pointer = &runtime->pointer, .time_msec = 10, .delta = 1};
    wl_signal_emit_mutable(&runtime->pointer.events.axis, &axis);
    assert(*last > 1);
}

/* Ctrl+Alt+F1..F12 asks for a console when there is a seat to ask. Without
 * one (nested, headless) the key is not ours to take. The rest of the test
 * keeps the seat and repeats this under an input method, an inhibitor, and
 * the lock. */
static void test_virtual_terminal_keys(struct test_runtime *runtime) {
    press(runtime, KEY_LEFTCTRL, true);
    press(runtime, KEY_LEFTALT, true);
    press(runtime, KEY_F2, true);
    assert(!runtime->input.consumed_keys[KEY_F2]);
    press(runtime, KEY_F2, false);
    runtime->input.on_switch_vt = record_vt;
    runtime->input.on_switch_vt_data = runtime;
    const uint32_t keys[] = { KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9,
        KEY_F10, KEY_F11, KEY_F12 };
    for (int index = 0; index < 12; ++index) {
        press(runtime, keys[index], true);
        assert(runtime->vt_requests == index + 1 && runtime->last_vt == index + 1);
        press(runtime, keys[index], false);
        assert(runtime->vt_requests == index + 1);
    }
    press(runtime, KEY_LEFTALT, false);
    press(runtime, KEY_F1, true);
    press(runtime, KEY_F1, false);
    press(runtime, KEY_LEFTCTRL, false);
    press(runtime, KEY_F1, true);
    press(runtime, KEY_F1, false);
    assert(runtime->vt_requests == 12);
    assert(runtime->core.input.pressed_key_count == 0);
    runtime->vt_requests = 0;
    runtime->last_vt = 0;
}

/* A keyboard goes with Ctrl and Alt held: all of them do when Ctrl+Alt+F2
 * gives the seat away, one does when its plug is pulled. What it held is up
 * then, for the session and for the keyboards that stay. Else the first
 * letters typed after the return are Ctrl+Alt with a letter, and a lock
 * screen refuses the right password. */
static void test_modifiers_leave_with_their_keyboard(struct test_runtime *runtime, struct wlr_backend *backend) {
    struct wlr_keyboard *group = &runtime->input.keyboards->keyboard;
    /* One of two goes, while the other holds Shift. */
    press_on(runtime, 1, KEY_LEFTSHIFT, true);
    press(runtime, KEY_LEFTCTRL, true);
    press(runtime, KEY_LEFTALT, true);
    assert(wlr_keyboard_get_modifiers(group) == (WLR_MODIFIER_SHIFT | WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT));
    lose_keyboard(runtime, 0);
    assert(wlr_keyboard_get_modifiers(group) == WLR_MODIFIER_SHIFT);
    press_on(runtime, 1, KEY_LEFTSHIFT, false);
    assert(wlr_keyboard_get_modifiers(group) == 0);
    /* The one that stayed had been told of Ctrl and Alt; it does not bring
     * them back. */
    press_on(runtime, 1, KEY_LEFTSHIFT, true);
    assert(wlr_keyboard_get_modifiers(group) == WLR_MODIFIER_SHIFT);
    press_on(runtime, 1, KEY_LEFTSHIFT, false);
    find_keyboard(runtime, backend, 0);
    assert(wlr_keyboard_get_modifiers(group) == 0);

    /* All go with the seat, and come back with nothing held. */
    press(runtime, KEY_LEFTCTRL, true);
    press(runtime, KEY_LEFTALT, true);
    press(runtime, KEY_F2, true);
    lose_keyboard(runtime, 0);
    lose_keyboard(runtime, 1);
    assert(runtime->core.input.pressed_key_count == 0 && !runtime->input.consumed_keys[KEY_F2]);
    assert(wlr_keyboard_get_modifiers(group) == 0);
    find_keyboard(runtime, backend, 0);
    find_keyboard(runtime, backend, 1);
    assert(wlr_keyboard_get_modifiers(group) == 0);
    /* Held modifiers work as before. */
    press(runtime, KEY_LEFTCTRL, true);
    assert(wlr_keyboard_get_modifiers(group) == WLR_MODIFIER_CTRL);
    press(runtime, KEY_LEFTCTRL, false);
    assert(wlr_keyboard_get_modifiers(group) == 0);

    /* Caps Lock is no held key: it stays on, and each keyboard that comes
     * knows, so its light is right. */
    press(runtime, KEY_CAPSLOCK, true);
    press(runtime, KEY_CAPSLOCK, false);
    lose_keyboard(runtime, 0);
    lose_keyboard(runtime, 1);
    find_keyboard(runtime, backend, 0);
    find_keyboard(runtime, backend, 1);
    assert(group->modifiers.locked == WLR_MODIFIER_CAPS && wlr_keyboard_get_modifiers(group) == 0);
    assert(runtime->keyboards[1].modifiers.locked == WLR_MODIFIER_CAPS);
    assert(runtime->keyboards[1].leds & WLR_LED_CAPS_LOCK);
    press(runtime, KEY_LEFTSHIFT, true);
    press(runtime, KEY_LEFTSHIFT, false);
    assert(group->modifiers.locked == WLR_MODIFIER_CAPS);
    press(runtime, KEY_CAPSLOCK, true);
    press(runtime, KEY_CAPSLOCK, false);
    assert(group->modifiers.locked == 0 && wlr_keyboard_get_modifiers(group) == 0);
    assert(runtime->core.input.pressed_key_count == 0);
    runtime->vt_requests = 0;
    runtime->last_vt = 0;
}

static void test_repeat_without_keymap_reset(struct test_runtime *runtime) {
    struct wlr_keyboard *group = &runtime->input.keyboards->keyboard;
    struct xkb_keymap *maps[] = {group->keymap, runtime->keyboards[0].keymap, runtime->keyboards[1].keymap};
    struct xkb_state *states[] = {group->xkb_state, runtime->keyboards[0].xkb_state, runtime->keyboards[1].xkb_state};
    struct wlr_keyboard_key_event event = {
        .time_msec = 10, .keycode = KEY_LEFTSHIFT, .state = WL_KEYBOARD_KEY_STATE_PRESSED, .update_state = true
    };
    wlr_keyboard_notify_key(&runtime->keyboards[0], &event);
    assert(runtime->core.input.pressed_key_count == 1);
    const uint32_t modifiers = wlr_keyboard_get_modifiers(group);
    assert(modifiers & WLR_MODIFIER_SHIFT);
    runtime->input.config->repeat_rate = 40;
    runtime->input.config->repeat_delay = 700;
    hikaru_input_apply_repeat(&runtime->input);
    struct wlr_keyboard *keyboards[] = {group, &runtime->keyboards[0], &runtime->keyboards[1]};
    for (size_t index = 0; index < 3; ++index) {
        assert(keyboards[index]->keymap == maps[index] && keyboards[index]->xkb_state == states[index]);
        assert(keyboards[index]->repeat_info.rate == 40 && keyboards[index]->repeat_info.delay == 700);
    }
    assert(wlr_keyboard_get_modifiers(group) == modifiers);
    assert(runtime->core.input.pressed_key_count == 1);
    runtime->input.config->repeat_rate = 30;
    runtime->input.config->repeat_delay = 500;
    hikaru_input_apply_repeat(&runtime->input);
    event.state = WL_KEYBOARD_KEY_STATE_RELEASED;
    wlr_keyboard_notify_key(&runtime->keyboards[0], &event);
    assert(runtime->core.input.pressed_key_count == 0 && !(wlr_keyboard_get_modifiers(group) & WLR_MODIFIER_SHIFT));
}

static int type_application_text(void *data) {
    struct test_runtime *runtime = data;
    const uint32_t text_keys[] = {KEY_H, KEY_I, KEY_K, KEY_A, KEY_R, KEY_U, KEY_ENTER};
    if (runtime->core.focus.view_index >= 0) {
        if (runtime->typing_step < 8) {
            runtime->typing_step += 1;
        } else if (runtime->typed_keys < sizeof(text_keys) / sizeof(text_keys[0])) {
            struct wlr_keyboard_key_event event = { .time_msec = (uint32_t)runtime->typing_step * 25,
                .keycode = text_keys[runtime->typed_keys++], .state = WL_KEYBOARD_KEY_STATE_PRESSED, .update_state = true };
            wlr_keyboard_notify_key(&runtime->keyboards[0], &event);
            event.state = WL_KEYBOARD_KEY_STATE_RELEASED;
            wlr_keyboard_notify_key(&runtime->keyboards[0], &event);
            runtime->typing_step += 1;
        }
    }
    if (runtime->typed_keys < sizeof(text_keys) / sizeof(text_keys[0])) {
        assert(wl_event_source_timer_update(runtime->typing, 25) == 0);
    }
    return 0;
}

static int application_exited(int signal_number, void *data) {
    struct test_runtime *runtime = data;
    (void)signal_number;
    if (waitpid(runtime->application, &runtime->application_status, WNOHANG) == runtime->application) {
        runtime->application_finished = true;
        wl_display_terminate(runtime->display);
    }
    return 0;
}

static int remove_test_entry(const char *path, const struct stat *metadata, int type, struct FTW *walk) {
    (void)metadata; (void)type; (void)walk;
    return remove(path);
}

static int dispatch_control(int descriptor, uint32_t mask, void *data) {
    struct test_runtime *runtime = data;
    (void)mask;
    struct test_input_request request;
    ssize_t bytes = recv(descriptor, &request, sizeof(request), 0);
    if (bytes == 0) {
        wl_display_terminate(runtime->display);
        return 0;
    }
    assert(bytes == sizeof(request));
    switch (request.command) {
    case TEST_INPUT_SNAPSHOT:
        break;
    case TEST_INPUT_KEY: {
        assert(request.device >= 0 && request.device < 2 && runtime->keyboard_alive[request.device]);
        struct wlr_keyboard_key_event event = {
            .time_msec = 100, .keycode = request.code, .state = request.state, .update_state = true
        };
        wlr_keyboard_notify_key(&runtime->keyboards[request.device], &event);
        break;
    }
    case TEST_INPUT_MOTION: {
        assert(runtime->pointer_alive);
        struct wlr_pointer_motion_event event = { .pointer = &runtime->pointer, .time_msec = 100,
            .delta_x = request.x, .delta_y = request.y, .unaccel_dx = request.x, .unaccel_dy = request.y };
        wl_signal_emit_mutable(&runtime->pointer.events.motion, &event);
        wl_signal_emit_mutable(&runtime->pointer.events.frame, &runtime->pointer);
        break;
    }
    case TEST_INPUT_BUTTON: {
        assert(runtime->pointer_alive);
        struct wlr_pointer_button_event event = { .pointer = &runtime->pointer, .time_msec = 100,
            .button = request.code, .state = request.state };
        wl_signal_emit_mutable(&runtime->pointer.events.button, &event);
        wl_signal_emit_mutable(&runtime->pointer.events.frame, &runtime->pointer);
        break;
    }
    case TEST_INPUT_AXIS: {
        assert(runtime->pointer_alive);
        struct wlr_pointer_axis_event event = { .pointer = &runtime->pointer, .time_msec = 100,
            .orientation = WL_POINTER_AXIS_VERTICAL_SCROLL,
            .source = WL_POINTER_AXIS_SOURCE_WHEEL,
            .relative_direction = WL_POINTER_AXIS_RELATIVE_DIRECTION_IDENTICAL,
            .delta = 10, .delta_discrete = WLR_POINTER_AXIS_DISCRETE_STEP };
        wl_signal_emit_mutable(&runtime->pointer.events.axis, &event);
        wl_signal_emit_mutable(&runtime->pointer.events.frame, &runtime->pointer);
        break;
    }
    case TEST_INPUT_REMOVE_KEYBOARD:
        assert(request.device >= 0 && request.device < 2 && runtime->keyboard_alive[request.device]);
        wlr_keyboard_finish(&runtime->keyboards[request.device]);
        runtime->keyboard_alive[request.device] = false;
        break;
    case TEST_INPUT_ADD_HELD_KEYBOARD: {
        assert(request.device >= 0 && request.device < 2 && !runtime->keyboard_alive[request.device]);
        wlr_keyboard_init(&runtime->keyboards[request.device], &keyboard_impl, "Hikaru test keyboard");
        runtime->keyboard_alive[request.device] = true;
        assert(wlr_keyboard_set_keymap(&runtime->keyboards[request.device], runtime->input.keymap));
        struct wlr_keyboard_key_event event = {
            .time_msec = 100, .keycode = request.code, .state = WL_KEYBOARD_KEY_STATE_PRESSED, .update_state = true
        };
        wlr_keyboard_notify_key(&runtime->keyboards[request.device], &event);
        runtime->input.new_input.notify(&runtime->input.new_input, &runtime->keyboards[request.device].base);
        break;
    }
    case TEST_INPUT_SEAT_AWAY:
        runtime->session.active = false;
        wl_signal_emit_mutable(&runtime->session.events.active, NULL);
        if (request.state != 0) lose_devices(runtime);
        break;
    case TEST_INPUT_SEAT_BACK:
        /* wlroots 0.20 resumes libinput and reads its queue only when a
         * device has something to say. So the devices that went, those that
         * came, and the key come in one go. */
        runtime->session.active = true;
        wl_signal_emit_mutable(&runtime->session.events.active, NULL);
        lose_devices(runtime);
        find_keyboard(runtime, runtime->backend, 0);
        find_keyboard(runtime, runtime->backend, 1);
        find_pointer(runtime);
        press(runtime, request.code, true);
        press(runtime, request.code, false);
        break;
    case TEST_INPUT_REMOVE_POINTER:
        assert(runtime->pointer_alive);
        wlr_pointer_finish(&runtime->pointer);
        runtime->pointer_alive = false;
        break;
    case TEST_INPUT_SWIPE: {
        assert(runtime->pointer_alive && runtime->input.cursor != NULL);
        assert(request.code >= 2);
        struct wlr_pointer_swipe_begin_event begin = {
            .pointer = &runtime->pointer, .time_msec = 100, .fingers = request.code
        };
        wl_signal_emit_mutable(&runtime->input.cursor->events.swipe_begin, &begin);
        struct wlr_pointer_swipe_update_event update = {
            .pointer = &runtime->pointer, .time_msec = 110, .fingers = request.code, .dx = 24, .dy = 0
        };
        wl_signal_emit_mutable(&runtime->input.cursor->events.swipe_update, &update);
        struct wlr_pointer_swipe_end_event end = {
            .pointer = &runtime->pointer, .time_msec = 120, .cancelled = false
        };
        wl_signal_emit_mutable(&runtime->input.cursor->events.swipe_end, &end);
        break;
    }
    case TEST_INPUT_PINCH: {
        assert(runtime->pointer_alive && runtime->input.cursor != NULL);
        struct wlr_pointer_pinch_begin_event begin = {
            .pointer = &runtime->pointer, .time_msec = 200, .fingers = 2
        };
        wl_signal_emit_mutable(&runtime->input.cursor->events.pinch_begin, &begin);
        struct wlr_pointer_pinch_update_event update = {
            .pointer = &runtime->pointer, .time_msec = 210, .fingers = 2,
            .dx = 0, .dy = 0, .scale = 2, .rotation = 15
        };
        wl_signal_emit_mutable(&runtime->input.cursor->events.pinch_update, &update);
        struct wlr_pointer_pinch_end_event end = {
            .pointer = &runtime->pointer, .time_msec = 220, .cancelled = false
        };
        wl_signal_emit_mutable(&runtime->input.cursor->events.pinch_end, &end);
        break;
    }
    case TEST_INPUT_HOLD: {
        assert(runtime->pointer_alive && runtime->input.cursor != NULL);
        struct wlr_pointer_hold_begin_event begin = {
            .pointer = &runtime->pointer, .time_msec = 300, .fingers = 1
        };
        wl_signal_emit_mutable(&runtime->input.cursor->events.hold_begin, &begin);
        struct wlr_pointer_hold_end_event end = {
            .pointer = &runtime->pointer, .time_msec = 310, .cancelled = false
        };
        wl_signal_emit_mutable(&runtime->input.cursor->events.hold_end, &end);
        break;
    }
    case TEST_INPUT_OUTPUT_CONFIGURATION: {
        struct hikaru_output *output = &runtime->core.outputs[0];
        struct hikaru_output_config config = {
            .refresh_mhz = output->refresh_mhz,
            .x = output->layout_x, .y = output->layout_y, .custom_position = output->layout_explicit
        };
        switch (request.code) {
        case 0:
        case 1:
            /* Rotated 90 and scaled x2: 1200x800 physical becomes 400x600 logical,
             * explicitly repositioned so local-coordinate translation is exercised too. */
            config.width = 1200; config.height = 800;
            config.scale = 2.0f; config.transform = HIKARU_TRANSFORM_90; config.enabled = true;
            config.x = 200; config.y = 100; config.custom_position = true;
            break;
        case 2:
            /* Disable without otherwise changing the pending mode/transform/scale. */
            config.width = output->width; config.height = output->height;
            config.scale = output->scale; config.transform = output->transform; config.enabled = false;
            break;
        case 3:
            /* Back to the original single-output default: packed placement. */
            config.width = 800; config.height = 600;
            config.scale = 1.0f; config.transform = HIKARU_TRANSFORM_NORMAL; config.enabled = true;
            config.x = 0; config.y = 0; config.custom_position = false;
            break;
        default:
            assert(false);
        }
        struct hikaru_change_set changes;
        assert(hikaru_state_prepare_output(&runtime->core, output->id, &config, &changes));
        assert(hikaru_output_reconcile(&runtime->outputs, &changes));
        break;
    }
    }
    assert(hikaru_state_is_valid(&runtime->core));
    const int focus_index = runtime->core.focus.view_index;
    const struct test_input_reply reply = {
        .clients = runtime->core.client_count, .surfaces = runtime->core.surface_count,
        .views = runtime->core.view_count,
        .focus_view_id = focus_index >= 0 ? runtime->core.views[focus_index].id : -1,
        .pointer_surface_id = runtime->core.input.pointer_surface_id,
        .selection_client_id =
            hikaru_state_selection_owner(&runtime->core, HIKARU_SELECTION_CLIPBOARD, NULL),
        .keyboards = runtime->core.input.keyboard_count, .pointers = runtime->core.input.pointer_count,
        .pressed_keys = (int)runtime->core.input.pressed_key_count,
        .shortcut_inhibit = hikaru_shell_shortcuts_inhibited(&runtime->shell),
        .pointer_x = (int)runtime->core.input.pointer_x,
        .pointer_y = (int)runtime->core.input.pointer_y,
        .pointer_locked = runtime->input.constraint != NULL &&
            runtime->input.constraint->type == WLR_POINTER_CONSTRAINT_V1_LOCKED,
        .pointer_confined = runtime->input.constraint != NULL &&
            runtime->input.constraint->type == WLR_POINTER_CONSTRAINT_V1_CONFINED,
        .ime = hikaru_shell_input_method_bound(&runtime->shell),
        .ime_grab = hikaru_shell_im_keyboard_grab(&runtime->shell) != NULL,
        .primary_selection_client_id =
            hikaru_state_selection_owner(&runtime->core, HIKARU_SELECTION_PRIMARY, NULL),
        .vt_requests = runtime->vt_requests, .last_vt = runtime->last_vt
    };
    wl_display_flush_clients(runtime->display);
    assert(send(descriptor, &reply, sizeof(reply), MSG_NOSIGNAL) == sizeof(reply));
    return 0;
}

int main(int argc, char **argv) {
    const bool application_mode = argc >= 3 && strcmp(argv[1], "--application") == 0;
    const bool lock_mode = argc == 3 && strcmp(argv[1], "--lock-isolation") == 0;
    assert(application_mode || lock_mode || argc == 2);
    alarm(20);
    char directory[] = "/tmp/hikaru-input-XXXXXX";
    assert(mkdtemp(directory) != NULL && setenv("XDG_RUNTIME_DIR", directory, 1) == 0);
    assert(setenv("XDG_CONFIG_HOME", directory, 1) == 0 && setenv("XDG_CACHE_HOME", directory, 1) == 0);
    assert(setenv("XKB_DEFAULT_LAYOUT", "us", 1) == 0);
    struct test_runtime runtime = {0};
    hikaru_state_init(&runtime.core);
    runtime.display = wl_display_create();
    assert(runtime.display != NULL);
    struct wlr_backend *backend = wlr_headless_backend_create(wl_display_get_event_loop(runtime.display));
    assert(backend != NULL);
    struct wlr_renderer *renderer = wlr_pixman_renderer_create();
    assert(renderer != NULL && wlr_renderer_init_wl_display(renderer, runtime.display));
    struct wlr_allocator *allocator = wlr_allocator_autocreate(backend, renderer);
    assert(allocator != NULL);
    assert(hikaru_output_adapter_init(&runtime.outputs, &runtime.core, runtime.display, backend, allocator, renderer));
    struct wlr_compositor *compositor = wlr_compositor_create(runtime.display, 6, renderer);
    struct wlr_seat *seat = wlr_seat_create(runtime.display, "seat0");
    assert(compositor != NULL && seat != NULL && wlr_subcompositor_create(runtime.display) != NULL);
    assert(hikaru_shell_init(&runtime.shell, &runtime.core, runtime.display, compositor, seat, &runtime.outputs));
    assert(hikaru_lock_init(&runtime.lock, &runtime.shell));
    runtime.shell.lock = &runtime.lock;
    runtime.backend = backend;
    runtime.session.active = true;
    wl_signal_init(&runtime.session.events.active);
    wl_signal_init(&runtime.session.events.destroy);
    hikaru_output_follow_session(&runtime.outputs, &runtime.session);
    assert(hikaru_input_init(&runtime.input, &runtime.shell, backend, NULL, NULL));
    assert(wlr_backend_start(backend));
    assert(wlr_headless_add_output(backend, 800, 600) != NULL);
    for (int index = 0; index < 2; ++index) {
        find_keyboard(&runtime, backend, index);
    }
    test_repeat_without_keymap_reset(&runtime);
    test_virtual_terminal_keys(&runtime);
    test_modifiers_leave_with_their_keyboard(&runtime, backend);
    find_pointer(&runtime);
    test_input_counts_as_activity(&runtime);
    const char *socket = wl_display_add_socket_auto(runtime.display);
    assert(socket != NULL);
    assert(setenv("WAYLAND_DISPLAY", socket, 1) == 0 && unsetenv("WAYLAND_SOCKET") == 0);
    assert(setenv("GDK_BACKEND", "wayland", 1) == 0 && setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1) == 0);
    char result_path[256];
    assert(snprintf(result_path, sizeof(result_path), "%s/input-result", directory) > 0);
    assert(setenv("HIKARU_TEST_INPUT_RESULT", result_path, 1) == 0);
    int control[2];
    assert(socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, control) == 0);
    const pid_t parent = getpid();
    pid_t client = fork();
    assert(client >= 0);
    if (client == 0) {
        assert(hikaru_test_arm_parent_death());
        if (getppid() != parent) _exit(127);
        close(control[0]);
        if (application_mode) {
            close(control[1]);
            execvp(argv[2], &argv[2]);
            _exit(127);
        }
        assert(fcntl(control[1], F_SETFD, 0) == 0);
        char descriptor[32];
        assert(snprintf(descriptor, sizeof(descriptor), "%d", control[1]) > 0);
        const char *executable = argv[lock_mode ? 2 : 1];
        execl(executable, executable, lock_mode ? "--lock-input-client" : "--input-client",
            socket, descriptor, (char *)NULL);
        _exit(127);
    }
    close(control[1]);
    struct wl_event_loop *loop = wl_display_get_event_loop(runtime.display);
    runtime.application = client;
    struct wl_event_source *source = application_mode ?
        wl_event_loop_add_signal(loop, SIGCHLD, application_exited, &runtime) :
        wl_event_loop_add_fd(loop, control[0], WL_EVENT_READABLE, dispatch_control, &runtime);
    assert(source != NULL);
    if (application_mode) {
        runtime.typing = wl_event_loop_add_timer(loop, type_application_text, &runtime);
        assert(runtime.typing != NULL && wl_event_source_timer_update(runtime.typing, 25) == 0);
    }
    wl_display_run(runtime.display);
    int status;
    if (application_mode) {
        assert(runtime.application_finished && runtime.typed_keys == 7);
        status = runtime.application_status;
        wl_event_source_remove(runtime.typing);
        FILE *result = fopen(result_path, "r");
        assert(result != NULL);
        char text[64];
        assert(fgets(text, sizeof(text), result) != NULL && strcmp(text, "hikaru\n") == 0);
        assert(fclose(result) == 0);
        puts("Backend key events reached the real terminal child process.");
    } else {
        assert(waitpid(client, &status, 0) == client);
    }
    wl_event_source_remove(source);
    close(control[0]);
    wl_display_destroy_clients(runtime.display);
    for (int index = 0; index < 2; ++index) {
        if (runtime.keyboard_alive[index]) wlr_keyboard_finish(&runtime.keyboards[index]);
    }
    if (runtime.pointer_alive) wlr_pointer_finish(&runtime.pointer);
    hikaru_input_finish(&runtime.input);
    hikaru_lock_finish(&runtime.lock);
    hikaru_shell_finish(&runtime.shell);
    assert(runtime.core.client_count == 0 && runtime.core.surface_count == 0 && runtime.core.view_count == 0);
    assert(runtime.core.input.keyboard_count == 0 && runtime.core.input.pointer_count == 0);
    wlr_seat_destroy(seat);
    hikaru_output_adapter_finish(&runtime.outputs);
    wlr_backend_destroy(backend);
    wlr_allocator_destroy(allocator);
    wlr_renderer_destroy(renderer);
    wl_display_destroy(runtime.display);
    hikaru_output_adapter_destroy_scene(&runtime.outputs);
    assert(nftw(directory, remove_test_entry, 32, FTW_DEPTH | FTW_PHYS) == 0);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    alarm(0);
    return 0;
}
