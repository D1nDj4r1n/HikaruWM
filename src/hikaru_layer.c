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
    struct wl_listener output_destroy;
    bool mapped;
    /* The configure that asks it to draw again, until it has. */
    uint32_t redraw_serial;
};

/* A popup of a layer surface, or of such a popup. Drawn in the tree of its
 * parent, so it shows and hides with the layer surface. */
struct hikaru_layer_popup {
    struct hikaru_shell_adapter *adapter;
    struct wlr_xdg_popup *popup;
    struct wlr_scene_tree *tree;
    struct wl_list link;
    struct wl_listener commit;
    struct wl_listener reposition;
    struct wl_listener destroy;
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

static void set_output_layers_enabled(struct hikaru_shell_adapter *adapter, int output_id, bool enabled) {
    struct hikaru_output_binding *output = hikaru_output_binding_from_id(adapter->outputs, output_id);
    struct hikaru_layer_surface *surface;
    if (output == NULL) {
        return;
    }
    wl_list_for_each(surface, &adapter->layers, link) {
        if (surface->layer->output == output->output && surface->scene != NULL) {
            wlr_scene_node_set_enabled(&surface->scene->tree->node, enabled);
        }
    }
}

/* As hikaru_shell_ask_redraw does for windows. One pixel less both ways: the
 * output may give a panel only its width, and the panel choose its height. */
static void ask_redraw(struct hikaru_layer_surface *surface) {
    const struct wlr_layer_surface_v1_state *current = &surface->layer->current;
    if (current->actual_width > 1 && current->actual_height > 1) {
        surface->redraw_serial = wlr_layer_surface_v1_configure(surface->layer,
            current->actual_width - 1, current->actual_height - 1);
    }
}

void hikaru_shell_layers_ask_redraw(struct hikaru_shell_adapter *adapter) {
    struct hikaru_layer_surface *surface;
    wl_list_for_each(surface, &adapter->layers, link) {
        if (surface->mapped && surface->layer->initialized) {
            ask_redraw(surface);
        }
    }
}

/* Places the output's surfaces that reserve space (reserving) or the
 * others, layer by layer from the background up; usable shrinks by each
 * mapped reserving surface. */
static void arrange_output_layers(struct hikaru_shell_adapter *adapter, struct hikaru_output_binding *output,
        bool reserving, const struct wlr_box *full, struct wlr_box *usable) {
    struct hikaru_layer_surface *surface;
    for (int layer_index = ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND;
            layer_index <= ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY; ++layer_index) {
        wl_list_for_each(surface, &adapter->layers, link) {
            /* wlroots asserts that a configured surface is initialized. A
             * client may hold back its first commit, and an unmap resets the
             * surface; such a surface is arranged on its next initial
             * commit. */
            if (surface->layer->output != output->output || surface->scene == NULL ||
                !surface->layer->initialized) {
                continue;
            }
            const int which = (int)surface->layer->current.layer;
            if (which != layer_index || adapter->layer_trees[layer_index] == NULL) {
                continue;
            }
            if ((surface->layer->current.exclusive_zone > 0) != reserving) {
                continue;
            }
            if (surface->scene->tree->node.parent != adapter->layer_trees[layer_index]) {
                wlr_scene_node_reparent(&surface->scene->tree->node, adapter->layer_trees[layer_index]);
            }
            /* Configure does not enable the node; unlock and a returning
             * output have to. Unmapped content stays hidden by its own
             * surface tree. */
            wlr_scene_node_set_enabled(&surface->scene->tree->node, adapter->core->lock == HIKARU_LOCK_NORMAL);
            if (adapter->core->lock != HIKARU_LOCK_NORMAL) {
                continue;
            }
            wlr_scene_layer_surface_v1_configure(surface->scene, full, usable);
            if (surface->redraw_serial != 0) {
                /* A program that gets both sizes at once draws only the last. */
                ask_redraw(surface);
            }
        }
    }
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
            /* A disabled output keeps its layer surfaces but shows none of
             * them, or they would stay at the old layout position, over
             * whichever output takes that place. */
            set_output_layers_enabled(adapter, output_id, false);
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
        if (output == NULL) {
            continue;
        }
        /* Two passes: surfaces that reserve space (exclusive zone > 0)
         * first, then the rest, so a surface with zone 0, such as a
         * notification, is placed in the area every panel leaves, whichever
         * was mapped first (wlr-layer-shell set_exclusive_zone). Zone -1
         * takes the full area either way. */
        arrange_output_layers(adapter, output, true, &full, &usable);
        arrange_output_layers(adapter, output, false, &full, &usable);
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
    hikaru_shell_restack(adapter);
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
    if (layer->redraw_serial != 0 &&
        hikaru_shell_answered(layer->layer->current.configure_serial, layer->redraw_serial)) {
        layer->redraw_serial = 0;
        hikaru_shell_layers_arrange(layer->adapter);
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
    layer->redraw_serial = 0;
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
    remove_listener(&layer->output_destroy);
    wl_list_remove(&layer->link);
    free(layer);
}

/* wlroots leaves a layer surface's output to the compositor. A surface
 * cannot outlive its output: close it, as the protocol says, and the client
 * may make a new one on another output. */
static void handle_layer_output_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_layer_surface *layer = wl_container_of(listener, layer, output_destroy);
    (void)data;
    remove_listener(&layer->output_destroy);
    layer->layer->output = NULL;
    wlr_layer_surface_v1_destroy(layer->layer);
}

static struct hikaru_layer_surface *find_layer(struct hikaru_shell_adapter *adapter,
        const struct wlr_layer_surface_v1 *layer_surface) {
    struct hikaru_layer_surface *layer;
    wl_list_for_each(layer, &adapter->layers, link) {
        if (layer->layer == layer_surface) {
            return layer;
        }
    }
    return NULL;
}

/* The output, in the root layer surface's coordinates, bounds the popup.
 * Without one the popup is configured as the client placed it. */
static void place_layer_popup(struct hikaru_layer_popup *tracked) {
    struct wlr_xdg_popup *popup = tracked->popup;
    struct wlr_surface *root = layer_root(popup->parent);
    struct wlr_layer_surface_v1 *layer_surface = root != NULL ? wlr_layer_surface_v1_try_from_wlr_surface(root) : NULL;
    struct hikaru_layer_surface *layer = layer_surface != NULL ? find_layer(tracked->adapter, layer_surface) : NULL;
    struct hikaru_output_binding *output = layer != NULL && layer->layer->output != NULL ?
        hikaru_output_binding_from_wlr(tracked->adapter->outputs, layer->layer->output) : NULL;
    struct hikaru_box geometry;
    int x = 0;
    int y = 0;
    if (!popup->base->initialized) {
        return;
    }
    if (output == NULL || layer->scene == NULL ||
        !hikaru_state_output_geometry(tracked->adapter->core, output->output_id, &geometry) ||
        !wlr_scene_node_coords(&layer->scene->tree->node, &x, &y)) {
        wlr_xdg_surface_schedule_configure(popup->base);
        return;
    }
    const struct wlr_box bounds = {
        .x = geometry.x - x, .y = geometry.y - y, .width = geometry.width, .height = geometry.height
    };
    wlr_xdg_popup_unconstrain_from_box(popup, &bounds);
}

static void handle_layer_popup_commit(struct wl_listener *listener, void *data) {
    struct hikaru_layer_popup *tracked = wl_container_of(listener, tracked, commit);
    (void)data;
    if (tracked->popup->base->initial_commit) {
        place_layer_popup(tracked);
    }
}

static void handle_layer_popup_reposition(struct wl_listener *listener, void *data) {
    struct hikaru_layer_popup *tracked = wl_container_of(listener, tracked, reposition);
    (void)data;
    place_layer_popup(tracked);
}

static void release_layer_popup(struct hikaru_layer_popup *tracked) {
    remove_listener(&tracked->commit);
    remove_listener(&tracked->reposition);
    remove_listener(&tracked->destroy);
    wl_list_remove(&tracked->link);
    free(tracked);
}

static void handle_layer_popup_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_layer_popup *tracked = wl_container_of(listener, tracked, destroy);
    (void)data;
    release_layer_popup(tracked);
}

void hikaru_shell_layer_popup(struct hikaru_shell_adapter *adapter, struct wlr_xdg_popup *popup) {
    struct wlr_scene_tree *parent = NULL;
    struct wlr_layer_surface_v1 *layer_surface;
    if (adapter == NULL || popup == NULL || popup->parent == NULL) {
        return;
    }
    layer_surface = wlr_layer_surface_v1_try_from_wlr_surface(popup->parent);
    if (layer_surface != NULL) {
        struct hikaru_layer_surface *layer = find_layer(adapter, layer_surface);
        parent = layer != NULL && layer->scene != NULL ? layer->scene->tree : NULL;
    } else {
        struct hikaru_layer_popup *tracked;
        wl_list_for_each(tracked, &adapter->layer_popups, link) {
            if (tracked->popup->base->surface == popup->parent) {
                parent = tracked->tree;
                break;
            }
        }
    }
    struct hikaru_layer_popup *tracked = parent != NULL ? calloc(1, sizeof(*tracked)) : NULL;
    if (tracked == NULL) {
        wlr_xdg_popup_destroy(popup);
        return;
    }
    tracked->tree = wlr_scene_xdg_surface_create(parent, popup->base);
    if (tracked->tree == NULL) {
        free(tracked);
        wlr_xdg_popup_destroy(popup);
        return;
    }
    tracked->adapter = adapter;
    tracked->popup = popup;
    tracked->commit.notify = handle_layer_popup_commit;
    tracked->reposition.notify = handle_layer_popup_reposition;
    tracked->destroy.notify = handle_layer_popup_destroy;
    wl_signal_add(&popup->base->surface->events.commit, &tracked->commit);
    wl_signal_add(&popup->events.reposition, &tracked->reposition);
    wl_signal_add(&popup->events.destroy, &tracked->destroy);
    wl_list_insert(&adapter->layer_popups, &tracked->link);
}

static void handle_layer_popup(struct wl_listener *listener, void *data) {
    struct hikaru_layer_surface *layer = wl_container_of(listener, layer, new_popup);
    hikaru_shell_layer_popup(layer->adapter, data);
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
    layer->output_destroy.notify = handle_layer_output_destroy;
    wl_signal_add(&surface->surface->events.commit, &layer->commit);
    wl_signal_add(&surface->surface->events.map, &layer->map);
    wl_signal_add(&surface->surface->events.unmap, &layer->unmap);
    wl_signal_add(&surface->events.destroy, &layer->destroy);
    wl_signal_add(&surface->events.new_popup, &layer->new_popup);
    wl_signal_add(&surface->output->events.destroy, &layer->output_destroy);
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
    wl_list_init(&adapter->layer_popups);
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
    if (adapter->layer_popups.next != NULL) {
        struct hikaru_layer_popup *popup;
        struct hikaru_layer_popup *popup_temporary;
        wl_list_for_each_safe(popup, popup_temporary, &adapter->layer_popups, link) {
            release_layer_popup(popup);
        }
    }
    if (adapter->layers.next != NULL) {
        wl_list_for_each_safe(layer, temporary, &adapter->layers, link) {
            handle_layer_destroy(&layer->destroy, NULL);
        }
    }
    adapter->layer_shell = NULL;
}
