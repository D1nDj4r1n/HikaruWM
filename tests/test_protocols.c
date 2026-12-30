#include <assert.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "hikaru_test_pdeath.h"
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-client.h>
#include "xdg-shell-client-protocol.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"
#include "presentation-time-client-protocol.h"
#include "text-input-unstable-v3-client-protocol.h"
#include "ext-idle-notify-v1-client-protocol.h"
#include "viewporter-client-protocol.h"
#include "idle-inhibit-unstable-v1-client-protocol.h"
#include "keyboard-shortcuts-inhibit-unstable-v1-client-protocol.h"
#include "xdg-activation-v1-client-protocol.h"
#include "input-method-unstable-v2-client-protocol.h"
#include "ext-session-lock-v1-client-protocol.h"

struct proto_client {
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct wl_seat *seat;
    struct xdg_wm_base *wm_base;
    struct zxdg_decoration_manager_v1 *decorations;
    struct wp_fractional_scale_manager_v1 *fractional;
    struct wp_presentation *presentation;
    struct zwp_text_input_manager_v3 *text_input;
    struct ext_idle_notifier_v1 *idle;
    struct wp_viewporter *viewporter;
    struct zwp_idle_inhibit_manager_v1 *idle_inhibit;
    struct zwp_keyboard_shortcuts_inhibit_manager_v1 *shortcuts;
    struct xdg_activation_v1 *activation;
    bool has_input_method;
    bool has_tablet;
    bool has_primary;
    bool has_cursor_shape;
    bool has_content_type;
    bool has_security_context;
    bool has_single_pixel;
    bool has_layer_shell;
    bool has_screencopy;
    bool has_output_power;
    uint32_t configure_serial;
    bool configured;
    bool activated;
    uint32_t decoration_mode;
    bool decoration_configured;
    uint32_t preferred_scale;
    bool scale_received;
    bool presentation_done;
    bool text_entered;
    bool text_commit_received;
    char text_committed[64];
    bool idle_notified;
    bool shortcuts_active;
    bool activation_token_ready;
    char *activation_token;
    struct wl_surface *surface;
};

static void child_lifetime(pid_t parent) {
    assert(hikaru_test_arm_parent_death());
    if (getppid() != parent) {
        _exit(127);
    }
}

static void xdg_ping(void *data, struct xdg_wm_base *wm_base, uint32_t serial) {
    (void)data;
    xdg_wm_base_pong(wm_base, serial);
}

static const struct xdg_wm_base_listener wm_listener = { .ping = xdg_ping };

static void xdg_surface_configure(void *data, struct xdg_surface *xdg, uint32_t serial) {
    struct proto_client *client = data;
    (void)xdg;
    client->configure_serial = serial;
    client->configured = true;
}

static const struct xdg_surface_listener xdg_surface_listener = { .configure = xdg_surface_configure };

static void toplevel_configure(void *data, struct xdg_toplevel *toplevel, int32_t width, int32_t height,
        struct wl_array *states) {
    struct proto_client *client = data;
    uint32_t *state;
    (void)toplevel;
    (void)width;
    (void)height;
    client->activated = false;
    wl_array_for_each(state, states) {
        if (*state == XDG_TOPLEVEL_STATE_ACTIVATED) {
            client->activated = true;
        }
    }
}

static void toplevel_close(void *data, struct xdg_toplevel *toplevel) {
    (void)data;
    (void)toplevel;
}

static void toplevel_configure_bounds(void *data, struct xdg_toplevel *toplevel, int32_t width, int32_t height) {
    (void)data;
    (void)toplevel;
    (void)width;
    (void)height;
}

static void toplevel_wm_capabilities(void *data, struct xdg_toplevel *toplevel, struct wl_array *capabilities) {
    (void)data;
    (void)toplevel;
    (void)capabilities;
}

static const struct xdg_toplevel_listener toplevel_listener = {
    .configure = toplevel_configure, .close = toplevel_close,
    .configure_bounds = toplevel_configure_bounds, .wm_capabilities = toplevel_wm_capabilities
};

static void decoration_configure(void *data, struct zxdg_toplevel_decoration_v1 *decoration, uint32_t mode) {
    struct proto_client *client = data;
    (void)decoration;
    client->decoration_mode = mode;
    client->decoration_configured = true;
}

static const struct zxdg_toplevel_decoration_v1_listener decoration_listener = {
    .configure = decoration_configure
};

static void fractional_scale(void *data, struct wp_fractional_scale_v1 *scale, uint32_t preferred) {
    struct proto_client *client = data;
    (void)scale;
    client->preferred_scale = preferred;
    client->scale_received = true;
}

static const struct wp_fractional_scale_v1_listener fractional_listener = { .preferred_scale = fractional_scale };

static void presentation_clock(void *data, struct wp_presentation *presentation, uint32_t clock_id) {
    (void)data;
    (void)presentation;
    (void)clock_id;
}

static const struct wp_presentation_listener presentation_listener = { .clock_id = presentation_clock };

static void feedback_sync_output(void *data, struct wp_presentation_feedback *feedback, struct wl_output *output) {
    (void)data;
    (void)feedback;
    (void)output;
}

static void feedback_presented(void *data, struct wp_presentation_feedback *feedback, uint32_t tv_sec_hi,
        uint32_t tv_sec_lo, uint32_t tv_nsec, uint32_t refresh, uint32_t seq_hi, uint32_t seq_lo, uint32_t flags) {
    struct proto_client *client = data;
    (void)feedback;
    (void)tv_sec_hi;
    (void)tv_sec_lo;
    (void)tv_nsec;
    (void)refresh;
    (void)seq_hi;
    (void)seq_lo;
    (void)flags;
    client->presentation_done = true;
}

static void feedback_discarded(void *data, struct wp_presentation_feedback *feedback) {
    struct proto_client *client = data;
    (void)feedback;
    client->presentation_done = true;
}

static const struct wp_presentation_feedback_listener feedback_listener = {
    .sync_output = feedback_sync_output, .presented = feedback_presented, .discarded = feedback_discarded
};

static void text_enter(void *data, struct zwp_text_input_v3 *text_input, struct wl_surface *surface) {
    struct proto_client *client = data;
    (void)text_input;
    (void)surface;
    client->text_entered = true;
}

static void text_leave(void *data, struct zwp_text_input_v3 *text_input, struct wl_surface *surface) {
    (void)data;
    (void)text_input;
    (void)surface;
}

static void text_preedit(void *data, struct zwp_text_input_v3 *text_input, const char *text,
        int32_t begin, int32_t end) {
    (void)data;
    (void)text_input;
    (void)text;
    (void)begin;
    (void)end;
}

static void text_commit(void *data, struct zwp_text_input_v3 *text_input, const char *text) {
    struct proto_client *client = data;
    (void)text_input;
    if (text == NULL) {
        client->text_committed[0] = '\0';
        client->text_commit_received = false;
        return;
    }
    assert(strlen(text) < sizeof(client->text_committed));
    memcpy(client->text_committed, text, strlen(text) + 1);
    client->text_commit_received = true;
}

static void text_delete(void *data, struct zwp_text_input_v3 *text_input, uint32_t before, uint32_t after) {
    (void)data;
    (void)text_input;
    (void)before;
    (void)after;
}

static void text_done(void *data, struct zwp_text_input_v3 *text_input, uint32_t serial) {
    (void)data;
    (void)text_input;
    (void)serial;
}

static const struct zwp_text_input_v3_listener text_listener = {
    .enter = text_enter, .leave = text_leave, .preedit_string = text_preedit,
    .commit_string = text_commit, .delete_surrounding_text = text_delete, .done = text_done
};

static void idle_idled(void *data, struct ext_idle_notification_v1 *notification) {
    struct proto_client *client = data;
    (void)notification;
    client->idle_notified = true;
}

static void idle_resumed(void *data, struct ext_idle_notification_v1 *notification) {
    (void)data;
    (void)notification;
}

static const struct ext_idle_notification_v1_listener idle_listener = {
    .idled = idle_idled, .resumed = idle_resumed
};

struct extra_window {
    uint32_t serial;
    bool configured;
    bool activated;
};

static void extra_xdg_configure(void *data, struct xdg_surface *xdg, uint32_t serial) {
    struct extra_window *window = data;
    (void)xdg;
    window->serial = serial;
    window->configured = true;
}

static const struct xdg_surface_listener extra_xdg_listener = { .configure = extra_xdg_configure };

static void extra_toplevel_configure(void *data, struct xdg_toplevel *toplevel, int32_t width, int32_t height,
        struct wl_array *states) {
    struct extra_window *window = data;
    uint32_t *state;
    (void)toplevel;
    (void)width;
    (void)height;
    window->activated = false;
    wl_array_for_each(state, states) {
        if (*state == XDG_TOPLEVEL_STATE_ACTIVATED) {
            window->activated = true;
        }
    }
}

static const struct xdg_toplevel_listener extra_toplevel_listener = {
    .configure = extra_toplevel_configure, .close = toplevel_close,
    .configure_bounds = toplevel_configure_bounds, .wm_capabilities = toplevel_wm_capabilities
};

static void shortcuts_active(void *data, struct zwp_keyboard_shortcuts_inhibitor_v1 *inhibitor) {
    struct proto_client *client = data;
    (void)inhibitor;
    client->shortcuts_active = true;
}

static void shortcuts_inactive(void *data, struct zwp_keyboard_shortcuts_inhibitor_v1 *inhibitor) {
    struct proto_client *client = data;
    (void)inhibitor;
    client->shortcuts_active = false;
}

static const struct zwp_keyboard_shortcuts_inhibitor_v1_listener shortcuts_listener = {
    .active = shortcuts_active, .inactive = shortcuts_inactive
};

static void activation_token_done(void *data, struct xdg_activation_token_v1 *token, const char *token_string) {
    struct proto_client *client = data;
    (void)token;
    free(client->activation_token);
    client->activation_token = strdup(token_string);
    assert(client->activation_token != NULL);
    client->activation_token_ready = true;
}

static const struct xdg_activation_token_v1_listener activation_token_listener = {
    .done = activation_token_done
};

struct im_object {
    bool activated;
    bool deactivated;
    bool unavailable;
    bool surrounding;
    uint32_t done_count;
    char surrounding_text[128];
};

struct im_globals {
    struct zwp_input_method_manager_v2 *manager;
    struct wl_seat *seat;
    struct wl_compositor *compositor;
    struct wl_shm *shm;
};

static void im_activate(void *data, struct zwp_input_method_v2 *method) {
    struct im_object *im = data;
    (void)method;
    im->activated = true;
}

static void im_deactivate(void *data, struct zwp_input_method_v2 *method) {
    struct im_object *im = data;
    (void)method;
    im->deactivated = true;
}

static void im_surrounding(void *data, struct zwp_input_method_v2 *method, const char *text,
        uint32_t cursor, uint32_t anchor) {
    struct im_object *im = data;
    (void)method;
    (void)cursor;
    (void)anchor;
    const char *value = text != NULL ? text : "";
    assert(strlen(value) < sizeof(im->surrounding_text));
    memcpy(im->surrounding_text, value, strlen(value) + 1);
    im->surrounding = true;
}

static void im_text_change_cause(void *data, struct zwp_input_method_v2 *method, uint32_t cause) {
    (void)data;
    (void)method;
    (void)cause;
}

static void im_content_type(void *data, struct zwp_input_method_v2 *method, uint32_t hint, uint32_t purpose) {
    (void)data;
    (void)method;
    (void)hint;
    (void)purpose;
}

static void im_done(void *data, struct zwp_input_method_v2 *method) {
    struct im_object *im = data;
    (void)method;
    im->done_count += 1;
}

static void im_unavailable(void *data, struct zwp_input_method_v2 *method) {
    struct im_object *im = data;
    (void)method;
    im->unavailable = true;
}

static const struct zwp_input_method_v2_listener im_listener = {
    .activate = im_activate,
    .deactivate = im_deactivate,
    .surrounding_text = im_surrounding,
    .text_change_cause = im_text_change_cause,
    .content_type = im_content_type,
    .done = im_done,
    .unavailable = im_unavailable
};

struct im_popup_state {
    bool rectangle;
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
};

static void im_popup_rectangle(void *data, struct zwp_input_popup_surface_v2 *popup,
        int32_t x, int32_t y, int32_t width, int32_t height) {
    struct im_popup_state *state = data;
    (void)popup;
    state->x = x;
    state->y = y;
    state->width = width;
    state->height = height;
    state->rectangle = true;
}

static const struct zwp_input_popup_surface_v2_listener im_popup_listener = {
    .text_input_rectangle = im_popup_rectangle
};

struct locker_globals {
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct wl_output *output;
    struct ext_session_lock_manager_v1 *manager;
};

struct locker_surface {
    struct wl_surface *surface;
    struct ext_session_lock_surface_v1 *lock_surface;
    struct wl_buffer *buffer;
    uint32_t width;
    uint32_t height;
    uint32_t serial;
    bool configured;
};

struct locker_state {
    bool locked;
    bool finished;
};

static void locker_surface_configure(void *data, struct ext_session_lock_surface_v1 *surface,
        uint32_t serial, uint32_t width, uint32_t height) {
    struct locker_surface *output = data;
    (void)surface;
    assert(width > 0 && height > 0);
    output->serial = serial;
    output->width = width;
    output->height = height;
    output->configured = true;
}

static const struct ext_session_lock_surface_v1_listener locker_surface_listener = {
    .configure = locker_surface_configure
};

static void locker_locked(void *data, struct ext_session_lock_v1 *lock) {
    struct locker_state *state = data;
    (void)lock;
    state->locked = true;
}

static void locker_finished(void *data, struct ext_session_lock_v1 *lock) {
    struct locker_state *state = data;
    (void)lock;
    state->finished = true;
}

static const struct ext_session_lock_v1_listener locker_listener = {
    .locked = locker_locked, .finished = locker_finished
};

static void locker_registry_global(void *data, struct wl_registry *registry, uint32_t name,
        const char *interface, uint32_t version) {
    struct locker_globals *locker = data;
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        locker->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        locker->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, wl_output_interface.name) == 0 && locker->output == NULL) {
        locker->output = wl_registry_bind(registry, name, &wl_output_interface, version >= 4 ? 4 : version);
    } else if (strcmp(interface, ext_session_lock_manager_v1_interface.name) == 0) {
        locker->manager = wl_registry_bind(registry, name, &ext_session_lock_manager_v1_interface, 1);
    }
}

static void locker_registry_remove(void *data, struct wl_registry *registry, uint32_t name) {
    (void)data;
    (void)registry;
    (void)name;
}

static const struct wl_registry_listener locker_registry_listener = {
    .global = locker_registry_global, .global_remove = locker_registry_remove
};

static void im_registry_global(void *data, struct wl_registry *registry, uint32_t name,
        const char *interface, uint32_t version) {
    struct im_globals *im = data;
    if (strcmp(interface, zwp_input_method_manager_v2_interface.name) == 0) {
        im->manager = wl_registry_bind(registry, name, &zwp_input_method_manager_v2_interface, 1);
    } else if (strcmp(interface, wl_seat_interface.name) == 0) {
        im->seat = wl_registry_bind(registry, name, &wl_seat_interface, version >= 5 ? 5 : version);
    } else if (strcmp(interface, wl_compositor_interface.name) == 0) {
        im->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        im->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    }
}

static void im_registry_remove(void *data, struct wl_registry *registry, uint32_t name) {
    (void)data;
    (void)registry;
    (void)name;
}

static const struct wl_registry_listener im_registry_listener = {
    .global = im_registry_global, .global_remove = im_registry_remove
};

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
        const char *interface, uint32_t version) {
    struct proto_client *client = data;
    if (strcmp(interface, "wl_compositor") == 0) {
        client->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, "wl_shm") == 0) {
        client->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, "wl_seat") == 0) {
        client->seat = wl_registry_bind(registry, name, &wl_seat_interface, version >= 5 ? 5 : version);
    } else if (strcmp(interface, "xdg_wm_base") == 0) {
        client->wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 3);
        assert(xdg_wm_base_add_listener(client->wm_base, &wm_listener, client) == 0);
    } else if (strcmp(interface, zxdg_decoration_manager_v1_interface.name) == 0) {
        client->decorations = wl_registry_bind(registry, name, &zxdg_decoration_manager_v1_interface, 1);
    } else if (strcmp(interface, wp_fractional_scale_manager_v1_interface.name) == 0) {
        client->fractional = wl_registry_bind(registry, name, &wp_fractional_scale_manager_v1_interface, 1);
    } else if (strcmp(interface, wp_presentation_interface.name) == 0) {
        client->presentation = wl_registry_bind(registry, name, &wp_presentation_interface, 1);
        assert(wp_presentation_add_listener(client->presentation, &presentation_listener, client) == 0);
    } else if (strcmp(interface, zwp_text_input_manager_v3_interface.name) == 0) {
        client->text_input = wl_registry_bind(registry, name, &zwp_text_input_manager_v3_interface, 1);
    } else if (strcmp(interface, ext_idle_notifier_v1_interface.name) == 0) {
        client->idle = wl_registry_bind(registry, name, &ext_idle_notifier_v1_interface, 1);
    } else if (strcmp(interface, wp_viewporter_interface.name) == 0) {
        client->viewporter = wl_registry_bind(registry, name, &wp_viewporter_interface, 1);
    } else if (strcmp(interface, zwp_idle_inhibit_manager_v1_interface.name) == 0) {
        client->idle_inhibit = wl_registry_bind(registry, name, &zwp_idle_inhibit_manager_v1_interface, 1);
    } else if (strcmp(interface, zwp_keyboard_shortcuts_inhibit_manager_v1_interface.name) == 0) {
        client->shortcuts = wl_registry_bind(registry, name, &zwp_keyboard_shortcuts_inhibit_manager_v1_interface, 1);
    } else if (strcmp(interface, xdg_activation_v1_interface.name) == 0) {
        client->activation = wl_registry_bind(registry, name, &xdg_activation_v1_interface, 1);
    } else if (strcmp(interface, "zwp_input_method_manager_v2") == 0) {
        client->has_input_method = true;
    } else if (strcmp(interface, "zwp_tablet_manager_v2") == 0) {
        client->has_tablet = true;
    } else if (strcmp(interface, "zwp_primary_selection_device_manager_v1") == 0) {
        client->has_primary = true;
    } else if (strcmp(interface, "wp_cursor_shape_manager_v1") == 0) {
        client->has_cursor_shape = true;
    } else if (strcmp(interface, "wp_content_type_manager_v1") == 0) {
        client->has_content_type = true;
    } else if (strcmp(interface, "wp_security_context_manager_v1") == 0) {
        client->has_security_context = true;
    } else if (strcmp(interface, "wp_single_pixel_buffer_manager_v1") == 0) {
        client->has_single_pixel = true;
    } else if (strcmp(interface, "zwlr_layer_shell_v1") == 0) {
        client->has_layer_shell = true;
    } else if (strcmp(interface, "zwlr_screencopy_manager_v1") == 0) {
        client->has_screencopy = true;
    } else if (strcmp(interface, "zwlr_output_power_manager_v1") == 0) {
        client->has_output_power = true;
    }
}

static void registry_remove(void *data, struct wl_registry *registry, uint32_t name) {
    (void)data;
    (void)registry;
    (void)name;
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global, .global_remove = registry_remove
};

static struct wl_buffer *make_buffer_size(struct wl_shm *shm, int width, int height) {
    char filename[] = "/tmp/hikaru-protocol-XXXXXX";
    const int descriptor = mkstemp(filename);
    const int stride = width * 4;
    const int bytes = stride * height;
    assert(descriptor >= 0 && unlink(filename) == 0 && ftruncate(descriptor, bytes) == 0);
    void *pixels = mmap(NULL, (size_t)bytes, PROT_READ | PROT_WRITE, MAP_SHARED, descriptor, 0);
    assert(pixels != MAP_FAILED);
    memset(pixels, 0x22, (size_t)bytes);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, descriptor, bytes);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, width, height, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(descriptor);
    assert(munmap(pixels, (size_t)bytes) == 0);
    return buffer;
}

static struct wl_buffer *make_buffer(struct wl_shm *shm) {
    return make_buffer_size(shm, 64, 64);
}

static void wait_flag(struct wl_display *display, const bool *flag) {
    int spins = 0;
    while (!*flag && spins++ < 256) {
        assert(wl_display_dispatch(display) >= 0);
    }
    assert(*flag);
}

static void wait_flag_many(struct wl_display **displays, int count, const bool *flag) {
    int spins = 0;
    assert(count > 0 && count <= 8);
    while (!*flag && spins++ < 256) {
        struct pollfd pfds[8];
        for (int index = 0; index < count; ++index) {
            assert(wl_display_flush(displays[index]) >= 0);
            assert(wl_display_dispatch_pending(displays[index]) >= 0);
        }
        if (*flag) {
            break;
        }
        for (int index = 0; index < count; ++index) {
            pfds[index] = (struct pollfd){ .fd = wl_display_get_fd(displays[index]), .events = POLLIN };
        }
        const int ready = poll(pfds, (nfds_t)count, 50);
        assert(ready >= 0);
        for (int index = 0; index < count; ++index) {
            if (pfds[index].revents & POLLIN) {
                assert(wl_display_dispatch(displays[index]) >= 0);
            }
        }
    }
    assert(*flag);
}

static void wait_flag_pair(struct wl_display *first, struct wl_display *second, const bool *flag) {
    struct wl_display *displays[2] = { first, second };
    wait_flag_many(displays, 2, flag);
}

static void pump_ms(struct wl_display *display, int timeout_ms) {
    const int fd = wl_display_get_fd(display);
    int remaining = timeout_ms;
    while (remaining > 0) {
        assert(wl_display_flush(display) >= 0);
        assert(wl_display_dispatch_pending(display) >= 0);
        struct pollfd pfd = { .fd = fd, .events = POLLIN };
        const int slice = remaining > 50 ? 50 : remaining;
        const int ready = poll(&pfd, 1, slice);
        if (ready > 0) {
            assert(wl_display_dispatch(display) >= 0);
        } else {
            assert(ready == 0);
        }
        remaining -= slice;
    }
}

static pid_t start_runtime(const char *executable, const char *directory, int *readiness_fd) {
    int ready_pipe[2];
    assert(pipe(ready_pipe) == 0);
    const pid_t parent = getpid();
    pid_t child = fork();
    assert(child >= 0);
    if (child == 0) {
        child_lifetime(parent);
        close(ready_pipe[0]);
        assert(dup2(ready_pipe[1], STDOUT_FILENO) >= 0);
        close(ready_pipe[1]);
        assert(setenv("XDG_RUNTIME_DIR", directory, 1) == 0);
        assert(setenv("WLR_BACKENDS", "headless", 1) == 0);
        assert(setenv("WLR_RENDERER", "pixman", 1) == 0);
        assert(setenv("WLR_HEADLESS_OUTPUTS", "1", 1) == 0);
        assert(unsetenv("WAYLAND_SOCKET") == 0);
        execl(executable, executable, (char *)NULL);
        _exit(127);
    }
    close(ready_pipe[1]);
    *readiness_fd = ready_pipe[0];
    return child;
}

/* Whether the line "hikaructl security" prints holds text. */
static bool security_says(const char *hikaructl, const char *directory, const char *socket, const char *text) {
    char command[1024];
    char line[512];
    const int length = snprintf(command, sizeof(command), "'%s' --socket '%s/hikaru-%s.sock' security",
        hikaructl, directory, socket);
    assert(length > 0 && (size_t)length < sizeof(command));
    FILE *reply = popen(command, "r");
    assert(reply != NULL && fgets(line, sizeof(line), reply) != NULL && strncmp(line, "lock=", 5) == 0);
    while (fgetc(reply) != EOF) {
    }
    assert(pclose(reply) == 0);
    return strstr(line, text) != NULL;
}

int main(int argc, char **argv) {
    assert(argc == 3);
    alarm(25);
    char directory[] = "/tmp/hikaru-protocols-XXXXXX";
    assert(mkdtemp(directory) != NULL);
    int readiness_fd;
    pid_t child = start_runtime(argv[1], directory, &readiness_fd);
    FILE *ready = fdopen(readiness_fd, "r");
    assert(ready != NULL);
    char line[128];
    assert(fgets(line, sizeof(line), ready) != NULL);
    assert(strncmp(line, "WAYLAND_DISPLAY=", 16) == 0);
    line[strcspn(line, "\n")] = '\0';
    fclose(ready);
    char socket_path[256];
    assert(snprintf(socket_path, sizeof(socket_path), "%s/%s", directory, line + 16) > 0);
    struct wl_display *display = wl_display_connect(socket_path);
    assert(display != NULL);
    struct proto_client client = {0};
    struct wl_registry *registry = wl_display_get_registry(display);
    assert(wl_registry_add_listener(registry, &registry_listener, &client) == 0);
    assert(wl_display_roundtrip(display) >= 0);
    assert(client.compositor && client.shm && client.seat && client.wm_base);
    assert(client.decorations && client.fractional && client.presentation);
    assert(client.text_input && client.idle && client.viewporter);
    assert(client.idle_inhibit && client.shortcuts && client.activation);
    assert(client.has_input_method && client.has_tablet && client.has_primary);
    assert(client.has_cursor_shape && client.has_content_type && client.has_security_context);
    assert(client.has_single_pixel);
    assert(client.has_layer_shell && client.has_screencopy && client.has_output_power);

    client.surface = wl_compositor_create_surface(client.compositor);
    struct xdg_surface *xdg = xdg_wm_base_get_xdg_surface(client.wm_base, client.surface);
    struct xdg_toplevel *toplevel = xdg_surface_get_toplevel(xdg);
    assert(xdg_surface_add_listener(xdg, &xdg_surface_listener, &client) == 0);
    assert(xdg_toplevel_add_listener(toplevel, &toplevel_listener, &client) == 0);
    xdg_toplevel_set_title(toplevel, "protocol-client");
    struct zxdg_toplevel_decoration_v1 *decoration =
        zxdg_decoration_manager_v1_get_toplevel_decoration(client.decorations, toplevel);
    assert(zxdg_toplevel_decoration_v1_add_listener(decoration, &decoration_listener, &client) == 0);
    struct wp_fractional_scale_v1 *scale =
        wp_fractional_scale_manager_v1_get_fractional_scale(client.fractional, client.surface);
    assert(wp_fractional_scale_v1_add_listener(scale, &fractional_listener, &client) == 0);
    struct wp_viewport *viewport = wp_viewporter_get_viewport(client.viewporter, client.surface);
    wp_viewport_set_destination(viewport, 64, 64);
    wl_surface_commit(client.surface);
    wait_flag(display, &client.configured);
    wait_flag(display, &client.decoration_configured);
    assert(client.decoration_mode == ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    xdg_surface_ack_configure(xdg, client.configure_serial);
    struct wl_buffer *buffer = make_buffer(client.shm);
    struct wp_presentation_feedback *feedback = wp_presentation_feedback(client.presentation, client.surface);
    assert(wp_presentation_feedback_add_listener(feedback, &feedback_listener, &client) == 0);
    wl_surface_attach(client.surface, buffer, 0, 0);
    wl_surface_damage_buffer(client.surface, 0, 0, 64, 64);
    wl_surface_commit(client.surface);
    wait_flag(display, &client.scale_received);
    assert(client.preferred_scale >= 120);
    wait_flag(display, &client.presentation_done);

    struct zwp_idle_inhibitor_v1 *idle_inhibitor =
        zwp_idle_inhibit_manager_v1_create_inhibitor(client.idle_inhibit, client.surface);
    assert(wl_display_roundtrip(display) >= 0);
    struct ext_idle_notification_v1 *idle =
        ext_idle_notifier_v1_get_idle_notification(client.idle, 0, client.seat);
    assert(ext_idle_notification_v1_add_listener(idle, &idle_listener, &client) == 0);
    pump_ms(display, 200);
    assert(!client.idle_notified);
    assert(security_says(argv[2], directory, line + 16, " idle_inhibited=1\n"));
    zwp_idle_inhibitor_v1_destroy(idle_inhibitor);
    ext_idle_notification_v1_destroy(idle);
    assert(wl_display_roundtrip(display) >= 0);
    idle = ext_idle_notifier_v1_get_idle_notification(client.idle, 0, client.seat);
    assert(ext_idle_notification_v1_add_listener(idle, &idle_listener, &client) == 0);
    wait_flag(display, &client.idle_notified);
    assert(security_says(argv[2], directory, line + 16, " idle_inhibited=0\n"));

    struct zwp_keyboard_shortcuts_inhibitor_v1 *shortcut_inhibitor =
        zwp_keyboard_shortcuts_inhibit_manager_v1_inhibit_shortcuts(client.shortcuts, client.surface, client.seat);
    assert(zwp_keyboard_shortcuts_inhibitor_v1_add_listener(shortcut_inhibitor, &shortcuts_listener, &client) == 0);
    wait_flag(display, &client.shortcuts_active);

    struct extra_window extra = {0};
    struct wl_surface *surface2 = wl_compositor_create_surface(client.compositor);
    struct xdg_surface *xdg2 = xdg_wm_base_get_xdg_surface(client.wm_base, surface2);
    struct xdg_toplevel *toplevel2 = xdg_surface_get_toplevel(xdg2);
    assert(xdg_surface_add_listener(xdg2, &extra_xdg_listener, &extra) == 0);
    assert(xdg_toplevel_add_listener(toplevel2, &extra_toplevel_listener, &extra) == 0);
    xdg_toplevel_set_title(toplevel2, "protocol-client-2");
    wl_surface_commit(surface2);
    wait_flag(display, &extra.configured);
    xdg_surface_ack_configure(xdg2, extra.serial);
    extra.configured = false;
    struct wl_buffer *buffer2 = make_buffer(client.shm);
    wl_surface_attach(surface2, buffer2, 0, 0);
    wl_surface_damage_buffer(surface2, 0, 0, 64, 64);
    wl_surface_commit(surface2);
    assert(wl_display_roundtrip(display) >= 0);
    pump_ms(display, 100);
    /* A second toplevel does not take the keyboard. The first window stays activated. */
    assert(client.activated);
    assert(!extra.activated);

    struct xdg_activation_token_v1 *token = xdg_activation_v1_get_activation_token(client.activation);
    assert(xdg_activation_token_v1_add_listener(token, &activation_token_listener, &client) == 0);
    xdg_activation_token_v1_set_surface(token, surface2);
    xdg_activation_token_v1_commit(token);
    wait_flag(display, &client.activation_token_ready);
    assert(client.activation_token != NULL && client.activation_token[0] != '\0');
    extra.configured = false;
    client.configured = false;
    /* No set_serial: the token has no seat. Activation must not move keyboard focus. */
    xdg_activation_v1_activate(client.activation, client.activation_token, surface2);
    pump_ms(display, 100);
    if (extra.configured) {
        xdg_surface_ack_configure(xdg2, extra.serial);
        extra.configured = false;
        wl_surface_commit(surface2);
        pump_ms(display, 100);
    }
    if (client.configured) {
        xdg_surface_ack_configure(xdg, client.configure_serial);
        client.configured = false;
        wl_surface_commit(client.surface);
        pump_ms(display, 100);
    }
    assert(client.activated);
    assert(!extra.activated);

    struct zwp_text_input_v3 *text = zwp_text_input_manager_v3_get_text_input(client.text_input, client.seat);
    assert(zwp_text_input_v3_add_listener(text, &text_listener, &client) == 0);
    assert(wl_display_roundtrip(display) >= 0);
    wait_flag(display, &client.text_entered);
    zwp_text_input_v3_enable(text);
    zwp_text_input_v3_set_surrounding_text(text, "hello", 5, 5);
    zwp_text_input_v3_commit(text);
    assert(wl_display_roundtrip(display) >= 0);
    assert(wl_display_get_error(display) == 0);

    struct wl_display *im_display = wl_display_connect(socket_path);
    assert(im_display != NULL);
    struct im_globals im_globals = {0};
    struct wl_registry *im_registry = wl_display_get_registry(im_display);
    assert(wl_registry_add_listener(im_registry, &im_registry_listener, &im_globals) == 0);
    assert(wl_display_roundtrip(im_display) >= 0);
    assert(im_globals.manager != NULL && im_globals.seat != NULL);
    assert(im_globals.compositor != NULL && im_globals.shm != NULL);

    struct im_object im = {0};
    struct zwp_input_method_v2 *method =
        zwp_input_method_manager_v2_get_input_method(im_globals.manager, im_globals.seat);
    assert(zwp_input_method_v2_add_listener(method, &im_listener, &im) == 0);
    wait_flag_pair(display, im_display, &im.activated);
    assert(im.done_count >= 1);
    assert(im.surrounding);
    assert(strcmp(im.surrounding_text, "hello") == 0);

    struct im_object extra_im = {0};
    struct zwp_input_method_v2 *extra_method =
        zwp_input_method_manager_v2_get_input_method(im_globals.manager, im_globals.seat);
    assert(zwp_input_method_v2_add_listener(extra_method, &im_listener, &extra_im) == 0);
    wait_flag_pair(display, im_display, &extra_im.unavailable);
    assert(!extra_im.activated);

    zwp_input_method_v2_commit_string(method, "hikaru");
    zwp_input_method_v2_commit(method, im.done_count);
    wait_flag_pair(display, im_display, &client.text_commit_received);
    assert(strcmp(client.text_committed, "hikaru") == 0);
    assert(wl_display_get_error(display) == 0);
    assert(wl_display_get_error(im_display) == 0);

    zwp_text_input_v3_set_cursor_rectangle(text, 4, 8, 16, 20);
    zwp_text_input_v3_commit(text);
    assert(wl_display_roundtrip(display) >= 0);

    struct wl_surface *im_surface = wl_compositor_create_surface(im_globals.compositor);
    struct wl_buffer *im_buffer = make_buffer(im_globals.shm);
    struct im_popup_state popup_state = {0};
    struct zwp_input_popup_surface_v2 *popup =
        zwp_input_method_v2_get_input_popup_surface(method, im_surface);
    assert(zwp_input_popup_surface_v2_add_listener(popup, &im_popup_listener, &popup_state) == 0);
    wl_surface_attach(im_surface, im_buffer, 0, 0);
    wl_surface_damage_buffer(im_surface, 0, 0, 64, 64);
    wl_surface_commit(im_surface);
    wait_flag_pair(display, im_display, &popup_state.rectangle);
    assert(popup_state.x == 4 && popup_state.y == 8);
    assert(popup_state.width == 16 && popup_state.height == 20);

    zwp_input_popup_surface_v2_destroy(popup);
    wl_surface_destroy(im_surface);
    wl_buffer_destroy(im_buffer);

    im.deactivated = false;
    im.activated = false;
    client.text_commit_received = false;
    client.text_committed[0] = '\0';

    struct wl_display *lock_display = wl_display_connect(socket_path);
    assert(lock_display != NULL);
    struct locker_globals locker = {0};
    struct wl_registry *lock_registry = wl_display_get_registry(lock_display);
    assert(wl_registry_add_listener(lock_registry, &locker_registry_listener, &locker) == 0);
    assert(wl_display_roundtrip(lock_display) >= 0);
    assert(locker.compositor != NULL && locker.shm != NULL && locker.output != NULL);
    assert(locker.manager != NULL);

    struct locker_state lock_state = {0};
    struct ext_session_lock_v1 *session_lock = ext_session_lock_manager_v1_lock(locker.manager);
    assert(ext_session_lock_v1_add_listener(session_lock, &locker_listener, &lock_state) == 0);
    struct locker_surface lock_output = {0};
    lock_output.surface = wl_compositor_create_surface(locker.compositor);
    lock_output.lock_surface = ext_session_lock_v1_get_lock_surface(session_lock,
        lock_output.surface, locker.output);
    assert(ext_session_lock_surface_v1_add_listener(lock_output.lock_surface,
        &locker_surface_listener, &lock_output) == 0);
    struct wl_display *lock_trio[3] = { display, im_display, lock_display };
    wait_flag_many(lock_trio, 3, &lock_output.configured);
    ext_session_lock_surface_v1_ack_configure(lock_output.lock_surface, lock_output.serial);
    lock_output.buffer = make_buffer_size(locker.shm, (int)lock_output.width, (int)lock_output.height);
    wl_surface_attach(lock_output.surface, lock_output.buffer, 0, 0);
    wl_surface_damage_buffer(lock_output.surface, 0, 0, (int)lock_output.width, (int)lock_output.height);
    wl_surface_commit(lock_output.surface);
    wait_flag_many(lock_trio, 3, &lock_state.locked);
    wait_flag_many(lock_trio, 3, &im.deactivated);
    assert(!lock_state.finished);

    zwp_input_method_v2_commit_string(method, "locked");
    zwp_input_method_v2_commit(method, im.done_count);
    assert(wl_display_flush(im_display) >= 0);
    pump_ms(display, 100);
    assert(wl_display_roundtrip(im_display) >= 0);
    assert(wl_display_roundtrip(lock_display) >= 0);
    assert(!client.text_commit_received);
    assert(client.text_committed[0] == '\0');

    im.activated = false;
    ext_session_lock_v1_unlock_and_destroy(session_lock);
    wait_flag_many(lock_trio, 3, &im.activated);

    ext_session_lock_surface_v1_destroy(lock_output.lock_surface);
    wl_surface_destroy(lock_output.surface);
    wl_buffer_destroy(lock_output.buffer);
    ext_session_lock_manager_v1_destroy(locker.manager);
    wl_output_destroy(locker.output);
    wl_shm_destroy(locker.shm);
    wl_compositor_destroy(locker.compositor);
    wl_registry_destroy(lock_registry);
    assert(wl_display_roundtrip(lock_display) >= 0);
    wl_display_disconnect(lock_display);

    zwp_input_method_v2_destroy(extra_method);
    zwp_input_method_v2_destroy(method);
    zwp_input_method_manager_v2_destroy(im_globals.manager);
    wl_seat_destroy(im_globals.seat);
    wl_shm_destroy(im_globals.shm);
    wl_compositor_destroy(im_globals.compositor);
    wl_registry_destroy(im_registry);
    assert(wl_display_roundtrip(im_display) >= 0);
    wl_display_disconnect(im_display);

    zxdg_toplevel_decoration_v1_destroy(decoration);
    wp_fractional_scale_v1_destroy(scale);
    wp_viewport_destroy(viewport);
    zwp_text_input_v3_destroy(text);
    zwp_keyboard_shortcuts_inhibitor_v1_destroy(shortcut_inhibitor);
    xdg_activation_token_v1_destroy(token);
    ext_idle_notification_v1_destroy(idle);
    wp_presentation_feedback_destroy(feedback);
    xdg_toplevel_destroy(toplevel2);
    xdg_surface_destroy(xdg2);
    wl_surface_destroy(surface2);
    wl_buffer_destroy(buffer2);
    xdg_toplevel_destroy(toplevel);
    xdg_surface_destroy(xdg);
    wl_surface_destroy(client.surface);
    wl_buffer_destroy(buffer);
    zxdg_decoration_manager_v1_destroy(client.decorations);
    wp_fractional_scale_manager_v1_destroy(client.fractional);
    wp_presentation_destroy(client.presentation);
    zwp_text_input_manager_v3_destroy(client.text_input);
    ext_idle_notifier_v1_destroy(client.idle);
    zwp_idle_inhibit_manager_v1_destroy(client.idle_inhibit);
    zwp_keyboard_shortcuts_inhibit_manager_v1_destroy(client.shortcuts);
    xdg_activation_v1_destroy(client.activation);
    wp_viewporter_destroy(client.viewporter);
    xdg_wm_base_destroy(client.wm_base);
    wl_seat_destroy(client.seat);
    wl_shm_destroy(client.shm);
    wl_compositor_destroy(client.compositor);
    wl_registry_destroy(registry);
    free(client.activation_token);
    assert(wl_display_roundtrip(display) >= 0);
    assert(wl_display_get_error(display) == 0);
    wl_display_disconnect(display);
    assert(kill(child, SIGTERM) == 0);
    int status;
    assert(waitpid(child, &status, 0) == child);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    assert(rmdir(directory) == 0);
    puts("Application protocol globals, server-side decoration, fractional-scale, presentation, idle inhibit, shortcut inhibit, xdg-activation, text-input/IME pairing, IM popup, IME lock deactivate, and idle notify exercised.");
    alarm(0);
    return EXIT_SUCCESS;
}
