#include <assert.h>
#include <drm_fourcc.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wlr/backend/headless.h>
#include <wlr/render/allocator.h>
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>

#include "hikaru_output.h"

struct frame_probe {
    struct wl_listener commit;
    unsigned sampled_frames;
};

static void inspect_frame(struct wl_listener *listener, void *data) {
    struct frame_probe *probe = wl_container_of(listener, probe, commit);
    const struct wlr_output_event_commit *event = data;
    if (!(event->state->committed & WLR_OUTPUT_STATE_BUFFER) ||
        (event->state->committed & (WLR_OUTPUT_STATE_MODE | WLR_OUTPUT_STATE_ENABLED))) {
        return;
    }
    void *pixels;
    uint32_t format;
    size_t stride;
    assert(wlr_buffer_begin_data_ptr_access(event->state->buffer, WLR_BUFFER_DATA_PTR_ACCESS_READ,
        &pixels, &format, &stride));
    assert(format == DRM_FORMAT_XRGB8888 || format == DRM_FORMAT_ARGB8888);
    assert(stride >= (size_t)event->state->buffer->width * 4);
    uint32_t pixel;
    memcpy(&pixel, pixels, sizeof(pixel));
    if (((pixel >> 16) & 0xff) < 20 || ((pixel >> 16) & 0xff) > 30) {
        fprintf(stderr, "pixel=%08x commit-fields=%08x sampled=%u\n",
            pixel, event->state->committed, probe->sampled_frames);
    }
    assert(((pixel >> 16) & 0xff) >= 20 && ((pixel >> 16) & 0xff) <= 30);
    assert(((pixel >> 8) & 0xff) >= 20 && ((pixel >> 8) & 0xff) <= 30);
    assert((pixel & 0xff) >= 20 && (pixel & 0xff) <= 30);
    wlr_buffer_end_data_ptr_access(event->state->buffer);
    probe->sampled_frames += 1;
}

static void dispatch_frames(struct wl_display *display) {
    for (int iteration = 0; iteration < 12; ++iteration) {
        assert(wl_event_loop_dispatch(wl_display_get_event_loop(display), 10) >= 0);
    }
}

int main(void) {
    alarm(10);
    hikaru_state core;
    hikaru_state_init(&core);
    struct wl_display *display = wl_display_create();
    assert(display != NULL);
    struct wlr_backend *backend = wlr_headless_backend_create(wl_display_get_event_loop(display));
    assert(backend != NULL);
    struct wlr_renderer *renderer = wlr_pixman_renderer_create();
    assert(renderer != NULL);
    struct wlr_allocator *allocator = wlr_allocator_autocreate(backend, renderer);
    assert(allocator != NULL);
    struct hikaru_output_adapter adapter;
    assert(hikaru_output_adapter_init(&adapter, &core, display, backend, allocator, renderer));
    assert(wlr_backend_start(backend));
    struct wlr_output *first = wlr_headless_add_output(backend, 800, 600);
    struct wlr_output *second = wlr_headless_add_output(backend, 1024, 768);
    assert(first != NULL && second != NULL);
    assert(core.output_count == 2);
    const int first_id = core.outputs[0].id;
    const int second_id = core.outputs[1].id;
    assert(core.outputs[0].state == HIKARU_OUTPUT_ACTIVE);
    assert(core.outputs[1].state == HIKARU_OUTPUT_ACTIVE);
    assert(first->global != NULL && second->global != NULL);
    struct frame_probe probe = { .commit.notify = inspect_frame };
    wl_signal_add(&first->events.commit, &probe.commit);
    struct wlr_box box;
    wlr_output_layout_get_box(adapter.layout, second, &box);
    assert(box.x == 800 && box.width == 1024);
    dispatch_frames(display);
    struct hikaru_output_binding *binding = hikaru_output_binding_from_id(&adapter, first_id);
    assert(binding != NULL && binding->submitted_frames > 0 && binding->presented_frames > 0);
    assert(probe.sampled_frames > 0);
    const uint64_t idle_submissions = binding->submitted_frames;
    dispatch_frames(display);
    assert(binding->submitted_frames == idle_submissions);

    struct wlr_output_state resize;
    wlr_output_state_init(&resize);
    wlr_output_state_set_custom_mode(&resize, 900, 650, 75000);
    struct wlr_output_event_request_state request = { .output = first, .state = &resize };
    wl_signal_emit_mutable(&first->events.request_state, &request);
    wlr_output_state_finish(&resize);
    assert(core.outputs[0].width == 900 && first->width == 900);
    assert(core.outputs[0].refresh_mhz == 75000 && first->refresh == 75000);
    wlr_output_layout_get_box(adapter.layout, second, &box);
    assert(box.x == 900);

    struct hikaru_output_config config = {
        .width = 901, .height = 653, .refresh_mhz = 75000,
        .scale = 1.25f, .transform = HIKARU_TRANSFORM_90, .enabled = true
    };
    struct hikaru_change_set changes;
    assert(hikaru_state_prepare_output(&core, first_id, &config, &changes));
    assert(hikaru_output_reconcile(&adapter, &changes));
    assert(first->scale == 1.25f && first->transform == WL_OUTPUT_TRANSFORM_90);
    struct hikaru_box geometry;
    assert(hikaru_state_output_geometry(&core, first_id, &geometry));
    wlr_output_layout_get_box(adapter.layout, first, &box);
    assert(geometry.width == box.width && geometry.height == box.height);
    dispatch_frames(display);
    const uint32_t unchanged_sequence = first->commit_seq;
    assert(hikaru_state_prepare_output(&core, first_id, &config, &changes));
    assert(changes.flags == 0 && hikaru_output_reconcile(&adapter, &changes));
    dispatch_frames(display);
    assert(first->commit_seq == unchanged_sequence);
    config.enabled = false;
    config.width += 1;
    const hikaru_state snapshot = core;
    assert(!hikaru_state_prepare_output(&core, first_id, &config, &changes));
    assert(memcmp(&core, &snapshot, sizeof(core)) == 0);
    config.width -= 1;
    assert(hikaru_state_prepare_output(&core, first_id, &config, &changes));
    assert(hikaru_output_reconcile(&adapter, &changes));
    assert(!first->enabled && first->global == NULL);
    wlr_output_layout_get_box(adapter.layout, second, &box);
    assert(box.x == 0);
    config.enabled = true;
    assert(hikaru_state_prepare_output(&core, first_id, &config, &changes));
    assert(hikaru_output_reconcile(&adapter, &changes));
    assert(first->enabled && first->global != NULL);
    {
        const int workspace = core.outputs[0].workspace_index;
        assert(core.outputs[0].powered);
        assert(hikaru_output_set_power(&adapter, first_id, false));
        assert(core.outputs[0].state == HIKARU_OUTPUT_ACTIVE && !core.outputs[0].powered);
        assert(!first->enabled);
        assert(core.outputs[0].workspace_index == workspace);
        assert(hikaru_state_output_geometry(&core, first_id, &geometry));
        wlr_output_layout_get_box(adapter.layout, first, &box);
        assert(box.width > 0 && box.height > 0);
        assert(hikaru_output_set_power(&adapter, first_id, true));
        assert(core.outputs[0].powered && first->enabled);
        assert(core.outputs[0].workspace_index == workspace);
        dispatch_frames(display);
        assert(hikaru_state_set_lock(&core, HIKARU_LOCK_LOCKING, &changes));
        assert(hikaru_state_set_lock(&core, HIKARU_LOCK_LOCKED, &changes));
        hikaru_output_sync_lock(&adapter);
        assert(!adapter.content->node.enabled);
        assert(!core.security.session_contents_exposed);
        assert(hikaru_output_set_power(&adapter, first_id, false));
        assert(hikaru_output_set_power(&adapter, second_id, false));
        assert(core.lock == HIKARU_LOCK_LOCKED && !core.security.session_contents_exposed);
        assert(!adapter.content->node.enabled);
        assert(core.outputs[0].workspace_index == workspace);
        assert(hikaru_output_set_power(&adapter, first_id, true));
        assert(hikaru_output_set_power(&adapter, second_id, true));
        hikaru_output_sync_lock(&adapter);
        dispatch_frames(display);
        assert(core.lock == HIKARU_LOCK_LOCKED && !core.security.session_contents_exposed);
        assert(!adapter.content->node.enabled);
        assert(first->enabled && second->enabled);
    }
    {
        const struct hikaru_output *right = &core.outputs[1];
        struct hikaru_output_config placed = {
            .width = right->width, .height = right->height, .refresh_mhz = right->refresh_mhz,
            .scale = right->scale, .transform = right->transform, .enabled = true,
            .x = 2400, .y = 40, .custom_position = true
        };
        assert(hikaru_state_prepare_output(&core, second_id, &placed, &changes));
        assert(hikaru_output_reconcile(&adapter, &changes));
        wlr_output_layout_get_box(adapter.layout, second, &box);
        assert(box.x == 2400 && box.y == 40);
    }
    wl_list_remove(&probe.commit.link);
    wlr_output_destroy(first);
    assert(core.output_count == 1 && core.outputs[0].id == second_id);
    assert(hikaru_output_binding_from_id(&adapter, first_id) == NULL);
    assert(hikaru_output_binding_from_id(&adapter, second_id)->output == second);
    struct wlr_output *replacement = wlr_headless_add_output(backend, 640, 480);
    assert(replacement != NULL && core.output_count == 2);
    assert(core.outputs[1].id > second_id);
    for (int cycle = 0; cycle < 20; ++cycle) {
        const int removed_id = core.outputs[1].id;
        wlr_output_destroy(replacement);
        assert(hikaru_output_binding_from_id(&adapter, removed_id) == NULL);
        replacement = wlr_headless_add_output(backend, 640, 480);
        assert(replacement != NULL && core.output_count == 2);
        assert(core.outputs[1].id > removed_id && core.outputs[0].id == second_id);
        assert(hikaru_state_is_valid(&core));
    }
    for (int index = core.output_count; index < HIKARU_MAX_OUTPUTS; ++index) {
        assert(wlr_headless_add_output(backend, 80, 60) != NULL);
    }
    struct wlr_output *excess = wlr_headless_add_output(backend, 80, 60);
    assert(excess != NULL && excess->global == NULL);
    assert(core.output_count == HIKARU_MAX_OUTPUTS);
    wlr_output_destroy(excess);
    assert(hikaru_state_is_valid(&core));
    assert(!adapter.failed);
    wlr_backend_destroy(backend);
    assert(core.output_count == 0 && wl_list_empty(&adapter.outputs));
    assert(hikaru_state_is_valid(&core));
    hikaru_output_adapter_finish(&adapter);
    wlr_allocator_destroy(allocator);
    wlr_renderer_destroy(renderer);
    wl_display_destroy(display);
    hikaru_output_adapter_destroy_scene(&adapter);
    alarm(0);
    return 0;
}
