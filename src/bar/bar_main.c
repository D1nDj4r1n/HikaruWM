/* hikaru-bar: one layer-shell bar on one output (DP-1, else the output
 * showing 2560x1080, unless told otherwise). It wakes for a Hikaru change
 * (hikaructl subscribe), the minute of the clock, the network every 30 s,
 * and ZFS every 60 s; it draws only when what it shows changed. */
#include "bar.h"
#include "bar_probe.h"
#include "bar_render.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

#define NET_PERIOD_MS 30000
#define ZFS_PERIOD_MS 60000

struct bar;

struct bar_output {
    struct bar *bar;
    struct wl_output *wl;
    uint32_t global;
    char name[64];
    int width;
    int height;
    int scale;
    bool done;
    struct bar_output *next;
};

struct bar_buffer {
    struct wl_buffer *wl;
    void *data;
    size_t size;
    pixman_image_t *image;
    int width;
    int height;
    bool busy;
};

struct bar {
    struct wl_display *display;
    struct wl_registry *registry;
    struct wl_compositor *compositor;
    uint32_t compositor_version;
    struct wl_shm *shm;
    struct zwlr_layer_shell_v1 *layer_shell;
    struct bar_output *outputs;
    struct bar_output *chosen;
    struct wl_surface *surface;
    struct zwlr_layer_surface_v1 *layer;
    int width;
    int scale;
    bool configured;
    struct bar_buffer buffers[2];
    struct bar_fonts fonts;
    struct bar_model model;
    struct bar_model drawn;
    bool drawn_valid;
    const char *want_name;
    int want_width;
    int want_height;
    char socket_path[256];
    int subscribe_fd;
    char line[256];
    size_t line_used;
    bool subscribed;
    struct bar_probe route;
    struct bar_probe zpool;
    long long next_net;
    long long next_zfs;
    long long next_clock;
};

static volatile sig_atomic_t stop_requested;

static void handle_signal(int signal_number) {
    (void)signal_number;
    stop_requested = 1;
}

/* ---- Hikaru's control socket ------------------------------------------- */

static int ipc_connect(const char *path) {
    const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        return -1;
    }
    struct sockaddr_un address = { .sun_family = AF_UNIX };
    if (strlen(path) >= sizeof(address.sun_path)) {
        close(fd);
        return -1;
    }
    memcpy(address.sun_path, path, strlen(path) + 1);
    if (connect(fd, (struct sockaddr *)&address, sizeof(address)) != 0) {
        close(fd);
        return -1;
    }
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    return fd;
}

static bool ipc_send(int fd, const char *command) {
    const size_t length = strlen(command);
    size_t sent = 0;
    while (sent < length) {
        const ssize_t bytes = send(fd, command + sent, length - sent, 0);
        if (bytes < 0 && errno == EINTR) {
            continue;
        }
        if (bytes <= 0) {
            return false;
        }
        sent += (size_t)bytes;
    }
    return shutdown(fd, SHUT_WR) == 0;
}

/* One request; the reply up to EOF, or NULL. A local socket answers at
 * once; one second is the bound for a stuck compositor. */
static char *ipc_request(const char *path, const char *command) {
    const int fd = ipc_connect(path);
    if (fd < 0) {
        return NULL;
    }
    if (!ipc_send(fd, command)) {
        close(fd);
        return NULL;
    }
    size_t capacity = 16384;
    size_t used = 0;
    char *reply = malloc(capacity);
    const long long deadline = bar_now_ms() + 1000;
    while (reply != NULL) {
        const long long left = deadline - bar_now_ms();
        struct pollfd entry = { .fd = fd, .events = POLLIN };
        if (left <= 0 || poll(&entry, 1, (int)left) <= 0) {
            if (left > 0 && errno == EINTR) {
                continue;
            }
            free(reply);
            reply = NULL;
            break;
        }
        if (used + 1 >= capacity) {
            if (capacity >= 1024 * 1024) {
                free(reply);
                reply = NULL;
                break;
            }
            char *grown = realloc(reply, capacity * 2);
            if (grown == NULL) {
                free(reply);
                reply = NULL;
                break;
            }
            reply = grown;
            capacity *= 2;
        }
        const ssize_t bytes = recv(fd, reply + used, capacity - 1 - used, 0);
        if (bytes < 0 && errno == EINTR) {
            continue;
        }
        if (bytes < 0) {
            free(reply);
            reply = NULL;
            break;
        }
        if (bytes == 0) {
            reply[used] = '\0';
            break;
        }
        used += (size_t)bytes;
    }
    close(fd);
    return reply;
}

static bool refresh_hikaru(struct bar *bar) {
    static const char *commands[] = { "state", "focus", "outputs", "workspaces", "sheets", "views" };
    char *replies[6] = { 0 };
    bool ok = true;
    for (size_t index = 0; index < 6 && ok; ++index) {
        replies[index] = ipc_request(bar->socket_path, commands[index]);
        ok = replies[index] != NULL;
    }
    if (ok) {
        bar_model_from_ipc(&bar->model, replies[0], replies[1], replies[2], replies[3], replies[4], replies[5]);
    }
    for (size_t index = 0; index < 6; ++index) {
        free(replies[index]);
    }
    return ok;
}

static bool subscribe(struct bar *bar) {
    bar->subscribe_fd = ipc_connect(bar->socket_path);
    if (bar->subscribe_fd < 0 || !ipc_send(bar->subscribe_fd, "subscribe")) {
        return false;
    }
    fcntl(bar->subscribe_fd, F_SETFL, fcntl(bar->subscribe_fd, F_GETFL) | O_NONBLOCK);
    return true;
}

/* False when Hikaru closed the stream: the session is over. Several
 * pending lines are one refresh. */
static bool read_subscription(struct bar *bar) {
    bool changed = false;
    for (;;) {
        char byte;
        const ssize_t bytes = recv(bar->subscribe_fd, &byte, 1, 0);
        if (bytes < 0 && errno == EINTR) {
            continue;
        }
        if (bytes < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            if (changed) {
                refresh_hikaru(bar);
            }
            return true;
        }
        if (bytes <= 0) {
            return false;
        }
        if (byte != '\n') {
            if (bar->line_used + 1 < sizeof(bar->line)) {
                bar->line[bar->line_used++] = byte;
            }
            continue;
        }
        bar->line[bar->line_used] = '\0';
        bar->line_used = 0;
        if (!bar->subscribed) {
            if (strncmp(bar->line, "OK", 2) != 0) {
                fprintf(stderr, "hikaru-bar: subscribe refused: %s\n", bar->line);
                return false;
            }
            bar->subscribed = true;
        }
        /* The first state after OK, then one per change. */
        changed = true;
    }
}

/* ---- clock, network, ZFS ---------------------------------------------- */

static void update_clock(struct bar *bar) {
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    struct tm local;
    const time_t seconds = now.tv_sec;
    localtime_r(&seconds, &local);
    strftime(bar->model.time, sizeof(bar->model.time), "%H:%M", &local);
    strftime(bar->model.date, sizeof(bar->model.date), "%a %d.%m", &local);
    const long long into_minute = (long long)local.tm_sec * 1000 + now.tv_nsec / 1000000;
    bar->next_clock = bar_now_ms() + 60000 - into_minute + 50;
}

static void apply_route(struct bar *bar, const char *iface) {
    bar_link_of(iface, &bar->model.link, bar->model.address, sizeof(bar->model.address));
}

static void start_net(struct bar *bar, long long now) {
    char iface[64];
    if (bar_default_interface_direct(iface, sizeof(iface))) {
        apply_route(bar, iface);
    } else {
        char *argv[] = { "route", "-n", "get", "default", NULL };
        if (!bar_probe_start(&bar->route, argv, now)) {
            apply_route(bar, "");
        }
    }
    bar->next_net = now + NET_PERIOD_MS;
}

static void start_zfs(struct bar *bar, long long now) {
    char *argv[] = { "zpool", "list", "-H", "-o", "name,health,capacity", NULL };
    if (!bar_probe_start(&bar->zpool, argv, now) && bar->zpool.pid <= 0) {
        bar->model.zfs = BAR_ZFS_NONE;
    }
    bar->next_zfs = now + ZFS_PERIOD_MS;
}

static void finish_probes(struct bar *bar, long long now) {
    if (bar->route.pid > 0 && bar_probe_read(&bar->route, now)) {
        char iface[64];
        bar_route_get_interface(bar->route.output, iface, sizeof(iface));
        apply_route(bar, iface);
    }
    if (bar->zpool.pid > 0 && bar_probe_read(&bar->zpool, now)) {
        bar_model_zfs(&bar->model, bar->zpool.output);
    }
}

/* ---- buffers and drawing ---------------------------------------------- */

static void buffer_release(void *data, struct wl_buffer *wl_buffer) {
    struct bar_buffer *buffer = data;
    (void)wl_buffer;
    buffer->busy = false;
}

static const struct wl_buffer_listener buffer_listener = { .release = buffer_release };

static void buffer_free(struct bar_buffer *buffer) {
    if (buffer->image != NULL) pixman_image_unref(buffer->image);
    if (buffer->wl != NULL) wl_buffer_destroy(buffer->wl);
    if (buffer->data != NULL) munmap(buffer->data, buffer->size);
    *buffer = (struct bar_buffer){0};
}

static bool buffer_create(struct bar *bar, struct bar_buffer *buffer, int width, int height) {
    static unsigned counter;
    char name[64];
    const int stride = width * 4;
    const size_t size = (size_t)stride * (size_t)height;
    int fd = -1;
    for (int attempt = 0; attempt < 16 && fd < 0; ++attempt) {
        snprintf(name, sizeof(name), "/hikaru-bar-%ld-%u", (long)getpid(), counter++);
        fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
    }
    if (fd < 0) {
        return false;
    }
    shm_unlink(name);
    if (ftruncate(fd, (off_t)size) != 0) {
        close(fd);
        return false;
    }
    void *data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED) {
        close(fd);
        return false;
    }
    struct wl_shm_pool *pool = wl_shm_create_pool(bar->shm, fd, (int32_t)size);
    struct wl_buffer *wl = wl_shm_pool_create_buffer(pool, 0, width, height, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    *buffer = (struct bar_buffer){
        .wl = wl, .data = data, .size = size, .width = width, .height = height,
        .image = pixman_image_create_bits(PIXMAN_a8r8g8b8, width, height, data, stride)
    };
    wl_buffer_add_listener(wl, &buffer_listener, buffer);
    return buffer->image != NULL;
}

static void draw(struct bar *bar) {
    if (!bar->configured || bar->surface == NULL || bar->width <= 0) {
        return;
    }
    if (bar->drawn_valid && memcmp(&bar->drawn, &bar->model, sizeof(bar->model)) == 0) {
        return;
    }
    const int width = bar->width * bar->scale;
    const int height = BAR_SURFACE_HEIGHT * bar->scale;
    struct bar_buffer *buffer = NULL;
    for (size_t index = 0; index < 2 && buffer == NULL; ++index) {
        if (!bar->buffers[index].busy) {
            buffer = &bar->buffers[index];
        }
    }
    if (buffer == NULL) {
        return; /* both on screen; the release brings us back */
    }
    if (buffer->wl == NULL || buffer->width != width || buffer->height != height) {
        buffer_free(buffer);
        if (!buffer_create(bar, buffer, width, height)) {
            return;
        }
    }
    if (bar->fonts.scale != bar->scale) {
        bar_fonts_free(&bar->fonts);
        if (!bar_fonts_load(&bar->fonts, bar->scale)) {
            fprintf(stderr, "hikaru-bar: no usable font, text is left out\n");
        }
    }
    bar_render(buffer->image, &bar->model, &bar->fonts);
    wl_surface_set_buffer_scale(bar->surface, bar->scale);
    wl_surface_attach(bar->surface, buffer->wl, 0, 0);
    wl_surface_damage_buffer(bar->surface, 0, 0, width, height);
    wl_surface_commit(bar->surface);
    buffer->busy = true;
    bar->drawn = bar->model;
    bar->drawn_valid = true;
}

/* ---- the layer surface ------------------------------------------------- */

static void layer_configure(void *data, struct zwlr_layer_surface_v1 *layer, uint32_t serial,
        uint32_t width, uint32_t height) {
    struct bar *bar = data;
    (void)height;
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    if ((int)width != bar->width) {
        bar->drawn_valid = false;
    }
    bar->width = (int)width;
    bar->configured = true;
    draw(bar);
}

static void destroy_surface(struct bar *bar);

static void layer_closed(void *data, struct zwlr_layer_surface_v1 *layer) {
    struct bar *bar = data;
    (void)layer;
    destroy_surface(bar);
    bar->chosen = NULL;
}

static const struct zwlr_layer_surface_v1_listener layer_listener = {
    .configure = layer_configure, .closed = layer_closed
};

static void destroy_surface(struct bar *bar) {
    if (bar->layer != NULL) {
        zwlr_layer_surface_v1_destroy(bar->layer);
        bar->layer = NULL;
    }
    if (bar->surface != NULL) {
        wl_surface_destroy(bar->surface);
        bar->surface = NULL;
    }
    for (size_t index = 0; index < 2; ++index) {
        buffer_free(&bar->buffers[index]);
    }
    bar->configured = false;
    bar->drawn_valid = false;
}

static void create_surface(struct bar *bar) {
    bar->surface = wl_compositor_create_surface(bar->compositor);
    bar->layer = zwlr_layer_shell_v1_get_layer_surface(bar->layer_shell, bar->surface, bar->chosen->wl,
        ZWLR_LAYER_SHELL_V1_LAYER_TOP, "hikaru-bar");
    zwlr_layer_surface_v1_add_listener(bar->layer, &layer_listener, bar);
    zwlr_layer_surface_v1_set_anchor(bar->layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
        ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_size(bar->layer, 0, BAR_SURFACE_HEIGHT);
    zwlr_layer_surface_v1_set_exclusive_zone(bar->layer, BAR_SURFACE_HEIGHT);
    /* No buttons: the pointer passes through to what is below. */
    struct wl_region *empty = wl_compositor_create_region(bar->compositor);
    wl_surface_set_input_region(bar->surface, empty);
    wl_region_destroy(empty);
    bar->scale = bar->chosen->scale > 0 ? bar->chosen->scale : 1;
    wl_surface_commit(bar->surface);
}

/* DP-1 (or --output), else the output showing 2560x1080 (or --size). */
static void choose_output(struct bar *bar) {
    struct bar_output *named = NULL;
    struct bar_output *sized = NULL;
    for (struct bar_output *output = bar->outputs; output != NULL; output = output->next) {
        if (!output->done) {
            continue;
        }
        if (named == NULL && bar->want_name != NULL && strcmp(output->name, bar->want_name) == 0) {
            named = output;
        }
        if (sized == NULL && output->width == bar->want_width && output->height == bar->want_height) {
            sized = output;
        }
    }
    struct bar_output *pick = named != NULL ? named : sized;
    if (pick == bar->chosen && (pick == NULL || bar->surface != NULL)) {
        if (pick != NULL && pick->scale != bar->scale) {
            bar->scale = pick->scale;
            bar->drawn_valid = false;
            draw(bar);
        }
        return;
    }
    destroy_surface(bar);
    bar->chosen = pick;
    if (pick != NULL && bar->layer_shell != NULL && bar->compositor != NULL && bar->shm != NULL) {
        fprintf(stderr, "hikaru-bar: on %s (%dx%d)\n", pick->name, pick->width, pick->height);
        create_surface(bar);
    }
}

static void output_geometry(void *data, struct wl_output *wl, int32_t x, int32_t y, int32_t pw, int32_t ph,
        int32_t subpixel, const char *make, const char *model, int32_t transform) {
    (void)data; (void)wl; (void)x; (void)y; (void)pw; (void)ph; (void)subpixel; (void)make; (void)model;
    (void)transform;
}

static void output_mode(void *data, struct wl_output *wl, uint32_t flags, int32_t width, int32_t height,
        int32_t refresh) {
    struct bar_output *output = data;
    (void)wl;
    (void)refresh;
    if (flags & WL_OUTPUT_MODE_CURRENT) {
        output->width = width;
        output->height = height;
    }
}

static void output_done(void *data, struct wl_output *wl) {
    struct bar_output *output = data;
    (void)wl;
    output->done = true;
    choose_output(output->bar);
}

static void output_scale(void *data, struct wl_output *wl, int32_t factor) {
    struct bar_output *output = data;
    (void)wl;
    output->scale = factor;
}

static void output_name(void *data, struct wl_output *wl, const char *name) {
    struct bar_output *output = data;
    (void)wl;
    snprintf(output->name, sizeof(output->name), "%s", name);
}

static void output_description(void *data, struct wl_output *wl, const char *description) {
    (void)data;
    (void)wl;
    (void)description;
}

static const struct wl_output_listener output_listener = {
    .geometry = output_geometry, .mode = output_mode, .done = output_done, .scale = output_scale,
    .name = output_name, .description = output_description
};

static void registry_global(void *data, struct wl_registry *registry, uint32_t name, const char *interface,
        uint32_t version) {
    struct bar *bar = data;
    if (strcmp(interface, wl_compositor_interface.name) == 0 && version >= 4) {
        bar->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
        bar->compositor_version = 4;
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        bar->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0) {
        bar->layer_shell = wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface,
            version < 4 ? version : 4);
    } else if (strcmp(interface, wl_output_interface.name) == 0 && version >= 2) {
        struct bar_output *output = calloc(1, sizeof(*output));
        if (output == NULL) {
            return;
        }
        output->bar = bar;
        output->global = name;
        output->scale = 1;
        output->wl = wl_registry_bind(registry, name, &wl_output_interface, version < 4 ? version : 4);
        wl_output_add_listener(output->wl, &output_listener, output);
        output->next = bar->outputs;
        bar->outputs = output;
    }
}

static void registry_remove(void *data, struct wl_registry *registry, uint32_t name) {
    struct bar *bar = data;
    (void)registry;
    for (struct bar_output **link = &bar->outputs; *link != NULL; link = &(*link)->next) {
        struct bar_output *output = *link;
        if (output->global != name) {
            continue;
        }
        *link = output->next;
        if (bar->chosen == output) {
            destroy_surface(bar);
            bar->chosen = NULL;
        }
        if (wl_output_get_version(output->wl) >= 3) {
            wl_output_release(output->wl);
        } else {
            wl_output_destroy(output->wl);
        }
        free(output);
        choose_output(bar);
        return;
    }
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global, .global_remove = registry_remove
};

/* ---- without Wayland: a picture of the bar, for tests and previews ---- */

static void demo_model(struct bar_model *model) {
    static const char *names[] = { "default", "development", "research", "communication" };
    memset(model, 0, sizeof(*model));
    model->workspace_count = 4;
    for (int index = 0; index < 4; ++index) {
        snprintf(model->workspaces[index].name, BAR_NAME_LEN, "%s", names[index]);
    }
    model->workspaces[0].windows = 3;
    model->workspaces[0].shown = true;
    model->workspaces[1].windows = 1;
    model->workspaces[1].shown = true;
    model->workspaces[2].windows = 2;
    model->sheet_count = 6;
    model->focused_sheet = 0;
    model->sheet_used[0] = model->sheet_used[2] = true;
    model->scratch_hidden = 1;
    snprintf(model->mode, sizeof(model->mode), "normal");
    model->has_window = true;
    snprintf(model->title, sizeof(model->title), "nvim ~/notes/hikaru.md");
    snprintf(model->app, sizeof(model->app), "foot");
    model->link = BAR_LINK_WIFI;
    snprintf(model->address, sizeof(model->address), "192.168.1.42");
    model->zfs = BAR_ZFS_ONLINE;
    model->zfs_capacity = 42;
    snprintf(model->time, sizeof(model->time), "21:37");
    snprintf(model->date, sizeof(model->date), "Sun 04.10");
}

/* PAM (P7, RGB_ALPHA), unpremultiplied. */
static bool write_pam(const char *path, pixman_image_t *image) {
    const int width = pixman_image_get_width(image);
    const int height = pixman_image_get_height(image);
    const uint32_t *pixels = pixman_image_get_data(image);
    const int stride = pixman_image_get_stride(image) / 4;
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    fprintf(file, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", width, height);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const uint32_t p = pixels[y * stride + x];
            const unsigned a = p >> 24;
            unsigned char rgba[4] = { 0, 0, 0, (unsigned char)a };
            if (a > 0) {
                rgba[0] = (unsigned char)((((p >> 16) & 0xff) * 255 + a / 2) / a);
                rgba[1] = (unsigned char)((((p >> 8) & 0xff) * 255 + a / 2) / a);
                rgba[2] = (unsigned char)(((p & 0xff) * 255 + a / 2) / a);
            }
            fwrite(rgba, 1, 4, file);
        }
    }
    return fclose(file) == 0;
}

static int snapshot(struct bar *bar, const char *path, int width, int scale, bool demo) {
    if (demo) {
        demo_model(&bar->model);
    } else {
        if (!refresh_hikaru(bar)) {
            fprintf(stderr, "hikaru-bar: cannot ask Hikaru at %s\n", bar->socket_path);
            return 1;
        }
        update_clock(bar);
        const long long now = bar_now_ms();
        start_net(bar, now);
        start_zfs(bar, now);
        while (bar->route.pid > 0 || bar->zpool.pid > 0) {
            struct pollfd entries[2];
            nfds_t count = 0;
            if (bar->route.pid > 0) entries[count++] = (struct pollfd){ .fd = bar->route.fd, .events = POLLIN };
            if (bar->zpool.pid > 0) entries[count++] = (struct pollfd){ .fd = bar->zpool.fd, .events = POLLIN };
            poll(entries, count, 200);
            finish_probes(bar, bar_now_ms());
        }
    }
    if (!bar_fonts_load(&bar->fonts, scale)) {
        fprintf(stderr, "hikaru-bar: no usable font\n");
        return 1;
    }
    pixman_image_t *image = pixman_image_create_bits(PIXMAN_a8r8g8b8, width * scale,
        BAR_SURFACE_HEIGHT * scale, NULL, 0);
    if (image == NULL) {
        return 1;
    }
    bar_render(image, &bar->model, &bar->fonts);
    const bool written = write_pam(path, image);
    pixman_image_unref(image);
    bar_fonts_free(&bar->fonts);
    return written ? 0 : 1;
}

/* ---- main -------------------------------------------------------------- */

static int usage(FILE *stream) {
    fputs("Usage: hikaru-bar [--output NAME] [--size WxH]\n"
          "       hikaru-bar --snapshot FILE [--width W] [--scale N] [--demo]\n"
          "\n"
          "A bar on one output: NAME (default DP-1, or HIKARU_BAR_OUTPUT), else\n"
          "the output whose mode is WxH (default 2560x1080, or HIKARU_BAR_SIZE). Workspaces, sheets, scratchpad and mode on\n"
          "the left; the focused window in the centre; network, ZFS and clock on\n"
          "the right. It reads Hikaru through its control socket and changes\n"
          "nothing. --snapshot draws one frame into a PAM file (--demo: sample\n"
          "data) without Wayland.\n", stream);
    return stream == stdout ? 0 : 2;
}

int main(int argc, char **argv) {
    struct bar bar = {
        .want_name = "DP-1", .want_width = 2560, .want_height = 1080, .subscribe_fd = -1, .scale = 1
    };
    const char *snapshot_path = NULL;
    int snapshot_width = 2560;
    int snapshot_scale = 1;
    bool demo = false;
    /* Defaults from the environment, so an autostart script can set them
     * and still run hikaru-autostart. */
    const char *env_output = getenv("HIKARU_BAR_OUTPUT");
    if (env_output != NULL && env_output[0] != '\0') {
        bar.want_name = env_output;
    }
    const char *env_size = getenv("HIKARU_BAR_SIZE");
    if (env_size != NULL && sscanf(env_size, "%dx%d", &bar.want_width, &bar.want_height) != 2) {
        bar.want_width = 2560;
        bar.want_height = 1080;
    }
    for (int index = 1; index < argc; ++index) {
        const char *arg = argv[index];
        const char *value = index + 1 < argc ? argv[index + 1] : NULL;
        if (strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0) {
            return usage(stdout);
        } else if (strcmp(arg, "--version") == 0) {
            puts("hikaru-bar " HIKARU_VERSION);
            return 0;
        } else if (strcmp(arg, "--output") == 0 && value != NULL) {
            bar.want_name = value;
            index += 1;
        } else if (strcmp(arg, "--size") == 0 && value != NULL &&
                sscanf(value, "%dx%d", &bar.want_width, &bar.want_height) == 2) {
            index += 1;
        } else if (strcmp(arg, "--snapshot") == 0 && value != NULL) {
            snapshot_path = value;
            index += 1;
        } else if (strcmp(arg, "--width") == 0 && value != NULL && sscanf(value, "%d", &snapshot_width) == 1 &&
                snapshot_width >= 320 && snapshot_width <= 16384) {
            index += 1;
        } else if (strcmp(arg, "--scale") == 0 && value != NULL && sscanf(value, "%d", &snapshot_scale) == 1 &&
                snapshot_scale >= 1 && snapshot_scale <= 4) {
            index += 1;
        } else if (strcmp(arg, "--demo") == 0) {
            demo = true;
        } else {
            return usage(stderr);
        }
    }
    bar_probe_init(&bar.route);
    bar_probe_init(&bar.zpool);
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    const char *display = getenv("WAYLAND_DISPLAY");
    if (!demo && (runtime == NULL || display == NULL ||
            snprintf(bar.socket_path, sizeof(bar.socket_path), "%s/hikaru-%s.sock", runtime, display) >=
            (int)sizeof(bar.socket_path))) {
        fprintf(stderr, "hikaru-bar: XDG_RUNTIME_DIR and WAYLAND_DISPLAY name Hikaru's socket\n");
        return 1;
    }
    signal(SIGPIPE, SIG_IGN);
    fcft_init(FCFT_LOG_COLORIZE_NEVER, false, FCFT_LOG_CLASS_ERROR);
    if (snapshot_path != NULL) {
        const int status = snapshot(&bar, snapshot_path, snapshot_width, snapshot_scale, demo);
        fcft_fini();
        return status;
    }

    struct sigaction action = { .sa_handler = handle_signal };
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);
    if (!subscribe(&bar)) {
        fprintf(stderr, "hikaru-bar: cannot subscribe at %s\n", bar.socket_path);
        fcft_fini();
        return 1;
    }
    bar.display = wl_display_connect(NULL);
    if (bar.display == NULL) {
        fprintf(stderr, "hikaru-bar: cannot connect to Wayland\n");
        fcft_fini();
        return 1;
    }
    if (!bar_fonts_load(&bar.fonts, 1)) {
        fprintf(stderr, "hikaru-bar: no usable font, text is left out (install JetBrains Mono or DejaVu Sans Mono)\n");
    }
    bar.registry = wl_display_get_registry(bar.display);
    wl_registry_add_listener(bar.registry, &registry_listener, &bar);
    wl_display_roundtrip(bar.display);
    if (bar.compositor == NULL || bar.shm == NULL || bar.layer_shell == NULL) {
        fprintf(stderr, "hikaru-bar: the compositor lacks wl_compositor 4, wl_shm, or layer shell\n");
        return 1;
    }
    wl_display_roundtrip(bar.display);
    choose_output(&bar);
    if (bar.chosen == NULL) {
        fprintf(stderr, "hikaru-bar: no %s and no %dx%d output yet; waiting for one\n",
            bar.want_name, bar.want_width, bar.want_height);
    }
    update_clock(&bar);
    const long long start = bar_now_ms();
    start_net(&bar, start);
    start_zfs(&bar, start);

    int status = 0;
    while (!stop_requested) {
        while (wl_display_prepare_read(bar.display) != 0) {
            if (wl_display_dispatch_pending(bar.display) < 0) {
                stop_requested = 1;
                status = 1;
                break;
            }
        }
        if (stop_requested) {
            break;
        }
        wl_display_flush(bar.display);
        struct pollfd entries[4];
        nfds_t count = 0;
        entries[count++] = (struct pollfd){ .fd = wl_display_get_fd(bar.display), .events = POLLIN };
        entries[count++] = (struct pollfd){ .fd = bar.subscribe_fd, .events = POLLIN };
        if (bar.route.pid > 0) entries[count++] = (struct pollfd){ .fd = bar.route.fd, .events = POLLIN };
        if (bar.zpool.pid > 0) entries[count++] = (struct pollfd){ .fd = bar.zpool.fd, .events = POLLIN };
        long long now = bar_now_ms();
        long long wake = bar.next_clock;
        if (bar.next_net < wake) wake = bar.next_net;
        if (bar.next_zfs < wake) wake = bar.next_zfs;
        if (bar.route.pid > 0 && bar.route.deadline_ms < wake) wake = bar.route.deadline_ms;
        if (bar.zpool.pid > 0 && bar.zpool.deadline_ms < wake) wake = bar.zpool.deadline_ms;
        const long long timeout = wake > now ? wake - now : 0;
        const int ready = poll(entries, count, timeout > 600000 ? 600000 : (int)timeout);
        if (ready < 0 && errno != EINTR) {
            wl_display_cancel_read(bar.display);
            status = 1;
            break;
        }
        if (ready > 0 && (entries[0].revents & POLLIN)) {
            if (wl_display_read_events(bar.display) < 0) {
                status = 1;
                break;
            }
        } else {
            wl_display_cancel_read(bar.display);
        }
        if (wl_display_dispatch_pending(bar.display) < 0) {
            status = 1;
            break;
        }
        if (ready > 0 && (entries[1].revents & (POLLIN | POLLHUP | POLLERR))) {
            if (!read_subscription(&bar)) {
                break; /* Hikaru is gone */
            }
        }
        now = bar_now_ms();
        finish_probes(&bar, now);
        if (now >= bar.next_clock) update_clock(&bar);
        if (now >= bar.next_net) start_net(&bar, now);
        if (now >= bar.next_zfs) start_zfs(&bar, now);
        draw(&bar);
    }
    bar_probe_stop(&bar.route);
    bar_probe_stop(&bar.zpool);
    destroy_surface(&bar);
    while (bar.outputs != NULL) {
        struct bar_output *next = bar.outputs->next;
        wl_output_destroy(bar.outputs->wl);
        free(bar.outputs);
        bar.outputs = next;
    }
    if (bar.layer_shell != NULL) zwlr_layer_shell_v1_destroy(bar.layer_shell);
    if (bar.shm != NULL) wl_shm_destroy(bar.shm);
    if (bar.compositor != NULL) wl_compositor_destroy(bar.compositor);
    wl_registry_destroy(bar.registry);
    wl_display_disconnect(bar.display);
    bar_fonts_free(&bar.fonts);
    fcft_fini();
    if (bar.subscribe_fd >= 0) {
        close(bar.subscribe_fd);
    }
    return status;
}
