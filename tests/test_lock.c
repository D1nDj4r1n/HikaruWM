#include <assert.h>
#include <ftw.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-client.h>
#include "ext-session-lock-v1-client-protocol.h"
#include "hyprland-lock-notify-v1-client-protocol.h"

struct notify_client {
    struct wl_registry *registry;
    struct hyprland_lock_notifier_v1 *notifier;
    struct hyprland_lock_notification_v1 *notification;
    int locked_count;
    int unlocked_count;
};

static void notify_locked(void *data, struct hyprland_lock_notification_v1 *notification) {
    struct notify_client *client = data;
    (void)notification;
    client->locked_count += 1;
}

static void notify_unlocked(void *data, struct hyprland_lock_notification_v1 *notification) {
    struct notify_client *client = data;
    (void)notification;
    client->unlocked_count += 1;
}

static const struct hyprland_lock_notification_v1_listener notify_listener = {
    .locked = notify_locked, .unlocked = notify_unlocked
};

static void notify_registry_global(void *data, struct wl_registry *registry, uint32_t name,
        const char *interface, uint32_t version) {
    struct notify_client *client = data;
    (void)version;
    if (strcmp(interface, hyprland_lock_notifier_v1_interface.name) == 0) {
        client->notifier = wl_registry_bind(registry, name, &hyprland_lock_notifier_v1_interface, 1);
    }
}

static void notify_registry_remove(void *data, struct wl_registry *registry, uint32_t name) {
    (void)data;
    (void)registry;
    (void)name;
}

static const struct wl_registry_listener notify_registry_listener = {
    .global = notify_registry_global, .global_remove = notify_registry_remove
};

static void connect_notify(struct notify_client *client, struct wl_display **display_out) {
    struct wl_display *display = wl_display_connect(NULL);
    assert(client != NULL);
    memset(client, 0, sizeof(*client));
    assert(display != NULL);
    client->registry = wl_display_get_registry(display);
    assert(wl_registry_add_listener(client->registry, &notify_registry_listener, client) == 0);
    assert(wl_display_roundtrip(display) >= 0);
    assert(client->notifier != NULL);
    client->notification = hyprland_lock_notifier_v1_get_lock_notification(client->notifier);
    assert(hyprland_lock_notification_v1_add_listener(client->notification, &notify_listener, client) == 0);
    assert(wl_display_roundtrip(display) >= 0);
    *display_out = display;
}

static void disconnect_notify(struct wl_display *display, struct notify_client *client) {
    if (client->notification != NULL) {
        hyprland_lock_notification_v1_destroy(client->notification);
        client->notification = NULL;
    }
    if (client->notifier != NULL) {
        hyprland_lock_notifier_v1_destroy(client->notifier);
        client->notifier = NULL;
    }
    if (client->registry != NULL) {
        wl_registry_destroy(client->registry);
        client->registry = NULL;
    }
    if (display != NULL) {
        wl_display_disconnect(display);
    }
}

static void wait_notify_counts(struct wl_display *display, struct notify_client *client,
        int locked, int unlocked) {
    for (int attempt = 0; attempt < 80; ++attempt) {
        if (client->locked_count == locked && client->unlocked_count == unlocked) {
            return;
        }
        assert(wl_display_roundtrip(display) >= 0);
    }
    assert(client->locked_count == locked);
    assert(client->unlocked_count == unlocked);
}

struct lock_output {
    struct wl_output *output;
    struct wl_surface *surface;
    struct ext_session_lock_surface_v1 *lock_surface;
    struct wl_buffer *buffer;
    uint32_t width;
    uint32_t height;
    uint32_t serial;
    bool configured;
    bool mapped;
};

struct lock_client {
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct ext_session_lock_manager_v1 *manager;
    struct ext_session_lock_v1 *lock;
    struct lock_output outputs[8];
    int output_count;
    bool locked;
    bool finished;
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

static struct wl_buffer *make_buffer(struct wl_shm *shm, uint32_t width, uint32_t height) {
    char filename[] = "/tmp/hikaru-lock-buffer-XXXXXX";
    const int descriptor = mkstemp(filename);
    const int stride = (int)width * 4;
    const int bytes = stride * (int)height;
    assert(descriptor >= 0 && unlink(filename) == 0 && ftruncate(descriptor, bytes) == 0);
    void *pixels = mmap(NULL, (size_t)bytes, PROT_READ | PROT_WRITE, MAP_SHARED, descriptor, 0);
    assert(pixels != MAP_FAILED);
    memset(pixels, 0x11, (size_t)bytes);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, descriptor, bytes);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, (int)width, (int)height,
        stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(descriptor);
    assert(munmap(pixels, (size_t)bytes) == 0);
    return buffer;
}

static void lock_surface_configure(void *data, struct ext_session_lock_surface_v1 *surface,
        uint32_t serial, uint32_t width, uint32_t height) {
    struct lock_output *output = data;
    (void)surface;
    assert(width > 0 && height > 0);
    output->serial = serial;
    output->width = width;
    output->height = height;
    output->configured = true;
}

static const struct ext_session_lock_surface_v1_listener lock_surface_listener = {
    .configure = lock_surface_configure
};

static void session_locked(void *data, struct ext_session_lock_v1 *lock) {
    struct lock_client *client = data;
    (void)lock;
    client->locked = true;
}

static void session_finished(void *data, struct ext_session_lock_v1 *lock) {
    struct lock_client *client = data;
    (void)lock;
    client->finished = true;
}

static const struct ext_session_lock_v1_listener lock_listener = {
    .locked = session_locked, .finished = session_finished
};

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
        const char *interface, uint32_t version) {
    struct lock_client *client = data;
    if (strcmp(interface, "wl_compositor") == 0) {
        client->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, "wl_shm") == 0) {
        client->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, "wl_output") == 0) {
        assert(client->output_count < 8);
        struct lock_output *output = &client->outputs[client->output_count++];
        output->output = wl_registry_bind(registry, name, &wl_output_interface,
            version >= 4 ? 4 : version);
    } else if (strcmp(interface, ext_session_lock_manager_v1_interface.name) == 0) {
        client->manager = wl_registry_bind(registry, name, &ext_session_lock_manager_v1_interface, 1);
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

static void map_lock_surfaces(struct lock_client *client) {
    for (int index = 0; index < client->output_count; ++index) {
        struct lock_output *output = &client->outputs[index];
        output->surface = wl_compositor_create_surface(client->compositor);
        output->lock_surface = ext_session_lock_v1_get_lock_surface(client->lock,
            output->surface, output->output);
        assert(ext_session_lock_surface_v1_add_listener(output->lock_surface,
            &lock_surface_listener, output) == 0);
    }
}

static void commit_lock_surfaces(struct wl_display *display, struct lock_client *client) {
    for (int index = 0; index < client->output_count; ++index) {
        struct lock_output *output = &client->outputs[index];
        while (!output->configured) {
            assert(wl_display_dispatch(display) >= 0);
        }
        ext_session_lock_surface_v1_ack_configure(output->lock_surface, output->serial);
        output->buffer = make_buffer(client->shm, output->width, output->height);
        wl_surface_attach(output->surface, output->buffer, 0, 0);
        wl_surface_damage_buffer(output->surface, 0, 0, (int)output->width, (int)output->height);
        wl_surface_commit(output->surface);
        output->mapped = true;
    }
}

static int locker_main(bool unlock, int wait_fd, bool supply_surfaces) {
    struct wl_display *display = wl_display_connect(NULL);
    assert(display != NULL);
    struct lock_client client = {0};
    struct wl_registry *registry = wl_display_get_registry(display);
    assert(wl_registry_add_listener(registry, &registry_listener, &client) == 0);
    assert(wl_display_roundtrip(display) >= 0);
    assert(wl_display_roundtrip(display) >= 0);
    assert(client.compositor != NULL && client.shm != NULL && client.manager != NULL);
    assert(client.output_count > 0);
    client.lock = ext_session_lock_manager_v1_lock(client.manager);
    assert(ext_session_lock_v1_add_listener(client.lock, &lock_listener, &client) == 0);
    if (supply_surfaces) {
        map_lock_surfaces(&client);
        assert(wl_display_roundtrip(display) >= 0);
        commit_lock_surfaces(display, &client);
    }
    while (!client.locked && !client.finished) {
        assert(wl_display_dispatch(display) >= 0);
    }
    assert(client.locked && !client.finished);
    puts("LOCKED");
    fflush(stdout);
    char proceed = 0;
    assert(read(wait_fd, &proceed, 1) == 1);
    close(wait_fd);
    if (unlock) {
        ext_session_lock_v1_unlock_and_destroy(client.lock);
        client.lock = NULL;
        assert(wl_display_roundtrip(display) >= 0);
    } else {
        while (wl_display_dispatch(display) >= 0) {}
    }
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    return 0;
}

static char *run_ctl(const char *hikaructl, const char *command) {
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
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    return buffer;
}

static pid_t start_locker(bool unlock, int *ready_fd, int *wait_fd) {
    int ready_pipe[2], wait_pipe[2];
    assert(pipe(ready_pipe) == 0 && pipe(wait_pipe) == 0);
    const pid_t parent = getpid();
    pid_t child = fork();
    assert(child >= 0);
    if (child == 0) {
        child_lifetime(parent);
        close(ready_pipe[0]);
        close(wait_pipe[1]);
        assert(dup2(ready_pipe[1], STDOUT_FILENO) >= 0);
        close(ready_pipe[1]);
        _exit(locker_main(unlock, wait_pipe[0], true));
    }
    close(ready_pipe[1]);
    close(wait_pipe[0]);
    *ready_fd = ready_pipe[0];
    *wait_fd = wait_pipe[1];
    return child;
}

static void release_locker(int wait_fd) {
    const char proceed = 1;
    assert(write(wait_fd, &proceed, 1) == 1);
    close(wait_fd);
}

static void expect_line(int fd, const char *expected) {
    char line[128];
    FILE *stream = fdopen(fd, "r");
    assert(stream != NULL);
    assert(fgets(line, sizeof(line), stream) != NULL);
    line[strcspn(line, "\n")] = '\0';
    assert(strcmp(line, expected) == 0);
    fclose(stream);
}

static void test_zero_output_stays_locking(const char *hikaru, const char *hikaructl) {
    char directory[] = "/tmp/hikaru-lock-empty-XXXXXX";
    assert(mkdtemp(directory) != NULL);
    assert(setenv("XDG_RUNTIME_DIR", directory, 1) == 0);
    assert(setenv("XDG_CONFIG_HOME", directory, 1) == 0);
    assert(setenv("XDG_CACHE_HOME", directory, 1) == 0);
    assert(setenv("WLR_BACKENDS", "headless", 1) == 0);
    assert(setenv("WLR_RENDERER", "pixman", 1) == 0);
    assert(setenv("WLR_HEADLESS_OUTPUTS", "0", 1) == 0);
    assert(unsetenv("WAYLAND_SOCKET") == 0);
    unsetenv("WAYLAND_DISPLAY");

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
        execl(hikaru, hikaru, (char *)NULL);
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
    struct lock_client client = {0};
    struct wl_registry *registry = wl_display_get_registry(display);
    assert(wl_registry_add_listener(registry, &registry_listener, &client) == 0);
    assert(wl_display_roundtrip(display) >= 0);
    assert(wl_display_roundtrip(display) >= 0);
    assert(client.manager != NULL && client.output_count == 0);
    struct notify_client notify = {0};
    notify.registry = wl_display_get_registry(display);
    assert(wl_registry_add_listener(notify.registry, &notify_registry_listener, &notify) == 0);
    assert(wl_display_roundtrip(display) >= 0);
    assert(notify.notifier != NULL);
    notify.notification = hyprland_lock_notifier_v1_get_lock_notification(notify.notifier);
    assert(hyprland_lock_notification_v1_add_listener(notify.notification, &notify_listener, &notify) == 0);
    client.lock = ext_session_lock_manager_v1_lock(client.manager);
    assert(ext_session_lock_v1_add_listener(client.lock, &lock_listener, &client) == 0);
    for (int i = 0; i < 8; ++i) {
        wl_display_roundtrip(display);
    }
    assert(!client.locked && !client.finished);
    assert(notify.locked_count == 0 && notify.unlocked_count == 0);
    char *security = run_ctl(hikaructl, "security");
    assert(strstr(security, "lock=locking") != NULL);
    assert(strstr(security, "contents_exposed=0") != NULL);
    free(security);
    if (client.lock != NULL) {
        ext_session_lock_v1_destroy(client.lock);
        client.lock = NULL;
    }
    if (client.manager != NULL) {
        ext_session_lock_manager_v1_destroy(client.manager);
    }
    if (client.shm != NULL) {
        wl_shm_destroy(client.shm);
    }
    if (client.compositor != NULL) {
        wl_compositor_destroy(client.compositor);
    }
    if (notify.notification != NULL) {
        hyprland_lock_notification_v1_destroy(notify.notification);
        notify.notification = NULL;
    }
    if (notify.notifier != NULL) {
        hyprland_lock_notifier_v1_destroy(notify.notifier);
        notify.notifier = NULL;
    }
    if (notify.registry != NULL) {
        wl_registry_destroy(notify.registry);
        notify.registry = NULL;
    }
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    security = NULL;
    for (int attempt = 0; attempt < 50; ++attempt) {
        free(security);
        security = run_ctl(hikaructl, "security");
        if (strstr(security, "lock=normal") != NULL) {
            break;
        }
        (void)poll(NULL, 0, 10);
    }
    assert(strstr(security, "lock=normal") != NULL);
    assert(strstr(security, "contents_exposed=1") != NULL);
    free(security);
    assert(kill(server, SIGTERM) == 0);
    int server_status;
    assert(waitpid(server, &server_status, 0) == server);
    assert(WIFEXITED(server_status) && WEXITSTATUS(server_status) == 0);
    assert(nftw(directory, remove_test_entry, 32, FTW_DEPTH | FTW_PHYS) == 0);
}

int main(int argc, char **argv) {
    assert(argc == 3);
    if (strcmp(argv[1], "--presentation-client") == 0 || strcmp(argv[1], "--blank-client") == 0) {
        alarm(12);
        _exit(locker_main(true, atoi(argv[2]), strcmp(argv[1], "--presentation-client") == 0));
    }
    alarm(40);
    char directory[] = "/tmp/hikaru-lock-XXXXXX";
    assert(mkdtemp(directory) != NULL);
    assert(setenv("XDG_RUNTIME_DIR", directory, 1) == 0);
    assert(setenv("XDG_CONFIG_HOME", directory, 1) == 0);
    assert(setenv("XDG_CACHE_HOME", directory, 1) == 0);
    assert(setenv("WLR_BACKENDS", "headless", 1) == 0);
    assert(setenv("WLR_RENDERER", "pixman", 1) == 0);
    assert(setenv("WLR_HEADLESS_OUTPUTS", "1", 1) == 0);
    assert(unsetenv("WAYLAND_SOCKET") == 0);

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

    struct wl_display *notify_display = NULL;
    struct notify_client notify;
    connect_notify(&notify, &notify_display);
    wait_notify_counts(notify_display, &notify, 0, 0);

    char *state = run_ctl(argv[2], "state");
    assert(strstr(state, "name=Hikaru") != NULL);
    assert(strstr(state, "lock=normal") != NULL);
    free(state);
    char *security = run_ctl(argv[2], "security");
    assert(strstr(security, "contents_exposed=1") != NULL);
    assert(strstr(security, "capture_advertised=0") != NULL);
    free(security);

    int locker_ready, locker_wait;
    pid_t locker = start_locker(true, &locker_ready, &locker_wait);
    expect_line(locker_ready, "LOCKED");
    security = run_ctl(argv[2], "security");
    assert(strstr(security, "lock=locked") != NULL);
    assert(strstr(security, "contents_exposed=0") != NULL);
    free(security);
    wait_notify_counts(notify_display, &notify, 1, 0);
    {
        struct hyprland_lock_notification_v1 *late =
            hyprland_lock_notifier_v1_get_lock_notification(notify.notifier);
        struct notify_client late_client = {0};
        late_client.notifier = notify.notifier;
        assert(hyprland_lock_notification_v1_add_listener(late, &notify_listener, &late_client) == 0);
        wait_notify_counts(notify_display, &late_client, 1, 0);
        hyprland_lock_notification_v1_destroy(late);
    }
    release_locker(locker_wait);
    int locker_status;
    assert(waitpid(locker, &locker_status, 0) == locker);
    assert(WIFEXITED(locker_status) && WEXITSTATUS(locker_status) == 0);
    security = run_ctl(argv[2], "security");
    assert(strstr(security, "lock=normal") != NULL);
    assert(strstr(security, "contents_exposed=1") != NULL);
    free(security);
    wait_notify_counts(notify_display, &notify, 1, 1);

    locker = start_locker(false, &locker_ready, &locker_wait);
    expect_line(locker_ready, "LOCKED");
    assert(kill(locker, SIGKILL) == 0);
    assert(waitpid(locker, &locker_status, 0) == locker);
    close(locker_wait);
    security = run_ctl(argv[2], "security");
    assert(strstr(security, "lock=locked") != NULL);
    assert(strstr(security, "contents_exposed=0") != NULL);
    free(security);
    wait_notify_counts(notify_display, &notify, 2, 1);

    locker = start_locker(true, &locker_ready, &locker_wait);
    expect_line(locker_ready, "LOCKED");
    security = run_ctl(argv[2], "security");
    assert(strstr(security, "lock=locked") != NULL);
    free(security);
    wait_notify_counts(notify_display, &notify, 2, 1);
    release_locker(locker_wait);
    assert(waitpid(locker, &locker_status, 0) == locker);
    assert(WIFEXITED(locker_status) && WEXITSTATUS(locker_status) == 0);
    security = run_ctl(argv[2], "security");
    assert(strstr(security, "lock=normal") != NULL);
    assert(strstr(security, "contents_exposed=1") != NULL);
    free(security);
    wait_notify_counts(notify_display, &notify, 2, 2);

    disconnect_notify(notify_display, &notify);

    assert(kill(server, SIGTERM) == 0);
    int server_status;
    assert(waitpid(server, &server_status, 0) == server);
    assert(WIFEXITED(server_status) && WEXITSTATUS(server_status) == 0);
    assert(nftw(directory, remove_test_entry, 32, FTW_DEPTH | FTW_PHYS) == 0);
    test_zero_output_stays_locking(argv[1], argv[2]);
    puts("Session lock lock/unlock, fail-closed death, replacement locker, and zero-output locking completed.");
    alarm(0);
    return 0;
}
