#include <assert.h>
#include <errno.h>
#include <ftw.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#include <sys/mman.h>
#include <wayland-client.h>
#include "xdg-shell-client-protocol.h"
#include "content-type-v1-client-protocol.h"
#include "security-context-v1-client-protocol.h"

struct session_globals {
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct xdg_wm_base *wm_base;
    struct wp_content_type_manager_v1 *content;
    struct wp_security_context_manager_v1 *security;
    bool has_lock;
    bool has_output_manager;
    bool has_input_method;
    bool has_security;
    bool has_layer_shell;
    bool has_screencopy;
    bool has_output_power;
    uint32_t configure_serial;
    bool configured;
};

static void child_lifetime(pid_t parent) {
    assert(prctl(PR_SET_PDEATHSIG, SIGKILL) == 0);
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

static void xdg_ping(void *data, struct xdg_wm_base *wm_base, uint32_t serial) {
    (void)data;
    xdg_wm_base_pong(wm_base, serial);
}

static const struct xdg_wm_base_listener wm_listener = { .ping = xdg_ping };

static void xdg_surface_configure(void *data, struct xdg_surface *xdg, uint32_t serial) {
    struct session_globals *client = data;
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

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
        const char *interface, uint32_t version) {
    struct session_globals *client = data;
    if (strcmp(interface, "wl_compositor") == 0) {
        client->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, "wl_shm") == 0) {
        client->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, "xdg_wm_base") == 0) {
        client->wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 3);
        assert(xdg_wm_base_add_listener(client->wm_base, &wm_listener, client) == 0);
    } else if (strcmp(interface, wp_content_type_manager_v1_interface.name) == 0) {
        client->content = wl_registry_bind(registry, name, &wp_content_type_manager_v1_interface, 1);
    } else if (strcmp(interface, wp_security_context_manager_v1_interface.name) == 0) {
        client->has_security = true;
        client->security = wl_registry_bind(registry, name, &wp_security_context_manager_v1_interface, 1);
    } else if (strcmp(interface, "ext_session_lock_manager_v1") == 0) {
        client->has_lock = true;
    } else if (strcmp(interface, "zwlr_output_manager_v1") == 0) {
        client->has_output_manager = true;
    } else if (strcmp(interface, "zwp_input_method_manager_v2") == 0) {
        client->has_input_method = true;
    } else if (strcmp(interface, "zwlr_layer_shell_v1") == 0) {
        client->has_layer_shell = true;
    } else if (strcmp(interface, "zwlr_screencopy_manager_v1") == 0) {
        client->has_screencopy = true;
    } else if (strcmp(interface, "zwlr_output_power_manager_v1") == 0) {
        client->has_output_power = true;
    }
    (void)version;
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
    char filename[] = "/tmp/hikaru-session-buffer-XXXXXX";
    const int descriptor = mkstemp(filename);
    const int bytes = 64 * 64 * 4;
    assert(descriptor >= 0 && unlink(filename) == 0 && ftruncate(descriptor, bytes) == 0);
    void *pixels = mmap(NULL, (size_t)bytes, PROT_READ | PROT_WRITE, MAP_SHARED, descriptor, 0);
    assert(pixels != MAP_FAILED);
    memset(pixels, 0x33, (size_t)bytes);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, descriptor, bytes);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, 64, 64, 256, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(descriptor);
    assert(munmap(pixels, (size_t)bytes) == 0);
    return buffer;
}

static char *run_ctl_status(const char *hikaructl, const char *command, int expected_exit) {
    int pipefd[2];
    assert(pipe(pipefd) == 0);
    const pid_t parent = getpid();
    pid_t child = fork();
    assert(child >= 0);
    if (child == 0) {
        child_lifetime(parent);
        close(pipefd[0]);
        assert(dup2(pipefd[1], STDOUT_FILENO) >= 0);
        close(pipefd[1]);
        execl(hikaructl, hikaructl, command, (char *)NULL);
        _exit(127);
    }
    close(pipefd[1]);
    size_t used = 0, cap = 4096;
    char *buffer = malloc(cap);
    assert(buffer != NULL);
    for (;;) {
        if (used + 256 >= cap) {
            cap *= 2;
            buffer = realloc(buffer, cap);
            assert(buffer != NULL);
        }
        const ssize_t bytes = read(pipefd[0], buffer + used, cap - used - 1);
        if (bytes <= 0) {
            break;
        }
        used += (size_t)bytes;
    }
    close(pipefd[0]);
    buffer[used] = '\0';
    int status;
    assert(waitpid(child, &status, 0) == child);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == expected_exit);
    return buffer;
}

static char *run_ctl(const char *hikaructl, const char *command) {
    return run_ctl_status(hikaructl, command, 0);
}

static char *wait_ctl_status(const char *hikaructl, const char *command, const char *needle, int expected_exit) {
    char *reply = NULL;
    for (int attempt = 0; attempt < 50; ++attempt) {
        free(reply);
        reply = run_ctl_status(hikaructl, command, expected_exit);
        if (strstr(reply, needle) != NULL) {
            return reply;
        }
        (void)poll(NULL, 0, 20);
    }
    fprintf(stderr, "hikaructl %s missing %s:\n%s\n", command, needle, reply);
    assert(0);
    return reply;
}

static char *wait_ctl(const char *hikaructl, const char *command, const char *needle) {
    return wait_ctl_status(hikaructl, command, needle, 0);
}

static unsigned long long field_u64(const char *text, const char *key) {
    const char *found = strstr(text, key);
    assert(found != NULL);
    return strtoull(found + strlen(key), NULL, 10);
}

static int field_int(const char *text, const char *key) {
    const char *found = strstr(text, key);
    assert(found != NULL);
    return atoi(found + strlen(key));
}

static int count_needle(const char *text, const char *needle) {
    int count = 0;
    const size_t length = strlen(needle);
    for (const char *cursor = text; (cursor = strstr(cursor, needle)) != NULL; cursor += length) {
        count += 1;
    }
    return count;
}

static int parse_nth_output_id(const char *text, int nth) {
    const char *cursor = text;
    for (int index = 0; index <= nth; ++index) {
        cursor = strstr(cursor, "output id=");
        assert(cursor != NULL);
        if (index == nth) {
            return atoi(cursor + 10);
        }
        cursor += 10;
    }
    return -1;
}

static int output_line_field(const char *text, int output_id, const char *key) {
    char prefix[64];
    assert(snprintf(prefix, sizeof(prefix), "output id=%d ", output_id) > 0);
    const char *line = strstr(text, prefix);
    assert(line != NULL);
    const char *newline = strchr(line, '\n');
    const char *found = strstr(line, key);
    assert(found != NULL && (newline == NULL || found < newline));
    return atoi(found + strlen(key));
}

static void wait_configured(struct wl_display *display, struct session_globals *client) {
    int spins = 0;
    while (!client->configured && spins++ < 256) {
        assert(wl_display_dispatch(display) >= 0);
    }
    assert(client->configured);
}

struct configure_wait {
    uint32_t serial;
    bool configured;
};

static void extra_xdg_configure(void *data, struct xdg_surface *xdg, uint32_t serial) {
    struct configure_wait *wait = data;
    (void)xdg;
    wait->serial = serial;
    wait->configured = true;
}

static const struct xdg_surface_listener extra_xdg_listener = { .configure = extra_xdg_configure };

static void wait_extra_configured(struct wl_display *display, struct configure_wait *wait) {
    int spins = 0;
    while (!wait->configured && spins++ < 256) {
        assert(wl_display_dispatch(display) >= 0);
    }
    assert(wait->configured);
}

static int parse_nth_view_id(const char *text, int nth) {
    const char *cursor = text;
    for (int index = 0; index <= nth; ++index) {
        cursor = strstr(cursor, "view id=");
        assert(cursor != NULL);
        if (index == nth) {
            return atoi(cursor + 8);
        }
        cursor += 8;
    }
    return -1;
}

int main(int argc, char **argv) {
    assert(argc == 3);
    alarm(45);
    char directory[] = "/tmp/hikaru-session-XXXXXX";
    assert(mkdtemp(directory) != NULL);
    assert(setenv("XDG_RUNTIME_DIR", directory, 1) == 0);
    assert(setenv("XDG_CONFIG_HOME", directory, 1) == 0);
    assert(setenv("XDG_CACHE_HOME", directory, 1) == 0);
    assert(setenv("WLR_BACKENDS", "headless", 1) == 0);
    assert(setenv("WLR_RENDERER", "pixman", 1) == 0);
    assert(setenv("WLR_HEADLESS_OUTPUTS", "2", 1) == 0);
    assert(unsetenv("WAYLAND_SOCKET") == 0);
    unsetenv("WAYLAND_DISPLAY");

    char conf_dir[256];
    char conf_path[256];
    assert(snprintf(conf_dir, sizeof(conf_dir), "%s/hikaru", directory) > 0);
    assert(mkdir(conf_dir, 0700) == 0);
    assert(snprintf(conf_path, sizeof(conf_path), "%s/hikaru.conf", conf_dir) > 0);
    FILE *conf = fopen(conf_path, "w");
    assert(conf != NULL);
    assert(fputs("layout split\nsheets 9\nworkspace default\nworkspace development\n"
        "workspace research\nworkspace communication\n", conf) >= 0);
    assert(fclose(conf) == 0);

    int ready_pipe[2];
    assert(pipe(ready_pipe) == 0);
    const pid_t parent = getpid();
    pid_t server = fork();
    assert(server >= 0);
    if (server == 0) {
        child_lifetime(parent);
        close(ready_pipe[0]);
        assert(dup2(ready_pipe[1], STDOUT_FILENO) >= 0);
        close(ready_pipe[1]);
        execl(argv[1], argv[1], (char *)NULL);
        _exit(127);
    }
    close(ready_pipe[1]);
    FILE *ready = fdopen(ready_pipe[0], "r");
    assert(ready != NULL);
    char line[512];
    assert(fgets(line, sizeof(line), ready) != NULL);
    assert(strncmp(line, "WAYLAND_DISPLAY=", 16) == 0);
    line[strcspn(line, "\n")] = '\0';
    assert(setenv("WAYLAND_DISPLAY", line + 16, 1) == 0);
    fclose(ready);

    struct wl_display *display = wl_display_connect(NULL);
    assert(display != NULL);
    struct session_globals client = {0};
    struct wl_registry *registry = wl_display_get_registry(display);
    assert(wl_registry_add_listener(registry, &registry_listener, &client) == 0);
    assert(wl_display_roundtrip(display) >= 0);
    assert(wl_display_roundtrip(display) >= 0);
    assert(client.compositor && client.shm && client.wm_base && client.content && client.security);
    assert(client.has_layer_shell && client.has_screencopy && client.has_output_power);
    assert(client.has_lock && client.has_output_manager && client.has_input_method && client.has_security);

    char *security = run_ctl(argv[2], "security");
    assert(strstr(security, "sandbox_filter=1") != NULL);
    assert(strstr(security, "capture_advertised=0") != NULL);
    assert(strstr(security, "xwayland=starting") != NULL ||
        strstr(security, "xwayland=ready") != NULL ||
        strstr(security, "xwayland=disabled") != NULL ||
        strstr(security, "xwayland=unavailable") != NULL);
    free(security);

    struct wl_surface *surface = wl_compositor_create_surface(client.compositor);
    struct xdg_surface *xdg = xdg_wm_base_get_xdg_surface(client.wm_base, surface);
    struct xdg_toplevel *toplevel = xdg_surface_get_toplevel(xdg);
    assert(xdg_surface_add_listener(xdg, &xdg_surface_listener, &client) == 0);
    assert(xdg_toplevel_add_listener(toplevel, &toplevel_listener, &client) == 0);
    xdg_toplevel_set_title(toplevel, "session-client");
    xdg_toplevel_set_app_id(toplevel, "hikaru-session-test");
    wl_surface_commit(surface);
    wait_configured(display, &client);
    xdg_surface_ack_configure(xdg, client.configure_serial);
    struct wl_buffer *buffer = make_buffer(client.shm);
    struct wp_content_type_v1 *content_type = wp_content_type_manager_v1_get_surface_content_type(client.content, surface);
    wp_content_type_v1_set_content_type(content_type, WP_CONTENT_TYPE_V1_TYPE_VIDEO);
    wl_surface_attach(surface, buffer, 0, 0);
    wl_surface_damage_buffer(surface, 0, 0, 64, 64);
    wl_surface_commit(surface);
    assert(wl_display_roundtrip(display) >= 0);

    char *views = wait_ctl(argv[2], "views", "content=video");
    assert(strstr(views, "title=session-client") != NULL);
    assert(strstr(views, "mapped=1") != NULL);
    assert(strstr(views, "minimized=0") != NULL);
    assert(strstr(views, "app=hikaru-session-test") != NULL);
    free(views);
    char *focus = wait_ctl(argv[2], "focus", "view=");
    assert(strstr(focus, "view=-1") == NULL);
    free(focus);
    char *clients = wait_ctl(argv[2], "clients", "phase=mapped");
    free(clients);
    char *surfaces = wait_ctl(argv[2], "surfaces", "role=toplevel");
    assert(strstr(surfaces, "phase=mapped") != NULL);
    free(surfaces);

    char *outputs = wait_ctl(argv[2], "outputs", "enabled=1");
    assert(count_needle(outputs, "output id=") == 2);
    assert(count_needle(outputs, "enabled=1") == 2);
    const int output_a = parse_nth_output_id(outputs, 0);
    const int output_b = parse_nth_output_id(outputs, 1);
    assert(output_a >= 0 && output_b >= 0 && output_a != output_b);
    assert(output_line_field(outputs, output_a, "workspace=") != output_line_field(outputs, output_b, "workspace="));
    free(outputs);
    focus = wait_ctl(argv[2], "focus", "output=");
    const int origin_output = field_int(focus, "output=");
    const int origin_workspace = field_int(focus, "workspace=");
    free(focus);
    assert(origin_output == output_a || origin_output == output_b);

    char *applied = wait_ctl(argv[2], "action move-output-next", "OK action=move-output-next");
    free(applied);
    assert(wl_display_roundtrip(display) >= 0);
    focus = wait_ctl(argv[2], "focus", "output=");
    const int moved_output = field_int(focus, "output=");
    const int moved_workspace = field_int(focus, "workspace=");
    const int moved_view = field_int(focus, "view=");
    free(focus);
    assert(moved_output != origin_output);
    assert(moved_workspace != origin_workspace);
    assert(moved_view >= 0);
    views = wait_ctl(argv[2], "views", "mapped=1");
    assert(strstr(views, "visible=1") != NULL);
    free(views);

    char output_cmd[64];
    assert(snprintf(output_cmd, sizeof(output_cmd), "output-disable %d", origin_output) > 0);
    applied = wait_ctl(argv[2], output_cmd, "OK output-disable");
    free(applied);
    assert(wl_display_roundtrip(display) >= 0);
    outputs = wait_ctl(argv[2], "outputs", "enabled=0");
    assert(count_needle(outputs, "output id=") == 2);
    assert(count_needle(outputs, "enabled=1") == 1);
    assert(count_needle(outputs, "enabled=0") == 1);
    free(outputs);
    views = wait_ctl(argv[2], "views", "mapped=1");
    assert(strstr(views, "title=session-client") != NULL);
    assert(strstr(views, "visible=1") != NULL);
    free(views);
    focus = wait_ctl(argv[2], "focus", "output=");
    assert(field_int(focus, "output=") == moved_output);
    assert(field_int(focus, "view=") == moved_view);
    free(focus);

    assert(snprintf(output_cmd, sizeof(output_cmd), "output-enable %d", origin_output) > 0);
    applied = wait_ctl(argv[2], output_cmd, "OK output-enable");
    free(applied);
    assert(wl_display_roundtrip(display) >= 0);
    outputs = wait_ctl(argv[2], "outputs", "enabled=1");
    assert(count_needle(outputs, "enabled=1") == 2);
    assert(output_line_field(outputs, output_a, "workspace=") != output_line_field(outputs, output_b, "workspace="));
    free(outputs);

    assert(snprintf(output_cmd, sizeof(output_cmd), "output-disable %d", moved_output) > 0);
    applied = wait_ctl(argv[2], output_cmd, "OK output-disable");
    free(applied);
    assert(wl_display_roundtrip(display) >= 0);
    views = wait_ctl(argv[2], "views", "mapped=1");
    assert(strstr(views, "visible=1") != NULL);
    free(views);
    focus = wait_ctl(argv[2], "focus", "output=");
    assert(field_int(focus, "output=") == origin_output);
    assert(field_int(focus, "view=") >= 0);
    free(focus);
    outputs = wait_ctl(argv[2], "outputs", "enabled=0");
    assert(count_needle(outputs, "enabled=1") == 1);
    free(outputs);

    assert(snprintf(output_cmd, sizeof(output_cmd), "output-enable %d", moved_output) > 0);
    applied = wait_ctl(argv[2], output_cmd, "OK output-enable");
    free(applied);
    assert(wl_display_roundtrip(display) >= 0);
    outputs = wait_ctl(argv[2], "outputs", "enabled=1");
    assert(count_needle(outputs, "enabled=1") == 2);
    assert(output_line_field(outputs, output_a, "workspace=") != output_line_field(outputs, output_b, "workspace="));
    const int workspace_a = output_line_field(outputs, output_a, "workspace=");
    const int workspace_b = output_line_field(outputs, output_b, "workspace=");
    free(outputs);
    applied = wait_ctl(argv[2], "output-power off", "OK output-power off");
    free(applied);
    assert(wl_display_roundtrip(display) >= 0);
    outputs = wait_ctl(argv[2], "outputs", "powered=0");
    assert(count_needle(outputs, "enabled=1") == 2);
    assert(count_needle(outputs, "powered=0") == 2);
    assert(output_line_field(outputs, output_a, "workspace=") == workspace_a);
    assert(output_line_field(outputs, output_b, "workspace=") == workspace_b);
    free(outputs);
    views = wait_ctl(argv[2], "views", "mapped=1");
    assert(strstr(views, "title=session-client") != NULL);
    free(views);
    applied = wait_ctl(argv[2], "output-power on", "OK output-power on");
    free(applied);
    assert(wl_display_roundtrip(display) >= 0);
    outputs = wait_ctl(argv[2], "outputs", "powered=1");
    assert(count_needle(outputs, "powered=1") == 2);
    assert(output_line_field(outputs, output_a, "workspace=") == workspace_a);
    assert(output_line_field(outputs, output_b, "workspace=") == workspace_b);
    free(outputs);
    applied = wait_ctl(argv[2], "action move-output-previous", "OK action=move-output-previous");
    free(applied);
    assert(wl_display_roundtrip(display) >= 0);
    focus = wait_ctl(argv[2], "focus", "output=");
    assert(field_int(focus, "view=") >= 0);
    free(focus);

    (void)poll(NULL, 0, 150);
    char *renderer1 = run_ctl(argv[2], "renderer");
    const unsigned long long submitted1 = field_u64(renderer1, "submitted=");
    assert(strstr(renderer1, "scanout=") != NULL);
    free(renderer1);
    (void)poll(NULL, 0, 400);
    char *renderer2 = run_ctl(argv[2], "renderer");
    const unsigned long long submitted2 = field_u64(renderer2, "submitted=");
    assert(submitted2 == submitted1);
    free(renderer2);

    struct configure_wait extra_wait = {0};
    struct wl_surface *surface2 = wl_compositor_create_surface(client.compositor);
    struct xdg_surface *xdg2 = xdg_wm_base_get_xdg_surface(client.wm_base, surface2);
    struct xdg_toplevel *toplevel2 = xdg_surface_get_toplevel(xdg2);
    assert(xdg_surface_add_listener(xdg2, &extra_xdg_listener, &extra_wait) == 0);
    assert(xdg_toplevel_add_listener(toplevel2, &toplevel_listener, NULL) == 0);
    xdg_toplevel_set_title(toplevel2, "session-client-2");
    xdg_toplevel_set_app_id(toplevel2, "hikaru-session-test-2");
    wl_surface_commit(surface2);
    wait_extra_configured(display, &extra_wait);
    xdg_surface_ack_configure(xdg2, extra_wait.serial);
    struct wl_buffer *buffer2 = make_buffer(client.shm);
    wl_surface_attach(surface2, buffer2, 0, 0);
    wl_surface_damage_buffer(surface2, 0, 0, 64, 64);
    wl_surface_commit(surface2);
    assert(wl_display_roundtrip(display) >= 0);

    views = wait_ctl(argv[2], "views", "title=session-client-2");
    assert(strstr(views, "title=session-client") != NULL);
    const int view0 = parse_nth_view_id(views, 0);
    const int view1 = parse_nth_view_id(views, 1);
    assert(view0 >= 0 && view1 >= 0 && view0 != view1);
    free(views);

    char action[64];
    assert(snprintf(action, sizeof(action), "action focus-view %d", view0) > 0);
    applied = wait_ctl(argv[2], action, "OK action=focus-view");
    free(applied);
    assert(wl_display_roundtrip(display) >= 0);
    focus = wait_ctl(argv[2], "focus", "view=");
    assert(strstr(focus, "view=-1") == NULL);
    free(focus);

    applied = wait_ctl(argv[2], "action focus-next", "OK action=focus-next");
    free(applied);
    assert(wl_display_roundtrip(display) >= 0);
    applied = wait_ctl(argv[2], "action mark-set a", "OK action=mark-set");
    free(applied);
    char *marks = wait_ctl(argv[2], "marks", "name=a");
    free(marks);
    applied = wait_ctl(argv[2], "action sheet 2", "OK action=sheet");
    free(applied);
    assert(wl_display_roundtrip(display) >= 0);
    focus = wait_ctl(argv[2], "focus", "sheet=1");
    free(focus);
    applied = wait_ctl(argv[2], "action sheet-1", "OK action=sheet-1");
    free(applied);
    assert(wl_display_roundtrip(display) >= 0);
    applied = wait_ctl(argv[2], "action mark-jump a", "OK action=mark-jump");
    free(applied);
    assert(wl_display_roundtrip(display) >= 0);
    applied = wait_ctl(argv[2], "action layout-cycle", "OK action=layout-cycle");
    free(applied);
    char *sheets = run_ctl(argv[2], "sheets");
    assert(strstr(sheets, "layout=") != NULL);
    free(sheets);
    applied = wait_ctl(argv[2], "action fullscreen", "OK action=fullscreen");
    free(applied);
    assert(wl_display_roundtrip(display) >= 0);
    views = wait_ctl(argv[2], "views", "arrange=3");
    free(views);
    applied = wait_ctl(argv[2], "action fullscreen", "OK action=fullscreen");
    free(applied);
    applied = wait_ctl(argv[2], "action group-assign g", "OK action=group-assign");
    free(applied);
    char *groups = wait_ctl(argv[2], "groups", "name=g");
    free(groups);
    applied = wait_ctl(argv[2], "action group-toggle", "OK action=group-toggle");
    free(applied);
    groups = wait_ctl(argv[2], "groups", "hidden=1");
    free(groups);
    applied = wait_ctl(argv[2], "action group-toggle g", "OK action=group-toggle");
    free(applied);
    groups = wait_ctl(argv[2], "groups", "hidden=0");
    free(groups);
    applied = wait_ctl(argv[2], "action move-sheet 2", "OK action=move-sheet");
    free(applied);
    assert(wl_display_roundtrip(display) >= 0);
    char *workspaces = run_ctl(argv[2], "workspaces");
    int workspace_lines = 0;
    for (const char *cursor = workspaces; (cursor = strstr(cursor, "workspace id=")) != NULL; cursor += 13) {
        workspace_lines += 1;
    }
    free(workspaces);
    if (workspace_lines >= 2) {
        applied = wait_ctl(argv[2], "action workspace 2", "OK action=workspace");
        free(applied);
        assert(wl_display_roundtrip(display) >= 0);
        focus = wait_ctl(argv[2], "focus", "workspace=1");
        free(focus);
        applied = wait_ctl(argv[2], "action workspace 1", "OK action=workspace");
        free(applied);
        assert(wl_display_roundtrip(display) >= 0);
    }
    applied = wait_ctl_status(argv[2], "action unknown-verb", "ERR unknown-action", 1);
    free(applied);

    conf = fopen(conf_path, "w");
    assert(conf != NULL);
    assert(fputs("layout stack\nsheets 3\nworkspace coding\n", conf) >= 0);
    assert(fclose(conf) == 0);
    applied = wait_ctl(argv[2], "reload", "OK reload-applied");
    free(applied);
    char *workspaces_reload = wait_ctl(argv[2], "workspaces", "name=coding");
    free(workspaces_reload);
    char *sheets_reload = wait_ctl(argv[2], "sheets", "layout=stack");
    free(sheets_reload);
    conf = fopen(conf_path, "w");
    assert(conf != NULL);
    assert(fputs("layout spiral\n", conf) >= 0);
    assert(fclose(conf) == 0);
    applied = wait_ctl_status(argv[2], "reload", "ERR reload-rejected", 1);
    free(applied);
    workspaces_reload = wait_ctl(argv[2], "workspaces", "name=coding");
    free(workspaces_reload);

    const char *rejected_configs[] = {
        "workspace partial\nworkspace b\nworkspace c\nworkspace d\n"
        "workspace e\nworkspace f\nworkspace g\nworkspace h\nlayout full\nsheets 9\n",
        "workspace partial\nlayout full\nxkb-layout no-such-hikaru-keymap\n",
        "workspace partial\nlayout full\nxkb-layout pl\n",
        "workspace partial\nrepeat-rate nonsense\n"
    };
    char *before_workspaces = run_ctl(argv[2], "workspaces");
    char *before_sheets = run_ctl(argv[2], "sheets");
    char *before_marks = run_ctl(argv[2], "marks");
    for (size_t index = 0; index < sizeof(rejected_configs) / sizeof(rejected_configs[0]); ++index) {
        conf = fopen(conf_path, "w");
        assert(conf != NULL && fputs(rejected_configs[index], conf) >= 0 && fclose(conf) == 0);
        applied = wait_ctl_status(argv[2], "reload", "ERR reload-rejected", 1);
        free(applied);
        workspaces_reload = run_ctl(argv[2], "workspaces");
        sheets_reload = run_ctl(argv[2], "sheets");
        marks = run_ctl(argv[2], "marks");
        assert(strcmp(workspaces_reload, before_workspaces) == 0);
        assert(strcmp(sheets_reload, before_sheets) == 0);
        assert(strcmp(marks, before_marks) == 0);
        free(workspaces_reload);
        free(sheets_reload);
        free(marks);
        assert(wl_display_roundtrip(display) >= 0);
    }
    free(before_workspaces);
    free(before_sheets);
    free(before_marks);
    /* A subsequent supported reload must still succeed after every rejection. */
    conf = fopen(conf_path, "w");
    assert(conf != NULL);
    assert(fputs("workspace coding\nlayout stack\nsheets 3\nrepeat-rate 40\nrepeat-delay 700\n", conf) >= 0);
    assert(fclose(conf) == 0);
    applied = wait_ctl(argv[2], "reload", "OK reload-applied");
    free(applied);

    xdg_toplevel_destroy(toplevel2);
    xdg_surface_destroy(xdg2);
    wl_surface_destroy(surface2);
    wl_buffer_destroy(buffer2);
    assert(wl_display_roundtrip(display) >= 0);

    xdg_toplevel_set_minimized(toplevel);
    assert(wl_display_roundtrip(display) >= 0);
    views = wait_ctl(argv[2], "views", "minimized=1");
    assert(strstr(views, "visible=0") != NULL);
    free(views);

    char sandbox_path[108];
    assert(snprintf(sandbox_path, sizeof(sandbox_path), "%s/sandbox", directory) > 0);
    unlink(sandbox_path);
    int listen_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    assert(listen_fd >= 0);
    struct sockaddr_un address = { .sun_family = AF_UNIX };
    assert(strlen(sandbox_path) < sizeof(address.sun_path));
    memcpy(address.sun_path, sandbox_path, strlen(sandbox_path) + 1);
    assert(bind(listen_fd, (struct sockaddr *)&address, sizeof(address)) == 0);
    assert(listen(listen_fd, 4) == 0);
    int close_pipe[2];
    assert(pipe(close_pipe) == 0);
    struct wp_security_context_v1 *context =
        wp_security_context_manager_v1_create_listener(client.security, listen_fd, close_pipe[0]);
    wp_security_context_v1_set_sandbox_engine(context, "hikaru-test");
    wp_security_context_v1_set_app_id(context, "sandboxed");
    wp_security_context_v1_set_instance_id(context, "1");
    wp_security_context_v1_commit(context);
    assert(wl_display_roundtrip(display) >= 0);
    close(listen_fd);
    close(close_pipe[0]);

    int sandbox_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    assert(sandbox_fd >= 0);
    int connected = -1;
    for (int attempt = 0; attempt < 50 && connected != 0; ++attempt) {
        connected = connect(sandbox_fd, (struct sockaddr *)&address, sizeof(address));
        if (connected != 0) {
            (void)poll(NULL, 0, 20);
            assert(wl_display_roundtrip(display) >= 0);
        }
    }
    assert(connected == 0);
    struct wl_display *sandboxed = wl_display_connect_to_fd(sandbox_fd);
    assert(sandboxed != NULL);
    struct session_globals nested = {0};
    struct wl_registry *nested_registry = wl_display_get_registry(sandboxed);
    assert(wl_registry_add_listener(nested_registry, &registry_listener, &nested) == 0);
    assert(wl_display_roundtrip(sandboxed) >= 0);
    assert(wl_display_roundtrip(sandboxed) >= 0);
    assert(nested.compositor != NULL && nested.wm_base != NULL);
    assert(!nested.has_lock && !nested.has_output_manager && !nested.has_input_method && !nested.has_security);
    assert(nested.has_layer_shell);
    assert(!nested.has_screencopy && !nested.has_output_power);
    assert(nested.security == NULL);

    if (nested.content != NULL) {
        wp_content_type_manager_v1_destroy(nested.content);
    }
    if (nested.wm_base != NULL) {
        xdg_wm_base_destroy(nested.wm_base);
    }
    if (nested.shm != NULL) {
        wl_shm_destroy(nested.shm);
    }
    if (nested.compositor != NULL) {
        wl_compositor_destroy(nested.compositor);
    }
    wl_registry_destroy(nested_registry);
    wl_display_disconnect(sandboxed);
    close(close_pipe[1]);
    wp_security_context_v1_destroy(context);
    wp_content_type_v1_destroy(content_type);
    xdg_toplevel_destroy(toplevel);
    xdg_surface_destroy(xdg);
    wl_surface_destroy(surface);
    wl_buffer_destroy(buffer);
    wp_content_type_manager_v1_destroy(client.content);
    wp_security_context_manager_v1_destroy(client.security);
    xdg_wm_base_destroy(client.wm_base);
    wl_shm_destroy(client.shm);
    wl_compositor_destroy(client.compositor);
    wl_registry_destroy(registry);
    assert(wl_display_roundtrip(display) >= 0);
    wl_display_disconnect(display);

    assert(kill(server, SIGTERM) == 0);
    int server_status;
    assert(waitpid(server, &server_status, 0) == server);
    assert(WIFEXITED(server_status) && WEXITSTATUS(server_status) == 0);
    unlink(sandbox_path);
    assert(nftw(directory, remove_test_entry, 32, FTW_DEPTH | FTW_PHYS) == 0);
    puts("Session diagnostics, two-output mapped-view migration, content-type, minimize, idle frames, security-context filter, hikaructl Core actions, and configuration reload exercised.");
    alarm(0);
    return 0;
}
