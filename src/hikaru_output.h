#ifndef HIKARU_OUTPUT_H
#define HIKARU_OUTPUT_H

#include "hikaru_core.h"

#include <wayland-server-core.h>

struct wlr_allocator;
struct wlr_backend;
struct wlr_output;
struct wlr_output_layout;
struct wlr_output_manager_v1;
struct wlr_output_power_manager_v1;
struct wlr_renderer;
struct wlr_scene;
struct wlr_scene_output;
struct wlr_scene_rect;
struct wlr_scene_tree;
struct wlr_gamma_control_manager_v1;
struct wlr_color_transform;
struct wlr_session;
struct hikaru_config;

struct hikaru_output_adapter {
    hikaru_state *core;
    const struct hikaru_config *config;
    struct wl_display *display;
    struct wlr_allocator *allocator;
    struct wlr_renderer *renderer;
    struct wlr_output_layout *layout;
    struct wlr_scene *scene;
    struct wlr_scene_tree *content;
    struct wlr_gamma_control_manager_v1 *gamma;
    struct wlr_color_transform *gamma_transform;
    int gamma_transform_temperature;
    struct wlr_output_manager_v1 *output_manager;
    struct wlr_output_power_manager_v1 *power_manager;
    struct wl_listener power_set_mode;
    struct wl_listener power_destroy;
    struct wl_list outputs;
    struct wl_listener new_output;
    struct wl_listener backend_destroy;
    /* The seat, or NULL with a backend that has none (headless, nested). */
    struct wlr_session *session;
    /* How often the seat went or came. */
    unsigned int session_switches;
    struct wl_listener session_active;
    struct wl_listener session_destroy;
    struct wl_listener output_apply;
    struct wl_listener output_test;
    struct wl_listener output_manager_destroy;
    struct wl_signal changed;
    struct wl_signal protected_presented;
    uint64_t protection_generation;
    bool content_locked;
    bool failed;
    /* How often the renderer was lost and replaced, and how many frames the
     * one in use has shown. */
    unsigned int renderer_changes;
    uint64_t renderer_frames;
    /* Replaces a renderer that was lost just now. False when it was not. NULL
     * without a runtime (tests). */
    bool (*renew_renderer)(void *data);
    void *renew_data;
    struct wl_event_source *night_timer;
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
    uint64_t protected_generation;
    uint32_t protected_commit_seq;
    bool protected_pending;
    bool protected_presented;
    bool rendering_protected;
    bool software_cursor_lock;
    /* Frames refused in a row, and the timer that tries the next one. */
    unsigned int refused_frames;
    struct wl_event_source *retry_timer;
};

bool hikaru_output_adapter_init(struct hikaru_output_adapter *adapter,
    hikaru_state *core, struct wl_display *display, struct wlr_backend *backend,
    struct wlr_allocator *allocator, struct wlr_renderer *renderer);
/* Follows the seat, before the backend starts. Another virtual terminal or
 * suspend takes every output away; they return to what they showed. session
 * may be NULL. */
void hikaru_output_follow_session(struct hikaru_output_adapter *adapter, struct wlr_session *session);
/* Draws every output with this from now on. The renderer before it was lost
 * and may be destroyed then. */
bool hikaru_output_use_renderer(struct hikaru_output_adapter *adapter,
    struct wlr_allocator *allocator, struct wlr_renderer *renderer);
void hikaru_output_adapter_finish(struct hikaru_output_adapter *adapter);
/* Call after wl_display_destroy. Globals such as color-management keep a
 * destroy listener in the scene until the display destroys them, and wlroots
 * 0.20.2 does not unlink that listener when the scene goes first. */
void hikaru_output_adapter_destroy_scene(struct hikaru_output_adapter *adapter);
struct hikaru_output_binding *hikaru_output_binding_from_id(
    struct hikaru_output_adapter *adapter, int output_id);
struct hikaru_output_binding *hikaru_output_binding_from_wlr(
    struct hikaru_output_adapter *adapter, struct wlr_output *output);

/* What a monitor says about itself (EDID), copied for read-only inspection.
 * Empty strings and zero sizes mean the backend did not report them. */
#define HIKARU_OUTPUT_HARDWARE_TEXT_LEN 64
struct hikaru_output_hardware {
    char make[HIKARU_OUTPUT_HARDWARE_TEXT_LEN];
    char model[HIKARU_OUTPUT_HARDWARE_TEXT_LEN];
    int physical_width_mm;
    int physical_height_mm;
    bool adaptive_sync_supported;
};
bool hikaru_output_hardware_info(struct hikaru_output_adapter *adapter, int output_id,
    struct hikaru_output_hardware *info);

/* The modes the monitor advertises, in the backend's order. A monitor (or a
 * headless or nested output) without a mode list reports none. */
#define HIKARU_OUTPUT_MAX_MODES 256
struct hikaru_output_mode_info {
    int width;
    int height;
    int refresh_mhz;
    bool preferred;
    bool current;
};
/* Fills up to capacity modes and returns how many the output has in total
 * (which may exceed capacity), or -1 for an unknown output. */
int hikaru_output_mode_list(struct hikaru_output_adapter *adapter, int output_id,
    struct hikaru_output_mode_info *modes, int capacity);
bool hikaru_output_reconcile(struct hikaru_output_adapter *adapter,
    const struct hikaru_change_set *changes);
void hikaru_output_sync_lock(struct hikaru_output_adapter *adapter);
bool hikaru_output_is_protected(const struct hikaru_output_binding *binding);
bool hikaru_output_set_enabled(struct hikaru_output_adapter *adapter, int output_id, bool enabled);
bool hikaru_output_set_power(struct hikaru_output_adapter *adapter, int output_id, bool powered);
void hikaru_output_apply_profiles(struct hikaru_output_adapter *adapter);
/* Arm or remove the single timer that wakes at the next night-light boundary. */
void hikaru_output_arm_night_light(struct hikaru_output_adapter *adapter);

#endif
