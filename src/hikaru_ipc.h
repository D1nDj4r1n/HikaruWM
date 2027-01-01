#ifndef HIKARU_IPC_H
#define HIKARU_IPC_H

#include "hikaru_core.h"
#include "hikaru_output.h"
#include "hikaru_ipc_wire.h"

#include <stdbool.h>
#include <wayland-server-core.h>

struct hikaru_shell_adapter;

/* One EOF-framed request per connection, with an absolute lifetime bound.
 * "subscribe" is the exception: it keeps the connection and receives one
 * "changed" line whenever Core state changes (several changes in one event
 * loop pass are one line). At most HIKARU_IPC_MAX_SUBSCRIBERS of the
 * HIKARU_IPC_MAX_CLIENTS connections may subscribe. */
#define HIKARU_IPC_MAX_CLIENTS 16
#define HIKARU_IPC_MAX_SUBSCRIBERS 8
#define HIKARU_IPC_MAX_REQUEST 255
#define HIKARU_IPC_TIMEOUT_MS 2000

#define HIKARU_IPC_FLAG_SUBSCRIBE (1 << 26)
#define HIKARU_IPC_FLAG_TERMINAL (1 << 27)
#define HIKARU_IPC_FLAG_STOP (1 << 28)
#define HIKARU_IPC_FLAG_LOCKER (1 << 29)
#define HIKARU_IPC_FLAG_RELOAD (1 << 30)
#define HIKARU_IPC_FLAG_MASK (HIKARU_IPC_FLAG_SUBSCRIBE | HIKARU_IPC_FLAG_TERMINAL | \
    HIKARU_IPC_FLAG_STOP | HIKARU_IPC_FLAG_LOCKER | HIKARU_IPC_FLAG_RELOAD)

typedef void (*hikaru_ipc_hook)(void *data);
typedef bool (*hikaru_ipc_bool_hook)(void *data);

struct hikaru_ipc {
    hikaru_state *core;
    struct hikaru_output_adapter *outputs;
    struct hikaru_shell_adapter *shell;
    struct wl_display *display;
    struct wl_event_source *source;
    struct wl_list clients;
    size_t client_count;
    size_t subscriber_count;
    /* Pending "changed" for subscribers; set once per event loop pass. */
    struct wl_event_source *notify_idle;
    struct wl_listener shell_published;
    struct wl_listener outputs_changed;
    char path[256];
    int fd;
    /* A process in a jail was refused, which goes to the log once. */
    bool jail_refused;
    hikaru_ipc_bool_hook reload;
    hikaru_ipc_hook lock;
    hikaru_ipc_hook terminal;
    void *userdata;
};

bool hikaru_ipc_init(struct hikaru_ipc *ipc, hikaru_state *core,
    struct hikaru_output_adapter *outputs, struct hikaru_shell_adapter *shell,
    struct wl_display *display, const char *socket_name);
void hikaru_ipc_finish(struct hikaru_ipc *ipc);
/* Tell subscribers that state changed, once the current dispatch ends. */
void hikaru_ipc_notify(struct hikaru_ipc *ipc);
int hikaru_ipc_handle_command(hikaru_state *core, struct hikaru_output_adapter *outputs,
    struct hikaru_shell_adapter *shell, const char *command, char *reply, size_t reply_size);

#endif
