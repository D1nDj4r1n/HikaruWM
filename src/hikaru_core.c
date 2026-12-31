/* Policy state. Views, focus, layout, and actions live here. This file does
 * not include wlroots. Adapters call these functions and then reconcile.
 * Reading order: docs/ARC/INTERN-READING.md section 2, then section 5.
 */
#include "hikaru_core.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void hikaru_copy_name(char *dst, size_t dst_size, const char *src) {
    if (dst_size == 0) {
        return;
    }
    snprintf(dst, dst_size, "%s", src ? src : "");
}

static bool hikaru_name_is_valid(const char *name) {
    return name != NULL && name[0] != '\0';
}

static bool hikaru_view_is_valid_index(const struct hikaru_state *state, int index) {
    return index >= 0 && index < state->view_count;
}

static bool hikaru_group_hides_view(const struct hikaru_state *state, const struct hikaru_view *view) {
    if (view->group_id < 0) {
        return false;
    }
    const int group_index = hikaru_state_group_index_from_id(state, view->group_id);
    return group_index >= 0 && state->groups[group_index].hidden;
}

static bool hikaru_view_is_hidden(const struct hikaru_state *state, const struct hikaru_view *view) {
    return !view->mapped || view->minimized || view->scratchpad_stashed ||
        hikaru_group_hides_view(state, view);
}

static void hikaru_clamp_floating(struct hikaru_state *state, struct hikaru_view *view);

/* How much of a floating window stays inside its output's usable area on
 * each axis. The rest may hang over the edge, onto a neighboring output, so
 * the output is not a frame the window is pressed into; this much stays to
 * grab it again (ADR 0022). */
#define HIKARU_FLOAT_GRIP 64

/* Keeps a floating box (x, y relative to the output) reachable: no larger
 * than the usable area, and at least HIKARU_FLOAT_GRIP pixels of it (or all
 * of a smaller window) inside it on each axis. */
static void hikaru_float_reachable(struct hikaru_box usable, struct hikaru_box output,
        int *x, int *y, int *width, int *height) {
    if (*width > usable.width) {
        *width = usable.width;
    }
    if (*height > usable.height) {
        *height = usable.height;
    }
    const int origin_x = usable.x - output.x;
    const int origin_y = usable.y - output.y;
    const int grip_x = *width < HIKARU_FLOAT_GRIP ? *width : HIKARU_FLOAT_GRIP;
    const int grip_y = *height < HIKARU_FLOAT_GRIP ? *height : HIKARU_FLOAT_GRIP;
    if (*x > origin_x + usable.width - grip_x) {
        *x = origin_x + usable.width - grip_x;
    }
    if (*x < origin_x - *width + grip_x) {
        *x = origin_x - *width + grip_x;
    }
    if (*y > origin_y + usable.height - grip_y) {
        *y = origin_y + usable.height - grip_y;
    }
    if (*y < origin_y - *height + grip_y) {
        *y = origin_y - *height + grip_y;
    }
}

static bool hikaru_boxes_overlap(struct hikaru_box a, struct hikaru_box b) {
    return a.width > 0 && a.height > 0 && b.width > 0 && b.height > 0 &&
        (int64_t)a.x < (int64_t)b.x + b.width && (int64_t)b.x < (int64_t)a.x + a.width &&
        (int64_t)a.y < (int64_t)b.y + b.height && (int64_t)b.y < (int64_t)a.y + a.height;
}

int hikaru_state_view_index_from_id(const struct hikaru_state *state, int view_id) {
    if (state == NULL || state->view_count < 0 || state->view_count > HIKARU_MAX_VIEWS || view_id < 0) {
        return -1;
    }
    for (int index = 0; index < state->view_count; ++index) {
        if (state->views[index].id == view_id) {
            return index;
        }
    }
    return -1;
}

bool hikaru_output_config_is_valid(const struct hikaru_output_config *config) {
    return config != NULL && config->width > 0 && config->height > 0 &&
        config->refresh_mhz >= 0 && isfinite(config->scale) &&
        config->scale >= 0.25f && config->scale <= 8.0f &&
        config->transform >= HIKARU_TRANSFORM_NORMAL && config->transform <= HIKARU_TRANSFORM_FLIPPED_270 &&
        (double)config->width / config->scale >= 1 && (double)config->height / config->scale >= 1 &&
        (double)config->width / config->scale <= INT_MAX / HIKARU_MAX_OUTPUTS &&
        (double)config->height / config->scale <= INT_MAX / HIKARU_MAX_OUTPUTS &&
        (!config->custom_position || (config->x >= -32768 && config->x <= 32767 &&
            config->y >= -32768 && config->y <= 32767));
}

static struct hikaru_output_config hikaru_output_current_config(const struct hikaru_output *output) {
    return (struct hikaru_output_config){
        .width = output->width, .height = output->height,
        .refresh_mhz = output->refresh_mhz, .scale = output->scale,
        .transform = output->transform,
        .enabled = output->state == HIKARU_OUTPUT_ACTIVE ||
            (output->state == HIKARU_OUTPUT_RECONFIGURING && output->previous_state == HIKARU_OUTPUT_ACTIVE),
        .x = output->layout_x, .y = output->layout_y,
        .custom_position = output->layout_explicit,
        .adaptive_sync = output->adaptive_sync
    };
}

static bool hikaru_output_logical_size(const struct hikaru_output_config *config, int *width, int *height) {
    const bool rotated = config->transform % 2 != 0;
    *width = (int)((double)(rotated ? config->height : config->width) / config->scale);
    *height = (int)((double)(rotated ? config->width : config->height) / config->scale);
    return *width >= 1 && *height >= 1;
}

static int hikaru_workspace_sheet_count(const struct hikaru_state *state, int workspace_index) {
    int count = 0;
    for (int index = 0; index < state->sheet_count; ++index) {
        if (state->sheets[index].workspace_index == workspace_index) {
            count += 1;
        }
    }
    return count;
}

static int hikaru_first_sheet(const struct hikaru_state *state, int workspace_index) {
    for (int index = 0; index < state->sheet_count; ++index) {
        if (state->sheets[index].workspace_index == workspace_index) {
            return index;
        }
    }
    return -1;
}

int hikaru_state_first_sheet(const struct hikaru_state *state, int workspace_index) {
    if (state == NULL || workspace_index < 0 || workspace_index >= state->workspace_count) {
        return -1;
    }
    return hikaru_first_sheet(state, workspace_index);
}

int hikaru_state_sheet_ordinal(const struct hikaru_state *state, int workspace_index, int ordinal) {
    if (state == NULL || workspace_index < 0 || workspace_index >= state->workspace_count || ordinal < 0) {
        return -1;
    }
    int seen = 0;
    for (int index = 0; index < state->sheet_count; ++index) {
        if (state->sheets[index].workspace_index == workspace_index) {
            if (seen == ordinal) {
                return index;
            }
            seen += 1;
        }
    }
    return -1;
}

int hikaru_state_group_index_from_id(const struct hikaru_state *state, int group_id) {
    if (state == NULL || group_id < 0 || state->group_count < 0 || state->group_count > HIKARU_MAX_GROUPS) {
        return -1;
    }
    for (int index = 0; index < state->group_count; ++index) {
        if (state->groups[index].id == group_id) {
            return index;
        }
    }
    return -1;
}

static int hikaru_unused_enabled_workspace(const struct hikaru_state *state, int skip_index) {
    for (int workspace = 0; workspace < state->workspace_count; ++workspace) {
        /* A workspace without a sheet cannot be shown. */
        bool used = hikaru_first_sheet(state, workspace) < 0;
        for (int index = 0; index < state->output_count; ++index) {
            if (index == skip_index || !hikaru_output_current_config(&state->outputs[index]).enabled) {
                continue;
            }
            if (state->outputs[index].workspace_index == workspace) {
                used = true;
                break;
            }
        }
        if (!used) {
            return workspace;
        }
    }
    return -1;
}

static void hikaru_claim_unique_enabled_workspace(struct hikaru_state *state, int output_index) {
    const int workspace = state->outputs[output_index].workspace_index;
    for (int index = 0; index < state->output_count; ++index) {
        if (index == output_index || !hikaru_output_current_config(&state->outputs[index]).enabled) {
            continue;
        }
        if (state->outputs[index].workspace_index != workspace) {
            continue;
        }
        const int unused = hikaru_unused_enabled_workspace(state, output_index);
        if (unused >= 0) {
            state->outputs[output_index].workspace_index = unused;
        }
        return;
    }
}

static int hikaru_active_sheet_for_workspace(const struct hikaru_state *state, int workspace_index);

/* The entry of an output the seat's pause took away and that has not
 * returned, or -1. */
static int hikaru_paused_output_index(const struct hikaru_state *state, const char *name) {
    for (int index = 0; index < state->seat_pause.output_count; ++index) {
        const struct hikaru_paused_output *output = &state->seat_pause.outputs[index];
        if (output->progress != HIKARU_PAUSED_OUTPUT_RETURNED && strcmp(output->name, name) == 0) {
            return index;
        }
    }
    return -1;
}

/* Where an output stood among the others before the pause. */
static int hikaru_paused_output_rank(const struct hikaru_state *state, const char *name) {
    for (int index = 0; index < state->seat_pause.output_count; ++index) {
        if (strcmp(state->seat_pause.outputs[index].name, name) == 0) {
            return index;
        }
    }
    return HIKARU_MAX_OUTPUTS;
}

static bool hikaru_workspace_awaits_output(const struct hikaru_state *state, int workspace_index) {
    for (int index = 0; index < state->seat_pause.output_count; ++index) {
        const struct hikaru_paused_output *output = &state->seat_pause.outputs[index];
        if (output->progress == HIKARU_PAUSED_OUTPUT_AWAITED && output->workspace_index == workspace_index) {
            return true;
        }
    }
    return false;
}

static void hikaru_repair_output_focus(struct hikaru_state *state) {
    if (state->seat_pause.active) {
        /* Outputs are being taken away or announced one by one. Moving the
         * focus or a workspace at each step would lose where they were. */
        if (state->focus.view_index >= 0) {
            state->views[state->focus.view_index].focused = false;
        }
        state->focus.view_index = -1;
        state->focus.output_id = -1;
        return;
    }
    int selected = hikaru_state_output_index_from_id(state, state->focus.output_id);
    const bool preserved = selected >= 0 && hikaru_output_current_config(&state->outputs[selected]).enabled;
    if (!preserved) {
        selected = -1;
        int fallback = -1;
        for (int index = 0; index < state->output_count; ++index) {
            if (!hikaru_output_current_config(&state->outputs[index]).enabled) {
                continue;
            }
            if (fallback < 0) {
                fallback = index;
            }
            if (state->outputs[index].workspace_index == state->focus.workspace_index) {
                selected = index;
                break;
            }
        }
        if (selected < 0 && fallback >= 0) {
            selected = fallback;
            if (!hikaru_workspace_awaits_output(state, state->focus.workspace_index)) {
                state->outputs[selected].workspace_index = state->focus.workspace_index;
            }
        }
    }
    if (selected < 0) {
        hikaru_state_set_focus(state, state->focus.workspace_index, state->focus.sheet_index, -1);
        return;
    }
    const int workspace_index = state->outputs[selected].workspace_index;
    int sheet_index = state->focus.sheet_index;
    if (state->sheets[sheet_index].workspace_index != workspace_index) {
        sheet_index = hikaru_active_sheet_for_workspace(state, workspace_index);
    }
    state->focus.output_id = state->outputs[selected].id;
    if (state->lock != HIKARU_LOCK_NORMAL) {
        /* No window has the focus until the unlock, which restores it. */
        hikaru_state_set_focus(state, workspace_index, sheet_index, -1);
        return;
    }
    int view_index = state->focus.view_index;
    if (view_index >= 0 && (hikaru_view_is_hidden(state, &state->views[view_index]) ||
        state->views[view_index].workspace_index != workspace_index ||
        state->views[view_index].sheet_index != sheet_index)) {
        view_index = -1;
    }
    if (view_index < 0 && (!preserved || workspace_index != state->focus.workspace_index)) {
        /* The window that had the focus there, else the first. */
        view_index = hikaru_state_view_index_from_id(state, state->sheets[sheet_index].last_view_id);
        if (view_index >= 0 && (hikaru_view_is_hidden(state, &state->views[view_index]) ||
            state->views[view_index].workspace_index != workspace_index ||
            state->views[view_index].sheet_index != sheet_index)) {
            view_index = -1;
        }
        for (int index = 0; view_index < 0 && index < state->view_count; ++index) {
            if (!hikaru_view_is_hidden(state, &state->views[index]) &&
                state->views[index].workspace_index == workspace_index &&
                state->views[index].sheet_index == sheet_index) {
                view_index = index;
            }
        }
    }
    hikaru_state_set_focus(state, workspace_index, sheet_index, view_index);
}

void hikaru_state_init(struct hikaru_state *state) {
    if (state == NULL) {
        return;
    }

    memset(state, 0, sizeof(*state));
    state->input.pointer_surface_id = -1;
    state->input.grab_view_id = -1;
    state->scratchpad_return_id = -1;
    state->scratchpad_recent_id = -1;
    state->clipboard_return_id = -1;
    state->focus_return_id = -1;
    state->workspace_return_index = -1;
    state->night_light_from = 20 * 60;
    state->night_light_to = 6 * 60;
    state->night_light_temperature = 4000;
    state->appearance.resize_edge_px = 4;
    state->workspace_count = 1;
    state->sheet_count = 1;
    state->next_stack_rank = 1;
    state->mode = HIKARU_MODE_NORMAL;
    state->lock = HIKARU_LOCK_NORMAL;
    state->security.session_contents_exposed = true;
    hikaru_copy_name(state->workspaces[0].name, sizeof(state->workspaces[0].name), "default");
    state->workspaces[0].id = 0;
    state->workspaces[0].last_sheet_index = 0;
    hikaru_copy_name(state->sheets[0].name, sizeof(state->sheets[0].name), "default");
    state->sheets[0].workspace_index = 0;
    state->sheets[0].id = 0;
    state->sheets[0].last_view_id = -1;
    state->sheets[0].layout = HIKARU_LAYOUT_GRID;
    state->sheets[0].grid_anchor_id = -1;
    state->focus.output_id = -1;
    state->focus.workspace_index = 0;
    state->focus.sheet_index = 0;
    state->focus.view_index = -1;
}

/* ---- clipboards: one for this system, one for each jail ---- */

static int hikaru_clipboard_index(const struct hikaru_state *state, const char *jail) {
    for (int index = 0; index < state->clipboard_count; ++index) {
        if (strcmp(state->clipboards[index].jail, jail) == 0) {
            return index;
        }
    }
    return -1;
}

static bool hikaru_clipboard_is_empty(const struct hikaru_clipboard *clipboard) {
    return clipboard->owner[HIKARU_SELECTION_CLIPBOARD] == HIKARU_SELECTION_NONE &&
        clipboard->owner[HIKARU_SELECTION_PRIMARY] == HIKARU_SELECTION_NONE;
}

static bool hikaru_place_has_client(const struct hikaru_state *state, const char *jail) {
    for (int index = 0; index < state->client_count; ++index) {
        if (strcmp(state->clients[index].jail, jail) == 0) {
            return true;
        }
    }
    return false;
}

int hikaru_state_selection_owner(const struct hikaru_state *state, enum hikaru_selection selection,
        const char *jail) {
    const int index = hikaru_clipboard_index(state, jail != NULL ? jail : "");
    return index >= 0 ? state->clipboards[index].owner[selection] : HIKARU_SELECTION_NONE;
}

/* Every entry is of a place with a client, so there is always room. */
static void hikaru_clipboard_set_owner(struct hikaru_state *state, enum hikaru_selection selection,
        const char *jail, int owner) {
    int index = hikaru_clipboard_index(state, jail);
    if (index < 0) {
        if (owner == HIKARU_SELECTION_NONE) {
            return;
        }
        index = state->clipboard_count++;
        state->clipboards[index] = (struct hikaru_clipboard){
            .owner = { HIKARU_SELECTION_NONE, HIKARU_SELECTION_NONE }
        };
        hikaru_copy_name(state->clipboards[index].jail, sizeof(state->clipboards[index].jail), jail);
    }
    state->clipboards[index].owner[selection] = owner;
    if (hikaru_clipboard_is_empty(&state->clipboards[index])) {
        state->clipboards[index] = state->clipboards[--state->clipboard_count];
        memset(&state->clipboards[state->clipboard_count], 0, sizeof(state->clipboards[0]));
    }
}

bool hikaru_state_is_valid(const struct hikaru_state *state) {
    if (state == NULL) {
        return false;
    }

    if (state->workspace_count < 1 || state->workspace_count > HIKARU_MAX_WORKSPACES) {
        return false;
    }

    if (state->sheet_count < 1 || state->sheet_count > HIKARU_MAX_SHEETS) {
        return false;
    }

    if (state->view_count < 0 || state->view_count > HIKARU_MAX_VIEWS || state->next_view_id < 0) {
        return false;
    }

    if (state->output_count < 0 || state->output_count > HIKARU_MAX_OUTPUTS || state->next_output_id < 0) {
        return false;
    }

    if (state->seat_pause.output_count < 0 || state->seat_pause.output_count > HIKARU_MAX_OUTPUTS) {
        return false;
    }
    for (int index = 0; index < state->seat_pause.output_count; ++index) {
        const struct hikaru_paused_output *output = &state->seat_pause.outputs[index];
        if (output->workspace_index < 0 || output->workspace_index >= state->workspace_count ||
            output->progress < HIKARU_PAUSED_OUTPUT_AWAITED || output->progress > HIKARU_PAUSED_OUTPUT_RETURNED) {
            return false;
        }
    }

    if (state->mark_count < 0 || state->mark_count > HIKARU_MAX_MARKS) {
        return false;
    }
    if (state->group_count < 0 || state->group_count > HIKARU_MAX_GROUPS || state->next_group_id < 0 ||
        state->next_stack_rank < 0) {
        return false;
    }
    if (state->mode < HIKARU_MODE_NORMAL || state->mode > HIKARU_MODE_OVERVIEW ||
        state->lock < HIKARU_LOCK_NORMAL || state->lock > HIKARU_LOCK_UNLOCKING) {
        return false;
    }
    if (state->appearance.resize_edge_px < 0 || state->appearance.resize_edge_px > 32 ||
        state->appearance.animation_ms < 0 || state->appearance.animation_ms > 1000 ||
        state->blur < HIKARU_BLUR_OFF || state->blur > HIKARU_BLUR_DIM ||
        (state->gamma_temperature != 0 &&
            (state->gamma_temperature < 1000 || state->gamma_temperature > 25000)) ||
        state->night_light_from < 0 || state->night_light_from > 1439 ||
        state->night_light_to < 0 || state->night_light_to > 1439 ||
        state->night_light_from == state->night_light_to ||
        state->night_light_temperature < 1000 || state->night_light_temperature > 25000) {
        return false;
    }
    if (state->idle.lock_after < 0 || state->idle.lock_after > HIKARU_IDLE_MAX_SECONDS ||
        state->idle.lock_limit < 0 || state->idle.lock_limit > HIKARU_IDLE_MAX_SECONDS ||
        (state->idle.lock_limit != 0 && state->idle.lock_limit < state->idle.lock_after)) {
        return false;
    }
    if (state->scratchpad_return_id < -1 ||
        (state->scratchpad_return_id >= 0 &&
            hikaru_state_view_index_from_id(state, state->scratchpad_return_id) < 0) ||
        state->scratchpad_recent_id < -1 ||
        (state->scratchpad_recent_id >= 0 &&
            hikaru_state_view_index_from_id(state, state->scratchpad_recent_id) < 0) ||
        state->clipboard_return_id < -1 || (state->clipboard_return_id >= 0 &&
            hikaru_state_view_index_from_id(state, state->clipboard_return_id) < 0) ||
        state->focus_return_id < -1 ||
        (state->focus_return_id >= 0 &&
            hikaru_state_view_index_from_id(state, state->focus_return_id) < 0) ||
        state->workspace_return_index < -1 ||
        state->workspace_return_index >= state->workspace_count) {
        return false;
    }
    if (state->shortcut_inhibit < HIKARU_SHORTCUT_INHIBIT_ON ||
        state->shortcut_inhibit > HIKARU_SHORTCUT_INHIBIT_OFF ||
        state->launch_focus < 0 || state->launch_focus > HIKARU_LAUNCH_FOCUS_MAX ||
        state->window_rule_count < 0 || state->window_rule_count > HIKARU_MAX_WINDOW_RULES) {
        return false;
    }
    for (int index = 0; index < state->window_rule_count; ++index) {
        const struct hikaru_window_rule *rule = &state->window_rules[index];
        if (rule->sheet_ordinal < -1 ||
            rule->sheet_ordinal >= HIKARU_MAX_SHEETS_PER_WORKSPACE ||
            rule->arrangement < HIKARU_RULE_ARRANGE_UNSET ||
            rule->arrangement > HIKARU_RULE_ARRANGE_FLOATING ||
            rule->type < HIKARU_RULE_TYPE_ANY || rule->type > HIKARU_RULE_TYPE_DIALOG) {
            return false;
        }
    }
    if (state->jail_count < 0 || state->jail_count > HIKARU_MAX_JAILS) {
        return false;
    }
    for (int index = 0; index < state->jail_count; ++index) {
        for (int other = 0; other < index; ++other) {
            if (strcmp(state->jails[index].name, state->jails[other].name) == 0) {
                return false;
            }
        }
        if (state->jails[index].name[0] == '\0') {
            return false;
        }
    }
    if (state->security.capture_advertised || state->security.capture < HIKARU_CAPTURE_ANY ||
        state->security.capture > HIKARU_CAPTURE_OFF) {
        return false;
    }
    if (state->appearance.border_px < 0 || state->appearance.border_px > 32 ||
        state->appearance.gap_inner < 0 || state->appearance.gap_inner > 256 ||
        state->appearance.gap_outer < 0 || state->appearance.gap_outer > 256) {
        return false;
    }
    if ((state->lock == HIKARU_LOCK_NORMAL) != state->security.session_contents_exposed) {
        return false;
    }
    if (state->input.keyboard_count < 0 || state->input.keyboard_count > 64 ||
        state->input.pointer_count < 0 || state->input.pointer_count > 64 ||
        state->input.touch_count < 0 || state->input.touch_count > 64 ||
        !isfinite(state->input.pointer_x) || !isfinite(state->input.pointer_y) || state->input.pressed_key_count > 32 ||
        (state->input.pointer_surface_id != -1 &&
         hikaru_state_surface_index_from_id(state, state->input.pointer_surface_id) < 0)) {
        return false;
    }
    if (state->client_count < 0 || state->client_count > HIKARU_MAX_CLIENTS ||
        state->surface_count < 0 || state->surface_count > HIKARU_MAX_SURFACES ||
        state->next_client_id < 0 || state->next_surface_id < 0) {
        return false;
    }
    for (int index = 0; index < state->client_count; ++index) {
        const int client_id = state->clients[index].id;
        if (client_id < 0 || client_id >= state->next_client_id ||
            hikaru_state_client_index_from_id(state, client_id) != index ||
            state->clients[index].phase < HIKARU_CLIENT_CONNECTING ||
            state->clients[index].phase > HIKARU_CLIENT_DESTROYING) {
            return false;
        }
    }
    if (state->clipboard_count < 0 || state->clipboard_count > HIKARU_MAX_CLIENTS) {
        return false;
    }
    for (int index = 0; index < state->clipboard_count; ++index) {
        const struct hikaru_clipboard *clipboard = &state->clipboards[index];
        if (hikaru_clipboard_index(state, clipboard->jail) != index || !hikaru_place_has_client(state, clipboard->jail) ||
            hikaru_clipboard_is_empty(clipboard)) {
            return false;
        }
        for (int selection = 0; selection < HIKARU_SELECTION_COUNT; ++selection) {
            const int owner = clipboard->owner[selection];
            const int client = hikaru_state_client_index_from_id(state, owner);
            if (owner != HIKARU_SELECTION_NONE && owner != HIKARU_SELECTION_KEPT &&
                (client < 0 || strcmp(state->clients[client].jail, clipboard->jail) != 0)) {
                return false;
            }
        }
    }
    if (state->carry.phase < HIKARU_CARRY_NONE || state->carry.phase > HIKARU_CARRY_GIVEN ||
        (state->carry.phase == HIKARU_CARRY_TAKEN && state->carry.length <= 0) ||
        (state->carry.phase != HIKARU_CARRY_NONE && state->lock != HIKARU_LOCK_NORMAL)) {
        return false;
    }
    for (int index = 0; index < state->surface_count; ++index) {
        const struct hikaru_surface_node *surface = &state->surfaces[index];
        struct hikaru_surface_tree tree;
        if (surface->id < 0 || surface->id >= state->next_surface_id ||
            hikaru_state_surface_index_from_id(state, surface->id) != index ||
            hikaru_state_client_index_from_id(state, surface->client_id) < 0 ||
            surface->role < HIKARU_SURFACE_NONE || surface->role > HIKARU_SURFACE_SUBSURFACE ||
            surface->phase < HIKARU_SURFACE_CREATED || surface->phase > HIKARU_SURFACE_UNMAPPED ||
            !hikaru_state_surface_tree(state, surface->id, &tree)) {
            return false;
        }
        if ((surface->role == HIKARU_SURFACE_NONE || surface->role == HIKARU_SURFACE_TOPLEVEL) && surface->parent_id != -1) {
            return false;
        }
        if (surface->phase == HIKARU_SURFACE_MAPPED && surface->parent_id < 0 &&
            (surface->role == HIKARU_SURFACE_POPUP || surface->role == HIKARU_SURFACE_SUBSURFACE)) {
            return false;
        }
    }

    if (state->focus.workspace_index < 0 || state->focus.workspace_index >= state->workspace_count) {
        return false;
    }

    if (state->focus.sheet_index < 0 || state->focus.sheet_index >= state->sheet_count) {
        return false;
    }

    if (state->focus.view_index < -1 || state->focus.view_index >= state->view_count) {
        return false;
    }
    if (state->focus.output_id < -1 ||
        state->sheets[state->focus.sheet_index].workspace_index != state->focus.workspace_index) {
        return false;
    }
    if (state->focus.view_index >= 0) {
        const struct hikaru_view *focused = &state->views[state->focus.view_index];
        if (hikaru_view_is_hidden(state, focused) || focused->workspace_index != state->focus.workspace_index ||
            focused->sheet_index != state->focus.sheet_index) {
            return false;
        }
    }

    for (int i = 0; i < state->sheet_count; ++i) {
        if (state->sheets[i].workspace_index < 0 || state->sheets[i].workspace_index >= state->workspace_count ||
            state->sheets[i].layout < HIKARU_LAYOUT_SPLIT || state->sheets[i].layout > HIKARU_LAYOUT_SCROLL ||
            (state->sheets[i].last_view_id != -1 &&
             hikaru_state_view_index_from_id(state, state->sheets[i].last_view_id) < 0)) {
            return false;
        }
    }
    for (int i = 0; i < state->workspace_count; ++i) {
        const int last = state->workspaces[i].last_sheet_index;
        if (last == -1) {
            if (hikaru_first_sheet(state, i) >= 0) {
                return false;
            }
        } else if (last < 0 || last >= state->sheet_count || state->sheets[last].workspace_index != i) {
            return false;
        }
        if (hikaru_workspace_sheet_count(state, i) > HIKARU_MAX_SHEETS_PER_WORKSPACE) {
            return false;
        }
    }
    for (int i = 0; i < state->group_count; ++i) {
        const struct hikaru_group *group = &state->groups[i];
        if (group->id < 0 || group->id >= state->next_group_id ||
            hikaru_state_group_index_from_id(state, group->id) != i || !hikaru_name_is_valid(group->name)) {
            return false;
        }
    }

    for (int i = 0; i < state->view_count; ++i) {
        const struct hikaru_view *view = &state->views[i];
        if (view->id < 0 || view->id >= state->next_view_id ||
            hikaru_state_view_index_from_id(state, view->id) != i) {
            return false;
        }
        if (view->surface_id >= 0) {
            const int surface_index = hikaru_state_surface_index_from_id(state, view->surface_id);
            if (surface_index < 0 || state->surfaces[surface_index].role != HIKARU_SURFACE_TOPLEVEL ||
                view->mapped != (state->surfaces[surface_index].phase == HIKARU_SURFACE_MAPPED)) {
                return false;
            }
            for (int previous = 0; previous < i; ++previous) {
                if (state->views[previous].surface_id == view->surface_id) {
                    return false;
                }
            }
        } else if (view->surface_id != -1) {
            return false;
        }
        if (view->parent_view_id != -1 && (view->parent_view_id == view->id ||
            hikaru_state_view_index_from_id(state, view->parent_view_id) < 0)) {
            return false;
        }
        if (view->group_id != -1 && hikaru_state_group_index_from_id(state, view->group_id) < 0) {
            return false;
        }
        if ((view->scratchpad_stashed && !view->scratchpad_member) ||
            view->arrangement < HIKARU_ARRANGE_TILED || view->arrangement > HIKARU_ARRANGE_FULLSCREEN ||
            view->restored_arrangement < HIKARU_ARRANGE_TILED ||
            view->restored_arrangement > HIKARU_ARRANGE_FLOATING ||
            view->stack_rank < 0 || view->content_type < 0 || view->content_type > 3 ||
            view->rule_match_score < -1) {
            return false;
        }
        if (view->workspace_index < 0 || view->workspace_index >= state->workspace_count ||
            view->sheet_index < 0 || view->sheet_index >= state->sheet_count ||
            state->sheets[view->sheet_index].workspace_index != view->workspace_index ||
            view->focused != (state->focus.view_index == i)) {
            return false;
        }
    }

    bool active_output = false;
    for (int i = 0; i < state->output_count; ++i) {
        const struct hikaru_output *output = &state->outputs[i];
        if (output->id < 0 || output->id >= state->next_output_id ||
            hikaru_state_output_index_from_id(state, output->id) != i) {
            return false;
        }
        if (output->workspace_index < 0 || output->workspace_index >= state->workspace_count ||
            hikaru_first_sheet(state, output->workspace_index) < 0 ||
            output->state < HIKARU_OUTPUT_DETECTED || output->state >= HIKARU_OUTPUT_DESTROYED) {
            return false;
        }
        const struct hikaru_output_config current = hikaru_output_current_config(output);
        active_output = active_output || current.enabled;
        if ((output->state == HIKARU_OUTPUT_ACTIVE || output->state == HIKARU_OUTPUT_DISABLED ||
             output->state == HIKARU_OUTPUT_RECONFIGURING) && !hikaru_output_config_is_valid(&current)) {
            return false;
        }
        if (output->state == HIKARU_OUTPUT_CONFIGURED || output->state == HIKARU_OUTPUT_RECONFIGURING) {
            if (!hikaru_output_config_is_valid(&output->pending) || output->config_serial == 0 ||
                (output->state == HIKARU_OUTPUT_CONFIGURED && output->previous_state != HIKARU_OUTPUT_CREATED) ||
                (output->state == HIKARU_OUTPUT_RECONFIGURING &&
                 output->previous_state != HIKARU_OUTPUT_ACTIVE && output->previous_state != HIKARU_OUTPUT_DISABLED)) {
                return false;
            }
        }
    }
    if (state->focus.output_id >= 0) {
        const int index = hikaru_state_output_index_from_id(state, state->focus.output_id);
        if (index < 0 || !hikaru_output_current_config(&state->outputs[index]).enabled ||
            state->outputs[index].workspace_index != state->focus.workspace_index) {
            return false;
        }
    } else if (active_output && !state->seat_pause.active) {
        return false;
    }

    for (int i = 0; i < state->mark_count; ++i) {
        const struct hikaru_mark *mark = &state->marks[i];
        if (!mark->valid || hikaru_state_view_index_from_id(state, mark->view_id) < 0) {
            return false;
        }
    }

    return true;
}

int hikaru_state_client_index_from_id(const struct hikaru_state *state, int client_id) {
    if (state == NULL || client_id < 0 || state->client_count < 0 || state->client_count > HIKARU_MAX_CLIENTS) {
        return -1;
    }
    for (int index = 0; index < state->client_count; ++index) {
        if (state->clients[index].id == client_id) {
            return index;
        }
    }
    return -1;
}

int hikaru_state_surface_index_from_id(const struct hikaru_state *state, int surface_id) {
    if (state == NULL || surface_id < 0 || state->surface_count < 0 || state->surface_count > HIKARU_MAX_SURFACES) {
        return -1;
    }
    for (int index = 0; index < state->surface_count; ++index) {
        if (state->surfaces[index].id == surface_id) {
            return index;
        }
    }
    return -1;
}

/* Who takes a place in a shared table, for the limits below. */
struct hikaru_table_use {
    int jailed;
    int locker;
    int all;
};

/* Whether one more entry of this client fits. */
static bool hikaru_table_has_room(const struct hikaru_table_use *use, const struct hikaru_client *client,
        int size, int reserved) {
    if (client->locker) {
        return use->all < size;
    }
    return use->all - use->locker < size - reserved && use->all < size &&
        (client->jail[0] == '\0' || use->jailed < size / 2);
}

static void hikaru_table_count(struct hikaru_table_use *use, const struct hikaru_client *client) {
    use->all += 1;
    use->jailed += client != NULL && client->jail[0] != '\0' ? 1 : 0;
    use->locker += client != NULL && client->locker ? 1 : 0;
}

static int hikaru_connect(struct hikaru_state *state, const char *jail, bool locker) {
    if (state == NULL || state->client_count < 0 || state->client_count >= HIKARU_MAX_CLIENTS ||
        state->next_client_id < 0 || state->next_client_id == INT_MAX) {
        return -1;
    }
    struct hikaru_client client = { .phase = HIKARU_CLIENT_CONNECTING, .locker = locker };
    hikaru_copy_name(client.jail, sizeof(client.jail), jail);
    struct hikaru_table_use use = {0};
    for (int index = 0; index < state->client_count; ++index) {
        hikaru_table_count(&use, &state->clients[index]);
    }
    if (!hikaru_table_has_room(&use, &client, HIKARU_MAX_CLIENTS, HIKARU_LOCKER_CLIENTS)) {
        return -1;
    }
    client.id = state->next_client_id++;
    /* The user starts programs on this system, not in a jail. One that happens
     * to connect just then must not get the keyboard for it. */
    if (client.jail[0] == '\0' && !locker && state->launch_focus > 0) {
        state->launch_focus -= 1;
        client.focus_on_map = true;
    }
    state->clients[state->client_count++] = client;
    return client.id;
}

int hikaru_state_connect_client(struct hikaru_state *state) {
    return hikaru_connect(state, "", false);
}

int hikaru_state_connect_jailed(struct hikaru_state *state, const char *jail) {
    return jail != NULL && jail[0] != '\0' ? hikaru_connect(state, jail, false) : -1;
}

int hikaru_state_connect_locker(struct hikaru_state *state) {
    return hikaru_connect(state, "", true);
}

void hikaru_jail_label(char label[HIKARU_NAME_LEN], const char *socket_jail, enum hikaru_peer_place place,
        const char *kernel_jail) {
    const char *name = socket_jail != NULL ? socket_jail : place == HIKARU_PEER_HERE ? "" : HIKARU_JAIL_UNKNOWN;
    if (place == HIKARU_PEER_JAILED && kernel_jail != NULL && kernel_jail[0] != '\0') {
        name = kernel_jail;
    }
    hikaru_copy_name(label, HIKARU_NAME_LEN, name);
}

const char *hikaru_state_client_jail(const struct hikaru_state *state, int client_id) {
    const int index = hikaru_state_client_index_from_id(state, client_id);
    return index >= 0 && state->clients[index].jail[0] != '\0' ? state->clients[index].jail : NULL;
}

const char *hikaru_state_view_jail(const struct hikaru_state *state, int view_id) {
    const int view = hikaru_state_view_index_from_id(state, view_id);
    const int surface = view >= 0 ? hikaru_state_surface_index_from_id(state, state->views[view].surface_id) : -1;
    return surface >= 0 ? hikaru_state_client_jail(state, state->surfaces[surface].client_id) : NULL;
}

bool hikaru_state_view_may_take_focus(const struct hikaru_state *state, int view_id) {
    if (hikaru_state_view_index_from_id(state, view_id) < 0) {
        return false;
    }
    const char *jail = hikaru_state_view_jail(state, view_id);
    if (jail == NULL) {
        return true;
    }
    /* Nor behind a lock: the first thing after it could be a false one. */
    if (state->lock != HIKARU_LOCK_NORMAL) {
        return false;
    }
    if (state->focus.view_index < 0) {
        return true;
    }
    const char *focused = hikaru_state_view_jail(state, state->views[state->focus.view_index].id);
    return focused != NULL && strcmp(jail, focused) == 0;
}

struct hikaru_color hikaru_state_jail_color(const struct hikaru_state *state, const char *jail) {
    struct hikaru_color color = state->appearance.urgent;
    size_t longest = 0;
    for (int index = 0; index < state->jail_count; ++index) {
        const size_t length = strlen(state->jails[index].name);
        if (length > longest && strncmp(state->jails[index].name, jail, length) == 0 &&
            (jail[length] == '\0' || jail[length] == '.')) {
            longest = length;
            color = state->jails[index].color;
        }
    }
    return color;
}

int hikaru_state_create_surface(struct hikaru_state *state, int client_id) {
    const int owner = hikaru_state_client_index_from_id(state, client_id);
    if (owner < 0 || state->surface_count < 0 ||
        state->surface_count >= HIKARU_MAX_SURFACES || state->next_surface_id < 0 || state->next_surface_id == INT_MAX) {
        return -1;
    }
    struct hikaru_table_use use = {0};
    for (int index = 0; index < state->surface_count; ++index) {
        const int other = hikaru_state_client_index_from_id(state, state->surfaces[index].client_id);
        hikaru_table_count(&use, other >= 0 ? &state->clients[other] : NULL);
    }
    if (!hikaru_table_has_room(&use, &state->clients[owner], HIKARU_MAX_SURFACES, HIKARU_LOCKER_SURFACES)) {
        return -1;
    }
    const int surface_id = state->next_surface_id++;
    state->surfaces[state->surface_count++] = (struct hikaru_surface_node){
        .id = surface_id, .client_id = client_id, .parent_id = -1,
        .role = HIKARU_SURFACE_NONE, .phase = HIKARU_SURFACE_CREATED
    };
    const int client_index = hikaru_state_client_index_from_id(state, client_id);
    if (client_index >= 0) {
        if (state->clients[client_index].phase == HIKARU_CLIENT_CONNECTING) {
            state->clients[client_index].phase = HIKARU_CLIENT_CONNECTED;
        }
        if (state->clients[client_index].phase == HIKARU_CLIENT_CONNECTED) {
            state->clients[client_index].phase = HIKARU_CLIENT_SURFACES_CREATED;
        }
    }
    return surface_id;
}

bool hikaru_state_surface_tree(const struct hikaru_state *state, int surface_id,
        struct hikaru_surface_tree *tree) {
    int index = hikaru_state_surface_index_from_id(state, surface_id);
    if (index < 0 || tree == NULL) {
        return false;
    }
    const int client_id = state->surfaces[index].client_id;
    for (int depth = 0; depth < state->surface_count; ++depth) {
        const struct hikaru_surface_node *surface = &state->surfaces[index];
        if (surface->client_id != client_id || surface->parent_id < -1) {
            return false;
        }
        if (surface->parent_id == -1) {
            *tree = (struct hikaru_surface_tree){ .root_id = surface->id, .client_id = client_id, .view_id = -1 };
            for (int view_index = 0; view_index < state->view_count; ++view_index) {
                if (state->views[view_index].surface_id == surface->id) {
                    tree->view_id = state->views[view_index].id;
                    break;
                }
            }
            return true;
        }
        index = hikaru_state_surface_index_from_id(state, surface->parent_id);
        if (index < 0) {
            return false;
        }
    }
    return false;
}

bool hikaru_state_surface_role(struct hikaru_state *state, int surface_id,
        enum hikaru_surface_role role, int parent_id) {
    const int index = hikaru_state_surface_index_from_id(state, surface_id);
    if (index < 0 || role < HIKARU_SURFACE_NONE || role > HIKARU_SURFACE_SUBSURFACE || parent_id < -1) {
        return false;
    }
    struct hikaru_surface_node *surface = &state->surfaces[index];
    if (surface->role != HIKARU_SURFACE_NONE && surface->role != role) {
        return false;
    }
    if ((role == HIKARU_SURFACE_NONE || role == HIKARU_SURFACE_TOPLEVEL) && parent_id != -1) {
        return false;
    }
    int ancestor_id = parent_id;
    for (int depth = 0; ancestor_id >= 0; ++depth) {
        const int parent_index = hikaru_state_surface_index_from_id(state, ancestor_id);
        if (depth >= state->surface_count || ancestor_id == surface_id || parent_index < 0 ||
            state->surfaces[parent_index].client_id != surface->client_id) {
            return false;
        }
        ancestor_id = state->surfaces[parent_index].parent_id;
    }
    surface->role = role;
    surface->parent_id = parent_id;
    if (parent_id < 0 && (role == HIKARU_SURFACE_POPUP || role == HIKARU_SURFACE_SUBSURFACE)) {
        surface->phase = HIKARU_SURFACE_UNMAPPED;
    }
    return true;
}

static bool hikaru_switch_workspace(struct hikaru_state *state, int workspace_index,
    struct hikaru_change_set *changes);

static void hikaru_consider_window_rule(struct hikaru_state *state, int view_index,
    struct hikaru_change_set *changes);

static int hikaru_output_for_workspace(const struct hikaru_state *state, int workspace_index,
    int preferred_id);

static bool hikaru_view_can_focus(const struct hikaru_state *state, int view_index) {
    if (view_index < 0 || view_index >= state->view_count) {
        return false;
    }
    const struct hikaru_view *view = &state->views[view_index];
    return view->mapped && !view->minimized && !view->scratchpad_stashed &&
        view->workspace_index == state->focus.workspace_index &&
        view->sheet_index == state->focus.sheet_index && !hikaru_group_hides_view(state, view);
}

/* wl-copy and wl-paste (wl-clipboard) need the keyboard for a moment, because
 * only the client that has it may copy or paste. For that they open a window
 * of one pixel. Without the keyboard they would wait forever, and Neovim, which
 * runs them, with them. The name is the program's own word, so from a jail it
 * takes the keyboard only from a window of the same jail. */
static bool hikaru_view_only_wants_clipboard(const struct hikaru_view *view) {
    return strcmp(view->app_id, "io.github.bugaevc.wl-clipboard") == 0;
}

static void hikaru_repair_view_focus(struct hikaru_state *state) {
    if (state->lock != HIKARU_LOCK_NORMAL) {
        if (state->focus.view_index >= 0) {
            hikaru_state_set_focus(state, state->focus.workspace_index, state->focus.sheet_index, -1);
        }
        return;
    }
    if (hikaru_view_can_focus(state, state->focus.view_index)) {
        return;
    }
    /* The window that had the focus before; the newest where there is none. */
    int selected = -1;
    const int before = hikaru_state_view_index_from_id(state,
        state->clipboard_return_id >= 0 ? state->clipboard_return_id : state->focus_return_id);
    if (state->focus.output_id >= 0 && hikaru_view_can_focus(state, before)) {
        selected = before;
    } else if (state->focus.output_id >= 0) {
        for (int index = state->view_count - 1; index >= 0; --index) {
            if (hikaru_view_can_focus(state, index)) {
                selected = index;
                break;
            }
        }
    }
    hikaru_state_set_focus(state, state->focus.workspace_index, state->focus.sheet_index, selected);
}

int hikaru_state_manage_view(struct hikaru_state *state, int surface_id,
        struct hikaru_change_set *changes) {
    const int index = hikaru_state_surface_index_from_id(state, surface_id);
    if (index < 0 || changes == NULL || state->surfaces[index].role != HIKARU_SURFACE_TOPLEVEL) {
        return -1;
    }
    for (int view_index = 0; view_index < state->view_count; ++view_index) {
        if (state->views[view_index].surface_id == surface_id) {
            return -1;
        }
    }
    const int owner = hikaru_state_client_index_from_id(state, state->surfaces[index].client_id);
    struct hikaru_table_use use = {0};
    for (int view_index = 0; view_index < state->view_count; ++view_index) {
        const char *jail = hikaru_state_view_jail(state, state->views[view_index].id);
        use.all += 1;
        use.jailed += jail != NULL ? 1 : 0;
    }
    if (owner < 0 || !hikaru_table_has_room(&use, &state->clients[owner], HIKARU_MAX_VIEWS, 0)) {
        return -1;
    }
    if (!hikaru_state_add_view(state, "untitled", state->focus.workspace_index, state->focus.sheet_index)) {
        return -1;
    }
    struct hikaru_view *view = &state->views[state->view_count - 1];
    view->surface_id = surface_id;
    view->mapped = state->surfaces[index].phase == HIKARU_SURFACE_MAPPED;
    *changes = (struct hikaru_change_set){ .flags = HIKARU_CHANGE_VIEWS };
    return view->id;
}

/* It has its turn when the user is in a window that it may take the keyboard
 * from. Once: one that never closes must not keep the user out of the others.
 * It comes to where the user is, so nothing else changes on the screen. */
static void hikaru_serve_clipboard_tool(struct hikaru_state *state) {
    const int from = state->focus.view_index;
    if (from < 0 || state->lock != HIKARU_LOCK_NORMAL || hikaru_view_only_wants_clipboard(&state->views[from])) {
        return;
    }
    for (int index = 0; index < state->view_count; ++index) {
        struct hikaru_view *view = &state->views[index];
        if (view->clipboard_waits && view->mapped && hikaru_state_view_may_take_focus(state, view->id)) {
            view->workspace_index = state->views[from].workspace_index;
            view->sheet_index = state->views[from].sheet_index;
            hikaru_state_set_focus(state, view->workspace_index, view->sheet_index, index);
            return;
        }
    }
}

bool hikaru_state_surface_map(struct hikaru_state *state, int surface_id, bool mapped,
        struct hikaru_change_set *changes) {
    const int index = hikaru_state_surface_index_from_id(state, surface_id);
    if (index < 0 || changes == NULL) {
        return false;
    }
    struct hikaru_surface_node *surface = &state->surfaces[index];
    if (mapped && surface->parent_id < 0 &&
        (surface->role == HIKARU_SURFACE_POPUP || surface->role == HIKARU_SURFACE_SUBSURFACE)) {
        return false;
    }
    surface->phase = mapped ? HIKARU_SURFACE_MAPPED : HIKARU_SURFACE_UNMAPPED;
    if (!mapped && state->input.pointer_surface_id == surface_id) {
        state->input.pointer_surface_id = -1;
    }
    for (int view_index = 0; view_index < state->view_count; ++view_index) {
        struct hikaru_view *view = &state->views[view_index];
        if (view->surface_id != surface_id) {
            continue;
        }
        view->mapped = mapped;
        if (mapped && hikaru_view_only_wants_clipboard(view)) {
            /* The other windows do not make room for it. */
            view->arrangement = HIKARU_ARRANGE_FLOATING;
            view->restored_arrangement = HIKARU_ARRANGE_FLOATING;
            view->clipboard_waits = true;
        }
        if (mapped && state->focus.output_id >= 0 && state->lock == HIKARU_LOCK_NORMAL) {
            const int client_index = hikaru_state_client_index_from_id(state, surface->client_id);
            const bool launched = client_index >= 0 && state->clients[client_index].focus_on_map;
            bool parent_focused = false;
            if (launched) {
                state->clients[client_index].focus_on_map = false;
            }
            if (view->parent_view_id >= 0) {
                const int parent = hikaru_state_view_index_from_id(state, view->parent_view_id);
                parent_focused = parent >= 0 && parent == state->focus.view_index;
            }
            /* An empty seat takes the first window. A dialog of the focused view
             * and the client spawned by terminal/exec take the keyboard. Anything
             * else is marked urgent and leaves the keyboard where it is. */
            if (state->focus.view_index < 0 || launched || parent_focused) {
                if (view->workspace_index != state->focus.workspace_index) {
                    struct hikaru_change_set switched = {0};
                    hikaru_switch_workspace(state, view->workspace_index, &switched);
                }
                if (!hikaru_state_set_focus(state, view->workspace_index, view->sheet_index, view_index)) {
                    view->urgent = true;
                }
            } else {
                view->urgent = true;
            }
        }
    }
    hikaru_repair_view_focus(state);
    hikaru_serve_clipboard_tool(state);
    for (int client_index = 0; client_index < state->client_count; ++client_index) {
        bool has_mapped = false;
        for (int surface_index = 0; surface_index < state->surface_count; ++surface_index) {
            if (state->surfaces[surface_index].client_id == state->clients[client_index].id &&
                state->surfaces[surface_index].phase == HIKARU_SURFACE_MAPPED) {
                has_mapped = true;
                break;
            }
        }
        if (state->clients[client_index].phase == HIKARU_CLIENT_DESTROYING) {
            continue;
        }
        if (has_mapped) {
            if (state->clients[client_index].phase < HIKARU_CLIENT_MAPPED) {
                state->clients[client_index].phase = HIKARU_CLIENT_MAPPED;
            }
        } else if (state->clients[client_index].phase >= HIKARU_CLIENT_MAPPED) {
            state->clients[client_index].phase = HIKARU_CLIENT_UNMAPPING;
        }
    }
    *changes = (struct hikaru_change_set){ .flags = HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS };
    return true;
}

bool hikaru_state_destroy_surface(struct hikaru_state *state, int surface_id,
        struct hikaru_change_set *changes) {
    const int index = hikaru_state_surface_index_from_id(state, surface_id);
    if (index < 0 || changes == NULL) {
        return false;
    }
    if (state->input.pointer_surface_id == surface_id) {
        state->input.pointer_surface_id = -1;
    }
    for (int view_index = state->view_count - 1; view_index >= 0; --view_index) {
        if (state->views[view_index].surface_id == surface_id) {
            hikaru_state_destroy_view(state, view_index);
        }
    }
    for (int child = 0; child < state->surface_count; ++child) {
        if (state->surfaces[child].parent_id == surface_id) {
            state->surfaces[child].parent_id = -1;
            state->surfaces[child].phase = HIKARU_SURFACE_UNMAPPED;
        }
    }
    for (int position = index; position + 1 < state->surface_count; ++position) {
        state->surfaces[position] = state->surfaces[position + 1];
    }
    memset(&state->surfaces[--state->surface_count], 0, sizeof(state->surfaces[0]));
    hikaru_repair_view_focus(state);
    hikaru_serve_clipboard_tool(state);
    *changes = (struct hikaru_change_set){ .flags = HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS };
    return true;
}

bool hikaru_state_disconnect_client(struct hikaru_state *state, int client_id,
        struct hikaru_change_set *changes) {
    const int index = hikaru_state_client_index_from_id(state, client_id);
    if (index < 0 || changes == NULL) {
        return false;
    }
    char jail[HIKARU_NAME_LEN];
    hikaru_copy_name(jail, sizeof(jail), state->clients[index].jail);
    state->clients[index].phase = HIKARU_CLIENT_DESTROYING;
    for (int surface_index = state->surface_count - 1; surface_index >= 0; --surface_index) {
        if (state->surfaces[surface_index].client_id == client_id) {
            hikaru_state_destroy_surface(state, state->surfaces[surface_index].id, changes);
        }
    }
    for (int position = index; position + 1 < state->client_count; ++position) {
        state->clients[position] = state->clients[position + 1];
    }
    memset(&state->clients[--state->client_count], 0, sizeof(state->clients[0]));
    /* Its copies go with it, and with the last client of a place all there is. */
    const bool deserted = !hikaru_place_has_client(state, jail);
    for (int selection = 0; selection < HIKARU_SELECTION_COUNT; ++selection) {
        if (deserted || hikaru_state_selection_owner(state, selection, jail) == client_id) {
            hikaru_clipboard_set_owner(state, selection, jail, HIKARU_SELECTION_NONE);
        }
    }
    *changes = (struct hikaru_change_set){ .flags = HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS };
    return true;
}

bool hikaru_state_parent_view(struct hikaru_state *state, int view_id, int parent_view_id) {
    const int index = hikaru_state_view_index_from_id(state, view_id);
    if (index < 0 || parent_view_id < -1) {
        return false;
    }
    int ancestor = parent_view_id;
    for (int depth = 0; ancestor >= 0; ++depth) {
        const int parent = hikaru_state_view_index_from_id(state, ancestor);
        if (parent < 0 || ancestor == view_id || depth >= state->view_count) {
            return false;
        }
        struct hikaru_surface_tree own_tree, parent_tree;
        if (!hikaru_state_surface_tree(state, state->views[index].surface_id, &own_tree) ||
            !hikaru_state_surface_tree(state, state->views[parent].surface_id, &parent_tree) ||
            own_tree.client_id != parent_tree.client_id) {
            return false;
        }
        ancestor = state->views[parent].parent_view_id;
    }
    state->views[index].parent_view_id = parent_view_id;
    if (parent_view_id >= 0 && state->views[index].arrangement == HIKARU_ARRANGE_TILED) {
        state->views[index].arrangement = HIKARU_ARRANGE_FLOATING;
    }
    if (parent_view_id >= 0 && state->views[index].mapped &&
        state->lock == HIKARU_LOCK_NORMAL && state->focus.output_id >= 0) {
        const int parent_index = hikaru_state_view_index_from_id(state, parent_view_id);
        if (parent_index == state->focus.view_index) {
            if (state->views[index].workspace_index != state->focus.workspace_index) {
                struct hikaru_change_set switched = {0};
                hikaru_switch_workspace(state, state->views[index].workspace_index, &switched);
            }
            hikaru_state_set_focus(state, state->views[index].workspace_index,
                state->views[index].sheet_index, index);
        }
    }
    struct hikaru_change_set rule_changes = {0};
    hikaru_consider_window_rule(state, index, &rule_changes);
    return true;
}

/* One width for every window. Focus and modes change only the color, so a
 * focus change never resizes a client (ADR 0018). */
int hikaru_border_inset(const struct hikaru_state *state, int outer_width, int outer_height) {
    if (state == NULL || outer_width <= 0 || outer_height <= 0) {
        return 0;
    }
    const int border = state->appearance.border_px;
    if (border <= 0 || border > 32 || border * 2 >= outer_width || border * 2 >= outer_height) {
        return 0;
    }
    return border;
}

/* The border, and inside it the frame of a window from a jail. */
static int hikaru_view_ring(const struct hikaru_state *state, int view_id) {
    const int border = state->appearance.border_px > 0 && state->appearance.border_px <= 32 ?
        state->appearance.border_px : 0;
    return border + (hikaru_state_view_jail(state, view_id) != NULL ? HIKARU_JAIL_FRAME_PX : 0);
}

int hikaru_state_view_inset(const struct hikaru_state *state, int view_id, int outer_width, int outer_height) {
    if (state == NULL || outer_width <= 0 || outer_height <= 0) {
        return 0;
    }
    const int ring = hikaru_view_ring(state, view_id);
    return ring * 2 < outer_width && ring * 2 < outer_height ? ring : 0;
}

uint32_t hikaru_pointer_resize_edges(const struct hikaru_box *geometry, double x, double y, int margin) {
    /* margin * 2 is signed arithmetic. A margin above INT_MAX/2 overflows,
     * which is undefined. Refuse it before the multiply. A window no larger
     * than twice the margin has no interior left, so the click stays with
     * the client. */
    if (geometry == NULL || margin <= 0 || margin > INT_MAX / 2 ||
        geometry->width <= margin * 2 || geometry->height <= margin * 2) {
        return 0;
    }
    if (x < geometry->x || y < geometry->y ||
        x >= (double)geometry->x + geometry->width || y >= (double)geometry->y + geometry->height) {
        return 0;
    }
    uint32_t edges = 0;
    if (x < (double)geometry->x + margin) {
        edges |= HIKARU_EDGE_LEFT;
    }
    if (x >= (double)geometry->x + geometry->width - margin) {
        edges |= HIKARU_EDGE_RIGHT;
    }
    if (y < (double)geometry->y + margin) {
        edges |= HIKARU_EDGE_TOP;
    }
    if (y >= (double)geometry->y + geometry->height - margin) {
        edges |= HIKARU_EDGE_BOTTOM;
    }
    return edges;
}

enum hikaru_gesture_direction hikaru_gesture_direction(double dx, double dy) {
    if (!isfinite(dx) || !isfinite(dy) || (fabs(dx) < 15.0 && fabs(dy) < 15.0)) {
        return HIKARU_GESTURE_NONE;
    }
    if (fabs(dx) > fabs(dy)) {
        return dx < 0.0 ? HIKARU_GESTURE_LEFT : HIKARU_GESTURE_RIGHT;
    }
    return dy < 0.0 ? HIKARU_GESTURE_UP : HIKARU_GESTURE_DOWN;
}


struct hikaru_box hikaru_lerp_box(struct hikaru_box from, struct hikaru_box to,
        int elapsed_ms, int duration_ms) {
    struct hikaru_box result = to;
    if (duration_ms <= 0 || elapsed_ms >= duration_ms) {
        return to;
    }
    if (elapsed_ms <= 0) {
        return from;
    }
    result.x = from.x + (int)(((int64_t)to.x - from.x) * elapsed_ms / duration_ms);
    result.y = from.y + (int)(((int64_t)to.y - from.y) * elapsed_ms / duration_ms);
    result.width = from.width + (int)(((int64_t)to.width - from.width) * elapsed_ms / duration_ms);
    result.height = from.height + (int)(((int64_t)to.height - from.height) * elapsed_ms / duration_ms);
    return result;
}

/* Keep one colour channel inside 0..1. The black-body approximation can
 * step outside that range; a later cast to 16-bit colour must not see it. */
static double clamp_unit(double value) {
    if (value < 0.0) {
        return 0.0;
    }
    if (value > 1.0) {
        return 1.0;
    }
    return value;
}

/* Approximate a black-body colour. log and pow are natural log and power
 * from libm (meson links -lm). They are not part of the C language itself.
 * Kelvin is clamped first so log is never given 0 or a negative number.
 * Dividing by 100 matches the usual form of this approximation. */
static void hikaru_temperature_rgb(int temperature, double *red, double *green, double *blue) {
    double kelvin = temperature;
    double channel;
    if (kelvin < 1000.0) {
        kelvin = 1000.0;
    }
    if (kelvin > 25000.0) {
        kelvin = 25000.0;
    }
    channel = kelvin / 100.0;
    if (channel <= 66.0) {
        *red = 1.0;
        *green = 0.3900815787690196 * log(channel) - 0.6318414437886275;
        *blue = channel <= 19.0 ? 0.0 : 0.5432067891101961 * log(channel - 10.0) - 1.19625408914;
    } else {
        *red = 1.292936186062745 * pow(channel - 60.0, -0.1332047592);
        *green = 1.129890860895294 * pow(channel - 60.0, -0.0755148492);
        *blue = 1.0;
    }
    *red = clamp_unit(*red);
    *green = clamp_unit(*green);
    *blue = clamp_unit(*blue);
}

bool hikaru_gamma_ramp(uint16_t *red, uint16_t *green, uint16_t *blue,
        size_t size, int temperature) {
    double scale_r, scale_g, scale_b;
    if (red == NULL || green == NULL || blue == NULL || size < 2 ||
        temperature < 1000 || temperature > 25000) {
        return false;
    }
    hikaru_temperature_rgb(temperature, &scale_r, &scale_g, &scale_b);
    for (size_t index = 0; index < size; ++index) {
        const double unit = (double)index / (double)(size - 1);
        /* 65535, not 65536. The cast truncates. 65536.0 would become 0 in a uint16_t. */
        red[index] = (uint16_t)(unit * scale_r * 65535.0 + 0.5);
        green[index] = (uint16_t)(unit * scale_g * 65535.0 + 0.5);
        blue[index] = (uint16_t)(unit * scale_b * 65535.0 + 0.5);
    }
    return true;
}

/* Minutes are 0..1439. A window that passes midnight has from > to, so it
 * is active late in the day or early the next day. from == to is not a
 * window. */
static bool hikaru_night_light_active(int from_minute, int to_minute, int now_minute) {
    if (from_minute == to_minute || now_minute < 0 || now_minute > 1439) {
        return false;
    }
    if (from_minute < to_minute) {
        return now_minute >= from_minute && now_minute < to_minute;
    }
    return now_minute >= from_minute || now_minute < to_minute;
}

int hikaru_effective_gamma_temperature(const struct hikaru_state *state, int minute_of_day) {
    if (state == NULL) {
        return 0;
    }
    if (!state->night_light) {
        return state->gamma_temperature;
    }
    if (hikaru_night_light_active(state->night_light_from, state->night_light_to, minute_of_day)) {
        return state->night_light_temperature;
    }
    return HIKARU_NEUTRAL_TEMPERATURE;
}

int hikaru_night_light_delay_ms(const struct hikaru_state *state, int minute_of_day, int second) {
    int target;
    int delta;
    long seconds;
    if (state == NULL || !state->night_light || minute_of_day < 0 || minute_of_day > 1439 ||
        second < 0 || second > 59 || state->night_light_from == state->night_light_to) {
        return -1;
    }
    /* Inside the window the next edge is "to". Outside it the next edge is
     * "from". A negative distance means that edge is tomorrow, so add one day.
     * The multiply uses long: delta * 60 * 1000 fits in 32-bit int here, but
     * doing the minute math in long keeps the intermediate obvious. */
    target = hikaru_night_light_active(state->night_light_from, state->night_light_to, minute_of_day) ?
        state->night_light_to : state->night_light_from;
    delta = target - minute_of_day;
    if (delta <= 0) {
        delta += 24 * 60;
    }
    seconds = (long)delta * 60L - second;
    if (seconds < 1) {
        seconds = 1;
    }
    if (seconds > 24L * 60L * 60L) {
        seconds = 24L * 60L * 60L;
    }
    return (int)(seconds * 1000L);
}

bool hikaru_tearing_wanted(const struct hikaru_state *state, int output_id) {
    int output_index;
    const struct hikaru_view *view;
    if (state == NULL || !state->allow_tearing || state->lock != HIKARU_LOCK_NORMAL ||
        state->focus.view_index < 0 || output_id < 0) {
        return false;
    }
    view = &state->views[state->focus.view_index];
    if (view->arrangement != HIKARU_ARRANGE_FULLSCREEN ||
        (view->content_type != 2 && view->content_type != 3) ||
        hikaru_view_is_hidden(state, view)) {
        return false;
    }
    output_index = hikaru_output_for_workspace(state, view->workspace_index, state->focus.output_id);
    return output_index >= 0 && state->outputs[output_index].id == output_id;
}

bool hikaru_state_view_size(struct hikaru_state *state, int view_id, int width, int height,
        struct hikaru_change_set *changes) {
    const int index = hikaru_state_view_index_from_id(state, view_id);
    if (index < 0 || changes == NULL || width <= 0 || height <= 0 || width > INT_MAX / 4 || height > INT_MAX / 4) {
        return false;
    }
    struct hikaru_view *view = &state->views[index];
    const bool changed = width != view->width || height != view->height;
    view->width = width;
    view->height = height;
    if (view->arrangement == HIKARU_ARRANGE_FLOATING || view->parent_view_id >= 0) {
        view->floating_valid = true;
    }
    *changes = (struct hikaru_change_set){ .flags = changed ? HIKARU_CHANGE_VIEWS : 0 };
    return true;
}

bool hikaru_state_view_commit_content(struct hikaru_state *state, int view_id,
        int width, int height, int min_width, int min_height, int max_width, int max_height,
        struct hikaru_change_set *changes) {
    const int index = hikaru_state_view_index_from_id(state, view_id);
    if (index < 0 || changes == NULL || width <= 0 || height <= 0 ||
        width > INT_MAX / 4 || height > INT_MAX / 4 ||
        min_width < 0 || min_height < 0 || max_width < 0 || max_height < 0) {
        return false;
    }
    struct hikaru_view *view = &state->views[index];
    view->committed_width = width;
    view->committed_height = height;
    view->min_width = min_width;
    view->min_height = min_height;
    view->max_width = max_width;
    view->max_height = max_height;
    *changes = (struct hikaru_change_set){ .view_id = view_id };
    const bool floating = view->arrangement == HIKARU_ARRANGE_FLOATING || view->parent_view_id >= 0;
    if (!floating) {
        return true;
    }
    const int border = hikaru_view_ring(state, view_id);
    if (!view->floating_valid) {
        int outer_w = width;
        int outer_h = height;
        if (border > 0 && outer_w <= INT_MAX / 4 - border * 2 && outer_h <= INT_MAX / 4 - border * 2) {
            outer_w += border * 2;
            outer_h += border * 2;
        }
        if (min_width > 0 && outer_w < min_width + border * 2) {
            outer_w = min_width + border * 2;
        }
        if (min_height > 0 && outer_h < min_height + border * 2) {
            outer_h = min_height + border * 2;
        }
        view->width = outer_w;
        view->height = outer_h;
        view->floating_valid = true;
        hikaru_clamp_floating(state, view);
        changes->flags = HIKARU_CHANGE_VIEWS;
        return true;
    }
    int outer_w = view->width > 0 ? view->width : width;
    int outer_h = view->height > 0 ? view->height : height;
    const int inset = hikaru_state_view_inset(state, view_id, outer_w, outer_h);
    const int content_w = outer_w - inset * 2;
    const int content_h = outer_h - inset * 2;
    bool grown = false;
    if (min_width > content_w && min_width <= INT_MAX / 4 - border * 2) {
        outer_w = min_width + border * 2;
        grown = true;
    }
    if (min_height > content_h && min_height <= INT_MAX / 4 - border * 2) {
        outer_h = min_height + border * 2;
        grown = true;
    }
    if (!grown) {
        return true;
    }
    view->width = outer_w;
    view->height = outer_h;
    hikaru_clamp_floating(state, view);
    changes->flags = HIKARU_CHANGE_VIEWS;
    return true;
}

bool hikaru_state_view_float(struct hikaru_state *state, int view_id, int x, int y, int width, int height,
        struct hikaru_change_set *changes) {
    const int index = hikaru_state_view_index_from_id(state, view_id);
    if (index < 0 || changes == NULL || width <= 0 || height <= 0 || width > INT_MAX / 4 || height > INT_MAX / 4 ||
        x < -32768 || x > 32767 || y < -32768 || y > 32767) {
        return false;
    }
    struct hikaru_view *view = &state->views[index];
    view->arrangement = HIKARU_ARRANGE_FLOATING;
    view->restored_arrangement = HIKARU_ARRANGE_FLOATING;
    view->floating_x = x;
    view->floating_y = y;
    view->width = width;
    view->height = height;
    view->floating_valid = true;
    *changes = (struct hikaru_change_set){ .flags = HIKARU_CHANGE_VIEWS, .view_id = view_id };
    return true;
}

bool hikaru_state_view_arrangement(struct hikaru_state *state, int view_id,
        enum hikaru_view_arrangement arrangement, struct hikaru_change_set *changes) {
    const int index = hikaru_state_view_index_from_id(state, view_id);
    if (index < 0 || changes == NULL || arrangement < HIKARU_ARRANGE_TILED ||
        arrangement > HIKARU_ARRANGE_FULLSCREEN) {
        return false;
    }
    struct hikaru_view *view = &state->views[index];
    view->minimized = false;
    if (view->arrangement != arrangement) {
        if (arrangement == HIKARU_ARRANGE_FULLSCREEN || arrangement == HIKARU_ARRANGE_MAXIMIZED) {
            if (view->arrangement == HIKARU_ARRANGE_TILED || view->arrangement == HIKARU_ARRANGE_FLOATING) {
                view->restored_arrangement = view->arrangement;
            }
        } else if ((view->arrangement == HIKARU_ARRANGE_FULLSCREEN ||
            view->arrangement == HIKARU_ARRANGE_MAXIMIZED) &&
            arrangement == HIKARU_ARRANGE_TILED &&
            view->restored_arrangement == HIKARU_ARRANGE_FLOATING) {
            arrangement = HIKARU_ARRANGE_FLOATING;
        }
        view->arrangement = arrangement;
    }
    *changes = (struct hikaru_change_set){
        .flags = HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS, .view_id = view_id
    };
    return true;
}

bool hikaru_state_view_minimize(struct hikaru_state *state, int view_id, bool minimized,
        struct hikaru_change_set *changes) {
    const int index = hikaru_state_view_index_from_id(state, view_id);
    if (index < 0 || changes == NULL || state->lock != HIKARU_LOCK_NORMAL) {
        return false;
    }
    struct hikaru_view *view = &state->views[index];
    if (view->minimized == minimized) {
        *changes = (struct hikaru_change_set){ .flags = 0, .view_id = view_id };
        return true;
    }
    view->minimized = minimized;
    hikaru_repair_view_focus(state);
    *changes = (struct hikaru_change_set){ .flags = HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS, .view_id = view_id };
    return true;
}

bool hikaru_state_view_content_type(struct hikaru_state *state, int view_id, int content_type,
        struct hikaru_change_set *changes) {
    const int index = hikaru_state_view_index_from_id(state, view_id);
    if (index < 0 || changes == NULL || content_type < 0 || content_type > 3) {
        return false;
    }
    if (state->views[index].content_type == content_type) {
        *changes = (struct hikaru_change_set){0};
        return true;
    }
    state->views[index].content_type = content_type;
    *changes = (struct hikaru_change_set){ .flags = HIKARU_CHANGE_VIEWS, .view_id = view_id };
    return true;
}

bool hikaru_state_request_selection(struct hikaru_state *state, enum hikaru_selection selection, int client_id,
        bool has_source, struct hikaru_change_set *changes) {
    if (state == NULL || changes == NULL || state->focus.view_index < 0 || state->focus.output_id < 0 ||
        state->lock != HIKARU_LOCK_NORMAL || hikaru_state_client_index_from_id(state, client_id) < 0) {
        return false;
    }
    struct hikaru_surface_tree tree;
    const struct hikaru_view *view = &state->views[state->focus.view_index];
    if (!view->mapped || !hikaru_state_surface_tree(state, view->surface_id, &tree) || tree.client_id != client_id) {
        return false;
    }
    hikaru_clipboard_set_owner(state, selection, state->clients[hikaru_state_client_index_from_id(state, client_id)].jail,
        has_source ? client_id : HIKARU_SELECTION_NONE);
    *changes = (struct hikaru_change_set){ .flags = HIKARU_CHANGE_SELECTION };
    return true;
}

bool hikaru_state_bridge_selection(struct hikaru_state *state, enum hikaru_selection selection, int client_id,
        bool has_source, struct hikaru_change_set *changes) {
    const int index = state != NULL ? hikaru_state_client_index_from_id(state, client_id) : -1;
    if (index < 0 || changes == NULL || state->lock != HIKARU_LOCK_NORMAL ||
        (!has_source && hikaru_state_selection_owner(state, selection, state->clients[index].jail) != client_id)) {
        return false;
    }
    hikaru_clipboard_set_owner(state, selection, state->clients[index].jail,
        has_source ? client_id : HIKARU_SELECTION_NONE);
    *changes = (struct hikaru_change_set){ .flags = HIKARU_CHANGE_SELECTION };
    return true;
}

void hikaru_state_clear_selection(struct hikaru_state *state, enum hikaru_selection selection, const char *jail) {
    hikaru_clipboard_set_owner(state, selection, jail != NULL ? jail : "", HIKARU_SELECTION_NONE);
}

bool hikaru_state_keep_selection(struct hikaru_state *state, enum hikaru_selection selection, const char *jail) {
    if (!hikaru_place_has_client(state, jail != NULL ? jail : "")) {
        return false;
    }
    hikaru_clipboard_set_owner(state, selection, jail != NULL ? jail : "", HIKARU_SELECTION_KEPT);
    return true;
}

static bool hikaru_carry_take(struct hikaru_state *state, int client_id, struct hikaru_change_set *changes) {
    const int index = hikaru_state_client_index_from_id(state, client_id);
    if (index < 0) {
        return false;
    }
    const char *jail = state->clients[index].jail;
    const bool copied =
        hikaru_state_selection_owner(state, HIKARU_SELECTION_CLIPBOARD, jail) != HIKARU_SELECTION_NONE;
    if (!copied && state->carry.phase == HIKARU_CARRY_NONE) {
        return false;
    }
    /* The one before is forgotten even if there is nothing now: to give that
     * one instead would be a surprise. */
    state->carry = (struct hikaru_carry){
        .phase = copied ? HIKARU_CARRY_TAKING : HIKARU_CARRY_NONE, .number = state->carry.number + 1
    };
    hikaru_copy_name(state->carry.from, sizeof(state->carry.from), jail);
    changes->flags = HIKARU_CHANGE_CARRY;
    return true;
}

bool hikaru_state_carry_taken(struct hikaru_state *state, int length, struct hikaru_change_set *changes) {
    if (state == NULL || changes == NULL || state->carry.phase != HIKARU_CARRY_TAKING) {
        return false;
    }
    state->carry.phase = length > 0 ? HIKARU_CARRY_TAKEN : HIKARU_CARRY_NONE;
    state->carry.length = length;
    *changes = (struct hikaru_change_set){ .flags = HIKARU_CHANGE_CARRY };
    return true;
}

static bool hikaru_carry_give(struct hikaru_state *state, int client_id, struct hikaru_change_set *changes) {
    const int index = hikaru_state_client_index_from_id(state, client_id);
    if (index < 0 || state->carry.phase != HIKARU_CARRY_TAKEN ||
        strcmp(state->clients[index].jail, state->carry.from) == 0) {
        return false;
    }
    state->carry.phase = HIKARU_CARRY_GIVEN;
    hikaru_copy_name(state->carry.to, sizeof(state->carry.to), state->clients[index].jail);
    hikaru_clipboard_set_owner(state, HIKARU_SELECTION_CLIPBOARD, state->carry.to, HIKARU_SELECTION_KEPT);
    changes->flags = HIKARU_CHANGE_CARRY | HIKARU_CHANGE_SELECTION;
    return true;
}

const char *hikaru_state_focus_jail(const struct hikaru_state *state) {
    return state->focus.view_index >= 0 ? hikaru_state_view_jail(state, state->views[state->focus.view_index].id) : NULL;
}

static int hikaru_active_sheet_for_workspace(const struct hikaru_state *state, int workspace_index) {
    if (state->focus.workspace_index == workspace_index) {
        return state->focus.sheet_index;
    }
    const int last = state->workspaces[workspace_index].last_sheet_index;
    if (last >= 0 && last < state->sheet_count && state->sheets[last].workspace_index == workspace_index) {
        return last;
    }
    return hikaru_first_sheet(state, workspace_index);
}

static int hikaru_output_for_workspace(const struct hikaru_state *state, int workspace_index, int preferred_id) {
    int fallback = -1;
    for (int index = 0; index < state->output_count; ++index) {
        struct hikaru_box geometry;
        if (!hikaru_state_output_geometry(state, state->outputs[index].id, &geometry)) {
            continue;
        }
        if (state->outputs[index].workspace_index != workspace_index) {
            continue;
        }
        if (state->outputs[index].id == preferred_id) {
            return index;
        }
        if (fallback < 0) {
            fallback = index;
        }
    }
    return fallback;
}

static void hikaru_collect_tiled(const struct hikaru_state *state, int workspace_index, int sheet_index,
        int *indices, int *count) {
    *count = 0;
    for (int index = 0; index < state->view_count; ++index) {
        const struct hikaru_view *view = &state->views[index];
        if (hikaru_view_is_hidden(state, view) || view->workspace_index != workspace_index ||
            view->sheet_index != sheet_index || view->arrangement != HIKARU_ARRANGE_TILED) {
            continue;
        }
        indices[(*count)++] = index;
    }
    for (int slot = 1; slot < *count; ++slot) {
        const int current = indices[slot];
        int insert = slot;
        while (insert > 0 &&
            (state->views[indices[insert - 1]].tile_order > state->views[current].tile_order ||
             (state->views[indices[insert - 1]].tile_order == state->views[current].tile_order &&
              indices[insert - 1] > current))) {
            indices[insert] = indices[insert - 1];
            insert -= 1;
        }
        indices[insert] = current;
    }
}

/* What panels leave of an output, with a gap along its edge. */
static struct hikaru_box hikaru_area_with_gap(const struct hikaru_state *state, struct hikaru_box output,
        int output_index, int gap) {
    const struct hikaru_output *head = &state->outputs[output_index];
    const int left = gap + head->inset_left;
    const int right = gap + head->inset_right;
    const int top = gap + head->inset_top;
    const int bottom = gap + head->inset_bottom;
    struct hikaru_box area = output;
    if (left + right < output.width && top + bottom < output.height) {
        area.x += left;
        area.y += top;
        area.width -= left + right;
        area.height -= top + bottom;
    }
    return area;
}

static struct hikaru_box hikaru_usable_area(const struct hikaru_state *state, struct hikaru_box output,
        int output_index) {
    return hikaru_area_with_gap(state, output, output_index, state->appearance.gap_outer);
}

static void hikaru_split_widths(const struct hikaru_state *state, const int *tiled, int tiled_count,
        int available, int *widths) {
    int custom = 0;
    int sum = 0;
    for (int position = 0; position < tiled_count; ++position) {
        const int span = state->views[tiled[position]].tile_span;
        if (span > 0) {
            custom += 1;
            sum += span;
        }
    }
    const int gaps = tiled_count > 1 ? state->appearance.gap_inner * (tiled_count - 1) : 0;
    int content = available - gaps;
    if (content < tiled_count) {
        content = available;
    }
    if (custom == 0 || sum <= 0) {
        const int base = content / tiled_count;
        for (int position = 0; position < tiled_count; ++position) {
            widths[position] = base;
        }
        widths[tiled_count - 1] = content - base * (tiled_count - 1);
        return;
    }
    if (sum > content) {
        for (int position = 0; position < tiled_count; ++position) {
            int span = state->views[tiled[position]].tile_span;
            if (span <= 0) {
                span = content / tiled_count;
            }
            widths[position] = span * content / sum;
            if (widths[position] < 1) {
                widths[position] = 1;
            }
        }
    } else {
        const int autos = tiled_count - custom;
        const int remain = content - sum;
        const int auto_width = autos > 0 ? remain / autos : 0;
        for (int position = 0; position < tiled_count; ++position) {
            const int span = state->views[tiled[position]].tile_span;
            widths[position] = span > 0 ? span : auto_width;
        }
    }
    int used = 0;
    for (int position = 0; position < tiled_count - 1; ++position) {
        used += widths[position];
    }
    widths[tiled_count - 1] = content - used;
    if (widths[tiled_count - 1] < 1) {
        widths[tiled_count - 1] = 1;
    }
}

static int hikaru_axis_gap(int count, int gap, int available) {
    if (count <= 1 || gap <= 0 || available <= count) {
        return 0;
    }
    if (gap > INT_MAX / count) {
        return 0;
    }
    if (gap * (count - 1) >= available - count) {
        return 0;
    }
    return gap;
}

static void hikaru_distribute(int available, int count, int gap, int *sizes) {
    const int used_gap = hikaru_axis_gap(count, gap, available);
    int content = available - used_gap * (count > 1 ? count - 1 : 0);
    if (content < count) {
        content = count;
    }
    const int base = content / count;
    const int remainder = content % count;
    for (int index = 0; index < count; ++index) {
        sizes[index] = base + (index < remainder ? 1 : 0);
    }
}

static int hikaru_grid_slots(int available, int gap, int minimum) {
    if (available < 1) {
        return 1;
    }
    if (minimum < 1) {
        minimum = 1;
    }
    if (available < minimum) {
        return 1;
    }
    int slots = 1;
    while (slots < HIKARU_MAX_VIEWS) {
        const int next = slots + 1;
        const int used_gap = hikaru_axis_gap(next, gap, available);
        const int content = available - used_gap * (next - 1);
        if (content / next < minimum) {
            break;
        }
        slots = next;
    }
    return slots;
}

static bool hikaru_area_wider_than_target(int width, int height) {
    return width > 0 && height > 0 &&
        (int64_t)width * HIKARU_GRID_WIDE_DEN > (int64_t)height * HIKARU_GRID_WIDE_NUM;
}

/* 0 means the tile should keep the width the grid already assigned. */
static int hikaru_wide_column_cap(int area_width, int area_height, int tile_height) {
    int cap;
    if (!hikaru_area_wider_than_target(area_width, area_height) || tile_height < 1) {
        return 0;
    }
    cap = (int)((int64_t)tile_height * HIKARU_GRID_WIDE_NUM / HIKARU_GRID_WIDE_DEN);
    if (cap < HIKARU_GRID_MIN_TILE || cap >= area_width) {
        return 0;
    }
    return cap;
}

static void hikaru_grid_choose(int count, int width, int height, int gap, int *columns, int *rows) {
    int best_columns = 1;
    int best_score = INT_MAX;
    int best_waste = INT_MAX;
    bool best_fits = false;
    const int shorter = width < height ? width : height;
    /* An empty cell costs a quarter of the shorter side on a 16:9-or-narrower
     * area. That keeps a complete 2x2 ahead of a 3-column grid whose last row
     * would hold one stretched window. A wider panel uses an eighth, so a
     * row of full-height strips does not beat a second row that still meets
     * the minimum tile. The loop is bounded by the visible count. */
    const int penalty_div = hikaru_area_wider_than_target(width, height) ? 8 : 4;
    const int empty_penalty = shorter > penalty_div ? shorter / penalty_div : 1;
    for (int candidate = 1; candidate <= count; ++candidate) {
        const int candidate_rows = (count + candidate - 1) / candidate;
        const int gap_x = hikaru_axis_gap(candidate, gap, width);
        const int gap_y = hikaru_axis_gap(candidate_rows, gap, height);
        const int inner_w = width - gap_x * (candidate > 1 ? candidate - 1 : 0);
        const int inner_h = height - gap_y * (candidate_rows > 1 ? candidate_rows - 1 : 0);
        if (inner_w < candidate || inner_h < candidate_rows) {
            continue;
        }
        const int tile_w = inner_w / candidate;
        const int tile_h = inner_h / candidate_rows;
        const int waste = candidate_rows * candidate - count;
        const bool fits = tile_w >= HIKARU_GRID_MIN_TILE && tile_h >= HIKARU_GRID_MIN_TILE;
        int score = tile_w > tile_h ? tile_w - tile_h : tile_h - tile_w;
        if (waste > 0 && empty_penalty > 0) {
            if (waste > INT_MAX / empty_penalty || score > INT_MAX - waste * empty_penalty) {
                score = INT_MAX;
            } else {
                score += waste * empty_penalty;
            }
        }
        const bool better = (fits && !best_fits) ||
            (fits == best_fits && (score < best_score ||
                (score == best_score && (waste < best_waste ||
                    (waste == best_waste && candidate < best_columns)))));
        if (better) {
            best_score = score;
            best_waste = waste;
            best_columns = candidate;
            best_fits = fits;
        }
    }
    *columns = best_columns;
    *rows = (count + best_columns - 1) / best_columns;
}

static int hikaru_view_axis_span(const struct hikaru_view *view, bool vertical) {
    return vertical ? view->tile_span_y : view->tile_span;
}

/* Equal tiles when no span is set. A full set of positive spans that already
 * sums to the gapped content is kept, so a keyboard resize does not jump. */
static void hikaru_span_sizes(const struct hikaru_state *state, const int *indices, int count,
        int available, bool vertical, int *sizes) {
    int custom = 0;
    int sum = 0;
    if (count < 1 || available < 1) {
        return;
    }
    for (int position = 0; position < count; ++position) {
        const int span = hikaru_view_axis_span(&state->views[indices[position]], vertical);
        if (span > 0) {
            custom += 1;
            sum += span;
        }
    }
    if (custom != count || sum <= 0) {
        hikaru_distribute(available, count, state->appearance.gap_inner, sizes);
        return;
    }
    const int gap = hikaru_axis_gap(count, state->appearance.gap_inner, available);
    int content = available - gap * (count > 1 ? count - 1 : 0);
    if (content < count) {
        content = count;
    }
    if (sum == content) {
        for (int position = 0; position < count; ++position) {
            sizes[position] = hikaru_view_axis_span(&state->views[indices[position]], vertical);
        }
        return;
    }
    int used = 0;
    for (int position = 0; position < count; ++position) {
        const int span = hikaru_view_axis_span(&state->views[indices[position]], vertical);
        int size = span * content / sum;
        if (size < 1) {
            size = 1;
        }
        sizes[position] = size;
        if (position + 1 < count) {
            used += size;
        }
    }
    sizes[count - 1] = content - used;
    if (sizes[count - 1] < 1) {
        sizes[count - 1] = 1;
    }
}

static bool hikaru_present_grid(const struct hikaru_state *state, int index, int slot,
        const int *tiled, int tiled_count, struct hikaru_box usable, int output_index,
        struct hikaru_view_presentation *presentation) {
    const struct hikaru_view *view = &state->views[index];
    const int gap = state->appearance.gap_inner;
    int capacity_x = hikaru_grid_slots(usable.width, gap, HIKARU_GRID_MIN_TILE);
    int capacity_y = hikaru_grid_slots(usable.height, gap, HIKARU_GRID_MIN_TILE);
    if (capacity_x > HIKARU_MAX_VIEWS) {
        capacity_x = HIKARU_MAX_VIEWS;
    }
    if (capacity_y > HIKARU_MAX_VIEWS) {
        capacity_y = HIKARU_MAX_VIEWS;
    }
    int capacity = capacity_x * capacity_y;
    if (capacity < 1) {
        capacity = 1;
    }
    if (capacity > tiled_count) {
        capacity = tiled_count;
    }
    int anchor_slot = 0;
    const int focus = state->focus.view_index;
    if (focus >= 0 && state->views[focus].arrangement == HIKARU_ARRANGE_TILED &&
        state->views[focus].sheet_index == view->sheet_index &&
        state->views[focus].workspace_index == view->workspace_index &&
        !hikaru_view_is_hidden(state, &state->views[focus])) {
        for (int position = 0; position < tiled_count; ++position) {
            if (tiled[position] == focus) {
                anchor_slot = position;
                break;
            }
        }
    } else {
        const int anchor_id = state->sheets[view->sheet_index].grid_anchor_id;
        for (int position = 0; position < tiled_count; ++position) {
            if (state->views[tiled[position]].id == anchor_id) {
                anchor_slot = position;
                break;
            }
        }
    }
    const int page = anchor_slot / capacity;
    const int begin = page * capacity;
    int visible_count = tiled_count - begin;
    if (visible_count > capacity) {
        visible_count = capacity;
    }
    const int local = slot - begin;
    if (local < 0 || local >= visible_count || usable.width < 1 || usable.height < 1) {
        return true;
    }
    int columns = 1;
    int rows = 1;
    hikaru_grid_choose(visible_count, usable.width, usable.height, gap, &columns, &rows);
    const int row = local / columns;
    const int column = local % columns;
    const int row_start = row * columns;
    int row_count = visible_count - row_start;
    if (row_count > columns) {
        row_count = columns;
    }
    if (column >= row_count || row >= rows) {
        return true;
    }
    int row_indices[HIKARU_MAX_VIEWS];
    int row_heads[HIKARU_MAX_VIEWS];
    int widths[HIKARU_MAX_VIEWS];
    int heights[HIKARU_MAX_VIEWS];
    for (int cursor = 0; cursor < row_count; ++cursor) {
        row_indices[cursor] = tiled[begin + row_start + cursor];
    }
    for (int cursor = 0; cursor < rows; ++cursor) {
        row_heads[cursor] = tiled[begin + cursor * columns];
    }
    hikaru_span_sizes(state, row_indices, row_count, usable.width, false, widths);
    hikaru_span_sizes(state, row_heads, rows, usable.height, true, heights);
    const int gap_x = hikaru_axis_gap(row_count, gap, usable.width);
    const int gap_y = hikaru_axis_gap(rows, gap, usable.height);
    int x = usable.x;
    for (int cursor = 0; cursor < column; ++cursor) {
        x += widths[cursor] + gap_x;
    }
    int y = usable.y;
    for (int cursor = 0; cursor < row; ++cursor) {
        y += heights[cursor] + gap_y;
    }
    presentation->visible = true;
    presentation->activated = state->focus.view_index == index;
    presentation->geometry = (struct hikaru_box){
        .x = x, .y = y, .width = widths[column], .height = heights[row]
    };
    /* One tiled window on a panel wider than 16:9 stays a centered 16:9
     * column. The client is not configured to the full panel width. Several
     * windows still share the usable width. Fullscreen and maximize are
     * applied before this function and still cover the output. */
    if (visible_count == 1) {
        const int cap = hikaru_wide_column_cap(usable.width, usable.height, presentation->geometry.height);
        if (cap > 0 && cap < presentation->geometry.width) {
            presentation->geometry.x += (presentation->geometry.width - cap) / 2;
            presentation->geometry.width = cap;
        }
    }
    /* Recorded client min/max do not resize neighboring tiles. A client whose
     * minimum exceeds this rectangle stays on the sheet and stays focusable.
     * What it draws past the rectangle is cut off (clip_content), so it never
     * covers a neighbor (ADR 0022). */
    (void)output_index;
    return true;
}

static bool hikaru_present_scroll(const struct hikaru_state *state, int index, int slot,
        const int *tiled, int tiled_count, struct hikaru_box usable,
        struct hikaru_view_presentation *presentation) {
    int focus_slot = slot;
    int column;
    int gap;
    int stride;
    int content;
    int scroll;
    int max_scroll;
    int x;
    const int cap = hikaru_wide_column_cap(usable.width, usable.height, usable.height);
    if (usable.width < 1 || usable.height < 1 || tiled_count < 1) {
        return true;
    }
    column = cap > 0 ? cap : usable.width;
    gap = tiled_count > 1 && state->appearance.gap_inner > 0 ? state->appearance.gap_inner : 0;
    if (column > 1 && gap > 0 && column + gap > usable.width && cap == 0) {
        gap = 0;
    }
    stride = column + gap;
    content = tiled_count * column + (tiled_count - 1) * gap;
    if (state->focus.view_index >= 0) {
        for (int position = 0; position < tiled_count; ++position) {
            if (tiled[position] == state->focus.view_index) {
                focus_slot = position;
                break;
            }
        }
    }
    scroll = focus_slot * stride + column / 2 - usable.width / 2;
    max_scroll = content - usable.width;
    if (max_scroll < 0) {
        max_scroll = 0;
    }
    if (scroll < 0) {
        scroll = 0;
    }
    if (scroll > max_scroll) {
        scroll = max_scroll;
    }
    x = usable.x + slot * stride - scroll;
    if (x >= usable.x + usable.width || x + column <= usable.x) {
        return true;
    }
    presentation->visible = true;
    presentation->activated = state->focus.view_index == index;
    presentation->geometry = (struct hikaru_box){
        .x = x, .y = usable.y, .width = column, .height = usable.height
    };
    return true;
}

static bool hikaru_present_overview(const struct hikaru_state *state, int index,
        struct hikaru_box usable, struct hikaru_view_presentation *presentation) {
    int listed[HIKARU_MAX_VIEWS];
    int count = 0;
    int slot = -1;
    int columns = 1;
    int rows = 1;
    int gap;
    int cell_w;
    int cell_h;
    int column;
    int row;
    if (usable.width < 1 || usable.height < 1) {
        return true;
    }
    for (int candidate = 0; candidate < state->view_count; ++candidate) {
        const struct hikaru_view *other = &state->views[candidate];
        if (hikaru_view_is_hidden(state, other) ||
            other->workspace_index != state->focus.workspace_index) {
            continue;
        }
        if (candidate == index) {
            slot = count;
        }
        listed[count++] = candidate;
    }
    (void)listed;
    if (slot < 0 || count < 1) {
        return true;
    }
    gap = count > 1 && state->appearance.gap_inner > 0 ? state->appearance.gap_inner : 0;
    hikaru_grid_choose(count, usable.width, usable.height, gap, &columns, &rows);
    if (columns < 1) {
        columns = 1;
    }
    if (rows < 1) {
        rows = 1;
    }
    cell_w = (usable.width - gap * (columns - 1)) / columns;
    cell_h = (usable.height - gap * (rows - 1)) / rows;
    if (cell_w < 1 || cell_h < 1) {
        return true;
    }
    column = slot % columns;
    row = slot / columns;
    if (row >= rows) {
        return true;
    }
    presentation->visible = true;
    presentation->activated = state->focus.view_index == index;
    presentation->geometry = (struct hikaru_box){
        .x = usable.x + column * (cell_w + gap),
        .y = usable.y + row * (cell_h + gap),
        .width = cell_w,
        .height = cell_h
    };
    return true;
}

static bool hikaru_place_view(const struct hikaru_state *state, int view_id,
        struct hikaru_view_presentation *presentation) {
    const int index = hikaru_state_view_index_from_id(state, view_id);
    if (index < 0 || presentation == NULL) {
        return false;
    }
    const struct hikaru_view *view = &state->views[index];
    *presentation = (struct hikaru_view_presentation){
        .output_id = -1, .stack_layer = HIKARU_STACK_TILED, .clip_content = true
    };
    if (state->lock != HIKARU_LOCK_NORMAL) {
        return true;
    }
    const int output_index = hikaru_output_for_workspace(state, view->workspace_index, state->focus.output_id);
    if (output_index < 0) {
        return true;
    }
    struct hikaru_box output_geometry;
    if (!hikaru_state_output_geometry(state, state->outputs[output_index].id, &output_geometry)) {
        return true;
    }
    presentation->output_id = state->outputs[output_index].id;
    if (state->mode == HIKARU_MODE_OVERVIEW) {
        if (view->workspace_index != state->focus.workspace_index || hikaru_view_is_hidden(state, view)) {
            return true;
        }
        return hikaru_present_overview(state, index,
            hikaru_usable_area(state, output_geometry, output_index), presentation);
    }
    const int sheet_index = hikaru_active_sheet_for_workspace(state, view->workspace_index);
    const bool on_sheet = !hikaru_view_is_hidden(state, view) && sheet_index == view->sheet_index;
    if (!on_sheet) {
        return true;
    }

    int fullscreen = -1;
    for (int candidate = 0; candidate < state->view_count; ++candidate) {
        const struct hikaru_view *other = &state->views[candidate];
        if (!hikaru_view_is_hidden(state, other) && other->workspace_index == view->workspace_index &&
            other->sheet_index == view->sheet_index && other->arrangement == HIKARU_ARRANGE_FULLSCREEN) {
            if (fullscreen < 0 || other->stack_rank >= state->views[fullscreen].stack_rank) {
                fullscreen = candidate;
            }
        }
    }
    if (fullscreen >= 0) {
        if (index != fullscreen) {
            return true;
        }
        presentation->stack_layer = HIKARU_STACK_FULLSCREEN;
        presentation->visible = true;
        presentation->activated = state->focus.view_index == index;
        presentation->geometry = output_geometry;
        return true;
    }

    const enum hikaru_layout_mode layout = state->sheets[view->sheet_index].layout;
    if (layout == HIKARU_LAYOUT_FULL) {
        int shown = -1;
        int best_rank = -1;
        for (int candidate = 0; candidate < state->view_count; ++candidate) {
            const struct hikaru_view *other = &state->views[candidate];
            if (hikaru_view_is_hidden(state, other) || other->workspace_index != view->workspace_index ||
                other->sheet_index != view->sheet_index) {
                continue;
            }
            if (state->focus.view_index == candidate) {
                shown = candidate;
                break;
            }
            if (shown < 0 || other->stack_rank >= best_rank) {
                shown = candidate;
                best_rank = other->stack_rank;
            }
        }
        if (index != shown) {
            return true;
        }
    }
    /* One window as large as it gets, short of fullscreen: all that panels
     * leave, which are drawn over it. */
    if (layout == HIKARU_LAYOUT_FULL || view->arrangement == HIKARU_ARRANGE_MAXIMIZED) {
        presentation->visible = true;
        presentation->activated = state->focus.view_index == index;
        presentation->geometry = hikaru_area_with_gap(state, output_geometry, output_index, 0);
        return true;
    }

    if (view->arrangement == HIKARU_ARRANGE_FLOATING || view->parent_view_id >= 0) {
        const struct hikaru_box usable = hikaru_usable_area(state, output_geometry, output_index);
        const bool tracking = state->mode == HIKARU_MODE_MOVE && state->input.grab_view_id == view->id;
        int width = view->width > 0 ? view->width : 640;
        int height = view->height > 0 ? view->height : 480;
        int x = view->floating_x;
        int y = view->floating_y;
        /* A move grab follows the pointer. Clamping here pins a large window
         * and makes the mouse drag look stuck. Drop clamps on the way out. */
        if (!tracking) {
            hikaru_float_reachable(usable, output_geometry, &x, &y, &width, &height);
        }
        presentation->stack_layer = HIKARU_STACK_FLOATING;
        presentation->clip_content = false;
        presentation->visible = true;
        presentation->activated = state->focus.view_index == index;
        presentation->geometry = (struct hikaru_box){
            .x = output_geometry.x + x, .y = output_geometry.y + y, .width = width, .height = height
        };
        return true;
    }

    int tiled[HIKARU_MAX_VIEWS];
    int tiled_count = 0;
    hikaru_collect_tiled(state, view->workspace_index, view->sheet_index, tiled, &tiled_count);
    if (tiled_count == 0) {
        return true;
    }
    int slot = -1;
    for (int position = 0; position < tiled_count; ++position) {
        if (tiled[position] == index) {
            slot = position;
            break;
        }
    }
    if (slot < 0) {
        return true;
    }
    if (layout == HIKARU_LAYOUT_STACK) {
        int shown = -1;
        int best_rank = -1;
        if (state->focus.view_index >= 0 && state->views[state->focus.view_index].arrangement == HIKARU_ARRANGE_TILED &&
            state->views[state->focus.view_index].sheet_index == view->sheet_index) {
            shown = state->focus.view_index;
        } else {
            for (int position = 0; position < tiled_count; ++position) {
                const int candidate = tiled[position];
                if (shown < 0 || state->views[candidate].stack_rank >= best_rank) {
                    shown = candidate;
                    best_rank = state->views[candidate].stack_rank;
                }
            }
        }
        if (index != shown) {
            return true;
        }
        presentation->visible = true;
        presentation->activated = state->focus.view_index == index;
        presentation->geometry = output_geometry;
        return true;
    }
    const struct hikaru_box usable = hikaru_usable_area(state, output_geometry, output_index);
    if (layout == HIKARU_LAYOUT_GRID) {
        return hikaru_present_grid(state, index, slot, tiled, tiled_count, usable, output_index, presentation);
    }
    if (layout == HIKARU_LAYOUT_SCROLL) {
        return hikaru_present_scroll(state, index, slot, tiled, tiled_count, usable, presentation);
    }
    int widths[HIKARU_MAX_VIEWS];
    hikaru_split_widths(state, tiled, tiled_count, usable.width, widths);
    const int gap_total = tiled_count > 1 ? state->appearance.gap_inner * (tiled_count - 1) : 0;
    const bool separate = gap_total > 0 && usable.width - gap_total >= tiled_count;
    int x = usable.x;
    for (int position = 0; position < slot; ++position) {
        x += widths[position];
        if (separate) {
            x += state->appearance.gap_inner;
        }
    }
    presentation->visible = true;
    presentation->activated = state->focus.view_index == index;
    presentation->geometry = (struct hikaru_box){
        .x = x, .y = usable.y, .width = widths[slot], .height = usable.height
    };
    return true;
}

bool hikaru_state_view_presentation(const struct hikaru_state *state, int view_id,
        struct hikaru_view_presentation *presentation) {
    if (!hikaru_place_view(state, view_id, presentation)) {
        return false;
    }
    /* Every shown window is told it is tiled on all four edges, floating ones
     * included. Toolkits then draw square corners and no drop shadows; the
     * border and the resize edges are the compositor's (ADR 0018). */
    if (presentation->visible) {
        presentation->tiled_edges = HIKARU_EDGE_TOP | HIKARU_EDGE_BOTTOM | HIKARU_EDGE_LEFT | HIKARU_EDGE_RIGHT;
    }
    /* A window from a jail draws inside its frame and nowhere else. */
    if (hikaru_state_view_jail(state, view_id) != NULL) {
        presentation->clip_content = true;
    }
    return true;
}

bool hikaru_state_input_devices(struct hikaru_state *state, int keyboards, int pointers) {
    if (state == NULL || keyboards < 0 || keyboards > 64 || pointers < 0 || pointers > 64) {
        return false;
    }
    state->input.keyboard_count = keyboards;
    state->input.pointer_count = pointers;
    if (pointers == 0) {
        state->input.pointer_surface_id = -1;
    }
    return true;
}

bool hikaru_state_input_touches(struct hikaru_state *state, int touches) {
    if (state == NULL || touches < 0 || touches > 64) {
        return false;
    }
    state->input.touch_count = touches;
    return true;
}

void hikaru_state_input_key(struct hikaru_state *state, uint32_t keycode, bool pressed) {
    size_t index = 0;
    while (index < state->input.pressed_key_count && state->input.pressed_keys[index] != keycode) {
        ++index;
    }
    if (pressed && index == state->input.pressed_key_count && index < 32) {
        state->input.pressed_keys[state->input.pressed_key_count++] = keycode;
    } else if (!pressed && index < state->input.pressed_key_count) {
        for (; index + 1 < state->input.pressed_key_count; ++index) {
            state->input.pressed_keys[index] = state->input.pressed_keys[index + 1];
        }
        state->input.pressed_keys[--state->input.pressed_key_count] = 0;
    }
}

static bool hikaru_action_allowed_while_locked(enum hikaru_action_type type) {
    return type == HIKARU_ACTION_POINTER_MOVE || type == HIKARU_ACTION_POINTER_SURFACE ||
        type == HIKARU_ACTION_LOCK || type == HIKARU_ACTION_LOCK_READY || type == HIKARU_ACTION_UNLOCK;
}

static char hikaru_action_symbol(const struct hikaru_action *action) {
    if (action->target_id >= 32 && action->target_id < 127) {
        return (char)action->target_id;
    }
    return 0;
}

static bool hikaru_sheet_has_fullscreen(const struct hikaru_state *state, int sheet_index) {
    for (int index = 0; index < state->view_count; ++index) {
        const struct hikaru_view *view = &state->views[index];
        if (!hikaru_view_is_hidden(state, view) && view->sheet_index == sheet_index &&
            view->arrangement == HIKARU_ARRANGE_FULLSCREEN) {
            return true;
        }
    }
    return false;
}

static bool hikaru_focus_candidate(const struct hikaru_state *state, int index) {
    if (index < 0 || index >= state->view_count) {
        return false;
    }
    const struct hikaru_view *view = &state->views[index];
    if (hikaru_view_is_hidden(state, view) || view->workspace_index != state->focus.workspace_index ||
        view->sheet_index != state->focus.sheet_index) {
        return false;
    }
    if (hikaru_sheet_has_fullscreen(state, view->sheet_index)) {
        return view->arrangement == HIKARU_ARRANGE_FULLSCREEN;
    }
    if (state->sheets[view->sheet_index].layout == HIKARU_LAYOUT_GRID &&
        view->arrangement == HIKARU_ARRANGE_TILED) {
        return true;
    }
    struct hikaru_view_presentation presentation;
    return hikaru_state_view_presentation(state, view->id, &presentation) && presentation.visible;
}

static bool hikaru_switch_sheet(struct hikaru_state *state, int sheet_index, struct hikaru_change_set *changes) {
    if (sheet_index < 0 || sheet_index >= state->sheet_count ||
        state->sheets[sheet_index].workspace_index != state->focus.workspace_index) {
        return false;
    }
    int view_index = hikaru_state_view_index_from_id(state, state->sheets[sheet_index].last_view_id);
    if (view_index < 0 || hikaru_view_is_hidden(state, &state->views[view_index]) ||
        state->views[view_index].sheet_index != sheet_index) {
        view_index = -1;
        for (int index = state->view_count - 1; index >= 0; --index) {
            if (!hikaru_view_is_hidden(state, &state->views[index]) &&
                state->views[index].sheet_index == sheet_index) {
                view_index = index;
                break;
            }
        }
    }
    if (!hikaru_state_set_focus(state, state->focus.workspace_index, sheet_index, view_index)) {
        return false;
    }
    *changes = (struct hikaru_change_set){ .flags = HIKARU_CHANGE_FOCUS | HIKARU_CHANGE_VIEWS };
    return true;
}

static bool hikaru_focus_output_index(struct hikaru_state *state, int output_index,
        struct hikaru_change_set *changes) {
    if (output_index < 0 || output_index >= state->output_count) {
        return false;
    }
    if (state->outputs[output_index].id == state->focus.output_id) {
        return false;
    }
    const int workspace = state->outputs[output_index].workspace_index;
    int sheet = state->workspaces[workspace].last_sheet_index;
    if (sheet < 0 || sheet >= state->sheet_count ||
        state->sheets[sheet].workspace_index != workspace) {
        sheet = hikaru_first_sheet(state, workspace);
    }
    const int previous_output = state->focus.output_id;
    const int previous_workspace = state->focus.workspace_index;
    state->focus.output_id = state->outputs[output_index].id;
    state->focus.workspace_index = workspace;
    struct hikaru_change_set switched = {0};
    if (sheet < 0 || !hikaru_switch_sheet(state, sheet, &switched)) {
        state->focus.output_id = previous_output;
        state->focus.workspace_index = previous_workspace;
        return false;
    }
    changes->flags |= switched.flags;
    return true;
}

static bool hikaru_focus_output_direction(struct hikaru_state *state, int direction,
        struct hikaru_change_set *changes) {
    const int current = hikaru_state_output_index_from_id(state, state->focus.output_id);
    if (current < 0 || state->output_count <= 1 || (direction != 1 && direction != -1)) {
        return false;
    }
    for (int offset = 1; offset < state->output_count; ++offset) {
        const int candidate = (current + direction * offset + state->output_count) % state->output_count;
        struct hikaru_box geometry;
        if (!hikaru_state_output_geometry(state, state->outputs[candidate].id, &geometry)) {
            continue;
        }
        return hikaru_focus_output_index(state, candidate, changes);
    }
    return false;
}

static bool hikaru_focus_view_follow(struct hikaru_state *state, int view_index,
        struct hikaru_change_set *changes) {
    if (!hikaru_view_is_valid_index(state, view_index)) {
        return false;
    }
    struct hikaru_view *view = &state->views[view_index];
    if (!view->mapped || view->scratchpad_stashed || hikaru_group_hides_view(state, view)) {
        return false;
    }
    if (view_index == state->focus.view_index &&
        view->workspace_index == state->focus.workspace_index &&
        view->sheet_index == state->focus.sheet_index) {
        return false;
    }
    const int workspace = view->workspace_index;
    const int sheet = view->sheet_index;
    const int origin_view_id = state->focus.view_index >= 0 ?
        state->views[state->focus.view_index].id : -1;
    const int origin_workspace = state->focus.workspace_index;
    const int saved_focus_return = state->focus_return_id;
    const int saved_workspace_return = state->workspace_return_index;
    const int previous_output = state->focus.output_id;
    const int holder = hikaru_output_for_workspace(state, workspace, state->focus.output_id);
    const int output_index = hikaru_state_output_index_from_id(state, state->focus.output_id);
    int reassigned = -1;
    int reassigned_workspace = -1;
    if (holder >= 0) {
        state->focus.output_id = state->outputs[holder].id;
    } else if (output_index >= 0 && state->outputs[output_index].workspace_index != workspace) {
        reassigned = output_index;
        reassigned_workspace = state->outputs[output_index].workspace_index;
        if (!hikaru_state_reassign_output_workspace(state, output_index, workspace)) {
            return false;
        }
    }
    if (!hikaru_state_set_focus(state, workspace, sheet, view_index)) {
        state->focus.output_id = previous_output;
        if (reassigned >= 0) {
            hikaru_state_reassign_output_workspace(state, reassigned, reassigned_workspace);
        }
        state->focus_return_id = saved_focus_return;
        state->workspace_return_index = saved_workspace_return;
        return false;
    }
    /* Reassign repairs focus before the target view is selected. The back
     * target is the view and workspace this jump left. */
    if (origin_view_id >= 0 && origin_view_id != state->views[view_index].id) {
        state->focus_return_id = origin_view_id;
    } else {
        state->focus_return_id = saved_focus_return;
    }
    if (origin_workspace != workspace) {
        state->workspace_return_index = origin_workspace;
    } else {
        state->workspace_return_index = saved_workspace_return;
    }
    changes->flags |= HIKARU_CHANGE_FOCUS | HIKARU_CHANGE_VIEWS;
    return true;
}

static int hikaru_next_urgent_view(const struct hikaru_state *state) {
    if (state->view_count <= 0) {
        return -1;
    }
    const int start = state->focus.view_index;
    for (int step = 1; step <= state->view_count; ++step) {
        const int index = start < 0 ? step - 1 : (start + step) % state->view_count;
        const struct hikaru_view *view = &state->views[index];
        if (!view->urgent || !view->mapped || view->scratchpad_stashed ||
            hikaru_group_hides_view(state, view)) {
            continue;
        }
        return index;
    }
    return -1;
}

static bool hikaru_switch_workspace(struct hikaru_state *state, int workspace_index, struct hikaru_change_set *changes) {
    if (workspace_index < 0 || workspace_index >= state->workspace_count ||
        hikaru_first_sheet(state, workspace_index) < 0) {
        return false;
    }
    /* An output that already shows this workspace keeps it. Focus moves there.
     * Only an unshown workspace is placed on the focused output. */
    const int origin_view_id = state->focus.view_index >= 0 ?
        state->views[state->focus.view_index].id : -1;
    const int origin_workspace = state->focus.workspace_index;
    const int holder = hikaru_output_for_workspace(state, workspace_index, state->focus.output_id);
    const int output_index = hikaru_state_output_index_from_id(state, state->focus.output_id);
    if (holder >= 0) {
        state->focus.output_id = state->outputs[holder].id;
    } else if (output_index >= 0 &&
        !hikaru_state_reassign_output_workspace(state, output_index, workspace_index)) {
        return false;
    }
    int sheet_index = state->workspaces[workspace_index].last_sheet_index;
    if (sheet_index < 0 || state->sheets[sheet_index].workspace_index != workspace_index) {
        sheet_index = hikaru_first_sheet(state, workspace_index);
    }
    state->focus.workspace_index = workspace_index;
    if (!hikaru_switch_sheet(state, sheet_index, changes)) {
        return false;
    }
    if (origin_view_id >= 0 && (state->focus.view_index < 0 ||
            state->views[state->focus.view_index].id != origin_view_id)) {
        state->focus_return_id = origin_view_id;
    }
    if (state->focus.workspace_index != origin_workspace) {
        state->workspace_return_index = origin_workspace;
    }
    return true;
}

static void hikaru_begin_grab(struct hikaru_state *state, struct hikaru_view *view) {
    struct hikaru_view_presentation presentation;
    state->input.grab_view_id = view->id;
    state->input.grab_origin_x = (int)state->input.pointer_x;
    state->input.grab_origin_y = (int)state->input.pointer_y;
    if (hikaru_state_view_presentation(state, view->id, &presentation) && presentation.visible) {
        state->input.grab_geom_x = presentation.geometry.x;
        state->input.grab_geom_y = presentation.geometry.y;
        state->input.grab_width = presentation.geometry.width;
        state->input.grab_height = presentation.geometry.height;
    } else {
        state->input.grab_geom_x = view->floating_x;
        state->input.grab_geom_y = view->floating_y;
        state->input.grab_width = view->width;
        state->input.grab_height = view->height;
    }
}

static int hikaru_box_center_x(struct hikaru_box box) {
    return box.x + box.width / 2;
}

static int hikaru_box_center_y(struct hikaru_box box) {
    return box.y + box.height / 2;
}

static bool hikaru_direction_delta(enum hikaru_direction direction, int dx, int dy,
        int *primary, int *secondary) {
    switch (direction) {
    case HIKARU_DIR_LEFT:
        if (dx >= 0) return false;
        *primary = -dx;
        *secondary = dy < 0 ? -dy : dy;
        return true;
    case HIKARU_DIR_RIGHT:
        if (dx <= 0) return false;
        *primary = dx;
        *secondary = dy < 0 ? -dy : dy;
        return true;
    case HIKARU_DIR_UP:
        if (dy >= 0) return false;
        *primary = -dy;
        *secondary = dx < 0 ? -dx : dx;
        return true;
    case HIKARU_DIR_DOWN:
        if (dy <= 0) return false;
        *primary = dy;
        *secondary = dx < 0 ? -dx : dx;
        return true;
    }
    return false;
}

static bool hikaru_ranges_overlap(int origin, int origin_length, int other, int other_length) {
    return (int64_t)origin < (int64_t)other + other_length &&
        (int64_t)other < (int64_t)origin + origin_length;
}

static int hikaru_perpendicular_distance(struct hikaru_box from, struct hikaru_box to,
        enum hikaru_direction direction) {
    const bool horizontal = direction == HIKARU_DIR_LEFT || direction == HIKARU_DIR_RIGHT;
    const int from_center = horizontal ? hikaru_box_center_y(from) : hikaru_box_center_x(from);
    const int to_center = horizontal ? hikaru_box_center_y(to) : hikaru_box_center_x(to);
    return to_center > from_center ? to_center - from_center : from_center - to_center;
}

static int hikaru_spatial_neighbor(const struct hikaru_state *state, int origin,
        enum hikaru_direction direction, bool tiled_only, bool same_workspace) {
    struct hikaru_view_presentation from;
    if (origin < 0 || origin >= state->view_count ||
        !hikaru_state_view_presentation(state, state->views[origin].id, &from) || !from.visible) {
        return -1;
    }
    int best = -1;
    int best_tier = 2;
    int best_primary = 0;
    int best_secondary = 0;
    int64_t best_gap = 0;
    const int from_x = hikaru_box_center_x(from.geometry);
    const int from_y = hikaru_box_center_y(from.geometry);
    for (int index = 0; index < state->view_count; ++index) {
        struct hikaru_view_presentation presentation;
        int primary = 0;
        int secondary = 0;
        bool beyond = false;
        bool overlap = false;
        int64_t gap = 0;
        if (index == origin) {
            continue;
        }
        if (same_workspace &&
            state->views[index].workspace_index != state->views[origin].workspace_index) {
            continue;
        }
        if (tiled_only && state->views[index].arrangement != HIKARU_ARRANGE_TILED) {
            continue;
        }
        if (!hikaru_state_view_presentation(state, state->views[index].id, &presentation) ||
            !presentation.visible) {
            continue;
        }
        const struct hikaru_box box = presentation.geometry;
        switch (direction) {
        case HIKARU_DIR_LEFT:
            beyond = (int64_t)box.x + box.width <= from.geometry.x;
            if (beyond) {
                gap = (int64_t)from.geometry.x - ((int64_t)box.x + box.width);
                overlap = hikaru_ranges_overlap(from.geometry.y, from.geometry.height, box.y, box.height);
            }
            break;
        case HIKARU_DIR_RIGHT:
            beyond = (int64_t)box.x >= (int64_t)from.geometry.x + from.geometry.width;
            if (beyond) {
                gap = (int64_t)box.x - ((int64_t)from.geometry.x + from.geometry.width);
                overlap = hikaru_ranges_overlap(from.geometry.y, from.geometry.height, box.y, box.height);
            }
            break;
        case HIKARU_DIR_UP:
            beyond = (int64_t)box.y + box.height <= from.geometry.y;
            if (beyond) {
                gap = (int64_t)from.geometry.y - ((int64_t)box.y + box.height);
                overlap = hikaru_ranges_overlap(from.geometry.x, from.geometry.width, box.x, box.width);
            }
            break;
        case HIKARU_DIR_DOWN:
            beyond = (int64_t)box.y >= (int64_t)from.geometry.y + from.geometry.height;
            if (beyond) {
                gap = (int64_t)box.y - ((int64_t)from.geometry.y + from.geometry.height);
                overlap = hikaru_ranges_overlap(from.geometry.x, from.geometry.width, box.x, box.width);
            }
            break;
        default:
            return -1;
        }
        /* A window fully past this edge and still overlapping the other axis
         * is the neighbor, including one on the next output. Center distance
         * alone treats a tall portrait panel as "down" from a landscape one. */
        if (beyond && overlap) {
            secondary = hikaru_perpendicular_distance(from.geometry, box, direction);
            if (best_tier != 0 || gap < best_gap || (gap == best_gap && secondary < best_secondary)) {
                best = index;
                best_tier = 0;
                best_gap = gap;
                best_secondary = secondary;
            }
            continue;
        }
        if (best_tier == 0 ||
            state->views[index].workspace_index != state->views[origin].workspace_index ||
            !hikaru_direction_delta(direction,
                hikaru_box_center_x(box) - from_x, hikaru_box_center_y(box) - from_y,
                &primary, &secondary)) {
            continue;
        }
        if (best < 0 || best_tier > 1 || primary < best_primary ||
            (primary == best_primary && secondary < best_secondary)) {
            best = index;
            best_tier = 1;
            best_primary = primary;
            best_secondary = secondary;
        }
    }
    return best;
}

/* Neighbor by output box, not by center. A portrait panel beside a landscape
 * panel has a lower center, but it is still the output to the right. */
static int hikaru_output_in_direction(const struct hikaru_state *state, enum hikaru_direction direction) {
    struct hikaru_box from;
    if (!hikaru_state_output_geometry(state, state->focus.output_id, &from)) {
        return -1;
    }
    int best = -1;
    int64_t best_gap = 0;
    bool best_overlap = false;
    for (int index = 0; index < state->output_count; ++index) {
        struct hikaru_box box;
        int64_t gap = 0;
        bool overlap = false;
        if (state->outputs[index].id == state->focus.output_id ||
            !hikaru_state_output_geometry(state, state->outputs[index].id, &box)) {
            continue;
        }
        switch (direction) {
        case HIKARU_DIR_LEFT:
            if ((int64_t)box.x + box.width > from.x) {
                continue;
            }
            gap = (int64_t)from.x - ((int64_t)box.x + box.width);
            overlap = hikaru_ranges_overlap(from.y, from.height, box.y, box.height);
            break;
        case HIKARU_DIR_RIGHT:
            if ((int64_t)box.x < (int64_t)from.x + from.width) {
                continue;
            }
            gap = (int64_t)box.x - ((int64_t)from.x + from.width);
            overlap = hikaru_ranges_overlap(from.y, from.height, box.y, box.height);
            break;
        case HIKARU_DIR_UP:
            if ((int64_t)box.y + box.height > from.y) {
                continue;
            }
            gap = (int64_t)from.y - ((int64_t)box.y + box.height);
            overlap = hikaru_ranges_overlap(from.x, from.width, box.x, box.width);
            break;
        case HIKARU_DIR_DOWN:
            if ((int64_t)box.y < (int64_t)from.y + from.height) {
                continue;
            }
            gap = (int64_t)box.y - ((int64_t)from.y + from.height);
            overlap = hikaru_ranges_overlap(from.x, from.width, box.x, box.width);
            break;
        default:
            return -1;
        }
        const bool better = best < 0 || (overlap && !best_overlap) ||
            (overlap == best_overlap && gap < best_gap);
        if (better) {
            best = index;
            best_gap = gap;
            best_overlap = overlap;
        }
    }
    return best;
}

static void hikaru_clamp_floating(struct hikaru_state *state, struct hikaru_view *view) {
    const int output_index = hikaru_output_for_workspace(state, view->workspace_index, state->focus.output_id);
    struct hikaru_box output;
    if (output_index < 0 || !hikaru_state_output_geometry(state, state->outputs[output_index].id, &output)) {
        return;
    }
    const struct hikaru_box usable = hikaru_usable_area(state, output, output_index);
    int width = view->width > 0 ? view->width : 640;
    int height = view->height > 0 ? view->height : 480;
    if (width > usable.width) {
        width = usable.width;
    }
    if (height > usable.height) {
        height = usable.height;
    }
    const int origin_x = usable.x - output.x;
    const int origin_y = usable.y - output.y;
    if (view->floating_x < origin_x) {
        view->floating_x = origin_x;
    }
    if (view->floating_y < origin_y) {
        view->floating_y = origin_y;
    }
    if (view->floating_x + width > origin_x + usable.width) {
        view->floating_x = origin_x + usable.width - width;
    }
    if (view->floating_y + height > origin_y + usable.height) {
        view->floating_y = origin_y + usable.height - height;
    }
    view->width = width;
    view->height = height;
}

/* Where a moved floating window rests: as presented (hikaru_float_reachable),
 * so the stored box and the screen agree. */
static void hikaru_settle_floating(struct hikaru_state *state, struct hikaru_view *view) {
    const int output_index = hikaru_output_for_workspace(state, view->workspace_index, state->focus.output_id);
    struct hikaru_box output;
    if (output_index < 0 || !hikaru_state_output_geometry(state, state->outputs[output_index].id, &output)) {
        return;
    }
    const struct hikaru_box usable = hikaru_usable_area(state, output, output_index);
    int width = view->width > 0 ? view->width : 640;
    int height = view->height > 0 ? view->height : 480;
    hikaru_float_reachable(usable, output, &view->floating_x, &view->floating_y, &width, &height);
    view->width = width;
    view->height = height;
}

/* A floating window whose center a keyboard move put on another output
 * joins that output's shown workspace and sheet, keeping its place on the
 * screen. Returns true when it moved. */
static bool hikaru_float_follow_center(struct hikaru_state *state, int view_index) {
    struct hikaru_view *view = &state->views[view_index];
    const int from = hikaru_output_for_workspace(state, view->workspace_index, state->focus.output_id);
    struct hikaru_box output;
    if (from < 0 || !hikaru_state_output_geometry(state, state->outputs[from].id, &output)) {
        return false;
    }
    const int width = view->width > 0 ? view->width : 640;
    const int height = view->height > 0 ? view->height : 480;
    const int64_t center_x = (int64_t)output.x + view->floating_x + width / 2;
    const int64_t center_y = (int64_t)output.y + view->floating_y + height / 2;
    for (int index = 0; index < state->output_count; ++index) {
        struct hikaru_box other;
        if (index == from || !hikaru_state_output_geometry(state, state->outputs[index].id, &other) ||
            center_x < other.x || center_y < other.y ||
            center_x >= (int64_t)other.x + other.width || center_y >= (int64_t)other.y + other.height) {
            continue;
        }
        const int workspace = state->outputs[index].workspace_index;
        if (workspace < 0 || workspace >= state->workspace_count || workspace == view->workspace_index) {
            return false;
        }
        const int sheet = hikaru_active_sheet_for_workspace(state, workspace);
        if (sheet < 0) {
            return false;
        }
        view->floating_x += output.x - other.x;
        view->floating_y += output.y - other.y;
        view->workspace_index = workspace;
        view->sheet_index = sheet;
        if (state->focus.view_index == view_index) {
            hikaru_state_set_focus(state, workspace, sheet, view_index);
        }
        return true;
    }
    return false;
}

static bool hikaru_resize_split_width(struct hikaru_state *state, int view_index, bool grow) {
    struct hikaru_view *view = &state->views[view_index];
    if (view->arrangement != HIKARU_ARRANGE_TILED ||
        state->sheets[view->sheet_index].layout != HIKARU_LAYOUT_SPLIT) {
        return false;
    }
    int tiled[HIKARU_MAX_VIEWS];
    int tiled_count = 0;
    hikaru_collect_tiled(state, view->workspace_index, view->sheet_index, tiled, &tiled_count);
    int slot = -1;
    for (int position = 0; position < tiled_count; ++position) {
        if (tiled[position] == view_index) {
            slot = position;
            break;
        }
    }
    if (tiled_count < 2 || slot < 0) {
        return false;
    }
    const int output_index = hikaru_output_for_workspace(state, view->workspace_index, state->focus.output_id);
    struct hikaru_box output;
    if (output_index < 0 || !hikaru_state_output_geometry(state, state->outputs[output_index].id, &output)) {
        return false;
    }
    const struct hikaru_box usable = hikaru_usable_area(state, output, output_index);
    int widths[HIKARU_MAX_VIEWS];
    hikaru_split_widths(state, tiled, tiled_count, usable.width, widths);
    for (int position = 0; position < tiled_count; ++position) {
        if (state->views[tiled[position]].tile_span <= 0) {
            state->views[tiled[position]].tile_span = widths[position];
        }
    }
    const int neighbor = grow ? (slot + 1 < tiled_count ? slot + 1 : slot - 1) :
        (slot > 0 ? slot - 1 : slot + 1);
    if (neighbor == slot) {
        return false;
    }
    struct hikaru_view *other = &state->views[tiled[neighbor]];
    const int delta = grow ? 10 : -10;
    const int self_span = view->tile_span + delta;
    const int other_span = other->tile_span - delta;
    if (self_span < 64 || other_span < 64) {
        return false;
    }
    view->tile_span = self_span;
    other->tile_span = other_span;
    return true;
}

/* 1: tiled grid changed. 0: this axis has no neighbor, so the caller may
 * detach the view and resize it as floating. -1: leave the view unchanged. */
static int hikaru_resize_grid(struct hikaru_state *state, int view_index, char symbol) {
    struct hikaru_view *view = &state->views[view_index];
    const bool horizontal = symbol == 'h' || symbol == 'l';
    const bool vertical = symbol == 'j' || symbol == 'k';
    if (view->arrangement != HIKARU_ARRANGE_TILED ||
        state->sheets[view->sheet_index].layout != HIKARU_LAYOUT_GRID ||
        (!horizontal && !vertical)) {
        return -1;
    }
    int tiled[HIKARU_MAX_VIEWS];
    int tiled_count = 0;
    hikaru_collect_tiled(state, view->workspace_index, view->sheet_index, tiled, &tiled_count);
    int slot = -1;
    for (int position = 0; position < tiled_count; ++position) {
        if (tiled[position] == view_index) {
            slot = position;
            break;
        }
    }
    const int output_index = hikaru_output_for_workspace(state, view->workspace_index, state->focus.output_id);
    struct hikaru_box output;
    if (slot < 0 || output_index < 0 ||
        !hikaru_state_output_geometry(state, state->outputs[output_index].id, &output)) {
        return -1;
    }
    const struct hikaru_box usable = hikaru_usable_area(state, output, output_index);
    const int gap = state->appearance.gap_inner;
    int capacity_x = hikaru_grid_slots(usable.width, gap, HIKARU_GRID_MIN_TILE);
    int capacity_y = hikaru_grid_slots(usable.height, gap, HIKARU_GRID_MIN_TILE);
    if (capacity_x > HIKARU_MAX_VIEWS) {
        capacity_x = HIKARU_MAX_VIEWS;
    }
    if (capacity_y > HIKARU_MAX_VIEWS) {
        capacity_y = HIKARU_MAX_VIEWS;
    }
    int capacity = capacity_x * capacity_y;
    if (capacity < 1) {
        capacity = 1;
    }
    if (capacity > tiled_count) {
        capacity = tiled_count;
    }
    int anchor_slot = 0;
    const int focus = state->focus.view_index;
    if (focus >= 0 && state->views[focus].arrangement == HIKARU_ARRANGE_TILED &&
        state->views[focus].sheet_index == view->sheet_index &&
        state->views[focus].workspace_index == view->workspace_index &&
        !hikaru_view_is_hidden(state, &state->views[focus])) {
        for (int position = 0; position < tiled_count; ++position) {
            if (tiled[position] == focus) {
                anchor_slot = position;
                break;
            }
        }
    }
    const int begin = (anchor_slot / capacity) * capacity;
    int visible_count = tiled_count - begin;
    if (visible_count > capacity) {
        visible_count = capacity;
    }
    const int local = slot - begin;
    if (local < 0 || local >= visible_count || usable.width < 1 || usable.height < 1) {
        return -1;
    }
    int columns = 1;
    int rows = 1;
    hikaru_grid_choose(visible_count, usable.width, usable.height, gap, &columns, &rows);
    const int row = local / columns;
    const int column = local % columns;
    const int row_start = row * columns;
    int row_count = visible_count - row_start;
    if (row_count > columns) {
        row_count = columns;
    }
    if (column >= row_count || row >= rows) {
        return -1;
    }
    if (horizontal && row_count < 2) {
        return 0;
    }
    if (vertical && rows < 2) {
        return 0;
    }
    int row_indices[HIKARU_MAX_VIEWS];
    int row_heads[HIKARU_MAX_VIEWS];
    int widths[HIKARU_MAX_VIEWS];
    int heights[HIKARU_MAX_VIEWS];
    for (int cursor = 0; cursor < row_count; ++cursor) {
        row_indices[cursor] = tiled[begin + row_start + cursor];
    }
    for (int cursor = 0; cursor < rows; ++cursor) {
        row_heads[cursor] = tiled[begin + cursor * columns];
    }
    hikaru_span_sizes(state, row_indices, row_count, usable.width, false, widths);
    hikaru_span_sizes(state, row_heads, rows, usable.height, true, heights);
    const int delta = (symbol == 'l' || symbol == 'j') ? 10 : -10;
    if (horizontal) {
        const int neighbor = symbol == 'l' ?
            (column + 1 < row_count ? column + 1 : column - 1) :
            (column > 0 ? column - 1 : column + 1);
        const int self_span = widths[column] + delta;
        const int other_span = widths[neighbor] - delta;
        if (neighbor == column || self_span < 64 || other_span < 64) {
            return -1;
        }
        for (int cursor = 0; cursor < row_count; ++cursor) {
            state->views[row_indices[cursor]].tile_span = widths[cursor];
        }
        state->views[row_indices[column]].tile_span = self_span;
        state->views[row_indices[neighbor]].tile_span = other_span;
        return 1;
    }
    const int neighbor = symbol == 'j' ?
        (row + 1 < rows ? row + 1 : row - 1) :
        (row > 0 ? row - 1 : row + 1);
    const int self_span = heights[row] + delta;
    const int other_span = heights[neighbor] - delta;
    if (neighbor == row || self_span < 64 || other_span < 64) {
        return -1;
    }
    for (int cursor = 0; cursor < rows; ++cursor) {
        int height = heights[cursor];
        const int start = cursor * columns;
        int count = visible_count - start;
        if (cursor == row) {
            height = self_span;
        } else if (cursor == neighbor) {
            height = other_span;
        }
        if (count > columns) {
            count = columns;
        }
        for (int cell = 0; cell < count; ++cell) {
            state->views[tiled[begin + start + cell]].tile_span_y = height;
        }
    }
    return 1;
}

static bool hikaru_resize_floating(struct hikaru_state *state, struct hikaru_view *view, char symbol);

static void hikaru_adopt_floating_box(struct hikaru_state *state, struct hikaru_view *view) {
    if (view->arrangement == HIKARU_ARRANGE_FLOATING) {
        view->restored_arrangement = HIKARU_ARRANGE_FLOATING;
        view->floating_valid = true;
        return;
    }
    struct hikaru_view_presentation presentation;
    if (hikaru_state_view_presentation(state, view->id, &presentation) && presentation.visible &&
        presentation.geometry.width > 0 && presentation.geometry.height > 0) {
        struct hikaru_box output;
        if (hikaru_state_output_geometry(state, presentation.output_id, &output)) {
            view->floating_x = presentation.geometry.x - output.x;
            view->floating_y = presentation.geometry.y - output.y;
            view->width = presentation.geometry.width;
            view->height = presentation.geometry.height;
            view->floating_valid = true;
        }
    }
    view->arrangement = HIKARU_ARRANGE_FLOATING;
    view->restored_arrangement = HIKARU_ARRANGE_FLOATING;
}

static bool hikaru_resize_detach(struct hikaru_state *state, struct hikaru_view *view, char symbol) {
    if (view->arrangement == HIKARU_ARRANGE_TILED) {
        hikaru_adopt_floating_box(state, view);
    }
    return hikaru_resize_floating(state, view, symbol);
}

static bool hikaru_resize_floating(struct hikaru_state *state, struct hikaru_view *view, char symbol) {
    int width = view->width > 0 ? view->width : 640;
    int height = view->height > 0 ? view->height : 480;
    if (symbol == 'h') width -= 10;
    else if (symbol == 'l') width += 10;
    else if (symbol == 'j') height += 10;
    else if (symbol == 'k') height -= 10;
    else return false;
    if (width < 64 || height < 64) {
        return false;
    }
    view->width = width;
    view->height = height;
    hikaru_clamp_floating(state, view);
    return view->width >= 64 && view->height >= 64;
}

static bool hikaru_apply_mode_symbol(struct hikaru_state *state, char symbol, struct hikaru_change_set *changes) {
    char name[2] = { symbol, '\0' };
    if (state->mode == HIKARU_MODE_MARK && state->focus.view_index >= 0) {
        const bool ok = hikaru_state_set_mark(state, name, state->views[state->focus.view_index].id);
        hikaru_state_set_mode(state, HIKARU_MODE_NORMAL, changes);
        changes->flags |= HIKARU_CHANGE_MODE;
        return ok;
    }
    if (state->mode == HIKARU_MODE_MARK_JUMP) {
        const int view_id = hikaru_state_mark_view(state, name);
        const int view_index = hikaru_state_view_index_from_id(state, view_id);
        hikaru_state_set_mode(state, HIKARU_MODE_NORMAL, changes);
        if (view_index < 0) {
            return false;
        }
        struct hikaru_view *view = &state->views[view_index];
        int output_index = hikaru_state_output_index_from_id(state, state->focus.output_id);
        if (output_index >= 0) {
            hikaru_state_reassign_output_workspace(state, output_index, view->workspace_index);
        }
        if (!hikaru_state_set_focus(state, view->workspace_index, view->sheet_index, view_index)) {
            return false;
        }
        changes->flags |= HIKARU_CHANGE_FOCUS | HIKARU_CHANGE_VIEWS;
        return true;
    }
    if (state->mode == HIKARU_MODE_GROUP && state->focus.view_index >= 0) {
        const int group_id = hikaru_state_ensure_group(state, name);
        const bool ok = group_id >= 0 &&
            hikaru_state_assign_group(state, state->views[state->focus.view_index].id, group_id);
        hikaru_state_set_mode(state, HIKARU_MODE_NORMAL, changes);
        changes->flags |= HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_MODE | HIKARU_CHANGE_FOCUS;
        return ok;
    }
    if (state->mode == HIKARU_MODE_SHEET) {
        const int ordinal = symbol >= '1' && symbol <= (char)('0' + HIKARU_MAX_SHEETS_PER_WORKSPACE) ?
            symbol - '1' : -1;
        const int sheet = hikaru_state_sheet_ordinal(state, state->focus.workspace_index, ordinal);
        hikaru_state_set_mode(state, HIKARU_MODE_NORMAL, changes);
        return sheet >= 0 && hikaru_switch_sheet(state, sheet, changes);
    }
    if (state->mode == HIKARU_MODE_WORKSPACE) {
        const int workspace = symbol >= '1' && symbol <= (char)('0' + HIKARU_MAX_WORKSPACES) ?
            symbol - '1' : -1;
        hikaru_state_set_mode(state, HIKARU_MODE_NORMAL, changes);
        return hikaru_switch_workspace(state, workspace, changes);
    }
    if (state->mode == HIKARU_MODE_OVERVIEW) {
        struct hikaru_action move = { .type = HIKARU_ACTION_FOCUS_DIR };
        if (symbol == 'h') move.target_id = HIKARU_DIR_LEFT;
        else if (symbol == 'j') move.target_id = HIKARU_DIR_DOWN;
        else if (symbol == 'k') move.target_id = HIKARU_DIR_UP;
        else if (symbol == 'l') move.target_id = HIKARU_DIR_RIGHT;
        else return false;
        return hikaru_state_apply_action(state, &move, changes);
    }
    if (state->mode == HIKARU_MODE_MOVE) {
        if (state->focus.view_index < 0) {
            return false;
        }
        struct hikaru_view *view = &state->views[state->focus.view_index];
        int dx = 0;
        int dy = 0;
        if (view->arrangement == HIKARU_ARRANGE_FULLSCREEN) {
            return false;
        }
        if (symbol == 'h') dx = -24;
        else if (symbol == 'l') dx = 24;
        else if (symbol == 'k') dy = -24;
        else if (symbol == 'j') dy = 24;
        else return false;
        hikaru_adopt_floating_box(state, view);
        view->floating_x += dx;
        view->floating_y += dy;
        view->floating_valid = true;
        if (hikaru_float_follow_center(state, state->focus.view_index)) {
            changes->flags |= HIKARU_CHANGE_FOCUS;
        }
        hikaru_begin_grab(state, view);
        changes->flags |= HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_MODE;
        return true;
    }
    if (state->mode == HIKARU_MODE_RESIZE) {
        if (state->focus.view_index < 0 ||
            (symbol != 'h' && symbol != 'j' && symbol != 'k' && symbol != 'l')) {
            return false;
        }
        struct hikaru_view *view = &state->views[state->focus.view_index];
        if (view->arrangement == HIKARU_ARRANGE_FULLSCREEN || view->arrangement == HIKARU_ARRANGE_MAXIMIZED) {
            return false;
        }
        bool ok = false;
        if (view->arrangement == HIKARU_ARRANGE_FLOATING || view->parent_view_id >= 0) {
            ok = hikaru_resize_floating(state, view, symbol);
        } else if (state->sheets[view->sheet_index].layout == HIKARU_LAYOUT_GRID) {
            const int grid = hikaru_resize_grid(state, state->focus.view_index, symbol);
            if (grid > 0) {
                ok = true;
            } else if (grid == 0) {
                ok = hikaru_resize_detach(state, view, symbol);
            }
        } else if (symbol == 'h' || symbol == 'l') {
            ok = hikaru_resize_split_width(state, state->focus.view_index, symbol == 'l');
        }
        if (!ok) {
            return false;
        }
        changes->flags |= HIKARU_CHANGE_VIEWS;
        return true;
    }
    return false;
}

/* "1" to "maximum" as one digit. atoi() would accept "2x" and overflow on
 * long numbers. */
_Static_assert(HIKARU_MAX_WORKSPACES <= 9 && HIKARU_MAX_SHEETS_PER_WORKSPACE <= 9,
    "action names number workspaces and sheets with one digit");
static int hikaru_action_ordinal(const char *text, int maximum) {
    if (text[0] < '1' || text[0] > '0' + maximum || text[1] != '\0') {
        return -1;
    }
    return text[0] - '1';
}

bool hikaru_action_parse(const char *name, struct hikaru_action *action) {
    if (name == NULL || action == NULL || name[0] == '\0') {
        return false;
    }
    *action = (struct hikaru_action){0};
    if (strcmp(name, "terminal") == 0) action->type = HIKARU_ACTION_TERMINAL;
    else if (strcmp(name, "close") == 0) action->type = HIKARU_ACTION_CLOSE;
    else if (strcmp(name, "focus-next") == 0) action->type = HIKARU_ACTION_FOCUS_NEXT;
    else if (strcmp(name, "focus-previous") == 0) action->type = HIKARU_ACTION_FOCUS_PREVIOUS;
    else if (strcmp(name, "stop") == 0) action->type = HIKARU_ACTION_STOP;
    else if (strcmp(name, "fullscreen") == 0) action->type = HIKARU_ACTION_FULLSCREEN;
    else if (strcmp(name, "maximize") == 0) action->type = HIKARU_ACTION_MAXIMIZE;
    else if (strcmp(name, "minimize") == 0) action->type = HIKARU_ACTION_MINIMIZE;
    else if (strcmp(name, "toggle-float") == 0) action->type = HIKARU_ACTION_TOGGLE_FLOAT;
    else if (strcmp(name, "layout-cycle") == 0) action->type = HIKARU_ACTION_LAYOUT_CYCLE;
    else if (strcmp(name, "group-toggle") == 0) action->type = HIKARU_ACTION_GROUP_TOGGLE;
    else if (strcmp(name, "group-next") == 0) action->type = HIKARU_ACTION_GROUP_NEXT;
    else if (strcmp(name, "group-only") == 0) action->type = HIKARU_ACTION_GROUP_ONLY;
    else if (strcmp(name, "group-consume") == 0) action->type = HIKARU_ACTION_GROUP_CONSUME;
    else if (strcmp(name, "sheet-next") == 0) action->type = HIKARU_ACTION_SHEET_NEXT;
    else if (strcmp(name, "sheet-previous") == 0) action->type = HIKARU_ACTION_SHEET_PREVIOUS;
    else if (strcmp(name, "workspace-next") == 0) action->type = HIKARU_ACTION_WORKSPACE_NEXT;
    else if (strcmp(name, "workspace-previous") == 0) action->type = HIKARU_ACTION_WORKSPACE_PREVIOUS;
    else if (strcmp(name, "lock") == 0) action->type = HIKARU_ACTION_LOCKER;
    else if (strcmp(name, "reload") == 0) action->type = HIKARU_ACTION_RELOAD;
    else if (strcmp(name, "mark-set") == 0) {
        action->type = HIKARU_ACTION_MODE;
        action->target_id = HIKARU_MODE_MARK;
    } else if (strcmp(name, "mark-jump") == 0) {
        action->type = HIKARU_ACTION_MODE;
        action->target_id = HIKARU_MODE_MARK_JUMP;
    } else if (strcmp(name, "mode-group") == 0) {
        action->type = HIKARU_ACTION_MODE;
        action->target_id = HIKARU_MODE_GROUP;
    } else if (strcmp(name, "mode-sheet") == 0) {
        action->type = HIKARU_ACTION_MODE;
        action->target_id = HIKARU_MODE_SHEET;
    } else if (strcmp(name, "mode-workspace") == 0) {
        action->type = HIKARU_ACTION_MODE;
        action->target_id = HIKARU_MODE_WORKSPACE;
    } else if (strcmp(name, "workspace-back") == 0) {
        action->type = HIKARU_ACTION_WORKSPACE_BACK;
    } else if (strncmp(name, "sheet-", 6) == 0 &&
            hikaru_action_ordinal(name + 6, HIKARU_MAX_SHEETS_PER_WORKSPACE) >= 0) {
        action->type = HIKARU_ACTION_SHEET;
        action->target_id = hikaru_action_ordinal(name + 6, HIKARU_MAX_SHEETS_PER_WORKSPACE);
    } else if (strncmp(name, "workspace-", 10) == 0 &&
            hikaru_action_ordinal(name + 10, HIKARU_MAX_WORKSPACES) >= 0) {
        action->type = HIKARU_ACTION_WORKSPACE;
        action->target_id = hikaru_action_ordinal(name + 10, HIKARU_MAX_WORKSPACES);
    } else if (strncmp(name, "move-sheet-", 11) == 0 &&
            hikaru_action_ordinal(name + 11, HIKARU_MAX_SHEETS_PER_WORKSPACE) >= 0) {
        action->type = HIKARU_ACTION_MOVE_SHEET;
        action->target_id = hikaru_action_ordinal(name + 11, HIKARU_MAX_SHEETS_PER_WORKSPACE);
    } else if (strncmp(name, "move-workspace-", 15) == 0 &&
            hikaru_action_ordinal(name + 15, HIKARU_MAX_WORKSPACES) >= 0) {
        action->type = HIKARU_ACTION_MOVE_WORKSPACE;
        action->target_id = hikaru_action_ordinal(name + 15, HIKARU_MAX_WORKSPACES);
    } else if (strcmp(name, "move-output-next") == 0) {
        action->type = HIKARU_ACTION_MOVE_OUTPUT;
        action->target_id = -1;
    } else if (strcmp(name, "move-output-previous") == 0) {
        action->type = HIKARU_ACTION_MOVE_OUTPUT;
        action->target_id = -2;
    } else if (strcmp(name, "focus-left") == 0) {
        action->type = HIKARU_ACTION_FOCUS_DIR;
        action->target_id = HIKARU_DIR_LEFT;
    } else if (strcmp(name, "focus-down") == 0) {
        action->type = HIKARU_ACTION_FOCUS_DIR;
        action->target_id = HIKARU_DIR_DOWN;
    } else if (strcmp(name, "focus-up") == 0) {
        action->type = HIKARU_ACTION_FOCUS_DIR;
        action->target_id = HIKARU_DIR_UP;
    } else if (strcmp(name, "focus-right") == 0) {
        action->type = HIKARU_ACTION_FOCUS_DIR;
        action->target_id = HIKARU_DIR_RIGHT;
    } else if (strcmp(name, "move-left") == 0) {
        action->type = HIKARU_ACTION_MOVE_DIR;
        action->target_id = HIKARU_DIR_LEFT;
    } else if (strcmp(name, "move-down") == 0) {
        action->type = HIKARU_ACTION_MOVE_DIR;
        action->target_id = HIKARU_DIR_DOWN;
    } else if (strcmp(name, "move-up") == 0) {
        action->type = HIKARU_ACTION_MOVE_DIR;
        action->target_id = HIKARU_DIR_UP;
    } else if (strcmp(name, "move-right") == 0) {
        action->type = HIKARU_ACTION_MOVE_DIR;
        action->target_id = HIKARU_DIR_RIGHT;
    } else if (strcmp(name, "mode-resize") == 0) {
        action->type = HIKARU_ACTION_MODE;
        action->target_id = HIKARU_MODE_RESIZE;
    } else if (strcmp(name, "mode-move") == 0) {
        action->type = HIKARU_ACTION_MODE;
        action->target_id = HIKARU_MODE_MOVE;
    } else if (strcmp(name, "overview") == 0) {
        action->type = HIKARU_ACTION_MODE;
        action->target_id = HIKARU_MODE_OVERVIEW;
    } else if (strcmp(name, "clipboard-take") == 0) {
        action->type = HIKARU_ACTION_CLIPBOARD_TAKE;
    } else if (strcmp(name, "clipboard-give") == 0) {
        action->type = HIKARU_ACTION_CLIPBOARD_GIVE;
    } else if (strcmp(name, "scratchpad") == 0) {
        action->type = HIKARU_ACTION_SCRATCHPAD;
    } else if (strcmp(name, "layout-split") == 0) {
        action->type = HIKARU_ACTION_LAYOUT;
        action->target_id = HIKARU_LAYOUT_SPLIT;
    } else if (strcmp(name, "layout-stack") == 0) {
        action->type = HIKARU_ACTION_LAYOUT;
        action->target_id = HIKARU_LAYOUT_STACK;
    } else if (strcmp(name, "layout-full") == 0) {
        action->type = HIKARU_ACTION_LAYOUT;
        action->target_id = HIKARU_LAYOUT_FULL;
    } else if (strcmp(name, "layout-grid") == 0) {
        action->type = HIKARU_ACTION_LAYOUT;
        action->target_id = HIKARU_LAYOUT_GRID;
    } else if (strcmp(name, "layout-scroll") == 0) {
        action->type = HIKARU_ACTION_LAYOUT;
        action->target_id = HIKARU_LAYOUT_SCROLL;
    } else if (strcmp(name, "focus-urgent") == 0) {
        action->type = HIKARU_ACTION_FOCUS_URGENT;
    } else if (strcmp(name, "focus-back") == 0) {
        action->type = HIKARU_ACTION_FOCUS_BACK;
    } else if (strcmp(name, "focus-output-next") == 0) {
        action->type = HIKARU_ACTION_FOCUS_OUTPUT;
        action->target_id = -1;
    } else if (strcmp(name, "focus-output-previous") == 0) {
        action->type = HIKARU_ACTION_FOCUS_OUTPUT;
        action->target_id = -2;
    } else {
        return false;
    }
    return true;
}

static int hikaru_stashed_scratchpad(const struct hikaru_state *state) {
    if (state->scratchpad_recent_id >= 0) {
        const int recent = hikaru_state_view_index_from_id(state, state->scratchpad_recent_id);
        if (recent >= 0 && state->views[recent].scratchpad_member && state->views[recent].scratchpad_stashed) {
            return recent;
        }
    }
    for (int index = state->view_count - 1; index >= 0; --index) {
        if (state->views[index].scratchpad_member && state->views[index].scratchpad_stashed) {
            return index;
        }
    }
    return -1;
}

static bool hikaru_toggle_scratchpad(struct hikaru_state *state, struct hikaru_change_set *changes) {
    if (state->lock != HIKARU_LOCK_NORMAL || state->focus.output_id < 0) {
        return false;
    }
    const int focused = state->focus.view_index;
    if (focused >= 0 && state->views[focused].scratchpad_member &&
        !state->views[focused].scratchpad_stashed) {
        const int back = hikaru_state_view_index_from_id(state, state->scratchpad_return_id);
        state->views[focused].scratchpad_stashed = true;
        state->scratchpad_recent_id = state->views[focused].id;
        state->scratchpad_return_id = -1;
        if (back >= 0) {
            hikaru_state_set_focus(state, state->views[back].workspace_index,
                state->views[back].sheet_index, back);
        }
        hikaru_repair_view_focus(state);
        changes->flags = HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS;
        return true;
    }
    const int stashed = hikaru_stashed_scratchpad(state);
    if (stashed >= 0) {
        struct hikaru_view *view = &state->views[stashed];
        const int previous = focused >= 0 ? state->views[focused].id : -1;
        view->scratchpad_stashed = false;
        view->minimized = false;
        view->workspace_index = state->focus.workspace_index;
        view->sheet_index = state->focus.sheet_index;
        if (view->arrangement != HIKARU_ARRANGE_FLOATING) {
            view->arrangement = HIKARU_ARRANGE_FLOATING;
            view->restored_arrangement = HIKARU_ARRANGE_FLOATING;
        }
        state->scratchpad_return_id = previous;
        if (!hikaru_state_set_focus(state, view->workspace_index, view->sheet_index, stashed)) {
            view->scratchpad_stashed = true;
            state->scratchpad_return_id = -1;
            return false;
        }
        changes->flags = HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS;
        return true;
    }
    if (focused < 0 || !state->views[focused].mapped) {
        return false;
    }
    state->views[focused].scratchpad_member = true;
    state->views[focused].scratchpad_stashed = true;
    state->scratchpad_recent_id = state->views[focused].id;
    state->scratchpad_return_id = -1;
    hikaru_repair_view_focus(state);
    changes->flags = HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS;
    return true;
}

static bool hikaru_cycle_sheet(struct hikaru_state *state, int direction, struct hikaru_change_set *changes) {
    int sheets[HIKARU_MAX_SHEETS_PER_WORKSPACE];
    int count = 0;
    int current = -1;
    if (direction != 1 && direction != -1) {
        return false;
    }
    for (int index = 0; index < state->sheet_count; ++index) {
        if (state->sheets[index].workspace_index != state->focus.workspace_index) {
            continue;
        }
        if (count == HIKARU_MAX_SHEETS_PER_WORKSPACE) {
            break;
        }
        if (index == state->focus.sheet_index) {
            current = count;
        }
        sheets[count++] = index;
    }
    if (count < 2 || current < 0) {
        return false;
    }
    return hikaru_switch_sheet(state, sheets[(current + direction + count) % count], changes);
}

static bool hikaru_cycle_workspace(struct hikaru_state *state, int direction, struct hikaru_change_set *changes) {
    if ((direction != 1 && direction != -1) || state->workspace_count < 2 ||
        state->focus.workspace_index < 0) {
        return false;
    }
    const int count = state->workspace_count;
    const int next = (state->focus.workspace_index + direction + count) % count;
    return hikaru_switch_workspace(state, next, changes);
}

static int hikaru_group_view_in_workspace(const struct hikaru_state *state, int group_id, int workspace_index) {
    int selected = -1;
    int selected_rank = -1;
    bool selected_here = false;
    for (int index = 0; index < state->view_count; ++index) {
        const struct hikaru_view *view = &state->views[index];
        const bool here = view->sheet_index == state->focus.sheet_index;
        if (view->group_id != group_id || !view->mapped || view->minimized || view->scratchpad_stashed ||
            view->workspace_index != workspace_index) {
            continue;
        }
        if (selected < 0 || (here && !selected_here) ||
            (here == selected_here && view->stack_rank > selected_rank)) {
            selected = index;
            selected_rank = view->stack_rank;
            selected_here = here;
        }
    }
    return selected;
}

static bool hikaru_group_next(struct hikaru_state *state, struct hikaru_change_set *changes) {
    int present[HIKARU_MAX_GROUPS];
    int count = 0;
    const int workspace = state->focus.workspace_index;
    for (int group_index = 0; group_index < state->group_count; ++group_index) {
        if (hikaru_group_view_in_workspace(state, state->groups[group_index].id, workspace) >= 0) {
            present[count++] = group_index;
        }
    }
    for (int index = 1; index < count; ++index) {
        const int key = present[index];
        int slot = index;
        while (slot > 0 &&
            strcmp(state->groups[present[slot - 1]].name, state->groups[key].name) > 0) {
            present[slot] = present[slot - 1];
            slot -= 1;
        }
        present[slot] = key;
    }
    if (count == 0) {
        return false;
    }
    int position = -1;
    if (state->focus.view_index >= 0 && state->views[state->focus.view_index].group_id >= 0) {
        const int group_index = hikaru_state_group_index_from_id(state,
            state->views[state->focus.view_index].group_id);
        for (int index = 0; index < count; ++index) {
            if (present[index] == group_index) {
                position = index;
                break;
            }
        }
    }
    if (position >= 0 && count < 2) {
        return false;
    }
    const int target = present[position < 0 ? 0 : (position + 1) % count];
    const bool was_hidden = state->groups[target].hidden;
    const int view_index = hikaru_group_view_in_workspace(state, state->groups[target].id, workspace);
    if (view_index < 0) {
        return false;
    }
    state->groups[target].hidden = false;
    if (!hikaru_focus_view_follow(state, view_index, changes)) {
        state->groups[target].hidden = was_hidden;
        return false;
    }
    return true;
}

static bool hikaru_group_only(struct hikaru_state *state, struct hikaru_change_set *changes) {
    if (state->focus.view_index < 0) {
        return false;
    }
    const int group_id = state->views[state->focus.view_index].group_id;
    if (group_id < 0) {
        return false;
    }
    int others = 0;
    bool other_visible = false;
    for (int index = 0; index < state->group_count; ++index) {
        if (state->groups[index].id == group_id) {
            continue;
        }
        others += 1;
        if (!state->groups[index].hidden) {
            other_visible = true;
        }
    }
    if (others == 0) {
        return false;
    }
    for (int index = 0; index < state->group_count; ++index) {
        if (state->groups[index].id != group_id) {
            state->groups[index].hidden = other_visible;
        }
    }
    hikaru_repair_view_focus(state);
    changes->flags = HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS;
    return true;
}

static bool hikaru_group_consume(struct hikaru_state *state, struct hikaru_change_set *changes) {
    if (state->focus.view_index < 0) {
        return false;
    }
    const int other = hikaru_state_view_index_from_id(state, state->focus_return_id);
    if (other < 0 || other == state->focus.view_index || state->views[other].group_id < 0) {
        return false;
    }
    struct hikaru_view *view = &state->views[state->focus.view_index];
    if (view->group_id == state->views[other].group_id) {
        return false;
    }
    if (!hikaru_state_assign_group(state, view->id, state->views[other].group_id)) {
        return false;
    }
    hikaru_repair_view_focus(state);
    changes->flags = HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS;
    return true;
}

static bool hikaru_apply_action(struct hikaru_state *state, const struct hikaru_action *action,
        struct hikaru_change_set *changes) {
    if (state == NULL || action == NULL || changes == NULL) {
        return false;
    }
    *changes = (struct hikaru_change_set){0};
    if (state->lock != HIKARU_LOCK_NORMAL && !hikaru_action_allowed_while_locked(action->type)) {
        return false;
    }
    if (action->type == HIKARU_ACTION_STOP) {
        state->input.stop_requested = true;
        changes->flags = HIKARU_CHANGE_STOP;
        return true;
    }
    if (action->type == HIKARU_ACTION_RELOAD) {
        changes->flags = HIKARU_CHANGE_RELOAD;
        return true;
    }
    if (action->type == HIKARU_ACTION_CLIPBOARD_TAKE) {
        return hikaru_carry_take(state, action->target_id, changes);
    }
    if (action->type == HIKARU_ACTION_CLIPBOARD_GIVE) {
        return hikaru_carry_give(state, action->target_id, changes);
    }
    if (action->type == HIKARU_ACTION_LOCK) {
        return hikaru_state_set_lock(state, HIKARU_LOCK_LOCKING, changes);
    }
    if (action->type == HIKARU_ACTION_LOCK_READY) {
        return hikaru_state_set_lock(state, HIKARU_LOCK_LOCKED, changes);
    }
    if (action->type == HIKARU_ACTION_UNLOCK) {
        if (state->lock == HIKARU_LOCK_UNLOCKING || state->lock == HIKARU_LOCK_LOCKING) {
            return hikaru_state_set_lock(state, HIKARU_LOCK_NORMAL, changes);
        }
        return hikaru_state_set_lock(state, HIKARU_LOCK_UNLOCKING, changes);
    }
    if (action->type == HIKARU_ACTION_POINTER_SURFACE) {
        const int index = action->target_id != -1 ?
            hikaru_state_surface_index_from_id(state, action->target_id) : -1;
        /* Locked or not, the pointer may only name a surface Core knows. */
        if (action->target_id != -1 && index < 0) {
            return false;
        }
        if (action->target_id != -1 && state->lock == HIKARU_LOCK_NORMAL) {
            struct hikaru_surface_tree tree;
            struct hikaru_view_presentation presentation;
            if (state->surfaces[index].phase != HIKARU_SURFACE_MAPPED ||
                !hikaru_state_surface_tree(state, action->target_id, &tree) ||
                !hikaru_state_view_presentation(state, tree.view_id, &presentation) || !presentation.visible) {
                return false;
            }
        }
        state->input.pointer_surface_id = action->target_id;
        changes->flags = HIKARU_CHANGE_CURSOR;
        return true;
    }
    if (action->type == HIKARU_ACTION_POINTER_MOVE) {
        if (!isfinite(action->x) || !isfinite(action->y)) {
            return false;
        }
        bool found = false;
        double best_distance = 0, selected_x = 0, selected_y = 0;
        int selected_index = -1;
        for (int index = 0; index < state->output_count; ++index) {
            struct hikaru_box geometry;
            if (!hikaru_state_output_geometry(state, state->outputs[index].id, &geometry)) {
                continue;
            }
            const double maximum_x = (double)geometry.x + geometry.width - 1;
            const double maximum_y = (double)geometry.y + geometry.height - 1;
            const double target_x = action->x < geometry.x ? geometry.x : (action->x > maximum_x ? maximum_x : action->x);
            const double target_y = action->y < geometry.y ? geometry.y : (action->y > maximum_y ? maximum_y : action->y);
            const double distance = (target_x - action->x) * (target_x - action->x) +
                (target_y - action->y) * (target_y - action->y);
            if (!found || distance < best_distance) {
                found = true;
                best_distance = distance;
                selected_x = target_x;
                selected_y = target_y;
                selected_index = index;
            }
        }
        if (!found) {
            return false;
        }
        state->input.pointer_x = selected_x;
        state->input.pointer_y = selected_y;
        changes->flags = HIKARU_CHANGE_CURSOR;
        const int grab = hikaru_state_view_index_from_id(state, state->input.grab_view_id);
        if (state->lock == HIKARU_LOCK_NORMAL && grab >= 0 &&
            (state->mode == HIKARU_MODE_MOVE || state->mode == HIKARU_MODE_RESIZE)) {
            struct hikaru_view *view = &state->views[grab];
            const int dx = (int)selected_x - state->input.grab_origin_x;
            const int dy = (int)selected_y - state->input.grab_origin_y;
            int layout_x = state->input.grab_geom_x;
            int layout_y = state->input.grab_geom_y;
            int width = state->input.grab_width;
            int height = state->input.grab_height;
            if (state->mode == HIKARU_MODE_MOVE) {
                layout_x += dx;
                layout_y += dy;
            } else {
                if (state->input.resize_edges & HIKARU_EDGE_LEFT) {
                    layout_x += dx;
                    width -= dx;
                } else if (state->input.resize_edges & HIKARU_EDGE_RIGHT) {
                    width += dx;
                }
                if (state->input.resize_edges & HIKARU_EDGE_TOP) {
                    layout_y += dy;
                    height -= dy;
                } else if (state->input.resize_edges & HIKARU_EDGE_BOTTOM) {
                    height += dy;
                }
                if (width < 64 || height < 64) {
                    return true;
                }
            }
            struct hikaru_box dest = {0};
            int dest_index = -1;
            for (int index = 0; index < state->output_count; ++index) {
                struct hikaru_box geometry;
                if (hikaru_state_output_geometry(state, state->outputs[index].id, &geometry) &&
                    selected_x >= geometry.x && selected_y >= geometry.y &&
                    selected_x < (double)geometry.x + geometry.width &&
                    selected_y < (double)geometry.y + geometry.height) {
                    dest = geometry;
                    dest_index = index;
                    break;
                }
            }
            view->arrangement = HIKARU_ARRANGE_FLOATING;
            view->restored_arrangement = HIKARU_ARRANGE_FLOATING;
            view->floating_valid = true;
            view->floating_x = dest_index >= 0 ? layout_x - dest.x : layout_x;
            view->floating_y = dest_index >= 0 ? layout_y - dest.y : layout_y;
            view->width = width;
            view->height = height;
            if (state->mode == HIKARU_MODE_MOVE && dest_index >= 0 &&
                view->workspace_index != state->outputs[dest_index].workspace_index) {
                view->workspace_index = state->outputs[dest_index].workspace_index;
                view->sheet_index = hikaru_active_sheet_for_workspace(state, view->workspace_index);
                if (state->focus.view_index == grab) {
                    hikaru_state_set_focus(state, view->workspace_index, view->sheet_index, grab);
                    changes->flags |= HIKARU_CHANGE_FOCUS;
                }
            }
            changes->flags |= HIKARU_CHANGE_VIEWS;
        } else if (state->lock == HIKARU_LOCK_NORMAL && selected_index >= 0) {
            hikaru_focus_output_index(state, selected_index, changes);
        }
        return true;
    }
    if (action->type == HIKARU_ACTION_POINTER_FOCUS) {
        int view_index;
        if (!state->focus_follows_mouse || state->mode != HIKARU_MODE_NORMAL) {
            return false;
        }
        /* It is done in a moment, and a mouse on the move would come first. */
        if (state->focus.view_index >= 0 &&
            hikaru_view_only_wants_clipboard(&state->views[state->focus.view_index])) {
            return false;
        }
        view_index = hikaru_state_view_index_from_id(state, action->target_id);
        return hikaru_focus_view_follow(state, view_index, changes);
    }
    if (state->focus.output_id < 0) {
        return false;
    }
    if (action->type == HIKARU_ACTION_MODE) {
        const enum hikaru_input_mode mode = (enum hikaru_input_mode)action->target_id;
        if (mode == state->mode) {
            return hikaru_state_set_mode(state, HIKARU_MODE_NORMAL, changes);
        }
        if (mode == HIKARU_MODE_MOVE || mode == HIKARU_MODE_RESIZE) {
            if (state->focus.view_index < 0) {
                return false;
            }
            /* Fullscreen stays fullscreen. A later pointer delta would otherwise
             * rewrite the arrangement to floating. */
            if (mode == HIKARU_MODE_MOVE &&
                state->views[state->focus.view_index].arrangement == HIKARU_ARRANGE_FULLSCREEN) {
                return false;
            }
            hikaru_begin_grab(state, &state->views[state->focus.view_index]);
            state->input.resize_edges = action->edges != 0 ? action->edges :
                (HIKARU_EDGE_RIGHT | HIKARU_EDGE_BOTTOM);
        }
        return hikaru_state_set_mode(state, mode, changes);
    }
    if (action->type == HIKARU_ACTION_RESIZE_EDGES) {
        state->input.resize_edges = action->edges;
        changes->flags = HIKARU_CHANGE_MODE;
        return true;
    }
    if (action->type == HIKARU_ACTION_MODE_SYMBOL) {
        const char symbol = hikaru_action_symbol(action);
        return symbol != 0 && hikaru_apply_mode_symbol(state, symbol, changes);
    }
    if (action->type == HIKARU_ACTION_TERMINAL) {
        if (state->launch_focus < HIKARU_LAUNCH_FOCUS_MAX) {
            state->launch_focus += 1;
        }
        changes->flags = HIKARU_CHANGE_TERMINAL;
        return true;
    }
    if (action->type == HIKARU_ACTION_EXEC) {
        if (action->target_id < 0) {
            return false;
        }
        if (state->launch_focus < HIKARU_LAUNCH_FOCUS_MAX) {
            state->launch_focus += 1;
        }
        changes->flags = HIKARU_CHANGE_EXEC;
        changes->command_index = action->target_id;
        return true;
    }
    if (action->type == HIKARU_ACTION_LOCKER) {
        changes->flags = HIKARU_CHANGE_LOCKER;
        return true;
    }
    if (action->type == HIKARU_ACTION_CLOSE) {
        if (state->focus.view_index < 0) {
            return false;
        }
        struct hikaru_view *view = &state->views[state->focus.view_index];
        if (!view->close_requested) {
            view->close_requested = true;
            changes->flags = HIKARU_CHANGE_CLOSE;
            changes->view_id = view->id;
        }
        return true;
    }
    if (action->type == HIKARU_ACTION_WORKSPACE) {
        return hikaru_switch_workspace(state, action->target_id, changes);
    }
    if (action->type == HIKARU_ACTION_WORKSPACE_NEXT) {
        return hikaru_cycle_workspace(state, 1, changes);
    }
    if (action->type == HIKARU_ACTION_WORKSPACE_PREVIOUS) {
        return hikaru_cycle_workspace(state, -1, changes);
    }
    if (action->type == HIKARU_ACTION_SHEET_NEXT) {
        return hikaru_cycle_sheet(state, 1, changes);
    }
    if (action->type == HIKARU_ACTION_SHEET_PREVIOUS) {
        return hikaru_cycle_sheet(state, -1, changes);
    }
    if ((action->type == HIKARU_ACTION_SHEET || action->type == HIKARU_ACTION_MOVE_SHEET) &&
        (action->target_id < 0 || action->target_id >= HIKARU_MAX_SHEETS_PER_WORKSPACE)) {
        return false;
    }
    if (action->type == HIKARU_ACTION_SHEET) {
        int sheet = hikaru_state_sheet_ordinal(state, state->focus.workspace_index, action->target_id);
        if (sheet < 0) {
            hikaru_state_ensure_sheets(state, state->focus.workspace_index, action->target_id + 1);
            sheet = hikaru_state_sheet_ordinal(state, state->focus.workspace_index, action->target_id);
        }
        return hikaru_switch_sheet(state, sheet, changes);
    }
    if (action->type == HIKARU_ACTION_MOVE_SHEET && state->focus.view_index >= 0) {
        int sheet = hikaru_state_sheet_ordinal(state, state->focus.workspace_index, action->target_id);
        if (sheet < 0) {
            hikaru_state_ensure_sheets(state, state->focus.workspace_index, action->target_id + 1);
            sheet = hikaru_state_sheet_ordinal(state, state->focus.workspace_index, action->target_id);
        }
        if (sheet < 0) {
            return false;
        }
        state->views[state->focus.view_index].sheet_index = sheet;
        return hikaru_switch_sheet(state, sheet, changes);
    }
    if (action->type == HIKARU_ACTION_MOVE_WORKSPACE && state->focus.view_index >= 0) {
        if (action->target_id < 0 || action->target_id >= state->workspace_count ||
            hikaru_first_sheet(state, action->target_id) < 0) {
            return false;
        }
        struct hikaru_view *view = &state->views[state->focus.view_index];
        view->workspace_index = action->target_id;
        view->sheet_index = hikaru_active_sheet_for_workspace(state, action->target_id);
        return hikaru_switch_workspace(state, action->target_id, changes);
    }
    if (action->type == HIKARU_ACTION_MOVE_OUTPUT && state->focus.view_index >= 0) {
        int output_index = -1;
        if (action->target_id == -1 || action->target_id == -2) {
            const int current = hikaru_state_output_index_from_id(state, state->focus.output_id);
            const int direction = action->target_id == -1 ? 1 : -1;
            if (current >= 0 && state->output_count > 0) {
                for (int offset = 1; offset <= state->output_count; ++offset) {
                    const int candidate = (current + direction * offset + state->output_count) % state->output_count;
                    struct hikaru_box geometry;
                    if (hikaru_state_output_geometry(state, state->outputs[candidate].id, &geometry)) {
                        output_index = candidate;
                        break;
                    }
                }
            }
        } else {
            output_index = hikaru_state_output_index_from_id(state, action->target_id);
        }
        struct hikaru_box destination;
        if (output_index < 0 || !hikaru_state_output_geometry(state,
                state->outputs[output_index].id, &destination)) {
            return false;
        }
        struct hikaru_view *view = &state->views[state->focus.view_index];
        const int previous_workspace = view->workspace_index;
        const int previous_sheet = view->sheet_index;
        const int previous_output = state->focus.output_id;
        view->workspace_index = state->outputs[output_index].workspace_index;
        view->sheet_index = hikaru_active_sheet_for_workspace(state, view->workspace_index);
        state->focus.output_id = state->outputs[output_index].id;
        if (!hikaru_state_set_focus(state, view->workspace_index, view->sheet_index, state->focus.view_index)) {
            view->workspace_index = previous_workspace;
            view->sheet_index = previous_sheet;
            state->focus.output_id = previous_output;
            return false;
        }
        changes->flags = HIKARU_CHANGE_FOCUS | HIKARU_CHANGE_VIEWS;
        return true;
    }
    if (action->type == HIKARU_ACTION_MARK_SET && state->focus.view_index >= 0) {
        char name[2] = { hikaru_action_symbol(action), '\0' };
        if (name[0] == 0 || !hikaru_state_set_mark(state, name, state->views[state->focus.view_index].id)) {
            return false;
        }
        changes->flags = HIKARU_CHANGE_MARKS;
        return true;
    }
    if (action->type == HIKARU_ACTION_MARK_CLEAR) {
        char name[2] = { hikaru_action_symbol(action), '\0' };
        if (name[0] == 0 || !hikaru_state_clear_mark(state, name)) {
            return false;
        }
        changes->flags = HIKARU_CHANGE_MARKS;
        return true;
    }
    if (action->type == HIKARU_ACTION_MARK_JUMP) {
        char name[2] = { hikaru_action_symbol(action), '\0' };
        const int view_index = hikaru_state_view_index_from_id(state, hikaru_state_mark_view(state, name));
        if (view_index < 0) {
            return false;
        }
        struct hikaru_view *view = &state->views[view_index];
        int output_index = hikaru_state_output_index_from_id(state, state->focus.output_id);
        if (output_index >= 0) {
            hikaru_state_reassign_output_workspace(state, output_index, view->workspace_index);
        }
        if (!hikaru_state_set_focus(state, view->workspace_index, view->sheet_index, view_index)) {
            return false;
        }
        changes->flags = HIKARU_CHANGE_FOCUS | HIKARU_CHANGE_VIEWS;
        return true;
    }
    if (action->type == HIKARU_ACTION_GROUP_ASSIGN && state->focus.view_index >= 0) {
        char name[2] = { hikaru_action_symbol(action), '\0' };
        const int group_id = name[0] != 0 ? hikaru_state_ensure_group(state, name) : -1;
        if (group_id < 0 || !hikaru_state_assign_group(state, state->views[state->focus.view_index].id, group_id)) {
            return false;
        }
        hikaru_repair_view_focus(state);
        changes->flags = HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS;
        return true;
    }
    if (action->type == HIKARU_ACTION_GROUP_TOGGLE) {
        int group_id = -1;
        const char symbol = hikaru_action_symbol(action);
        if (symbol != 0) {
            char name[2] = { symbol, '\0' };
            for (int index = 0; index < state->group_count; ++index) {
                if (strcmp(state->groups[index].name, name) == 0) {
                    group_id = state->groups[index].id;
                    break;
                }
            }
        } else if (state->focus.view_index >= 0) {
            group_id = state->views[state->focus.view_index].group_id;
        }
        if (group_id < 0) {
            for (int index = state->group_count - 1; index >= 0; --index) {
                if (state->groups[index].hidden) {
                    group_id = state->groups[index].id;
                    break;
                }
            }
        }
        const int group_index = hikaru_state_group_index_from_id(state, group_id);
        if (group_index < 0) {
            return false;
        }
        state->groups[group_index].hidden = !state->groups[group_index].hidden;
        hikaru_repair_view_focus(state);
        changes->flags = HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS;
        return true;
    }
    if (action->type == HIKARU_ACTION_GROUP_NEXT) {
        return hikaru_group_next(state, changes);
    }
    if (action->type == HIKARU_ACTION_GROUP_ONLY) {
        return hikaru_group_only(state, changes);
    }
    if (action->type == HIKARU_ACTION_GROUP_CONSUME) {
        return hikaru_group_consume(state, changes);
    }
    if (action->type == HIKARU_ACTION_SCRATCHPAD) {
        return hikaru_toggle_scratchpad(state, changes);
    }
    if (action->type == HIKARU_ACTION_FOCUS_URGENT) {
        return hikaru_focus_view_follow(state, hikaru_next_urgent_view(state), changes);
    }
    if (action->type == HIKARU_ACTION_FOCUS_BACK) {
        return hikaru_focus_view_follow(state,
            hikaru_state_view_index_from_id(state, state->focus_return_id), changes);
    }
    if (action->type == HIKARU_ACTION_WORKSPACE_BACK) {
        if (state->workspace_return_index < 0 ||
            state->workspace_return_index == state->focus.workspace_index) {
            return false;
        }
        return hikaru_switch_workspace(state, state->workspace_return_index, changes);
    }
    if (action->type == HIKARU_ACTION_FOCUS_OUTPUT) {
        if (action->target_id == -1 || action->target_id == -2) {
            return hikaru_focus_output_direction(state, action->target_id == -1 ? 1 : -1, changes);
        }
        return hikaru_focus_output_index(state,
            hikaru_state_output_index_from_id(state, action->target_id), changes);
    }
    if (action->type == HIKARU_ACTION_LAYOUT) {
        if (state->focus.sheet_index < 0 || state->focus.sheet_index >= state->sheet_count ||
            action->target_id < HIKARU_LAYOUT_SPLIT || action->target_id > HIKARU_LAYOUT_SCROLL) {
            return false;
        }
        state->sheets[state->focus.sheet_index].layout = (enum hikaru_layout_mode)action->target_id;
        changes->flags = HIKARU_CHANGE_VIEWS;
        return true;
    }
    if (action->type == HIKARU_ACTION_LAYOUT_CYCLE) {
        struct hikaru_sheet *sheet = &state->sheets[state->focus.sheet_index];
        sheet->layout = (enum hikaru_layout_mode)((sheet->layout + 1) % (HIKARU_LAYOUT_SCROLL + 1));
        changes->flags = HIKARU_CHANGE_VIEWS;
        return true;
    }
    if (action->type == HIKARU_ACTION_TOGGLE_FLOAT && state->focus.view_index >= 0) {
        struct hikaru_view *view = &state->views[state->focus.view_index];
        view->minimized = false;
        if (view->arrangement == HIKARU_ARRANGE_FLOATING) {
            view->arrangement = HIKARU_ARRANGE_TILED;
            view->restored_arrangement = HIKARU_ARRANGE_TILED;
        } else {
            if (!view->floating_valid && view->arrangement == HIKARU_ARRANGE_TILED) {
                struct hikaru_view_presentation presentation;
                if (hikaru_state_view_presentation(state, view->id, &presentation) && presentation.visible) {
                    struct hikaru_box output;
                    if (hikaru_state_output_geometry(state, presentation.output_id, &output)) {
                        view->floating_x = presentation.geometry.x - output.x;
                        view->floating_y = presentation.geometry.y - output.y;
                        view->width = presentation.geometry.width;
                        view->height = presentation.geometry.height;
                        view->floating_valid = true;
                    }
                }
            }
            if (!view->floating_valid && view->width > 0 && view->height > 0) {
                view->floating_valid = true;
            }
            view->arrangement = HIKARU_ARRANGE_FLOATING;
            view->restored_arrangement = HIKARU_ARRANGE_FLOATING;
        }
        changes->flags = HIKARU_CHANGE_VIEWS;
        return true;
    }
    if ((action->type == HIKARU_ACTION_MAXIMIZE || action->type == HIKARU_ACTION_FULLSCREEN) &&
        state->focus.view_index >= 0) {
        struct hikaru_view *view = &state->views[state->focus.view_index];
        const enum hikaru_view_arrangement target = action->type == HIKARU_ACTION_FULLSCREEN ?
            HIKARU_ARRANGE_FULLSCREEN : HIKARU_ARRANGE_MAXIMIZED;
        const enum hikaru_view_arrangement next = view->arrangement == target ?
            HIKARU_ARRANGE_TILED : target;
        return hikaru_state_view_arrangement(state, view->id, next, changes);
    }
    if (action->type == HIKARU_ACTION_MINIMIZE && state->focus.view_index >= 0) {
        struct hikaru_view *view = &state->views[state->focus.view_index];
        return hikaru_state_view_minimize(state, view->id, !view->minimized, changes);
    }
    if (action->type == HIKARU_ACTION_FOCUS_DIR || action->type == HIKARU_ACTION_MOVE_DIR) {
        if (action->target_id < HIKARU_DIR_LEFT || action->target_id > HIKARU_DIR_RIGHT) {
            return false;
        }
        const enum hikaru_direction direction = (enum hikaru_direction)action->target_id;
        if (action->type == HIKARU_ACTION_FOCUS_DIR) {
            if (state->focus.view_index >= 0) {
                const int neighbor = hikaru_spatial_neighbor(state, state->focus.view_index,
                    direction, false, false);
                if (neighbor >= 0) {
                    if (!hikaru_state_set_focus(state, state->views[neighbor].workspace_index,
                            state->views[neighbor].sheet_index, neighbor)) {
                        return false;
                    }
                    changes->flags = HIKARU_CHANGE_FOCUS | HIKARU_CHANGE_VIEWS;
                    return true;
                }
            }
            return hikaru_focus_output_index(state, hikaru_output_in_direction(state, direction), changes);
        }
        if (state->focus.view_index < 0) {
            return false;
        }
        struct hikaru_view *view = &state->views[state->focus.view_index];
        if (view->arrangement == HIKARU_ARRANGE_FULLSCREEN || view->arrangement == HIKARU_ARRANGE_MAXIMIZED) {
            return false;
        }
        if (view->arrangement == HIKARU_ARRANGE_FLOATING || view->parent_view_id >= 0) {
            const int step = 24;
            if (direction == HIKARU_DIR_LEFT) view->floating_x -= step;
            else if (direction == HIKARU_DIR_RIGHT) view->floating_x += step;
            else if (direction == HIKARU_DIR_UP) view->floating_y -= step;
            else view->floating_y += step;
            changes->flags = HIKARU_CHANGE_VIEWS;
            if (hikaru_float_follow_center(state, state->focus.view_index)) {
                changes->flags |= HIKARU_CHANGE_FOCUS;
            }
            hikaru_settle_floating(state, view);
            return true;
        }
        const int neighbor = hikaru_spatial_neighbor(state, state->focus.view_index, direction, true, true);
        if (neighbor < 0 || state->views[neighbor].arrangement != HIKARU_ARRANGE_TILED) {
            return false;
        }
        const int order = view->tile_order;
        view->tile_order = state->views[neighbor].tile_order;
        state->views[neighbor].tile_order = order;
        if (view->tile_order == state->views[neighbor].tile_order) {
            view->tile_order += direction == HIKARU_DIR_LEFT || direction == HIKARU_DIR_UP ? -1 : 1;
        }
        changes->flags = HIKARU_CHANGE_VIEWS;
        return true;
    }
    int view_index = -1;
    if (action->type == HIKARU_ACTION_FOCUS_VIEW) {
        view_index = hikaru_state_view_index_from_id(state, action->target_id);
        if (view_index < 0 || !state->views[view_index].mapped ||
            hikaru_group_hides_view(state, &state->views[view_index])) {
            return false;
        }
        state->views[view_index].minimized = false;
        struct hikaru_view *view = &state->views[view_index];
        int output_index = hikaru_state_output_index_from_id(state, state->focus.output_id);
        if (output_index >= 0) {
            hikaru_state_reassign_output_workspace(state, output_index, view->workspace_index);
        }
        if (!hikaru_state_set_focus(state, view->workspace_index, view->sheet_index, view_index)) {
            return false;
        }
        changes->flags = HIKARU_CHANGE_FOCUS | HIKARU_CHANGE_VIEWS;
        return true;
    } else if (action->type == HIKARU_ACTION_FOCUS_NEXT || action->type == HIKARU_ACTION_FOCUS_PREVIOUS) {
        const int direction = action->type == HIKARU_ACTION_FOCUS_NEXT ? 1 : -1;
        for (int offset = 1; offset <= state->view_count; ++offset) {
            const int candidate = (state->focus.view_index + direction * offset + 2 * state->view_count) % state->view_count;
            if (hikaru_focus_candidate(state, candidate)) {
                view_index = candidate;
                break;
            }
        }
    } else {
        return false;
    }
    if (view_index < 0) {
        return false;
    }
    const struct hikaru_view *view = &state->views[view_index];
    if (!hikaru_state_set_focus(state, view->workspace_index, view->sheet_index, view_index)) {
        return false;
    }
    /* Grid paging follows the focused tiled view. Check visibility after the
     * anchor moves, so an off-page tile can be revealed by focus-next. */
    struct hikaru_view_presentation presentation;
    if (!hikaru_state_view_presentation(state, view->id, &presentation) || !presentation.visible) {
        return false;
    }
    changes->flags = HIKARU_CHANGE_FOCUS | HIKARU_CHANGE_VIEWS;
    return true;
}

bool hikaru_state_apply_action(struct hikaru_state *state, const struct hikaru_action *action,
        struct hikaru_change_set *changes) {
    if (!hikaru_apply_action(state, action, changes)) {
        return false;
    }
    if (changes->flags & HIKARU_CHANGE_FOCUS) {
        hikaru_serve_clipboard_tool(state);
    }
    return true;
}

bool hikaru_state_add_workspace(struct hikaru_state *state, const char *name) {
    if (state == NULL || !hikaru_name_is_valid(name) || state->workspace_count >= HIKARU_MAX_WORKSPACES) {
        return false;
    }

    struct hikaru_workspace *workspace = &state->workspaces[state->workspace_count];
    hikaru_copy_name(workspace->name, sizeof(workspace->name), name);
    workspace->id = state->workspace_count;
    workspace->last_sheet_index = -1;
    state->workspace_count += 1;
    return true;
}

bool hikaru_state_add_sheet(struct hikaru_state *state, int workspace_index, const char *name) {
    if (state == NULL || !hikaru_name_is_valid(name) || workspace_index < 0 || workspace_index >= state->workspace_count) {
        return false;
    }

    if (state->sheet_count >= HIKARU_MAX_SHEETS ||
        hikaru_workspace_sheet_count(state, workspace_index) >= HIKARU_MAX_SHEETS_PER_WORKSPACE) {
        return false;
    }

    struct hikaru_sheet *sheet = &state->sheets[state->sheet_count];
    hikaru_copy_name(sheet->name, sizeof(sheet->name), name);
    sheet->workspace_index = workspace_index;
    sheet->id = state->sheet_count;
    sheet->last_view_id = -1;
    sheet->layout = HIKARU_LAYOUT_GRID;
    sheet->grid_anchor_id = -1;
    if (state->workspaces[workspace_index].last_sheet_index < 0) {
        state->workspaces[workspace_index].last_sheet_index = state->sheet_count;
    }
    state->sheet_count += 1;
    return true;
}

bool hikaru_state_add_view(struct hikaru_state *state, const char *title, int workspace_index, int sheet_index) {
    if (state == NULL || !hikaru_name_is_valid(title) || workspace_index < 0 || workspace_index >= state->workspace_count || sheet_index < 0 || sheet_index >= state->sheet_count) {
        return false;
    }

    if (state->sheets[sheet_index].workspace_index != workspace_index ||
        state->view_count >= HIKARU_MAX_VIEWS || state->next_view_id == INT_MAX ||
        state->next_stack_rank == INT_MAX) {
        return false;
    }

    struct hikaru_view *view = &state->views[state->view_count];
    hikaru_copy_name(view->title, sizeof(view->title), title);
    view->app_id[0] = '\0';
    view->id = state->next_view_id++;
    view->surface_id = -1;
    view->parent_view_id = -1;
    view->width = 640;
    view->height = 480;
    view->workspace_index = workspace_index;
    view->sheet_index = sheet_index;
    view->group_id = -1;
    view->stack_rank = state->next_stack_rank++;
    view->floating_x = 24 * (1 + state->view_count % 8);
    view->floating_y = view->floating_x;
    view->arrangement = HIKARU_ARRANGE_TILED;
    view->restored_arrangement = HIKARU_ARRANGE_TILED;
    view->content_type = 0;
    view->mapped = true;
    view->focused = false;
    view->minimized = false;
    view->close_requested = false;
    view->urgent = false;
    view->scratchpad_member = false;
    view->scratchpad_stashed = false;
    view->rule_match_score = -1;
    view->tile_order = view->stack_rank;
    view->tile_span = 0;
    view->tile_span_y = 0;
    state->view_count += 1;
    return true;
}

bool hikaru_state_destroy_view(struct hikaru_state *state, int view_index) {
    if (state == NULL || !hikaru_view_is_valid_index(state, view_index)) {
        return false;
    }

    const int view_id = state->views[view_index].id;
    for (int index = 0; index < state->sheet_count; ++index) {
        if (state->sheets[index].last_view_id == view_id) {
            state->sheets[index].last_view_id = -1;
        }
        if (state->sheets[index].grid_anchor_id == view_id) {
            state->sheets[index].grid_anchor_id = -1;
        }
    }
    if (state->input.grab_view_id == view_id) {
        state->input.grab_view_id = -1;
        if (state->mode == HIKARU_MODE_MOVE || state->mode == HIKARU_MODE_RESIZE) {
            state->mode = HIKARU_MODE_NORMAL;
        }
    }
    if (state->scratchpad_return_id == view_id) {
        state->scratchpad_return_id = -1;
    }
    if (state->scratchpad_recent_id == view_id) {
        state->scratchpad_recent_id = -1;
    }
    if (state->clipboard_return_id == view_id) {
        state->clipboard_return_id = -1;
    }
    if (state->focus_return_id == view_id) {
        state->focus_return_id = -1;
    }
    for (int index = 0; index < state->view_count; ++index) {
        if (state->views[index].parent_view_id == view_id) {
            state->views[index].parent_view_id = -1;
        }
    }
    for (int i = 0; i < state->mark_count;) {
        if (state->marks[i].view_id == view_id) {
            for (int j = i; j + 1 < state->mark_count; ++j) {
                state->marks[j] = state->marks[j + 1];
            }
            memset(&state->marks[state->mark_count - 1], 0, sizeof(state->marks[state->mark_count - 1]));
            state->mark_count -= 1;
            continue;
        }

        ++i;
    }

    for (int i = view_index; i + 1 < state->view_count; ++i) {
        state->views[i] = state->views[i + 1];
    }
    memset(&state->views[state->view_count - 1], 0, sizeof(state->views[state->view_count - 1]));
    state->view_count -= 1;

    if (state->focus.view_index == view_index) {
        state->focus.view_index = -1;
    } else if (state->focus.view_index > view_index) {
        state->focus.view_index -= 1;
    }

    return true;
}

static bool hikaru_pointer_inside(double x, double y, struct hikaru_box box) {
    return x >= box.x && y >= box.y && x < (double)box.x + box.width && y < (double)box.y + box.height;
}

/* Keyboard focus on another output would otherwise lose to the next pointer
 * event still sitting on the previous output. */
static void hikaru_pointer_enter_focus_output(struct hikaru_state *state) {
    struct hikaru_box geometry;
    if (state->lock != HIKARU_LOCK_NORMAL ||
        state->mode == HIKARU_MODE_MOVE || state->mode == HIKARU_MODE_RESIZE ||
        !hikaru_state_output_geometry(state, state->focus.output_id, &geometry) ||
        hikaru_pointer_inside(state->input.pointer_x, state->input.pointer_y, geometry)) {
        return;
    }
    state->input.pointer_x = geometry.x + geometry.width / 2.0;
    state->input.pointer_y = geometry.y + geometry.height / 2.0;
    if (state->focus.view_index < 0) {
        return;
    }
    struct hikaru_view_presentation presentation;
    if (!hikaru_state_view_presentation(state, state->views[state->focus.view_index].id, &presentation) ||
        !presentation.visible || presentation.geometry.width <= 0 || presentation.geometry.height <= 0) {
        return;
    }
    const double center_x = presentation.geometry.x + presentation.geometry.width / 2.0;
    const double center_y = presentation.geometry.y + presentation.geometry.height / 2.0;
    if (hikaru_pointer_inside(center_x, center_y, geometry)) {
        state->input.pointer_x = center_x;
        state->input.pointer_y = center_y;
    }
}

bool hikaru_state_set_focus(struct hikaru_state *state, int workspace_index, int sheet_index, int view_index) {
    if (state == NULL || workspace_index < 0 || workspace_index >= state->workspace_count || sheet_index < 0 || sheet_index >= state->sheet_count) {
        return false;
    }

    if (view_index < -1 || view_index >= state->view_count ||
        state->sheets[sheet_index].workspace_index != workspace_index) {
        return false;
    }
    if (view_index >= 0 && state->views[view_index].minimized) {
        state->views[view_index].minimized = false;
    }
    if (view_index >= 0 && (hikaru_view_is_hidden(state, &state->views[view_index]) ||
        state->views[view_index].workspace_index != workspace_index ||
        state->views[view_index].sheet_index != sheet_index)) {
        return false;
    }
    int output_id = -1;
    bool active_output = false;
    for (int index = 0; index < state->output_count; ++index) {
        const struct hikaru_output *output = &state->outputs[index];
        if (!hikaru_output_current_config(output).enabled) {
            continue;
        }
        active_output = true;
        if (output->workspace_index == workspace_index && (output_id < 0 || output->id == state->focus.output_id)) {
            output_id = output->id;
        }
    }
    if (active_output && output_id < 0) {
        return false;
    }

    int previous_view_id = state->focus.view_index >= 0 ?
        state->views[state->focus.view_index].id : -1;
    if (previous_view_id >= 0 && hikaru_view_only_wants_clipboard(&state->views[state->focus.view_index])) {
        previous_view_id = state->clipboard_return_id;
    }
    const int previous_workspace = state->focus.workspace_index;

    for (int i = 0; i < state->view_count; ++i) {
        state->views[i].focused = false;
    }

    if (view_index >= 0) {
        state->views[view_index].focused = true;
        state->views[view_index].urgent = false;
        state->views[view_index].clipboard_waits = false;
        if (state->next_stack_rank < INT_MAX) {
            state->views[view_index].stack_rank = state->next_stack_rank++;
        }
        state->sheets[sheet_index].last_view_id = state->views[view_index].id;
        if (state->views[view_index].arrangement == HIKARU_ARRANGE_TILED) {
            state->sheets[sheet_index].grid_anchor_id = state->views[view_index].id;
        }
        if (state->views[view_index].surface_id >= 0) {
            struct hikaru_surface_tree tree;
            if (hikaru_state_surface_tree(state, state->views[view_index].surface_id, &tree)) {
                const int client_index = hikaru_state_client_index_from_id(state, tree.client_id);
                if (client_index >= 0 && state->clients[client_index].phase >= HIKARU_CLIENT_MAPPED &&
                    state->clients[client_index].phase <= HIKARU_CLIENT_ACTIVE) {
                    state->clients[client_index].phase = HIKARU_CLIENT_ACTIVE;
                }
            }
        }
    }
    state->workspaces[workspace_index].last_sheet_index = sheet_index;

    state->focus.output_id = output_id;
    state->focus.workspace_index = workspace_index;
    state->focus.sheet_index = sheet_index;
    state->focus.view_index = view_index;
    const int arrived_id = view_index >= 0 ? state->views[view_index].id : -1;
    if (view_index >= 0 && hikaru_view_only_wants_clipboard(&state->views[view_index])) {
        /* It is not a window that the user goes to, or comes back from. */
        state->clipboard_return_id = previous_view_id;
    } else {
        if (previous_view_id >= 0 && arrived_id != previous_view_id) {
            state->focus_return_id = previous_view_id;
        }
        state->clipboard_return_id = -1;
    }
    if (workspace_index != previous_workspace) {
        state->workspace_return_index = previous_workspace;
    }
    hikaru_pointer_enter_focus_output(state);
    return true;
}

int hikaru_state_output_index_from_id(const struct hikaru_state *state, int output_id) {
    if (state == NULL || state->output_count < 0 || state->output_count > HIKARU_MAX_OUTPUTS || output_id < 0) {
        return -1;
    }
    for (int index = 0; index < state->output_count; ++index) {
        if (state->outputs[index].id == output_id) {
            return index;
        }
    }
    return -1;
}

/* Whether an output other than skip_index has the workspace. */
static bool hikaru_workspace_is_assigned(const struct hikaru_state *state, int workspace_index, int skip_index) {
    for (int index = 0; index < state->output_count; ++index) {
        if (index != skip_index && state->outputs[index].workspace_index == workspace_index) {
            return true;
        }
    }
    return false;
}

bool hikaru_state_detect_output(struct hikaru_state *state, const char *name) {
    if (state == NULL || !hikaru_name_is_valid(name) || strlen(name) >= HIKARU_NAME_LEN) {
        return false;
    }

    if (state->output_count < 0 || state->output_count >= HIKARU_MAX_OUTPUTS ||
        state->next_output_id < 0 || state->next_output_id == INT_MAX) {
        return false;
    }
    for (int index = 0; index < state->output_count; ++index) {
        if (strcmp(state->outputs[index].name, name) == 0) {
            return false;
        }
    }

    /* A returning output takes its old place, which is where it is laid out
     * when no position was set. */
    const int paused = hikaru_paused_output_index(state, name);
    int position = state->output_count;
    for (int index = 0; paused >= 0 && index < state->output_count; ++index) {
        if (hikaru_paused_output_rank(state, state->outputs[index].name) > paused) {
            position = index;
            break;
        }
    }
    for (int index = state->output_count; index > position; --index) {
        state->outputs[index] = state->outputs[index - 1];
    }
    struct hikaru_output *output = &state->outputs[position];
    memset(output, 0, sizeof(*output));
    hikaru_copy_name(output->name, sizeof(output->name), name);
    output->id = state->next_output_id++;
    output->workspace_index = 0;
    output->state = HIKARU_OUTPUT_DETECTED;
    output->powered = true;
    state->output_count += 1;
    /* The workspace it showed before the seat was given up, else the first
     * that no other output shows. */
    if (paused >= 0 &&
        !hikaru_workspace_is_assigned(state, state->seat_pause.outputs[paused].workspace_index, position)) {
        output->workspace_index = state->seat_pause.outputs[paused].workspace_index;
        return true;
    }
    for (int workspace = 0; workspace < state->workspace_count; ++workspace) {
        /* A workspace without a sheet cannot be shown. */
        if (hikaru_first_sheet(state, workspace) >= 0 &&
            !hikaru_workspace_is_assigned(state, workspace, position)) {
            output->workspace_index = workspace;
            break;
        }
    }
    return true;
}

bool hikaru_state_create_output(struct hikaru_state *state, int output_id) {
    const int index = hikaru_state_output_index_from_id(state, output_id);
    if (index < 0 || state->outputs[index].state != HIKARU_OUTPUT_DETECTED) {
        return false;
    }
    state->outputs[index].state = HIKARU_OUTPUT_CREATED;
    return true;
}

bool hikaru_state_prepare_output(struct hikaru_state *state, int output_id,
        const struct hikaru_output_config *config, struct hikaru_change_set *changes) {
    const int index = hikaru_state_output_index_from_id(state, output_id);
    if (index < 0 || changes == NULL || !hikaru_output_config_is_valid(config)) {
        return false;
    }
    struct hikaru_output *output = &state->outputs[index];
    if (output->state != HIKARU_OUTPUT_CREATED && output->state != HIKARU_OUTPUT_ACTIVE &&
        output->state != HIKARU_OUTPUT_DISABLED) {
        return false;
    }
    const struct hikaru_output_config current = hikaru_output_current_config(output);
    if (!config->enabled && (output->state == HIKARU_OUTPUT_CREATED || current.width != config->width ||
        current.height != config->height || current.refresh_mhz != config->refresh_mhz ||
        current.scale != config->scale || current.transform != config->transform)) {
        return false;
    }
    const bool mode_unchanged = current.width == config->width && current.height == config->height &&
        current.refresh_mhz == config->refresh_mhz && current.scale == config->scale &&
        current.transform == config->transform && current.enabled == config->enabled &&
        current.adaptive_sync == config->adaptive_sync;
    if (mode_unchanged && (!config->custom_position ||
        (output->layout_explicit && output->layout_x == config->x && output->layout_y == config->y))) {
        *changes = (struct hikaru_change_set){ .output_id = output_id, .serial = output->config_serial };
        return true;
    }
    if (mode_unchanged && config->custom_position) {
        output->layout_x = config->x;
        output->layout_y = config->y;
        output->layout_explicit = true;
        *changes = (struct hikaru_change_set){
            .flags = HIKARU_CHANGE_OUTPUT_LAYOUT, .output_id = output_id, .serial = output->config_serial
        };
        return true;
    }
    if (output->config_serial == UINT64_MAX) {
        return false;
    }
    output->pending = *config;
    output->previous_state = output->state;
    output->state = output->state == HIKARU_OUTPUT_CREATED ? HIKARU_OUTPUT_CONFIGURED : HIKARU_OUTPUT_RECONFIGURING;
    output->config_serial += 1;
    *changes = (struct hikaru_change_set){
        .flags = HIKARU_CHANGE_OUTPUT_CONFIGURE, .output_id = output_id, .serial = output->config_serial
    };
    return true;
}

bool hikaru_state_finish_output(struct hikaru_state *state,
        const struct hikaru_change_set *changes, bool accepted) {
    if (changes == NULL || changes->flags != HIKARU_CHANGE_OUTPUT_CONFIGURE) {
        return false;
    }
    const int index = hikaru_state_output_index_from_id(state, changes->output_id);
    if (index < 0) {
        return false;
    }
    struct hikaru_output *output = &state->outputs[index];
    if ((output->state != HIKARU_OUTPUT_CONFIGURED && output->state != HIKARU_OUTPUT_RECONFIGURING) ||
        output->config_serial != changes->serial) {
        return false;
    }
    if (accepted) {
        output->width = output->pending.width;
        output->height = output->pending.height;
        output->refresh_mhz = output->pending.refresh_mhz;
        output->scale = output->pending.scale;
        output->transform = output->pending.transform;
        output->state = output->pending.enabled ? HIKARU_OUTPUT_ACTIVE : HIKARU_OUTPUT_DISABLED;
        if (output->pending.custom_position) {
            output->layout_x = output->pending.x;
            output->layout_y = output->pending.y;
            output->layout_explicit = true;
        }
        output->adaptive_sync = output->pending.adaptive_sync;
        if (output->state == HIKARU_OUTPUT_ACTIVE) {
            hikaru_claim_unique_enabled_workspace(state, index);
        }
    } else {
        output->state = output->previous_state;
    }
    output->previous_state = HIKARU_OUTPUT_DETECTED;
    memset(&output->pending, 0, sizeof(output->pending));
    hikaru_repair_output_focus(state);
    return true;
}

bool hikaru_state_output_geometry(const struct hikaru_state *state, int output_id,
        struct hikaru_box *geometry) {
    const int index = hikaru_state_output_index_from_id(state, output_id);
    if (index < 0 || geometry == NULL) {
        return false;
    }
    const struct hikaru_output_config current = hikaru_output_current_config(&state->outputs[index]);
    if (!current.enabled || !hikaru_output_config_is_valid(&current)) {
        return false;
    }
    struct hikaru_box result = {0};
    if (!hikaru_output_logical_size(&current, &result.width, &result.height)) {
        return false;
    }
    if (state->outputs[index].layout_explicit) {
        result.x = state->outputs[index].layout_x;
        result.y = state->outputs[index].layout_y;
        *geometry = result;
        return true;
    }
    /* Continue after the previous packed output's resolved box, including
     * any displacement around explicit outputs. Recursion only visits lower
     * indexes (or explicit boxes), bounded by HIKARU_MAX_OUTPUTS. */
    for (int position = index - 1; position >= 0; --position) {
        if (state->outputs[position].layout_explicit) {
            continue;
        }
        const struct hikaru_output_config config = hikaru_output_current_config(&state->outputs[position]);
        if (!config.enabled) {
            continue;
        }
        if (!hikaru_output_config_is_valid(&config)) {
            return false;
        }
        struct hikaru_box previous;
        if (!hikaru_state_output_geometry(state, state->outputs[position].id, &previous)) {
            return false;
        }
        result.x = previous.x + previous.width;
        break;
    }
    for (int attempt = 0; attempt < HIKARU_MAX_OUTPUTS; ++attempt) {
        bool moved = false;
        for (int other = 0; other < state->output_count; ++other) {
            if (other == index || !state->outputs[other].layout_explicit) {
                continue;
            }
            struct hikaru_box explicit_box = {0};
            if (!hikaru_state_output_geometry(state, state->outputs[other].id, &explicit_box)) {
                continue;
            }
            if (hikaru_boxes_overlap(result, explicit_box)) {
                result.x = explicit_box.x + explicit_box.width;
                moved = true;
            }
        }
        if (!moved) {
            break;
        }
    }
    /* Downstream box consumers use signed int coordinates and extents. */
    if (result.x > INT_MAX - result.width) {
        return false;
    }
    *geometry = result;
    return true;
}

bool hikaru_state_add_output(struct hikaru_state *state, const char *name, int width, int height) {
    const struct hikaru_output_config config = {
        .width = width, .height = height, .scale = 1.0f, .enabled = true
    };
    if (!hikaru_output_config_is_valid(&config) || !hikaru_state_detect_output(state, name)) {
        return false;
    }
    const int output_id = state->next_output_id - 1;
    struct hikaru_change_set changes;
    return hikaru_state_create_output(state, output_id) &&
        hikaru_state_prepare_output(state, output_id, &config, &changes) &&
        hikaru_state_finish_output(state, &changes, true);
}

bool hikaru_state_configure_output(struct hikaru_state *state, int output_index, int width, int height) {
    if (state == NULL || output_index < 0 || output_index >= state->output_count) {
        return false;
    }

    struct hikaru_output *output = &state->outputs[output_index];
    struct hikaru_output_config config = hikaru_output_current_config(output);
    config.width = width;
    config.height = height;
    config.enabled = true;
    struct hikaru_change_set changes;
    return hikaru_state_prepare_output(state, output->id, &config, &changes) &&
        (changes.flags == 0 || hikaru_state_finish_output(state, &changes, true));
}

bool hikaru_state_disable_output(struct hikaru_state *state, int output_index) {
    if (state == NULL || output_index < 0 || output_index >= state->output_count) {
        return false;
    }

    struct hikaru_output *output = &state->outputs[output_index];
    struct hikaru_output_config config = hikaru_output_current_config(output);
    config.enabled = false;
    struct hikaru_change_set changes;
    return hikaru_state_prepare_output(state, output->id, &config, &changes) &&
        (changes.flags == 0 || hikaru_state_finish_output(state, &changes, true));
}

bool hikaru_state_set_output_power(struct hikaru_state *state, int output_id, bool powered,
        struct hikaru_change_set *changes) {
    const int index = hikaru_state_output_index_from_id(state, output_id);
    if (index < 0 || changes == NULL) {
        return false;
    }
    struct hikaru_output *output = &state->outputs[index];
    if (output->state != HIKARU_OUTPUT_ACTIVE && output->state != HIKARU_OUTPUT_DISABLED) {
        return false;
    }
    if (output->powered == powered) {
        *changes = (struct hikaru_change_set){ .output_id = output_id, .serial = output->config_serial };
        return true;
    }
    output->powered = powered;
    *changes = (struct hikaru_change_set){
        .flags = HIKARU_CHANGE_OUTPUT_POWER, .output_id = output_id, .serial = output->config_serial
    };
    return true;
}

/* Puts shown scratchpad windows of a workspace away unless an enabled output
 * other than output_index (-1 for none) shows it. */
static void hikaru_stash_unshown_scratchpad(struct hikaru_state *state, int workspace, int output_index) {
    for (int index = 0; index < state->output_count; ++index) {
        if (index == output_index) {
            continue;
        }
        if (state->outputs[index].workspace_index == workspace &&
            hikaru_output_current_config(&state->outputs[index]).enabled) {
            return;
        }
    }
    for (int index = 0; index < state->view_count; ++index) {
        struct hikaru_view *view = &state->views[index];
        if (view->scratchpad_member && !view->scratchpad_stashed &&
            view->workspace_index == workspace) {
            view->scratchpad_stashed = true;
            state->scratchpad_recent_id = view->id;
        }
    }
}

bool hikaru_state_destroy_output(struct hikaru_state *state, int output_index) {
    if (state == NULL || output_index < 0 || output_index >= state->output_count) {
        return false;
    }

    if (!state->seat_pause.active) {
        hikaru_stash_unshown_scratchpad(state, state->outputs[output_index].workspace_index, output_index);
    }
    for (int i = output_index; i + 1 < state->output_count; ++i) {
        state->outputs[i] = state->outputs[i + 1];
    }

    memset(&state->outputs[state->output_count - 1], 0, sizeof(state->outputs[state->output_count - 1]));
    state->output_count -= 1;

    hikaru_repair_output_focus(state);
    return true;
}

void hikaru_state_pause_outputs(struct hikaru_state *state) {
    if (state == NULL || state->seat_pause.active) {
        return;
    }
    const struct hikaru_seat_pause previous = state->seat_pause;
    struct hikaru_seat_pause *pause = &state->seat_pause;
    memset(pause, 0, sizeof(*pause));
    pause->active = true;
    for (int index = 0; index < state->output_count; ++index) {
        const struct hikaru_output *output = &state->outputs[index];
        if (output->state != HIKARU_OUTPUT_ACTIVE && output->state != HIKARU_OUTPUT_DISABLED &&
            output->state != HIKARU_OUTPUT_RECONFIGURING) {
            continue;
        }
        struct hikaru_paused_output *kept = &pause->outputs[pause->output_count++];
        hikaru_copy_name(kept->name, sizeof(kept->name), output->name);
        hikaru_copy_name(kept->serial, sizeof(kept->serial), output->serial);
        kept->config = hikaru_output_current_config(output);
        kept->workspace_index = output->workspace_index;
        kept->progress = HIKARU_PAUSED_OUTPUT_AWAITED;
    }
    /* A monitor that has not answered since the previous pause is still
     * expected with what it had then. */
    for (int index = 0; index < previous.output_count && pause->output_count < HIKARU_MAX_OUTPUTS; ++index) {
        const struct hikaru_paused_output *missing = &previous.outputs[index];
        if (missing->progress != HIKARU_PAUSED_OUTPUT_RETURNED &&
            hikaru_paused_output_index(state, missing->name) < 0) {
            struct hikaru_paused_output *kept = &pause->outputs[pause->output_count++];
            *kept = *missing;
            kept->progress = HIKARU_PAUSED_OUTPUT_AWAITED;
        }
    }
}

bool hikaru_state_claim_paused_output(struct hikaru_state *state, int output_id,
        struct hikaru_output_config *config) {
    const int index = hikaru_state_output_index_from_id(state, output_id);
    if (index < 0 || config == NULL) {
        return false;
    }
    const int paused = hikaru_paused_output_index(state, state->outputs[index].name);
    if (paused < 0) {
        return false;
    }
    struct hikaru_paused_output *before = &state->seat_pause.outputs[paused];
    before->progress = HIKARU_PAUSED_OUTPUT_RETURNED;
    if (strcmp(before->serial, state->outputs[index].serial) != 0) {
        return false;
    }
    *config = before->config;
    return true;
}

bool hikaru_state_resume_outputs(struct hikaru_state *state) {
    if (state == NULL || !state->seat_pause.active) {
        return false;
    }
    struct hikaru_seat_pause *pause = &state->seat_pause;
    pause->active = false;
    bool returned = false;
    for (int index = 0; index < state->output_count; ++index) {
        returned = returned || hikaru_output_current_config(&state->outputs[index]).enabled;
    }
    /* With no output at all, slow monitors are still to come and keep their
     * workspaces. Next to others, one that is absent counts as unplugged. */
    for (int index = 0; returned && index < pause->output_count; ++index) {
        if (pause->outputs[index].progress == HIKARU_PAUSED_OUTPUT_AWAITED) {
            pause->outputs[index].progress = HIKARU_PAUSED_OUTPUT_MISSING;
        }
    }
    hikaru_repair_output_focus(state);
    for (int index = 0; index < pause->output_count; ++index) {
        if (pause->outputs[index].progress == HIKARU_PAUSED_OUTPUT_MISSING) {
            hikaru_stash_unshown_scratchpad(state, pause->outputs[index].workspace_index, -1);
        }
    }
    hikaru_repair_view_focus(state);
    return true;
}

bool hikaru_state_reassign_output_workspace(struct hikaru_state *state, int output_index, int workspace_index) {
    if (state == NULL || output_index < 0 || output_index >= state->output_count || workspace_index < 0 || workspace_index >= state->workspace_count) {
        return false;
    }
    if (hikaru_first_sheet(state, workspace_index) < 0) {
        return false;
    }

    state->outputs[output_index].workspace_index = workspace_index;
    hikaru_repair_output_focus(state);
    return true;
}

bool hikaru_state_set_mark(struct hikaru_state *state, const char *name, int view_id) {
    if (state == NULL || !hikaru_name_is_valid(name) || hikaru_state_view_index_from_id(state, view_id) < 0) {
        return false;
    }

    for (int i = 0; i < state->mark_count; ++i) {
        if (strcmp(state->marks[i].name, name) == 0) {
            state->marks[i].view_id = view_id;
            state->marks[i].valid = true;
            return true;
        }
    }

    if (state->mark_count >= HIKARU_MAX_MARKS) {
        return false;
    }

    struct hikaru_mark *mark = &state->marks[state->mark_count];
    hikaru_copy_name(mark->name, sizeof(mark->name), name);
    mark->view_id = view_id;
    mark->valid = true;
    state->mark_count += 1;
    return true;
}

bool hikaru_state_clear_mark(struct hikaru_state *state, const char *name) {
    if (state == NULL || !hikaru_name_is_valid(name)) {
        return false;
    }

    for (int i = 0; i < state->mark_count; ++i) {
        if (strcmp(state->marks[i].name, name) == 0) {
            for (int j = i; j + 1 < state->mark_count; ++j) {
                state->marks[j] = state->marks[j + 1];
            }
            memset(&state->marks[state->mark_count - 1], 0, sizeof(state->marks[state->mark_count - 1]));
            state->mark_count -= 1;
            return true;
        }
    }

    return false;
}

int hikaru_state_mark_view(const struct hikaru_state *state, const char *name) {
    if (state == NULL || !hikaru_name_is_valid(name)) {
        return -1;
    }
    for (int index = 0; index < state->mark_count; ++index) {
        if (state->marks[index].valid && strcmp(state->marks[index].name, name) == 0) {
            return state->marks[index].view_id;
        }
    }
    return -1;
}

bool hikaru_state_ensure_sheets(struct hikaru_state *state, int workspace_index, int count) {
    if (state == NULL || workspace_index < 0 || workspace_index >= state->workspace_count ||
        count < 1 || count > HIKARU_MAX_SHEETS_PER_WORKSPACE) {
        return false;
    }
    int existing = 0;
    for (int index = 0; index < state->sheet_count; ++index) {
        if (state->sheets[index].workspace_index == workspace_index) {
            existing += 1;
        }
    }
    while (existing < count) {
        char name[HIKARU_NAME_LEN];
        snprintf(name, sizeof(name), "%d", existing + 1);
        if (!hikaru_state_add_sheet(state, workspace_index, name)) {
            return false;
        }
        existing += 1;
    }
    return true;
}

bool hikaru_state_set_sheet_layout(struct hikaru_state *state, int sheet_index,
        enum hikaru_layout_mode layout) {
    if (state == NULL || sheet_index < 0 || sheet_index >= state->sheet_count ||
        layout < HIKARU_LAYOUT_SPLIT || layout > HIKARU_LAYOUT_SCROLL) {
        return false;
    }
    state->sheets[sheet_index].layout = layout;
    return true;
}

bool hikaru_state_view_title(struct hikaru_state *state, int view_id, const char *title,
        struct hikaru_change_set *changes) {
    const int index = hikaru_state_view_index_from_id(state, view_id);
    if (index < 0) {
        return false;
    }
    struct hikaru_change_set local = {0};
    struct hikaru_change_set *out = changes != NULL ? changes : &local;
    *out = (struct hikaru_change_set){0};
    char stored[HIKARU_TITLE_LEN];
    hikaru_copy_name(stored, sizeof(stored), title);
    if (strcmp(state->views[index].title, stored) == 0) {
        return true;
    }
    memcpy(state->views[index].title, stored, sizeof(stored));
    hikaru_consider_window_rule(state, index, out);
    out->flags |= HIKARU_CHANGE_TITLE;
    return true;
}

static bool hikaru_window_rule_matches(const struct hikaru_window_rule *rule, const struct hikaru_view *view) {
    if (rule->app_id[0] != '\0' && strcmp(rule->app_id, view->app_id) != 0) {
        return false;
    }
    if (rule->title[0] != '\0' && strstr(view->title, rule->title) == NULL) {
        return false;
    }
    if (rule->type == HIKARU_RULE_TYPE_DIALOG && view->parent_view_id < 0) {
        return false;
    }
    if (rule->type == HIKARU_RULE_TYPE_NORMAL && view->parent_view_id >= 0) {
        return false;
    }
    return true;
}

static int hikaru_window_rule_score(const struct hikaru_window_rule *rule) {
    int score = 0;
    if (rule->title[0] != '\0') {
        score += 2;
    }
    if (rule->type != HIKARU_RULE_TYPE_ANY) {
        score += 1;
    }
    return score;
}

static void hikaru_apply_window_rule(struct hikaru_state *state, int view_index,
        const struct hikaru_window_rule *rule, struct hikaru_change_set *changes) {
    struct hikaru_view *view = &state->views[view_index];
    int workspace = view->workspace_index;
    int sheet = view->sheet_index;
    if (rule->workspace[0] != '\0') {
        int named = -1;
        for (int index = 0; index < state->workspace_count; ++index) {
            if (strcmp(state->workspaces[index].name, rule->workspace) == 0) {
                named = index;
                break;
            }
        }
        if (named >= 0) {
            int target_sheet = rule->sheet_ordinal >= 0 ?
                hikaru_state_sheet_ordinal(state, named, rule->sheet_ordinal) :
                hikaru_active_sheet_for_workspace(state, named);
            if (target_sheet < 0) {
                target_sheet = hikaru_first_sheet(state, named);
            }
            if (target_sheet >= 0) {
                workspace = named;
                sheet = target_sheet;
            }
        }
    } else if (rule->sheet_ordinal >= 0) {
        const int target_sheet = hikaru_state_sheet_ordinal(state, view->workspace_index, rule->sheet_ordinal);
        if (target_sheet >= 0) {
            sheet = target_sheet;
        }
    }
    if (workspace != view->workspace_index || sheet != view->sheet_index) {
        const int previous_workspace = view->workspace_index;
        const int previous_sheet = view->sheet_index;
        view->workspace_index = workspace;
        view->sheet_index = sheet;
        if (state->focus.view_index == view_index) {
            struct hikaru_change_set switched = {0};
            bool placed = true;
            if (workspace != state->focus.workspace_index &&
                !hikaru_switch_workspace(state, workspace, &switched)) {
                placed = false;
            }
            if (placed && !hikaru_state_set_focus(state, workspace, sheet, view_index)) {
                placed = false;
            }
            if (!placed) {
                view->workspace_index = previous_workspace;
                view->sheet_index = previous_sheet;
                if (state->focus.workspace_index != previous_workspace) {
                    struct hikaru_change_set back = {0};
                    hikaru_switch_workspace(state, previous_workspace, &back);
                }
                hikaru_state_set_focus(state, previous_workspace, previous_sheet, view_index);
            } else {
                changes->flags |= HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS;
                changes->view_id = view->id;
            }
        } else {
            changes->flags |= HIKARU_CHANGE_VIEWS;
            changes->view_id = view->id;
        }
    }
    if ((rule->arrangement == HIKARU_RULE_ARRANGE_TILED ||
            rule->arrangement == HIKARU_RULE_ARRANGE_FLOATING) &&
        (view->arrangement == HIKARU_ARRANGE_TILED || view->arrangement == HIKARU_ARRANGE_FLOATING) &&
        !(rule->arrangement == HIKARU_RULE_ARRANGE_TILED && view->parent_view_id >= 0)) {
        const enum hikaru_view_arrangement next = rule->arrangement == HIKARU_RULE_ARRANGE_FLOATING ?
            HIKARU_ARRANGE_FLOATING : HIKARU_ARRANGE_TILED;
        if (view->arrangement != next) {
            view->arrangement = next;
            view->restored_arrangement = next;
            changes->flags |= HIKARU_CHANGE_VIEWS;
            changes->view_id = view->id;
        }
    }
}

bool hikaru_state_view_app_id(struct hikaru_state *state, int view_id, const char *app_id,
        struct hikaru_change_set *changes) {
    const int index = hikaru_state_view_index_from_id(state, view_id);
    if (index < 0 || changes == NULL) {
        return false;
    }
    *changes = (struct hikaru_change_set){0};
    char stored[HIKARU_TITLE_LEN];
    hikaru_copy_name(stored, sizeof(stored), app_id);
    if (strcmp(state->views[index].app_id, stored) == 0) {
        return true;
    }
    memcpy(state->views[index].app_id, stored, sizeof(stored));
    hikaru_consider_window_rule(state, index, changes);
    changes->flags |= HIKARU_CHANGE_TITLE;
    return true;
}

static void hikaru_consider_window_rule(struct hikaru_state *state, int view_index,
        struct hikaru_change_set *changes) {
    struct hikaru_view *view = &state->views[view_index];
    const struct hikaru_window_rule *best = NULL;
    int best_score = -1;
    for (int index = 0; index < state->window_rule_count; ++index) {
        const struct hikaru_window_rule *rule = &state->window_rules[index];
        int score;
        if (!hikaru_window_rule_matches(rule, view)) {
            continue;
        }
        score = hikaru_window_rule_score(rule);
        if (best == NULL || score >= best_score) {
            best = rule;
            best_score = score;
        }
    }
    if (best == NULL || best_score <= view->rule_match_score) {
        return;
    }
    view->rule_match_score = best_score;
    hikaru_apply_window_rule(state, view_index, best, changes);
}

bool hikaru_state_set_output_serial(struct hikaru_state *state, int output_id, const char *serial) {
    const int index = hikaru_state_output_index_from_id(state, output_id);
    if (index < 0) {
        return false;
    }
    hikaru_copy_name(state->outputs[index].serial, sizeof(state->outputs[index].serial), serial);
    return true;
}

bool hikaru_shortcut_inhibit_allowed(const struct hikaru_state *state, bool fullscreen) {
    if (state == NULL || state->shortcut_inhibit == HIKARU_SHORTCUT_INHIBIT_OFF) {
        return false;
    }
    if (state->shortcut_inhibit == HIKARU_SHORTCUT_INHIBIT_FULLSCREEN) {
        return fullscreen;
    }
    return true;
}

int hikaru_state_ensure_group(struct hikaru_state *state, const char *name) {
    if (state == NULL || !hikaru_name_is_valid(name)) {
        return -1;
    }
    for (int index = 0; index < state->group_count; ++index) {
        if (strcmp(state->groups[index].name, name) == 0) {
            return state->groups[index].id;
        }
    }
    if (state->group_count >= HIKARU_MAX_GROUPS || state->next_group_id == INT_MAX) {
        return -1;
    }
    struct hikaru_group *group = &state->groups[state->group_count++];
    hikaru_copy_name(group->name, sizeof(group->name), name);
    group->id = state->next_group_id++;
    group->hidden = false;
    return group->id;
}

bool hikaru_state_assign_group(struct hikaru_state *state, int view_id, int group_id) {
    const int index = hikaru_state_view_index_from_id(state, view_id);
    if (index < 0 || (group_id != -1 && hikaru_state_group_index_from_id(state, group_id) < 0)) {
        return false;
    }
    state->views[index].group_id = group_id;
    /* Joining a hidden group hides the view; focus must not stay on it. */
    if (index == state->focus.view_index && hikaru_view_is_hidden(state, &state->views[index])) {
        hikaru_repair_view_focus(state);
    }
    return true;
}

bool hikaru_state_grant_capture(struct hikaru_state *state, int client_id) {
    const int index = state != NULL ? hikaru_state_client_index_from_id(state, client_id) : -1;
    if (index < 0 || state->clients[index].jail[0] != '\0') {
        return false;
    }
    state->clients[index].capture_granted = true;
    return true;
}

bool hikaru_state_may_capture(const struct hikaru_state *state, int client_id) {
    const int index = state != NULL ? hikaru_state_client_index_from_id(state, client_id) : -1;
    if (index < 0 || state->lock != HIKARU_LOCK_NORMAL || state->clients[index].jail[0] != '\0') {
        return false;
    }
    return state->security.capture == HIKARU_CAPTURE_ANY ||
        (state->security.capture == HIKARU_CAPTURE_COMMANDS && state->clients[index].capture_granted);
}

void hikaru_state_note_input(struct hikaru_state *state, int64_t now_ms) {
    if (state != NULL) {
        state->idle.last_input_ms = now_ms;
        state->idle.waiting_since_ms = now_ms;
    }
}

bool hikaru_state_set_idle_inhibited(struct hikaru_state *state, bool inhibited, int64_t now_ms) {
    if (state == NULL || state->idle.inhibited == inhibited) {
        return false;
    }
    state->idle.inhibited = inhibited;
    if (!inhibited) {
        state->idle.waiting_since_ms = now_ms;
    }
    return true;
}

int64_t hikaru_state_idle_lock_delay(const struct hikaru_state *state, int64_t now_ms) {
    if (state == NULL || state->idle.lock_after <= 0 || state->lock != HIKARU_LOCK_NORMAL) {
        return -1;
    }
    const struct hikaru_idle_state *idle = &state->idle;
    if (idle->inhibited && idle->lock_limit == 0) {
        return -1;
    }
    int64_t due = idle->waiting_since_ms + (int64_t)idle->lock_after * 1000;
    if (idle->lock_limit > 0) {
        const int64_t latest = idle->last_input_ms + (int64_t)idle->lock_limit * 1000;
        if (idle->inhibited || latest < due) {
            due = latest;
        }
    }
    return due > now_ms ? due - now_ms : 0;
}

bool hikaru_state_set_lock(struct hikaru_state *state, enum hikaru_lock_phase phase,
        struct hikaru_change_set *changes) {
    if (state == NULL || changes == NULL || phase < HIKARU_LOCK_NORMAL || phase > HIKARU_LOCK_UNLOCKING) {
        return false;
    }
    if (phase == state->lock) {
        *changes = (struct hikaru_change_set){ .flags = HIKARU_CHANGE_LOCK };
        return true;
    }
    if (phase == HIKARU_LOCK_LOCKING && state->lock != HIKARU_LOCK_NORMAL) {
        return false;
    }
    if (phase == HIKARU_LOCK_LOCKED && state->lock != HIKARU_LOCK_LOCKING) {
        return false;
    }
    if (phase == HIKARU_LOCK_UNLOCKING && state->lock != HIKARU_LOCK_LOCKED) {
        return false;
    }
    if (phase == HIKARU_LOCK_NORMAL && state->lock != HIKARU_LOCK_UNLOCKING &&
        state->lock != HIKARU_LOCK_LOCKING) {
        return false;
    }
    bool cancelled_grab = false;
    if (phase == HIKARU_LOCK_NORMAL) {
        state->lock = HIKARU_LOCK_NORMAL;
        state->security.session_contents_exposed = true;
        int view_index = hikaru_state_view_index_from_id(state,
            state->sheets[state->focus.sheet_index].last_view_id);
        if (view_index >= 0 && (hikaru_view_is_hidden(state, &state->views[view_index]) ||
            state->views[view_index].sheet_index != state->focus.sheet_index)) {
            view_index = -1;
        }
        hikaru_state_set_focus(state, state->focus.workspace_index, state->focus.sheet_index, view_index);
        hikaru_repair_view_focus(state);
        hikaru_serve_clipboard_tool(state);
    } else {
        if (state->mode == HIKARU_MODE_MOVE || state->mode == HIKARU_MODE_RESIZE) {
            if (state->mode == HIKARU_MODE_MOVE) {
                const int grab = hikaru_state_view_index_from_id(state, state->input.grab_view_id);
                if (grab >= 0 && (state->views[grab].arrangement == HIKARU_ARRANGE_FLOATING ||
                        state->views[grab].parent_view_id >= 0)) {
                    hikaru_settle_floating(state, &state->views[grab]);
                }
            }
            state->input.grab_view_id = -1;
            state->input.resize_edges = 0;
            state->mode = HIKARU_MODE_NORMAL;
            cancelled_grab = true;
        }
        state->lock = phase;
        state->carry = (struct hikaru_carry){ .number = state->carry.number };
        state->security.session_contents_exposed = false;
        if (state->focus.view_index >= 0) {
            state->views[state->focus.view_index].focused = false;
            state->focus.view_index = -1;
        }
    }
    *changes = (struct hikaru_change_set){ .flags = HIKARU_CHANGE_LOCK | HIKARU_CHANGE_FOCUS | HIKARU_CHANGE_VIEWS };
    if (cancelled_grab) {
        changes->flags |= HIKARU_CHANGE_MODE;
    }
    return true;
}

bool hikaru_state_set_output_insets(struct hikaru_state *state, int output_id,
        int top, int right, int bottom, int left, struct hikaru_change_set *changes) {
    const int index = hikaru_state_output_index_from_id(state, output_id);
    if (index < 0 || changes == NULL || top < 0 || right < 0 || bottom < 0 || left < 0 ||
        top > 4096 || right > 4096 || bottom > 4096 || left > 4096) {
        return false;
    }
    struct hikaru_output *output = &state->outputs[index];
    *changes = (struct hikaru_change_set){0};
    if (output->inset_top == top && output->inset_right == right &&
        output->inset_bottom == bottom && output->inset_left == left) {
        return true;
    }
    output->inset_top = top;
    output->inset_right = right;
    output->inset_bottom = bottom;
    output->inset_left = left;
    changes->flags = HIKARU_CHANGE_VIEWS;
    changes->output_id = output_id;
    return true;
}

bool hikaru_state_view_set_urgent(struct hikaru_state *state, int view_id, bool urgent,
        struct hikaru_change_set *changes) {
    const int index = hikaru_state_view_index_from_id(state, view_id);
    if (index < 0 || changes == NULL) {
        return false;
    }
    state->views[index].urgent = urgent && state->focus.view_index != index;
    *changes = (struct hikaru_change_set){ .flags = HIKARU_CHANGE_VIEWS, .view_id = view_id };
    return true;
}

bool hikaru_state_set_mode(struct hikaru_state *state, enum hikaru_input_mode mode,
        struct hikaru_change_set *changes) {
    enum hikaru_input_mode previous;
    if (state == NULL || changes == NULL || mode < HIKARU_MODE_NORMAL || mode > HIKARU_MODE_OVERVIEW) {
        return false;
    }
    previous = state->mode;
    if (mode == HIKARU_MODE_NORMAL) {
        if (previous == HIKARU_MODE_MOVE) {
            const int grab = hikaru_state_view_index_from_id(state, state->input.grab_view_id);
            if (grab >= 0 && (state->views[grab].arrangement == HIKARU_ARRANGE_FLOATING ||
                    state->views[grab].parent_view_id >= 0)) {
                hikaru_settle_floating(state, &state->views[grab]);
            }
        }
        state->input.grab_view_id = -1;
        state->input.resize_edges = 0;
    }
    state->mode = mode;
    *changes = (struct hikaru_change_set){ .flags = HIKARU_CHANGE_MODE | HIKARU_CHANGE_VIEWS };
    if (previous == HIKARU_MODE_OVERVIEW && mode != HIKARU_MODE_OVERVIEW &&
        state->focus.view_index >= 0) {
        const int index = state->focus.view_index;
        struct hikaru_view *view = &state->views[index];
        if (view->workspace_index != state->focus.workspace_index) {
            struct hikaru_change_set switched = {0};
            hikaru_switch_workspace(state, view->workspace_index, &switched);
        }
        if (view->sheet_index != state->focus.sheet_index) {
            struct hikaru_change_set switched = {0};
            hikaru_switch_sheet(state, view->sheet_index, &switched);
        }
        hikaru_state_set_focus(state, view->workspace_index, view->sheet_index, index);
        changes->flags |= HIKARU_CHANGE_FOCUS;
    }
    return true;
}
