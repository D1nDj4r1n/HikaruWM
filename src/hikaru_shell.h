#ifndef HIKARU_SHELL_H
#define HIKARU_SHELL_H

#include "hikaru_output.h"

struct wlr_compositor;
struct wlr_seat;
struct wlr_surface;
struct wlr_xdg_shell;

struct hikaru_shell_adapter {
    hikaru_state *core;
    struct hikaru_output_adapter *outputs;
    struct wl_display *display;
    struct wlr_seat *seat;
    struct wlr_xdg_shell *xdg_shell;
    struct wl_list clients;
    struct wl_list surfaces;
    struct wl_listener new_client;
    struct wl_listener new_surface;
    struct wl_listener new_xdg;
    struct wl_listener outputs_changed;
    struct wl_listener request_selection;
    struct wl_listener selection_changed;
    struct wl_signal changed;
};

bool hikaru_shell_init(struct hikaru_shell_adapter *adapter, hikaru_state *core,
    struct wl_display *display, struct wlr_compositor *compositor,
    struct wlr_seat *seat, struct hikaru_output_adapter *outputs);
void hikaru_shell_finish(struct hikaru_shell_adapter *adapter);
void hikaru_shell_reconcile(struct hikaru_shell_adapter *adapter,
    const struct hikaru_change_set *changes);
int hikaru_shell_surface_id(struct hikaru_shell_adapter *adapter, struct wlr_surface *surface);
struct wlr_surface *hikaru_shell_view_surface(struct hikaru_shell_adapter *adapter, int view_id);

#endif