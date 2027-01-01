/* Optional X11 adapter. X surfaces become the same Core views as Wayland
 * clients. Native Wayland does not call into this file.
 * See docs/ARC/INTERN-READING.md section 3 step 14.
 */
#include "hikaru_xwayland.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>

#ifdef HIKARU_HAS_XWAYLAND
#include <wlr/xwayland.h>

struct hikaru_xwayland_window {
    struct hikaru_xwayland_adapter *adapter;
    struct wlr_xwayland_surface *xsurface;
    struct wl_listener associate;
    struct wl_listener dissociate;
    struct wl_listener destroy;
    struct wl_listener request_configure;
    struct wl_listener request_activate;
    struct wl_listener request_maximize;
    struct wl_listener request_fullscreen;
    struct wl_listener request_move;
    struct wl_listener request_resize;
    struct wl_listener set_title;
    struct wl_listener set_class;
    struct wl_listener set_parent;
    struct wl_listener set_override_redirect;
    struct wl_listener set_geometry;
};

static void reset_listener(struct wl_listener *listener) {
    if (listener->link.prev == NULL) {
        wl_list_init(&listener->link);
        return;
    }
    wl_list_remove(&listener->link);
    wl_list_init(&listener->link);
}

static int view_id_for_surface(struct hikaru_shell_adapter *shell, struct wlr_surface *surface) {
    const int surface_id = hikaru_shell_surface_id(shell, surface);
    struct hikaru_surface_tree tree;
    if (surface_id < 0 || !hikaru_state_surface_tree(shell->core, surface_id, &tree)) {
        return -1;
    }
    return tree.view_id;
}

static void float_override_redirect(struct hikaru_xwayland_window *window) {
    struct hikaru_shell_adapter *shell = window->adapter->shell;
    const int view_id = view_id_for_surface(shell, window->xsurface->surface);
    struct hikaru_box output = {0};
    struct hikaru_change_set changes;
    int x = window->xsurface->x;
    int y = window->xsurface->y;
    int width = window->xsurface->width > 0 ? window->xsurface->width : 1;
    int height = window->xsurface->height > 0 ? window->xsurface->height : 1;
    if (view_id < 0) {
        return;
    }
    if (hikaru_state_output_geometry(shell->core, shell->core->focus.output_id, &output)) {
        x -= output.x;
        y -= output.y;
    }
    hikaru_state_view_float(shell->core, view_id, x, y, width, height, &changes);
    hikaru_shell_reconcile(shell, &changes);
}

static void sync_metadata(struct hikaru_xwayland_window *window) {
    struct hikaru_shell_adapter *shell = window->adapter->shell;
    const int view_id = view_id_for_surface(shell, window->xsurface->surface);
    if (view_id < 0) {
        return;
    }
    struct hikaru_change_set changes = {0};
    struct hikaru_change_set title_changes = {0};
    const int focus_before = shell->core->focus.view_index;
    const int view_index = hikaru_state_view_index_from_id(shell->core, view_id);
    const int workspace_before = view_index >= 0 ? shell->core->views[view_index].workspace_index : -1;
    const int sheet_before = view_index >= 0 ? shell->core->views[view_index].sheet_index : -1;
    const enum hikaru_view_arrangement arrangement_before = view_index >= 0 ?
        shell->core->views[view_index].arrangement : HIKARU_ARRANGE_TILED;
    hikaru_state_view_title(shell->core, view_id, window->xsurface->title, &title_changes);
    hikaru_state_view_app_id(shell->core, view_id,
        window->xsurface->class != NULL ? window->xsurface->class : window->xsurface->instance, &changes);
    /* A new name alone is only reported (the bar's title), not laid out. */
    const bool renamed = ((changes.flags | title_changes.flags) & HIKARU_CHANGE_TITLE) != 0;
    changes.flags = (changes.flags | title_changes.flags) & ~(unsigned)HIKARU_CHANGE_TITLE;
    if (window->xsurface->parent != NULL && window->xsurface->parent->surface != NULL) {
        hikaru_state_parent_view(shell->core, view_id,
            view_id_for_surface(shell, window->xsurface->parent->surface));
    } else {
        hikaru_state_parent_view(shell->core, view_id, -1);
    }
    if (view_index >= 0 && (shell->core->views[view_index].workspace_index != workspace_before ||
            shell->core->views[view_index].sheet_index != sheet_before ||
            shell->core->views[view_index].arrangement != arrangement_before)) {
        changes.flags |= HIKARU_CHANGE_VIEWS;
    }
    if (changes.flags != 0 || shell->core->focus.view_index != focus_before) {
        changes.flags |= HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS;
        hikaru_shell_reconcile(shell, &changes);
    } else if (renamed) {
        struct hikaru_change_set named = { .flags = HIKARU_CHANGE_TITLE, .view_id = view_id };
        hikaru_shell_reconcile(shell, &named);
    }
}

static void handle_associate(struct wl_listener *listener, void *data) {
    struct hikaru_xwayland_window *window = wl_container_of(listener, window, associate);
    struct hikaru_shell_adapter *shell = window->adapter->shell;
    struct wlr_scene_tree *tree;
    struct wlr_scene_tree *content;
    struct hikaru_change_set changes;
    const int previous_focus = shell->core->focus.view_index >= 0 ?
        shell->core->views[shell->core->focus.view_index].id : -1;
    const int surface_id = hikaru_shell_surface_id(shell, window->xsurface->surface);
    int view_id;
    (void)data;
    if (surface_id < 0 ||
        !hikaru_state_surface_role(shell->core, surface_id, HIKARU_SURFACE_TOPLEVEL, -1)) {
        return;
    }
    view_id = hikaru_state_manage_view(shell->core, surface_id, &changes);
    if (view_id < 0) {
        return;
    }
    tree = wlr_scene_tree_create(shell->outputs->content);
    if (tree == NULL) {
        return;
    }
    content = wlr_scene_subsurface_tree_create(tree, window->xsurface->surface);
    if (content == NULL) {
        wlr_scene_node_destroy(&tree->node);
        return;
    }
    if (!hikaru_shell_bind_managed_tree(shell, window->xsurface->surface, view_id, tree, content)) {
        wlr_scene_node_destroy(&tree->node);
        return;
    }
    sync_metadata(window);
    if (window->xsurface->override_redirect) {
        float_override_redirect(window);
    }
    const bool already_mapped = window->xsurface->surface != NULL && window->xsurface->surface->mapped;
    if (already_mapped) {
        hikaru_state_surface_map(shell->core, surface_id, true, &changes);
    }
    hikaru_shell_reconcile(shell, &changes);
    if (already_mapped) {
        fprintf(stderr, "Hikaru: view %d mapped\n", view_id);
    } else if (wlr_surface_has_buffer(window->xsurface->surface)) {
        /* wlroots maps an X surface on a commit after association. Xwayland
         * may commit its only buffer before the window manager reads the
         * window's serial; an idle window would then never show. Map it as
         * that commit would have. */
        wlr_surface_map(window->xsurface->surface);
    }
    if (window->xsurface->override_redirect &&
        !wlr_xwayland_surface_override_redirect_wants_focus(window->xsurface) && previous_focus >= 0) {
        struct hikaru_action action = { .type = HIKARU_ACTION_FOCUS_VIEW, .target_id = previous_focus };
        if (hikaru_state_apply_action(shell->core, &action, &changes)) {
            hikaru_shell_reconcile(shell, &changes);
        }
    }
}

static bool session_unlocked(struct hikaru_shell_adapter *shell) {
    return shell != NULL && shell->core != NULL && shell->core->lock == HIKARU_LOCK_NORMAL;
}

static void handle_dissociate(struct wl_listener *listener, void *data) {
    struct hikaru_xwayland_window *window = wl_container_of(listener, window, dissociate);
    (void)data;
    if (window->xsurface->surface != NULL) {
        hikaru_shell_release_managed(window->adapter->shell, window->xsurface->surface);
    }
}

static void handle_request_configure(struct wl_listener *listener, void *data) {
    struct hikaru_xwayland_window *window = wl_container_of(listener, window, request_configure);
    const struct wlr_xwayland_surface_configure_event *event = data;
    if (window->xsurface->override_redirect) {
        if (event != NULL) {
            window->xsurface->x = event->x;
            window->xsurface->y = event->y;
            window->xsurface->width = event->width;
            window->xsurface->height = event->height;
        }
        float_override_redirect(window);
        return;
    }
    if (window->xsurface->surface == NULL) {
        if (event != NULL) {
            wlr_xwayland_surface_configure(window->xsurface, event->x, event->y, event->width, event->height);
        }
        return;
    }
    struct hikaru_view_presentation presentation;
    const int view_id = view_id_for_surface(window->adapter->shell, window->xsurface->surface);
    if (view_id >= 0 && hikaru_state_view_presentation(window->adapter->shell->core, view_id, &presentation)) {
        wlr_xwayland_surface_configure(window->xsurface, (int16_t)presentation.geometry.x,
            (int16_t)presentation.geometry.y, (uint16_t)presentation.geometry.width,
            (uint16_t)presentation.geometry.height);
    }
}

static void handle_request_activate(struct wl_listener *listener, void *data) {
    struct hikaru_xwayland_window *window = wl_container_of(listener, window, request_activate);
    struct hikaru_change_set changes;
    struct hikaru_action action = {
        .type = HIKARU_ACTION_FOCUS_VIEW,
        .target_id = view_id_for_surface(window->adapter->shell, window->xsurface->surface)
    };
    (void)data;
    if (!session_unlocked(window->adapter->shell) || action.target_id < 0 ||
        !hikaru_state_apply_action(window->adapter->shell->core, &action, &changes)) {
        return;
    }
    hikaru_shell_reconcile(window->adapter->shell, &changes);
}

static void handle_request_maximize(struct wl_listener *listener, void *data) {
    struct hikaru_xwayland_window *window = wl_container_of(listener, window, request_maximize);
    struct hikaru_change_set changes;
    const int view_id = view_id_for_surface(window->adapter->shell, window->xsurface->surface);
    (void)data;
    if (!session_unlocked(window->adapter->shell) || view_id < 0) {
        return;
    }
    if (hikaru_state_view_arrangement(window->adapter->shell->core, view_id,
            window->xsurface->maximized_horz || window->xsurface->maximized_vert ?
                HIKARU_ARRANGE_MAXIMIZED : HIKARU_ARRANGE_TILED, &changes)) {
        hikaru_shell_reconcile(window->adapter->shell, &changes);
    }
}

static void handle_request_fullscreen(struct wl_listener *listener, void *data) {
    struct hikaru_xwayland_window *window = wl_container_of(listener, window, request_fullscreen);
    struct hikaru_change_set changes;
    const int view_id = view_id_for_surface(window->adapter->shell, window->xsurface->surface);
    (void)data;
    if (!session_unlocked(window->adapter->shell) || view_id < 0) {
        return;
    }
    if (hikaru_state_view_arrangement(window->adapter->shell->core, view_id,
            window->xsurface->fullscreen ? HIKARU_ARRANGE_FULLSCREEN : HIKARU_ARRANGE_TILED, &changes)) {
        hikaru_shell_reconcile(window->adapter->shell, &changes);
    }
}

static void handle_request_move(struct wl_listener *listener, void *data) {
    struct hikaru_xwayland_window *window = wl_container_of(listener, window, request_move);
    struct hikaru_change_set changes;
    struct hikaru_action action = {
        .type = HIKARU_ACTION_FOCUS_VIEW,
        .target_id = view_id_for_surface(window->adapter->shell, window->xsurface->surface)
    };
    (void)data;
    if (!session_unlocked(window->adapter->shell)) {
        return;
    }
    hikaru_state_apply_action(window->adapter->shell->core, &action, &changes);
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_MOVE };
    hikaru_state_apply_action(window->adapter->shell->core, &action, &changes);
    hikaru_shell_reconcile(window->adapter->shell, &changes);
}

static void handle_request_resize(struct wl_listener *listener, void *data) {
    struct hikaru_xwayland_window *window = wl_container_of(listener, window, request_resize);
    const struct wlr_xwayland_resize_event *event = data;
    struct hikaru_change_set changes;
    struct hikaru_action action = {
        .type = HIKARU_ACTION_FOCUS_VIEW,
        .target_id = view_id_for_surface(window->adapter->shell, window->xsurface->surface)
    };
    if (!session_unlocked(window->adapter->shell)) {
        return;
    }
    hikaru_state_apply_action(window->adapter->shell->core, &action, &changes);
    action = (struct hikaru_action){
        .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_RESIZE,
        .edges = event != NULL ? event->edges : 0
    };
    hikaru_state_apply_action(window->adapter->shell->core, &action, &changes);
    hikaru_shell_reconcile(window->adapter->shell, &changes);
}

static void handle_set_title(struct wl_listener *listener, void *data) {
    struct hikaru_xwayland_window *window = wl_container_of(listener, window, set_title);
    (void)data;
    sync_metadata(window);
}

static void handle_set_class(struct wl_listener *listener, void *data) {
    struct hikaru_xwayland_window *window = wl_container_of(listener, window, set_class);
    (void)data;
    sync_metadata(window);
}

static void handle_set_parent(struct wl_listener *listener, void *data) {
    struct hikaru_xwayland_window *window = wl_container_of(listener, window, set_parent);
    (void)data;
    sync_metadata(window);
}

static void handle_set_override_redirect(struct wl_listener *listener, void *data) {
    struct hikaru_xwayland_window *window = wl_container_of(listener, window, set_override_redirect);
    (void)data;
    if (window->xsurface->override_redirect) {
        float_override_redirect(window);
    }
}

/* An override-redirect window moves itself without a configure request. */
static void handle_set_geometry(struct wl_listener *listener, void *data) {
    struct hikaru_xwayland_window *window = wl_container_of(listener, window, set_geometry);
    (void)data;
    if (window->xsurface->override_redirect) {
        float_override_redirect(window);
    }
}

static void handle_window_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_xwayland_window *window = wl_container_of(listener, window, destroy);
    (void)data;
    reset_listener(&window->associate);
    reset_listener(&window->dissociate);
    reset_listener(&window->destroy);
    reset_listener(&window->request_configure);
    reset_listener(&window->request_activate);
    reset_listener(&window->request_maximize);
    reset_listener(&window->request_fullscreen);
    reset_listener(&window->request_move);
    reset_listener(&window->request_resize);
    reset_listener(&window->set_title);
    reset_listener(&window->set_class);
    reset_listener(&window->set_parent);
    reset_listener(&window->set_override_redirect);
    reset_listener(&window->set_geometry);
    free(window);
}

static void handle_new_surface(struct wl_listener *listener, void *data) {
    struct hikaru_xwayland_adapter *adapter = wl_container_of(listener, adapter, new_surface);
    struct wlr_xwayland_surface *xsurface = data;
    struct hikaru_xwayland_window *window = calloc(1, sizeof(*window));
    if (window == NULL || xsurface == NULL) {
        free(window);
        return;
    }
    window->adapter = adapter;
    window->xsurface = xsurface;
    xsurface->data = window;
    window->associate.notify = handle_associate;
    window->dissociate.notify = handle_dissociate;
    window->destroy.notify = handle_window_destroy;
    window->request_configure.notify = handle_request_configure;
    window->request_activate.notify = handle_request_activate;
    window->request_maximize.notify = handle_request_maximize;
    window->request_fullscreen.notify = handle_request_fullscreen;
    window->request_move.notify = handle_request_move;
    window->request_resize.notify = handle_request_resize;
    window->set_title.notify = handle_set_title;
    window->set_class.notify = handle_set_class;
    window->set_parent.notify = handle_set_parent;
    window->set_override_redirect.notify = handle_set_override_redirect;
    window->set_geometry.notify = handle_set_geometry;
    wl_signal_add(&xsurface->events.associate, &window->associate);
    wl_signal_add(&xsurface->events.dissociate, &window->dissociate);
    wl_signal_add(&xsurface->events.destroy, &window->destroy);
    wl_signal_add(&xsurface->events.request_configure, &window->request_configure);
    wl_signal_add(&xsurface->events.request_activate, &window->request_activate);
    wl_signal_add(&xsurface->events.request_maximize, &window->request_maximize);
    wl_signal_add(&xsurface->events.request_fullscreen, &window->request_fullscreen);
    wl_signal_add(&xsurface->events.request_move, &window->request_move);
    wl_signal_add(&xsurface->events.request_resize, &window->request_resize);
    wl_signal_add(&xsurface->events.set_title, &window->set_title);
    wl_signal_add(&xsurface->events.set_class, &window->set_class);
    wl_signal_add(&xsurface->events.set_parent, &window->set_parent);
    wl_signal_add(&xsurface->events.set_override_redirect, &window->set_override_redirect);
    wl_signal_add(&xsurface->events.set_geometry, &window->set_geometry);
}

static void isolate_display(void) {
    unsetenv("DISPLAY");
}

static const char *xwayland_display_name(const struct hikaru_xwayland_adapter *adapter) {
    if (adapter == NULL || adapter->server == NULL) {
        return NULL;
    }
    if (adapter->server->display_name != NULL && adapter->server->display_name[0] != '\0') {
        return adapter->server->display_name;
    }
    if (adapter->server->server != NULL && adapter->server->server->display_name[0] != '\0') {
        return adapter->server->server->display_name;
    }
    return NULL;
}

static void publish_display(struct hikaru_xwayland_adapter *adapter) {
    const char *name = xwayland_display_name(adapter);
    if (name == NULL) {
        isolate_display();
        return;
    }
    setenv("DISPLAY", name, 1);
}

static void handle_ready(struct wl_listener *listener, void *data) {
    struct hikaru_xwayland_adapter *adapter = wl_container_of(listener, adapter, ready);
    (void)data;
    adapter->server_ready = true;
    publish_display(adapter);
    const char *name = xwayland_display_name(adapter);
    if (name != NULL) {
        fprintf(stderr, "Hikaru: XWayland ready on DISPLAY=%s\n", name);
    }
}

static void handle_server_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_xwayland_adapter *adapter = wl_container_of(listener, adapter, destroy);
    (void)data;
    reset_listener(&adapter->ready);
    reset_listener(&adapter->new_surface);
    reset_listener(&adapter->destroy);
    adapter->server = NULL;
    adapter->server_ready = false;
    isolate_display();
}

static void attach_adapter(struct hikaru_xwayland_adapter *adapter, struct hikaru_shell_adapter *shell) {
    *adapter = (struct hikaru_xwayland_adapter){ .shell = shell };
    wl_list_init(&adapter->ready.link);
    wl_list_init(&adapter->new_surface.link);
    wl_list_init(&adapter->destroy.link);
    if (shell != NULL) {
        shell->xwayland = adapter;
    }
    isolate_display();
}

bool hikaru_xwayland_init(struct hikaru_xwayland_adapter *adapter, struct hikaru_shell_adapter *shell) {
    attach_adapter(adapter, shell);
    if (shell == NULL || shell->display == NULL || shell->compositor == NULL) {
        return true;
    }
    adapter->server = wlr_xwayland_create(shell->display, shell->compositor, true);
    if (adapter->server == NULL) {
        fprintf(stderr, "Hikaru: XWayland unavailable; continuing with native Wayland clients only\n");
        return true;
    }
    if (shell->seat != NULL) {
        wlr_xwayland_set_seat(adapter->server, shell->seat);
    }
    publish_display(adapter);
    {
        const char *name = xwayland_display_name(adapter);
        if (name != NULL) {
            fprintf(stderr, "Hikaru: XWayland DISPLAY=%s\n", name);
        }
    }
    adapter->ready.notify = handle_ready;
    adapter->new_surface.notify = handle_new_surface;
    adapter->destroy.notify = handle_server_destroy;
    wl_signal_add(&adapter->server->events.ready, &adapter->ready);
    wl_signal_add(&adapter->server->events.new_surface, &adapter->new_surface);
    wl_signal_add(&adapter->server->server->events.destroy, &adapter->destroy);
    return true;
}

void hikaru_xwayland_finish(struct hikaru_xwayland_adapter *adapter) {
    reset_listener(&adapter->ready);
    reset_listener(&adapter->new_surface);
    reset_listener(&adapter->destroy);
    if (adapter->server != NULL) {
        wlr_xwayland_destroy(adapter->server);
        adapter->server = NULL;
    }
    adapter->server_ready = false;
    if (adapter->shell != NULL && adapter->shell->xwayland == adapter) {
        adapter->shell->xwayland = NULL;
    }
    isolate_display();
}

const char *hikaru_xwayland_status(const struct hikaru_xwayland_adapter *adapter) {
    if (adapter == NULL || adapter->server == NULL) {
        return "unavailable";
    }
    return adapter->server_ready ? "ready" : "starting";
}

struct wl_client *hikaru_xwayland_wl_client(const struct hikaru_xwayland_adapter *adapter) {
    if (adapter == NULL || adapter->server == NULL || adapter->server->server == NULL) {
        return NULL;
    }
    return adapter->server->server->client;
}

#else

bool hikaru_xwayland_init(struct hikaru_xwayland_adapter *adapter, struct hikaru_shell_adapter *shell) {
    *adapter = (struct hikaru_xwayland_adapter){ .shell = shell };
    if (shell != NULL) {
        shell->xwayland = adapter;
    }
    unsetenv("DISPLAY");
    fprintf(stderr, "Hikaru: built without XWayland; native Wayland clients only\n");
    return true;
}

void hikaru_xwayland_finish(struct hikaru_xwayland_adapter *adapter) {
    adapter->server = NULL;
    adapter->server_ready = false;
    if (adapter->shell != NULL && adapter->shell->xwayland == adapter) {
        adapter->shell->xwayland = NULL;
    }
    unsetenv("DISPLAY");
}

const char *hikaru_xwayland_status(const struct hikaru_xwayland_adapter *adapter) {
    (void)adapter;
    return "disabled";
}

struct wl_client *hikaru_xwayland_wl_client(const struct hikaru_xwayland_adapter *adapter) {
    (void)adapter;
    return NULL;
}

#endif
