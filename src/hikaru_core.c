#include "hikaru_core.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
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

static bool hikaru_output_config_is_valid(const struct hikaru_output_config *config) {
    return config != NULL && config->width > 0 && config->height > 0 &&
        config->refresh_mhz >= 0 && isfinite(config->scale) &&
        config->scale >= 0.25f && config->scale <= 8.0f &&
        config->transform >= HIKARU_TRANSFORM_NORMAL && config->transform <= HIKARU_TRANSFORM_FLIPPED_270 &&
        (double)config->width / config->scale >= 1 && (double)config->height / config->scale >= 1 &&
        (double)config->width / config->scale <= INT_MAX / HIKARU_MAX_OUTPUTS &&
        (double)config->height / config->scale <= INT_MAX / HIKARU_MAX_OUTPUTS;
}

static struct hikaru_output_config hikaru_output_current_config(const struct hikaru_output *output) {
    return (struct hikaru_output_config){
        .width = output->width, .height = output->height,
        .refresh_mhz = output->refresh_mhz, .scale = output->scale,
        .transform = output->transform,
        .enabled = output->state == HIKARU_OUTPUT_ACTIVE ||
            (output->state == HIKARU_OUTPUT_RECONFIGURING && output->previous_state == HIKARU_OUTPUT_ACTIVE)
    };
}

static int hikaru_first_sheet(const struct hikaru_state *state, int workspace_index) {
    for (int index = 0; index < state->sheet_count; ++index) {
        if (state->sheets[index].workspace_index == workspace_index) {
            return index;
        }
    }
    return -1;
}

static void hikaru_repair_output_focus(struct hikaru_state *state) {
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
            state->outputs[selected].workspace_index = state->focus.workspace_index;
        }
    }
    if (selected < 0) {
        hikaru_state_set_focus(state, state->focus.workspace_index, state->focus.sheet_index, -1);
        return;
    }
    const int workspace_index = state->outputs[selected].workspace_index;
    int sheet_index = state->focus.sheet_index;
    if (state->sheets[sheet_index].workspace_index != workspace_index) {
        sheet_index = hikaru_first_sheet(state, workspace_index);
    }
    int view_index = state->focus.view_index;
    if (view_index >= 0 && (!state->views[view_index].mapped ||
        state->views[view_index].workspace_index != workspace_index || state->views[view_index].sheet_index != sheet_index)) {
        view_index = -1;
    }
    if (view_index < 0 && (!preserved || workspace_index != state->focus.workspace_index)) {
        for (int index = 0; index < state->view_count; ++index) {
            if (state->views[index].mapped && state->views[index].workspace_index == workspace_index &&
                state->views[index].sheet_index == sheet_index) {
                view_index = index;
                break;
            }
        }
    }
    state->focus.output_id = state->outputs[selected].id;
    hikaru_state_set_focus(state, workspace_index, sheet_index, view_index);
}

void hikaru_state_init(struct hikaru_state *state) {
    if (state == NULL) {
        return;
    }

    memset(state, 0, sizeof(*state));
    state->selection_client_id = -1;
    state->input.pointer_surface_id = -1;
    state->workspace_count = 1;
    state->sheet_count = 1;
    hikaru_copy_name(state->workspaces[0].name, sizeof(state->workspaces[0].name), "default");
    state->workspaces[0].id = 0;
    hikaru_copy_name(state->sheets[0].name, sizeof(state->sheets[0].name), "default");
    state->sheets[0].workspace_index = 0;
    state->sheets[0].id = 0;
    state->focus.output_id = -1;
    state->focus.workspace_index = 0;
    state->focus.sheet_index = 0;
    state->focus.view_index = -1;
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

    if (state->mark_count < 0 || state->mark_count > HIKARU_MAX_MARKS) {
        return false;
    }
    if (state->input.keyboard_count < 0 || state->input.keyboard_count > 64 ||
        state->input.pointer_count < 0 || state->input.pointer_count > 64 ||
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
            hikaru_state_client_index_from_id(state, client_id) != index) {
            return false;
        }
    }
    if (state->selection_client_id != -1 && hikaru_state_client_index_from_id(state, state->selection_client_id) < 0) {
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
        if (!focused->mapped || focused->workspace_index != state->focus.workspace_index ||
            focused->sheet_index != state->focus.sheet_index) {
            return false;
        }
    }

    for (int i = 0; i < state->sheet_count; ++i) {
        if (state->sheets[i].workspace_index < 0 || state->sheets[i].workspace_index >= state->workspace_count) {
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
    } else if (active_output) {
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

int hikaru_state_connect_client(struct hikaru_state *state) {
    if (state == NULL || state->client_count < 0 || state->client_count >= HIKARU_MAX_CLIENTS ||
        state->next_client_id < 0 || state->next_client_id == INT_MAX) {
        return -1;
    }
    const int client_id = state->next_client_id++;
    state->clients[state->client_count++].id = client_id;
    return client_id;
}

int hikaru_state_create_surface(struct hikaru_state *state, int client_id) {
    if (hikaru_state_client_index_from_id(state, client_id) < 0 || state->surface_count < 0 ||
        state->surface_count >= HIKARU_MAX_SURFACES || state->next_surface_id < 0 || state->next_surface_id == INT_MAX) {
        return -1;
    }
    const int surface_id = state->next_surface_id++;
    state->surfaces[state->surface_count++] = (struct hikaru_surface_node){
        .id = surface_id, .client_id = client_id, .parent_id = -1,
        .role = HIKARU_SURFACE_NONE, .phase = HIKARU_SURFACE_CREATED
    };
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

static void hikaru_repair_view_focus(struct hikaru_state *state) {
    if (state->focus.view_index >= 0 && state->views[state->focus.view_index].mapped) {
        return;
    }
    int selected = -1;
    if (state->focus.output_id >= 0) {
        for (int index = state->view_count - 1; index >= 0; --index) {
            const struct hikaru_view *view = &state->views[index];
            if (view->mapped && view->workspace_index == state->focus.workspace_index &&
                view->sheet_index == state->focus.sheet_index) {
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
    if (!hikaru_state_add_view(state, "untitled", state->focus.workspace_index, state->focus.sheet_index)) {
        return -1;
    }
    struct hikaru_view *view = &state->views[state->view_count - 1];
    view->surface_id = surface_id;
    view->mapped = state->surfaces[index].phase == HIKARU_SURFACE_MAPPED;
    *changes = (struct hikaru_change_set){ .flags = HIKARU_CHANGE_VIEWS };
    return view->id;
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
        if (mapped && state->focus.output_id >= 0) {
            hikaru_state_set_focus(state, view->workspace_index, view->sheet_index, view_index);
        }
    }
    hikaru_repair_view_focus(state);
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
    *changes = (struct hikaru_change_set){ .flags = HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS };
    return true;
}

bool hikaru_state_disconnect_client(struct hikaru_state *state, int client_id,
        struct hikaru_change_set *changes) {
    const int index = hikaru_state_client_index_from_id(state, client_id);
    if (index < 0 || changes == NULL) {
        return false;
    }
    if (state->selection_client_id == client_id) {
        state->selection_client_id = -1;
    }
    for (int surface_index = state->surface_count - 1; surface_index >= 0; --surface_index) {
        if (state->surfaces[surface_index].client_id == client_id) {
            hikaru_state_destroy_surface(state, state->surfaces[surface_index].id, changes);
        }
    }
    for (int position = index; position + 1 < state->client_count; ++position) {
        state->clients[position] = state->clients[position + 1];
    }
    memset(&state->clients[--state->client_count], 0, sizeof(state->clients[0]));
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
    return true;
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
    *changes = (struct hikaru_change_set){ .flags = changed ? HIKARU_CHANGE_VIEWS : 0 };
    return true;
}

bool hikaru_state_request_selection(struct hikaru_state *state, int client_id, bool has_source,
        struct hikaru_change_set *changes) {
    if (state == NULL || changes == NULL || state->focus.view_index < 0 || state->focus.output_id < 0 ||
        hikaru_state_client_index_from_id(state, client_id) < 0) {
        return false;
    }
    struct hikaru_surface_tree tree;
    const struct hikaru_view *view = &state->views[state->focus.view_index];
    if (!view->mapped || !hikaru_state_surface_tree(state, view->surface_id, &tree) || tree.client_id != client_id) {
        return false;
    }
    state->selection_client_id = has_source ? client_id : -1;
    *changes = (struct hikaru_change_set){ .flags = HIKARU_CHANGE_SELECTION };
    return true;
}

void hikaru_state_clear_selection(struct hikaru_state *state) {
    if (state != NULL) {
        state->selection_client_id = -1;
    }
}

bool hikaru_state_view_presentation(const struct hikaru_state *state, int view_id,
        struct hikaru_view_presentation *presentation) {
    const int index = hikaru_state_view_index_from_id(state, view_id);
    if (index < 0 || presentation == NULL) {
        return false;
    }
    const struct hikaru_view *view = &state->views[index];
    *presentation = (struct hikaru_view_presentation){
        .geometry = { .width = view->width, .height = view->height }, .output_id = -1
    };
    struct hikaru_box output_geometry;
    for (int output_index = 0; output_index < state->output_count; ++output_index) {
        const struct hikaru_output *output = &state->outputs[output_index];
        if (output->workspace_index != view->workspace_index ||
            !hikaru_state_output_geometry(state, output->id, &output_geometry)) {
            continue;
        }
        const int sheet_index = state->focus.workspace_index == view->workspace_index ?
            state->focus.sheet_index : hikaru_first_sheet(state, view->workspace_index);
        presentation->output_id = output->id;
        presentation->visible = view->mapped && sheet_index == view->sheet_index;
        presentation->activated = presentation->visible && state->focus.view_index == index;
        const int offset = 24 * (1 + index % 8);
        const int space_x = output_geometry.width > view->width ? output_geometry.width - view->width : 0;
        const int space_y = output_geometry.height > view->height ? output_geometry.height - view->height : 0;
        presentation->geometry.x = output_geometry.x + (offset < space_x ? offset : space_x);
        presentation->geometry.y = output_geometry.y + (offset < space_y ? offset : space_y);
        return true;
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

bool hikaru_state_apply_action(struct hikaru_state *state, const struct hikaru_action *action,
        struct hikaru_change_set *changes) {
    if (state == NULL || action == NULL || changes == NULL) {
        return false;
    }
    *changes = (struct hikaru_change_set){0};
    if (action->type == HIKARU_ACTION_STOP) {
        state->input.stop_requested = true;
        changes->flags = HIKARU_CHANGE_STOP;
        return true;
    }
    if (action->type == HIKARU_ACTION_POINTER_SURFACE) {
        if (action->target_id != -1) {
            struct hikaru_surface_tree tree;
            struct hikaru_view_presentation presentation;
            const int index = hikaru_state_surface_index_from_id(state, action->target_id);
            if (index < 0 || state->surfaces[index].phase != HIKARU_SURFACE_MAPPED ||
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
            }
        }
        if (!found) {
            return false;
        }
        state->input.pointer_x = selected_x;
        state->input.pointer_y = selected_y;
        changes->flags = HIKARU_CHANGE_CURSOR;
        return true;
    }
    if (state->focus.output_id < 0) {
        return false;
    }
    if (action->type == HIKARU_ACTION_TERMINAL) {
        changes->flags = HIKARU_CHANGE_TERMINAL;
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
    int view_index = -1;
    if (action->type == HIKARU_ACTION_FOCUS_VIEW) {
        view_index = hikaru_state_view_index_from_id(state, action->target_id);
    } else if (action->type == HIKARU_ACTION_FOCUS_NEXT || action->type == HIKARU_ACTION_FOCUS_PREVIOUS) {
        const int direction = action->type == HIKARU_ACTION_FOCUS_NEXT ? 1 : -1;
        for (int offset = 1; offset <= state->view_count; ++offset) {
            const int candidate = (state->focus.view_index + direction * offset + 2 * state->view_count) % state->view_count;
            struct hikaru_view_presentation presentation;
            if (state->views[candidate].workspace_index == state->focus.workspace_index &&
                hikaru_state_view_presentation(state, state->views[candidate].id, &presentation) && presentation.visible) {
                view_index = candidate;
                break;
            }
        }
    }
    if (view_index < 0) {
        return false;
    }
    struct hikaru_view_presentation presentation;
    const struct hikaru_view *view = &state->views[view_index];
    if (!hikaru_state_view_presentation(state, view->id, &presentation) || !presentation.visible ||
        !hikaru_state_set_focus(state, view->workspace_index, view->sheet_index, view_index)) {
        return false;
    }
    changes->flags = HIKARU_CHANGE_FOCUS | HIKARU_CHANGE_VIEWS;
    return true;
}

bool hikaru_state_add_workspace(struct hikaru_state *state, const char *name) {
    if (state == NULL || !hikaru_name_is_valid(name) || state->workspace_count >= HIKARU_MAX_WORKSPACES) {
        return false;
    }

    struct hikaru_workspace *workspace = &state->workspaces[state->workspace_count];
    hikaru_copy_name(workspace->name, sizeof(workspace->name), name);
    workspace->id = state->workspace_count;
    state->workspace_count += 1;
    return true;
}

bool hikaru_state_add_sheet(struct hikaru_state *state, int workspace_index, const char *name) {
    if (state == NULL || !hikaru_name_is_valid(name) || workspace_index < 0 || workspace_index >= state->workspace_count) {
        return false;
    }

    if (state->sheet_count >= HIKARU_MAX_SHEETS) {
        return false;
    }

    struct hikaru_sheet *sheet = &state->sheets[state->sheet_count];
    hikaru_copy_name(sheet->name, sizeof(sheet->name), name);
    sheet->workspace_index = workspace_index;
    sheet->id = state->sheet_count;
    state->sheet_count += 1;
    return true;
}

bool hikaru_state_add_view(struct hikaru_state *state, const char *title, int workspace_index, int sheet_index) {
    if (state == NULL || !hikaru_name_is_valid(title) || workspace_index < 0 || workspace_index >= state->workspace_count || sheet_index < 0 || sheet_index >= state->sheet_count) {
        return false;
    }

    if (state->sheets[sheet_index].workspace_index != workspace_index ||
        state->view_count >= HIKARU_MAX_VIEWS || state->next_view_id == INT_MAX) {
        return false;
    }

    struct hikaru_view *view = &state->views[state->view_count];
    hikaru_copy_name(view->title, sizeof(view->title), title);
    view->id = state->next_view_id++;
    view->surface_id = -1;
    view->parent_view_id = -1;
    view->width = 640;
    view->height = 480;
    view->workspace_index = workspace_index;
    view->sheet_index = sheet_index;
    view->mapped = true;
    view->focused = false;
    view->close_requested = false;
    state->view_count += 1;
    return true;
}

bool hikaru_state_destroy_view(struct hikaru_state *state, int view_index) {
    if (state == NULL || !hikaru_view_is_valid_index(state, view_index)) {
        return false;
    }

    const int view_id = state->views[view_index].id;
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

bool hikaru_state_set_focus(struct hikaru_state *state, int workspace_index, int sheet_index, int view_index) {
    if (state == NULL || workspace_index < 0 || workspace_index >= state->workspace_count || sheet_index < 0 || sheet_index >= state->sheet_count) {
        return false;
    }

    if (view_index < -1 || view_index >= state->view_count ||
        state->sheets[sheet_index].workspace_index != workspace_index) {
        return false;
    }
    if (view_index >= 0 && (!state->views[view_index].mapped ||
        state->views[view_index].workspace_index != workspace_index || state->views[view_index].sheet_index != sheet_index)) {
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

    for (int i = 0; i < state->view_count; ++i) {
        state->views[i].focused = false;
    }

    if (view_index >= 0) {
        state->views[view_index].focused = true;
    }

    state->focus.output_id = output_id;
    state->focus.workspace_index = workspace_index;
    state->focus.sheet_index = sheet_index;
    state->focus.view_index = view_index;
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

    struct hikaru_output *output = &state->outputs[state->output_count];
    memset(output, 0, sizeof(*output));
    hikaru_copy_name(output->name, sizeof(output->name), name);
    output->id = state->next_output_id++;
    output->workspace_index = 0;
    output->state = HIKARU_OUTPUT_DETECTED;
    state->output_count += 1;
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
    if (current.width == config->width && current.height == config->height &&
        current.refresh_mhz == config->refresh_mhz && current.scale == config->scale &&
        current.transform == config->transform && current.enabled == config->enabled) {
        *changes = (struct hikaru_change_set){ .output_id = output_id, .serial = output->config_serial };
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
    for (int position = 0; position <= index; ++position) {
        const struct hikaru_output_config config = hikaru_output_current_config(&state->outputs[position]);
        if (!config.enabled) {
            continue;
        }
        if (!hikaru_output_config_is_valid(&config)) {
            return false;
        }
        const bool rotated = config.transform % 2 != 0;
        const int width = (int)((double)(rotated ? config.height : config.width) / config.scale);
        const int height = (int)((double)(rotated ? config.width : config.height) / config.scale);
        if (position == index) {
            result.width = width;
            result.height = height;
        } else {
            result.x += width;
        }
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
    const int output_id = state->outputs[state->output_count - 1].id;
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

bool hikaru_state_destroy_output(struct hikaru_state *state, int output_index) {
    if (state == NULL || output_index < 0 || output_index >= state->output_count) {
        return false;
    }

    for (int i = output_index; i + 1 < state->output_count; ++i) {
        state->outputs[i] = state->outputs[i + 1];
    }

    memset(&state->outputs[state->output_count - 1], 0, sizeof(state->outputs[state->output_count - 1]));
    state->output_count -= 1;

    hikaru_repair_output_focus(state);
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
