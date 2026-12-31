/* Local control socket. Same user only. Commands are a fixed list.
 * action cannot run a shell. See docs/ARC/INTERN-READING.md section 3 step 18.
 */
#define _GNU_SOURCE
#include "hikaru_ipc.h"
#include "hikaru_jail.h"
#include "hikaru_lock.h"
#include "hikaru_peer.h"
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
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_seat.h>

_Static_assert(HIKARU_MAX_VIEWS * (6 * HIKARU_TITLE_LEN + 512 + 3 * HIKARU_NAME_LEN + 32) < HIKARU_IPC_REPLY_CAPACITY,
    "view snapshots must fit the IPC wire bound");
_Static_assert(HIKARU_MAX_SURFACES * 128 < HIKARU_IPC_REPLY_CAPACITY,
    "surface snapshots must fit the IPC wire bound");
_Static_assert(HIKARU_MAX_OUTPUTS * (HIKARU_OUTPUT_MAX_MODES * 96 + 256) < HIKARU_IPC_REPLY_CAPACITY,
    "mode lists must fit the IPC wire bound");
_Static_assert(3 * HIKARU_OUTPUT_HARDWARE_TEXT_LEN < 3 * HIKARU_TITLE_LEN,
    "monitor make and model fit the token buffers");

/* Same user, and not from a jail: a program there may run with the same uid,
 * and whoever controls Hikaru controls the session. */
static bool ipc_peer_is_welcome(struct hikaru_ipc *ipc, int fd) {
    uid_t uid = 0;
    pid_t pid = 0;
    char jail[HIKARU_NAME_LEN];
    if (!hikaru_peer_credentials(fd, &uid, &pid) || uid != getuid()) {
        return false;
    }
    if (hikaru_peer_place(pid, jail) == HIKARU_PEER_HERE) {
        return true;
    }
    if (!ipc->jail_refused) {
        ipc->jail_refused = true;
        fprintf(stderr, "Hikaru: refused the control socket to process %ld, in a jail or gone\n", (long)pid);
    }
    return false;
}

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
    case HIKARU_MODE_OVERVIEW: return "overview";
    }
    return "unknown";
}

/* The words hikaru.conf's output transform takes. */
static const char *transform_name(enum hikaru_output_transform transform) {
    switch (transform) {
    case HIKARU_TRANSFORM_NORMAL: return "normal";
    case HIKARU_TRANSFORM_90: return "90";
    case HIKARU_TRANSFORM_180: return "180";
    case HIKARU_TRANSFORM_270: return "270";
    case HIKARU_TRANSFORM_FLIPPED: return "flipped";
    case HIKARU_TRANSFORM_FLIPPED_90: return "flipped-90";
    case HIKARU_TRANSFORM_FLIPPED_180: return "flipped-180";
    case HIKARU_TRANSFORM_FLIPPED_270: return "flipped-270";
    }
    return "unknown";
}

/* How the picture stands on the desk once rotated: wider than tall is
 * landscape, taller than wide is portrait. Scale does not change it. */
static const char *orientation_name(const struct hikaru_output *output) {
    int width = output->width;
    int height = output->height;
    switch (output->transform) {
    case HIKARU_TRANSFORM_90:
    case HIKARU_TRANSFORM_270:
    case HIKARU_TRANSFORM_FLIPPED_90:
    case HIKARU_TRANSFORM_FLIPPED_270:
        width = output->height;
        height = output->width;
        break;
    default:
        break;
    }
    if (width <= 0 || height <= 0) {
        return "unknown";
    }
    return width > height ? "landscape" : width < height ? "portrait" : "square";
}

static const char *layout_name(enum hikaru_layout_mode layout) {
    switch (layout) {
    case HIKARU_LAYOUT_SPLIT: return "split";
    case HIKARU_LAYOUT_STACK: return "stack";
    case HIKARU_LAYOUT_FULL: return "full";
    case HIKARU_LAYOUT_GRID: return "grid";
    case HIKARU_LAYOUT_SCROLL: return "scroll";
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

/* Percent-encodes a Core-owned, client-controlled string (title, app_id, name) so it
 * fits as one space-delimited key=value token in the line-oriented IPC reply: every
 * byte outside printable non-space ASCII, plus '%', '=' and '\\', becomes %XX. redact
 * suppresses the content entirely for callers that only want structure, not values. */
static const char *ipc_token(char *buffer, const char *source, size_t source_size, bool redact) {
    if (redact) {
        return "[redacted]";
    }
    static const char hex_digits[] = "0123456789ABCDEF";
    const size_t length = strnlen(source, source_size);
    size_t used = 0;
    for (size_t index = 0; index < length; ++index) {
        const unsigned char byte = (unsigned char)source[index];
        if (byte > ' ' && byte < 0x7f && byte != '%' && byte != '=' && byte != '\\') {
            buffer[used++] = (char)byte;
        } else {
            buffer[used++] = '%';
            buffer[used++] = hex_digits[byte >> 4];
            buffer[used++] = hex_digits[byte & 0x0f];
        }
    }
    buffer[used] = '\0';
    return buffer;
}

/* A jail and the color of its frame at the end of a line, as NAME= and
 * NAME_color=, or both empty: this system. */
static void jail_fields(char out[HIKARU_NAME_LEN * 3 + 64], const char *name, const hikaru_state *core,
        const char *jail, bool redact) {
    char token[HIKARU_NAME_LEN * 3 + 1];
    if (jail == NULL || jail[0] == '\0') {
        snprintf(out, HIKARU_NAME_LEN * 3 + 64, "%s= %s_color=", name, name);
        return;
    }
    const struct hikaru_color color = hikaru_state_jail_color(core, jail);
    snprintf(out, HIKARU_NAME_LEN * 3 + 64, "%s=%s %s_color=%02x%02x%02x", name,
        ipc_token(token, jail, HIKARU_NAME_LEN, redact), name, color.r, color.g, color.b);
}

static const char *carry_name(enum hikaru_carry_phase phase) {
    switch (phase) {
    case HIKARU_CARRY_NONE: return "none";
    case HIKARU_CARRY_TAKING: return "taking";
    case HIKARU_CARRY_TAKEN: return "taken";
    case HIKARU_CARRY_GIVEN: return "given";
    }
    return "unknown";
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
    case HIKARU_ACTION_FOCUS_DIR:
    case HIKARU_ACTION_FOCUS_URGENT:
    case HIKARU_ACTION_FOCUS_BACK:
    case HIKARU_ACTION_WORKSPACE_BACK:
    case HIKARU_ACTION_FOCUS_OUTPUT:
    case HIKARU_ACTION_MOVE_DIR:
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
    case HIKARU_ACTION_GROUP_NEXT:
    case HIKARU_ACTION_GROUP_ONLY:
    case HIKARU_ACTION_GROUP_CONSUME:
    case HIKARU_ACTION_SHEET_NEXT:
    case HIKARU_ACTION_SHEET_PREVIOUS:
    case HIKARU_ACTION_WORKSPACE_NEXT:
    case HIKARU_ACTION_WORKSPACE_PREVIOUS:
    case HIKARU_ACTION_LAYOUT_CYCLE:
    case HIKARU_ACTION_LAYOUT:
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
        const int maximum = (strcmp(verb, "sheet") == 0 || strcmp(verb, "move-sheet") == 0) ?
            HIKARU_MAX_SHEETS_PER_WORKSPACE : HIKARU_MAX_WORKSPACES;
        if (!ipc_parse_count(argument, 1, maximum, &ordinal)) {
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
        .custom_position = core->outputs[index].layout_explicit,
        .adaptive_sync = core->outputs[index].adaptive_sync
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

static bool ipc_restore_output_power(hikaru_state *core, struct hikaru_output_adapter *outputs,
        const int *ids, const bool *previous, int count) {
    for (int index = 0; index < count; ++index) {
        struct hikaru_change_set changes;
        if (!hikaru_state_set_output_power(core, ids[index], previous[index], &changes)) {
            return false;
        }
        if (changes.flags == 0) {
            continue;
        }
        if (outputs != NULL && !hikaru_output_reconcile(outputs, &changes)) {
            return false;
        }
    }
    return true;
}

static bool ipc_set_outputs_power(hikaru_state *core, struct hikaru_output_adapter *outputs, bool powered) {
    int ids[HIKARU_MAX_OUTPUTS];
    bool previous[HIKARU_MAX_OUTPUTS];
    int count = 0;
    for (int index = 0; index < core->output_count; ++index) {
        const struct hikaru_output *output = &core->outputs[index];
        struct hikaru_change_set changes;
        if (count == HIKARU_MAX_OUTPUTS) {
            return false;
        }
        ids[count] = output->id;
        previous[count] = output->powered;
        if (!hikaru_state_set_output_power(core, output->id, powered, &changes)) {
            ipc_restore_output_power(core, outputs, ids, previous, count);
            return false;
        }
        count += 1;
        if (changes.flags == 0) {
            continue;
        }
        if (outputs != NULL && !hikaru_output_reconcile(outputs, &changes)) {
            ipc_restore_output_power(core, outputs, ids, previous, count - 1);
            return false;
        }
    }
    return hikaru_state_is_valid(core);
}

int hikaru_ipc_handle_command(hikaru_state *core, struct hikaru_output_adapter *outputs,
        struct hikaru_shell_adapter *shell, const char *command, char *reply, size_t reply_size) {
    if (core == NULL || command == NULL || reply == NULL || reply_size < 8) {
        return -1;
    }
    while (*command == ' ') {
        command += 1;
    }
    const bool redact = strncmp(command, "redacted ", 9) == 0;
    if (redact) {
        command += 9;
    }
    char token[3 * HIKARU_TITLE_LEN + 1];
    char app[3 * HIKARU_TITLE_LEN + 1];
    char extra[3 * HIKARU_TITLE_LEN + 1];
    size_t used = 0;
#define APPEND(...) do { \
        int _n = snprintf(reply + used, reply_size - used, __VA_ARGS__); \
        if (_n < 0 || (size_t)_n >= reply_size - used) return -1; \
        used += (size_t)_n; \
    } while (0)
    if (redact && (strcmp(command, "lock") == 0 || strcmp(command, "reload") == 0 ||
            (strncmp(command, "action", 6) == 0 && (command[6] == '\0' || command[6] == ' ')) ||
            strncmp(command, "output-disable", 14) == 0 || strncmp(command, "output-enable", 13) == 0 ||
            (strncmp(command, "output-power", 12) == 0 && (command[12] == '\0' || command[12] == ' ')))) {
        APPEND("ERR redacted-inspection-only\n");
        return (int)used;
    }
    if (strcmp(command, "subscribe") == 0) {
        /* No state in the stream itself: a subscriber asks again on each
         * "changed", with the same commands and redaction as anyone. */
        APPEND("OK subscribed\n");
        return (int)used | HIKARU_IPC_FLAG_SUBSCRIBE;
    } else if (strcmp(command, "state") == 0) {
        char from[HIKARU_NAME_LEN * 3 + 64];
        jail_fields(from, "carry_from", core, core->carry.from, redact);
        APPEND("name=Hikaru valid=%d lock=%s mode=%s clients=%d surfaces=%d views=%d "
            "outputs=%d workspaces=%d sheets=%d groups=%d marks=%d selection=%d primary=%d "
            "carry=%s carry_length=%d %s\nOK\n",
            hikaru_state_is_valid(core), lock_name(core->lock), mode_name(core->mode),
            core->client_count, core->surface_count, core->view_count, core->output_count,
            core->workspace_count, core->sheet_count, core->group_count, core->mark_count,
            hikaru_state_selection_owner(core, HIKARU_SELECTION_CLIPBOARD, hikaru_state_focus_jail(core)),
            hikaru_state_selection_owner(core, HIKARU_SELECTION_PRIMARY, hikaru_state_focus_jail(core)),
            /* It could be a password: a report for others has no length. */
            carry_name(core->carry.phase), redact ? 0 : core->carry.length, from);
    } else if (strcmp(command, "outputs") == 0) {
        for (int index = 0; index < core->output_count; ++index) {
            const struct hikaru_output *output = &core->outputs[index];
            struct hikaru_box geometry = {0};
            hikaru_state_output_geometry(core, output->id, &geometry);
            uint64_t submitted = 0, presented = 0, scanout = 0;
            struct hikaru_output_hardware hardware = {0};
            hikaru_output_hardware_info(outputs, output->id, &hardware);
            if (outputs != NULL) {
                struct hikaru_output_binding *binding = hikaru_output_binding_from_id(outputs, output->id);
                if (binding != NULL) {
                    submitted = binding->submitted_frames;
                    presented = binding->presented_frames;
                    scanout = binding->scanout_frames;
                }
            }
            APPEND("output id=%d name=%s state=%d enabled=%d powered=%d %dx%d scale=%.2f workspace=%d logical=%d,%d %dx%d "
                "layout=%d,%d explicit=%d submitted=%llu presented=%llu scanout=%llu",
                output->id, ipc_token(token, output->name, sizeof(output->name), redact), output->state,
                output->state == HIKARU_OUTPUT_ACTIVE, output->powered ? 1 : 0, output->width, output->height, (double)output->scale,
                output->workspace_index, geometry.x, geometry.y, geometry.width, geometry.height,
                output->layout_x, output->layout_y, output->layout_explicit,
                (unsigned long long)submitted, (unsigned long long)presented, (unsigned long long)scanout);
            /* Added at the end so readers of the fields above keep working. */
            const int refresh = output->refresh_mhz > 0 ? output->refresh_mhz : 0;
            APPEND(" refresh=%d.%03d transform=%s orientation=%s adaptive-sync=%d adaptive-sync-supported=%d "
                "make=%s model=%s serial=%s physical=%dx%dmm\n",
                refresh / 1000, refresh % 1000, transform_name(output->transform), orientation_name(output),
                output->adaptive_sync ? 1 : 0, hardware.adaptive_sync_supported ? 1 : 0,
                ipc_token(token, hardware.make, sizeof(hardware.make), redact),
                ipc_token(app, hardware.model, sizeof(hardware.model), redact),
                ipc_token(extra, output->serial, sizeof(output->serial), redact),
                hardware.physical_width_mm, hardware.physical_height_mm);
        }
        APPEND("OK\n");
    } else if (strcmp(command, "modes") == 0) {
        struct hikaru_output_mode_info modes[HIKARU_OUTPUT_MAX_MODES];
        for (int index = 0; index < core->output_count; ++index) {
            const struct hikaru_output *output = &core->outputs[index];
            int total = outputs != NULL ?
                hikaru_output_mode_list(outputs, output->id, modes, HIKARU_OUTPUT_MAX_MODES) : 0;
            if (total < 0) {
                total = 0;
            }
            const int listed = total < HIKARU_OUTPUT_MAX_MODES ? total : HIKARU_OUTPUT_MAX_MODES;
            APPEND("modes output=%d name=%s count=%d listed=%d\n", output->id,
                ipc_token(token, output->name, sizeof(output->name), redact), total, listed);
            for (int mode = 0; mode < listed; ++mode) {
                const int refresh = modes[mode].refresh_mhz > 0 ? modes[mode].refresh_mhz : 0;
                APPEND("mode output=%d %dx%d refresh=%d.%03d preferred=%d current=%d\n", output->id,
                    modes[mode].width, modes[mode].height, refresh / 1000, refresh % 1000,
                    modes[mode].preferred ? 1 : 0, modes[mode].current ? 1 : 0);
            }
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
            char jail[HIKARU_NAME_LEN * 3 + 64];
            jail_fields(jail, "jail", core, hikaru_state_view_jail(core, view->id), redact);
            APPEND("view id=%d title=%s app=%s mapped=%d focused=%d minimized=%d ws=%d sheet=%d group=%d arrange=%d "
                "geom=%d,%d %dx%d visible=%d content=%s scanout_candidate=%d scratch=%d scratch_member=%d %s\n",
                view->id, ipc_token(token, view->title, sizeof(view->title), redact),
                ipc_token(app, view->app_id, sizeof(view->app_id), redact),
                view->mapped, view->focused, view->minimized, view->workspace_index,
                view->sheet_index, view->group_id, view->arrangement, presentation.geometry.x,
                presentation.geometry.y, presentation.geometry.width, presentation.geometry.height,
                presentation.visible, content, scanout_candidate, view->scratchpad_stashed ? 1 : 0,
                view->scratchpad_member ? 1 : 0, jail);
        }
        APPEND("OK\n");
    } else if (strcmp(command, "focus") == 0) {
        const int view_id = core->focus.view_index >= 0 ? core->views[core->focus.view_index].id : -1;
        APPEND("output=%d workspace=%d sheet=%d view=%d back=%d workspace_back=%d\nOK\n",
            core->focus.output_id, core->focus.workspace_index, core->focus.sheet_index, view_id,
            core->focus_return_id, core->workspace_return_index);
    } else if (strcmp(command, "workspaces") == 0) {
        for (int index = 0; index < core->workspace_count; ++index) {
            APPEND("workspace id=%d name=%s last_sheet=%d\n",
                core->workspaces[index].id,
                ipc_token(token, core->workspaces[index].name, sizeof(core->workspaces[index].name), redact),
                core->workspaces[index].last_sheet_index);
        }
        APPEND("OK\n");
    } else if (strcmp(command, "sheets") == 0) {
        for (int index = 0; index < core->sheet_count; ++index) {
            APPEND("sheet id=%d name=%s workspace=%d layout=%s last_view=%d\n",
                core->sheets[index].id,
                ipc_token(token, core->sheets[index].name, sizeof(core->sheets[index].name), redact),
                core->sheets[index].workspace_index,
                layout_name(core->sheets[index].layout), core->sheets[index].last_view_id);
        }
        APPEND("OK\n");
    } else if (strcmp(command, "groups") == 0) {
        for (int index = 0; index < core->group_count; ++index) {
            APPEND("group id=%d name=%s hidden=%d\n",
                core->groups[index].id,
                ipc_token(token, core->groups[index].name, sizeof(core->groups[index].name), redact),
                core->groups[index].hidden);
        }
        APPEND("OK\n");
    } else if (strcmp(command, "marks") == 0) {
        for (int index = 0; index < core->mark_count; ++index) {
            APPEND("mark name=%s view=%d\n",
                ipc_token(token, core->marks[index].name, sizeof(core->marks[index].name), redact),
                core->marks[index].view_id);
        }
        APPEND("OK\n");
    } else if (strcmp(command, "clients") == 0) {
        for (int index = 0; index < core->client_count; ++index) {
            char jail[HIKARU_NAME_LEN * 3 + 64];
            jail_fields(jail, "jail", core, hikaru_state_client_jail(core, core->clients[index].id), redact);
            APPEND("client id=%d phase=%s %s\n",
                core->clients[index].id, client_phase_name(core->clients[index].phase), jail);
        }
        APPEND("OK\n");
    } else if (strcmp(command, "jails") == 0) {
        for (int index = 0; index < core->jail_count; ++index) {
            const char *name = core->jails[index].name;
            const char *path = hikaru_jails_path(shell != NULL ? shell->jails : NULL, name);
            char fields[HIKARU_NAME_LEN * 3 + 64];
            int clients = 0, views = 0;
            for (int other = 0; other < core->client_count; ++other) {
                const char *jail = hikaru_state_client_jail(core, core->clients[other].id);
                clients += jail != NULL && strcmp(jail, name) == 0 ? 1 : 0;
            }
            for (int other = 0; other < core->view_count; ++other) {
                const char *jail = hikaru_state_view_jail(core, core->views[other].id);
                views += jail != NULL && strcmp(jail, name) == 0 ? 1 : 0;
            }
            jail_fields(fields, "jail", core, name, redact);
            APPEND("%s clients=%d views=%d socket=%s\n", fields, clients, views,
                path != NULL ? ipc_token(token, path, strlen(path), redact) : "");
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
        APPEND("keyboards=%d pointers=%d touches=%d pointer=%d,%d surface=%d keys=%zu mode=%s grab=%d shortcut_inhibit=%d ime=%d ime_grab=%d",
            core->input.keyboard_count, core->input.pointer_count, core->input.touch_count,
            (int)core->input.pointer_x,
            (int)core->input.pointer_y, core->input.pointer_surface_id, core->input.pressed_key_count,
            mode_name(core->mode), core->input.grab_view_id,
            hikaru_shell_shortcuts_inhibited(shell),
            hikaru_shell_input_method_bound(shell),
            hikaru_shell_im_keyboard_grab(shell) != NULL);
        /* Added at the end so readers of the fields above keep working. */
        struct wlr_keyboard *keyboard = shell != NULL ? wlr_seat_get_keyboard(shell->seat) : NULL;
        const uint32_t held = keyboard != NULL ? wlr_keyboard_get_modifiers(keyboard) : 0;
        APPEND(" modifiers=%s%s%s%s%s\nOK\n", held & WLR_MODIFIER_LOGO ? "+Super" : "",
            held & WLR_MODIFIER_CTRL ? "+Ctrl" : "", held & WLR_MODIFIER_ALT ? "+Alt" : "",
            held & WLR_MODIFIER_SHIFT ? "+Shift" : "",
            (held & (WLR_MODIFIER_LOGO | WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT | WLR_MODIFIER_SHIFT)) == 0 ? "none" : "");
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
        const bool with_gpu = outputs != NULL && outputs->renderer != NULL &&
            !wlr_renderer_is_pixman(outputs->renderer);
        APPEND("submitted=%llu presented=%llu scanout=%llu failed=%d drawing=%s gpu_resets=%u\nOK\n",
            (unsigned long long)submitted, (unsigned long long)presented,
            (unsigned long long)scanout, outputs != NULL && outputs->failed,
            with_gpu ? "gpu" : "software", outputs != NULL ? outputs->renderer_changes : 0);
    } else if (strcmp(command, "security") == 0) {
        APPEND("lock=%s locker=%d contents_exposed=%d capture_advertised=%d screencopy=controlled socket_private=1 sandbox_filter=1 xwayland=%s"
            " idle_lock=%d idle_lock_limit=%d idle_inhibited=%d capture=%s jails=%d\nOK\n",
            lock_name(core->lock), shell != NULL && hikaru_lock_has_client(shell->lock),
            core->security.session_contents_exposed, core->security.capture_advertised,
            hikaru_xwayland_status(shell != NULL ? shell->xwayland : NULL),
            core->idle.lock_after, core->idle.lock_limit, core->idle.inhibited,
            core->security.capture == HIKARU_CAPTURE_ANY ? "any" :
                core->security.capture == HIKARU_CAPTURE_COMMANDS ? "commands" : "off",
            core->jail_count);
    } else if (strcmp(command, "lock") == 0) {
        const char *missing = shell != NULL && shell->lock != NULL && !hikaru_lock_has_client(shell->lock) ?
            hikaru_lock_missing_program(shell->lock) : NULL;
        if (missing != NULL) {
            APPEND("ERR no-locker %s\n", missing);
            return (int)used;
        }
        APPEND("OK locker-requested\n");
        return (int)used | HIKARU_IPC_FLAG_LOCKER;
    } else if (strcmp(command, "reload") == 0) {
        /* The configuration names the next locker. */
        if (core->lock != HIKARU_LOCK_NORMAL) {
            APPEND("ERR reload-locked\n");
            return (int)used;
        }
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
    } else if (strncmp(command, "output-power", 12) == 0 && (command[12] == '\0' || command[12] == ' ')) {
        const char *rest = command + 12;
        char mode[16];
        char extra[8];
        while (*rest == ' ') {
            rest += 1;
        }
        const int matched = sscanf(rest, "%15s %7s", mode, extra);
        const bool enable = matched == 1 && strcmp(mode, "on") == 0;
        const bool disable = matched == 1 && strcmp(mode, "off") == 0;
        if (!enable && !disable) {
            APPEND("ERR unknown-output-power\n");
        } else if (!ipc_set_outputs_power(core, outputs, enable)) {
            APPEND("ERR output-rejected\n");
        } else {
            APPEND("OK output-power %s count=%d\n", enable ? "on" : "off", core->output_count);
        }
    } else {
        APPEND("ERR unknown-command\n");
    }
#undef APPEND
    return (int)used;
}

struct hikaru_ipc_client {
    struct hikaru_ipc *ipc;
    struct wl_list link;
    struct wl_event_source *source;
    struct wl_event_source *timer;
    int fd;
    int flags;
    char command[HIKARU_IPC_MAX_REQUEST + 1];
    size_t command_size;
    char reply[HIKARU_IPC_REPLY_CAPACITY];
    size_t reply_size;
    size_t reply_sent;
    bool subscribed;
};

static const char ipc_changed_line[] = "changed\n";

static void ipc_client_finish(struct hikaru_ipc_client *client) {
    struct hikaru_ipc *ipc = client->ipc;
    const int flags = client->flags;
    if (client->source != NULL) {
        wl_event_source_remove(client->source);
    }
    if (client->timer != NULL) {
        wl_event_source_remove(client->timer);
    }
    close(client->fd);
    wl_list_remove(&client->link);
    ipc->client_count -= 1;
    if (client->subscribed) {
        ipc->subscriber_count -= 1;
    }
    free(client);
    /* An accepted action runs once even if its requester stops reading. */
    if ((flags & HIKARU_IPC_FLAG_LOCKER) && ipc->lock != NULL) {
        ipc->lock(ipc->userdata);
    }
    if ((flags & HIKARU_IPC_FLAG_TERMINAL) && ipc->terminal != NULL) {
        ipc->terminal(ipc->userdata);
    }
    if ((flags & HIKARU_IPC_FLAG_STOP) && ipc->display != NULL) {
        wl_display_terminate(ipc->display);
    }
}

static int ipc_client_timeout(void *data) {
    ipc_client_finish(data);
    return 0;
}

static void ipc_client_error(struct hikaru_ipc_client *client, const char *reason) {
    client->reply_size = (size_t)snprintf(client->reply, sizeof(client->reply),
        "ERR %s\n", reason);
}

static void ipc_client_command(struct hikaru_ipc_client *client) {
    size_t length = client->command_size;
    if (length > 0 && client->command[length - 1] == '\n') {
        length -= 1;
    }
    if (length > 0 && client->command[length - 1] == '\r') {
        length -= 1;
    }
    bool nonblank = false;
    for (size_t index = 0; index < length; ++index) {
        const unsigned char ch = (unsigned char)client->command[index];
        if ((ch < ' ' && ch != '\t') || ch == 0x7f) {
            ipc_client_error(client, "invalid-request");
            return;
        }
        nonblank |= !isspace(ch);
    }
    if (!nonblank) {
        ipc_client_error(client, "empty-request");
        return;
    }
    client->command[length] = '\0';
    struct hikaru_ipc *ipc = client->ipc;
    int result = hikaru_ipc_handle_command(ipc->core, ipc->outputs, ipc->shell,
        client->command, client->reply, sizeof(client->reply));
    if (result < 0) {
        ipc_client_error(client, "reply-too-large");
        return;
    }
    if ((result & HIKARU_IPC_FLAG_RELOAD) && ipc->reload != NULL) {
        result = snprintf(client->reply, sizeof(client->reply), "%s\n",
            ipc->reload(ipc->userdata) ? "OK reload-applied" : "ERR reload-rejected");
    }
    if ((result & HIKARU_IPC_FLAG_SUBSCRIBE) && ipc->subscriber_count >= HIKARU_IPC_MAX_SUBSCRIBERS) {
        ipc_client_error(client, "too-many-subscribers");
        return;
    }
    client->flags = result & HIKARU_IPC_FLAG_MASK;
    client->reply_size = (size_t)(result & ~HIKARU_IPC_FLAG_MASK);
}

/* After "OK subscribed": no lifetime bound, and no read interest, since the
 * peer already shut its side (EOF framing) and EOF would stay readable. A
 * peer that goes away is seen as a hangup or on the next write. */
static bool ipc_client_subscribe(struct hikaru_ipc_client *client) {
    if (client->timer != NULL) {
        wl_event_source_remove(client->timer);
        client->timer = NULL;
    }
    client->subscribed = true;
    client->ipc->subscriber_count += 1;
    client->reply_size = 0;
    client->reply_sent = 0;
    return wl_event_source_fd_update(client->source, 0) >= 0;
}

/* 1: complete reply ready, 0: wait for input, -1: transport failure. */
static int ipc_client_read(struct hikaru_ipc_client *client) {
    for (;;) {
        char buffer[HIKARU_IPC_MAX_REQUEST + 1];
        const ssize_t bytes = recv(client->fd, buffer, sizeof(buffer), 0);
        if (bytes < 0) {
            if (errno == EINTR) {
                continue;
            }
            return errno == EAGAIN || errno == EWOULDBLOCK ? 0 : -1;
        }
        if (bytes == 0) {
            /* EOF (normally SHUT_WR) makes fragmented commands unambiguous. */
            ipc_client_command(client);
            return 1;
        }
        if ((size_t)bytes > HIKARU_IPC_MAX_REQUEST - client->command_size) {
            ipc_client_error(client, "request-too-large");
            return 1;
        }
        if (memchr(buffer, '\0', (size_t)bytes) != NULL) {
            ipc_client_error(client, "invalid-request");
            return 1;
        }
        memcpy(client->command + client->command_size, buffer, (size_t)bytes);
        client->command_size += (size_t)bytes;
    }
}

static void ipc_client_write(struct hikaru_ipc_client *client) {
    while (client->reply_sent < client->reply_size) {
        const ssize_t bytes = send(client->fd, client->reply + client->reply_sent,
            client->reply_size - client->reply_sent, MSG_NOSIGNAL);
        if (bytes < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                if (client->subscribed &&
                    wl_event_source_fd_update(client->source, WL_EVENT_WRITABLE) < 0) {
                    break;
                }
                return;
            }
            break;
        }
        if (bytes == 0) {
            break;
        }
        client->reply_sent += (size_t)bytes;
    }
    if (client->reply_sent < client->reply_size) {
        ipc_client_finish(client);
    } else if (client->subscribed) {
        if (wl_event_source_fd_update(client->source, 0) < 0) {
            ipc_client_finish(client);
        }
    } else if ((client->flags & HIKARU_IPC_FLAG_SUBSCRIBE) && ipc_client_subscribe(client)) {
        return;
    } else {
        ipc_client_finish(client);
    }
}

/* One "changed" per subscriber per event loop pass. A subscriber still
 * holding an unsent or unread line needs no second one. */
static void ipc_notify_subscribers(void *data) {
    struct hikaru_ipc *ipc = data;
    ipc->notify_idle = NULL;
    struct hikaru_ipc_client *client, *temporary;
    wl_list_for_each_safe(client, temporary, &ipc->clients, link) {
        if (!client->subscribed || client->reply_sent < client->reply_size) {
            continue;
        }
        memcpy(client->reply, ipc_changed_line, sizeof(ipc_changed_line) - 1);
        client->reply_size = sizeof(ipc_changed_line) - 1;
        client->reply_sent = 0;
        ipc_client_write(client);
    }
}

void hikaru_ipc_notify(struct hikaru_ipc *ipc) {
    if (ipc == NULL || ipc->display == NULL || ipc->subscriber_count == 0 || ipc->notify_idle != NULL) {
        return;
    }
    ipc->notify_idle = wl_event_loop_add_idle(wl_display_get_event_loop(ipc->display),
        ipc_notify_subscribers, ipc);
}

static void ipc_handle_shell_published(struct wl_listener *listener, void *data) {
    struct hikaru_ipc *ipc = wl_container_of(listener, ipc, shell_published);
    (void)data;
    hikaru_ipc_notify(ipc);
}

static void ipc_handle_outputs_changed(struct wl_listener *listener, void *data) {
    struct hikaru_ipc *ipc = wl_container_of(listener, ipc, outputs_changed);
    (void)data;
    hikaru_ipc_notify(ipc);
}

static int ipc_client_dispatch(int fd, uint32_t mask, void *data) {
    struct hikaru_ipc_client *client = data;
    (void)fd;
    if ((mask & WL_EVENT_ERROR) || (client->subscribed && (mask & WL_EVENT_HANGUP))) {
        ipc_client_finish(client);
        return 0;
    }
    if (client->subscribed) {
        if (mask & WL_EVENT_WRITABLE) {
            ipc_client_write(client);
        }
        return 0;
    }
    if (client->reply_size == 0) {
        const int result = ipc_client_read(client);
        if (result < 0) {
            ipc_client_finish(client);
            return 0;
        }
        if (result == 0) {
            return 0;
        }
        if (wl_event_source_fd_update(client->source, WL_EVENT_WRITABLE) < 0) {
            ipc_client_finish(client);
            return 0;
        }
    }
    ipc_client_write(client);
    return 0;
}

static int hikaru_ipc_dispatch(int fd, uint32_t mask, void *data) {
    struct hikaru_ipc *ipc = data;
    (void)mask;
    /* Bound accept work per dispatch as well as retained clients. */
    for (size_t attempt = 0; attempt < HIKARU_IPC_MAX_CLIENTS; ++attempt) {
        const int client_fd = accept4(fd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (client_fd < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (ipc->client_count >= HIKARU_IPC_MAX_CLIENTS || !ipc_peer_is_welcome(ipc, client_fd)) {
            close(client_fd);
            continue;
        }
        struct hikaru_ipc_client *client = calloc(1, sizeof(*client));
        if (client == NULL) {
            close(client_fd);
            continue;
        }
        client->ipc = ipc;
        client->fd = client_fd;
        wl_list_insert(&ipc->clients, &client->link);
        ipc->client_count += 1;
        struct wl_event_loop *loop = wl_display_get_event_loop(ipc->display);
        client->source = wl_event_loop_add_fd(loop, client_fd,
            WL_EVENT_READABLE, ipc_client_dispatch, client);
        client->timer = wl_event_loop_add_timer(loop, ipc_client_timeout, client);
        if (client->source == NULL || client->timer == NULL ||
            wl_event_source_timer_update(client->timer, HIKARU_IPC_TIMEOUT_MS) < 0) {
            ipc_client_finish(client);
        }
    }
    return 0;
}

bool hikaru_ipc_init(struct hikaru_ipc *ipc, hikaru_state *core,
        struct hikaru_output_adapter *outputs, struct hikaru_shell_adapter *shell,
        struct wl_display *display, const char *socket_name) {
    *ipc = (struct hikaru_ipc){
        .core = core, .outputs = outputs, .shell = shell, .display = display, .fd = -1
    };
    wl_list_init(&ipc->clients);
    wl_list_init(&ipc->shell_published.link);
    wl_list_init(&ipc->outputs_changed.link);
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
    if (listen(fd, HIKARU_IPC_MAX_CLIENTS) != 0) {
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
    if (shell != NULL) {
        ipc->shell_published.notify = ipc_handle_shell_published;
        wl_signal_add(&shell->published, &ipc->shell_published);
    }
    if (outputs != NULL) {
        ipc->outputs_changed.notify = ipc_handle_outputs_changed;
        wl_signal_add(&outputs->changed, &ipc->outputs_changed);
    }
    fprintf(stderr, "Hikaru: control socket %s\n", ipc->path);
    return true;
}

void hikaru_ipc_finish(struct hikaru_ipc *ipc) {
    wl_list_remove(&ipc->shell_published.link);
    wl_list_init(&ipc->shell_published.link);
    wl_list_remove(&ipc->outputs_changed.link);
    wl_list_init(&ipc->outputs_changed.link);
    if (ipc->notify_idle != NULL) {
        wl_event_source_remove(ipc->notify_idle);
        ipc->notify_idle = NULL;
    }
    struct hikaru_ipc_client *client, *temporary;
    wl_list_for_each_safe(client, temporary, &ipc->clients, link) {
        client->flags = 0;
        ipc_client_finish(client);
    }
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
