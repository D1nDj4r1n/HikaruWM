/* Controlled SHM screen copy. Core decides which client may have one, and
 * nobody may while the lock is not NORMAL (ADR 0030). Not a portal and not a
 * secret capture path. See docs/ARC/INTERN-READING.md.
 */
#include "hikaru_shell.h"

#include <drm_fourcc.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_output.h>
#include <wlr/util/box.h>
#include <wlr/util/transform.h>
#include <wayland-server-protocol.h>
#include "wlr-screencopy-unstable-v1-protocol.h"

struct hikaru_capture_frame {
    struct wl_resource *resource;
    struct hikaru_shell_adapter *adapter;
    struct wlr_output *output;
    struct wlr_box box;
    struct wlr_buffer *buffer;
    struct wl_listener commit;
    struct wl_listener output_destroy;
    bool copied;
    bool finished;
};

static void capture_finish(struct hikaru_capture_frame *frame, bool success, const struct timespec *when) {
    if (frame == NULL || frame->finished || frame->resource == NULL) {
        return;
    }
    frame->finished = true;
    if (!success) {
        zwlr_screencopy_frame_v1_send_failed(frame->resource);
        return;
    }
    struct timespec now;
    if (when == NULL) {
        clock_gettime(CLOCK_MONOTONIC, &now);
        when = &now;
    }
    const time_t seconds = when->tv_sec;
    zwlr_screencopy_frame_v1_send_flags(frame->resource, 0);
    zwlr_screencopy_frame_v1_send_ready(frame->resource,
        sizeof(seconds) > 4 ? (uint32_t)(seconds >> 32) : 0,
        (uint32_t)seconds, (uint32_t)when->tv_nsec);
}

static void capture_teardown(struct hikaru_capture_frame *frame) {
    if (frame == NULL) {
        return;
    }
    if (frame->commit.link.prev != NULL) {
        wl_list_remove(&frame->commit.link);
        wl_list_init(&frame->commit.link);
    }
    if (frame->output_destroy.link.prev != NULL) {
        wl_list_remove(&frame->output_destroy.link);
        wl_list_init(&frame->output_destroy.link);
    }
    if (frame->buffer != NULL) {
        wlr_buffer_unlock(frame->buffer);
        frame->buffer = NULL;
    }
}

/* Asked for every frame, and again before its pixels are copied: the lock or
 * the configuration may have changed since. */
static bool capture_allowed(struct hikaru_shell_adapter *adapter, struct wl_client *client,
        struct wlr_output *output) {
    if (output == NULL || !output->enabled) {
        return false;
    }
    if (hikaru_state_may_capture(adapter->core, hikaru_shell_client_id(adapter, client))) {
        return true;
    }
    if (adapter->core->lock == HIKARU_LOCK_NORMAL) {
        hikaru_shell_log_capture(adapter, client, false);
    }
    return false;
}

static bool copy_buffer(struct hikaru_capture_frame *frame, struct wlr_buffer *source) {
    struct wlr_renderer *renderer;
    void *data = NULL;
    uint32_t format = 0;
    size_t stride = 0;
    bool ok = false;
    if (frame->adapter->outputs == NULL || source == NULL) {
        return false;
    }
    renderer = frame->adapter->outputs->renderer;
    if (renderer == NULL || !wlr_buffer_begin_data_ptr_access(frame->buffer,
            WLR_BUFFER_DATA_PTR_ACCESS_WRITE, &data, &format, &stride)) {
        return false;
    }
    struct wlr_texture *texture = wlr_texture_from_buffer(renderer, source);
    if (texture != NULL) {
        ok = wlr_texture_read_pixels(texture, &(struct wlr_texture_read_pixels_options){
            .data = data,
            .format = format,
            .stride = (uint32_t)stride,
            .src_box = frame->box,
        });
        wlr_texture_destroy(texture);
    }
    wlr_buffer_end_data_ptr_access(frame->buffer);
    return ok;
}

static void handle_output_commit(struct wl_listener *listener, void *data) {
    struct hikaru_capture_frame *frame = wl_container_of(listener, frame, commit);
    struct wlr_output_event_commit *event = data;
    struct wlr_buffer *source;
    bool ok;
    if (frame->finished || frame->buffer == NULL || event == NULL || event->state == NULL ||
        (event->state->committed & WLR_OUTPUT_STATE_BUFFER) == 0) {
        return;
    }
    struct wl_client *client = wl_resource_get_client(frame->resource);
    if (!capture_allowed(frame->adapter, client, frame->output)) {
        capture_finish(frame, false, NULL);
        capture_teardown(frame);
        return;
    }
    source = wlr_buffer_lock(event->state->buffer);
    ok = source != NULL && copy_buffer(frame, source);
    if (source != NULL) {
        wlr_buffer_unlock(source);
    }
    if (ok) {
        hikaru_shell_log_capture(frame->adapter, client, true);
    }
    capture_finish(frame, ok, &event->when);
    capture_teardown(frame);
}

static void handle_output_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_capture_frame *frame = wl_container_of(listener, frame, output_destroy);
    (void)data;
    capture_finish(frame, false, NULL);
    capture_teardown(frame);
    frame->output = NULL;
}

static void frame_destroy(struct wl_client *client, struct wl_resource *resource) {
    (void)client;
    wl_resource_destroy(resource);
}

static void frame_copy(struct wl_client *client, struct wl_resource *resource, struct wl_resource *buffer,
        bool damage) {
    struct hikaru_capture_frame *frame = wl_resource_get_user_data(resource);
    struct wlr_buffer *imported;
    (void)damage;
    if (frame == NULL || frame->finished) {
        return;
    }
    if (frame->copied) {
        wl_resource_post_error(resource, ZWLR_SCREENCOPY_FRAME_V1_ERROR_ALREADY_USED, "frame already copied");
        return;
    }
    frame->copied = true;
    if (!capture_allowed(frame->adapter, client, frame->output)) {
        capture_finish(frame, false, NULL);
        return;
    }
    imported = wlr_buffer_try_from_resource(buffer);
    if (imported == NULL || imported->width != frame->box.width || imported->height != frame->box.height) {
        if (imported != NULL) {
            wlr_buffer_unlock(imported);
        }
        wl_resource_post_error(resource, ZWLR_SCREENCOPY_FRAME_V1_ERROR_INVALID_BUFFER, "invalid capture buffer");
        return;
    }
    frame->buffer = imported;
    wlr_output_schedule_frame(frame->output);
}

static void frame_copy_plain(struct wl_client *client, struct wl_resource *resource, struct wl_resource *buffer) {
    frame_copy(client, resource, buffer, false);
}

static void frame_copy_damage(struct wl_client *client, struct wl_resource *resource, struct wl_resource *buffer) {
    struct hikaru_capture_frame *frame = wl_resource_get_user_data(resource);
    if (frame != NULL && !frame->finished) {
        zwlr_screencopy_frame_v1_send_damage(resource, 0, 0,
            (uint32_t)frame->box.width, (uint32_t)frame->box.height);
    }
    frame_copy(client, resource, buffer, true);
}

static const struct zwlr_screencopy_frame_v1_interface frame_impl = {
    .copy = frame_copy_plain,
    .destroy = frame_destroy,
    .copy_with_damage = frame_copy_damage
};

static void frame_resource_destroy(struct wl_resource *resource) {
    struct hikaru_capture_frame *frame = wl_resource_get_user_data(resource);
    if (frame == NULL) {
        return;
    }
    capture_teardown(frame);
    free(frame);
}

static uint32_t shm_format_for_output(struct wlr_output *output) {
    if (output != NULL && output->render_format == DRM_FORMAT_ARGB8888) {
        return WL_SHM_FORMAT_ARGB8888;
    }
    return WL_SHM_FORMAT_XRGB8888;
}

/* capture_output_region names output logical coordinates (xdg_output's
 * logical size); the copy reads buffer pixels. Undo the transform, scale, and
 * clip to the buffer. */
static bool region_to_buffer(struct wlr_output *output, const struct wlr_box *region, struct wlr_box *box) {
    if (region->width <= 0 || region->height <= 0) {
        return false;
    }
    int logical_width = 0, logical_height = 0;
    wlr_output_effective_resolution(output, &logical_width, &logical_height);
    const struct wlr_box logical = { .width = logical_width, .height = logical_height };
    struct wlr_box clipped;
    if (!wlr_box_intersection(&clipped, &logical, region)) {
        return false;
    }
    struct wlr_box untransformed;
    wlr_box_transform(&untransformed, &clipped, wlr_output_transform_invert(output->transform),
        logical_width, logical_height);
    const double scale = output->scale > 0.0f ? (double)output->scale : 1.0;
    const double left = floor(untransformed.x * scale), top = floor(untransformed.y * scale);
    const double right = ceil((untransformed.x + untransformed.width) * scale);
    const double bottom = ceil((untransformed.y + untransformed.height) * scale);
    const struct wlr_box scaled = {
        .x = (int)left, .y = (int)top, .width = (int)(right - left), .height = (int)(bottom - top)
    };
    const struct wlr_box whole = { .width = output->width, .height = output->height };
    return wlr_box_intersection(box, &whole, &scaled) && box->width > 0 && box->height > 0;
}

static void capture_output(struct wl_client *client, struct wl_resource *manager, uint32_t id,
        int32_t overlay_cursor, struct wl_resource *output_resource, const struct wlr_box *region) {
    struct hikaru_shell_adapter *adapter = wl_resource_get_user_data(manager);
    struct wlr_output *output = wlr_output_from_resource(output_resource);
    struct wl_resource *resource = wl_resource_create(client, &zwlr_screencopy_frame_v1_interface,
        wl_resource_get_version(manager), id);
    struct hikaru_capture_frame *frame;
    struct wlr_box box;
    uint32_t stride;
    (void)overlay_cursor;
    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    frame = calloc(1, sizeof(*frame));
    if (frame == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    frame->resource = resource;
    frame->adapter = adapter;
    frame->output = output;
    wl_list_init(&frame->commit.link);
    wl_list_init(&frame->output_destroy.link);
    wl_resource_set_implementation(resource, &frame_impl, frame, frame_resource_destroy);
    if (!capture_allowed(adapter, client, output) ||
        hikaru_output_binding_from_wlr(adapter->outputs, output) == NULL) {
        capture_finish(frame, false, NULL);
        return;
    }
    box = (struct wlr_box){ .width = output->width, .height = output->height };
    if (region != NULL && !region_to_buffer(output, region, &box)) {
        capture_finish(frame, false, NULL);
        return;
    }
    frame->box = box;
    stride = (uint32_t)box.width * 4;
    zwlr_screencopy_frame_v1_send_buffer(resource, shm_format_for_output(output),
        (uint32_t)box.width, (uint32_t)box.height, stride);
    if (wl_resource_get_version(resource) >= 3) {
        zwlr_screencopy_frame_v1_send_buffer_done(resource);
    }
    frame->commit.notify = handle_output_commit;
    frame->output_destroy.notify = handle_output_destroy;
    wl_signal_add(&output->events.commit, &frame->commit);
    wl_signal_add(&output->events.destroy, &frame->output_destroy);
}

static void manager_capture(struct wl_client *client, struct wl_resource *manager, uint32_t id,
        int32_t overlay_cursor, struct wl_resource *output) {
    capture_output(client, manager, id, overlay_cursor, output, NULL);
}

static void manager_capture_region(struct wl_client *client, struct wl_resource *manager, uint32_t id,
        int32_t overlay_cursor, struct wl_resource *output, int32_t x, int32_t y, int32_t width, int32_t height) {
    const struct wlr_box region = { .x = x, .y = y, .width = width, .height = height };
    capture_output(client, manager, id, overlay_cursor, output, &region);
}

static void manager_destroy(struct wl_client *client, struct wl_resource *manager) {
    (void)client;
    wl_resource_destroy(manager);
}

static const struct zwlr_screencopy_manager_v1_interface manager_impl = {
    .capture_output = manager_capture,
    .capture_output_region = manager_capture_region,
    .destroy = manager_destroy
};

static void manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    struct hikaru_shell_adapter *adapter = data;
    struct wl_resource *resource = wl_resource_create(client, &zwlr_screencopy_manager_v1_interface,
        (int)version, id);
    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(resource, &manager_impl, adapter, NULL);
}

bool hikaru_screencopy_init(struct hikaru_shell_adapter *adapter) {
    if (adapter == NULL || adapter->display == NULL) {
        return false;
    }
    adapter->screencopy = wl_global_create(adapter->display, &zwlr_screencopy_manager_v1_interface, 3,
        adapter, manager_bind);
    return adapter->screencopy != NULL;
}

void hikaru_screencopy_finish(struct hikaru_shell_adapter *adapter) {
    if (adapter == NULL || adapter->screencopy == NULL) {
        return;
    }
    wl_global_destroy(adapter->screencopy);
    adapter->screencopy = NULL;
}
