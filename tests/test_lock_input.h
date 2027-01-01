/* Included by test_runtime.c to reuse its real Wayland clients and input pipe.
 * Ordinary application, IME and locker have separate Wayland connections. */
struct lock_input_globals {
    struct zwp_input_method_manager_v2 *ime;
    struct ext_session_lock_manager_v1 *lock;
};

struct ime_probe {
    bool keymap;
    bool repeat;
    unsigned presses[768];
    unsigned releases[768];
    unsigned modifiers;
    unsigned deactivations;
};

static void lock_input_global(void *data, struct wl_registry *registry, uint32_t name,
        const char *interface, uint32_t version) {
    struct lock_input_globals *globals = data;
    (void)version;
    if (strcmp(interface, zwp_input_method_manager_v2_interface.name) == 0) {
        globals->ime = wl_registry_bind(registry, name, &zwp_input_method_manager_v2_interface, 1);
    } else if (strcmp(interface, ext_session_lock_manager_v1_interface.name) == 0) {
        globals->lock = wl_registry_bind(registry, name, &ext_session_lock_manager_v1_interface, 1);
    }
}

static const struct wl_registry_listener lock_input_globals_listener = {
    .global = lock_input_global, .global_remove = registry_remove
};

static struct wl_registry *get_lock_globals(struct wl_display *display, struct lock_input_globals *globals) {
    struct wl_registry *registry = wl_display_get_registry(display);
    assert(wl_registry_add_listener(registry, &lock_input_globals_listener, globals) == 0);
    assert(wl_display_roundtrip(display) >= 0 && globals->ime != NULL && globals->lock != NULL);
    return registry;
}

static void finish_lock_globals(struct wl_registry *registry, struct lock_input_globals *globals) {
    zwp_input_method_manager_v2_destroy(globals->ime);
    ext_session_lock_manager_v1_destroy(globals->lock);
    wl_registry_destroy(registry);
}

static void ime_keymap(void *data, struct zwp_input_method_keyboard_grab_v2 *grab,
        uint32_t format, int32_t fd, uint32_t size) {
    struct ime_probe *probe = data;
    (void)grab;
    assert(format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 && size > 0 && fd >= 0);
    close(fd);
    probe->keymap = true;
}

static void ime_key(void *data, struct zwp_input_method_keyboard_grab_v2 *grab,
        uint32_t serial, uint32_t time, uint32_t key, uint32_t state) {
    struct ime_probe *probe = data;
    (void)grab; (void)serial; (void)time;
    assert(key < 768);
    if (state == WL_KEYBOARD_KEY_STATE_PRESSED) probe->presses[key] += 1;
    else probe->releases[key] += 1;
}

static void ime_modifiers(void *data, struct zwp_input_method_keyboard_grab_v2 *grab,
        uint32_t serial, uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group) {
    struct ime_probe *probe = data;
    (void)grab; (void)serial; (void)depressed; (void)latched; (void)locked; (void)group;
    probe->modifiers += 1;
}

static void ime_repeat(void *data, struct zwp_input_method_keyboard_grab_v2 *grab,
        int32_t rate, int32_t delay) {
    struct ime_probe *probe = data;
    (void)grab;
    assert(rate == 30 && delay == 500);
    probe->repeat = true;
}

static const struct zwp_input_method_keyboard_grab_v2_listener ime_grab_listener = {
    .keymap = ime_keymap, .key = ime_key, .modifiers = ime_modifiers, .repeat_info = ime_repeat
};

static void ime_deactivate(void *data, struct zwp_input_method_v2 *method) {
    struct ime_probe *probe = data;
    (void)method;
    probe->deactivations += 1;
}

static void ime_done(void *data, struct zwp_input_method_v2 *method) {
    (void)data; (void)method;
}

static void ime_unavailable(void *data, struct zwp_input_method_v2 *method) {
    (void)data; (void)method;
    assert(false);
}

/* No text-input is enabled by this test; only deactivate/done are expected. */
static const struct zwp_input_method_v2_listener ime_method_listener = {
    .deactivate = ime_deactivate, .done = ime_done, .unavailable = ime_unavailable
};

struct lock_input_state {
    uint32_t width, height, serial;
    unsigned configures;
    bool configured, locked;
};

static void input_lock_configure(void *data, struct ext_session_lock_surface_v1 *surface,
        uint32_t serial, uint32_t width, uint32_t height) {
    struct lock_input_state *state = data;
    (void)surface;
    assert(width > 0 && height > 0);
    state->width = width; state->height = height; state->serial = serial;
    state->configured = true;
    state->configures += 1;
}

static void lock_input_locked(void *data, struct ext_session_lock_v1 *lock) {
    struct lock_input_state *state = data;
    (void)lock;
    state->locked = true;
}

static void lock_input_finished(void *data, struct ext_session_lock_v1 *lock) {
    (void)data; (void)lock;
    assert(false);
}

static const struct ext_session_lock_v1_listener lock_input_listener = {
    .locked = lock_input_locked, .finished = lock_input_finished
};
static const struct ext_session_lock_surface_v1_listener lock_input_surface_listener = {
    .configure = input_lock_configure
};

static int test_lock_input_client(const char *socket, int control) {
    struct test_client app, ime, locker;
    struct wl_registry *app_registry, *ime_registry, *locker_registry;
    struct wl_display *app_display = connect_input_client(socket, &app, &app_registry);
    struct test_window window;
    struct wl_buffer *buffer = input_buffer(&app);
    create_window(app_display, &app, &window, NULL, false, false);
    map_window(app_display, &window, buffer, true);
    assert(app.keyboard_surface == window.surface);
    struct wl_display *ime_display = connect_input_client(socket, &ime, &ime_registry);
    struct lock_input_globals ime_globals = {0};
    struct wl_registry *ime_extensions = get_lock_globals(ime_display, &ime_globals);
    struct ime_probe probe = {0};
    struct zwp_input_method_v2 *method = zwp_input_method_manager_v2_get_input_method(ime_globals.ime, ime.seat);
    assert(zwp_input_method_v2_add_listener(method, &ime_method_listener, &probe) == 0);
    struct zwp_input_method_keyboard_grab_v2 *grab = zwp_input_method_v2_grab_keyboard(method);
    assert(zwp_input_method_keyboard_grab_v2_add_listener(grab, &ime_grab_listener, &probe) == 0);
    assert(wl_display_roundtrip(ime_display) >= 0 && probe.keymap && probe.repeat);
    send_key(control, 0, KEY_F, true);
    send_key(control, 0, KEY_F, false);
    assert(wl_display_roundtrip(ime_display) >= 0 && wl_display_roundtrip(app_display) >= 0);
    assert(probe.presses[KEY_F] == 1 && probe.releases[KEY_F] == 1);
    assert(app.presses[KEY_F] == 0 && app.releases[KEY_F] == 0);

    struct wl_display *lock_display = connect_input_client(socket, &locker, &locker_registry);
    struct lock_input_globals lock_globals = {0};
    struct wl_registry *lock_extensions = get_lock_globals(lock_display, &lock_globals);
    struct lock_input_state state = {0};
    struct ext_session_lock_v1 *lock = ext_session_lock_manager_v1_lock(lock_globals.lock);
    assert(ext_session_lock_v1_add_listener(lock, &lock_input_listener, &state) == 0);
    struct wl_surface *surface = wl_compositor_create_surface(locker.compositor);
    struct ext_session_lock_surface_v1 *lock_surface =
        ext_session_lock_v1_get_lock_surface(lock, surface, locker.outputs[0].output);
    assert(ext_session_lock_surface_v1_add_listener(lock_surface, &lock_input_surface_listener, &state) == 0);
    while (!state.configured) assert(wl_display_dispatch(lock_display) >= 0);
    /* LOCKING already isolates the IM grab, before a locker buffer exists. */
    assert(wl_display_roundtrip(ime_display) >= 0);
    const unsigned modifiers_before = probe.modifiers;
    send_key(control, 0, KEY_LEFTSHIFT, true);
    send_key(control, 0, KEY_F, true);
    send_key(control, 0, KEY_F, false);
    send_key(control, 0, KEY_LEFTSHIFT, false);
    assert(wl_display_roundtrip(ime_display) >= 0 && wl_display_roundtrip(app_display) >= 0);
    assert(probe.presses[KEY_F] == 1 && probe.releases[KEY_F] == 1 && probe.modifiers == modifiers_before);
    assert(app.presses[KEY_F] == 0 && app.keyboard_surface == NULL);
    /* The way to another console stays open while locking and locked: it is
     * how a session whose locker died is reached. */
    expect_virtual_terminal(control, KEY_F5, 5);

    /* Deliberately wait for the protected opaque fallback before mapping. */
    while (!state.locked) assert(wl_display_dispatch(lock_display) >= 0);
    assert(locker.keyboard_surface == NULL);
    ext_session_lock_surface_v1_ack_configure(lock_surface, state.serial);
    struct wl_buffer *lock_buffer = input_buffer_size(&locker, (int)state.width, (int)state.height);
    wl_surface_attach(surface, lock_buffer, 0, 0);
    wl_surface_damage_buffer(surface, 0, 0, (int)state.width, (int)state.height);
    wl_surface_commit(surface);
    while (!state.locked) assert(wl_display_dispatch(lock_display) >= 0);
    assert(wl_display_roundtrip(lock_display) >= 0 && locker.keyboard_surface == surface);
    send_key(control, 0, KEY_LEFTSHIFT, true);
    send_key(control, 0, KEY_F, true);
    send_key(control, 0, KEY_F, false);
    send_key(control, 0, KEY_LEFTSHIFT, false);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_MOTION, .x = 20, .y = 20 });
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_BUTTON,
        .code = BTN_LEFT, .state = WL_POINTER_BUTTON_STATE_PRESSED });
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_BUTTON,
        .code = BTN_LEFT, .state = WL_POINTER_BUTTON_STATE_RELEASED });
    assert(wl_display_roundtrip(lock_display) >= 0 && wl_display_roundtrip(ime_display) >= 0 &&
        wl_display_roundtrip(app_display) >= 0);
    assert(locker.presses[KEY_F] == 1 && locker.releases[KEY_F] == 1);
    assert(locker.presses[KEY_LEFTSHIFT] == 1 && locker.releases[KEY_LEFTSHIFT] == 1);
    assert(locker.pointer_surface == surface && locker.pointer_buttons == 1 && locker.pointer_releases == 1);
    assert(probe.presses[KEY_F] == 1 && probe.releases[KEY_F] == 1 && probe.modifiers == modifiers_before);
    assert(app.presses[KEY_F] == 0 && app.pointer_buttons == 0 && app.keyboard_surface == NULL);
    expect_virtual_terminal(control, KEY_F6, 6);
    assert(wl_display_roundtrip(lock_display) >= 0 && locker.presses[KEY_F6] == 0);
    assert(input_request(control, (struct test_input_request){ .command = TEST_INPUT_SNAPSHOT }).focus_view_id == -1);

    unsigned configures = state.configures;
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_OUTPUT_CONFIGURATION, .code = 0 });
    assert(wl_display_roundtrip(lock_display) >= 0);
    assert(state.width == 400 && state.height == 600 && state.configures == configures + 1);
    assert(locker.outputs[0].transform == WL_OUTPUT_TRANSFORM_90 && locker.outputs[0].scale == 2);
    assert(locker.outputs[0].width == 1200 && locker.outputs[0].height == 800);
    ext_session_lock_surface_v1_ack_configure(lock_surface, state.serial);
    struct wl_buffer *resized_buffer = input_buffer_size(&locker, (int)state.width, (int)state.height);
    wl_surface_attach(surface, resized_buffer, 0, 0);
    wl_surface_damage_buffer(surface, 0, 0, (int)state.width, (int)state.height);
    wl_surface_commit(surface);
    assert(wl_display_roundtrip(lock_display) >= 0);
    /* Global (220,120) must still be local (20,20) on the moved locker. */
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_MOTION, .x = 200, .y = 100 });
    assert(wl_display_roundtrip(lock_display) >= 0 && locker.pointer_surface == surface);
    assert(locker.pointer_x == 20 && locker.pointer_y == 20);
    configures = state.configures;
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_OUTPUT_CONFIGURATION, .code = 1 });
    assert(wl_display_roundtrip(lock_display) >= 0 && state.configures == configures);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_OUTPUT_CONFIGURATION, .code = 2 });
    assert(wl_display_roundtrip(lock_display) >= 0 && locker.keyboard_surface == NULL);
    send_key(control, 0, KEY_G, true);
    send_key(control, 0, KEY_G, false);
    assert(wl_display_roundtrip(lock_display) >= 0 && locker.presses[KEY_G] == 0);
    input_request(control, (struct test_input_request){ .command = TEST_INPUT_OUTPUT_CONFIGURATION, .code = 3 });
    assert(wl_display_roundtrip(lock_display) >= 0);
    assert(state.width == 800 && state.height == 600 && state.configures == configures + 1);
    /* Disabling retires the wl_output global. Dispatch its replacement bind
     * before checking metadata; the old proxy intentionally stays inert. */
    assert(wl_display_roundtrip(lock_display) >= 0);
    const struct test_output *reenabled = &locker.outputs[locker.output_count - 1];
    assert(reenabled->geometry_received && reenabled->scale_received);
    assert(reenabled->transform == WL_OUTPUT_TRANSFORM_NORMAL && reenabled->scale == 1);
    ext_session_lock_surface_v1_ack_configure(lock_surface, state.serial);
    wl_surface_attach(surface, lock_buffer, 0, 0);
    wl_surface_commit(surface);
    assert(wl_display_roundtrip(lock_display) >= 0 && locker.keyboard_surface == surface);
    send_key(control, 0, KEY_G, true);
    send_key(control, 0, KEY_G, false);
    assert(wl_display_roundtrip(lock_display) >= 0 && locker.presses[KEY_G] == 1 && locker.releases[KEY_G] == 1);

    ext_session_lock_v1_unlock_and_destroy(lock);
    assert(wl_display_roundtrip(lock_display) >= 0 && wl_display_roundtrip(app_display) >= 0);
    assert(app.keyboard_surface == window.surface);
    send_key(control, 0, KEY_F, true);
    send_key(control, 0, KEY_F, false);
    assert(wl_display_roundtrip(ime_display) >= 0 && probe.presses[KEY_F] == 2 && probe.releases[KEY_F] == 2);
    ext_session_lock_surface_v1_destroy(lock_surface);
    wl_surface_destroy(surface);
    wl_buffer_destroy(lock_buffer);
    wl_buffer_destroy(resized_buffer);
    finish_lock_globals(lock_extensions, &lock_globals);
    disconnect_input_client(lock_display, locker_registry, &locker, NULL, NULL);
    zwp_input_method_keyboard_grab_v2_release(grab);
    zwp_input_method_v2_destroy(method);
    finish_lock_globals(ime_extensions, &ime_globals);
    disconnect_input_client(ime_display, ime_registry, &ime, NULL, NULL);
    assert(wl_display_roundtrip(app_display) >= 0);
    disconnect_input_client(app_display, app_registry, &app, &window, buffer);
    close(control);
    return 0;
}
