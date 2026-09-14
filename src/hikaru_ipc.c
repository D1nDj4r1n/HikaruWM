#define _GNU_SOURCE
#include "hikaru_ipc.h"
#include "hikaru_shell.h"
#include "hikaru_xwayland.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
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

static bool ipc_token_is_safe(const char *token) {
    if (token == NULL || token[0] == '\0') {
        return false;
    }
    for (const unsigned char *cursor = (const unsigned char *)token; *cursor != '\0'; ++cursor) {
        if (!(isalnum(*cursor) || *cursor == '-')) {
            return false;
        }
    }
    return true;
}

static bool ipc_parse_count(const char *text, int minimum, int maximum, int *value) {
    if (text == NULL || text[0] == '\0' || value == NULL) {
        return false;
    }
    char *end = NULL;
    const long parsed = strtol(text, &end, 10);
    if (end == text || *end != '\0' || parsed < minimum || parsed > maximum) {
        return false;
    }
    *value = (int)parsed;
    return true;
}

static bool ipc_parse_symbol(const char *text, int *value) {
    if (text == NULL || text[0] == '\0' || text[1] != '\0' || !isalpha((unsigned char)text[0])) {
        return false;
    }
    *value = (int)tolower((unsigned char)text[0]);
    return true;
}

static bool ipc_action_allowed(enum hikaru_action_type type) {
    switch (type) {
    case HIKARU_ACTION_FOCUS_VIEW:
    case HIKARU_ACTION_FOCUS_NEXT:
    case HIKARU_ACTION_FOCUS_PREVIOUS:
    case HIKARU_ACTION_CLOSE:
    case HIKARU_ACTION_STOP:
    case HIKARU_ACTION_TERMINAL:
    case HIKARU_ACTION_WORKSPACE:
    case HIKARU_ACTION_SHEET:
    case HIKARU_ACTION_MOVE_SHEET:
    case HIKARU_ACTION_MOVE_WORKSPACE:
    case HIKARU_ACTION_MOVE_OUTPUT:
    case HIKARU_ACTION_MARK_SET:
    case HIKARU_ACTION_MARK_JUMP:
    case HIKARU_ACTION_MARK_CLEAR:
    case HIKARU_ACTION_GROUP_ASSIGN:
    case HIKARU_ACTION_GROUP_TOGGLE:
    case HIKARU_ACTION_LAYOUT_CYCLE:
    case HIKARU_ACTION_TOGGLE_FLOAT:
    case HIKARU_ACTION_MAXIMIZE:
    case HIKARU_ACTION_FULLSCREEN:
    case HIKARU_ACTION_MINIMIZE:
        return true;
    default:
        return false;
    }
}

static bool ipc_parse_user_action(const char *verb, const char *argument, struct hikaru_action *action) {
    if (!ipc_token_is_safe(verb) || (argument != NULL && !ipc_token_is_safe(argument))) {
        return false;
    }
    *action = (struct hikaru_action){0};
    if (strcmp(verb, "mark-set") == 0 || strcmp(verb, "mark-jump") == 0 ||
        strcmp(verb, "mark-clear") == 0 || strcmp(verb, "group-assign") == 0 ||
        strcmp(verb, "group-toggle") == 0) {
        if (strcmp(verb, "group-toggle") == 0 && argument == NULL) {
            action->type = HIKARU_ACTION_GROUP_TOGGLE;
            return true;
        }
        if (!ipc_parse_symbol(argument, &action->target_id)) {
            return false;
        }
        if (strcmp(verb, "mark-set") == 0) action->type = HIKARU_ACTION_MARK_SET;
        else if (strcmp(verb, "mark-jump") == 0) action->type = HIKARU_ACTION_MARK_JUMP;
        else if (strcmp(verb, "mark-clear") == 0) action->type = HIKARU_ACTION_MARK_CLEAR;
        else if (strcmp(verb, "group-assign") == 0) action->type = HIKARU_ACTION_GROUP_ASSIGN;
        else action->type = HIKARU_ACTION_GROUP_TOGGLE;
        return true;
    }
    if (strcmp(verb, "sheet") == 0 || strcmp(verb, "workspace") == 0 ||
        strcmp(verb, "move-sheet") == 0 || strcmp(verb, "move-workspace") == 0) {
        int ordinal = 0;
        if (!ipc_parse_count(argument, 1, 9, &ordinal)) {
            return false;
        }
        action->target_id = ordinal - 1;
        if (strcmp(verb, "sheet") == 0) action->type = HIKARU_ACTION_SHEET;
        else if (strcmp(verb, "workspace") == 0) action->type = HIKARU_ACTION_WORKSPACE;
        else if (strcmp(verb, "move-sheet") == 0) action->type = HIKARU_ACTION_MOVE_SHEET;
        else action->type = HIKARU_ACTION_MOVE_WORKSPACE;
        return true;
    }
    if (strcmp(verb, "focus-view") == 0) {
        if (!ipc_parse_count(argument, 0, INT_MAX - 1, &action->target_id)) {
            return false;
        }
        action->type = HIKARU_ACTION_FOCUS_VIEW;
        return true;
    }
    if (argument != NULL) {
        return false;
    }
    if (!hikaru_action_parse(verb, action) || !ipc_action_allowed(action->type)) {
        return false;
    }
    return true;
}

static const char *client_phase_name(enum hikaru_client_phase phase) {
    switch (phase) {
    case HIKARU_CLIENT_CONNECTING: return "connecting";
    case HIKARU_CLIENT_CONNECTED: return "connected";
    case HIKARU_CLIENT_SURFACES_CREATED: return "surfaces-created";
    case HIKARU_CLIENT_MAPPED: return "mapped";
    case HIKARU_CLIENT_ACTIVE: return "active";
    case HIKARU_CLIENT_UNMAPPING: return "unmapping";
    case HIKARU_CLIENT_DESTROYING: return "destroying";
    case HIKARU_CLIENT_DESTROYED: return "destroyed";
    }
    return "unknown";
}

static const char *surface_role_name(enum hikaru_surface_role role) {
    switch (role) {
    case HIKARU_SURFACE_NONE: return "none";
    case HIKARU_SURFACE_TOPLEVEL: return "toplevel";
    case HIKARU_SURFACE_POPUP: return "popup";
    case HIKARU_SURFACE_SUBSURFACE: return "subsurface";
    }
    return "unknown";
}

static const char *surface_phase_name(enum hikaru_surface_phase phase) {
    switch (phase) {
    case HIKARU_SURFACE_CREATED: return "created";
    case HIKARU_SURFACE_MAPPED: return "mapped";
    case HIKARU_SURFACE_UNMAPPED: return "unmapped";
    }
    return "unknown";
}

static bool ipc_set_output_enabled(hikaru_state *core, struct hikaru_output_adapter *outputs,
        int output_id, bool enabled) {
    const int index = hikaru_state_output_index_from_id(core, output_id);
    if (index < 0) {
        return false;
    }
    struct hikaru_output_config config = {
        .width = core->outputs[index].width,
        .height = core->outputs[index].height,
        .refresh_mhz = core->outputs[index].refresh_mhz,
        .scale = core->outputs[index].scale,
        .transform = core->outputs[index].transform,
        .enabled = enabled,
        .x = core->outputs[index].layout_x,
        .y = core->outputs[index].layout_y,
        .custom_position = core->outputs[index].layout_explicit
    };
    struct hikaru_change_set changes;
    if (!hikaru_state_prepare_output(core, output_id, &config, &changes)) {
        return false;
    }
    if (changes.flags == 0) {
        return true;
    }
    if (outputs != NULL) {
        return hikaru_output_reconcile(outputs, &changes);
    }
    return hikaru_state_finish_output(core, &changes, true);
}

int hikaru_ipc_handle_command(hikaru_state *core, struct hikaru_output_adapter *outputs,
        struct hikaru_shell_adapter *shell, const char *command, char *reply, size_t reply_size) {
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
            APPEND("output id=%d name=%s state=%d enabled=%d %dx%d scale=%.2f workspace=%d logical=%d,%d %dx%d "
                "layout=%d,%d explicit=%d submitted=%llu presented=%llu scanout=%llu\n",
                output->id, output->name, output->state,
                output->state == HIKARU_OUTPUT_ACTIVE, output->width, output->height, (double)output->scale,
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
    } else if (strcmp(command, "clients") == 0) {
        for (int index = 0; index < core->client_count; ++index) {
            APPEND("client id=%d phase=%s\n",
                core->clients[index].id, client_phase_name(core->clients[index].phase));
        }
        APPEND("OK\n");
    } else if (strcmp(command, "surfaces") == 0) {
        for (int index = 0; index < core->surface_count; ++index) {
            const struct hikaru_surface_node *surface = &core->surfaces[index];
            APPEND("surface id=%d client=%d parent=%d role=%s phase=%s\n",
                surface->id, surface->client_id, surface->parent_id,
                surface_role_name(surface->role), surface_phase_name(surface->phase));
        }
        APPEND("OK\n");
    } else if (strcmp(command, "input") == 0) {
        APPEND("keyboards=%d pointers=%d touches=%d pointer=%d,%d surface=%d keys=%zu mode=%s grab=%d shortcut_inhibit=%d ime=%d ime_grab=%d\nOK\n",
            core->input.keyboard_count, core->input.pointer_count, core->input.touch_count,
            (int)core->input.pointer_x,
            (int)core->input.pointer_y, core->input.pointer_surface_id, core->input.pressed_key_count,
            mode_name(core->mode), core->input.grab_view_id,
            hikaru_shell_shortcuts_inhibited(shell),
            hikaru_shell_input_method_bound(shell),
            hikaru_shell_im_keyboard_grab(shell) != NULL);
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
        APPEND("lock=%s contents_exposed=%d capture_advertised=%d socket_private=1 sandbox_filter=1 xwayland=%s\nOK\n",
            lock_name(core->lock), core->security.session_contents_exposed, core->security.capture_advertised,
            hikaru_xwayland_status(shell != NULL ? shell->xwayland : NULL));
    } else if (strcmp(command, "lock") == 0) {
        APPEND("OK locker-requested\n");
        return (int)used | HIKARU_IPC_FLAG_LOCKER;
    } else if (strcmp(command, "reload") == 0) {
        APPEND("OK reload-requested\n");
        return (int)used | HIKARU_IPC_FLAG_RELOAD;
    } else if (strncmp(command, "action", 6) == 0 && (command[6] == '\0' || command[6] == ' ')) {
        const char *rest = command + 6;
        while (*rest == ' ') {
            rest += 1;
        }
        char verb[64];
        char argument[64];
        char extra[8];
        argument[0] = '\0';
        int matched = sscanf(rest, "%63s %63s %7s", verb, argument, extra);
        if (matched < 1 || matched > 2) {
            APPEND("ERR unknown-action\n");
        } else {
            struct hikaru_action parsed;
            const char *arg = matched == 2 ? argument : NULL;
            if (!ipc_parse_user_action(verb, arg, &parsed)) {
                APPEND("ERR unknown-action\n");
            } else {
                struct hikaru_change_set changes;
                if (!hikaru_state_apply_action(core, &parsed, &changes)) {
                    APPEND("ERR action-rejected\n");
                } else {
                    if (shell != NULL) {
                        hikaru_shell_reconcile(shell, &changes);
                    }
                    int flags = 0;
                    if (changes.flags & HIKARU_CHANGE_STOP) {
                        flags |= HIKARU_IPC_FLAG_STOP;
                    }
                    if (changes.flags & HIKARU_CHANGE_TERMINAL) {
                        flags |= HIKARU_IPC_FLAG_TERMINAL;
                    }
                    APPEND("OK action=%s target=%d\n", verb, parsed.target_id);
                    return (int)used | flags;
                }
            }
        }
    } else if (strncmp(command, "output-disable", 14) == 0 || strncmp(command, "output-enable", 13) == 0) {
        const bool enable = strncmp(command, "output-enable", 13) == 0;
        const char *rest = command + (enable ? 13 : 14);
        while (*rest == ' ') {
            rest += 1;
        }
        char identity[64];
        char extra[8];
        int output_id = -1;
        const int matched = sscanf(rest, "%63s %7s", identity, extra);
        if (matched != 1 || !ipc_parse_count(identity, 0, INT_MAX - 1, &output_id)) {
            APPEND("ERR unknown-output\n");
        } else if (core->lock != HIKARU_LOCK_NORMAL) {
            APPEND("ERR action-rejected\n");
        } else if (!ipc_set_output_enabled(core, outputs, output_id, enable)) {
            APPEND("ERR output-rejected\n");
        } else {
            APPEND("OK output-%s id=%d\n", enable ? "enable" : "disable", output_id);
        }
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
    int result = hikaru_ipc_handle_command(ipc->core, ipc->outputs, ipc->shell, command, reply, sizeof(reply));
    if (result < 0) {
        const char error[] = "ERR\n";
        send(client, error, sizeof(error) - 1, MSG_NOSIGNAL);
        close(client);
        return 0;
    }
    if ((result & HIKARU_IPC_FLAG_RELOAD) && ipc->reload != NULL) {
        if (!ipc->reload(ipc->userdata)) {
            const int written = snprintf(reply, sizeof(reply), "ERR reload-rejected\n");
            result = written < 0 ? -1 : written;
        } else {
            const int written = snprintf(reply, sizeof(reply), "OK reload-applied\n");
            result = written < 0 ? -1 : written;
        }
        if (result < 0) {
            const char error[] = "ERR\n";
            send(client, error, sizeof(error) - 1, MSG_NOSIGNAL);
            close(client);
            return 0;
        }
    }
    const int length = result & ~HIKARU_IPC_FLAG_MASK;
    if (length > 0 && (size_t)length <= sizeof(reply)) {
        send(client, reply, (size_t)length, MSG_NOSIGNAL);
    }
    close(client);
    if ((result & HIKARU_IPC_FLAG_LOCKER) && ipc->lock != NULL) {
        ipc->lock(ipc->userdata);
    }
    if ((result & HIKARU_IPC_FLAG_TERMINAL) && ipc->terminal != NULL) {
        ipc->terminal(ipc->userdata);
    }
    if ((result & HIKARU_IPC_FLAG_STOP) && ipc->display != NULL) {
        wl_display_terminate(ipc->display);
    }
    return 0;
}

bool hikaru_ipc_init(struct hikaru_ipc *ipc, hikaru_state *core,
        struct hikaru_output_adapter *outputs, struct hikaru_shell_adapter *shell,
        struct wl_display *display, const char *socket_name) {
    *ipc = (struct hikaru_ipc){
        .core = core, .outputs = outputs, .shell = shell, .display = display, .fd = -1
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
