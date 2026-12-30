/* Client surfaces and the scene. Turns Wayland roles into Core views, then
 * reconciles the scene from a change set. See docs/ARC/INTERN-READING.md section 5.
 */
#include "hikaru_shell.h"
#include "hikaru_lock.h"
#include "hikaru_peer.h"
#include "hikaru_process.h"
#include "hikaru_xwayland.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wlr/types/wlr_color_management_v1.h>
#include <wlr/types/wlr_gamma_control_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor_shape_v1.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_fractional_scale_v1.h>
#include <wlr/types/wlr_idle_inhibit_v1.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include <wlr/types/wlr_input_method_v2.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_keyboard_shortcuts_inhibit_v1.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_pointer_constraints_v1.h>
#include <wlr/types/wlr_pointer_gestures_v1.h>
#include <wlr/types/wlr_primary_selection.h>
#include <wlr/types/wlr_primary_selection_v1.h>
#include <wlr/types/wlr_relative_pointer_v1.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_security_context_v1.h>
#include <wlr/types/wlr_single_pixel_buffer_v1.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_tablet_v2.h>
#include <wlr/types/wlr_text_input_v3.h>
#include <wlr/util/box.h>
#include <wlr/types/wlr_viewporter.h>
#include <wlr/types/wlr_xdg_activation_v1.h>
#include <wlr/types/wlr_server_decoration.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/edges.h>
#include <wlr/types/wlr_scene.h>
#include "content-type-v1-protocol.h"
#ifdef HIKARU_HAS_XWAYLAND
#include <xcb/xproto.h>
#include <wlr/xwayland.h>
#endif

struct hikaru_client_binding {
    struct hikaru_shell_adapter *adapter;
    struct wl_client *client;
    int client_id;
    bool capture_logged;
    bool refusal_logged;
    struct wl_list link;
    struct wl_listener destroy;
};

struct hikaru_surface_binding {
    struct hikaru_shell_adapter *adapter;
    struct wlr_surface *surface;
    int surface_id;
    int client_id;
    int view_id;
    struct wlr_xdg_surface *xdg;
    struct wlr_scene_tree *tree;
    struct wlr_scene_tree *content;
    /* The window's own surfaces, without its popups: what clip_content cuts.
     * NULL for a menu, unless it is from a jail. */
    struct wlr_scene_tree *surface_tree;
    bool clip_enabled;
    int clip_width;
    int clip_height;
    struct wlr_scene_rect *border;
    /* Of a window or menu from a jail: the band between border and content. */
    struct wlr_scene_rect *frame;
    struct wl_resource *content_type_resource;
    int content_pending;
    int content_applied;
    struct wl_list link;
    struct wl_listener destroy;
    struct wl_listener map;
    struct wl_listener unmap;
    struct wl_listener commit;
    struct wl_listener new_subsurface;
    struct wl_listener subsurface_destroy;
    struct wl_listener xdg_destroy;
    struct wl_listener tree_destroy;
    struct wl_listener request_maximize;
    struct wl_listener request_fullscreen;
    struct wl_listener request_minimize;
    struct wl_listener request_move;
    struct wl_listener request_resize;
    struct wl_listener set_title;
    struct wl_listener set_app_id;
    struct wl_listener set_parent;
    bool animating;
    bool dim_applied;
    int64_t anim_start_ms;
    int anim_from_x;
    int anim_from_y;
    int anim_to_x;
    int anim_to_y;
    struct wl_listener reposition;
};

static bool xdg_is_toplevel(const struct wlr_xdg_surface *xdg) {
    return xdg != NULL && xdg->role == WLR_XDG_SURFACE_ROLE_TOPLEVEL && xdg->toplevel != NULL;
}

static bool xdg_is_popup(const struct wlr_xdg_surface *xdg) {
    return xdg != NULL && xdg->role == WLR_XDG_SURFACE_ROLE_POPUP && xdg->popup != NULL;
}

static void remove_listener(struct wl_listener *listener) {
    if (listener->link.prev == NULL) {
        wl_list_init(&listener->link);
        return;
    }
    wl_list_remove(&listener->link);
    wl_list_init(&listener->link);
}

static struct hikaru_surface_binding *find_surface(struct hikaru_shell_adapter *adapter,
        struct wlr_surface *surface) {
    struct hikaru_surface_binding *binding;
    wl_list_for_each(binding, &adapter->surfaces, link) {
        if (binding->surface == surface) {
            return binding;
        }
    }
    return NULL;
}

int hikaru_shell_surface_id(struct hikaru_shell_adapter *adapter, struct wlr_surface *surface) {
    struct hikaru_surface_binding *binding = find_surface(adapter, surface);
    return binding != NULL ? binding->surface_id : -1;
}

struct wlr_surface *hikaru_shell_view_surface(struct hikaru_shell_adapter *adapter, int view_id) {
    struct hikaru_surface_binding *binding;
    if (view_id < 0) {
        return NULL;
    }
    wl_list_for_each(binding, &adapter->surfaces, link) {
        if (binding->view_id == view_id) {
            return binding->surface;
        }
    }
    return NULL;
}

static void handle_tree_destroy(struct wl_listener *listener, void *data);
static void hikaru_shell_sync_input_method(struct hikaru_shell_adapter *adapter);
static void hikaru_shell_publish_content_type(struct hikaru_surface_binding *binding);

bool hikaru_shell_bind_managed_tree(struct hikaru_shell_adapter *adapter,
        struct wlr_surface *surface, int view_id, struct wlr_scene_tree *tree,
        struct wlr_scene_tree *content) {
    struct hikaru_surface_binding *binding = find_surface(adapter, surface);
    if (binding == NULL || view_id < 0 || tree == NULL || content == NULL || binding->tree != NULL) {
        return false;
    }
    binding->view_id = view_id;
    binding->tree = tree;
    binding->content = content;
    binding->surface_tree = content;
    hikaru_shell_publish_content_type(binding);
    if (wl_list_empty(&binding->tree_destroy.link)) {
        binding->tree_destroy.notify = handle_tree_destroy;
        wl_signal_add(&tree->node.events.destroy, &binding->tree_destroy);
    }
    return true;
}

void hikaru_shell_end_holds(struct hikaru_shell_adapter *adapter) {
    if (adapter->seat == NULL) {
        return;
    }
    if (adapter->seat->drag_source != NULL) {
        wlr_data_source_destroy(adapter->seat->drag_source);
    }
    wlr_seat_pointer_end_grab(adapter->seat);
    wlr_seat_keyboard_end_grab(adapter->seat);
    wlr_seat_touch_end_grab(adapter->seat);
}

bool hikaru_shell_pointer_withheld(const struct hikaru_shell_adapter *adapter, const struct wlr_surface *surface) {
    struct wlr_seat *seat = adapter->seat;
    if (seat->drag != NULL || !wlr_seat_pointer_has_grab(seat)) {
        return false;
    }
    const struct wlr_xdg_popup_grab *menu = seat->pointer_state.grab->data;
    return wl_resource_get_client(surface->resource) != menu->client;
}

/* A program may hold the input for a menu while it has the keyboard or the
 * pointer, so only the locker may while the session is locked. The protocol
 * wants a menu to answer something the user did; wlroots does not check. */
static bool may_hold_input(const struct hikaru_shell_adapter *adapter, const struct wl_client *client) {
    const struct wlr_seat_client *keyboard = adapter->seat->keyboard_state.focused_client;
    const struct wlr_seat_client *pointer = adapter->seat->pointer_state.focused_client;
    return (keyboard != NULL && keyboard->client == client) || (pointer != NULL && pointer->client == client);
}

/* What is typed to unlock is for the locker alone. A menu or a drag that held
 * the input would get it instead, and a finger stays with what it came down
 * on. None of them outlives the start of a lock. */
static void take_input_back(struct hikaru_shell_adapter *adapter) {
    hikaru_shell_end_holds(adapter);
    struct wlr_touch_point *point, *next;
    wl_list_for_each_safe(point, next, &adapter->seat->touch_state.touch_points, link) {
        if (point->client != NULL) {
            /* Forgets all fingers of the program, maybe the next one, too. */
            wlr_seat_touch_notify_cancel(adapter->seat, point->client);
            next = wl_container_of(adapter->seat->touch_state.touch_points.next, next, link);
        }
    }
}

/* wlroots starts the three grabs of a menu one after the other. */
static void handle_hold_begin(struct wl_listener *listener, void *data) {
    struct hikaru_hold_watch *watch = wl_container_of(listener, watch, begin);
    struct hikaru_shell_adapter *adapter = watch->shell;
    /* handle_request_drag has decided on this one, and to end a drag before
     * it has begun would free it under wlroots. */
    if (adapter->starting_drag) {
        return;
    }
    const struct wlr_xdg_popup_grab *menu =
        watch == &adapter->holds[0] ? ((const struct wlr_seat_pointer_grab *)data)->data :
        watch == &adapter->holds[1] ? ((const struct wlr_seat_keyboard_grab *)data)->data :
        ((const struct wlr_seat_touch_grab *)data)->data;
    if (!may_hold_input(adapter, menu->client)) {
        hikaru_shell_end_holds(adapter);
    }
}

static void reconcile_all(struct hikaru_shell_adapter *adapter) {
    const struct hikaru_change_set changes = { .flags = HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS };
    hikaru_shell_reconcile(adapter, &changes);
}

struct hikaru_idle_inhibitor {
    struct hikaru_shell_adapter *adapter;
    struct wlr_idle_inhibitor_v1 *inhibitor;
    struct wl_listener destroy;
    struct wl_listener map;
    struct wl_listener unmap;
};

static void hikaru_shell_refresh_idle_except(struct hikaru_shell_adapter *adapter,
        const struct wlr_idle_inhibitor_v1 *except) {
    bool inhibited = false;
    if (adapter->idle_inhibit != NULL && adapter->core->lock == HIKARU_LOCK_NORMAL) {
        struct wlr_idle_inhibitor_v1 *inhibitor;
        wl_list_for_each(inhibitor, &adapter->idle_inhibit->inhibitors, link) {
            if (inhibitor == except || inhibitor->surface == NULL || !inhibitor->surface->mapped) {
                continue;
            }
            struct hikaru_surface_tree tree;
            const int surface_id = hikaru_shell_surface_id(adapter, inhibitor->surface);
            struct hikaru_view_presentation presentation = {0};
            if (surface_id >= 0 && hikaru_state_surface_tree(adapter->core, surface_id, &tree) &&
                tree.view_id >= 0 && hikaru_state_view_presentation(adapter->core, tree.view_id, &presentation)) {
                if (presentation.visible) {
                    inhibited = true;
                    break;
                }
                continue;
            }
            inhibited = true;
            break;
        }
    }
    if (adapter->idle != NULL) {
        wlr_idle_notifier_v1_set_inhibited(adapter->idle, inhibited);
    }
    if (adapter->lock != NULL) {
        hikaru_lock_set_idle_inhibited(adapter->lock, inhibited);
    }
}

static void hikaru_shell_refresh_idle(struct hikaru_shell_adapter *adapter) {
    hikaru_shell_refresh_idle_except(adapter, NULL);
}

static void hikaru_shell_focus_text_inputs(struct hikaru_shell_adapter *adapter,
        struct wlr_surface *surface) {
    if (adapter->text_input == NULL) {
        return;
    }
    struct wl_client *surface_client = surface != NULL ? wl_resource_get_client(surface->resource) : NULL;
    struct wlr_text_input_v3 *text_input;
    wl_list_for_each(text_input, &adapter->text_input->text_inputs, link) {
        if (text_input->seat != NULL && text_input->seat != adapter->seat) {
            continue;
        }
        if (surface_client != NULL && wl_resource_get_client(text_input->resource) != surface_client) {
            if (text_input->focused_surface != NULL) {
                wlr_text_input_v3_send_leave(text_input);
            }
            continue;
        }
        if (text_input->focused_surface == surface) {
            continue;
        }
        if (text_input->focused_surface != NULL) {
            wlr_text_input_v3_send_leave(text_input);
        }
        if (surface != NULL) {
            wlr_text_input_v3_send_enter(text_input, surface);
        }
    }
}

static struct hikaru_surface_binding *binding_for_view(struct hikaru_shell_adapter *adapter, int view_id) {
    struct hikaru_surface_binding *binding;
    if (view_id < 0) {
        return NULL;
    }
    wl_list_for_each(binding, &adapter->surfaces, link) {
        if (binding->view_id == view_id && binding->tree != NULL) {
            return binding;
        }
    }
    return NULL;
}

static bool view_is_presented(struct hikaru_shell_adapter *adapter, int view_id) {
    struct hikaru_view_presentation presentation;
    return hikaru_state_view_presentation(adapter->core, view_id, &presentation) && presentation.visible;
}

static void hikaru_shell_raise_view_family(struct hikaru_shell_adapter *adapter, int view_id) {
    struct hikaru_surface_binding *binding = binding_for_view(adapter, view_id);
    if (binding != NULL) {
        wlr_scene_node_raise_to_top(&binding->tree->node);
    }
    int children[HIKARU_MAX_VIEWS];
    int child_count = 0;
    for (int index = 0; index < adapter->core->view_count; ++index) {
        const struct hikaru_view *view = &adapter->core->views[index];
        if (view->parent_view_id == view_id && view_is_presented(adapter, view->id) &&
            child_count < HIKARU_MAX_VIEWS) {
            children[child_count++] = view->id;
        }
    }
    for (int i = 1; i < child_count; ++i) {
        const int current = children[i];
        const int current_rank = adapter->core->views[hikaru_state_view_index_from_id(adapter->core, current)].stack_rank;
        int insert = i;
        while (insert > 0) {
            const int previous = children[insert - 1];
            const int previous_rank = adapter->core->views[hikaru_state_view_index_from_id(adapter->core, previous)].stack_rank;
            if (previous_rank <= current_rank) {
                break;
            }
            children[insert] = previous;
            insert -= 1;
        }
        children[insert] = current;
    }
    for (int index = 0; index < child_count; ++index) {
        hikaru_shell_raise_view_family(adapter, children[index]);
    }
}

/* Bottom to top: Core's band (tiled, floating, fullscreen), then focus
 * recency inside the band. Without the band, a floating window that was
 * focused before a tiled one opened stayed under it. */
static int64_t stack_key(struct hikaru_shell_adapter *adapter, int view_id) {
    struct hikaru_view_presentation presentation;
    const int index = hikaru_state_view_index_from_id(adapter->core, view_id);
    if (index < 0 || !hikaru_state_view_presentation(adapter->core, view_id, &presentation)) {
        return 0;
    }
    return ((int64_t)presentation.stack_layer << 32) | (uint32_t)adapter->core->views[index].stack_rank;
}

static void raise_layer(struct hikaru_shell_adapter *adapter, enum zwlr_layer_shell_v1_layer layer) {
    if (adapter->layer_trees[layer] != NULL) {
        wlr_scene_node_raise_to_top(&adapter->layer_trees[layer]->node);
    }
}

void hikaru_shell_restack(struct hikaru_shell_adapter *adapter) {
    int roots[HIKARU_MAX_VIEWS];
    int64_t keys[HIKARU_MAX_VIEWS];
    int root_count = 0;
    for (int index = 0; index < adapter->core->view_count; ++index) {
        const struct hikaru_view *view = &adapter->core->views[index];
        if (!view_is_presented(adapter, view->id)) {
            continue;
        }
        bool parent_visible = false;
        if (view->parent_view_id >= 0) {
            parent_visible = view_is_presented(adapter, view->parent_view_id);
        }
        if (!parent_visible && root_count < HIKARU_MAX_VIEWS) {
            keys[root_count] = stack_key(adapter, view->id);
            roots[root_count++] = view->id;
        }
    }
    for (int i = 1; i < root_count; ++i) {
        const int current = roots[i];
        const int64_t current_key = keys[i];
        int insert = i;
        while (insert > 0 && keys[insert - 1] > current_key) {
            roots[insert] = roots[insert - 1];
            keys[insert] = keys[insert - 1];
            insert -= 1;
        }
        roots[insert] = current;
        keys[insert] = current_key;
    }
    /* A menu such as wmenu is in the top layer, too. While it has the
     * keyboard it has to be seen, also over a fullscreen window. */
    struct wlr_surface *typed = hikaru_shell_layer_keyboard(adapter);
    const struct wlr_layer_surface_v1 *menu =
        typed != NULL ? wlr_layer_surface_v1_try_from_wlr_surface(typed) : NULL;
    const bool menu_on_top = menu != NULL && menu->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_TOP;
    bool panels = false;
    for (int index = 0; index < root_count; ++index) {
        if (!panels && !menu_on_top && keys[index] >> 32 >= HIKARU_STACK_FULLSCREEN) {
            raise_layer(adapter, ZWLR_LAYER_SHELL_V1_LAYER_TOP);
            panels = true;
        }
        hikaru_shell_raise_view_family(adapter, roots[index]);
    }
    if (!panels) {
        raise_layer(adapter, ZWLR_LAYER_SHELL_V1_LAYER_TOP);
    }
    raise_layer(adapter, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY);
}

static void hikaru_shell_refresh_aux(struct hikaru_shell_adapter *adapter) {
    hikaru_shell_refresh_idle(adapter);
    hikaru_shell_focus_text_inputs(adapter, adapter->seat != NULL ?
        adapter->seat->keyboard_state.focused_surface : NULL);
    hikaru_shell_sync_input_method(adapter);
}

static void hikaru_shell_detach_content_type(struct hikaru_surface_binding *binding) {
    if (binding->content_type_resource != NULL) {
        wl_resource_set_user_data(binding->content_type_resource, NULL);
        binding->content_type_resource = NULL;
    }
}

static void hikaru_shell_apply_content_type(struct hikaru_surface_binding *binding) {
    if (binding->content_applied == binding->content_pending) {
        return;
    }
    binding->content_applied = binding->content_pending;
    if (binding->view_id < 0) {
        return;
    }
    struct hikaru_change_set changes;
    hikaru_state_view_content_type(binding->adapter->core, binding->view_id,
        binding->content_applied, &changes);
}

static void hikaru_shell_publish_content_type(struct hikaru_surface_binding *binding) {
    if (binding->view_id < 0) {
        return;
    }
    struct hikaru_change_set changes;
    hikaru_state_view_content_type(binding->adapter->core, binding->view_id,
        binding->content_applied, &changes);
}

static void content_type_destroy(struct wl_client *client, struct wl_resource *resource) {
    struct hikaru_surface_binding *binding = wl_resource_get_user_data(resource);
    (void)client;
    if (binding != NULL) {
        binding->content_pending = WP_CONTENT_TYPE_V1_TYPE_NONE;
    }
    wl_resource_destroy(resource);
}

static void content_type_set(struct wl_client *client, struct wl_resource *resource, uint32_t type) {
    struct hikaru_surface_binding *binding = wl_resource_get_user_data(resource);
    (void)client;
    if (binding == NULL || type > WP_CONTENT_TYPE_V1_TYPE_GAME) {
        return;
    }
    binding->content_pending = (int)type;
}

static const struct wp_content_type_v1_interface content_type_impl = {
    .destroy = content_type_destroy,
    .set_content_type = content_type_set
};

static void content_type_resource_destroy(struct wl_resource *resource) {
    struct hikaru_surface_binding *binding = wl_resource_get_user_data(resource);
    if (binding != NULL && binding->content_type_resource == resource) {
        binding->content_type_resource = NULL;
    }
}

static void content_manager_destroy(struct wl_client *client, struct wl_resource *resource) {
    (void)client;
    wl_resource_destroy(resource);
}

static void content_manager_get(struct wl_client *client, struct wl_resource *resource,
        uint32_t id, struct wl_resource *surface_resource) {
    struct hikaru_shell_adapter *adapter = wl_resource_get_user_data(resource);
    struct wlr_surface *surface = wlr_surface_from_resource(surface_resource);
    struct hikaru_surface_binding *binding = surface != NULL ? find_surface(adapter, surface) : NULL;
    if (binding == NULL) {
        wl_client_post_implementation_error(client, "unknown surface for content type");
        return;
    }
    if (binding->content_type_resource != NULL) {
        wl_resource_post_error(resource, WP_CONTENT_TYPE_MANAGER_V1_ERROR_ALREADY_CONSTRUCTED,
            "wp_content_type_v1 already constructed for this surface");
        return;
    }
    struct wl_resource *object = wl_resource_create(client, &wp_content_type_v1_interface,
        wl_resource_get_version(resource), id);
    if (object == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    binding->content_type_resource = object;
    wl_resource_set_implementation(object, &content_type_impl, binding, content_type_resource_destroy);
}

static const struct wp_content_type_manager_v1_interface content_manager_impl = {
    .destroy = content_manager_destroy,
    .get_surface_content_type = content_manager_get
};

static void content_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    struct hikaru_shell_adapter *adapter = data;
    struct wl_resource *object = wl_resource_create(client, &wp_content_type_manager_v1_interface,
        (int)version, id);
    if (object == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(object, &content_manager_impl, adapter, NULL);
}

static int border_inset(const struct hikaru_state *state, const struct hikaru_box *geometry) {
    if (geometry == NULL) {
        return 0;
    }
    return hikaru_border_inset(state, geometry->width, geometry->height);
}

/* The border, and the frame of a window from a jail. */
static int view_inset(const struct hikaru_state *state, int view_id, const struct hikaru_box *geometry) {
    return hikaru_state_view_inset(state, view_id, geometry->width, geometry->height);
}

static void color_components(struct hikaru_color color, float out[4]) {
    out[0] = (float)color.r / 255.0f;
    out[1] = (float)color.g / 255.0f;
    out[2] = (float)color.b / 255.0f;
    out[3] = 1.0f;
}

static struct hikaru_color border_color(const struct hikaru_state *state, const struct hikaru_view *view,
        const struct hikaru_view_presentation *presentation) {
    if (view->urgent) {
        return state->appearance.urgent;
    }
    if (state->mode != HIKARU_MODE_NORMAL && presentation->activated) {
        return state->appearance.urgent;
    }
    if (presentation->activated) {
        return state->appearance.focused;
    }
    if (presentation->output_id != state->focus.output_id) {
        return state->appearance.inactive;
    }
    return state->appearance.unfocused;
}

static void sync_shortcut_inhibitors(struct hikaru_shell_adapter *adapter);

static int64_t monotonic_ms(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        return 0;
    }
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static void set_tree_opacity(struct wlr_scene_tree *tree, float opacity) {
    struct wlr_scene_node *node;
    wl_list_for_each(node, &tree->children, link) {
        if (node->type == WLR_SCENE_NODE_BUFFER) {
            struct wlr_scene_buffer *buffer = wlr_scene_buffer_from_node(node);
            if (buffer->opacity != opacity) {
                wlr_scene_buffer_set_opacity(buffer, opacity);
            }
        } else if (node->type == WLR_SCENE_NODE_TREE) {
            struct wlr_scene_tree *child = wlr_scene_tree_from_node(node);
            if (child != NULL) {
                set_tree_opacity(child, opacity);
            }
        }
    }
}

static void apply_dim(struct hikaru_surface_binding *binding, bool activated) {
    if (binding->content == NULL) {
        return;
    }
    if (binding->adapter->core->blur == HIKARU_BLUR_DIM) {
        set_tree_opacity(binding->content, activated ? 1.0f : 0.82f);
        binding->dim_applied = true;
    } else if (binding->dim_applied) {
        set_tree_opacity(binding->content, 1.0f);
        binding->dim_applied = false;
    }
}

static void snap_animations(struct hikaru_shell_adapter *adapter) {
    struct hikaru_surface_binding *binding;
    wl_list_for_each(binding, &adapter->surfaces, link) {
        if (!binding->animating || binding->tree == NULL) {
            binding->animating = false;
            continue;
        }
        wlr_scene_node_set_position(&binding->tree->node, binding->anim_to_x, binding->anim_to_y);
        binding->animating = false;
    }
}

static void schedule_animation_frames(struct hikaru_shell_adapter *adapter) {
    struct hikaru_output_binding *output;
    if (adapter->outputs == NULL) {
        return;
    }
    wl_list_for_each(output, &adapter->outputs->outputs, link) {
        if (output->output != NULL && output->output->enabled) {
            wlr_output_schedule_frame(output->output);
        }
    }
}

static int animation_tick(void *data) {
    struct hikaru_shell_adapter *adapter = data;
    const int duration = adapter->core->appearance.animation_ms;
    const int64_t now = monotonic_ms();
    bool pending = false;
    struct hikaru_surface_binding *binding;
    wl_list_for_each(binding, &adapter->surfaces, link) {
        int elapsed;
        struct hikaru_box mid;
        if (!binding->animating || binding->tree == NULL) {
            continue;
        }
        if (duration <= 0) {
            wlr_scene_node_set_position(&binding->tree->node, binding->anim_to_x, binding->anim_to_y);
            binding->animating = false;
            continue;
        }
        elapsed = now - binding->anim_start_ms > 1000000 ? 1000000 : (int)(now - binding->anim_start_ms);
        mid = hikaru_lerp_box(
            (struct hikaru_box){ binding->anim_from_x, binding->anim_from_y, 0, 0 },
            (struct hikaru_box){ binding->anim_to_x, binding->anim_to_y, 0, 0 },
            elapsed, duration);
        wlr_scene_node_set_position(&binding->tree->node, mid.x, mid.y);
        if (elapsed >= duration) {
            binding->animating = false;
        } else {
            pending = true;
        }
    }
    if (pending && adapter->animation_timer != NULL) {
        schedule_animation_frames(adapter);
        wl_event_source_timer_update(adapter->animation_timer, 16);
    }
    return 0;
}

static void arm_animation(struct hikaru_shell_adapter *adapter) {
    bool pending = false;
    struct hikaru_surface_binding *binding;
    wl_list_for_each(binding, &adapter->surfaces, link) {
        if (binding->animating) {
            pending = true;
            break;
        }
    }
    if (!pending) {
        return;
    }
    if (adapter->animation_timer == NULL) {
        struct wl_event_loop *loop = wl_display_get_event_loop(adapter->display);
        if (loop == NULL) {
            snap_animations(adapter);
            return;
        }
        adapter->animation_timer = wl_event_loop_add_timer(loop, animation_tick, adapter);
        if (adapter->animation_timer == NULL) {
            snap_animations(adapter);
            return;
        }
    }
    schedule_animation_frames(adapter);
    wl_event_source_timer_update(adapter->animation_timer, 16);
}

/* Cuts the window's surfaces to the size the layout gave it. The clip is in
 * the root surface's coordinates; an xdg window's visible part starts at its
 * window geometry, so the clip does too. Popups are not cut. */
static void apply_content_clip(struct hikaru_surface_binding *binding) {
    if (binding->surface_tree == NULL) {
        return;
    }
    if (!binding->clip_enabled || binding->clip_width <= 0 || binding->clip_height <= 0) {
        wlr_scene_subsurface_tree_set_clip(&binding->surface_tree->node, NULL);
        return;
    }
    struct wlr_box clip = { .width = binding->clip_width, .height = binding->clip_height };
    if (binding->xdg != NULL && xdg_is_toplevel(binding->xdg)) {
        clip.x = binding->xdg->geometry.x;
        clip.y = binding->xdg->geometry.y;
    }
    wlr_scene_subsurface_tree_set_clip(&binding->surface_tree->node, &clip);
}

static void place_view_node(struct hikaru_shell_adapter *adapter, struct hikaru_surface_binding *binding,
        int x, int y) {
    const bool was_enabled = binding->tree->node.enabled;
    const int duration = adapter->core->appearance.animation_ms;
    if (!was_enabled || duration <= 0 ||
        (binding->tree->node.x == x && binding->tree->node.y == y && !binding->animating)) {
        wlr_scene_node_set_position(&binding->tree->node, x, y);
        binding->animating = false;
    } else if (!binding->animating || binding->anim_to_x != x || binding->anim_to_y != y) {
        binding->anim_from_x = binding->tree->node.x;
        binding->anim_from_y = binding->tree->node.y;
        binding->anim_to_x = x;
        binding->anim_to_y = y;
        binding->anim_start_ms = monotonic_ms();
        binding->animating = true;
    }
    wlr_scene_node_set_enabled(&binding->tree->node, true);
}

/* The band that shows which jail a window or a menu is from. It is a hint for
 * the person in front of the screen and NOT a trust boundary: Hikaru draws
 * it, the program in the jail does not, but nothing depends on it. */
static void place_frame(struct hikaru_surface_binding *binding, const struct wlr_box *band, bool shown) {
    const char *jail = hikaru_state_client_jail(binding->adapter->core, binding->client_id);
    float color[4];
    if (jail == NULL) {
        return;
    }
    color_components(hikaru_state_jail_color(binding->adapter->core, jail), color);
    wlr_scene_node_set_position(&binding->frame->node, band->x, band->y);
    wlr_scene_rect_set_size(binding->frame, band->width, band->height);
    wlr_scene_rect_set_color(binding->frame, color);
    wlr_scene_node_set_enabled(&binding->frame->node, shown);
}

/* A menu may be anywhere and as large as its program likes. One from a jail is
 * cut to where its frame is in sight all around it, so that it cannot pass
 * for something else, and is not drawn at all where that leaves nothing. */
static void frame_menu(struct hikaru_surface_binding *binding) {
    if (!xdg_is_popup(binding->xdg) || binding->content == NULL || binding->surface_tree == NULL) {
        return;
    }
    const hikaru_state *core = binding->adapter->core;
    struct hikaru_surface_tree tree;
    struct hikaru_view_presentation presentation;
    struct hikaru_box output;
    if (!hikaru_state_surface_tree(core, binding->surface_id, &tree) ||
        !hikaru_state_view_presentation(core, tree.view_id, &presentation) ||
        !hikaru_state_output_geometry(core, presentation.output_id, &output)) {
        wlr_scene_node_set_enabled(&binding->surface_tree->node, false);
        wlr_scene_node_set_enabled(&binding->frame->node, false);
        return;
    }
    /* From the menu's corner: the scene moves the node of a commit later. */
    const struct wlr_box geometry = binding->xdg->geometry;
    const int inset = view_inset(core, tree.view_id, &presentation.geometry);
    int x = 0, y = 0;
    for (const struct wlr_xdg_surface *menu = binding->xdg; xdg_is_popup(menu);
            menu = wlr_xdg_surface_try_from_wlr_surface(menu->popup->parent)) {
        x += menu->popup->current.geometry.x;
        y += menu->popup->current.geometry.y;
    }
    const struct wlr_box room = {
        .x = output.x + HIKARU_JAIL_FRAME_PX - (presentation.geometry.x + inset + x),
        .y = output.y + HIKARU_JAIL_FRAME_PX - (presentation.geometry.y + inset + y),
        .width = output.width - HIKARU_JAIL_FRAME_PX * 2, .height = output.height - HIKARU_JAIL_FRAME_PX * 2
    };
    const struct wlr_box whole = { .width = geometry.width, .height = geometry.height };
    struct wlr_box seen;
    const bool shown = wlr_box_intersection(&seen, &whole, &room);
    if (shown) {
        const struct wlr_box clip = {
            .x = geometry.x + seen.x, .y = geometry.y + seen.y, .width = seen.width, .height = seen.height
        };
        wlr_scene_subsurface_tree_set_clip(&binding->surface_tree->node, &clip);
    }
    wlr_scene_node_set_enabled(&binding->surface_tree->node, shown);
    const struct wlr_box band = {
        .x = seen.x - HIKARU_JAIL_FRAME_PX, .y = seen.y - HIKARU_JAIL_FRAME_PX,
        .width = seen.width + HIKARU_JAIL_FRAME_PX * 2, .height = seen.height + HIKARU_JAIL_FRAME_PX * 2
    };
    place_frame(binding, &band, shown);
}

void hikaru_shell_reconcile(struct hikaru_shell_adapter *adapter,
        const struct hikaru_change_set *changes) {
    if (changes == NULL) {
        return;
    }
    if (changes->flags != 0) {
        wl_signal_emit_mutable(&adapter->published, NULL);
    }
    hikaru_output_sync_lock(adapter->outputs);
    if (changes->flags & HIKARU_CHANGE_CLOSE) {
        struct wlr_surface *surface = hikaru_shell_view_surface(adapter, changes->view_id);
        struct wlr_xdg_toplevel *toplevel = surface != NULL ? wlr_xdg_toplevel_try_from_wlr_surface(surface) : NULL;
        if (toplevel != NULL) {
            wlr_xdg_toplevel_send_close(toplevel);
        }
#ifdef HIKARU_HAS_XWAYLAND
        struct wlr_xwayland_surface *xsurface = surface != NULL ?
            wlr_xwayland_surface_try_from_wlr_surface(surface) : NULL;
        if (xsurface != NULL) {
            wlr_xwayland_surface_close(xsurface);
        }
#endif
    }
    if (changes->flags & HIKARU_CHANGE_LOCK) {
        take_input_back(adapter);
    }
    if (!(changes->flags & (HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS | HIKARU_CHANGE_LOCK))) {
        return;
    }
    struct hikaru_surface_binding *binding;
    struct wlr_surface *focused = NULL;
    wl_list_for_each(binding, &adapter->surfaces, link) {
        if (binding->view_id < 0 || binding->tree == NULL) {
            continue;
        }
        struct hikaru_view_presentation presentation;
        if (!hikaru_state_view_presentation(adapter->core, binding->view_id, &presentation)) {
            continue;
        }
        const int view_index = hikaru_state_view_index_from_id(adapter->core, binding->view_id);
        const struct hikaru_view *view = view_index >= 0 ? &adapter->core->views[view_index] : NULL;
        if (!presentation.visible) {
            /* Leave the node where it was. Moving a still-enabled tree to the
             * layout origin reads as the desktop sliding horizontally.
             * Arrangement acks (fullscreen, maximize, activation) still go
             * out. Size and tiling stay at the last real geometry so an
             * inactive sheet is not reconfigured to 0x0. */
            binding->animating = false;
            wlr_scene_node_set_enabled(&binding->tree->node, false);
            if (binding->xdg != NULL && binding->xdg->initialized && xdg_is_toplevel(binding->xdg) &&
                view != NULL) {
                if (binding->xdg->toplevel->scheduled.activated) {
                    wlr_xdg_toplevel_set_activated(binding->xdg->toplevel, false);
                }
                wlr_xdg_toplevel_set_maximized(binding->xdg->toplevel,
                    view->arrangement == HIKARU_ARRANGE_MAXIMIZED);
                wlr_xdg_toplevel_set_fullscreen(binding->xdg->toplevel,
                    view->arrangement == HIKARU_ARRANGE_FULLSCREEN);
            }
#ifdef HIKARU_HAS_XWAYLAND
            struct wlr_xwayland_surface *hidden_xsurface = binding->surface != NULL ?
                wlr_xwayland_surface_try_from_wlr_surface(binding->surface) : NULL;
            if (hidden_xsurface != NULL && view != NULL) {
                wlr_xwayland_surface_activate(hidden_xsurface, false);
                const bool hidden_maximized = view->arrangement == HIKARU_ARRANGE_MAXIMIZED;
                wlr_xwayland_surface_set_maximized(hidden_xsurface, hidden_maximized, hidden_maximized);
                wlr_xwayland_surface_set_fullscreen(hidden_xsurface,
                    view->arrangement == HIKARU_ARRANGE_FULLSCREEN);
            }
#endif
            continue;
        }
        place_view_node(adapter, binding, presentation.geometry.x, presentation.geometry.y);
        const bool bordered = view != NULL && xdg_is_toplevel(binding->xdg);
        const int border = bordered ? border_inset(adapter->core, &presentation.geometry) : 0;
        const int inset = bordered ? view_inset(adapter->core, binding->view_id, &presentation.geometry) : 0;
        const int content_width = presentation.geometry.width - inset * 2;
        const int content_height = presentation.geometry.height - inset * 2;
        binding->clip_enabled = presentation.clip_content;
        binding->clip_width = content_width;
        binding->clip_height = content_height;
        apply_content_clip(binding);
        if (binding->content != NULL) {
            wlr_scene_node_set_position(&binding->content->node, inset, inset);
            if (view != NULL) {
                apply_dim(binding, presentation.activated);
            }
        }
        if (binding->border != NULL) {
            float color[4];
            color_components(view != NULL ? border_color(adapter->core, view, &presentation) :
                adapter->core->appearance.unfocused, color);
            wlr_scene_rect_set_size(binding->border, presentation.geometry.width, presentation.geometry.height);
            wlr_scene_rect_set_color(binding->border, color);
            wlr_scene_node_set_enabled(&binding->border->node, presentation.visible && border > 0);
            wlr_scene_node_lower_to_bottom(&binding->border->node);
        }
        if (binding->frame != NULL) {
            const struct wlr_box band = {
                .x = border, .y = border,
                .width = presentation.geometry.width - border * 2,
                .height = presentation.geometry.height - border * 2
            };
            place_frame(binding, &band, inset > border);
        }
        if (binding->xdg != NULL && binding->xdg->initialized && xdg_is_toplevel(binding->xdg) && view != NULL) {
            if (binding->xdg->toplevel->scheduled.activated != presentation.activated) {
                wlr_xdg_toplevel_set_activated(binding->xdg->toplevel, presentation.activated);
            }
            wlr_xdg_toplevel_set_maximized(binding->xdg->toplevel,
                view->arrangement == HIKARU_ARRANGE_MAXIMIZED);
            wlr_xdg_toplevel_set_fullscreen(binding->xdg->toplevel,
                view->arrangement == HIKARU_ARRANGE_FULLSCREEN);
            wlr_xdg_toplevel_set_tiled(binding->xdg->toplevel, presentation.tiled_edges);
            if (presentation.visible && (binding->xdg->toplevel->scheduled.width != content_width ||
                binding->xdg->toplevel->scheduled.height != content_height)) {
                wlr_xdg_toplevel_set_size(binding->xdg->toplevel, content_width, content_height);
            }
        }
#ifdef HIKARU_HAS_XWAYLAND
        struct wlr_xwayland_surface *xsurface = binding->surface != NULL ?
            wlr_xwayland_surface_try_from_wlr_surface(binding->surface) : NULL;
        /* An override-redirect window (a menu, a tooltip) places itself; the
         * window manager must not configure or restack it. Configuring it to
         * a hidden view's empty geometry kept it from ever showing, and
         * wlroots asserts on restacking it. */
        if (xsurface != NULL && view != NULL && xsurface->override_redirect) {
            wlr_xwayland_surface_activate(xsurface, presentation.activated);
        } else if (xsurface != NULL && view != NULL) {
            /* X has no empty windows: an unmapped view keeps its own size. */
            if (content_width > 0 && content_height > 0) {
                wlr_xwayland_surface_configure(xsurface,
                    (int16_t)(presentation.geometry.x + border), (int16_t)(presentation.geometry.y + border),
                    (uint16_t)content_width, (uint16_t)content_height);
            }
            wlr_xwayland_surface_activate(xsurface, presentation.activated);
            const bool maximized = view->arrangement == HIKARU_ARRANGE_MAXIMIZED;
            wlr_xwayland_surface_set_maximized(xsurface, maximized, maximized);
            wlr_xwayland_surface_set_fullscreen(xsurface, view->arrangement == HIKARU_ARRANGE_FULLSCREEN);
            if (presentation.activated) {
                wlr_xwayland_surface_restack(xsurface, NULL, XCB_STACK_MODE_ABOVE);
            }
        }
#endif
        if (presentation.output_id >= 0) {
            const int output_index = hikaru_state_output_index_from_id(adapter->core, presentation.output_id);
            if (output_index >= 0 && binding->surface != NULL) {
                wlr_fractional_scale_v1_notify_scale(binding->surface,
                    adapter->core->outputs[output_index].scale);
            }
        }
        if (presentation.activated) {
            focused = binding->surface;
        }
    }
    wl_list_for_each(binding, &adapter->surfaces, link) {
        if (binding->frame != NULL && binding->view_id < 0) {
            frame_menu(binding);
        }
    }
    arm_animation(adapter);
    hikaru_shell_restack(adapter);
    {
        struct wlr_surface *layer_keyboard = hikaru_shell_layer_keyboard(adapter);
        if (layer_keyboard != NULL) {
            focused = layer_keyboard;
        }
    }
    if (changes->flags & HIKARU_CHANGE_LOCK) {
        hikaru_shell_layers_arrange(adapter);
    }
    if (adapter->lock != NULL) {
        hikaru_lock_reconcile(adapter->lock);
    }
    const int keyboard_surface_id = focused != NULL ? hikaru_shell_surface_id(adapter, focused) : -1;
    if (adapter->core->lock == HIKARU_LOCK_NORMAL && keyboard_surface_id != adapter->keyboard_surface_id) {
        adapter->keyboard_surface_id = keyboard_surface_id;
        /* A menu holds the keyboard as long as the focus stays. A drag goes
         * on: nobody has the keyboard during one. */
        if (adapter->seat->drag == NULL) {
            hikaru_shell_end_holds(adapter);
        }
    }
    if (!(wlr_seat_keyboard_has_grab(adapter->seat) || adapter->core->lock != HIKARU_LOCK_NORMAL) &&
        adapter->seat->keyboard_state.focused_surface != focused) {
        if (focused == NULL) {
            wlr_seat_keyboard_notify_clear_focus(adapter->seat);
        } else {
            struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(adapter->seat);
            struct wlr_keyboard_modifiers modifiers = {0};
            wlr_seat_keyboard_notify_enter(adapter->seat, focused,
                adapter->core->input.pressed_keys, adapter->core->input.pressed_key_count,
                keyboard != NULL ? &keyboard->modifiers : &modifiers);
        }
    }
    hikaru_shell_refresh_aux(adapter);
    sync_shortcut_inhibitors(adapter);
    wl_signal_emit_mutable(&adapter->changed, NULL);
}

static void handle_tree_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, tree_destroy);
    (void)data;
    remove_listener(&binding->tree_destroy);
    binding->tree = NULL;
    binding->content = NULL;
    binding->surface_tree = NULL;
    binding->border = NULL;
    binding->frame = NULL;
    binding->clip_enabled = false;
}

static void release_role(struct hikaru_surface_binding *binding) {
    remove_listener(&binding->xdg_destroy);
    remove_listener(&binding->request_maximize);
    remove_listener(&binding->request_fullscreen);
    remove_listener(&binding->request_minimize);
    remove_listener(&binding->request_move);
    remove_listener(&binding->request_resize);
    remove_listener(&binding->set_title);
    remove_listener(&binding->set_app_id);
    remove_listener(&binding->set_parent);
    remove_listener(&binding->reposition);
    if (binding->tree != NULL) {
        wlr_scene_node_destroy(&binding->tree->node);
    }
    const int index = hikaru_state_view_index_from_id(binding->adapter->core, binding->view_id);
    if (index >= 0) {
        hikaru_state_destroy_view(binding->adapter->core, index);
    }
    binding->view_id = -1;
    binding->xdg = NULL;
}

void hikaru_shell_release_managed(struct hikaru_shell_adapter *adapter, struct wlr_surface *surface) {
    struct hikaru_surface_binding *binding = find_surface(adapter, surface);
    if (binding == NULL) {
        return;
    }
    release_role(binding);
    struct hikaru_change_set changes;
    hikaru_state_surface_map(adapter->core, binding->surface_id, false, &changes);
    hikaru_shell_reconcile(adapter, &changes);
}

static void handle_xdg_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, xdg_destroy);
    (void)data;
    release_role(binding);
    struct hikaru_change_set changes;
    hikaru_state_surface_map(binding->adapter->core, binding->surface_id, false, &changes);
    reconcile_all(binding->adapter);
}

static void release_surface(struct hikaru_surface_binding *binding) {
    release_role(binding);
    remove_listener(&binding->destroy);
    remove_listener(&binding->map);
    remove_listener(&binding->unmap);
    remove_listener(&binding->commit);
    remove_listener(&binding->new_subsurface);
    remove_listener(&binding->subsurface_destroy);
    wl_list_remove(&binding->link);
    struct hikaru_change_set changes;
    hikaru_state_destroy_surface(binding->adapter->core, binding->surface_id, &changes);
    hikaru_shell_detach_content_type(binding);
    free(binding);
}

static void handle_surface_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, destroy);
    struct hikaru_shell_adapter *adapter = binding->adapter;
    (void)data;
    release_surface(binding);
    reconcile_all(adapter);
}

static void handle_client_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_client_binding *client = wl_container_of(listener, client, destroy);
    struct hikaru_shell_adapter *adapter = client->adapter;
    (void)data;
    struct hikaru_surface_binding *binding, *temporary;
    wl_list_for_each_safe(binding, temporary, &adapter->surfaces, link) {
        if (binding->client_id == client->client_id) {
            release_surface(binding);
        }
    }
    struct hikaru_change_set changes;
    hikaru_state_disconnect_client(adapter->core, client->client_id, &changes);
    fprintf(stderr, "Hikaru: client %d disconnected\n", client->client_id);
    remove_listener(&client->destroy);
    wl_list_remove(&client->link);
    free(client);
    hikaru_shell_reconcile(adapter, &changes);
}

static void handle_new_client(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, new_client);
    struct wl_client *client = data;
    struct hikaru_client_binding *binding = calloc(1, sizeof(*binding));
    char jail[HIKARU_NAME_LEN], kernel_jail[HIKARU_NAME_LEN];
    pid_t pid = 0;
    wl_client_get_credentials(client, &pid, NULL, NULL);
    const enum hikaru_peer_place place = hikaru_peer_place(pid, kernel_jail);
    hikaru_jail_label(jail, adapter->connecting_jail, place, kernel_jail);
    const pid_t session = hikaru_shell_client_session(client);
    int client_id = -1;
    if (binding != NULL) {
        client_id = jail[0] != '\0' ? hikaru_state_connect_jailed(adapter->core, jail) :
            hikaru_lock_is_locker(adapter->lock, session) ? hikaru_state_connect_locker(adapter->core) :
            hikaru_state_connect_client(adapter->core);
    }
    if (client_id < 0) {
        free(binding);
        wl_client_post_no_memory(client);
        return;
    }
    binding->adapter = adapter;
    binding->client = client;
    binding->client_id = client_id;
    binding->destroy.notify = handle_client_destroy;
    wl_client_add_destroy_listener(client, &binding->destroy);
    wl_list_insert(adapter->clients.prev, &binding->link);
    fprintf(stderr, "Hikaru: client %d connected%s%s\n", client_id, jail[0] != '\0' ? " from jail " : "", jail);
    if (hikaru_process_session_may_capture(adapter->processes, session)) {
        hikaru_state_grant_capture(adapter->core, client_id);
    }
}

static void handle_subsurface_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, subsurface_destroy);
    (void)data;
    remove_listener(&binding->subsurface_destroy);
    hikaru_state_surface_role(binding->adapter->core, binding->surface_id, HIKARU_SURFACE_SUBSURFACE, -1);
}

static bool bind_subsurface(struct hikaru_surface_binding *binding, struct wlr_subsurface *subsurface) {
    const int parent_id = hikaru_shell_surface_id(binding->adapter, subsurface->parent);
    if (parent_id < 0 || !hikaru_state_surface_role(binding->adapter->core, binding->surface_id,
            HIKARU_SURFACE_SUBSURFACE, parent_id)) {
        return false;
    }
    if (wl_list_empty(&binding->subsurface_destroy.link)) {
        binding->subsurface_destroy.notify = handle_subsurface_destroy;
        wl_signal_add(&subsurface->events.destroy, &binding->subsurface_destroy);
    }
    return true;
}

static void handle_new_subsurface(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *parent = wl_container_of(listener, parent, new_subsurface);
    struct wlr_subsurface *subsurface = data;
    struct hikaru_surface_binding *child = find_surface(parent->adapter, subsurface->surface);
    if (child != NULL && !bind_subsurface(child, subsurface)) {
        wl_client_post_implementation_error(wl_resource_get_client(subsurface->resource), "invalid surface ownership");
    }
}

static void handle_map(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, map);
    (void)data;
    struct wlr_subsurface *subsurface = wlr_subsurface_try_from_wlr_surface(binding->surface);
    if (subsurface != NULL && !bind_subsurface(binding, subsurface)) {
        return;
    }
    struct hikaru_change_set changes;
    if (hikaru_state_surface_map(binding->adapter->core, binding->surface_id, true, &changes)) {
        hikaru_shell_reconcile(binding->adapter, &changes);
        if (binding->view_id >= 0) {
            fprintf(stderr, "Hikaru: view %d mapped\n", binding->view_id);
        }
    }
}

static void handle_unmap(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, unmap);
    (void)data;
    struct hikaru_change_set changes;
    if (hikaru_state_surface_map(binding->adapter->core, binding->surface_id, false, &changes)) {
        hikaru_shell_reconcile(binding->adapter, &changes);
    }
}

static void configure_popup(struct hikaru_surface_binding *binding) {
    if (!xdg_is_popup(binding->xdg) || !binding->xdg->initialized) {
        return;
    }
    struct hikaru_surface_tree tree;
    struct hikaru_view_presentation presentation;
    if (!hikaru_state_surface_tree(binding->adapter->core, binding->surface_id, &tree) ||
        !hikaru_state_view_presentation(binding->adapter->core, tree.view_id, &presentation)) {
        return;
    }
    struct hikaru_box output;
    if (hikaru_state_output_geometry(binding->adapter->core, presentation.output_id, &output)) {
        const int inset = view_inset(binding->adapter->core, tree.view_id, &presentation.geometry);
        const int frame = binding->frame != NULL ? HIKARU_JAIL_FRAME_PX : 0;
        const struct wlr_box bounds = {
            .x = output.x + frame - (presentation.geometry.x + inset),
            .y = output.y + frame - (presentation.geometry.y + inset),
            .width = output.width - frame * 2, .height = output.height - frame * 2
        };
        wlr_xdg_popup_unconstrain_from_box(binding->xdg->popup, &bounds);
    }
}

static void handle_reposition(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, reposition);
    (void)data;
    configure_popup(binding);
}

static void handle_commit(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, commit);
    (void)data;
    struct hikaru_view_presentation presentation;
    struct hikaru_surface_tree tree;
    if (hikaru_state_surface_tree(binding->adapter->core, binding->surface_id, &tree) &&
        hikaru_state_view_presentation(binding->adapter->core, tree.view_id, &presentation) &&
        presentation.output_id >= 0) {
        const int output_index = hikaru_state_output_index_from_id(binding->adapter->core, presentation.output_id);
        if (output_index >= 0) {
            wlr_fractional_scale_v1_notify_scale(binding->surface,
                binding->adapter->core->outputs[output_index].scale);
        }
    }
    hikaru_shell_apply_content_type(binding);
    if (binding->xdg == NULL) {
        if (binding->view_id >= 0 && binding->surface->mapped) {
            struct hikaru_change_set changes;
            const int width = binding->surface->current.width;
            const int height = binding->surface->current.height;
            if (width > 0 && height > 0 &&
                hikaru_state_view_commit_content(binding->adapter->core, binding->view_id,
                    width, height, 0, 0, 0, 0, &changes)) {
                hikaru_shell_reconcile(binding->adapter, &changes);
            }
        }
        return;
    }
    if (binding->xdg->initial_commit) {
        if (binding->view_id >= 0) {
            if (wl_resource_get_version(binding->xdg->toplevel->resource) >= 5) {
                wlr_xdg_toplevel_set_wm_capabilities(binding->xdg->toplevel,
                    WLR_XDG_TOPLEVEL_WM_CAPABILITIES_MAXIMIZE |
                    WLR_XDG_TOPLEVEL_WM_CAPABILITIES_FULLSCREEN |
                    WLR_XDG_TOPLEVEL_WM_CAPABILITIES_MINIMIZE);
            }
            if (hikaru_state_view_presentation(binding->adapter->core, binding->view_id, &presentation)) {
                const int inset = view_inset(binding->adapter->core, binding->view_id, &presentation.geometry);
                wlr_xdg_toplevel_set_size(binding->xdg->toplevel,
                    presentation.geometry.width - inset * 2, presentation.geometry.height - inset * 2);
            }
        } else {
            configure_popup(binding);
            wlr_xdg_surface_schedule_configure(binding->xdg);
        }
    }
    if (binding->frame != NULL && binding->view_id < 0) {
        frame_menu(binding);
    }
    if (binding->view_id >= 0 && binding->surface->mapped && xdg_is_toplevel(binding->xdg)) {
        const struct wlr_box geometry = binding->xdg->geometry;
        apply_content_clip(binding);
        struct hikaru_change_set changes;
        const struct wlr_xdg_toplevel_state *current = &binding->xdg->toplevel->current;
        if (geometry.width > 0 && geometry.height > 0 &&
            hikaru_state_view_commit_content(binding->adapter->core, binding->view_id,
                geometry.width, geometry.height, current->min_width, current->min_height,
                current->max_width, current->max_height, &changes)) {
            hikaru_shell_reconcile(binding->adapter, &changes);
        }
    }
}

static void handle_new_surface(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, new_surface);
    struct wlr_surface *surface = data;
    struct wl_client *client = wl_resource_get_client(surface->resource);
    struct hikaru_client_binding *owner = NULL;
    struct hikaru_client_binding *candidate;
    wl_list_for_each(candidate, &adapter->clients, link) {
        if (candidate->client == client) {
            owner = candidate;
            break;
        }
    }
    struct hikaru_surface_binding *binding = calloc(1, sizeof(*binding));
    const int surface_id = owner != NULL && binding != NULL ?
        hikaru_state_create_surface(adapter->core, owner->client_id) : -1;
    if (surface_id < 0) {
        free(binding);
        wl_client_post_no_memory(client);
        return;
    }
    binding->adapter = adapter;
    binding->surface = surface;
    binding->surface_id = surface_id;
    binding->client_id = owner->client_id;
    binding->view_id = -1;
    wl_list_init(&binding->xdg_destroy.link);
    wl_list_init(&binding->subsurface_destroy.link);
    wl_list_init(&binding->tree_destroy.link);
    wl_list_init(&binding->request_maximize.link);
    wl_list_init(&binding->request_fullscreen.link);
    wl_list_init(&binding->request_minimize.link);
    wl_list_init(&binding->request_move.link);
    wl_list_init(&binding->request_resize.link);
    wl_list_init(&binding->set_title.link);
    wl_list_init(&binding->set_app_id.link);
    wl_list_init(&binding->set_parent.link);
    wl_list_init(&binding->reposition.link);
    binding->destroy.notify = handle_surface_destroy;
    binding->map.notify = handle_map;
    binding->unmap.notify = handle_unmap;
    binding->commit.notify = handle_commit;
    binding->new_subsurface.notify = handle_new_subsurface;
    wl_signal_add(&surface->events.destroy, &binding->destroy);
    wl_signal_add(&surface->events.map, &binding->map);
    wl_signal_add(&surface->events.unmap, &binding->unmap);
    wl_signal_add(&surface->events.commit, &binding->commit);
    wl_signal_add(&surface->events.new_subsurface, &binding->new_subsurface);
    wl_list_insert(adapter->surfaces.prev, &binding->link);
}

/* A window that asks for the whole output takes the focus along. One that may
 * not have the focus stays as it is and is marked; the protocol wants a
 * configure all the same. */
static bool may_cover_output(struct hikaru_surface_binding *binding) {
    struct hikaru_change_set changes;
    if (hikaru_state_view_may_take_focus(binding->adapter->core, binding->view_id)) {
        const struct hikaru_action action = { .type = HIKARU_ACTION_FOCUS_VIEW, .target_id = binding->view_id };
        hikaru_state_apply_action(binding->adapter->core, &action, &changes);
        return true;
    }
    if (hikaru_state_view_set_urgent(binding->adapter->core, binding->view_id, true, &changes)) {
        hikaru_shell_reconcile(binding->adapter, &changes);
    }
    if (binding->xdg->initialized) {
        wlr_xdg_surface_schedule_configure(binding->xdg);
    }
    return false;
}

static void handle_maximize(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, request_maximize);
    (void)data;
    struct hikaru_change_set changes;
    const bool maximized = xdg_is_toplevel(binding->xdg) &&
        binding->xdg->toplevel->requested.maximized;
    if (maximized && !may_cover_output(binding)) {
        return;
    }
    hikaru_state_view_arrangement(binding->adapter->core, binding->view_id,
        maximized ? HIKARU_ARRANGE_MAXIMIZED : HIKARU_ARRANGE_TILED, &changes);
    reconcile_all(binding->adapter);
}

static void handle_fullscreen(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, request_fullscreen);
    (void)data;
    struct hikaru_change_set changes;
    const bool fullscreen = xdg_is_toplevel(binding->xdg) &&
        binding->xdg->toplevel->requested.fullscreen;
    if (fullscreen && !may_cover_output(binding)) {
        return;
    }
    if (fullscreen && binding->xdg->toplevel->requested.fullscreen_output != NULL) {
        struct hikaru_output_binding *output = hikaru_output_binding_from_wlr(
            binding->adapter->outputs, binding->xdg->toplevel->requested.fullscreen_output);
        if (output != NULL) {
            const struct hikaru_action action = {
                .type = HIKARU_ACTION_MOVE_OUTPUT, .target_id = output->output_id
            };
            hikaru_state_apply_action(binding->adapter->core, &action, &changes);
        }
    }
    hikaru_state_view_arrangement(binding->adapter->core, binding->view_id,
        fullscreen ? HIKARU_ARRANGE_FULLSCREEN : HIKARU_ARRANGE_TILED, &changes);
    reconcile_all(binding->adapter);
}

static void handle_minimize(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, request_minimize);
    (void)data;
    struct hikaru_change_set changes;
    if (hikaru_state_view_minimize(binding->adapter->core, binding->view_id, true, &changes)) {
        hikaru_shell_reconcile(binding->adapter, &changes);
    }
}

static bool interactive_serial_ok(struct hikaru_shell_adapter *adapter, uint32_t serial) {
    if (adapter->seat != NULL && wlr_seat_validate_pointer_grab_serial(adapter->seat,
            adapter->seat->pointer_state.focused_surface, serial)) {
        return true;
    }
    /* wlroots 0.20 clears seat button state when pointer focus changes, which
     * drops the serial before xdg_toplevel.move arrives. The press we delivered
     * is still the one the client named. */
    return adapter->pointer_pressed && serial != 0 && serial == adapter->pointer_press_serial;
}

static void handle_move(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, request_move);
    struct wlr_xdg_toplevel_move_event *event = data;
    if (!interactive_serial_ok(binding->adapter, event->serial)) {
        return;
    }
    struct hikaru_action action = { .type = HIKARU_ACTION_FOCUS_VIEW, .target_id = binding->view_id };
    struct hikaru_change_set changes;
    hikaru_state_apply_action(binding->adapter->core, &action, &changes);
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_MOVE };
    hikaru_state_apply_action(binding->adapter->core, &action, &changes);
    reconcile_all(binding->adapter);
}

static void handle_resize(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, request_resize);
    struct wlr_xdg_toplevel_resize_event *event = data;
    if (!interactive_serial_ok(binding->adapter, event->serial)) {
        return;
    }
    struct hikaru_action action = { .type = HIKARU_ACTION_FOCUS_VIEW, .target_id = binding->view_id };
    struct hikaru_change_set changes;
    hikaru_state_apply_action(binding->adapter->core, &action, &changes);
    action = (struct hikaru_action){
        .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_RESIZE, .edges = event->edges
    };
    hikaru_state_apply_action(binding->adapter->core, &action, &changes);
    reconcile_all(binding->adapter);
}

static void handle_title(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, set_title);
    (void)data;
    if (xdg_is_toplevel(binding->xdg)) {
        struct hikaru_change_set changes;
        if (hikaru_state_view_title(binding->adapter->core, binding->view_id,
                binding->xdg->toplevel->title, &changes) && changes.flags != 0) {
            hikaru_shell_reconcile(binding->adapter, &changes);
        }
    }
}

static void handle_app_id(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, set_app_id);
    (void)data;
    if (!xdg_is_toplevel(binding->xdg)) {
        return;
    }
    struct hikaru_change_set changes;
    if (hikaru_state_view_app_id(binding->adapter->core, binding->view_id,
            binding->xdg->toplevel->app_id, &changes) && changes.flags != 0) {
        hikaru_shell_reconcile(binding->adapter, &changes);
    }
}

static void handle_parent(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, set_parent);
    (void)data;
    struct wlr_xdg_toplevel *parent = binding->xdg->toplevel->parent;
    struct hikaru_surface_binding *parent_binding = parent != NULL ?
        find_surface(binding->adapter, parent->base->surface) : NULL;
    if (!hikaru_state_parent_view(binding->adapter->core, binding->view_id,
            parent_binding != NULL ? parent_binding->view_id : -1)) {
        wl_client_post_implementation_error(wl_resource_get_client(binding->surface->resource), "invalid transient ownership");
    }
    reconcile_all(binding->adapter);
}

static void handle_xdg_role(struct hikaru_shell_adapter *adapter, struct wlr_xdg_surface *xdg) {
    struct hikaru_surface_binding *binding = find_surface(adapter, xdg->surface);
    if (binding == NULL) {
        wl_client_post_no_memory(xdg->client->client);
        return;
    }
    struct wlr_scene_tree *parent = adapter->outputs->content;
    int parent_id = -1;
    enum hikaru_surface_role role;
    if (xdg->role == WLR_XDG_SURFACE_ROLE_TOPLEVEL) {
        role = HIKARU_SURFACE_TOPLEVEL;
    } else if (xdg->role == WLR_XDG_SURFACE_ROLE_POPUP) {
        /* A layer-shell popup has no parent until zwlr_layer_surface_v1
         * get_popup gives it one; wlroots rejects its commit before that.
         * Destroying it here would leave that request a dead popup. */
        if (xdg->popup->parent == NULL) {
            return;
        }
        if (hikaru_shell_is_layer_surface(adapter, xdg->popup->parent)) {
            hikaru_shell_layer_popup(adapter, xdg->popup);
            return;
        }
        struct hikaru_surface_binding *parent_binding = find_surface(adapter, xdg->popup->parent);
        if (parent_binding == NULL || parent_binding->content == NULL) {
            wlr_xdg_popup_destroy(xdg->popup);
            return;
        }
        parent_id = parent_binding->surface_id;
        parent = parent_binding->content;
        role = HIKARU_SURFACE_POPUP;
    } else {
        return;
    }
    if (!hikaru_state_surface_role(adapter->core, binding->surface_id, role, parent_id)) {
        wl_client_post_implementation_error(xdg->client->client, "invalid xdg surface ownership");
        return;
    }
    binding->xdg = xdg;
    binding->xdg_destroy.notify = handle_xdg_destroy;
    /* Role objects are destroyed before the xdg_surface destroy signal, and
     * wlroots 0.20 asserts that role listeners are gone at that point. */
    if (xdg_is_toplevel(xdg)) {
        wl_signal_add(&xdg->toplevel->events.destroy, &binding->xdg_destroy);
    } else if (xdg_is_popup(xdg)) {
        wl_signal_add(&xdg->popup->events.destroy, &binding->xdg_destroy);
    }
    binding->tree = wlr_scene_tree_create(parent);
    if (binding->tree == NULL) {
        remove_listener(&binding->xdg_destroy);
        binding->xdg = NULL;
        wl_client_post_no_memory(xdg->client->client);
        return;
    }
    binding->tree_destroy.notify = handle_tree_destroy;
    wl_signal_add(&binding->tree->node.events.destroy, &binding->tree_destroy);
    binding->content = wlr_scene_xdg_surface_create(binding->tree, xdg);
    if (binding->content == NULL) {
        wlr_scene_node_destroy(&binding->tree->node);
        remove_listener(&binding->xdg_destroy);
        binding->xdg = NULL;
        wl_client_post_no_memory(xdg->client->client);
        return;
    }
    const bool jailed = hikaru_state_client_jail(adapter->core, binding->client_id) != NULL;
    if (role == HIKARU_SURFACE_TOPLEVEL || jailed) {
        /* wlr_scene_xdg_surface_create (wlroots 0.20 types/scene/xdg_shell.c)
         * makes the window's subsurface tree its first and, until a popup
         * opens, only child; popups are added after it. Clipping that child
         * cuts the window and leaves its menus whole. */
        if (wl_list_length(&binding->content->children) == 1) {
            struct wlr_scene_node *first = wl_container_of(binding->content->children.next, first, link);
            if (first->type == WLR_SCENE_NODE_TREE) {
                binding->surface_tree = wlr_scene_tree_from_node(first);
            }
        }
    }
    if (jailed) {
        /* A window's frame is below its content; a menu's moves with it. */
        const float color[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        binding->frame = wlr_scene_rect_create(role == HIKARU_SURFACE_TOPLEVEL ? binding->tree : binding->content,
            1, 1, color);
        if (binding->frame == NULL) {
            wlr_scene_node_destroy(&binding->tree->node);
            remove_listener(&binding->xdg_destroy);
            binding->xdg = NULL;
            wl_client_post_no_memory(xdg->client->client);
            return;
        }
        wlr_scene_node_lower_to_bottom(&binding->frame->node);
        wlr_scene_node_set_enabled(&binding->frame->node, false);
    }
    if (role == HIKARU_SURFACE_TOPLEVEL) {
        struct hikaru_change_set changes;
        binding->view_id = hikaru_state_manage_view(adapter->core, binding->surface_id, &changes);
        if (binding->view_id < 0) {
            wlr_scene_node_destroy(&binding->tree->node);
            remove_listener(&binding->xdg_destroy);
            binding->xdg = NULL;
            wl_client_post_no_memory(xdg->client->client);
            return;
        }
        binding->request_maximize.notify = handle_maximize;
        binding->request_fullscreen.notify = handle_fullscreen;
        binding->request_minimize.notify = handle_minimize;
        binding->request_move.notify = handle_move;
        binding->request_resize.notify = handle_resize;
        binding->set_title.notify = handle_title;
        binding->set_app_id.notify = handle_app_id;
        binding->set_parent.notify = handle_parent;
        wl_signal_add(&xdg->toplevel->events.request_maximize, &binding->request_maximize);
        wl_signal_add(&xdg->toplevel->events.request_fullscreen, &binding->request_fullscreen);
        wl_signal_add(&xdg->toplevel->events.request_minimize, &binding->request_minimize);
        wl_signal_add(&xdg->toplevel->events.request_move, &binding->request_move);
        wl_signal_add(&xdg->toplevel->events.request_resize, &binding->request_resize);
        wl_signal_add(&xdg->toplevel->events.set_title, &binding->set_title);
        wl_signal_add(&xdg->toplevel->events.set_app_id, &binding->set_app_id);
        wl_signal_add(&xdg->toplevel->events.set_parent, &binding->set_parent);
        handle_title(&binding->set_title, NULL);
        handle_app_id(&binding->set_app_id, NULL);
        handle_parent(&binding->set_parent, NULL);
        {
            const float color[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            binding->border = wlr_scene_rect_create(binding->tree, 1, 1, color);
            if (binding->border != NULL) {
                wlr_scene_node_lower_to_bottom(&binding->border->node);
                wlr_scene_node_set_enabled(&binding->border->node, false);
            }
        }
        hikaru_shell_publish_content_type(binding);
        hikaru_shell_reconcile(adapter, &changes);
    } else {
        binding->reposition.notify = handle_reposition;
        wl_signal_add(&xdg->popup->events.reposition, &binding->reposition);
        configure_popup(binding);
    }
}

static void handle_new_xdg(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, new_xdg);
    struct wlr_xdg_toplevel *toplevel = data;
    if (toplevel == NULL || toplevel->base == NULL) {
        return;
    }
    handle_xdg_role(adapter, toplevel->base);
}

static void handle_new_xdg_popup(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, new_xdg_popup);
    struct wlr_xdg_popup *popup = data;
    if (popup == NULL || popup->base == NULL) {
        return;
    }
    handle_xdg_role(adapter, popup->base);
}

static void handle_outputs_changed(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, outputs_changed);
    (void)data;
    hikaru_shell_layers_arrange(adapter);
    reconcile_all(adapter);
}

pid_t hikaru_shell_client_session(struct wl_client *client) {
    pid_t pid = 0;
    wl_client_get_credentials(client, &pid, NULL, NULL);
    /* 0 is a process that this system cannot name, as in another container. */
    return pid > 0 ? getsid(pid) : -1;
}

void hikaru_shell_log_capture(struct hikaru_shell_adapter *adapter, struct wl_client *client, bool copied) {
    struct hikaru_client_binding *binding;
    wl_list_for_each(binding, &adapter->clients, link) {
        bool *logged = copied ? &binding->capture_logged : &binding->refusal_logged;
        if (binding->client != client || *logged) {
            continue;
        }
        *logged = true;
        pid_t pid = 0;
        wl_client_get_credentials(client, &pid, NULL, NULL);
        fprintf(stderr, copied ? "Hikaru: client %d (process %ld) copied the screen\n" :
            "Hikaru: client %d (process %ld) may not copy the screen; see capture in hikaru.conf\n",
            binding->client_id, (long)pid);
    }
}

const char *hikaru_shell_client_jail(struct hikaru_shell_adapter *adapter, struct wl_client *client) {
    return hikaru_state_client_jail(adapter->core, hikaru_shell_client_id(adapter, client));
}

int hikaru_shell_client_id(struct hikaru_shell_adapter *adapter, struct wl_client *wl_client) {
    if (wl_client == NULL) {
        return -1;
    }
    struct hikaru_client_binding *client;
    wl_list_for_each(client, &adapter->clients, link) {
        if (client->client == wl_client) {
            return client->client_id;
        }
    }
    return -1;
}

static int client_id_for_seat_client(struct hikaru_shell_adapter *adapter, struct wlr_seat_client *seat_client) {
    return seat_client != NULL ? hikaru_shell_client_id(adapter, seat_client->client) : -1;
}

static bool seat_serial_issued(struct wlr_seat *seat, uint32_t serial) {
    struct wlr_seat_client *seat_client;
    wl_list_for_each(seat_client, &seat->clients, link) {
        if (wlr_seat_client_validate_event_serial(seat_client, serial)) {
            return true;
        }
    }
    return false;
}

static bool seat_serial_issued_to_client(struct wlr_seat *seat, struct wl_client *client, uint32_t serial) {
    if (client == NULL) {
        return false;
    }
    struct wlr_seat_client *seat_client;
    wl_list_for_each(seat_client, &seat->clients, link) {
        if (seat_client->client == client && wlr_seat_client_validate_event_serial(seat_client, serial)) {
            return true;
        }
    }
    return false;
}

static bool authorize_selection(struct hikaru_shell_adapter *adapter, uint32_t serial,
        int *client_id, bool *native) {
    if (adapter->core->lock != HIKARU_LOCK_NORMAL) {
        return false;
    }
    struct wlr_seat_client *focused = adapter->seat->keyboard_state.focused_client;
    if (focused != NULL && wlr_seat_client_validate_event_serial(focused, serial)) {
        *client_id = client_id_for_seat_client(adapter, focused);
        *native = true;
        return *client_id >= 0;
    }
    /* wlroots 0.20 XWM calls wlr_seat_request_set_selection with a NULL seat
     * client and wl_display_next_serial(), or with a serial issued to the
     * XWayland wl_client while a native window is focused. Unfocused native
     * clients still fail: their serial was issued, but not to XWayland. */
    struct wl_client *xclient = hikaru_xwayland_wl_client(adapter->xwayland);
    const bool xwayland_serial = seat_serial_issued_to_client(adapter->seat, xclient, serial);
    const bool issued = seat_serial_issued(adapter->seat, serial);
    if (xclient != NULL && (xwayland_serial || !issued)) {
        *client_id = hikaru_shell_client_id(adapter, xclient);
        *native = false;
        return *client_id >= 0;
    }
    return false;
}

static void record_xwayland_primary_owner(struct hikaru_shell_adapter *adapter) {
    struct wl_client *xclient = hikaru_xwayland_wl_client(adapter->xwayland);
    const int client_id = hikaru_shell_client_id(adapter, xclient);
    if (client_id < 0) {
        return;
    }
    struct hikaru_change_set changes;
    hikaru_state_bridge_primary_selection(adapter->core, client_id, true, &changes);
}

static void handle_request_selection(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, request_selection);
    const struct wlr_seat_request_set_selection_event *event = data;
    if (adapter->applying_selection ||
        (event->source != NULL && event->source == adapter->seat->selection_source)) {
        return;
    }
    int client_id;
    bool native;
    if (!authorize_selection(adapter, event->serial, &client_id, &native)) {
        return;
    }
    struct hikaru_change_set changes;
    const bool ok = native ?
        hikaru_state_request_selection(adapter->core, client_id, event->source != NULL, &changes) :
        hikaru_state_bridge_selection(adapter->core, client_id, event->source != NULL, &changes);
    if (!ok || !(changes.flags & HIKARU_CHANGE_SELECTION)) {
        return;
    }
    adapter->applying_selection = true;
    wlr_seat_set_selection(adapter->seat, event->source, event->serial);
    adapter->applying_selection = false;
}

static void handle_selection_changed(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, selection_changed);
    (void)data;
    if (!adapter->applying_selection && adapter->seat->selection_source == NULL) {
        hikaru_state_clear_selection(adapter->core);
    }
}

static void handle_request_primary(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, request_primary);
    const struct wlr_seat_request_set_primary_selection_event *event = data;
    if (adapter->applying_primary ||
        (event->source != NULL && event->source == adapter->seat->primary_selection_source)) {
        return;
    }
    int client_id;
    bool native;
    if (!authorize_selection(adapter, event->serial, &client_id, &native)) {
        return;
    }
    struct hikaru_change_set changes;
    const bool ok = native ?
        hikaru_state_request_primary_selection(adapter->core, client_id, event->source != NULL, &changes) :
        hikaru_state_bridge_primary_selection(adapter->core, client_id, event->source != NULL, &changes);
    if (!ok || !(changes.flags & HIKARU_CHANGE_PRIMARY)) {
        return;
    }
    adapter->applying_primary = true;
    wlr_seat_set_primary_selection(adapter->seat, event->source, event->serial);
    adapter->applying_primary = false;
}

static void handle_primary_changed(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, primary_changed);
    (void)data;
    if (adapter->applying_primary) {
        return;
    }
    if (adapter->seat->primary_selection_source == NULL) {
        hikaru_state_clear_primary_selection(adapter->core);
        return;
    }
    /* wlroots 0.20 XWM calls wlr_seat_set_primary_selection directly for
     * X11→Wayland primary, bypassing request_set_primary_selection. */
    record_xwayland_primary_owner(adapter);
}

static void handle_request_drag(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, request_drag);
    const struct wlr_seat_request_start_drag_event *event = data;
    if (event == NULL || event->drag == NULL) {
        return;
    }
    if (adapter->core->lock != HIKARU_LOCK_NORMAL) {
        if (event->drag->source != NULL) {
            wlr_data_source_destroy(event->drag->source);
        }
        return;
    }
    struct wlr_touch_point *point = NULL;
    adapter->starting_drag = true;
    if (wlr_seat_validate_pointer_grab_serial(adapter->seat, event->origin, event->serial)) {
        wlr_seat_start_pointer_drag(adapter->seat, event->drag, event->serial);
    } else if (wlr_seat_validate_touch_grab_serial(adapter->seat, event->origin, event->serial, &point)) {
        wlr_seat_start_touch_drag(adapter->seat, event->drag, event->serial, point);
    } else if (event->drag->source != NULL) {
        wlr_data_source_destroy(event->drag->source);
    }
    adapter->starting_drag = false;
}

static void handle_drag_icon_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, drag_icon_destroy);
    (void)data;
    remove_listener(&adapter->drag_icon_destroy);
    adapter->drag_icon = NULL;
}

/* wlroots draws the picture where its node is and takes no input on it.
 * Moving it with the pointer, above the windows, is up to the compositor.
 * The input adapter asks for it on motion and after every reconciliation. */
void hikaru_shell_place_drag_icon(struct hikaru_shell_adapter *adapter) {
    if (adapter->drag_icon != NULL) {
        wlr_scene_node_set_position(&adapter->drag_icon->node,
            (int)adapter->core->input.pointer_x, (int)adapter->core->input.pointer_y);
        wlr_scene_node_raise_to_top(&adapter->drag_icon->node);
    }
}

static void handle_start_drag(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, start_drag);
    struct wlr_drag *drag = data;
    /* The picture has no frame, may have any size, and is over everything. */
    if (drag == NULL || drag->icon == NULL ||
        hikaru_shell_client_jail(adapter, drag->seat_client->client) != NULL) {
        return;
    }
    adapter->drag_icon = wlr_scene_drag_icon_create(adapter->outputs->content, drag->icon);
    if (adapter->drag_icon != NULL) {
        wl_signal_add(&adapter->drag_icon->node.events.destroy, &adapter->drag_icon_destroy);
        hikaru_shell_place_drag_icon(adapter);
    }
}

struct hikaru_decoration {
    struct wlr_xdg_toplevel_decoration_v1 *decoration;
    struct wl_listener request_mode;
    struct wl_listener destroy;
    struct wl_listener surface_commit;
};

static void apply_decoration_mode(struct hikaru_decoration *watch) {
    struct wlr_xdg_toplevel *toplevel = watch->decoration != NULL ? watch->decoration->toplevel : NULL;
    if (toplevel == NULL || toplevel->base == NULL || !toplevel->base->initialized) {
        return;
    }
    wlr_xdg_toplevel_decoration_v1_set_mode(watch->decoration,
        WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    remove_listener(&watch->surface_commit);
}

static void handle_decoration_mode(struct wl_listener *listener, void *data) {
    struct hikaru_decoration *watch = wl_container_of(listener, watch, request_mode);
    (void)data;
    apply_decoration_mode(watch);
}

static void handle_decoration_commit(struct wl_listener *listener, void *data) {
    struct hikaru_decoration *watch = wl_container_of(listener, watch, surface_commit);
    (void)data;
    apply_decoration_mode(watch);
}

static void handle_decoration_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_decoration *watch = wl_container_of(listener, watch, destroy);
    (void)data;
    remove_listener(&watch->request_mode);
    remove_listener(&watch->destroy);
    remove_listener(&watch->surface_commit);
    free(watch);
}

static void handle_new_decoration(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, new_decoration);
    struct wlr_xdg_toplevel_decoration_v1 *decoration = data;
    struct hikaru_decoration *watch = calloc(1, sizeof(*watch));
    (void)adapter;
    if (watch == NULL) {
        return;
    }
    watch->decoration = decoration;
    wl_list_init(&watch->request_mode.link);
    wl_list_init(&watch->destroy.link);
    wl_list_init(&watch->surface_commit.link);
    watch->request_mode.notify = handle_decoration_mode;
    watch->destroy.notify = handle_decoration_destroy;
    watch->surface_commit.notify = handle_decoration_commit;
    wl_signal_add(&decoration->events.request_mode, &watch->request_mode);
    wl_signal_add(&decoration->events.destroy, &watch->destroy);
    if (decoration->toplevel != NULL && decoration->toplevel->base != NULL &&
        decoration->toplevel->base->surface != NULL && !decoration->toplevel->base->initialized) {
        wl_signal_add(&decoration->toplevel->base->surface->events.commit, &watch->surface_commit);
    }
    apply_decoration_mode(watch);
}

static void handle_request_activate(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, request_activate);
    const struct wlr_xdg_activation_v1_request_activate_event *event = data;
    if (event == NULL || event->surface == NULL || event->token == NULL ||
        adapter->core->lock != HIKARU_LOCK_NORMAL) {
        return;
    }
    if (event->token->seat != NULL && event->token->seat != adapter->seat) {
        return;
    }
    struct hikaru_surface_binding *binding = find_surface(adapter, event->surface);
    if (binding == NULL || binding->view_id < 0) {
        return;
    }
    struct hikaru_change_set changes;
    /* A token with no seat passed wlroots commit checks but was not tied to
     * this seat's input. Mark the view and leave the keyboard alone. So for a
     * window from a jail: any input that its program ever had gives a token. */
    if (event->token->seat == NULL || !hikaru_state_view_may_take_focus(adapter->core, binding->view_id)) {
        if (hikaru_state_view_set_urgent(adapter->core, binding->view_id, true, &changes)) {
            hikaru_shell_reconcile(adapter, &changes);
        }
        return;
    }
    struct hikaru_action action = { .type = HIKARU_ACTION_FOCUS_VIEW, .target_id = binding->view_id };
    if (hikaru_state_apply_action(adapter->core, &action, &changes)) {
        hikaru_shell_reconcile(adapter, &changes);
    } else if (hikaru_state_view_set_urgent(adapter->core, binding->view_id, true, &changes)) {
        hikaru_shell_reconcile(adapter, &changes);
    }
}

const char *hikaru_shell_launch_token(struct hikaru_shell_adapter *adapter) {
    if (adapter == NULL || adapter->activation == NULL || adapter->seat == NULL ||
        adapter->core->lock != HIKARU_LOCK_NORMAL) {
        return NULL;
    }
    struct wlr_xdg_activation_token_v1 *token = wlr_xdg_activation_token_v1_create(adapter->activation);
    if (token == NULL) {
        return NULL;
    }
    /* handle_request_activate focuses only for tokens on this seat. */
    token->seat = adapter->seat;
    return wlr_xdg_activation_token_v1_get_name(token);
}

/* The adapter is not const. hikaru_shell_surface_id takes the same mutable
 * pointer it uses to walk the binding list. A const argument is a discarded
 * qualifier, and this build treats that warning as an error. The check
 * itself only reads the view's arrangement. */
static bool surface_is_fullscreen(struct hikaru_shell_adapter *adapter, struct wlr_surface *surface) {
    struct hikaru_surface_tree tree;
    const int surface_id = hikaru_shell_surface_id(adapter, surface);
    if (surface_id < 0 || !hikaru_state_surface_tree(adapter->core, surface_id, &tree)) {
        return false;
    }
    const int index = hikaru_state_view_index_from_id(adapter->core, tree.view_id);
    return index >= 0 && adapter->core->views[index].arrangement == HIKARU_ARRANGE_FULLSCREEN;
}

static void sync_shortcut_inhibitors(struct hikaru_shell_adapter *adapter) {
    struct wlr_keyboard_shortcuts_inhibitor_v1 *inhibitor;
    if (adapter == NULL || adapter->shortcuts == NULL) {
        return;
    }
    wl_list_for_each(inhibitor, &adapter->shortcuts->inhibitors, link) {
        const bool want = hikaru_shortcut_inhibit_allowed(adapter->core,
            surface_is_fullscreen(adapter, inhibitor->surface));
        if (want && !inhibitor->active) {
            wlr_keyboard_shortcuts_inhibitor_v1_activate(inhibitor);
        } else if (!want && inhibitor->active) {
            wlr_keyboard_shortcuts_inhibitor_v1_deactivate(inhibitor);
        }
    }
}

static void handle_new_inhibitor(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, new_inhibitor);
    (void)data;
    sync_shortcut_inhibitors(adapter);
}

static void handle_idle_inhibitor_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_idle_inhibitor *watch = wl_container_of(listener, watch, destroy);
    (void)data;
    struct hikaru_shell_adapter *adapter = watch->adapter;
    struct wlr_idle_inhibitor_v1 *dying = watch->inhibitor;
    remove_listener(&watch->map);
    remove_listener(&watch->unmap);
    remove_listener(&watch->destroy);
    free(watch);
    hikaru_shell_refresh_idle_except(adapter, dying);
}

static void handle_idle_inhibitor_map(struct wl_listener *listener, void *data) {
    struct hikaru_idle_inhibitor *watch = wl_container_of(listener, watch, map);
    (void)data;
    hikaru_shell_refresh_idle(watch->adapter);
}

static void handle_new_idle_inhibitor(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, new_idle_inhibitor);
    struct wlr_idle_inhibitor_v1 *inhibitor = data;
    struct hikaru_idle_inhibitor *watch = calloc(1, sizeof(*watch));
    if (watch == NULL || inhibitor == NULL || inhibitor->surface == NULL) {
        free(watch);
        return;
    }
    watch->adapter = adapter;
    watch->inhibitor = inhibitor;
    watch->destroy.notify = handle_idle_inhibitor_destroy;
    watch->map.notify = handle_idle_inhibitor_map;
    watch->unmap.notify = handle_idle_inhibitor_map;
    wl_list_init(&watch->destroy.link);
    wl_list_init(&watch->map.link);
    wl_list_init(&watch->unmap.link);
    wl_signal_add(&inhibitor->events.destroy, &watch->destroy);
    wl_signal_add(&inhibitor->surface->events.map, &watch->map);
    wl_signal_add(&inhibitor->surface->events.unmap, &watch->unmap);
    hikaru_shell_refresh_idle(adapter);
}

struct hikaru_text_input_watch {
    struct hikaru_shell_adapter *adapter;
    struct wlr_text_input_v3 *text_input;
    struct wl_listener enable;
    struct wl_listener commit;
    struct wl_listener disable;
    struct wl_listener destroy;
};

struct hikaru_im_popup {
    struct hikaru_shell_adapter *adapter;
    struct wlr_input_popup_surface_v2 *popup;
    struct wlr_scene_tree *tree;
    struct wl_listener map;
    struct wl_listener commit;
    struct wl_listener destroy;
};

static struct wlr_text_input_v3 *hikaru_enabled_text_input(struct hikaru_shell_adapter *adapter) {
    if (adapter->text_input == NULL || adapter->seat == NULL) {
        return NULL;
    }
    struct wlr_surface *focused = adapter->seat->keyboard_state.focused_surface;
    if (focused == NULL) {
        return NULL;
    }
    struct wlr_text_input_v3 *text_input;
    wl_list_for_each(text_input, &adapter->text_input->text_inputs, link) {
        if (text_input->current_enabled && text_input->focused_surface == focused) {
            return text_input;
        }
    }
    return NULL;
}

static void hikaru_position_im_popups(struct hikaru_shell_adapter *adapter) {
    struct wlr_text_input_v3 *text_input = hikaru_enabled_text_input(adapter);
    if (adapter->input_method == NULL) {
        return;
    }
    const bool show = adapter->core->lock == HIKARU_LOCK_NORMAL;
    int origin_x = 0;
    int origin_y = 0;
    struct wlr_box cursor = {0};
    if (show && text_input != NULL && text_input->focused_surface != NULL) {
        struct hikaru_surface_binding *binding = find_surface(adapter, text_input->focused_surface);
        if (binding != NULL && binding->tree != NULL) {
            wlr_scene_node_coords(&binding->tree->node, &origin_x, &origin_y);
            struct hikaru_view_presentation presentation;
            if (binding->view_id >= 0 &&
                hikaru_state_view_presentation(adapter->core, binding->view_id, &presentation) &&
                presentation.visible) {
                const int inset = view_inset(adapter->core, binding->view_id, &presentation.geometry);
                origin_x += inset;
                origin_y += inset;
            }
        }
        if (text_input->current.features & WLR_TEXT_INPUT_V3_FEATURE_CURSOR_RECTANGLE) {
            cursor = text_input->current.cursor_rectangle;
        }
    }
    struct wlr_input_popup_surface_v2 *popup;
    wl_list_for_each(popup, &adapter->input_method->popup_surfaces, link) {
        struct hikaru_im_popup *watch = popup->data;
        if (watch == NULL || watch->tree == NULL) {
            continue;
        }
        const bool mapped = popup->surface != NULL && popup->surface->mapped;
        wlr_scene_node_set_enabled(&watch->tree->node, show && mapped);
        if (!show) {
            continue;
        }
        wlr_scene_node_set_position(&watch->tree->node, origin_x + cursor.x, origin_y + cursor.y + cursor.height);
        wlr_input_popup_surface_v2_send_text_input_rectangle(popup, &cursor);
    }
}

static void hikaru_shell_sync_input_method(struct hikaru_shell_adapter *adapter) {
    if (adapter->input_method == NULL) {
        return;
    }
    struct wlr_text_input_v3 *text_input = hikaru_enabled_text_input(adapter);
    if (text_input == NULL || adapter->core->lock != HIKARU_LOCK_NORMAL) {
        wlr_input_method_v2_send_deactivate(adapter->input_method);
        wlr_input_method_v2_send_done(adapter->input_method);
        hikaru_position_im_popups(adapter);
        return;
    }
    wlr_input_method_v2_send_activate(adapter->input_method);
    if (text_input->current.features & WLR_TEXT_INPUT_V3_FEATURE_SURROUNDING_TEXT) {
        wlr_input_method_v2_send_surrounding_text(adapter->input_method,
            text_input->current.surrounding.text != NULL ? text_input->current.surrounding.text : "",
            text_input->current.surrounding.cursor, text_input->current.surrounding.anchor);
    }
    if (text_input->current.features & WLR_TEXT_INPUT_V3_FEATURE_CONTENT_TYPE) {
        wlr_input_method_v2_send_content_type(adapter->input_method,
            text_input->current.content_type.hint, text_input->current.content_type.purpose);
    }
    wlr_input_method_v2_send_text_change_cause(adapter->input_method, text_input->current.text_change_cause);
    wlr_input_method_v2_send_done(adapter->input_method);
    hikaru_position_im_popups(adapter);
}

static void hikaru_text_input_changed(struct hikaru_text_input_watch *watch) {
    hikaru_shell_sync_input_method(watch->adapter);
}

static void handle_text_input_enable(struct wl_listener *listener, void *data) {
    struct hikaru_text_input_watch *watch = wl_container_of(listener, watch, enable);
    (void)data;
    hikaru_text_input_changed(watch);
}

static void handle_text_input_commit(struct wl_listener *listener, void *data) {
    struct hikaru_text_input_watch *watch = wl_container_of(listener, watch, commit);
    (void)data;
    hikaru_text_input_changed(watch);
}

static void handle_text_input_disable(struct wl_listener *listener, void *data) {
    struct hikaru_text_input_watch *watch = wl_container_of(listener, watch, disable);
    (void)data;
    hikaru_text_input_changed(watch);
}

static void handle_text_input_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_text_input_watch *watch = wl_container_of(listener, watch, destroy);
    (void)data;
    remove_listener(&watch->enable);
    remove_listener(&watch->commit);
    remove_listener(&watch->disable);
    remove_listener(&watch->destroy);
    free(watch);
}

static void handle_new_text_input(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, new_text_input);
    struct wlr_text_input_v3 *text_input = data;
    struct hikaru_text_input_watch *watch = calloc(1, sizeof(*watch));
    hikaru_shell_focus_text_inputs(adapter, adapter->seat != NULL ?
        adapter->seat->keyboard_state.focused_surface : NULL);
    if (watch == NULL || text_input == NULL) {
        free(watch);
        return;
    }
    watch->adapter = adapter;
    watch->text_input = text_input;
    watch->enable.notify = handle_text_input_enable;
    watch->commit.notify = handle_text_input_commit;
    watch->disable.notify = handle_text_input_disable;
    watch->destroy.notify = handle_text_input_destroy;
    wl_list_init(&watch->enable.link);
    wl_list_init(&watch->commit.link);
    wl_list_init(&watch->disable.link);
    wl_list_init(&watch->destroy.link);
    wl_signal_add(&text_input->events.enable, &watch->enable);
    wl_signal_add(&text_input->events.commit, &watch->commit);
    wl_signal_add(&text_input->events.disable, &watch->disable);
    wl_signal_add(&text_input->events.destroy, &watch->destroy);
}

static void handle_im_commit(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, input_method_commit);
    (void)data;
    struct wlr_text_input_v3 *text_input = hikaru_enabled_text_input(adapter);
    if (text_input == NULL || adapter->input_method == NULL || adapter->core->lock != HIKARU_LOCK_NORMAL) {
        return;
    }
    const struct wlr_input_method_v2_state *current = &adapter->input_method->current;
    if (current->preedit.text != NULL) {
        wlr_text_input_v3_send_preedit_string(text_input, current->preedit.text,
            current->preedit.cursor_begin, current->preedit.cursor_end);
    }
    if (current->commit_text != NULL) {
        wlr_text_input_v3_send_commit_string(text_input, current->commit_text);
    }
    if (current->delete.before_length != 0 || current->delete.after_length != 0) {
        wlr_text_input_v3_send_delete_surrounding_text(text_input,
            current->delete.before_length, current->delete.after_length);
    }
    wlr_text_input_v3_send_done(text_input);
}

static void handle_im_grab(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, input_method_grab);
    struct wlr_input_method_keyboard_grab_v2 *grab = data;
    if (grab == NULL) {
        return;
    }
    wlr_input_method_keyboard_grab_v2_set_keyboard(grab, wlr_seat_get_keyboard(adapter->seat));
}

static void handle_im_popup_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_im_popup *watch = wl_container_of(listener, watch, destroy);
    (void)data;
    remove_listener(&watch->map);
    remove_listener(&watch->commit);
    remove_listener(&watch->destroy);
    if (watch->tree != NULL) {
        wlr_scene_node_destroy(&watch->tree->node);
        watch->tree = NULL;
    }
    if (watch->popup != NULL) {
        watch->popup->data = NULL;
    }
    free(watch);
}

static void handle_im_popup_map(struct wl_listener *listener, void *data) {
    struct hikaru_im_popup *watch = wl_container_of(listener, watch, map);
    (void)data;
    hikaru_position_im_popups(watch->adapter);
}

static void handle_im_popup_commit(struct wl_listener *listener, void *data) {
    struct hikaru_im_popup *watch = wl_container_of(listener, watch, commit);
    handle_im_popup_map(&watch->map, data);
}

static void handle_im_popup(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, input_method_popup);
    struct wlr_input_popup_surface_v2 *popup = data;
    struct hikaru_im_popup *watch = calloc(1, sizeof(*watch));
    if (watch == NULL || popup == NULL || popup->surface == NULL) {
        free(watch);
        return;
    }
    watch->adapter = adapter;
    watch->popup = popup;
    watch->tree = wlr_scene_subsurface_tree_create(adapter->outputs->content, popup->surface);
    if (watch->tree == NULL) {
        free(watch);
        return;
    }
    popup->data = watch;
    watch->map.notify = handle_im_popup_map;
    watch->commit.notify = handle_im_popup_commit;
    watch->destroy.notify = handle_im_popup_destroy;
    wl_list_init(&watch->map.link);
    wl_list_init(&watch->commit.link);
    wl_list_init(&watch->destroy.link);
    wl_signal_add(&popup->surface->events.map, &watch->map);
    wl_signal_add(&popup->surface->events.commit, &watch->commit);
    wl_signal_add(&popup->events.destroy, &watch->destroy);
    hikaru_position_im_popups(adapter);
}

static void handle_im_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, input_method_destroy);
    (void)data;
    remove_listener(&adapter->input_method_commit);
    remove_listener(&adapter->input_method_grab);
    remove_listener(&adapter->input_method_popup);
    remove_listener(&adapter->input_method_destroy);
    adapter->input_method = NULL;
}

static void handle_new_input_method(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, new_input_method);
    struct wlr_input_method_v2 *method = data;
    if (method == NULL) {
        return;
    }
    if (adapter->input_method != NULL) {
        wlr_input_method_v2_send_unavailable(method);
        return;
    }
    adapter->input_method = method;
    adapter->input_method_commit.notify = handle_im_commit;
    adapter->input_method_grab.notify = handle_im_grab;
    adapter->input_method_popup.notify = handle_im_popup;
    adapter->input_method_destroy.notify = handle_im_destroy;
    wl_signal_add(&method->events.commit, &adapter->input_method_commit);
    wl_signal_add(&method->events.grab_keyboard, &adapter->input_method_grab);
    wl_signal_add(&method->events.new_popup_surface, &adapter->input_method_popup);
    wl_signal_add(&method->events.destroy, &adapter->input_method_destroy);
    hikaru_shell_sync_input_method(adapter);
}

bool hikaru_shell_input_method_bound(const struct hikaru_shell_adapter *adapter) {
    return adapter != NULL && adapter->input_method != NULL;
}

bool hikaru_shell_shortcuts_inhibited(const struct hikaru_shell_adapter *adapter) {
    if (adapter == NULL || adapter->shortcuts == NULL || adapter->seat == NULL) {
        return false;
    }
    struct wlr_surface *focused = adapter->seat->keyboard_state.focused_surface;
    if (focused == NULL) {
        return false;
    }
    struct wlr_keyboard_shortcuts_inhibitor_v1 *inhibitor;
    wl_list_for_each(inhibitor, &adapter->shortcuts->inhibitors, link) {
        if (inhibitor->active && inhibitor->surface == focused) {
            return true;
        }
    }
    return false;
}

struct wlr_input_method_keyboard_grab_v2 *hikaru_shell_im_keyboard_grab(
        struct hikaru_shell_adapter *adapter) {
    if (adapter == NULL || adapter->input_method == NULL) {
        return NULL;
    }
    return adapter->input_method->keyboard_grab;
}

/* What a client from a jail sees: what an application needs for windows,
 * menus, input while it has the focus, and pictures. Everything else, and
 * whatever Hikaru offers in the future, is hidden until it is put here. Not
 * here are the ways to draw outside a window (layer-shell), to lock, to copy
 * the screen, to see or stop keys (input methods, shortcuts-inhibit), to learn
 * that nobody is there (idle-notify), and to change outputs. */
static bool jail_may_see(const char *interface) {
    static const char *const visible[] = {
        "wl_compositor", "wl_subcompositor", "wl_shm", "zwp_linux_dmabuf_v1", "wl_drm",
        "wp_linux_drm_syncobj_manager_v1", "wl_fixes", "wl_seat", "wl_output", "zxdg_output_manager_v1",
        "xdg_wm_base", "zxdg_decoration_manager_v1", "org_kde_kwin_server_decoration_manager",
        "xdg_activation_v1", "wl_data_device_manager", "zwp_primary_selection_device_manager_v1",
        "wp_viewporter", "wp_fractional_scale_manager_v1", "wp_single_pixel_buffer_manager_v1",
        "wp_presentation", "wp_content_type_manager_v1", "wp_color_manager_v1",
        "wp_cursor_shape_manager_v1", "zwp_pointer_constraints_v1", "zwp_relative_pointer_manager_v1",
        "zwp_pointer_gestures_v1", "zwp_tablet_manager_v2", "zwp_text_input_manager_v3",
        "zwp_idle_inhibit_manager_v1"
    };
    for (size_t index = 0; index < sizeof(visible) / sizeof(visible[0]); ++index) {
        if (strcmp(interface, visible[index]) == 0) {
            return true;
        }
    }
    return false;
}

static bool hikaru_global_filter(const struct wl_client *client, const struct wl_global *global, void *data) {
    struct hikaru_shell_adapter *adapter = data;
    if (adapter == NULL || client == NULL || global == NULL) {
        return true;
    }
    const int client_id = hikaru_shell_client_id(adapter, (struct wl_client *)client);
    /* One that Core has not taken in is about to be disconnected. */
    if (client_id < 0 || hikaru_state_client_jail(adapter->core, client_id) != NULL) {
        return jail_may_see(wl_global_get_interface(global)->name);
    }
    if (adapter->security_context == NULL) {
        return true;
    }
    const struct wlr_security_context_v1_state *context =
        wlr_security_context_manager_v1_lookup_client(adapter->security_context, (struct wl_client *)client);
    if (context == NULL) {
        return true;
    }
    const char *name = wl_global_get_interface(global)->name;
    return strcmp(name, "ext_session_lock_manager_v1") != 0 &&
        strcmp(name, "zwlr_output_manager_v1") != 0 &&
        strcmp(name, "zwp_input_method_manager_v2") != 0 &&
        strcmp(name, "wp_security_context_manager_v1") != 0 &&
        strcmp(name, "zwlr_screencopy_manager_v1") != 0 &&
        strcmp(name, "zwlr_output_power_manager_v1") != 0 &&
        strcmp(name, "zwlr_gamma_control_manager_v1") != 0;
}

static void advertise_gamma(struct hikaru_shell_adapter *adapter);
static void advertise_color(struct hikaru_shell_adapter *adapter);

bool hikaru_shell_init(struct hikaru_shell_adapter *adapter, hikaru_state *core,
        struct wl_display *display, struct wlr_compositor *compositor,
        struct wlr_seat *seat, struct hikaru_output_adapter *outputs) {
    *adapter = (struct hikaru_shell_adapter){
        .core = core, .outputs = outputs, .display = display, .compositor = compositor, .seat = seat
    };
    wl_list_init(&adapter->clients);
    wl_list_init(&adapter->surfaces);
    wl_signal_init(&adapter->changed);
    wl_signal_init(&adapter->published);
    struct wl_listener *listeners[] = {
        &adapter->new_client, &adapter->new_surface, &adapter->new_xdg, &adapter->new_xdg_popup,
        &adapter->outputs_changed,
        &adapter->request_selection, &adapter->selection_changed, &adapter->request_primary,
        &adapter->primary_changed, &adapter->request_drag, &adapter->start_drag, &adapter->new_decoration,
        &adapter->request_activate, &adapter->new_inhibitor,
        &adapter->new_idle_inhibitor, &adapter->new_text_input, &adapter->new_input_method,
        &adapter->input_method_commit, &adapter->input_method_grab, &adapter->input_method_popup,
        &adapter->input_method_destroy
    };
    for (size_t index = 0; index < sizeof(listeners) / sizeof(listeners[0]); ++index) {
        wl_list_init(&listeners[index]->link);
    }
    adapter->xdg_shell = wlr_xdg_shell_create(display, 5);
    if (adapter->xdg_shell == NULL || wlr_data_device_manager_create(display) == NULL ||
        wlr_primary_selection_v1_device_manager_create(display) == NULL ||
        wlr_viewporter_create(display) == NULL ||
        wlr_fractional_scale_manager_v1_create(display, 1) == NULL) {
        fprintf(stderr, "Hikaru: required shell protocol is unavailable\n");
        return false;
    }
    wlr_single_pixel_buffer_manager_v1_create(display);
    adapter->content_types = wl_global_create(display, &wp_content_type_manager_v1_interface, 1,
        adapter, content_manager_bind);
    adapter->security_context = wlr_security_context_manager_v1_create(display);
    adapter->decorations = wlr_xdg_decoration_manager_v1_create(display);
    /* Server-side decoration means no client title bar; Hikaru draws only the
     * border. Qt reads xdg-decoration, GTK3 only this older KDE protocol, and
     * GTK4 always draws its own. wlroots marks this one obsolete (ADR 0018). */
    adapter->server_decorations = wlr_server_decoration_manager_create(display);
    if (adapter->server_decorations != NULL) {
        wlr_server_decoration_manager_set_default_mode(adapter->server_decorations,
            WLR_SERVER_DECORATION_MANAGER_MODE_SERVER);
    }
    adapter->activation = wlr_xdg_activation_v1_create(display);
    adapter->constraints = wlr_pointer_constraints_v1_create(display);
    adapter->relative_pointer = wlr_relative_pointer_manager_v1_create(display);
    adapter->shortcuts = wlr_keyboard_shortcuts_inhibit_v1_create(display);
    adapter->idle = wlr_idle_notifier_v1_create(display);
    adapter->idle_inhibit = wlr_idle_inhibit_v1_create(display);
    adapter->gestures = wlr_pointer_gestures_v1_create(display);
    adapter->text_input = wlr_text_input_manager_v3_create(display);
    adapter->cursor_shape = wlr_cursor_shape_manager_v1_create(display, 1);
    adapter->input_method_manager = wlr_input_method_manager_v2_create(display);
    adapter->tablet_manager = wlr_tablet_v2_create(display);
    if (adapter->decorations == NULL || adapter->server_decorations == NULL ||
        adapter->activation == NULL || adapter->constraints == NULL ||
        adapter->relative_pointer == NULL || adapter->shortcuts == NULL || adapter->idle == NULL ||
        adapter->idle_inhibit == NULL || adapter->gestures == NULL || adapter->text_input == NULL ||
        adapter->cursor_shape == NULL || adapter->input_method_manager == NULL ||
        adapter->tablet_manager == NULL || adapter->content_types == NULL ||
        adapter->security_context == NULL) {
        fprintf(stderr, "Hikaru: required application protocol is unavailable\n");
        return false;
    }

    adapter->new_client.notify = handle_new_client;
    adapter->new_surface.notify = handle_new_surface;
    adapter->new_xdg.notify = handle_new_xdg;
    adapter->new_xdg_popup.notify = handle_new_xdg_popup;
    adapter->outputs_changed.notify = handle_outputs_changed;
    adapter->request_selection.notify = handle_request_selection;
    adapter->selection_changed.notify = handle_selection_changed;
    adapter->request_primary.notify = handle_request_primary;
    adapter->primary_changed.notify = handle_primary_changed;
    adapter->request_drag.notify = handle_request_drag;
    adapter->start_drag.notify = handle_start_drag;
    adapter->drag_icon_destroy.notify = handle_drag_icon_destroy;
    adapter->new_decoration.notify = handle_new_decoration;
    adapter->request_activate.notify = handle_request_activate;
    adapter->new_inhibitor.notify = handle_new_inhibitor;
    adapter->new_idle_inhibitor.notify = handle_new_idle_inhibitor;
    adapter->new_text_input.notify = handle_new_text_input;
    adapter->new_input_method.notify = handle_new_input_method;
    wl_display_add_client_created_listener(display, &adapter->new_client);
    wl_signal_add(&compositor->events.new_surface, &adapter->new_surface);
    wl_signal_add(&adapter->xdg_shell->events.new_toplevel, &adapter->new_xdg);
    wl_signal_add(&adapter->xdg_shell->events.new_popup, &adapter->new_xdg_popup);
    wl_signal_add(&outputs->changed, &adapter->outputs_changed);
    wl_signal_add(&seat->events.request_set_selection, &adapter->request_selection);
    wl_signal_add(&seat->events.set_selection, &adapter->selection_changed);
    wl_signal_add(&seat->events.request_set_primary_selection, &adapter->request_primary);
    wl_signal_add(&seat->events.set_primary_selection, &adapter->primary_changed);
    wl_signal_add(&seat->events.request_start_drag, &adapter->request_drag);
    wl_signal_add(&seat->events.start_drag, &adapter->start_drag);
    struct wl_signal *holds[] = {
        &seat->events.pointer_grab_begin, &seat->events.keyboard_grab_begin, &seat->events.touch_grab_begin
    };
    for (int index = 0; index < 3; ++index) {
        adapter->holds[index] = (struct hikaru_hold_watch){ .shell = adapter, .begin.notify = handle_hold_begin };
        wl_signal_add(holds[index], &adapter->holds[index].begin);
    }
    if (adapter->decorations != NULL) {
        wl_signal_add(&adapter->decorations->events.new_toplevel_decoration, &adapter->new_decoration);
    }
    if (adapter->activation != NULL) {
        wl_signal_add(&adapter->activation->events.request_activate, &adapter->request_activate);
    }
    if (adapter->shortcuts != NULL) {
        wl_signal_add(&adapter->shortcuts->events.new_inhibitor, &adapter->new_inhibitor);
    }
    if (adapter->idle_inhibit != NULL) {
        wl_signal_add(&adapter->idle_inhibit->events.new_inhibitor, &adapter->new_idle_inhibitor);
    }
    if (adapter->text_input != NULL) {
        wl_signal_add(&adapter->text_input->events.new_text_input, &adapter->new_text_input);
    }
    if (adapter->input_method_manager != NULL) {
        wl_signal_add(&adapter->input_method_manager->events.new_input_method, &adapter->new_input_method);
    }
    wl_display_set_global_filter(display, hikaru_global_filter, adapter);
    if (!hikaru_shell_layers_init(adapter) || !hikaru_screencopy_init(adapter)) {
        fprintf(stderr, "Hikaru: layer-shell or screencopy is unavailable\n");
        hikaru_shell_layers_finish(adapter);
        hikaru_screencopy_finish(adapter);
        return false;
    }
    advertise_gamma(adapter);
    advertise_color(adapter);
    return true;
}

static void advertise_color(struct hikaru_shell_adapter *adapter) {
    size_t transfer_count = 0;
    size_t primaries_count = 0;
    enum wp_color_manager_v1_transfer_function *transfers = NULL;
    enum wp_color_manager_v1_primaries *primaries = NULL;
    const enum wp_color_manager_v1_render_intent intents[] = {
        WP_COLOR_MANAGER_V1_RENDER_INTENT_PERCEPTUAL,
        WP_COLOR_MANAGER_V1_RENDER_INTENT_RELATIVE,
        WP_COLOR_MANAGER_V1_RENDER_INTENT_SATURATION,
        WP_COLOR_MANAGER_V1_RENDER_INTENT_ABSOLUTE,
        WP_COLOR_MANAGER_V1_RENDER_INTENT_RELATIVE_BPC
    };
    struct wlr_color_manager_v1_options options = {0};
    struct wlr_color_manager_v1 *manager;
    if (adapter->outputs == NULL || adapter->outputs->renderer == NULL || adapter->outputs->scene == NULL) {
        return;
    }
    transfers = wlr_color_manager_v1_transfer_function_list_from_renderer(
        adapter->outputs->renderer, &transfer_count);
    primaries = wlr_color_manager_v1_primaries_list_from_renderer(
        adapter->outputs->renderer, &primaries_count);
    options.render_intents = intents;
    options.render_intents_len = sizeof(intents) / sizeof(intents[0]);
    options.transfer_functions = transfers;
    options.transfer_functions_len = transfer_count;
    options.primaries = primaries;
    options.primaries_len = primaries_count;
    manager = wlr_color_manager_v1_create(adapter->display, 1, &options);
    free(transfers);
    free(primaries);
    if (manager == NULL) {
        fprintf(stderr, "Hikaru: color-management-v1 is unavailable\n");
        return;
    }
    wlr_scene_set_color_manager_v1(adapter->outputs->scene, manager);
}

static void advertise_gamma(struct hikaru_shell_adapter *adapter) {
    struct wlr_gamma_control_manager_v1 *manager;
    if (adapter->outputs == NULL || adapter->outputs->scene == NULL || adapter->outputs->gamma != NULL) {
        return;
    }
    manager = wlr_gamma_control_manager_v1_create(adapter->display);
    if (manager == NULL) {
        fprintf(stderr, "Hikaru: gamma-control-v1 is unavailable\n");
        return;
    }
    manager->fallback_gamma_size = 256;
    adapter->outputs->gamma = manager;
    wlr_scene_set_gamma_control_manager_v1(adapter->outputs->scene, manager);
}

void hikaru_shell_finish(struct hikaru_shell_adapter *adapter) {
    if (adapter->animation_timer != NULL) {
        wl_event_source_remove(adapter->animation_timer);
        adapter->animation_timer = NULL;
    }
    hikaru_screencopy_finish(adapter);
    hikaru_shell_layers_finish(adapter);
    remove_listener(&adapter->new_client);
    remove_listener(&adapter->new_surface);
    remove_listener(&adapter->new_xdg);
    remove_listener(&adapter->new_xdg_popup);
    remove_listener(&adapter->outputs_changed);
    remove_listener(&adapter->request_selection);
    remove_listener(&adapter->selection_changed);
    remove_listener(&adapter->request_primary);
    remove_listener(&adapter->primary_changed);
    remove_listener(&adapter->request_drag);
    remove_listener(&adapter->start_drag);
    remove_listener(&adapter->drag_icon_destroy);
    for (int index = 0; index < 3; ++index) {
        remove_listener(&adapter->holds[index].begin);
    }
    remove_listener(&adapter->new_decoration);
    remove_listener(&adapter->request_activate);
    remove_listener(&adapter->new_inhibitor);
    remove_listener(&adapter->new_idle_inhibitor);
    remove_listener(&adapter->new_text_input);
    remove_listener(&adapter->new_input_method);
    remove_listener(&adapter->input_method_commit);
    remove_listener(&adapter->input_method_grab);
    remove_listener(&adapter->input_method_popup);
    remove_listener(&adapter->input_method_destroy);
    struct hikaru_client_binding *client, *temporary;
    wl_list_for_each_safe(client, temporary, &adapter->clients, link) {
        handle_client_destroy(&client->destroy, NULL);
    }
}
