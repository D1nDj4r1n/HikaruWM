#include "hikaru_shell.h"

#include <stdio.h>
#include <stdlib.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_xdg_shell.h>

struct hikaru_client_binding {
    struct hikaru_shell_adapter *adapter;
    struct wl_client *client;
    int client_id;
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
    struct wl_listener set_parent;
    struct wl_listener reposition;
};

static void remove_listener(struct wl_listener *listener) {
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

static void reconcile_all(struct hikaru_shell_adapter *adapter) {
    const struct hikaru_change_set changes = { .flags = HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS };
    hikaru_shell_reconcile(adapter, &changes);
}

void hikaru_shell_reconcile(struct hikaru_shell_adapter *adapter,
        const struct hikaru_change_set *changes) {
    if (changes == NULL) {
        return;
    }
    if (changes->flags & HIKARU_CHANGE_CLOSE) {
        struct wlr_surface *surface = hikaru_shell_view_surface(adapter, changes->view_id);
        struct wlr_xdg_toplevel *toplevel = surface != NULL ? wlr_xdg_toplevel_try_from_wlr_surface(surface) : NULL;
        if (toplevel != NULL) {
            wlr_xdg_toplevel_send_close(toplevel);
        }
    }
    if (!(changes->flags & (HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS))) {
        return;
    }
    struct hikaru_surface_binding *binding;
    struct wlr_surface *focused = NULL;
    wl_list_for_each(binding, &adapter->surfaces, link) {
        if (binding->view_id < 0 || binding->tree == NULL || binding->xdg == NULL) {
            continue;
        }
        struct hikaru_view_presentation presentation;
        if (!hikaru_state_view_presentation(adapter->core, binding->view_id, &presentation)) {
            continue;
        }
        wlr_scene_node_set_position(&binding->tree->node, presentation.geometry.x, presentation.geometry.y);
        wlr_scene_node_set_enabled(&binding->tree->node, presentation.visible);
        if (binding->xdg->initialized && binding->xdg->toplevel->scheduled.activated != presentation.activated) {
            wlr_xdg_toplevel_set_activated(binding->xdg->toplevel, presentation.activated);
        }
        if (presentation.activated) {
            focused = binding->surface;
            wlr_scene_node_raise_to_top(&binding->tree->node);
        }
    }
    if (adapter->seat->keyboard_state.focused_surface == focused) {
        wl_signal_emit_mutable(&adapter->changed, NULL);
        return;
    }
    if (focused == NULL) {
        wlr_seat_keyboard_notify_clear_focus(adapter->seat);
    } else {
        struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(adapter->seat);
        struct wlr_keyboard_modifiers modifiers = {0};
        wlr_seat_keyboard_notify_enter(adapter->seat, focused,
            adapter->core->input.pressed_keys, adapter->core->input.pressed_key_count,
            keyboard != NULL ? &keyboard->modifiers : &modifiers);
    }
    wl_signal_emit_mutable(&adapter->changed, NULL);
}

static void handle_tree_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, tree_destroy);
    (void)data;
    remove_listener(&binding->tree_destroy);
    binding->tree = NULL;
    binding->content = NULL;
}

static void release_role(struct hikaru_surface_binding *binding) {
    remove_listener(&binding->xdg_destroy);
    remove_listener(&binding->request_maximize);
    remove_listener(&binding->request_fullscreen);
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
    const int client_id = binding != NULL ? hikaru_state_connect_client(adapter->core) : -1;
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
    fprintf(stderr, "Hikaru: client %d connected\n", client_id);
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
    struct hikaru_surface_tree tree;
    struct hikaru_view_presentation presentation;
    if (!hikaru_state_surface_tree(binding->adapter->core, binding->surface_id, &tree) ||
        !hikaru_state_view_presentation(binding->adapter->core, tree.view_id, &presentation)) {
        return;
    }
    struct hikaru_box output;
    if (hikaru_state_output_geometry(binding->adapter->core, presentation.output_id, &output)) {
        const struct wlr_box bounds = {
            .x = output.x - presentation.geometry.x, .y = output.y - presentation.geometry.y,
            .width = output.width, .height = output.height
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
    if (binding->xdg == NULL) {
        return;
    }
    if (binding->xdg->initial_commit) {
        if (binding->view_id >= 0) {
            struct hikaru_view_presentation presentation;
            if (hikaru_state_view_presentation(binding->adapter->core, binding->view_id, &presentation)) {
                wlr_xdg_toplevel_set_size(binding->xdg->toplevel,
                    presentation.geometry.width, presentation.geometry.height);
            }
        } else {
            configure_popup(binding);
            wlr_xdg_surface_schedule_configure(binding->xdg);
        }
    }
    if (binding->view_id >= 0 && binding->surface->mapped) {
        struct wlr_box geometry;
        wlr_xdg_surface_get_geometry(binding->xdg, &geometry);
        struct hikaru_change_set changes;
        if (hikaru_state_view_size(binding->adapter->core, binding->view_id, geometry.width, geometry.height, &changes)) {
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

static void handle_maximize(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, request_maximize);
    (void)data;
    if (binding->xdg->initialized) {
        wlr_xdg_toplevel_set_maximized(binding->xdg->toplevel, false);
    }
}

static void handle_fullscreen(struct wl_listener *listener, void *data) {
    struct hikaru_surface_binding *binding = wl_container_of(listener, binding, request_fullscreen);
    (void)data;
    if (binding->xdg->initialized) {
        wlr_xdg_toplevel_set_fullscreen(binding->xdg->toplevel, false);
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

static void handle_new_xdg(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, new_xdg);
    struct wlr_xdg_surface *xdg = data;
    struct hikaru_surface_binding *binding = find_surface(adapter, xdg->surface);
    if (binding == NULL) {
        wl_client_post_no_memory(xdg->client->client);
        return;
    }
    struct wlr_scene_tree *parent = &adapter->outputs->scene->tree;
    int parent_id = -1;
    enum hikaru_surface_role role;
    if (xdg->role == WLR_XDG_SURFACE_ROLE_TOPLEVEL) {
        role = HIKARU_SURFACE_TOPLEVEL;
    } else if (xdg->role == WLR_XDG_SURFACE_ROLE_POPUP) {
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
    wl_signal_add(&xdg->events.destroy, &binding->xdg_destroy);
    binding->tree = wlr_scene_tree_create(parent);
    if (binding->tree == NULL) {
        wl_client_post_no_memory(xdg->client->client);
        return;
    }
    binding->tree_destroy.notify = handle_tree_destroy;
    wl_signal_add(&binding->tree->node.events.destroy, &binding->tree_destroy);
    binding->content = wlr_scene_xdg_surface_create(binding->tree, xdg);
    if (binding->content == NULL) {
        wl_client_post_no_memory(xdg->client->client);
        return;
    }
    if (role == HIKARU_SURFACE_TOPLEVEL) {
        struct hikaru_change_set changes;
        binding->view_id = hikaru_state_manage_view(adapter->core, binding->surface_id, &changes);
        if (binding->view_id < 0) {
            wl_client_post_no_memory(xdg->client->client);
            return;
        }
        binding->request_maximize.notify = handle_maximize;
        binding->request_fullscreen.notify = handle_fullscreen;
        binding->set_parent.notify = handle_parent;
        wl_signal_add(&xdg->toplevel->events.request_maximize, &binding->request_maximize);
        wl_signal_add(&xdg->toplevel->events.request_fullscreen, &binding->request_fullscreen);
        wl_signal_add(&xdg->toplevel->events.set_parent, &binding->set_parent);
        handle_parent(&binding->set_parent, NULL);
        hikaru_shell_reconcile(adapter, &changes);
    } else {
        binding->reposition.notify = handle_reposition;
        wl_signal_add(&xdg->popup->events.reposition, &binding->reposition);
        configure_popup(binding);
    }
}

static void handle_outputs_changed(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, outputs_changed);
    (void)data;
    reconcile_all(adapter);
}

static void reconcile_selection(struct hikaru_shell_adapter *adapter,
        const struct hikaru_change_set *changes, const struct wlr_seat_request_set_selection_event *event) {
    if (changes->flags & HIKARU_CHANGE_SELECTION) {
        wlr_seat_set_selection(adapter->seat, event->source, event->serial);
    }
}

static void handle_request_selection(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, request_selection);
    const struct wlr_seat_request_set_selection_event *event = data;
    struct wlr_seat_client *focused = adapter->seat->keyboard_state.focused_client;
    if (focused == NULL || !wlr_seat_client_validate_event_serial(focused, event->serial)) {
        return;
    }
    struct hikaru_client_binding *client;
    wl_list_for_each(client, &adapter->clients, link) {
        if (client->client != focused->client) {
            continue;
        }
        struct hikaru_change_set changes;
        if (hikaru_state_request_selection(adapter->core, client->client_id, event->source != NULL, &changes)) {
            reconcile_selection(adapter, &changes, event);
        }
        return;
    }
}

static void handle_selection_changed(struct wl_listener *listener, void *data) {
    struct hikaru_shell_adapter *adapter = wl_container_of(listener, adapter, selection_changed);
    (void)data;
    if (adapter->seat->selection_source == NULL) {
        hikaru_state_clear_selection(adapter->core);
    }
}

bool hikaru_shell_init(struct hikaru_shell_adapter *adapter, hikaru_state *core,
        struct wl_display *display, struct wlr_compositor *compositor,
        struct wlr_seat *seat, struct hikaru_output_adapter *outputs) {
    *adapter = (struct hikaru_shell_adapter){ .core = core, .outputs = outputs, .display = display, .seat = seat };
    wl_list_init(&adapter->clients);
    wl_list_init(&adapter->surfaces);
    wl_signal_init(&adapter->changed);
    adapter->xdg_shell = wlr_xdg_shell_create(display, 3);
    if (adapter->xdg_shell == NULL || wlr_data_device_manager_create(display) == NULL) {
        return false;
    }
    adapter->new_client.notify = handle_new_client;
    adapter->new_surface.notify = handle_new_surface;
    adapter->new_xdg.notify = handle_new_xdg;
    adapter->outputs_changed.notify = handle_outputs_changed;
    wl_display_add_client_created_listener(display, &adapter->new_client);
    wl_signal_add(&compositor->events.new_surface, &adapter->new_surface);
    wl_signal_add(&adapter->xdg_shell->events.new_surface, &adapter->new_xdg);
    wl_signal_add(&outputs->changed, &adapter->outputs_changed);
    adapter->request_selection.notify = handle_request_selection;
    adapter->selection_changed.notify = handle_selection_changed;
    wl_signal_add(&seat->events.request_set_selection, &adapter->request_selection);
    wl_signal_add(&seat->events.set_selection, &adapter->selection_changed);
    return true;
}

void hikaru_shell_finish(struct hikaru_shell_adapter *adapter) {
    remove_listener(&adapter->new_client);
    remove_listener(&adapter->new_surface);
    remove_listener(&adapter->new_xdg);
    remove_listener(&adapter->outputs_changed);
    remove_listener(&adapter->request_selection);
    remove_listener(&adapter->selection_changed);
    struct hikaru_client_binding *client, *temporary;
    wl_list_for_each_safe(client, temporary, &adapter->clients, link) {
        handle_client_destroy(&client->destroy, NULL);
    }
}