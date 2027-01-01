/* Owns the renderer, and replaces one that was lost.
 * See docs/ADR/0033-A-GPU-THAT-IS-RESET.md. */
#include "hikaru_renderer.h"
#include "hikaru_input.h"

#include <stdio.h>
#include <string.h>
#include <wlr/render/allocator.h>
#include <wlr/render/pixman.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_compositor.h>

static void handle_lost(struct wl_listener *listener, void *data);

/* Without the GPU wlroots draws with the processor. On its own it does not
 * choose that for a machine that has a GPU. */
static bool create(struct hikaru_renderer *adapter, bool with_gpu) {
    struct wlr_renderer *renderer = with_gpu ? wlr_renderer_autocreate(adapter->backend) :
        wlr_pixman_renderer_create();
    struct wlr_allocator *allocator = renderer != NULL ?
        wlr_allocator_autocreate(adapter->backend, renderer) : NULL;
    if (allocator == NULL) {
        wlr_renderer_destroy(renderer);
        return false;
    }
    adapter->renderer = renderer;
    adapter->allocator = allocator;
    adapter->lost.notify = handle_lost;
    wl_signal_add(&renderer->events.lost, &adapter->lost);
    return true;
}

static void fail(struct hikaru_renderer *adapter) {
    fprintf(stderr, "Hikaru: nothing can draw any more; terminating session\n");
    adapter->failed = true;
    wl_display_terminate(adapter->display);
}

static void replace(struct hikaru_renderer *adapter) {
    struct hikaru_output_adapter *outputs = adapter->shell->outputs;
    struct wlr_renderer *lost = adapter->renderer;
    struct wlr_allocator *lost_allocator = adapter->allocator;
    /* A GPU that is lost again before it showed anything does not come back. */
    const bool usable = outputs->renderer_changes == 0 || outputs->renderer_frames > 0;
    adapter->is_lost = false;
    wl_list_remove(&adapter->lost.link);
    wl_list_init(&adapter->lost.link);
    if (usable && create(adapter, true)) {
        fprintf(stderr, "Hikaru: the GPU was reset; drawing everything again\n");
    } else if (create(adapter, false)) {
        fprintf(stderr, "Hikaru: the GPU was reset and does not come back; drawing without it, which is slow\n");
    } else {
        fail(adapter);
        return;
    }
    wlr_compositor_set_renderer(adapter->shell->compositor, adapter->renderer);
    if (!hikaru_output_use_renderer(outputs, adapter->allocator, adapter->renderer)) {
        fail(adapter);
    }
    /* With these goes the picture of every window, and of the cursor. */
    wlr_allocator_destroy(lost_allocator);
    wlr_renderer_destroy(lost);
}

static void recover(void *data) {
    struct hikaru_renderer *adapter = data;
    adapter->recovery = NULL;
    if (adapter->is_lost) {
        replace(adapter);
    }
    if (!adapter->failed) {
        hikaru_input_redraw_cursor(adapter->input);
        hikaru_shell_ask_redraw(adapter->shell);
    }
}

/* For an output that is to show a new mode now, and not when the event loop
 * comes around. */
static bool renew(void *data) {
    struct hikaru_renderer *adapter = data;
    if (!adapter->is_lost || adapter->failed) {
        return false;
    }
    replace(adapter);
    return !adapter->failed;
}

/* Comes in the middle of a frame. Whoever draws that still needs the old one. */
static void handle_lost(struct wl_listener *listener, void *data) {
    struct hikaru_renderer *adapter = wl_container_of(listener, adapter, lost);
    (void)data;
    adapter->is_lost = true;
    if (adapter->recovery == NULL && !adapter->failed) {
        adapter->recovery = wl_event_loop_add_idle(wl_display_get_event_loop(adapter->display), recover, adapter);
        if (adapter->recovery == NULL) {
            fail(adapter);
        }
    }
}

bool hikaru_renderer_init(struct hikaru_renderer *adapter, struct wl_display *display,
        struct wlr_backend *backend) {
    memset(adapter, 0, sizeof(*adapter));
    wl_list_init(&adapter->lost.link);
    adapter->display = display;
    adapter->backend = backend;
    return create(adapter, true) && wlr_renderer_init_wl_display(adapter->renderer, display);
}

void hikaru_renderer_follow(struct hikaru_renderer *adapter, struct hikaru_shell_adapter *shell,
        struct hikaru_input_adapter *input) {
    adapter->shell = shell;
    adapter->input = input;
    shell->outputs->renew_renderer = renew;
    shell->outputs->renew_data = adapter;
}

void hikaru_renderer_finish(struct hikaru_renderer *adapter) {
    if (adapter->recovery != NULL) {
        wl_event_source_remove(adapter->recovery);
        adapter->recovery = NULL;
    }
    wl_list_remove(&adapter->lost.link);
    wl_list_init(&adapter->lost.link);
    if (adapter->allocator != NULL) {
        wlr_allocator_destroy(adapter->allocator);
    }
    wlr_renderer_destroy(adapter->renderer);
    adapter->allocator = NULL;
    adapter->renderer = NULL;
}
