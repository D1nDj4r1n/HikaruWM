/* Realises Core output state on wlroots: hotplug, modes, power, frames.
 * Does not decide policy. Reading order: docs/ARC/INTERN-READING.md section 4.
 */
#include "hikaru_output.h"
#include "hikaru_config.h"

#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wlr/backend.h>
#include <wlr/backend/session.h>
#include <wlr/render/color.h>
#include <wlr/render/swapchain.h>
#include <wlr/types/wlr_gamma_control_v1.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_output_management_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_presentation_time.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_xdg_output_v1.h>
#include <wlr/types/wlr_output_power_management_v1.h>

static const enum wl_output_transform transforms[] = {
    [HIKARU_TRANSFORM_NORMAL] = WL_OUTPUT_TRANSFORM_NORMAL,
    [HIKARU_TRANSFORM_90] = WL_OUTPUT_TRANSFORM_90,
    [HIKARU_TRANSFORM_180] = WL_OUTPUT_TRANSFORM_180,
    [HIKARU_TRANSFORM_270] = WL_OUTPUT_TRANSFORM_270,
    [HIKARU_TRANSFORM_FLIPPED] = WL_OUTPUT_TRANSFORM_FLIPPED,
    [HIKARU_TRANSFORM_FLIPPED_90] = WL_OUTPUT_TRANSFORM_FLIPPED_90,
    [HIKARU_TRANSFORM_FLIPPED_180] = WL_OUTPUT_TRANSFORM_FLIPPED_180,
    [HIKARU_TRANSFORM_FLIPPED_270] = WL_OUTPUT_TRANSFORM_FLIPPED_270
};

struct hikaru_output_binding *hikaru_output_binding_from_id(
        struct hikaru_output_adapter *adapter, int output_id) {
    struct hikaru_output_binding *binding;
    wl_list_for_each(binding, &adapter->outputs, link) {
        if (binding->output_id == output_id) {
            return binding;
        }
    }
    return NULL;
}

static void copy_hardware_text(char *destination, size_t size, const char *source) {
    snprintf(destination, size, "%s", source != NULL ? source : "");
}

bool hikaru_output_hardware_info(struct hikaru_output_adapter *adapter, int output_id,
        struct hikaru_output_hardware *info) {
    if (adapter == NULL || info == NULL) {
        return false;
    }
    const struct hikaru_output_binding *binding = hikaru_output_binding_from_id(adapter, output_id);
    if (binding == NULL || binding->output == NULL) {
        return false;
    }
    const struct wlr_output *output = binding->output;
    *info = (struct hikaru_output_hardware){
        .physical_width_mm = output->phys_width > 0 ? output->phys_width : 0,
        .physical_height_mm = output->phys_height > 0 ? output->phys_height : 0,
        .adaptive_sync_supported = output->adaptive_sync_supported
    };
    copy_hardware_text(info->make, sizeof(info->make), output->make);
    copy_hardware_text(info->model, sizeof(info->model), output->model);
    return true;
}

int hikaru_output_mode_list(struct hikaru_output_adapter *adapter, int output_id,
        struct hikaru_output_mode_info *modes, int capacity) {
    if (adapter == NULL || (modes == NULL && capacity > 0)) {
        return -1;
    }
    const struct hikaru_output_binding *binding = hikaru_output_binding_from_id(adapter, output_id);
    if (binding == NULL || binding->output == NULL) {
        return -1;
    }
    int count = 0;
    const struct wlr_output_mode *mode;
    wl_list_for_each(mode, &binding->output->modes, link) {
        if (count < capacity) {
            modes[count] = (struct hikaru_output_mode_info){
                .width = mode->width,
                .height = mode->height,
                .refresh_mhz = mode->refresh,
                .preferred = mode->preferred,
                .current = mode == binding->output->current_mode
            };
        }
        if (count == INT_MAX) {
            break;
        }
        count += 1;
    }
    return count;
}

struct hikaru_output_binding *hikaru_output_binding_from_wlr(
        struct hikaru_output_adapter *adapter, struct wlr_output *output) {
    struct hikaru_output_binding *binding;
    if (adapter == NULL || output == NULL) {
        return NULL;
    }
    wl_list_for_each(binding, &adapter->outputs, link) {
        if (binding->output == output) {
            return binding;
        }
    }
    return NULL;
}

static void publish_output_manager(struct hikaru_output_adapter *adapter);

static void fail_adapter(struct hikaru_output_adapter *adapter, const char *reason) {
    fprintf(stderr, "Hikaru: output infrastructure failed: %s\n", reason);
    adapter->failed = true;
    wl_display_terminate(adapter->display);
}

void hikaru_output_sync_lock(struct hikaru_output_adapter *adapter) {
    const bool locked = adapter->core->lock != HIKARU_LOCK_NORMAL;
    const bool changed = adapter->content_locked != locked;
    wlr_scene_node_set_enabled(&adapter->content->node, !locked);
    if (changed && locked) {
        if (adapter->protection_generation == UINT64_MAX) {
            fail_adapter(adapter, "exhausting lock presentation generations");
            return;
        }
        adapter->protection_generation += 1;
    }
    adapter->content_locked = locked;
    struct hikaru_output_binding *binding;
    wl_list_for_each(binding, &adapter->outputs, link) {
        if (changed) {
            binding->protected_pending = false;
            binding->protected_presented = false;
        }
        if (binding->software_cursor_lock != locked) {
            wlr_output_lock_software_cursors(binding->output, locked);
            binding->software_cursor_lock = locked;
        }
        if (locked && binding->output->enabled && !binding->protected_pending &&
            !binding->protected_presented) {
            wlr_output_schedule_frame(binding->output);
        }
    }
}

bool hikaru_output_is_protected(const struct hikaru_output_binding *binding) {
    return binding != NULL && binding->adapter->content_locked && binding->output->enabled &&
        binding->protected_presented &&
        binding->protected_generation == binding->adapter->protection_generation;
}

/* color-background as scene components. */
static void background_color(const struct hikaru_output_adapter *adapter, float color[4]) {
    const struct hikaru_color *source = &adapter->core->appearance.background;
    color[0] = (float)source->r / 255.0f;
    color[1] = (float)source->g / 255.0f;
    color[2] = (float)source->b / 255.0f;
    color[3] = 1.0f;
}

static bool reconcile_layout(struct hikaru_output_adapter *adapter) {
    struct hikaru_output_binding *binding;
    wl_list_for_each(binding, &adapter->outputs, link) {
        struct hikaru_box geometry;
        if (!hikaru_state_output_geometry(adapter->core, binding->output_id, &geometry)) {
            wlr_output_layout_remove(adapter->layout, binding->output);
            wlr_scene_node_set_enabled(&binding->background->node, false);
            continue;
        }
        if (wlr_output_layout_add(adapter->layout, binding->output, geometry.x, geometry.y) == NULL) {
            fail_adapter(adapter, "allocating output layout");
            return false;
        }
        wlr_scene_output_set_position(binding->scene_output, geometry.x, geometry.y);
        wlr_scene_node_set_position(&binding->background->node, geometry.x, geometry.y);
        wlr_scene_rect_set_size(binding->background, geometry.width, geometry.height);
        {
            /* Every colour is a colour: #000000 is black, not "unset"
             * (the configuration always holds a background). */
            float color[4];
            background_color(adapter, color);
            wlr_scene_rect_set_color(binding->background, color);
        }
        wlr_scene_node_set_enabled(&binding->background->node, true);
    }
    wl_signal_emit_mutable(&adapter->changed, NULL);
    publish_output_manager(adapter);
    return true;
}

static enum hikaru_output_transform transform_from_wl(enum wl_output_transform transform) {
    switch (transform) {
    case WL_OUTPUT_TRANSFORM_90:
        return HIKARU_TRANSFORM_90;
    case WL_OUTPUT_TRANSFORM_180:
        return HIKARU_TRANSFORM_180;
    case WL_OUTPUT_TRANSFORM_270:
        return HIKARU_TRANSFORM_270;
    case WL_OUTPUT_TRANSFORM_FLIPPED:
        return HIKARU_TRANSFORM_FLIPPED;
    case WL_OUTPUT_TRANSFORM_FLIPPED_90:
        return HIKARU_TRANSFORM_FLIPPED_90;
    case WL_OUTPUT_TRANSFORM_FLIPPED_180:
        return HIKARU_TRANSFORM_FLIPPED_180;
    case WL_OUTPUT_TRANSFORM_FLIPPED_270:
        return HIKARU_TRANSFORM_FLIPPED_270;
    case WL_OUTPUT_TRANSFORM_NORMAL:
    default:
        return HIKARU_TRANSFORM_NORMAL;
    }
}

static void publish_output_manager(struct hikaru_output_adapter *adapter) {
    struct hikaru_output_binding *binding;
    struct wlr_output_configuration_v1 *config;
    if (adapter == NULL || adapter->output_manager == NULL) {
        return;
    }
    config = wlr_output_configuration_v1_create();
    if (config == NULL) {
        return;
    }
    wl_list_for_each(binding, &adapter->outputs, link) {
        const int index = hikaru_state_output_index_from_id(adapter->core, binding->output_id);
        struct wlr_output_configuration_head_v1 *head;
        struct hikaru_box geometry;
        if (index < 0 || binding->output == NULL) {
            continue;
        }
        head = wlr_output_configuration_head_v1_create(config, binding->output);
        if (head == NULL) {
            continue;
        }
        const struct hikaru_output *output = &adapter->core->outputs[index];
        head->state.enabled = output->state == HIKARU_OUTPUT_ACTIVE;
        head->state.scale = output->scale;
        head->state.transform = transforms[output->transform];
        if (hikaru_state_output_geometry(adapter->core, output->id, &geometry)) {
            head->state.x = geometry.x;
            head->state.y = geometry.y;
        } else {
            head->state.x = output->layout_x;
            head->state.y = output->layout_y;
        }
        if (head->state.enabled) {
            head->state.custom_mode.width = output->width;
            head->state.custom_mode.height = output->height;
            head->state.custom_mode.refresh = output->refresh_mhz;
        }
        head->state.adaptive_sync_enabled = output->adaptive_sync;
    }
    wlr_output_manager_v1_set_configuration(adapter->output_manager, config);
}

static bool output_config_from_head(struct hikaru_output_adapter *adapter,
        const struct wlr_output_configuration_head_v1 *head, struct hikaru_output_config *config) {
    struct hikaru_output_binding *binding;
    const struct hikaru_output *output;
    int index;
    if (adapter == NULL || head == NULL || head->state.output == NULL || config == NULL) {
        return false;
    }
    binding = hikaru_output_binding_from_wlr(adapter, head->state.output);
    if (binding == NULL) {
        return false;
    }
    index = hikaru_state_output_index_from_id(adapter->core, binding->output_id);
    if (index < 0) {
        return false;
    }
    output = &adapter->core->outputs[index];
    *config = (struct hikaru_output_config){
        .width = output->width, .height = output->height, .refresh_mhz = output->refresh_mhz,
        .scale = output->scale, .transform = output->transform,
        .enabled = head->state.enabled, .x = head->state.x, .y = head->state.y, .custom_position = true,
        .adaptive_sync = output->adaptive_sync
    };
    if (!head->state.enabled) {
        return hikaru_output_config_is_valid(config);
    }
    if (head->state.transform < WL_OUTPUT_TRANSFORM_NORMAL ||
        head->state.transform > WL_OUTPUT_TRANSFORM_FLIPPED_270) {
        return false;
    }
    config->adaptive_sync = head->state.adaptive_sync_enabled;
    config->scale = head->state.scale;
    config->transform = transform_from_wl(head->state.transform);
    if (head->state.mode != NULL) {
        config->width = head->state.mode->width;
        config->height = head->state.mode->height;
        config->refresh_mhz = head->state.mode->refresh;
    } else if (head->state.custom_mode.width > 0 && head->state.custom_mode.height > 0) {
        config->width = head->state.custom_mode.width;
        config->height = head->state.custom_mode.height;
        config->refresh_mhz = head->state.custom_mode.refresh;
    }
    return hikaru_output_config_is_valid(config);
}

static bool output_should_present(const struct hikaru_output_binding *binding,
        const struct hikaru_output_config *config) {
    const int index = hikaru_state_output_index_from_id(binding->adapter->core, binding->output_id);
    const bool powered = index < 0 || binding->adapter->core->outputs[index].powered;
    return config->enabled && powered;
}

/* States are initialized by the caller and always finished, including rejection. */
static bool build_backend_state(struct hikaru_output_binding *binding,
        const struct hikaru_output_config *config, struct wlr_output_state *pending) {
    const bool present = output_should_present(binding, config);
    wlr_output_state_set_enabled(pending, present);
    if (!present) {
        return true;
    }
    struct wlr_output_mode *selected = NULL;
    struct wlr_output_mode *mode;
    wl_list_for_each(mode, &binding->output->modes, link) {
        if (mode->width == config->width && mode->height == config->height &&
            (config->refresh_mhz == 0 || mode->refresh == config->refresh_mhz)) {
            selected = mode;
            break;
        }
    }
    if (selected != NULL) {
        wlr_output_state_set_mode(pending, selected);
    } else if (wl_list_empty(&binding->output->modes)) {
        wlr_output_state_set_custom_mode(pending, config->width, config->height, config->refresh_mhz);
    } else {
        return false;
    }
    wlr_output_state_set_scale(pending, config->scale);
    wlr_output_state_set_transform(pending, transforms[config->transform]);
    if (config->adaptive_sync && !binding->output->adaptive_sync_supported) {
        return false;
    }
    if (binding->output->adaptive_sync_supported) {
        wlr_output_state_set_adaptive_sync_enabled(pending, config->adaptive_sync);
    }
    return true;
}

static void save_backend_state(struct wlr_output *output, struct wlr_output_state *previous) {
    wlr_output_state_set_enabled(previous, output->enabled);
    wlr_output_state_set_scale(previous, output->scale);
    wlr_output_state_set_transform(previous, output->transform);
    /* wlroots forbids a modeset while disabled. Restoring a disabled output
     * restores darkness; its cached mode may differ until the next enable. */
    if (output->enabled) {
        if (output->current_mode != NULL) {
            wlr_output_state_set_mode(previous, output->current_mode);
        } else {
            wlr_output_state_set_custom_mode(previous, output->width, output->height, output->refresh);
        }
    }
    if (output->adaptive_sync_supported) {
        wlr_output_state_set_adaptive_sync_enabled(previous,
            output->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED);
    }
}

/* A new mode begins with a picture, so this may be the first to notice a GPU
 * that was reset while the screen was dark. The screen must not stay dark for
 * that: the mode is tried again with a new renderer. */
static bool test_state(struct hikaru_output_binding *binding, const struct wlr_output_state *state) {
    struct hikaru_output_adapter *adapter = binding->adapter;
    bool accepted = wlr_output_test_state(binding->output, state);
    while (!accepted && adapter->renew_renderer != NULL && adapter->renew_renderer(adapter->renew_data)) {
        accepted = wlr_output_test_state(binding->output, state);
    }
    return accepted;
}

static bool apply_output_configuration(struct hikaru_output_adapter *adapter,
        struct wlr_output_configuration_v1 *config, bool commit) {
    if (adapter == NULL || config == NULL || adapter->failed) {
        return false;
    }
    struct output_change {
        struct hikaru_output_binding *binding;
        struct wlr_output_state pending;
        struct wlr_output_state previous;
        bool needs_commit;
        bool committed;
    } entries[HIKARU_MAX_OUTPUTS] = {0};
    size_t count = 0;
    bool accepted = false;
    hikaru_state *staged = malloc(sizeof(*staged));
    if (staged == NULL) {
        return false;
    }
    *staged = *adapter->core;
    struct wlr_output_configuration_head_v1 *head;
    wl_list_for_each(head, &config->heads, link) {
        struct hikaru_output_config output_config;
        struct hikaru_change_set changes;
        if (count == HIKARU_MAX_OUTPUTS || !output_config_from_head(adapter, head, &output_config)) {
            goto done;
        }
        struct hikaru_output_binding *binding = hikaru_output_binding_from_wlr(adapter, head->state.output);
        if (binding == NULL) {
            goto done;
        }
        for (size_t index = 0; index < count; ++index) {
            if (entries[index].binding == binding) {
                goto done;
            }
        }
        if (!hikaru_state_prepare_output(staged, binding->output_id, &output_config, &changes)) {
            goto done;
        }
        const bool needs_commit = changes.flags == HIKARU_CHANGE_OUTPUT_CONFIGURE;
        if (needs_commit && !hikaru_state_finish_output(staged, &changes, true)) {
            goto done;
        }
        struct output_change *entry = &entries[count++];
        entry->binding = binding;
        entry->needs_commit = needs_commit;
        wlr_output_state_init(&entry->pending);
        wlr_output_state_init(&entry->previous);
        save_backend_state(binding->output, &entry->previous);
        if (!build_backend_state(binding, &output_config, &entry->pending)) {
            goto done;
        }
    }
    if (!hikaru_state_is_valid(staged)) {
        goto done;
    }
    for (int index = 0; index < staged->output_count; ++index) {
        struct hikaru_box geometry;
        if (staged->outputs[index].state == HIKARU_OUTPUT_ACTIVE &&
            !hikaru_state_output_geometry(staged, staged->outputs[index].id, &geometry)) {
            goto done;
        }
    }
    /* Numeric/Core validation of every head precedes all backend tests, and
     * all backend tests precede the first commit. Test never publishes Core. */
    for (size_t index = 0; index < count; ++index) {
        if (!test_state(entries[index].binding, &entries[index].pending)) {
            goto done;
        }
    }
    if (!commit) {
        accepted = true;
        goto done;
    }
    for (size_t index = 0; index < count; ++index) {
        struct output_change *entry = &entries[index];
        if (!entry->needs_commit) {
            continue;
        }
        if (!wlr_output_commit_state(entry->binding->output, &entry->pending)) {
            bool restored = true;
            for (size_t rollback = index; rollback > 0; --rollback) {
                struct output_change *previous = &entries[rollback - 1];
                if (previous->committed &&
                    !wlr_output_commit_state(previous->binding->output, &previous->previous)) {
                    restored = false;
                }
            }
            if (!restored) {
                /* Do not run with Core claiming a configuration that the
                 * backend could not restore. No successful reply is sent. */
                fail_adapter(adapter, "restoring an output configuration after partial failure");
            } else {
                reconcile_layout(adapter);
            }
            goto done;
        }
        entry->committed = true;
    }
    *adapter->core = *staged;
    accepted = reconcile_layout(adapter);
done:
    for (size_t index = 0; index < count; ++index) {
        wlr_output_state_finish(&entries[index].pending);
        wlr_output_state_finish(&entries[index].previous);
    }
    free(staged);
    return accepted;
}

static void handle_output_apply(struct wl_listener *listener, void *data) {
    struct hikaru_output_adapter *adapter = wl_container_of(listener, adapter, output_apply);
    struct wlr_output_configuration_v1 *config = data;
    if (apply_output_configuration(adapter, config, true)) {
        wlr_output_configuration_v1_send_succeeded(config);
    } else {
        wlr_output_configuration_v1_send_failed(config);
    }
    wlr_output_configuration_v1_destroy(config);
}

static void handle_output_test(struct wl_listener *listener, void *data) {
    struct hikaru_output_adapter *adapter = wl_container_of(listener, adapter, output_test);
    struct wlr_output_configuration_v1 *config = data;
    if (apply_output_configuration(adapter, config, false)) {
        wlr_output_configuration_v1_send_succeeded(config);
    } else {
        wlr_output_configuration_v1_send_failed(config);
    }
    wlr_output_configuration_v1_destroy(config);
}

static void handle_output_manager_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_output_adapter *adapter = wl_container_of(listener, adapter, output_manager_destroy);
    (void)data;
    wl_list_remove(&adapter->output_apply.link);
    wl_list_remove(&adapter->output_test.link);
    wl_list_remove(&adapter->output_manager_destroy.link);
    wl_list_init(&adapter->output_apply.link);
    wl_list_init(&adapter->output_test.link);
    wl_list_init(&adapter->output_manager_destroy.link);
    adapter->output_manager = NULL;
}

static bool configure_backend(struct hikaru_output_binding *binding,
        const struct hikaru_output_config *config) {
    struct wlr_output_state pending;
    wlr_output_state_init(&pending);
    const bool accepted = build_backend_state(binding, config, &pending) &&
        test_state(binding, &pending) && wlr_output_commit_state(binding->output, &pending);
    wlr_output_state_finish(&pending);
    return accepted;
}

bool hikaru_output_reconcile(struct hikaru_output_adapter *adapter,
        const struct hikaru_change_set *changes) {
    if (changes == NULL || adapter->failed) {
        return false;
    }
    const int index = hikaru_state_output_index_from_id(adapter->core, changes->output_id);
    struct hikaru_output_binding *binding = hikaru_output_binding_from_id(adapter, changes->output_id);
    if (index < 0 || binding == NULL || changes->serial != adapter->core->outputs[index].config_serial) {
        return false;
    }
    if (changes->flags == 0) {
        return true;
    }
    if (changes->flags == HIKARU_CHANGE_OUTPUT_LAYOUT) {
        return reconcile_layout(adapter);
    }
    if (changes->flags == HIKARU_CHANGE_OUTPUT_POWER) {
        const struct hikaru_output *output = &adapter->core->outputs[index];
        struct hikaru_output_config config = {
            .width = output->width, .height = output->height, .refresh_mhz = output->refresh_mhz,
            .scale = output->scale, .transform = output->transform,
            .enabled = output->state == HIKARU_OUTPUT_ACTIVE,
            .x = output->layout_x, .y = output->layout_y, .custom_position = output->layout_explicit,
            .adaptive_sync = output->adaptive_sync
        };
        const bool previous_powered = !output->powered;
        if (!configure_backend(binding, &config)) {
            adapter->core->outputs[index].powered = previous_powered;
            fprintf(stderr, "Hikaru: output %d power request rejected; previous state retained\n",
                changes->output_id);
            return false;
        }
        if (adapter->core->lock != HIKARU_LOCK_NORMAL) {
            hikaru_output_sync_lock(adapter);
        }
        return reconcile_layout(adapter);
    }
    const struct hikaru_output *output = &adapter->core->outputs[index];
    if (changes->flags != HIKARU_CHANGE_OUTPUT_CONFIGURE ||
        (output->state != HIKARU_OUTPUT_CONFIGURED && output->state != HIKARU_OUTPUT_RECONFIGURING)) {
        return false;
    }
    const struct hikaru_output_config config = output->pending;
    const bool accepted = configure_backend(binding, &config);
    if (!hikaru_state_finish_output(adapter->core, changes, accepted)) {
        fail_adapter(adapter, "configuration completion lost its Core identity");
        return false;
    }
    if (!accepted) {
        fprintf(stderr, "Hikaru: output %d configuration rejected; previous state retained\n", changes->output_id);
        return false;
    }
    fprintf(stderr, "Hikaru: output %d %s %dx%d refresh=%d scale=%.2f transform=%d\n",
        changes->output_id, config.enabled ? "active" : "disabled", config.width, config.height,
        config.refresh_mhz, (double)config.scale, config.transform);
    return reconcile_layout(adapter);
}

static void handle_request_state(struct wl_listener *listener, void *data) {
    struct hikaru_output_binding *binding = wl_container_of(listener, binding, request_state);
    const struct wlr_output_event_request_state *event = data;
    const struct wlr_output_state *requested = event->state;
    const uint32_t supported = WLR_OUTPUT_STATE_MODE | WLR_OUTPUT_STATE_ENABLED |
        WLR_OUTPUT_STATE_SCALE | WLR_OUTPUT_STATE_TRANSFORM;
    const int index = hikaru_state_output_index_from_id(binding->adapter->core, binding->output_id);
    if (index < 0 || (requested->committed & ~supported) != 0) {
        fprintf(stderr, "Hikaru: unsupported backend output request\n");
        return;
    }
    const struct hikaru_output *output = &binding->adapter->core->outputs[index];
    struct hikaru_output_config config = {
        .width = output->width, .height = output->height, .refresh_mhz = output->refresh_mhz,
        .scale = output->scale, .transform = output->transform,
        .enabled = output->state == HIKARU_OUTPUT_ACTIVE,
        .x = output->layout_x, .y = output->layout_y, .custom_position = output->layout_explicit,
        .adaptive_sync = output->adaptive_sync
    };
    if (requested->committed & WLR_OUTPUT_STATE_ENABLED) {
        config.enabled = requested->enabled;
    }
    if (requested->committed & WLR_OUTPUT_STATE_MODE) {
        if (requested->mode_type == WLR_OUTPUT_STATE_MODE_FIXED) {
            if (requested->mode == NULL) {
                return;
            }
            config.width = requested->mode->width;
            config.height = requested->mode->height;
            config.refresh_mhz = requested->mode->refresh;
        } else {
            config.width = requested->custom_mode.width;
            config.height = requested->custom_mode.height;
            config.refresh_mhz = requested->custom_mode.refresh;
        }
    }
    if (requested->committed & WLR_OUTPUT_STATE_SCALE) {
        config.scale = requested->scale;
    }
    if (requested->committed & WLR_OUTPUT_STATE_TRANSFORM) {
        bool found = false;
        for (size_t transform = 0; transform < sizeof(transforms) / sizeof(transforms[0]); ++transform) {
            if (transforms[transform] == requested->transform) {
                config.transform = (enum hikaru_output_transform)transform;
                found = true;
                break;
            }
        }
        if (!found) {
            return;
        }
    }
    struct hikaru_change_set changes;
    if (!hikaru_state_prepare_output(binding->adapter->core, binding->output_id, &config, &changes)) {
        fprintf(stderr, "Hikaru: invalid output %d configuration request\n", binding->output_id);
        return;
    }
    hikaru_output_reconcile(binding->adapter, &changes);
}

static void handle_commit(struct wl_listener *listener, void *data) {
    struct hikaru_output_binding *binding = wl_container_of(listener, binding, commit);
    const struct wlr_output_event_commit *event = data;
    if (event->state->committed & (WLR_OUTPUT_STATE_ENABLED | WLR_OUTPUT_STATE_MODE |
            WLR_OUTPUT_STATE_SCALE | WLR_OUTPUT_STATE_TRANSFORM)) {
        binding->protected_pending = false;
        binding->protected_presented = false;
    }
    if (event->state->committed & WLR_OUTPUT_STATE_ENABLED) {
        /* It may have another table now. */
        binding->temperature = 0;
    }
    if (event->state->committed & WLR_OUTPUT_STATE_BUFFER) {
        binding->submitted_frames += 1;
        binding->adapter->renderer_frames += 1;
        /* wlroots 0.20 keeps the previous direct-scanout flag private. A
         * committed client buffer that is not a swapchain slot is the public
         * equivalent of that successful scanout. */
        if (event->state->buffer != NULL &&
            wlr_client_buffer_get(event->state->buffer) != NULL &&
            (binding->output->swapchain == NULL ||
             !wlr_swapchain_has_buffer(binding->output->swapchain, event->state->buffer))) {
            binding->scanout_frames += 1;
        }
        /* Only our protected scene render can establish evidence, not a
         * configuration commit which may reuse a previous output buffer. */
        if (binding->rendering_protected && !binding->protected_pending && !binding->protected_presented) {
            binding->protected_generation = binding->adapter->protection_generation;
            binding->protected_commit_seq = binding->output->commit_seq;
            binding->protected_pending = true;
        }
    }
}

static void handle_present(struct wl_listener *listener, void *data) {
    struct hikaru_output_binding *binding = wl_container_of(listener, binding, present);
    const struct wlr_output_event_present *event = data;
    if (event->presented) {
        binding->presented_frames += 1;
    }
    if (!binding->adapter->content_locked || !binding->protected_pending ||
        binding->protected_generation != binding->adapter->protection_generation ||
        event->commit_seq != binding->protected_commit_seq) {
        return;
    }
    binding->protected_pending = false;
    if (!event->presented) {
        wlr_output_schedule_frame(binding->output);
        return;
    }
    binding->protected_presented = true;
    wl_signal_emit_mutable(&binding->adapter->protected_presented, binding);
}

static int local_minute_and_second(int *second) {
    time_t now = time(NULL);
    struct tm local;
    if (localtime_r(&now, &local) == NULL) {
        *second = 0;
        return 0;
    }
    *second = local.tm_sec;
    return local.tm_hour * 60 + local.tm_min;
}

static void schedule_output_frames(struct hikaru_output_adapter *adapter) {
    struct hikaru_output_binding *binding;
    wl_list_for_each(binding, &adapter->outputs, link) {
        if (binding->output != NULL && binding->output->enabled) {
            wlr_output_schedule_frame(binding->output);
        }
    }
}

static int night_light_tick(void *data) {
    struct hikaru_output_adapter *adapter = data;
    schedule_output_frames(adapter);
    hikaru_output_arm_night_light(adapter);
    return 0;
}

void hikaru_output_arm_night_light(struct hikaru_output_adapter *adapter) {
    int second = 0;
    int delay;
    struct wl_event_loop *loop;
    if (adapter == NULL || adapter->display == NULL) {
        return;
    }
    if (adapter->core == NULL || !adapter->core->night_light) {
        if (adapter->night_timer != NULL) {
            wl_event_source_remove(adapter->night_timer);
            adapter->night_timer = NULL;
        }
        return;
    }
    delay = hikaru_night_light_delay_ms(adapter->core, local_minute_and_second(&second), second);
    if (delay < 1) {
        delay = 1000;
    }
    loop = wl_display_get_event_loop(adapter->display);
    if (loop == NULL) {
        return;
    }
    if (adapter->night_timer == NULL) {
        adapter->night_timer = wl_event_loop_add_timer(loop, night_light_tick, adapter);
    }
    if (adapter->night_timer != NULL) {
        wl_event_source_timer_update(adapter->night_timer, delay);
    }
}

/* The color temperature that the outputs are to have now. */
static int wanted_temperature(const struct hikaru_output_adapter *adapter) {
    int second = 0;
    const int temperature = hikaru_effective_gamma_temperature(adapter->core,
        local_minute_and_second(&second));
    return temperature == 0 ? HIKARU_NEUTRAL_TEMPERATURE : temperature;
}

/* The display has a table that says how bright each value of a color is, as
 * every GPU has one. Changing that is all it takes: nothing is drawn for it,
 * and a picture of the screen keeps the true colors. The renderers cannot do
 * it, except with Vulkan, and ignore the wish without a word. A program that
 * has the table (wlsunset) comes first. */
static bool temperature_changes(struct hikaru_output_binding *binding) {
    struct wlr_output *output = binding->output;
    struct wlr_gamma_control_manager_v1 *programs = binding->adapter->gamma;
    if (wlr_output_get_gamma_size(output) < 2 || output->image_description != NULL) {
        return false;
    }
    if (programs != NULL && wlr_gamma_control_manager_v1_get_control(programs, output) != NULL) {
        binding->temperature = 0;
        return false;
    }
    return binding->temperature != wanted_temperature(binding->adapter);
}

/* Adds the table for this temperature to a frame. */
static void set_temperature(struct hikaru_output_binding *binding, struct wlr_output_state *state,
        int temperature) {
    struct wlr_color_transform *table = NULL;
    if (temperature != HIKARU_NEUTRAL_TEMPERATURE) {
        const size_t size = wlr_output_get_gamma_size(binding->output);
        uint16_t *red = calloc(size, 3 * sizeof(*red));
        if (red != NULL && hikaru_gamma_ramp(red, red + size, red + 2 * size, size, temperature)) {
            table = wlr_color_transform_init_lut_3x1d(size, red, red + size, red + 2 * size);
        }
        free(red);
        if (table == NULL) {
            return;
        }
    }
    wlr_output_state_set_color_transform(state, table);
    wlr_color_transform_unref(table);
    if (!wlr_output_test_state(binding->output, state)) {
        fprintf(stderr, "Hikaru: output %s does not take a color temperature\n", binding->output->name);
        state->committed &= ~(uint32_t)WLR_OUTPUT_STATE_COLOR_TRANSFORM;
    }
}

static bool commit_scene_frame(struct hikaru_output_binding *binding) {
    const bool tearing = hikaru_tearing_wanted(binding->adapter->core, binding->output_id);
    const bool recolor = temperature_changes(binding);
    if (!tearing && !recolor) {
        return wlr_scene_output_commit(binding->scene_output, NULL);
    }
    const int temperature = wanted_temperature(binding->adapter);
    struct wlr_output_state state;
    wlr_output_state_init(&state);
    bool committed = wlr_scene_output_build_state(binding->scene_output, &state, NULL);
    if (committed) {
        if (recolor) {
            set_temperature(binding, &state, temperature);
        }
        state.tearing_page_flip = tearing;
        committed = wlr_output_commit_state(binding->output, &state);
        if (!committed && tearing) {
            state.tearing_page_flip = false;
            committed = wlr_output_commit_state(binding->output, &state);
        }
    }
    wlr_output_state_finish(&state);
    if (committed && recolor) {
        binding->temperature = temperature;
    }
    return committed;
}

static int handle_retry(void *data) {
    struct hikaru_output_binding *binding = data;
    wlr_output_schedule_frame(binding->output);
    return 0;
}

/* The backend refused a frame: the kernel is still busy with another one, the
 * GPU is waking up, a cable is being reseated. The session, and the work in
 * its programs, must not end for that. The scene keeps what was not shown, so
 * a later frame draws it; tries are 50 ms apart at first and 1.6 s at most.
 * After a GPU reset this frame waits for the new renderer. */
static void retry_frame(struct hikaru_output_binding *binding) {
    if (binding->refused_frames == 0) {
        fprintf(stderr, "Hikaru: output %s refused a frame; trying again\n", binding->output->name);
    }
    if (binding->retry_timer == NULL) {
        binding->retry_timer = wl_event_loop_add_timer(
            wl_display_get_event_loop(binding->adapter->display), handle_retry, binding);
    }
    const unsigned int doublings = binding->refused_frames < 5 ? binding->refused_frames : 5;
    if (binding->retry_timer == NULL ||
        wl_event_source_timer_update(binding->retry_timer, 50 << doublings) < 0) {
        fail_adapter(binding->adapter, "scheduling another try for a refused frame");
        return;
    }
    if (binding->refused_frames < UINT_MAX) {
        binding->refused_frames += 1;
    }
}

static void handle_frame(struct wl_listener *listener, void *data) {
    struct hikaru_output_binding *binding = wl_container_of(listener, binding, frame);
    (void)data;
    struct hikaru_box geometry;
    if (binding->adapter->failed || !binding->output->enabled ||
        !hikaru_state_output_geometry(binding->adapter->core, binding->output_id, &geometry)) {
        return;
    }
    if (binding->output->needs_frame || pixman_region32_not_empty(&binding->scene_output->damage_ring.current)) {
        binding->rendering_protected = binding->adapter->content_locked &&
            !binding->adapter->content->node.enabled && binding->background->node.enabled;
        const bool committed = commit_scene_frame(binding);
        binding->rendering_protected = false;
        if (!committed) {
            retry_frame(binding);
            return;
        }
        if (binding->refused_frames > 0) {
            fprintf(stderr, "Hikaru: output %s shows frames again after %u refused\n",
                binding->output->name, binding->refused_frames);
            binding->refused_frames = 0;
            wl_event_source_timer_update(binding->retry_timer, 0);
        }
    }
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == 0) {
        wlr_scene_output_send_frame_done(binding->scene_output, &now);
    }
}

static void release_binding(struct hikaru_output_binding *binding) {
    struct hikaru_output_adapter *adapter = binding->adapter;
    wl_list_remove(&binding->frame.link);
    wl_list_remove(&binding->commit.link);
    wl_list_remove(&binding->present.link);
    wl_list_remove(&binding->request_state.link);
    wl_list_remove(&binding->destroy.link);
    wl_list_remove(&binding->link);
    if (binding->retry_timer != NULL) {
        wl_event_source_remove(binding->retry_timer);
    }
    if (binding->software_cursor_lock) {
        wlr_output_lock_software_cursors(binding->output, false);
    }
    if (binding->background != NULL) {
        wlr_scene_node_destroy(&binding->background->node);
    }
    if (binding->scene_output != NULL) {
        wlr_scene_output_destroy(binding->scene_output);
    }
    wlr_output_layout_remove(adapter->layout, binding->output);
    const int index = hikaru_state_output_index_from_id(adapter->core, binding->output_id);
    if (index >= 0) {
        hikaru_state_destroy_output(adapter->core, index);
    }
    fprintf(stderr, "Hikaru: output %d removed; submitted=%" PRIu64 " presented=%" PRIu64 "\n",
        binding->output_id, binding->submitted_frames, binding->presented_frames);
    free(binding);
}

static void handle_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_output_binding *binding = wl_container_of(listener, binding, destroy);
    struct hikaru_output_adapter *adapter = binding->adapter;
    (void)data;
    /* Without the seat this is no unplug: the backend gives up every output
     * and announces them again when the seat returns. */
    if (adapter->session != NULL && !adapter->session->active) {
        hikaru_state_pause_outputs(adapter->core);
    }
    release_binding(binding);
    reconcile_layout(adapter);
}

static void handle_session_active(struct wl_listener *listener, void *data) {
    struct hikaru_output_adapter *adapter = wl_container_of(listener, adapter, session_active);
    (void)data;
    adapter->session_switches += 1;
    /* The backends listened first: by now the outputs are gone, or back. */
    if (!adapter->session->active) {
        fprintf(stderr, "Hikaru: the seat was given up (another console or suspend)\n");
        return;
    }
    const bool resumed = hikaru_state_resume_outputs(adapter->core);
    fprintf(stderr, "Hikaru: the seat is back; outputs=%d\n", adapter->core->output_count);
    if (resumed) {
        reconcile_layout(adapter);
    }
}

static void unfollow_session(struct hikaru_output_adapter *adapter) {
    wl_list_remove(&adapter->session_active.link);
    wl_list_init(&adapter->session_active.link);
    wl_list_remove(&adapter->session_destroy.link);
    wl_list_init(&adapter->session_destroy.link);
    adapter->session = NULL;
}

static void handle_session_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_output_adapter *adapter = wl_container_of(listener, adapter, session_destroy);
    (void)data;
    unfollow_session(adapter);
}

void hikaru_output_follow_session(struct hikaru_output_adapter *adapter, struct wlr_session *session) {
    unfollow_session(adapter);
    if (session == NULL) {
        return;
    }
    adapter->session = session;
    adapter->session_active.notify = handle_session_active;
    adapter->session_destroy.notify = handle_session_destroy;
    wl_signal_add(&session->events.active, &adapter->session_active);
    wl_signal_add(&session->events.destroy, &adapter->session_destroy);
}

static bool commit_output_config(struct hikaru_output_adapter *adapter, int output_id,
        const struct hikaru_output_config *config) {
    struct hikaru_change_set changes;
    if (adapter->failed || !hikaru_state_prepare_output(adapter->core, output_id, config, &changes)) {
        return false;
    }
    if (changes.flags == 0) {
        return true;
    }
    return hikaru_output_reconcile(adapter, &changes);
}

static void pin_profile_workspace(struct hikaru_output_adapter *adapter, int output_index,
        const struct hikaru_output_profile *profile) {
    int workspace_index = -1;
    const struct hikaru_output *output = &adapter->core->outputs[output_index];
    if (profile->workspace[0] == '\0') {
        return;
    }
    for (int index = 0; index < adapter->core->workspace_count; ++index) {
        if (strcmp(adapter->core->workspaces[index].name, profile->workspace) == 0) {
            workspace_index = index;
            break;
        }
    }
    if (workspace_index < 0) {
        fprintf(stderr, "Hikaru: output %s profile workspace \"%s\" is not in this session; assignment unchanged\n",
            output->name, profile->workspace);
        return;
    }
    if (!hikaru_state_reassign_output_workspace(adapter->core, output_index, workspace_index)) {
        fprintf(stderr, "Hikaru: output %s profile could not assign workspace \"%s\"\n",
            output->name, profile->workspace);
    }
}

static bool apply_profile_config(struct hikaru_output_adapter *adapter, int output_index,
        const struct hikaru_output_config *base, const struct hikaru_output_profile *profile,
        bool uncommitted) {
    struct hikaru_output_profile_steps steps;
    const int output_id = adapter->core->outputs[output_index].id;
    const char *name = adapter->core->outputs[output_index].name;
    if (!hikaru_output_profile_steps(base, profile, uncommitted, &steps)) {
        fprintf(stderr, "Hikaru: output profile for %s is not a valid configuration\n", name);
        return false;
    }
    if (!commit_output_config(adapter, output_id, &steps.first)) {
        if (!steps.first.adaptive_sync) {
            fprintf(stderr, "Hikaru: output %s profile was rejected\n", name);
            return false;
        }
        fprintf(stderr, "Hikaru: output %s adaptive sync was rejected; retrying without it\n", name);
        steps.first.adaptive_sync = false;
        if (steps.has_second) {
            steps.second.adaptive_sync = false;
        }
        if (!commit_output_config(adapter, output_id, &steps.first)) {
            fprintf(stderr, "Hikaru: output %s profile was rejected\n", name);
            return false;
        }
    }
    if (steps.has_second && !commit_output_config(adapter, output_id, &steps.second)) {
        fprintf(stderr, "Hikaru: output %s stayed enabled; disable was rejected\n", name);
    }
    if (!adapter->failed) {
        const int index = hikaru_state_output_index_from_id(adapter->core, output_id);
        if (index >= 0) {
            pin_profile_workspace(adapter, index, profile);
        }
    }
    return !adapter->failed;
}

static struct hikaru_output_config output_base_config(const struct hikaru_output *output) {
    return (struct hikaru_output_config){
        .width = output->width,
        .height = output->height,
        .refresh_mhz = output->refresh_mhz,
        .scale = output->scale,
        .transform = output->transform,
        .enabled = output->state == HIKARU_OUTPUT_ACTIVE,
        .x = output->layout_x,
        .y = output->layout_y,
        .custom_position = output->layout_explicit,
        .adaptive_sync = output->adaptive_sync
    };
}

void hikaru_output_apply_profiles(struct hikaru_output_adapter *adapter) {
    if (adapter == NULL || adapter->core == NULL || adapter->config == NULL || adapter->failed) {
        return;
    }
    for (int index = 0; index < adapter->core->output_count; ++index) {
        const struct hikaru_output *output = &adapter->core->outputs[index];
        const struct hikaru_output_profile *profile;
        struct hikaru_output_config base;
        if (output->state != HIKARU_OUTPUT_ACTIVE && output->state != HIKARU_OUTPUT_DISABLED &&
            output->state != HIKARU_OUTPUT_CREATED) {
            continue;
        }
        profile = hikaru_config_find_output(adapter->config, output->name,
            output->serial[0] != '\0' ? output->serial : NULL);
        if (profile == NULL) {
            continue;
        }
        base = output_base_config(output);
        if (!apply_profile_config(adapter, index, &base, profile, output->state == HIKARU_OUTPUT_CREATED)) {
            if (adapter->failed) {
                return;
            }
            fprintf(stderr, "Hikaru: output %s profile was not applied; this output is unchanged\n",
                output->name);
        }
    }
}

/* First configuration for a panel that just appeared.
 *
 * A designated initializer writes the named fields and zeroes the rest.
 * adaptive_sync stays false until an output profile asks for it. Putting a
 * zero here on a later copy would also turn variable refresh off.
 *
 * Scale outside 0.25..8 is not a size Hikaru can place, so it becomes 1.
 * The test is written as !(scale >= lo && scale <= hi) on purpose: a NaN
 * fails every comparison, so it is rejected too.
 *
 * A block comment does not nest. A } typed after the closing star-slash is
 * real C and ends the function that contains the comment. That used to
 * happen in the caller, and the compiler then treated the rest of hotplug
 * as file scope: mode was unused, and output/adapter were "not in a function". */
static struct hikaru_output_config hotplug_base_config(struct wlr_output *output) {
    struct wlr_output_mode *mode = wlr_output_preferred_mode(output);
    float scale = output->scale;
    if (!(scale >= 0.25f && scale <= 8.0f)) {
        scale = 1.0f;
    }
    return (struct hikaru_output_config){
        .width = mode != NULL ? mode->width : output->width,
        .height = mode != NULL ? mode->height : output->height,
        .refresh_mhz = mode != NULL ? mode->refresh : output->refresh,
        .scale = scale,
        .transform = transform_from_wl(output->transform),
        .enabled = true
    };
}

/* Wayland lists are circular. wl_list_insert(pos, elm) places elm just after
 * pos. outputs.prev is the last element, so inserting after it appends. */
static void listen_to_output(struct hikaru_output_binding *binding) {
    struct wlr_output *output = binding->output;
    binding->frame.notify = handle_frame;
    binding->commit.notify = handle_commit;
    binding->present.notify = handle_present;
    binding->request_state.notify = handle_request_state;
    binding->destroy.notify = handle_destroy;
    wl_signal_add(&output->events.frame, &binding->frame);
    wl_signal_add(&output->events.commit, &binding->commit);
    wl_signal_add(&output->events.present, &binding->present);
    wl_signal_add(&output->events.request_state, &binding->request_state);
    wl_signal_add(&output->events.destroy, &binding->destroy);
    wl_list_insert(binding->adapter->outputs.prev, &binding->link);
}

/* An empty serial must be passed as NULL. hikaru_config_find_output treats
 * a pointer and an empty string differently: only NULL means "no serial". */
static const char *stored_serial(const struct hikaru_output *output) {
    if (output->serial[0] == '\0') {
        return NULL;
    }
    return output->serial;
}

static void activate_hotplug(struct hikaru_output_adapter *adapter,
        struct hikaru_output_binding *binding, struct wlr_output *output) {
    const struct hikaru_output_config config = hotplug_base_config(output);
    const int output_index = hikaru_state_output_index_from_id(adapter->core, binding->output_id);
    const struct hikaru_output_profile *profile = NULL;
    struct hikaru_change_set changes;
    if (output->serial != NULL && output->serial[0] != '\0') {
        hikaru_state_set_output_serial(adapter->core, binding->output_id, output->serial);
    }
    /* A monitor that left with the seat takes back what it had, also what was
     * changed while running; Core has given it its workspace. */
    struct hikaru_output_config before;
    if (output_index >= 0 && hikaru_state_claim_paused_output(adapter->core, binding->output_id, &before)) {
        const struct hikaru_output_profile returned = {
            .has_mode = true, .width = before.width, .height = before.height, .refresh_mhz = before.refresh_mhz,
            .has_position = before.custom_position, .x = before.x, .y = before.y,
            .has_scale = true, .scale = before.scale,
            .has_transform = true, .transform = before.transform,
            .enabled = before.enabled ? 1 : 0,
            .has_adaptive_sync = true, .adaptive_sync = before.adaptive_sync
        };
        if (apply_profile_config(adapter, output_index, &config, &returned, true) || adapter->failed) {
            return;
        }
        fprintf(stderr, "Hikaru: output %s no longer takes the mode it had\n", output->name);
    }
    if (adapter->config != NULL && output_index >= 0) {
        profile = hikaru_config_find_output(adapter->config, output->name,
            stored_serial(&adapter->core->outputs[output_index]));
    }
    /* A profile that commits returns here. A rejected profile falls through
     * to the backend mode. adapter->failed means the session is already
     * stopping, so a second commit would be noise. */
    if (profile != NULL && output_index >= 0 &&
        (apply_profile_config(adapter, output_index, &config, profile, true) || adapter->failed)) {
        return;
    }
    if (profile != NULL) {
        fprintf(stderr, "Hikaru: output %s profile was not applied; using the backend mode\n", output->name);
    }
    if (!hikaru_state_prepare_output(adapter->core, binding->output_id, &config, &changes) ||
        !hikaru_output_reconcile(adapter, &changes)) {
        fprintf(stderr, "Hikaru: output %d not activated; awaiting a valid configuration\n", binding->output_id);
    }
}

static void handle_new_output(struct wl_listener *listener, void *data) {
    /* The listener is a member of the adapter. wl_container_of walks back
     * from the member's address to the start of that struct. It is not a
     * pointer the signal stored for us. */
    struct hikaru_output_adapter *adapter = wl_container_of(listener, adapter, new_output);
    struct wlr_output *output = data;
    struct hikaru_output_binding *binding;
    if (output == NULL || output->non_desktop || adapter->failed) {
        return;
    }
    /* calloc, not malloc: every pointer starts NULL and every counter starts
     * at 0. free(NULL) is defined and does nothing, so the same cleanup works
     * when the allocation itself failed. The || stops before detect_output
     * when binding is NULL, so a failed allocation does not create a Core
     * output that nothing owns. */
    binding = calloc(1, sizeof(*binding));
    if (binding == NULL || !hikaru_state_detect_output(adapter->core, output->name)) {
        free(binding);
        fprintf(stderr, "Hikaru: unable to register output (capacity, identity, or allocation)\n");
        return;
    }
    binding->adapter = adapter;
    binding->output = output;
    binding->output_id = adapter->core->next_output_id - 1;
    /* Init before any failure path. release_binding unlinks these. Removing
     * a link that only points at itself is a no-op; removing one that was
     * never initialised follows garbage. */
    wl_list_init(&binding->link);
    wl_list_init(&binding->frame.link);
    wl_list_init(&binding->commit.link);
    wl_list_init(&binding->present.link);
    wl_list_init(&binding->request_state.link);
    wl_list_init(&binding->destroy.link);
    if (!wlr_output_init_render(output, adapter->allocator, adapter->renderer) ||
        !hikaru_state_create_output(adapter->core, binding->output_id)) {
        fprintf(stderr, "Hikaru: failed to initialize output rendering\n");
        release_binding(binding);
        return;
    }
    binding->scene_output = wlr_scene_output_create(adapter->scene, output);
    float background[4];
    background_color(adapter, background);
    binding->background = wlr_scene_rect_create(&adapter->scene->tree, 1, 1, background);
    if (binding->scene_output == NULL || binding->background == NULL) {
        release_binding(binding);
        return;
    }
    wlr_scene_node_set_enabled(&binding->background->node, false);
    wlr_scene_node_lower_to_bottom(&binding->background->node);
    listen_to_output(binding);
    /* Keep the backend panel orientation. A portrait panel is often a landscape
     * mode plus a 90/270 transform; forcing NORMAL commits the picture sideways.
     * A desktop monitor rotated on a stand does not report that transform.
     * A matching output profile overlays mode, position, scale, transform,
     * enable, adaptive-sync, and workspace onto this base. */
    activate_hotplug(adapter, binding, output);
}

static void handle_backend_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_output_adapter *adapter = wl_container_of(listener, adapter, backend_destroy);
    (void)data;
    wl_list_remove(&adapter->new_output.link);
    wl_list_init(&adapter->new_output.link);
    wl_list_remove(&adapter->backend_destroy.link);
    wl_list_init(&adapter->backend_destroy.link);
}

bool hikaru_output_use_renderer(struct hikaru_output_adapter *adapter,
        struct wlr_allocator *allocator, struct wlr_renderer *renderer) {
    struct hikaru_output_binding *binding;
    adapter->allocator = allocator;
    adapter->renderer = renderer;
    adapter->renderer_changes += 1;
    adapter->renderer_frames = 0;
    wl_list_for_each(binding, &adapter->outputs, link) {
        struct hikaru_box geometry;
        /* The scene's part for an output is made for one renderer: with fences
         * when that has them, and a frame would wait for those forever if the
         * next has none. A new part also draws the whole output. */
        wlr_scene_output_destroy(binding->scene_output);
        binding->scene_output = wlr_output_init_render(binding->output, allocator, renderer) ?
            wlr_scene_output_create(adapter->scene, binding->output) : NULL;
        if (binding->scene_output == NULL) {
            fail_adapter(adapter, "changing the renderer of an output");
            return false;
        }
        if (hikaru_state_output_geometry(adapter->core, binding->output_id, &geometry)) {
            wlr_scene_output_set_position(binding->scene_output, geometry.x, geometry.y);
        }
    }
    return true;
}

bool hikaru_output_set_enabled(struct hikaru_output_adapter *adapter, int output_id, bool enabled) {
    const int index = adapter == NULL ? -1 : hikaru_state_output_index_from_id(adapter->core, output_id);
    struct hikaru_output_config config;
    struct hikaru_change_set changes;
    if (index < 0) {
        return false;
    }
    /* Copy the live configuration, then change only enablement. A handwritten
     * initializer that forgets a field stores zero. adaptive_sync would turn
     * off on the next commit. */
    config = output_base_config(&adapter->core->outputs[index]);
    config.enabled = enabled;
    if (!hikaru_state_prepare_output(adapter->core, output_id, &config, &changes)) {
        return false;
    }
    if (changes.flags == 0) {
        return true;
    }
    return hikaru_output_reconcile(adapter, &changes);
}

bool hikaru_output_set_power(struct hikaru_output_adapter *adapter, int output_id, bool powered) {
    struct hikaru_change_set changes;
    if (adapter == NULL || !hikaru_state_set_output_power(adapter->core, output_id, powered, &changes)) {
        return false;
    }
    if (changes.flags == 0) {
        return true;
    }
    return hikaru_output_reconcile(adapter, &changes);
}

static void handle_power_set_mode(struct wl_listener *listener, void *data) {
    struct hikaru_output_adapter *adapter = wl_container_of(listener, adapter, power_set_mode);
    struct wlr_output_power_v1_set_mode_event *event = data;
    struct hikaru_output_binding *binding;
    if (event == NULL || event->output == NULL) {
        return;
    }
    binding = hikaru_output_binding_from_wlr(adapter, event->output);
    if (binding == NULL) {
        return;
    }
    if (!hikaru_output_set_power(adapter, binding->output_id,
            event->mode == ZWLR_OUTPUT_POWER_V1_MODE_ON)) {
        fprintf(stderr, "Hikaru: output power request for %s was rejected\n", event->output->name);
    }
}

static void handle_power_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_output_adapter *adapter = wl_container_of(listener, adapter, power_destroy);
    (void)data;
    wl_list_remove(&adapter->power_set_mode.link);
    wl_list_init(&adapter->power_set_mode.link);
    wl_list_remove(&adapter->power_destroy.link);
    wl_list_init(&adapter->power_destroy.link);
    adapter->power_manager = NULL;
}

bool hikaru_output_adapter_init(struct hikaru_output_adapter *adapter,
        hikaru_state *core, struct wl_display *display, struct wlr_backend *backend,
        struct wlr_allocator *allocator, struct wlr_renderer *renderer) {
    memset(adapter, 0, sizeof(*adapter));
    adapter->core = core;
    adapter->display = display;
    adapter->allocator = allocator;
    adapter->renderer = renderer;
    wl_list_init(&adapter->outputs);
    wl_signal_init(&adapter->changed);
    wl_signal_init(&adapter->protected_presented);
    wl_list_init(&adapter->new_output.link);
    wl_list_init(&adapter->backend_destroy.link);
    wl_list_init(&adapter->session_active.link);
    wl_list_init(&adapter->session_destroy.link);
    wl_list_init(&adapter->output_apply.link);
    wl_list_init(&adapter->output_test.link);
    wl_list_init(&adapter->output_manager_destroy.link);
    wl_list_init(&adapter->power_set_mode.link);
    wl_list_init(&adapter->power_destroy.link);
    adapter->scene = wlr_scene_create();
    adapter->layout = wlr_output_layout_create(display);
    if (adapter->scene == NULL || adapter->layout == NULL) {
        hikaru_output_adapter_finish(adapter);
        hikaru_output_adapter_destroy_scene(adapter);
        return false;
    }
    adapter->content = wlr_scene_tree_create(&adapter->scene->tree);
    if (adapter->content == NULL) {
        hikaru_output_adapter_finish(adapter);
        hikaru_output_adapter_destroy_scene(adapter);
        return false;
    }
    adapter->new_output.notify = handle_new_output;
    adapter->backend_destroy.notify = handle_backend_destroy;
    wl_signal_add(&backend->events.new_output, &adapter->new_output);
    wl_signal_add(&backend->events.destroy, &adapter->backend_destroy);
    wlr_xdg_output_manager_v1_create(display, adapter->layout);
    adapter->output_manager = wlr_output_manager_v1_create(display);
    if (adapter->output_manager == NULL) {
        hikaru_output_adapter_finish(adapter);
        hikaru_output_adapter_destroy_scene(adapter);
        return false;
    }
    adapter->output_apply.notify = handle_output_apply;
    adapter->output_test.notify = handle_output_test;
    adapter->output_manager_destroy.notify = handle_output_manager_destroy;
    wl_signal_add(&adapter->output_manager->events.apply, &adapter->output_apply);
    wl_signal_add(&adapter->output_manager->events.test, &adapter->output_test);
    wl_signal_add(&adapter->output_manager->events.destroy, &adapter->output_manager_destroy);
    adapter->power_manager = wlr_output_power_manager_v1_create(display);
    if (adapter->power_manager == NULL) {
        hikaru_output_adapter_finish(adapter);
        hikaru_output_adapter_destroy_scene(adapter);
        return false;
    }
    adapter->power_set_mode.notify = handle_power_set_mode;
    adapter->power_destroy.notify = handle_power_destroy;
    wl_signal_add(&adapter->power_manager->events.set_mode, &adapter->power_set_mode);
    wl_signal_add(&adapter->power_manager->events.destroy, &adapter->power_destroy);
    return true;
}

void hikaru_output_adapter_finish(struct hikaru_output_adapter *adapter) {
    if (adapter->night_timer != NULL) {
        wl_event_source_remove(adapter->night_timer);
        adapter->night_timer = NULL;
    }
    wl_list_remove(&adapter->new_output.link);
    wl_list_init(&adapter->new_output.link);
    wl_list_remove(&adapter->backend_destroy.link);
    wl_list_init(&adapter->backend_destroy.link);
    wl_list_remove(&adapter->output_apply.link);
    wl_list_init(&adapter->output_apply.link);
    wl_list_remove(&adapter->output_test.link);
    wl_list_init(&adapter->output_test.link);
    wl_list_remove(&adapter->output_manager_destroy.link);
    wl_list_init(&adapter->output_manager_destroy.link);
    wl_list_remove(&adapter->power_set_mode.link);
    wl_list_init(&adapter->power_set_mode.link);
    wl_list_remove(&adapter->power_destroy.link);
    wl_list_init(&adapter->power_destroy.link);
    adapter->output_manager = NULL;
    adapter->power_manager = NULL;
    unfollow_session(adapter);
    struct hikaru_output_binding *binding, *temporary;
    wl_list_for_each_safe(binding, temporary, &adapter->outputs, link) {
        release_binding(binding);
    }
    if (adapter->layout != NULL) {
        wlr_output_layout_destroy(adapter->layout);
        adapter->layout = NULL;
    }
}

void hikaru_output_adapter_destroy_scene(struct hikaru_output_adapter *adapter) {
    if (adapter->scene != NULL) {
        wlr_scene_node_destroy(&adapter->scene->tree.node);
        adapter->scene = NULL;
        adapter->content = NULL;
    }
}
