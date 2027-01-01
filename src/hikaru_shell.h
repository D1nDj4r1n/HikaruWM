#ifndef HIKARU_SHELL_H
#define HIKARU_SHELL_H

#include "hikaru_output.h"

struct hikaru_clipboards;
struct hikaru_jail_adapter;
struct hikaru_lock_adapter;
struct wlr_compositor;
struct wlr_seat;
struct wlr_surface;
struct wlr_scene_tree;
struct wlr_xdg_shell;
struct wlr_xdg_popup;
struct wlr_xdg_decoration_manager_v1;
struct wlr_server_decoration_manager;
struct wlr_xdg_activation_v1;
struct wlr_pointer_constraints_v1;
struct wlr_relative_pointer_manager_v1;
struct wlr_keyboard_shortcuts_inhibit_manager_v1;
struct wlr_idle_notifier_v1;
struct wlr_idle_inhibit_manager_v1;
struct wlr_pointer_gestures_v1;
struct wlr_cursor_shape_manager_v1;
struct wlr_text_input_manager_v3;
struct wlr_input_method_manager_v2;
struct wlr_input_method_v2;
struct wlr_input_method_keyboard_grab_v2;
struct wl_global;
struct wlr_security_context_manager_v1;
struct wlr_tablet_manager_v2;
struct hikaru_xwayland_adapter;
struct wlr_layer_shell_v1;

/* The pointer, the keyboard, or touch begins to be held, by a menu or a drag. */
struct hikaru_hold_watch {
    struct wl_listener begin;
    struct hikaru_shell_adapter *shell;
};

struct hikaru_shell_adapter {
    hikaru_state *core;
    struct hikaru_output_adapter *outputs;
    struct hikaru_lock_adapter *lock;
    /* The programs Hikaru started. NULL without a runtime (tests). */
    struct hikaru_processes *processes;
    /* The sockets of the jails, or NULL without a runtime (tests). */
    struct hikaru_jail_adapter *jails;
    /* While a client connects through the socket of a jail: its name. */
    const char *connecting_jail;
    struct hikaru_xwayland_adapter *xwayland;
    struct wl_display *display;
    struct wlr_compositor *compositor;
    struct wlr_seat *seat;
    struct wlr_xdg_shell *xdg_shell;
    struct wlr_xdg_decoration_manager_v1 *decorations;
    /* KDE protocol, for GTK3, which has no xdg-decoration (ADR 0018). */
    struct wlr_server_decoration_manager *server_decorations;
    struct wlr_xdg_activation_v1 *activation;
    struct wlr_pointer_constraints_v1 *constraints;
    struct wlr_relative_pointer_manager_v1 *relative_pointer;
    struct wlr_keyboard_shortcuts_inhibit_manager_v1 *shortcuts;
    struct wlr_idle_notifier_v1 *idle;
    struct wlr_idle_inhibit_manager_v1 *idle_inhibit;
    struct wlr_pointer_gestures_v1 *gestures;
    struct wlr_cursor_shape_manager_v1 *cursor_shape;
    struct wlr_text_input_manager_v3 *text_input;
    struct wlr_input_method_manager_v2 *input_method_manager;
    struct wlr_input_method_v2 *input_method;
    struct wlr_tablet_manager_v2 *tablet_manager;
    struct wl_global *content_types;
    struct wlr_security_context_manager_v1 *security_context;
    struct wlr_layer_shell_v1 *layer_shell;
    struct wlr_scene_tree *layer_trees[4];
    struct wl_list layers;
    struct wl_list layer_popups;
    struct wl_listener new_layer;
    struct wl_global *screencopy;
    bool arranging_layers;
    struct wl_list clients;
    struct wl_list surfaces;
    struct wl_listener new_client;
    struct wl_listener new_surface;
    struct wl_listener new_xdg;
    struct wl_listener new_xdg_popup;
    struct wl_listener outputs_changed;
    struct wl_listener request_drag;
    struct wl_listener start_drag;
    struct wl_listener new_decoration;
    struct wl_listener request_activate;
    struct wl_listener new_inhibitor;
    struct wl_listener new_idle_inhibitor;
    struct wl_listener new_text_input;
    struct wl_listener new_input_method;
    struct wl_listener input_method_commit;
    struct wl_listener input_method_grab;
    struct wl_listener input_method_popup;
    struct wl_listener input_method_destroy;
    struct wl_signal changed;
    /* Every reconciled Core change, titles and modes included. The control
     * socket tells its subscribers from here (hikaructl subscribe). */
    struct wl_signal published;
    struct hikaru_clipboards *clipboards;
    struct hikaru_hold_watch holds[3];
    bool starting_drag;
    /* The surface that has the keyboard after the last reconciliation, by
     * Core's id, or -1. */
    int keyboard_surface_id;
    /* The jail that the drag under way is from, or empty: this system. wlroots
     * forgets the program when that gives up its seat. */
    char drag_jail[HIKARU_NAME_LEN];
    /* The picture of the drag under way, or NULL. */
    struct wlr_scene_tree *drag_icon;
    struct wl_listener drag_icon_destroy;
    struct wl_event_source *animation_timer;
    /* Last button press delivered to a client. Interactive move still accepts
     * this serial after a wlroots 0.20 focus change clears seat button state. */
    uint32_t pointer_press_serial;
    bool pointer_pressed;
};

bool hikaru_shell_init(struct hikaru_shell_adapter *adapter, hikaru_state *core,
    struct wl_display *display, struct wlr_compositor *compositor,
    struct wlr_seat *seat, struct hikaru_output_adapter *outputs);
void hikaru_shell_finish(struct hikaru_shell_adapter *adapter);
void hikaru_shell_reconcile(struct hikaru_shell_adapter *adapter,
    const struct hikaru_change_set *changes);
bool hikaru_shell_bind_managed_tree(struct hikaru_shell_adapter *adapter,
    struct wlr_surface *surface, int view_id, struct wlr_scene_tree *tree,
    struct wlr_scene_tree *content);
void hikaru_shell_release_managed(struct hikaru_shell_adapter *adapter, struct wlr_surface *surface);
int hikaru_shell_surface_id(struct hikaru_shell_adapter *adapter, struct wlr_surface *surface);
/* Core's id of a client, or -1. */
int hikaru_shell_client_id(struct hikaru_shell_adapter *adapter, struct wl_client *client);
/* The jail that a client is from, or NULL. */
const char *hikaru_shell_client_jail(struct hikaru_shell_adapter *adapter, struct wl_client *client);
/* The process session that a new client connected from, or -1. Ask when it
 * connects and not later: its process may be gone then, and the pid another's. */
pid_t hikaru_shell_client_session(struct wl_client *client);
/* Logs once per client that it copied the screen, or that it may not. */
void hikaru_shell_log_capture(struct hikaru_shell_adapter *adapter, struct wl_client *client, bool copied);
/* The pictures of all windows went with the renderer. Every program is to draw
 * its own again, also those that would not for hours, as a wallpaper. */
void hikaru_shell_ask_redraw(struct hikaru_shell_adapter *adapter);
/* Whether a surface that has this configure has the one that was asked about. */
static inline bool hikaru_shell_answered(uint32_t has, uint32_t asked) {
    return (int32_t)(has - asked) >= 0;
}
struct wlr_surface *hikaru_shell_view_surface(struct hikaru_shell_adapter *adapter, int view_id);
struct wlr_input_method_keyboard_grab_v2 *hikaru_shell_im_keyboard_grab(
    struct hikaru_shell_adapter *adapter);
bool hikaru_shell_shortcuts_inhibited(const struct hikaru_shell_adapter *adapter);
/* A fresh xdg-activation token tied to this seat, for a program the user
 * just launched. wlroots owns it and expires it; NULL while the session is
 * locked or when no token could be made. Copy the name before returning. */
const char *hikaru_shell_launch_token(struct hikaru_shell_adapter *adapter);
bool hikaru_shell_input_method_bound(const struct hikaru_shell_adapter *adapter);
bool hikaru_shell_layers_init(struct hikaru_shell_adapter *adapter);
void hikaru_shell_layers_finish(struct hikaru_shell_adapter *adapter);
void hikaru_shell_layers_arrange(struct hikaru_shell_adapter *adapter);
void hikaru_shell_layers_ask_redraw(struct hikaru_shell_adapter *adapter);
/* Puts windows and layers in their order. From below: background and bottom,
 * windows, the top layer (panels), fullscreen windows, and the overlay. */
void hikaru_shell_restack(struct hikaru_shell_adapter *adapter);
/* An open menu (xdg_popup.grab) or a drag holds the input for its program:
 * wlroots asks it before it moves the focus or sends a key. This closes the
 * menu and cancels the drag. */
void hikaru_shell_end_holds(struct hikaru_shell_adapter *adapter);
/* Whether the open menu of another program, or a drag from another place (this
 * system or a jail), keeps the pointer from this surface. */
bool hikaru_shell_pointer_withheld(struct hikaru_shell_adapter *adapter, const struct wlr_surface *surface);
/* The picture of a drag stays at the pointer. */
void hikaru_shell_place_drag_icon(struct hikaru_shell_adapter *adapter);
struct wlr_surface *hikaru_shell_layer_keyboard(struct hikaru_shell_adapter *adapter);
bool hikaru_shell_is_layer_surface(const struct hikaru_shell_adapter *adapter, struct wlr_surface *surface);
bool hikaru_shell_layer_wants_keyboard(const struct hikaru_shell_adapter *adapter, struct wlr_surface *surface);
/* A popup whose parent is a layer surface or one of its popups. */
void hikaru_shell_layer_popup(struct hikaru_shell_adapter *adapter, struct wlr_xdg_popup *popup);
bool hikaru_screencopy_init(struct hikaru_shell_adapter *adapter);
void hikaru_screencopy_finish(struct hikaru_shell_adapter *adapter);

/* hikaru_clipboard.c */
bool hikaru_clipboards_init(struct hikaru_shell_adapter *adapter);
void hikaru_clipboards_finish(struct hikaru_shell_adapter *adapter);
void hikaru_clipboards_reconcile(struct hikaru_shell_adapter *adapter);
/* The only way to give the keyboard to a surface: what its client can paste
 * goes with it. An open menu or a drag may keep the keyboard. */
void hikaru_shell_enter_keyboard(struct hikaru_shell_adapter *adapter, struct wlr_surface *surface);

#endif
