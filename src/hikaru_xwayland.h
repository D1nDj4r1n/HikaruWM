#ifndef HIKARU_XWAYLAND_H
#define HIKARU_XWAYLAND_H

#include "hikaru_shell.h"

struct wlr_xwayland;
struct wl_client;

struct hikaru_xwayland_adapter {
    struct hikaru_shell_adapter *shell;
    struct wlr_xwayland *server;
    bool server_ready;
    struct wl_listener ready;
    struct wl_listener new_surface;
    struct wl_listener destroy;
};

bool hikaru_xwayland_init(struct hikaru_xwayland_adapter *adapter,
    struct hikaru_shell_adapter *shell);
void hikaru_xwayland_finish(struct hikaru_xwayland_adapter *adapter);
const char *hikaru_xwayland_status(const struct hikaru_xwayland_adapter *adapter);
struct wl_client *hikaru_xwayland_wl_client(const struct hikaru_xwayland_adapter *adapter);

#endif
