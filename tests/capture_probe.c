/* A program that copies the screen, for test_capture.c. A byte on
 * HIKARU_TEST_CONTROL tells it what to do with the first output: f asks for a
 * frame, p for the pixels of that frame, c for both at once. It answers on
 * HIKARU_TEST_ANSWERS: y when it got them, n when it was refused. It ends with
 * HIKARU_TEST_CONTROL. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include "wlr-screencopy-unstable-v1-client-protocol.h"

struct probe {
    struct zwlr_screencopy_frame_v1 *frame;
    struct wl_shm *shm;
    struct wl_output *output;
    struct zwlr_screencopy_manager_v1 *screencopy;
    uint32_t format, width, height, stride;
    bool buffer_done, ready, failed;
};

static void frame_buffer(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t format,
        uint32_t width, uint32_t height, uint32_t stride) {
    struct probe *probe = data;
    (void)frame;
    probe->format = format;
    probe->width = width;
    probe->height = height;
    probe->stride = stride;
}

static void frame_flags(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t flags) {
    (void)data; (void)frame; (void)flags;
}

static void frame_ready(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t hi, uint32_t lo, uint32_t ns) {
    struct probe *probe = data;
    (void)frame; (void)hi; (void)lo; (void)ns;
    probe->ready = true;
}

static void frame_failed(void *data, struct zwlr_screencopy_frame_v1 *frame) {
    struct probe *probe = data;
    (void)frame;
    probe->failed = true;
}

static void frame_damage(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t x, uint32_t y,
        uint32_t width, uint32_t height) {
    (void)data; (void)frame; (void)x; (void)y; (void)width; (void)height;
}

static void frame_dmabuf(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t format,
        uint32_t width, uint32_t height) {
    (void)data; (void)frame; (void)format; (void)width; (void)height;
}

static void frame_buffer_done(void *data, struct zwlr_screencopy_frame_v1 *frame) {
    struct probe *probe = data;
    (void)frame;
    probe->buffer_done = true;
}

static const struct zwlr_screencopy_frame_v1_listener frame_listener = {
    .buffer = frame_buffer, .flags = frame_flags, .ready = frame_ready, .failed = frame_failed,
    .damage = frame_damage, .linux_dmabuf = frame_dmabuf, .buffer_done = frame_buffer_done
};

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
        const char *interface, uint32_t version) {
    struct probe *probe = data;
    (void)version;
    if (strcmp(interface, wl_shm_interface.name) == 0) {
        probe->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, wl_output_interface.name) == 0 && probe->output == NULL) {
        probe->output = wl_registry_bind(registry, name, &wl_output_interface, 1);
    } else if (strcmp(interface, zwlr_screencopy_manager_v1_interface.name) == 0) {
        probe->screencopy = wl_registry_bind(registry, name, &zwlr_screencopy_manager_v1_interface, 3);
    }
}

static void registry_remove(void *data, struct wl_registry *registry, uint32_t name) {
    (void)data; (void)registry; (void)name;
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global, .global_remove = registry_remove
};

static bool ask_frame(struct wl_display *display, struct probe *probe) {
    probe->buffer_done = probe->ready = probe->failed = false;
    probe->frame = zwlr_screencopy_manager_v1_capture_output(probe->screencopy, 0, probe->output);
    assert(zwlr_screencopy_frame_v1_add_listener(probe->frame, &frame_listener, probe) == 0);
    while (!probe->buffer_done && !probe->failed) {
        assert(wl_display_dispatch(display) >= 0);
    }
    return !probe->failed;
}

static bool copy_frame(struct wl_display *display, struct probe *probe) {
    assert(probe->frame != NULL);
    if (!probe->failed) {
        char name[] = "/tmp/hikaru-capture-XXXXXX";
        const int descriptor = mkstemp(name);
        const int32_t size = (int32_t)(probe->stride * probe->height);
        assert(descriptor >= 0 && unlink(name) == 0 && size > 0 && ftruncate(descriptor, size) == 0);
        struct wl_shm_pool *pool = wl_shm_create_pool(probe->shm, descriptor, size);
        struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, (int32_t)probe->width,
            (int32_t)probe->height, (int32_t)probe->stride, probe->format);
        zwlr_screencopy_frame_v1_copy(probe->frame, buffer);
        while (!probe->ready && !probe->failed) {
            assert(wl_display_dispatch(display) >= 0);
        }
        wl_buffer_destroy(buffer);
        wl_shm_pool_destroy(pool);
        close(descriptor);
    }
    zwlr_screencopy_frame_v1_destroy(probe->frame);
    probe->frame = NULL;
    assert(probe->ready != probe->failed);
    return probe->ready;
}

int main(void) {
    alarm(20);
    const int control = atoi(getenv("HIKARU_TEST_CONTROL"));
    const int answers = atoi(getenv("HIKARU_TEST_ANSWERS"));
    struct wl_display *display = wl_display_connect(NULL);
    assert(display != NULL);
    struct probe probe = {0};
    struct wl_registry *registry = wl_display_get_registry(display);
    assert(wl_registry_add_listener(registry, &registry_listener, &probe) == 0);
    assert(wl_display_roundtrip(display) >= 0);
    assert(probe.shm != NULL && probe.output != NULL && probe.screencopy != NULL);
    char byte;
    while (read(control, &byte, 1) == 1) {
        bool done = byte == 'p' || ask_frame(display, &probe);
        if (byte != 'f') {
            done = copy_frame(display, &probe);
        }
        const char answer = done ? 'y' : 'n';
        assert(write(answers, &answer, 1) == 1);
    }
    zwlr_screencopy_manager_v1_destroy(probe.screencopy);
    wl_output_destroy(probe.output);
    wl_shm_destroy(probe.shm);
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    return 0;
}
