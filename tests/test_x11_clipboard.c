#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "hikaru_test_pdeath.h"
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wayland-server-core.h>
#include <wlr/backend/headless.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/render/allocator.h>
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_subcompositor.h>

#include "hikaru_input.h"
#include "hikaru_lock.h"
#include "hikaru_xwayland.h"
#include "primary-selection-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"

static const char k_wayland_clipboard[] = "hikaru wayland clipboard";
static const char k_wayland_primary[] = "hikaru wayland primary";
static const char k_x11_clipboard[] = "hikaru x11 clipboard";
static const char k_x11_primary[] = "hikaru x11 primary";

struct clip_compositor {
    hikaru_state core;
    struct wl_display *display;
    struct hikaru_output_adapter outputs;
    struct hikaru_shell_adapter shell;
    struct hikaru_lock_adapter lock;
    struct hikaru_input_adapter input;
    struct hikaru_xwayland_adapter xwayland;
    struct wlr_keyboard keyboard;
    pid_t client;
    int client_status;
    bool client_finished;
    bool x11_focused;
    struct wl_event_source *client_timer;
};

struct clip_client {
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct wl_seat *seat;
    struct wl_keyboard *keyboard;
    struct xdg_wm_base *wm_base;
    struct wl_data_device_manager *data_manager;
    struct wl_data_device *data_device;
    struct zwp_primary_selection_device_manager_v1 *primary_manager;
    struct zwp_primary_selection_device_v1 *primary_device;
    uint32_t configure_serial;
    bool configured;
    uint32_t last_serial;
    bool entered;
    bool left;
    char selection_mime[64];
    char primary_mime[64];
    struct wl_data_offer *selection;
    bool selection_received;
    struct zwp_primary_selection_offer_v1 *primary_selection;
    bool primary_received;
};

static void child_lifetime(pid_t parent) {
    assert(hikaru_test_arm_parent_death());
    if (getppid() != parent) {
        _exit(127);
    }
}

static int remove_test_entry(const char *path, const struct stat *metadata, int type, struct FTW *walk) {
    (void)metadata;
    (void)type;
    (void)walk;
    return remove(path);
}

static int elapsed_ms(struct timespec start) {
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (int)((now.tv_sec - start.tv_sec) * 1000 + (now.tv_nsec - start.tv_nsec) / 1000000);
}

static void strip_trailing_newline(char *text) {
    size_t length = strlen(text);
    if (length > 0 && text[length - 1] == '\n') {
        text[length - 1] = '\0';
    }
}

static void remember_mime(char *slot, size_t slot_size, const char *mime) {
    if (strcmp(mime, "text/plain;charset=utf-8") == 0 ||
        (slot[0] == '\0' && (strcmp(mime, "text/plain") == 0 || strcmp(mime, "UTF8_STRING") == 0))) {
        assert(strlen(mime) < slot_size);
        memcpy(slot, mime, strlen(mime) + 1);
    }
}

static const char *offer_mime(const char *slot) {
    return slot[0] != '\0' ? slot : "text/plain;charset=utf-8";
}

static bool xclip_set(const char *selection, const char *payload) {
    int pipefd[2];
    if (pipe(pipefd) != 0) {
        return false;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return false;
    }
    if (pid == 0) {
        alarm(8);
        assert(dup2(pipefd[0], STDIN_FILENO) >= 0);
        close(pipefd[0]);
        close(pipefd[1]);
        int null = open("/dev/null", O_WRONLY);
        if (null >= 0) {
            dup2(null, STDERR_FILENO);
            close(null);
        }
        execlp("xclip", "xclip", "-selection", selection, "-i", (char *)NULL);
        _exit(127);
    }
    close(pipefd[0]);
    size_t length = strlen(payload);
    assert(write(pipefd[1], payload, length) == (ssize_t)length);
    close(pipefd[1]);
    int status;
    assert(waitpid(pid, &status, 0) == pid);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static bool xclip_read(struct wl_display *display, const char *selection, char *buffer, size_t size) {
    buffer[0] = '\0';
    int pipefd[2];
    if (pipe(pipefd) != 0) {
        return false;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return false;
    }
    if (pid == 0) {
        alarm(8);
        assert(dup2(pipefd[1], STDOUT_FILENO) >= 0);
        close(pipefd[0]);
        close(pipefd[1]);
        int null = open("/dev/null", O_WRONLY);
        if (null >= 0) {
            dup2(null, STDERR_FILENO);
            close(null);
        }
        execlp("xclip", "xclip", "-selection", selection, "-o", (char *)NULL);
        _exit(127);
    }
    close(pipefd[1]);
    assert(fcntl(pipefd[0], F_SETFL, O_NONBLOCK) == 0);
    size_t got = 0;
    struct timespec start;
    assert(clock_gettime(CLOCK_MONOTONIC, &start) == 0);
    int status = 0;
    bool reaped = false;
    while (got < size - 1) {
        assert(wl_display_flush(display) >= 0);
        struct pollfd fds[2] = {
            { .fd = wl_display_get_fd(display), .events = POLLIN },
            { .fd = pipefd[0], .events = POLLIN }
        };
        poll(fds, 2, 100);
        if (fds[0].revents & POLLIN) {
            assert(wl_display_dispatch(display) >= 0);
        }
        wl_display_dispatch_pending(display);
        char chunk[64];
        ssize_t n = read(pipefd[0], chunk, sizeof(chunk));
        if (n > 0) {
            /* read(2) returns at most the count asked for; the analyzer
             * does not know that. */
            assert((size_t)n <= sizeof(chunk));
            if (got + (size_t)n > size - 1) {
                n = (ssize_t)(size - 1 - got);
            }
            memcpy(buffer + got, chunk, (size_t)n);
            got += (size_t)n;
        } else if (n == 0) {
            break;
        } else {
            assert(errno == EAGAIN || errno == EWOULDBLOCK);
        }
        if (!reaped && waitpid(pid, &status, WNOHANG) == pid) {
            reaped = true;
            int saved = fcntl(pipefd[0], F_GETFL);
            assert(saved >= 0 && fcntl(pipefd[0], F_SETFL, saved & ~O_NONBLOCK) == 0);
            while ((n = read(pipefd[0], chunk, sizeof(chunk))) > 0) {
                assert((size_t)n <= sizeof(chunk));
                if (got + (size_t)n > size - 1) {
                    n = (ssize_t)(size - 1 - got);
                }
                memcpy(buffer + got, chunk, (size_t)n);
                got += (size_t)n;
            }
            break;
        }
        if (elapsed_ms(start) > 8000) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            close(pipefd[0]);
            return false;
        }
    }
    close(pipefd[0]);
    if (!reaped) {
        assert(waitpid(pid, &status, 0) == pid);
    }
    buffer[got] = '\0';
    strip_trailing_newline(buffer);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static bool wait_xclip(struct wl_display *display, const char *selection, const char *payload) {
    struct timespec start;
    assert(clock_gettime(CLOCK_MONOTONIC, &start) == 0);
    char buffer[128] = {0};
    while (elapsed_ms(start) < 10000) {
        if (xclip_read(display, selection, buffer, sizeof(buffer)) && strcmp(buffer, payload) == 0) {
            return true;
        }
        poll(NULL, 0, 200);
        wl_display_dispatch_pending(display);
    }
    fprintf(stderr, "xclip -selection %s -o got '%s', expected '%s'\n", selection, buffer, payload);
    return false;
}

static void settle_display(struct wl_display *display, int timeout_ms) {
    struct timespec start;
    assert(clock_gettime(CLOCK_MONOTONIC, &start) == 0);
    while (elapsed_ms(start) < timeout_ms) {
        assert(wl_display_flush(display) >= 0);
        struct pollfd pfd = { .fd = wl_display_get_fd(display), .events = POLLIN };
        poll(&pfd, 1, 50);
        if (pfd.revents & POLLIN) {
            assert(wl_display_dispatch(display) >= 0);
        }
        wl_display_dispatch_pending(display);
    }
}

static void reset_offers(struct clip_client *client) {
    if (client->selection != NULL) {
        wl_data_offer_destroy(client->selection);
        client->selection = NULL;
    }
    if (client->primary_selection != NULL) {
        zwp_primary_selection_offer_v1_destroy(client->primary_selection);
        client->primary_selection = NULL;
    }
    client->selection_mime[0] = '\0';
    client->primary_mime[0] = '\0';
    client->selection_received = false;
    client->primary_received = false;
}

static bool wait_flag(struct wl_display *display, bool *flag, int timeout_ms) {
    struct timespec start;
    assert(clock_gettime(CLOCK_MONOTONIC, &start) == 0);
    while (!*flag) {
        assert(wl_display_flush(display) >= 0);
        int left = timeout_ms - elapsed_ms(start);
        if (left <= 0) {
            return false;
        }
        struct pollfd pfd = { .fd = wl_display_get_fd(display), .events = POLLIN };
        poll(&pfd, 1, left > 200 ? 200 : left);
        if (pfd.revents & POLLIN) {
            assert(wl_display_dispatch(display) >= 0);
        }
        wl_display_dispatch_pending(display);
    }
    return true;
}

static void xdg_ping(void *data, struct xdg_wm_base *wm_base, uint32_t serial) {
    (void)data;
    xdg_wm_base_pong(wm_base, serial);
}

static const struct xdg_wm_base_listener wm_listener = { .ping = xdg_ping };

static void xdg_surface_configure(void *data, struct xdg_surface *xdg, uint32_t serial) {
    struct clip_client *client = data;
    (void)xdg;
    client->configure_serial = serial;
    client->configured = true;
}

static const struct xdg_surface_listener xdg_surface_listener = { .configure = xdg_surface_configure };

static void toplevel_configure(void *data, struct xdg_toplevel *toplevel, int32_t width, int32_t height,
        struct wl_array *states) {
    (void)data;
    (void)toplevel;
    (void)width;
    (void)height;
    (void)states;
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

static void keyboard_keymap(void *data, struct wl_keyboard *keyboard, uint32_t format,
        int32_t descriptor, uint32_t size) {
    (void)data;
    (void)keyboard;
    (void)format;
    (void)size;
    close(descriptor);
}

static void keyboard_enter(void *data, struct wl_keyboard *keyboard, uint32_t serial,
        struct wl_surface *surface, struct wl_array *keys) {
    struct clip_client *client = data;
    (void)keyboard;
    (void)surface;
    (void)keys;
    client->last_serial = serial;
    client->entered = true;
}

static void keyboard_leave(void *data, struct wl_keyboard *keyboard, uint32_t serial, struct wl_surface *surface) {
    struct clip_client *client = data;
    (void)keyboard;
    (void)serial;
    (void)surface;
    client->left = true;
    client->entered = false;
}

static void keyboard_key(void *data, struct wl_keyboard *keyboard, uint32_t serial, uint32_t time,
        uint32_t key, uint32_t state) {
    (void)data;
    (void)keyboard;
    (void)serial;
    (void)time;
    (void)key;
    (void)state;
}

static void keyboard_modifiers(void *data, struct wl_keyboard *keyboard, uint32_t serial,
        uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group) {
    (void)data;
    (void)keyboard;
    (void)serial;
    (void)depressed;
    (void)latched;
    (void)locked;
    (void)group;
}

static void keyboard_repeat(void *data, struct wl_keyboard *keyboard, int32_t rate, int32_t delay) {
    (void)data;
    (void)keyboard;
    (void)rate;
    (void)delay;
}

static const struct wl_keyboard_listener keyboard_listener = {
    .keymap = keyboard_keymap, .enter = keyboard_enter, .leave = keyboard_leave,
    .key = keyboard_key, .modifiers = keyboard_modifiers, .repeat_info = keyboard_repeat
};

static void seat_capabilities(void *data, struct wl_seat *seat, uint32_t capabilities) {
    struct clip_client *client = data;
    if ((capabilities & WL_SEAT_CAPABILITY_KEYBOARD) && client->keyboard == NULL) {
        client->keyboard = wl_seat_get_keyboard(seat);
        assert(wl_keyboard_add_listener(client->keyboard, &keyboard_listener, client) == 0);
    }
}

static void seat_name(void *data, struct wl_seat *seat, const char *name) {
    (void)data;
    (void)seat;
    (void)name;
}

static const struct wl_seat_listener seat_listener = {
    .capabilities = seat_capabilities, .name = seat_name
};

static void data_offer_offer(void *data, struct wl_data_offer *offer, const char *mime) {
    struct clip_client *client = data;
    (void)offer;
    remember_mime(client->selection_mime, sizeof(client->selection_mime), mime);
}

static const struct wl_data_offer_listener data_offer_listener = { .offer = data_offer_offer };

static void data_offer(void *data, struct wl_data_device *device, struct wl_data_offer *offer) {
    struct clip_client *client = data;
    (void)device;
    client->selection_mime[0] = '\0';
    assert(wl_data_offer_add_listener(offer, &data_offer_listener, client) == 0);
}

static void data_enter(void *data, struct wl_data_device *device, uint32_t serial, struct wl_surface *surface,
        wl_fixed_t x, wl_fixed_t y, struct wl_data_offer *offer) {
    (void)data;
    (void)device;
    (void)serial;
    (void)surface;
    (void)x;
    (void)y;
    (void)offer;
}

static void data_leave(void *data, struct wl_data_device *device) {
    (void)data;
    (void)device;
}

static void data_motion(void *data, struct wl_data_device *device, uint32_t time, wl_fixed_t x, wl_fixed_t y) {
    (void)data;
    (void)device;
    (void)time;
    (void)x;
    (void)y;
}

static void data_drop(void *data, struct wl_data_device *device) {
    (void)data;
    (void)device;
}

static void data_selection(void *data, struct wl_data_device *device, struct wl_data_offer *offer) {
    struct clip_client *client = data;
    (void)device;
    if (client->selection != NULL && client->selection != offer) {
        wl_data_offer_destroy(client->selection);
    }
    client->selection = offer;
    client->selection_received = true;
}

static const struct wl_data_device_listener data_listener = {
    .data_offer = data_offer, .enter = data_enter, .leave = data_leave,
    .motion = data_motion, .drop = data_drop, .selection = data_selection
};

static void primary_offer_offer(void *data, struct zwp_primary_selection_offer_v1 *offer, const char *mime) {
    struct clip_client *client = data;
    (void)offer;
    remember_mime(client->primary_mime, sizeof(client->primary_mime), mime);
}

static const struct zwp_primary_selection_offer_v1_listener primary_offer_listener = {
    .offer = primary_offer_offer
};

static void primary_data_offer(void *data, struct zwp_primary_selection_device_v1 *device,
        struct zwp_primary_selection_offer_v1 *offer) {
    struct clip_client *client = data;
    (void)device;
    client->primary_mime[0] = '\0';
    assert(zwp_primary_selection_offer_v1_add_listener(offer, &primary_offer_listener, client) == 0);
}

static void primary_selection(void *data, struct zwp_primary_selection_device_v1 *device,
        struct zwp_primary_selection_offer_v1 *offer) {
    struct clip_client *client = data;
    (void)device;
    if (client->primary_selection != NULL && client->primary_selection != offer) {
        zwp_primary_selection_offer_v1_destroy(client->primary_selection);
    }
    client->primary_selection = offer;
    client->primary_received = true;
}

static const struct zwp_primary_selection_device_v1_listener primary_device_listener = {
    .data_offer = primary_data_offer, .selection = primary_selection
};

static void clipboard_send(void *data, struct wl_data_source *source, const char *mime, int32_t descriptor) {
    (void)source;
    assert(strstr(mime, "text/plain") == mime || strcmp(mime, "UTF8_STRING") == 0);
    const char *payload = data;
    size_t length = strlen(payload);
    assert(write(descriptor, payload, length) == (ssize_t)length);
    close(descriptor);
}

static void clipboard_target(void *data, struct wl_data_source *source, const char *mime) {
    (void)data;
    (void)source;
    (void)mime;
}

static void clipboard_cancelled(void *data, struct wl_data_source *source) {
    (void)data;
    (void)source;
}

static const struct wl_data_source_listener clipboard_source_listener = {
    .target = clipboard_target, .send = clipboard_send, .cancelled = clipboard_cancelled
};

static void primary_send(void *data, struct zwp_primary_selection_source_v1 *source,
        const char *mime, int32_t descriptor) {
    (void)source;
    assert(strstr(mime, "text/plain") == mime || strcmp(mime, "UTF8_STRING") == 0);
    const char *payload = data;
    size_t length = strlen(payload);
    assert(write(descriptor, payload, length) == (ssize_t)length);
    close(descriptor);
}

static void primary_cancelled(void *data, struct zwp_primary_selection_source_v1 *source) {
    (void)data;
    (void)source;
}

static const struct zwp_primary_selection_source_v1_listener primary_source_listener = {
    .send = primary_send, .cancelled = primary_cancelled
};

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
        const char *interface, uint32_t version) {
    struct clip_client *client = data;
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        client->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        client->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, wl_seat_interface.name) == 0) {
        client->seat = wl_registry_bind(registry, name, &wl_seat_interface, version >= 5 ? 5 : version);
        assert(wl_seat_add_listener(client->seat, &seat_listener, client) == 0);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
        client->wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 3);
        assert(xdg_wm_base_add_listener(client->wm_base, &wm_listener, NULL) == 0);
    } else if (strcmp(interface, wl_data_device_manager_interface.name) == 0) {
        client->data_manager = wl_registry_bind(registry, name, &wl_data_device_manager_interface, 3);
    } else if (strcmp(interface, zwp_primary_selection_device_manager_v1_interface.name) == 0) {
        client->primary_manager = wl_registry_bind(registry, name,
            &zwp_primary_selection_device_manager_v1_interface, 1);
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

static struct wl_buffer *make_buffer(struct wl_shm *shm) {
    char filename[] = "/tmp/hikaru-x11-clip-XXXXXX";
    const int descriptor = mkstemp(filename);
    assert(descriptor >= 0 && unlink(filename) == 0 && ftruncate(descriptor, 64 * 64 * 4) == 0);
    void *pixels = mmap(NULL, 64 * 64 * 4, PROT_READ | PROT_WRITE, MAP_SHARED, descriptor, 0);
    assert(pixels != MAP_FAILED);
    memset(pixels, 0xff, 64 * 64 * 4);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, descriptor, 64 * 64 * 4);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, 64, 64, 256, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(descriptor);
    assert(munmap(pixels, 64 * 64 * 4) == 0);
    return buffer;
}

static bool receive_payload(struct wl_display *display,
        void (*receive)(void *offer, const char *mime, int fd), void *offer,
        const char *mime, const char *expected) {
    int transfer[2];
    assert(pipe(transfer) == 0);
    receive(offer, mime, transfer[1]);
    close(transfer[1]);
    assert(wl_display_flush(display) >= 0);
    struct timespec start;
    assert(clock_gettime(CLOCK_MONOTONIC, &start) == 0);
    char buffer[128];
    size_t got = 0;
    assert(fcntl(transfer[0], F_SETFL, O_NONBLOCK) == 0);
    while (got < sizeof(buffer) - 1) {
        struct pollfd fds[2] = {
            { .fd = wl_display_get_fd(display), .events = POLLIN },
            { .fd = transfer[0], .events = POLLIN }
        };
        poll(fds, 2, 200);
        if (fds[0].revents & POLLIN) {
            assert(wl_display_dispatch(display) >= 0);
        }
        wl_display_dispatch_pending(display);
        char chunk[64];
        ssize_t n = read(transfer[0], chunk, sizeof(chunk));
        if (n > 0) {
            if (got + (size_t)n > sizeof(buffer) - 1) {
                n = (ssize_t)(sizeof(buffer) - 1 - got);
            }
            memcpy(buffer + got, chunk, (size_t)n);
            got += (size_t)n;
        } else if (n == 0) {
            break;
        } else {
            assert(errno == EAGAIN || errno == EWOULDBLOCK);
        }
        if (elapsed_ms(start) > 8000) {
            close(transfer[0]);
            return false;
        }
    }
    close(transfer[0]);
    buffer[got] = '\0';
    strip_trailing_newline(buffer);
    return strcmp(buffer, expected) == 0;
}

static void data_offer_receive_adapter(void *offer, const char *mime, int fd) {
    wl_data_offer_receive(offer, mime, fd);
}

static void primary_offer_receive_adapter(void *offer, const char *mime, int fd) {
    zwp_primary_selection_offer_v1_receive(offer, mime, fd);
}

static int run_client(void) {
    assert(getenv("DISPLAY") != NULL && getenv("WAYLAND_DISPLAY") != NULL);
    struct wl_display *display = wl_display_connect(NULL);
    assert(display != NULL);
    struct clip_client client = {0};
    struct wl_registry *registry = wl_display_get_registry(display);
    assert(wl_registry_add_listener(registry, &registry_listener, &client) == 0);
    assert(wl_display_roundtrip(display) >= 0);
    assert(wl_display_roundtrip(display) >= 0);
    assert(client.compositor && client.shm && client.seat && client.wm_base);
    assert(client.data_manager && client.primary_manager);
    client.data_device = wl_data_device_manager_get_data_device(client.data_manager, client.seat);
    assert(wl_data_device_add_listener(client.data_device, &data_listener, &client) == 0);
    client.primary_device = zwp_primary_selection_device_manager_v1_get_device(client.primary_manager, client.seat);
    assert(zwp_primary_selection_device_v1_add_listener(client.primary_device, &primary_device_listener, &client) == 0);

    struct wl_surface *surface = wl_compositor_create_surface(client.compositor);
    struct xdg_surface *xdg = xdg_wm_base_get_xdg_surface(client.wm_base, surface);
    struct xdg_toplevel *toplevel = xdg_surface_get_toplevel(xdg);
    assert(xdg_surface_add_listener(xdg, &xdg_surface_listener, &client) == 0);
    assert(xdg_toplevel_add_listener(toplevel, &toplevel_listener, &client) == 0);
    xdg_toplevel_set_title(toplevel, "x11-clipboard");
    wl_surface_commit(surface);
    assert(wait_flag(display, &client.configured, 5000));
    xdg_surface_ack_configure(xdg, client.configure_serial);
    struct wl_buffer *buffer = make_buffer(client.shm);
    wl_surface_attach(surface, buffer, 0, 0);
    wl_surface_damage_buffer(surface, 0, 0, 64, 64);
    wl_surface_commit(surface);
    assert(wait_flag(display, &client.entered, 5000));
    assert(client.last_serial != 0);

    struct wl_data_source *source = wl_data_device_manager_create_data_source(client.data_manager);
    assert(wl_data_source_add_listener(source, &clipboard_source_listener, (void *)k_wayland_clipboard) == 0);
    wl_data_source_offer(source, "text/plain;charset=utf-8");
    wl_data_source_offer(source, "text/plain");
    wl_data_device_set_selection(client.data_device, source, client.last_serial);
    assert(wl_display_roundtrip(display) >= 0);

    struct zwp_primary_selection_source_v1 *primary_source =
        zwp_primary_selection_device_manager_v1_create_source(client.primary_manager);
    assert(zwp_primary_selection_source_v1_add_listener(primary_source, &primary_source_listener,
        (void *)k_wayland_primary) == 0);
    zwp_primary_selection_source_v1_offer(primary_source, "text/plain;charset=utf-8");
    zwp_primary_selection_source_v1_offer(primary_source, "text/plain");
    zwp_primary_selection_device_v1_set_selection(client.primary_device, primary_source, client.last_serial);
    assert(wl_display_roundtrip(display) >= 0);

    /* wlroots XWM denies clipboard read/write unless an XWayland surface is
     * focused. Map xeyes so XWM will bridge, then exercise both directions. */
    pid_t x11_window = fork();
    assert(x11_window >= 0);
    if (x11_window == 0) {
        child_lifetime(getppid());
        execlp("xeyes", "xeyes", (char *)NULL);
        _exit(127);
    }
    assert(wait_flag(display, &client.left, 10000));

    assert(wait_xclip(display, "clipboard", k_wayland_clipboard));
    assert(wait_xclip(display, "primary", k_wayland_primary));

    /* XWM refuses clipboard write unless an XWayland surface is focused.
     * wl_data_device.selection is then delivered only to the keyboard-focused
     * client, so restore native focus after XWM has taken the seat source. */
    assert(xclip_set("clipboard", k_x11_clipboard));
    assert(xclip_set("primary", k_x11_primary));
    settle_display(display, 400);
    reset_offers(&client);
    client.entered = false;
    kill(x11_window, SIGTERM);
    waitpid(x11_window, NULL, 0);
    assert(wait_flag(display, &client.entered, 10000));

    struct timespec start;
    assert(clock_gettime(CLOCK_MONOTONIC, &start) == 0);
    bool got_x11_clipboard = false;
    while (!got_x11_clipboard && elapsed_ms(start) < 10000) {
        if (client.selection != NULL &&
            receive_payload(display, data_offer_receive_adapter, client.selection,
                offer_mime(client.selection_mime), k_x11_clipboard)) {
            got_x11_clipboard = true;
        } else {
            settle_display(display, 200);
        }
    }
    assert(got_x11_clipboard);

    assert(clock_gettime(CLOCK_MONOTONIC, &start) == 0);
    bool got_x11_primary = false;
    while (!got_x11_primary && elapsed_ms(start) < 10000) {
        if (client.primary_selection != NULL &&
            receive_payload(display, primary_offer_receive_adapter, client.primary_selection,
                offer_mime(client.primary_mime), k_x11_primary)) {
            got_x11_primary = true;
        } else {
            settle_display(display, 200);
        }
    }
    assert(got_x11_primary);

    puts("XWayland clipboard and primary selection bridged in both directions.");
    return 0;
}

static const struct wlr_keyboard_impl keyboard_impl = { .name = "Hikaru clipboard test keyboard" };

static int check_client(void *data) {
    struct clip_compositor *runtime = data;
    int status;
    if (waitpid(runtime->client, &status, WNOHANG) == runtime->client) {
        runtime->client_status = status;
        runtime->client_finished = true;
        wl_display_terminate(runtime->display);
        return 0;
    }
    /* Core does not let a window it did not launch steal the keyboard, so the
     * xeyes map leaves it urgent. Focus it once, as a user click would, so XWM
     * will bridge the selections this test is about. */
    for (int index = 0; !runtime->x11_focused && index < runtime->core.view_count; ++index) {
        const struct hikaru_view *view = &runtime->core.views[index];
        if (view->mapped && index != runtime->core.focus.view_index && strcmp(view->title, "x11-clipboard") != 0) {
            struct hikaru_action action = { .type = HIKARU_ACTION_FOCUS_VIEW, .target_id = view->id };
            struct hikaru_change_set changes = {0};
            assert(hikaru_state_apply_action(&runtime->core, &action, &changes));
            hikaru_shell_reconcile(&runtime->shell, &changes);
            runtime->x11_focused = true;
        }
    }
    assert(wl_event_source_timer_update(runtime->client_timer, 50) == 0);
    return 0;
}

int main(void) {
    alarm(40);
    assert(setenv("LSAN_OPTIONS", "detect_leaks=0", 1) == 0);
    char directory[] = "/tmp/hikaru-x11-clip-XXXXXX";
    assert(mkdtemp(directory) != NULL);
    assert(setenv("XDG_RUNTIME_DIR", directory, 1) == 0);
    assert(setenv("XDG_CONFIG_HOME", directory, 1) == 0);
    assert(setenv("XDG_CACHE_HOME", directory, 1) == 0);
    assert(setenv("XKB_DEFAULT_LAYOUT", "us", 1) == 0);
    assert(unsetenv("DISPLAY") == 0);
    assert(unsetenv("WAYLAND_SOCKET") == 0);
    struct clip_compositor runtime = {0};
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
    assert(hikaru_xwayland_init(&runtime.xwayland, &runtime.shell));
    assert(runtime.xwayland.server != NULL);
    assert(hikaru_input_init(&runtime.input, &runtime.shell, backend, NULL, NULL));
    assert(wlr_backend_start(backend));
    assert(wlr_headless_add_output(backend, 800, 600) != NULL);
    wlr_keyboard_init(&runtime.keyboard, &keyboard_impl, "Hikaru clipboard test keyboard");
    wl_signal_emit_mutable(&backend->events.new_input, &runtime.keyboard.base);
    const char *socket = wl_display_add_socket_auto(runtime.display);
    assert(socket != NULL);
    assert(setenv("WAYLAND_DISPLAY", socket, 1) == 0);
    assert(getenv("DISPLAY") != NULL);
    const pid_t parent = getpid();
    runtime.client = fork();
    assert(runtime.client >= 0);
    if (runtime.client == 0) {
        child_lifetime(parent);
        _exit(run_client());
    }
    struct wl_event_loop *loop = wl_display_get_event_loop(runtime.display);
    runtime.client_timer = wl_event_loop_add_timer(loop, check_client, &runtime);
    assert(runtime.client_timer != NULL && wl_event_source_timer_update(runtime.client_timer, 50) == 0);
    wl_display_run(runtime.display);
    if (!runtime.client_finished) {
        kill(runtime.client, SIGKILL);
        waitpid(runtime.client, &runtime.client_status, 0);
    }
    wl_event_source_remove(runtime.client_timer);
    wl_display_destroy_clients(runtime.display);
    wlr_keyboard_finish(&runtime.keyboard);
    hikaru_input_finish(&runtime.input);
    hikaru_xwayland_finish(&runtime.xwayland);
    hikaru_lock_finish(&runtime.lock);
    hikaru_shell_finish(&runtime.shell);
    wlr_seat_destroy(seat);
    hikaru_output_adapter_finish(&runtime.outputs);
    wlr_backend_destroy(backend);
    wlr_allocator_destroy(allocator);
    wlr_renderer_destroy(renderer);
    wl_display_destroy(runtime.display);
    hikaru_output_adapter_destroy_scene(&runtime.outputs);
    assert(nftw(directory, remove_test_entry, 32, FTW_DEPTH | FTW_PHYS) == 0);
    assert(runtime.client_finished);
    assert(WIFEXITED(runtime.client_status) && WEXITSTATUS(runtime.client_status) == 0);
    alarm(0);
    return EXIT_SUCCESS;
}
