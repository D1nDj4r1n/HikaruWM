/* wlr-layer-shell clients: bars and backgrounds other programs create.
 * They are scene nodes, disabled while locked. Hikaru does not draw a panel.
 * See docs/ARC/INTERN-READING.md section 7.
 */
#include "hikaru_shell.h"

#include <stdlib.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/box.h>

struct hikaru_layer_surface {
    struct hikaru_shell_adapter *adapter;
    struct wlr_layer_surface_v1 *layer;
    struct wlr_scene_layer_surface_v1 *scene;
    struct wl_list link;
    struct wl_listener commit;
    struct wl_listener map;
    struct wl_listener unmap;
    struct wl_listener destroy;
    struct wl_listener new_popup;
    bool mapped;
};

static void remove_listener(struct wl_listener *listener) {
    if (listener->link.prev == NULL) {
        wl_list_init(&listener->link);
        return;
    }
    wl_list_remove(&listener->link);
    wl_list_init(&listener->link);
}

static struct wlr_surface *layer_root(struct wlr_surface *surface) {
    struct wlr_surface *current = surface;
    for (int depth = 0; current != NULL && depth < 8; ++depth) {
        if (wlr_layer_surface_v1_try_from_wlr_surface(current) != NULL) {
            return current;
        }
        struct wlr_xdg_surface *xdg = wlr_xdg_surface_try_from_wlr_surface(current);
        if (xdg == NULL || xdg->role != WLR_XDG_SURFACE_ROLE_POPUP || xdg->popup == NULL) {
            break;
        }
        current = xdg->popup->parent;
    }
    return NULL;
}

void hikaru_shell_layers_restack(struct hikaru_shell_adapter *adapter) {
    if (adapter == NULL) {
        return;
    }
    if (adapter->layer_trees[ZWLR_LAYER_SHELL_V1_LAYER_TOP] != NULL) {
        wlr_scene_node_raise_to_top(&adapter->layer_trees[ZWLR_LAYER_SHELL_V1_LAYER_TOP]->node);
    }
    if (adapter->layer_trees[ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY] != NULL) {
        wlr_scene_node_raise_to_top(&adapter->layer_trees[ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY]->node);
    }
}

struct wlr_surface *hikaru_shell_layer_keyboard(struct hikaru_shell_adapter *adapter) {
    struct hikaru_layer_surface *layer;
    struct wlr_surface *selected = NULL;
    int best = -1;
    if (adapter == NULL || adapter->core->lock != HIKARU_LOCK_NORMAL) {
        return NULL;
    }
    wl_list_for_each(layer, &adapter->layers, link) {
        if (!layer->mapped || layer->layer->current.keyboard_interactive !=
            ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE) {
            continue;
        }
        if ((int)layer->layer->current.layer >= best) {
            best = (int)layer->layer->current.layer;
            selected = layer->layer->surface;
        }
    }
    return selected;
}

bool hikaru_shell_is_layer_surface(const struct hikaru_shell_adapter *adapter, struct wlr_surface *surface) {
    (void)adapter;
    return layer_root(surface) != NULL;
}

bool hikaru_shell_layer_wants_keyboard(const struct hikaru_shell_adapter *adapter, struct wlr_surface *surface) {
    struct wlr_surface *root = layer_root(surface);
    struct wlr_layer_surface_v1 *layer;
    (void)adapter;
    if (root == NULL) {
        return false;
    }
    layer = wlr_layer_surface_v1_try_from_wlr_surface(root);
    return layer != NULL && layer->current.keyboard_interactive !=
        ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE;
}

static bool assign_output(struct hikaru_shell_adapter *adapter, struct wlr_layer_surface_v1 *layer) {
    struct hikaru_output_binding *binding;
    if (layer->output != NULL) {
        return true;
    }
    binding = hikaru_output_binding_from_id(adapter->outputs, adapter->core->focus.output_id);
    if (binding == NULL && !wl_list_empty(&adapter->outputs->outputs)) {
        binding = wl_container_of(adapter->outputs->outputs.next, binding, link);
    }
    if (binding == NULL || binding->output == NULL) {
        return false;
    }
    layer->output = binding->output;
    return true;
}

void hikaru_shell_layers_arrange(struct hikaru_shell_adapter *adapter) {
    bool insets_changed = false;
    if (adapter == NULL || adapter->arranging_layers || adapter->outputs == NULL) {
        return;
    }
    adapter->arranging_layers = true;
    for (int index = 0; index < adapter->core->output_count; ++index) {
        struct hikaru_box geometry;
        struct hikaru_change_set changes;
        const int output_id = adapter->core->outputs[index].id;
        if (!hikaru_state_output_geometry(adapter->core, output_id, &geometry)) {
            if (hikaru_state_set_output_insets(adapter->core, output_id, 0, 0, 0, 0, &changes) &&
                changes.flags != 0) {
                insets_changed = true;
            }
            continue;
        }
        struct wlr_box full = {
            .x = geometry.x, .y = geometry.y, .width = geometry.width, .height = geometry.height
        };
        struct wlr_box usable = full;
        struct hikaru_output_binding *output = hikaru_output_binding_from_id(adapter->outputs, output_id);
        struct hikaru_layer_surface *surface;
        if (output == NULL) {
            continue;
        }
        for (int layer_index = ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND;
                layer_index <= ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY; ++layer_index) {
            wl_list_for_each(surface, &adapter->layers, link) {
                int which;
                if (surface->layer->output != output->output || surface->scene == NULL) {
                    continue;
                }
                which = surface->layer->initialized ? (int)surface->layer->current.layer :
                    (int)surface->layer->pending.layer;
                if (which != layer_index || adapter->layer_trees[layer_index] == NULL) {
                    continue;
                }
                if (surface->scene->tree->node.parent != adapter->layer_trees[layer_index]) {
                    wlr_scene_node_reparent(&surface->scene->tree->node, adapter->layer_trees[layer_index]);
                }
                if (adapter->core->lock != HIKARU_LOCK_NORMAL) {
                    wlr_scene_node_set_enabled(&surface->scene->tree->node, false);
                    continue;
                }
                wlr_scene_layer_surface_v1_configure(surface->scene, &full, &usable);
            }
        }
        int top = usable.y - full.y;
        int left = usable.x - full.x;
        int bottom = (full.y + full.height) - (usable.y + usable.height);
        int right = (full.x + full.width) - (usable.x + usable.width);
        if (top < 0) top = 0;
        if (left < 0) left = 0;
        if (bottom < 0) bottom = 0;
        if (right < 0) right = 0;
        if (hikaru_state_set_output_insets(adapter->core, output_id, top, right, bottom, left, &changes) &&
            changes.flags != 0) {
            insets_changed = true;
        }
    }
    adapter->arranging_layers = false;
    hikaru_shell_layers_restack(adapter);
    if (insets_changed) {
        const struct hikaru_change_set changes = { .flags = HIKARU_CHANGE_VIEWS };
        hikaru_shell_reconcile(adapter, &changes);
    }
}

static void focus_if_exclusive(struct hikaru_layer_surface *layer) {
    struct hikaru_change_set changes = { .flags = HIKARU_CHANGE_FOCUS };
    if (layer->mapped && layer->adapter->core->lock == HIKARU_LOCK_NORMAL &&
        layer->layer->current.keyboard_interactive == ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE) {
        hikaru_shell_reconcile(layer->adapter, &changes);
    }
}

static void handle_layer_commit(struct wl_listener *listener, void *data) {
    struct hikaru_layer_surface *layer = wl_container_of(listener, layer, commit);
    const uint32_t geometry = WLR_LAYER_SURFACE_V1_STATE_DESIRED_SIZE | WLR_LAYER_SURFACE_V1_STATE_ANCHOR |
        WLR_LAYER_SURFACE_V1_STATE_EXCLUSIVE_ZONE | WLR_LAYER_SURFACE_V1_STATE_MARGIN |
        WLR_LAYER_SURFACE_V1_STATE_LAYER;
    (void)data;
    if (!assign_output(layer->adapter, layer->layer)) {
        return;
    }
    if (layer->layer->initial_commit || (layer->layer->current.committed & geometry) != 0) {
        hikaru_shell_layers_arrange(layer->adapter);
        focus_if_exclusive(layer);
    }
}

static void handle_layer_map(struct wl_listener *listener, void *data) {
    struct hikaru_layer_surface *layer = wl_container_of(listener, layer, map);
    (void)data;
    layer->mapped = true;
    hikaru_shell_layers_arrange(layer->adapter);
    focus_if_exclusive(layer);
}

static void handle_layer_unmap(struct wl_listener *listener, void *data) {
    struct hikaru_layer_surface *layer = wl_container_of(listener, layer, unmap);
    struct hikaru_change_set changes = { .flags = HIKARU_CHANGE_FOCUS };
    (void)data;
    layer->mapped = false;
    hikaru_shell_layers_arrange(layer->adapter);
    if (layer->adapter->core->lock == HIKARU_LOCK_NORMAL) {
        hikaru_shell_reconcile(layer->adapter, &changes);
    }
}

static void handle_layer_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_layer_surface *layer = wl_container_of(listener, layer, destroy);
    (void)data;
    remove_listener(&layer->commit);
    remove_listener(&layer->map);
    remove_listener(&layer->unmap);
    remove_listener(&layer->destroy);
    remove_listener(&layer->new_popup);
    wl_list_remove(&layer->link);
    free(layer);
}

static void handle_layer_popup(struct wl_listener *listener, void *data) {
    struct hikaru_layer_surface *layer = wl_container_of(listener, layer, new_popup);
    struct wlr_xdg_popup *popup = data;
    struct hikaru_output_binding *output;
    struct wlr_box box;
    if (popup == NULL || layer->layer->output == NULL) {
        return;
    }
    output = hikaru_output_binding_from_wlr(layer->adapter->outputs, layer->layer->output);
    if (output == NULL) {
        return;
    }
    box = (struct wlr_box){ .width = output->output->width, .height = output->output->height };
    wlr_xdg_popup_unconstrain_from_box(popup, &box);
}

static void handle_new_layer(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, new_layer);
    struct wlr_layer_surface_v1 *surface = data;
    struct hikaru_layer_surface *layer;
    int index;
    if (surface == NULL) {
        return;
    }
    if (!assign_output(adapter, surface)) {
        wlr_layer_surface_v1_destroy(surface);
        return;
    }
    layer = calloc(1, sizeof(*layer));
    if (layer == NULL) {
        wlr_layer_surface_v1_destroy(surface);
        return;
    }
    index = (int)surface->pending.layer;
    if (index < ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND || index > ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY) {
        index = ZWLR_LAYER_SHELL_V1_LAYER_TOP;
    }
    layer->adapter = adapter;
    layer->layer = surface;
    layer->scene = wlr_scene_layer_surface_v1_create(adapter->layer_trees[index], surface);
    if (layer->scene == NULL) {
        free(layer);
        wlr_layer_surface_v1_destroy(surface);
        return;
    }
    layer->commit.notify = handle_layer_commit;
    layer->map.notify = handle_layer_map;
    layer->unmap.notify = handle_layer_unmap;
    layer->destroy.notify = handle_layer_destroy;
    layer->new_popup.notify = handle_layer_popup;
    wl_signal_add(&surface->surface->events.commit, &layer->commit);
    wl_signal_add(&surface->surface->events.map, &layer->map);
    wl_signal_add(&surface->surface->events.unmap, &layer->unmap);
    wl_signal_add(&surface->events.destroy, &layer->destroy);
    wl_signal_add(&surface->events.new_popup, &layer->new_popup);
    wl_list_insert(&adapter->layers, &layer->link);
}

bool hikaru_shell_layers_init(struct hikaru_shell_adapter *adapter) {
    static const int order[] = {
        ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND,
        ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM,
        ZWLR_LAYER_SHELL_V1_LAYER_TOP,
        ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY
    };
    if (adapter == NULL || adapter->outputs == NULL || adapter->outputs->content == NULL) {
        return false;
    }
    wl_list_init(&adapter->layers);
    wl_list_init(&adapter->new_layer.link);
    for (size_t index = 0; index < sizeof(order) / sizeof(order[0]); ++index) {
        adapter->layer_trees[order[index]] = wlr_scene_tree_create(adapter->outputs->content);
        if (adapter->layer_trees[order[index]] == NULL) {
            return false;
        }
    }
    adapter->layer_shell = wlr_layer_shell_v1_create(adapter->display, 4);
    if (adapter->layer_shell == NULL) {
        return false;
    }
    adapter->new_layer.notify = handle_new_layer;
    wl_signal_add(&adapter->layer_shell->events.new_surface, &adapter->new_layer);
    return true;
}

void hikaru_shell_layers_finish(struct hikaru_shell_adapter *adapter) {
    struct hikaru_layer_surface *layer;
    struct hikaru_layer_surface *temporary;
    if (adapter == NULL) {
        return;
    }
    remove_listener(&adapter->new_layer);
    if (adapter->layers.next != NULL) {
        wl_list_for_each_safe(layer, temporary, &adapter->layers, link) {
            handle_layer_destroy(&layer->destroy, NULL);
        }
    }
    adapter->layer_shell = NULL;
}
