/* Parses Hikaru's inspection replies and the tools' output into the bar
 * model. Pure functions over text: no sockets, no Wayland. */
#include "bar.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

void bar_decode(const char *token, size_t token_length, char *out, size_t size) {
    size_t used = 0;
    if (size == 0) {
        return;
    }
    for (size_t index = 0; index < token_length && used + 1 < size; ++index) {
        char c = token[index];
        if (c == '%' && index + 2 < token_length) {
            const int high = hex_value(token[index + 1]);
            const int low = hex_value(token[index + 2]);
            if (high >= 0 && low >= 0) {
                c = (char)(high * 16 + low);
                index += 2;
            }
        }
        /* Control bytes never reach the drawing code. */
        out[used++] = (unsigned char)c < ' ' || c == 0x7f ? ' ' : c;
    }
    out[used] = '\0';
}

/* The value of key=... in one line (up to the next space), or NULL. */
static const char *field(const char *line, const char *line_end, const char *key, size_t *length) {
    const size_t key_length = strlen(key);
    const char *cursor = line;
    while (cursor < line_end) {
        while (cursor < line_end && *cursor == ' ') {
            cursor += 1;
        }
        const char *word_end = cursor;
        while (word_end < line_end && *word_end != ' ') {
            word_end += 1;
        }
        if ((size_t)(word_end - cursor) > key_length && strncmp(cursor, key, key_length) == 0 &&
            cursor[key_length] == '=') {
            *length = (size_t)(word_end - cursor) - key_length - 1;
            return cursor + key_length + 1;
        }
        cursor = word_end;
    }
    return NULL;
}

static int field_int(const char *line, const char *line_end, const char *key, int fallback) {
    size_t length = 0;
    const char *value = field(line, line_end, key, &length);
    if (value == NULL || length == 0 || length > 11) {
        return fallback;
    }
    char text[12];
    memcpy(text, value, length);
    text[length] = '\0';
    char *end = NULL;
    const long parsed = strtol(text, &end, 10);
    if (end == text || *end != '\0' || parsed < -1000000 || parsed > 1000000) {
        return fallback;
    }
    return (int)parsed;
}

static void field_text(const char *line, const char *line_end, const char *key, char *out, size_t size) {
    size_t length = 0;
    const char *value = field(line, line_end, key, &length);
    if (value == NULL) {
        if (size > 0) out[0] = '\0';
        return;
    }
    bar_decode(value, length, out, size);
}

static bool starts_with(const char *line, const char *line_end, const char *prefix) {
    const size_t length = strlen(prefix);
    return (size_t)(line_end - line) >= length && strncmp(line, prefix, length) == 0;
}

/* RRGGBB, or black. */
static uint32_t field_color(const char *line, const char *line_end, const char *key) {
    char color[8];
    field_text(line, line_end, key, color, sizeof(color));
    return (uint32_t)strtoul(color, NULL, 16) & 0xffffffu;
}

/* Calls each line of text (without its newline) in turn. */
#define FOR_EACH_LINE(text, line, line_end) \
    for (const char *line = (text), *line_end = NULL; \
        line != NULL && *line != '\0' && \
        ((line_end = strchr(line, '\n')) != NULL || (line_end = line + strlen(line)) != NULL); \
        line = *line_end == '\n' ? line_end + 1 : NULL)

void bar_model_from_ipc(struct bar_model *model, const char *state, const char *focus,
        const char *outputs, const char *workspaces, const char *sheets, const char *views) {
    model->workspace_count = 0;
    model->focused_workspace = 0;
    model->sheet_count = 0;
    model->focused_sheet = 0;
    memset(model->sheet_used, 0, sizeof(model->sheet_used));
    memset(model->workspaces, 0, sizeof(model->workspaces));
    model->scratch_hidden = 0;
    model->scratch_shown = false;
    snprintf(model->mode, sizeof(model->mode), "normal");
    model->has_window = false;
    model->title[0] = '\0';
    model->app[0] = '\0';
    model->jail[0] = '\0';
    model->jail_color = 0;
    model->arrange = 0;
    model->carry_length = 0;
    model->carry_from[0] = '\0';
    model->carry_color = 0;

    FOR_EACH_LINE(state, line, end) {
        if (starts_with(line, end, "name=Hikaru")) {
            field_text(line, end, "mode", model->mode, sizeof(model->mode));
            char carry[8];
            field_text(line, end, "carry", carry, sizeof(carry));
            if (strcmp(carry, "taken") == 0) {
                model->carry_length = field_int(line, end, "carry_length", 0);
                field_text(line, end, "carry_from", model->carry_from, sizeof(model->carry_from));
                model->carry_color = field_color(line, end, "carry_from_color");
            }
        }
    }
    int focused_sheet_global = -1;
    int focused_view = -1;
    FOR_EACH_LINE(focus, line, end) {
        if (starts_with(line, end, "output=")) {
            model->focused_workspace = field_int(line, end, "workspace", 0);
            focused_sheet_global = field_int(line, end, "sheet", -1);
            focused_view = field_int(line, end, "view", -1);
        }
    }
    FOR_EACH_LINE(workspaces, line, end) {
        if (starts_with(line, end, "workspace ") && model->workspace_count < BAR_MAX_WORKSPACES) {
            field_text(line, end, "name", model->workspaces[model->workspace_count].name, BAR_NAME_LEN);
            model->workspace_count += 1;
        }
    }
    FOR_EACH_LINE(outputs, line, end) {
        if (starts_with(line, end, "output ") && field_int(line, end, "enabled", 0) == 1) {
            const int shown = field_int(line, end, "workspace", -1);
            if (shown >= 0 && shown < model->workspace_count) {
                model->workspaces[shown].shown = true;
            }
        }
    }
    /* Sheets are global indexes; the bar shows the focused workspace's in
     * their order. map[global] = position within its workspace, or -1. */
    int map[256];
    int map_count = 0;
    FOR_EACH_LINE(sheets, line, end) {
        if (!starts_with(line, end, "sheet ") || map_count >= 256) {
            continue;
        }
        const int workspace = field_int(line, end, "workspace", -1);
        if (workspace == model->focused_workspace && model->sheet_count < BAR_MAX_SHEETS) {
            if (map_count == focused_sheet_global) {
                model->focused_sheet = model->sheet_count;
            }
            map[map_count] = model->sheet_count++;
        } else {
            map[map_count] = -1;
        }
        map_count += 1;
    }
    FOR_EACH_LINE(views, line, end) {
        if (!starts_with(line, end, "view ") || field_int(line, end, "mapped", 0) != 1) {
            continue;
        }
        const int id = field_int(line, end, "id", -1);
        if (id >= 0 && id == focused_view) {
            model->has_window = true;
            field_text(line, end, "title", model->title, sizeof(model->title));
            field_text(line, end, "app", model->app, sizeof(model->app));
            field_text(line, end, "jail", model->jail, sizeof(model->jail));
            model->jail_color = field_color(line, end, "jail_color");
            model->arrange = field_int(line, end, "arrange", 0);
        }
        if (field_int(line, end, "scratch", 0) == 1) {
            model->scratch_hidden += 1;
            continue;
        }
        if (field_int(line, end, "scratch_member", 0) == 1 && field_int(line, end, "visible", 0) == 1) {
            model->scratch_shown = true;
        }
        const int workspace = field_int(line, end, "ws", -1);
        const int sheet = field_int(line, end, "sheet", -1);
        if (workspace >= 0 && workspace < model->workspace_count) {
            model->workspaces[workspace].windows += 1;
        }
        if (sheet >= 0 && sheet < map_count && map[sheet] >= 0) {
            model->sheet_used[map[sheet]] = true;
        }
    }
    if (model->focused_workspace < 0 || model->focused_workspace >= model->workspace_count) {
        model->focused_workspace = 0;
    }
}

void bar_model_zfs(struct bar_model *model, const char *zpool_list) {
    model->zfs = BAR_ZFS_NONE;
    model->zfs_capacity = 0;
    FOR_EACH_LINE(zpool_list, line, end) {
        /* name<TAB>health<TAB>capacity% */
        const char *tab = memchr(line, '\t', (size_t)(end - line));
        if (tab == NULL) {
            continue;
        }
        const char *health = tab + 1;
        const char *tab2 = memchr(health, '\t', (size_t)(end - health));
        if (tab2 == NULL) {
            continue;
        }
        const size_t health_length = (size_t)(tab2 - health);
        enum bar_zfs_health pool = BAR_ZFS_FAULTED;
        if (health_length == 6 && strncmp(health, "ONLINE", 6) == 0) {
            pool = BAR_ZFS_ONLINE;
        } else if (health_length == 8 && strncmp(health, "DEGRADED", 8) == 0) {
            pool = BAR_ZFS_DEGRADED;
        }
        if (pool > model->zfs) {
            model->zfs = pool;
        }
        const int capacity = atoi(tab2 + 1);
        if (capacity > model->zfs_capacity && capacity <= 100) {
            model->zfs_capacity = capacity;
        }
    }
}

static void copy_word(const char *start, const char *end, char *out, size_t size) {
    size_t length = 0;
    while (start + length < end && !isspace((unsigned char)start[length])) {
        length += 1;
    }
    if (length >= size) {
        length = size - 1;
    }
    memcpy(out, start, length);
    out[length] = '\0';
}

void bar_route_get_interface(const char *text, char *iface, size_t size) {
    iface[0] = '\0';
    FOR_EACH_LINE(text, line, end) {
        const char *cursor = line;
        while (cursor < end && *cursor == ' ') {
            cursor += 1;
        }
        if (starts_with(cursor, end, "interface:")) {
            cursor += 10;
            while (cursor < end && *cursor == ' ') {
                cursor += 1;
            }
            copy_word(cursor, end, iface, size);
            return;
        }
    }
}

void bar_proc_route_interface(const char *text, char *iface, size_t size) {
    iface[0] = '\0';
    /* Iface Destination Gateway Flags ...; the default route has
     * Destination 00000000 and the RTF_UP (1) flag. */
    FOR_EACH_LINE(text, line, end) {
        char name[32];
        char destination[16];
        unsigned gateway = 0;
        unsigned flags = 0;
        char copy[256];
        const size_t length = (size_t)(end - line) < sizeof(copy) - 1 ? (size_t)(end - line) : sizeof(copy) - 1;
        memcpy(copy, line, length);
        copy[length] = '\0';
        if (sscanf(copy, "%31s %15s %x %x", name, destination, &gateway, &flags) == 4 &&
            strcmp(destination, "00000000") == 0 && (flags & 1u)) {
            snprintf(iface, size, "%s", name);
            return;
        }
    }
}
