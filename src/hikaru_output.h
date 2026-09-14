#ifndef HIKARU_OUTPUT_H
#define HIKARU_OUTPUT_H

#include "hikaru_core.h"

#include <wayland-server-core.h>

struct wlr_allocator;
struct wlr_backend;
struct wlr_output;
struct wlr_output_layout;
struct wlr_output_manager_v1;
struct wlr_renderer;
struct wlr_scene;
struct wlr_scene_output;
struct wlr_scene_rect;

struct hikaru_output_adapter {
    hikaru_state *core;
    struct wl_display *display;
    struct wlr_allocator *allocator;
    struct wlr_renderer *renderer;
    struct wlr_output_layout *layout;
    struct wlr_scene *scene;
    struct wlr_output_manager_v1 *output_manager;
    struct wl_list outputs;
    struct wl_listener new_output;
    struct wl_listener backend_destroy;
    struct wl_listener output_apply;
    struct wl_listener output_test;
    struct wl_listener output_manager_destroy;
    struct wl_signal changed;
    bool failed;
};

struct hikaru_output_binding {
    struct hikaru_output_adapter *adapter;
    int output_id;
    struct wlr_output *output;
    struct wlr_scene_output *scene_output;
    struct wlr_scene_rect *background;
    struct wl_list link;
    struct wl_listener frame;
    struct wl_listener commit;
    struct wl_listener present;
    struct wl_listener request_state;
    struct wl_listener destroy;
    uint64_t submitted_frames;
    uint64_t presented_frames;
    uint64_t scanout_frames;
};

bool hikaru_output_adapter_init(struct hikaru_output_adapter *adapter,
    hikaru_state *core, struct wl_display *display, struct wlr_backend *backend,
    struct wlr_allocator *allocator, struct wlr_renderer *renderer);
void hikaru_output_adapter_finish(struct hikaru_output_adapter *adapter);
struct hikaru_output_binding *hikaru_output_binding_from_id(
    struct hikaru_output_adapter *adapter, int output_id);
struct hikaru_output_binding *hikaru_output_binding_from_wlr(
    struct hikaru_output_adapter *adapter, struct wlr_output *output);
bool hikaru_output_reconcile(struct hikaru_output_adapter *adapter,
    const struct hikaru_change_set *changes);

#endif
