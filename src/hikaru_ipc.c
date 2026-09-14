#define _GNU_SOURCE
#include "hikaru_ipc.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static const char *lock_name(enum hikaru_lock_phase phase) {
    switch (phase) {
    case HIKARU_LOCK_NORMAL: return "normal";
    case HIKARU_LOCK_LOCKING: return "locking";
    case HIKARU_LOCK_LOCKED: return "locked";
    case HIKARU_LOCK_UNLOCKING: return "unlocking";
    }
    return "unknown";
}

static const char *mode_name(enum hikaru_input_mode mode) {
    switch (mode) {
    case HIKARU_MODE_NORMAL: return "normal";
    case HIKARU_MODE_MOVE: return "move";
    case HIKARU_MODE_RESIZE: return "resize";
    case HIKARU_MODE_MARK: return "mark";
    case HIKARU_MODE_MARK_JUMP: return "mark-jump";
    case HIKARU_MODE_GROUP: return "group";
    case HIKARU_MODE_SHEET: return "sheet";
    case HIKARU_MODE_WORKSPACE: return "workspace";
    }
    return "unknown";
}

static const char *layout_name(enum hikaru_layout_mode layout) {
    switch (layout) {
    case HIKARU_LAYOUT_SPLIT: return "split";
    case HIKARU_LAYOUT_STACK: return "stack";
    case HIKARU_LAYOUT_FULL: return "full";
    }
    return "unknown";
}

int hikaru_ipc_handle_command(hikaru_state *core, struct hikaru_output_adapter *outputs,
        const char *command, char *reply, size_t reply_size) {
    if (core == NULL || command == NULL || reply == NULL || reply_size < 8) {
        return -1;
    }
    while (*command == ' ') {
        command += 1;
    }
    size_t used = 0;
#define APPEND(...) do { \
        int _n = snprintf(reply + used, reply_size - used, __VA_ARGS__); \
        if (_n < 0 || (size_t)_n >= reply_size - used) return -1; \
        used += (size_t)_n; \
    } while (0)
    if (strcmp(command, "state") == 0) {
        APPEND("name=Hikaru valid=%d lock=%s mode=%s clients=%d surfaces=%d views=%d "
            "outputs=%d workspaces=%d sheets=%d groups=%d marks=%d selection=%d primary=%d\nOK\n",
            hikaru_state_is_valid(core), lock_name(core->lock), mode_name(core->mode),
            core->client_count, core->surface_count, core->view_count, core->output_count,
            core->workspace_count, core->sheet_count, core->group_count, core->mark_count,
            core->selection_client_id, core->primary_selection_client_id);
    } else if (strcmp(command, "outputs") == 0) {
        for (int index = 0; index < core->output_count; ++index) {
            const struct hikaru_output *output = &core->outputs[index];
            struct hikaru_box geometry = {0};
            hikaru_state_output_geometry(core, output->id, &geometry);
            uint64_t submitted = 0, presented = 0, scanout = 0;
            if (outputs != NULL) {
                struct hikaru_output_binding *binding = hikaru_output_binding_from_id(outputs, output->id);
                if (binding != NULL) {
                    submitted = binding->submitted_frames;
                    presented = binding->presented_frames;
                    scanout = binding->scanout_frames;
                }
            }
            APPEND("output id=%d name=%s state=%d %dx%d scale=%.2f workspace=%d logical=%d,%d %dx%d "
                "layout=%d,%d explicit=%d submitted=%llu presented=%llu scanout=%llu\n",
                output->id, output->name, output->state, output->width, output->height, (double)output->scale,
                output->workspace_index, geometry.x, geometry.y, geometry.width, geometry.height,
                output->layout_x, output->layout_y, output->layout_explicit,
                (unsigned long long)submitted, (unsigned long long)presented, (unsigned long long)scanout);
        }
        APPEND("OK\n");
    } else if (strcmp(command, "views") == 0) {
        for (int index = 0; index < core->view_count; ++index) {
            const struct hikaru_view *view = &core->views[index];
            struct hikaru_view_presentation presentation = {0};
            hikaru_state_view_presentation(core, view->id, &presentation);
            const char *content = "none";
            if (view->content_type == 1) content = "photo";
            else if (view->content_type == 2) content = "video";
            else if (view->content_type == 3) content = "game";
            const int scanout_candidate = (view->content_type == 2 || view->content_type == 3) &&
                view->arrangement == HIKARU_ARRANGE_FULLSCREEN;
            APPEND("view id=%d title=%s app=%s mapped=%d focused=%d minimized=%d ws=%d sheet=%d group=%d arrange=%d "
                "geom=%d,%d %dx%d visible=%d content=%s scanout_candidate=%d\n",
                view->id, view->title, view->app_id, view->mapped, view->focused, view->minimized, view->workspace_index,
                view->sheet_index, view->group_id, view->arrangement, presentation.geometry.x,
                presentation.geometry.y, presentation.geometry.width, presentation.geometry.height,
                presentation.visible, content, scanout_candidate);
        }
        APPEND("OK\n");
    } else if (strcmp(command, "focus") == 0) {
        const int view_id = core->focus.view_index >= 0 ? core->views[core->focus.view_index].id : -1;
        APPEND("output=%d workspace=%d sheet=%d view=%d\nOK\n",
            core->focus.output_id, core->focus.workspace_index, core->focus.sheet_index, view_id);
    } else if (strcmp(command, "workspaces") == 0) {
        for (int index = 0; index < core->workspace_count; ++index) {
            APPEND("workspace id=%d name=%s last_sheet=%d\n",
                core->workspaces[index].id, core->workspaces[index].name, core->workspaces[index].last_sheet_index);
        }
        APPEND("OK\n");
    } else if (strcmp(command, "sheets") == 0) {
        for (int index = 0; index < core->sheet_count; ++index) {
            APPEND("sheet id=%d name=%s workspace=%d layout=%s last_view=%d\n",
                core->sheets[index].id, core->sheets[index].name, core->sheets[index].workspace_index,
                layout_name(core->sheets[index].layout), core->sheets[index].last_view_id);
        }
        APPEND("OK\n");
    } else if (strcmp(command, "groups") == 0) {
        for (int index = 0; index < core->group_count; ++index) {
            APPEND("group id=%d name=%s hidden=%d\n",
                core->groups[index].id, core->groups[index].name, core->groups[index].hidden);
        }
        APPEND("OK\n");
    } else if (strcmp(command, "marks") == 0) {
        for (int index = 0; index < core->mark_count; ++index) {
            APPEND("mark name=%s view=%d\n", core->marks[index].name, core->marks[index].view_id);
        }
        APPEND("OK\n");
    } else if (strcmp(command, "input") == 0) {
        APPEND("keyboards=%d pointers=%d touches=%d pointer=%d,%d surface=%d keys=%zu mode=%s grab=%d\nOK\n",
            core->input.keyboard_count, core->input.pointer_count, core->input.touch_count,
            (int)core->input.pointer_x,
            (int)core->input.pointer_y, core->input.pointer_surface_id, core->input.pressed_key_count,
            mode_name(core->mode), core->input.grab_view_id);
    } else if (strcmp(command, "renderer") == 0 || strcmp(command, "damage") == 0) {
        uint64_t submitted = 0, presented = 0, scanout = 0;
        if (outputs != NULL) {
            struct hikaru_output_binding *binding;
            wl_list_for_each(binding, &outputs->outputs, link) {
                submitted += binding->submitted_frames;
                presented += binding->presented_frames;
                scanout += binding->scanout_frames;
            }
        }
        APPEND("submitted=%llu presented=%llu scanout=%llu failed=%d\nOK\n",
            (unsigned long long)submitted, (unsigned long long)presented,
            (unsigned long long)scanout, outputs != NULL && outputs->failed);
    } else if (strcmp(command, "security") == 0) {
        APPEND("lock=%s contents_exposed=%d capture_advertised=%d socket_private=1 sandbox_filter=1\nOK\n",
            lock_name(core->lock), core->security.session_contents_exposed, core->security.capture_advertised);
    } else if (strcmp(command, "lock") == 0) {
        APPEND("OK locker-requested\n");
        return (int)used | HIKARU_IPC_FLAG_LOCKER;
    } else if (strcmp(command, "reload") == 0) {
        APPEND("OK reload-requested\n");
        return (int)used | HIKARU_IPC_FLAG_RELOAD;
    } else {
        APPEND("ERR unknown-command\n");
    }
#undef APPEND
    return (int)used;
}

static int hikaru_ipc_dispatch(int fd, uint32_t mask, void *data) {
    struct hikaru_ipc *ipc = data;
    (void)mask;
    int client = accept(fd, NULL, NULL);
    if (client < 0) {
        return 0;
    }
    struct ucred cred;
    socklen_t cred_len = sizeof(cred);
    if (getsockopt(client, SOL_SOCKET, SO_PEERCRED, &cred, &cred_len) != 0 ||
        cred_len < sizeof(cred) || cred.uid != getuid()) {
        close(client);
        return 0;
    }
    char command[256];
    const ssize_t bytes = recv(client, command, sizeof(command) - 1, 0);
    if (bytes <= 0) {
        close(client);
        return 0;
    }
    command[bytes] = '\0';
    while (bytes > 0 && (command[strlen(command) - 1] == '\n' || command[strlen(command) - 1] == '\r')) {
        command[strlen(command) - 1] = '\0';
    }
    char reply[8192];
    const int result = hikaru_ipc_handle_command(ipc->core, ipc->outputs, command, reply, sizeof(reply));
    if (result < 0) {
        const char error[] = "ERR\n";
        send(client, error, sizeof(error) - 1, MSG_NOSIGNAL);
        close(client);
        return 0;
    }
    const int length = result & ~HIKARU_IPC_FLAG_MASK;
    if (length > 0 && (size_t)length <= sizeof(reply)) {
        send(client, reply, (size_t)length, MSG_NOSIGNAL);
    }
    close(client);
    if ((result & HIKARU_IPC_FLAG_RELOAD) && ipc->reload != NULL) {
        ipc->reload(ipc->userdata);
    }
    if ((result & HIKARU_IPC_FLAG_LOCKER) && ipc->lock != NULL) {
        ipc->lock(ipc->userdata);
    }
    return 0;
}

bool hikaru_ipc_init(struct hikaru_ipc *ipc, hikaru_state *core,
        struct hikaru_output_adapter *outputs, struct wl_display *display, const char *socket_name) {
    *ipc = (struct hikaru_ipc){
        .core = core, .outputs = outputs, .display = display, .fd = -1
    };
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    if (runtime == NULL || socket_name == NULL) {
        return false;
    }
    if (snprintf(ipc->path, sizeof(ipc->path), "%s/hikaru-%s.sock", runtime, socket_name) >= (int)sizeof(ipc->path)) {
        return false;
    }
    unlink(ipc->path);
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) {
        return false;
    }
    struct sockaddr_un address = { .sun_family = AF_UNIX };
    if (strlen(ipc->path) >= sizeof(address.sun_path)) {
        close(fd);
        return false;
    }
    memcpy(address.sun_path, ipc->path, strlen(ipc->path) + 1);
    if (bind(fd, (struct sockaddr *)&address, sizeof(address)) != 0) {
        close(fd);
        unlink(ipc->path);
        return false;
    }
    if (chmod(ipc->path, 0600) != 0) {
        close(fd);
        unlink(ipc->path);
        return false;
    }
    if (listen(fd, 4) != 0) {
        close(fd);
        unlink(ipc->path);
        return false;
    }
    ipc->fd = fd;
    ipc->source = wl_event_loop_add_fd(wl_display_get_event_loop(display), ipc->fd,
        WL_EVENT_READABLE, hikaru_ipc_dispatch, ipc);
    if (ipc->source == NULL) {
        hikaru_ipc_finish(ipc);
        return false;
    }
    fprintf(stderr, "Hikaru: control socket %s\n", ipc->path);
    return true;
}

void hikaru_ipc_finish(struct hikaru_ipc *ipc) {
    if (ipc->source != NULL) {
        wl_event_source_remove(ipc->source);
        ipc->source = NULL;
    }
    if (ipc->fd >= 0) {
        close(ipc->fd);
        ipc->fd = -1;
    }
    if (ipc->path[0] != '\0') {
        unlink(ipc->path);
        ipc->path[0] = '\0';
    }
}
