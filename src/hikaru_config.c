#include "hikaru_config.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HIKARU_MOD_SHIFT (1u << 0)
#define HIKARU_MOD_CTRL (1u << 2)
#define HIKARU_MOD_ALT (1u << 3)
#define HIKARU_MOD_LOGO (1u << 6)

static void hikaru_copy(char *dst, size_t dst_size, const char *src) {
    if (dst_size == 0) {
        return;
    }
    snprintf(dst, dst_size, "%s", src ? src : "");
}

static void add_binding(struct hikaru_config *config, uint32_t modifiers, xkb_keysym_t symbol,
        enum hikaru_action_type action, int target_id) {
    if (config->binding_count >= HIKARU_MAX_BINDINGS) {
        return;
    }
    config->bindings[config->binding_count++] = (struct hikaru_binding){
        .modifiers = modifiers, .symbol = symbol, .action = action, .target_id = target_id
    };
}

void hikaru_config_defaults(struct hikaru_config *config) {
    memset(config, 0, sizeof(*config));
    hikaru_copy(config->terminal, sizeof(config->terminal), "ghostty");
    hikaru_copy(config->xkb_layout, sizeof(config->xkb_layout), "us");
    config->repeat_rate = 30;
    config->repeat_delay = 500;
    config->sheets_per_workspace = 9;
    config->layout = HIKARU_LAYOUT_SPLIT;
    hikaru_copy(config->workspaces[0], sizeof(config->workspaces[0]), "default");
    hikaru_copy(config->workspaces[1], sizeof(config->workspaces[1]), "development");
    hikaru_copy(config->workspaces[2], sizeof(config->workspaces[2]), "research");
    hikaru_copy(config->workspaces[3], sizeof(config->workspaces[3]), "communication");
    config->workspace_count = 4;
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_Return, HIKARU_ACTION_TERMINAL, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_q, HIKARU_ACTION_CLOSE, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_Tab, HIKARU_ACTION_FOCUS_NEXT, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_Tab, HIKARU_ACTION_FOCUS_PREVIOUS, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_ISO_Left_Tab, HIKARU_ACTION_FOCUS_PREVIOUS, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_Escape, HIKARU_ACTION_STOP, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_f, HIKARU_ACTION_FULLSCREEN, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_m, HIKARU_ACTION_MAXIMIZE, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_n, HIKARU_ACTION_MINIMIZE, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_s, HIKARU_ACTION_TOGGLE_FLOAT, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_c, HIKARU_ACTION_LAYOUT_CYCLE, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_g, HIKARU_ACTION_GROUP_TOGGLE, 0);
    hikaru_copy(config->locker, sizeof(config->locker), "swaylock");
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_o, HIKARU_ACTION_LOCKER, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_r, HIKARU_ACTION_RELOAD, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_quotedbl, HIKARU_ACTION_MODE, HIKARU_MODE_MARK);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_apostrophe, HIKARU_ACTION_MODE, HIKARU_MODE_MARK_JUMP);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_G, HIKARU_ACTION_MODE, HIKARU_MODE_GROUP);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_comma, HIKARU_ACTION_MODE, HIKARU_MODE_SHEET);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_period, HIKARU_ACTION_MODE, HIKARU_MODE_WORKSPACE);
    for (int sheet = 0; sheet < 9; ++sheet) {
        add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_1 + sheet, HIKARU_ACTION_SHEET, sheet);
        add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_exclam + sheet, HIKARU_ACTION_MOVE_SHEET, sheet);
    }
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_1, HIKARU_ACTION_MOVE_SHEET, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_2, HIKARU_ACTION_MOVE_SHEET, 1);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_3, HIKARU_ACTION_MOVE_SHEET, 2);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_4, HIKARU_ACTION_MOVE_SHEET, 3);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_5, HIKARU_ACTION_MOVE_SHEET, 4);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_6, HIKARU_ACTION_MOVE_SHEET, 5);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_7, HIKARU_ACTION_MOVE_SHEET, 6);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_8, HIKARU_ACTION_MOVE_SHEET, 7);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_9, HIKARU_ACTION_MOVE_SHEET, 8);
    for (int workspace = 0; workspace < 8; ++workspace) {
        add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_CTRL, XKB_KEY_1 + workspace,
            HIKARU_ACTION_MOVE_WORKSPACE, workspace);
        add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_ALT, XKB_KEY_1 + workspace,
            HIKARU_ACTION_WORKSPACE, workspace);
    }
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_bracketright, HIKARU_ACTION_MOVE_OUTPUT, -1);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_bracketleft, HIKARU_ACTION_MOVE_OUTPUT, -2);
}

static bool fail_parse(struct hikaru_config *config, const char *message) {
    hikaru_copy(config->error, sizeof(config->error), message);
    return false;
}

static uint32_t parse_modifier(const char *token) {
    if (strcmp(token, "Super") == 0 || strcmp(token, "Logo") == 0 || strcmp(token, "Mod4") == 0) {
        return HIKARU_MOD_LOGO;
    }
    if (strcmp(token, "Shift") == 0) {
        return HIKARU_MOD_SHIFT;
    }
    if (strcmp(token, "Ctrl") == 0 || strcmp(token, "Control") == 0) {
        return HIKARU_MOD_CTRL;
    }
    if (strcmp(token, "Alt") == 0 || strcmp(token, "Mod1") == 0) {
        return HIKARU_MOD_ALT;
    }
    return 0;
}

static bool parse_action(const char *name, enum hikaru_action_type *action, int *target) {
    *target = 0;
    if (strcmp(name, "terminal") == 0) *action = HIKARU_ACTION_TERMINAL;
    else if (strcmp(name, "close") == 0) *action = HIKARU_ACTION_CLOSE;
    else if (strcmp(name, "focus-next") == 0) *action = HIKARU_ACTION_FOCUS_NEXT;
    else if (strcmp(name, "focus-previous") == 0) *action = HIKARU_ACTION_FOCUS_PREVIOUS;
    else if (strcmp(name, "stop") == 0) *action = HIKARU_ACTION_STOP;
    else if (strcmp(name, "fullscreen") == 0) *action = HIKARU_ACTION_FULLSCREEN;
    else if (strcmp(name, "maximize") == 0) *action = HIKARU_ACTION_MAXIMIZE;
    else if (strcmp(name, "minimize") == 0) *action = HIKARU_ACTION_MINIMIZE;
    else if (strcmp(name, "toggle-float") == 0) *action = HIKARU_ACTION_TOGGLE_FLOAT;
    else if (strcmp(name, "layout-cycle") == 0) *action = HIKARU_ACTION_LAYOUT_CYCLE;
    else if (strcmp(name, "group-toggle") == 0) *action = HIKARU_ACTION_GROUP_TOGGLE;
    else if (strcmp(name, "lock") == 0) *action = HIKARU_ACTION_LOCKER;
    else if (strcmp(name, "reload") == 0) *action = HIKARU_ACTION_RELOAD;
    else if (strcmp(name, "mark-set") == 0) *action = HIKARU_ACTION_MODE, *target = HIKARU_MODE_MARK;
    else if (strcmp(name, "mark-jump") == 0) *action = HIKARU_ACTION_MODE, *target = HIKARU_MODE_MARK_JUMP;
    else if (strcmp(name, "mode-group") == 0) *action = HIKARU_ACTION_MODE, *target = HIKARU_MODE_GROUP;
    else if (strcmp(name, "mode-sheet") == 0) *action = HIKARU_ACTION_MODE, *target = HIKARU_MODE_SHEET;
    else if (strcmp(name, "mode-workspace") == 0) *action = HIKARU_ACTION_MODE, *target = HIKARU_MODE_WORKSPACE;
    else if (strncmp(name, "sheet-", 6) == 0) {
        *action = HIKARU_ACTION_SHEET;
        *target = atoi(name + 6) - 1;
    } else if (strncmp(name, "workspace-", 10) == 0) {
        *action = HIKARU_ACTION_WORKSPACE;
        *target = atoi(name + 10) - 1;
    } else if (strncmp(name, "move-sheet-", 11) == 0) {
        *action = HIKARU_ACTION_MOVE_SHEET;
        *target = atoi(name + 11) - 1;
    } else if (strncmp(name, "move-workspace-", 15) == 0) {
        *action = HIKARU_ACTION_MOVE_WORKSPACE;
        *target = atoi(name + 15) - 1;
    } else if (strcmp(name, "move-output-next") == 0) {
        *action = HIKARU_ACTION_MOVE_OUTPUT;
        *target = -1;
    } else if (strcmp(name, "move-output-previous") == 0) {
        *action = HIKARU_ACTION_MOVE_OUTPUT;
        *target = -2;
    } else {
        return false;
    }
    return true;
}

static bool parse_bind(struct hikaru_config *config, char *spec, const char *action_name) {
    uint32_t modifiers = 0;
    char *save = NULL;
    char *token = strtok_r(spec, "+", &save);
    char *key = NULL;
    while (token != NULL) {
        char *next = strtok_r(NULL, "+", &save);
        if (next == NULL) {
            key = token;
            break;
        }
        const uint32_t modifier = parse_modifier(token);
        if (modifier == 0) {
            return fail_parse(config, "unknown modifier in bind");
        }
        modifiers |= modifier;
        token = next;
    }
    if (key == NULL || key[0] == '\0') {
        return fail_parse(config, "bind is missing a key");
    }
    xkb_keysym_t symbol = xkb_keysym_from_name(key, XKB_KEYSYM_CASE_INSENSITIVE);
    if (symbol == XKB_KEY_NoSymbol && strlen(key) == 1) {
        symbol = (xkb_keysym_t)key[0];
    }
    if (symbol == XKB_KEY_NoSymbol) {
        return fail_parse(config, "unknown key in bind");
    }
    enum hikaru_action_type action;
    int target = 0;
    if (!parse_action(action_name, &action, &target)) {
        return fail_parse(config, "unknown bind action");
    }
    if (config->binding_count >= HIKARU_MAX_BINDINGS) {
        return fail_parse(config, "too many bindings");
    }
    config->bindings[config->binding_count++] = (struct hikaru_binding){
        .modifiers = modifiers, .symbol = symbol, .action = action, .target_id = target
    };
    return true;
}

bool hikaru_config_parse(struct hikaru_config *config, const char *text) {
    hikaru_config_defaults(config);
    config->binding_count = 0;
    config->workspace_count = 0;
    if (text == NULL) {
        return fail_parse(config, "missing configuration text");
    }
    char line[256];
    const char *cursor = text;
    while (*cursor != '\0') {
        size_t length = 0;
        while (cursor[length] != '\0' && cursor[length] != '\n' && length + 1 < sizeof(line)) {
            length += 1;
        }
        memcpy(line, cursor, length);
        line[length] = '\0';
        cursor += length;
        if (*cursor == '\n') {
            cursor += 1;
        }
        char *start = line;
        while (isspace((unsigned char)*start)) {
            start += 1;
        }
        if (*start == '\0' || *start == '#') {
            continue;
        }
        char *argument = start;
        while (*argument != '\0' && !isspace((unsigned char)*argument)) {
            argument += 1;
        }
        if (*argument != '\0') {
            *argument++ = '\0';
            while (isspace((unsigned char)*argument)) {
                argument += 1;
            }
        }
        char *end = argument + strlen(argument);
        while (end > argument && isspace((unsigned char)end[-1])) {
            *--end = '\0';
        }
        if (strcmp(start, "terminal") == 0 || strcmp(start, "locker") == 0) {
            if (argument[0] == '\0' || strchr(argument, '/') != NULL || strchr(argument, ' ') != NULL) {
                return fail_parse(config, "command must be an unqualified name");
            }
            if (strcmp(start, "terminal") == 0) {
                hikaru_copy(config->terminal, sizeof(config->terminal), argument);
            } else {
                hikaru_copy(config->locker, sizeof(config->locker), argument);
            }
        } else if (strcmp(start, "xkb-layout") == 0) {
            hikaru_copy(config->xkb_layout, sizeof(config->xkb_layout), argument);
        } else if (strcmp(start, "xkb-variant") == 0) {
            hikaru_copy(config->xkb_variant, sizeof(config->xkb_variant), argument);
        } else if (strcmp(start, "xkb-options") == 0) {
            hikaru_copy(config->xkb_options, sizeof(config->xkb_options), argument);
        } else if (strcmp(start, "repeat-rate") == 0) {
            config->repeat_rate = atoi(argument);
            if (config->repeat_rate < 0 || config->repeat_rate > 200) {
                return fail_parse(config, "repeat-rate out of range");
            }
        } else if (strcmp(start, "repeat-delay") == 0) {
            config->repeat_delay = atoi(argument);
            if (config->repeat_delay < 0 || config->repeat_delay > 2000) {
                return fail_parse(config, "repeat-delay out of range");
            }
        } else if (strcmp(start, "sheets") == 0) {
            config->sheets_per_workspace = atoi(argument);
            if (config->sheets_per_workspace < 1 || config->sheets_per_workspace > 9) {
                return fail_parse(config, "sheets must be 1-9");
            }
        } else if (strcmp(start, "layout") == 0) {
            if (strcmp(argument, "split") == 0) config->layout = HIKARU_LAYOUT_SPLIT;
            else if (strcmp(argument, "stack") == 0) config->layout = HIKARU_LAYOUT_STACK;
            else if (strcmp(argument, "full") == 0) config->layout = HIKARU_LAYOUT_FULL;
            else return fail_parse(config, "layout must be split, stack, or full");
        } else if (strcmp(start, "workspace") == 0) {
            if (argument[0] == '\0' || config->workspace_count >= HIKARU_MAX_WORKSPACES) {
                return fail_parse(config, "invalid workspace");
            }
            hikaru_copy(config->workspaces[config->workspace_count++], HIKARU_NAME_LEN, argument);
        } else if (strcmp(start, "bind") == 0) {
            char *action_name = argument;
            while (*action_name != '\0' && !isspace((unsigned char)*action_name)) {
                action_name += 1;
            }
            if (*action_name == '\0') {
                return fail_parse(config, "bind requires an action");
            }
            *action_name++ = '\0';
            while (isspace((unsigned char)*action_name)) {
                action_name += 1;
            }
            if (!parse_bind(config, argument, action_name)) {
                return false;
            }
        } else {
            return fail_parse(config, "unknown configuration key");
        }
    }
    if (config->workspace_count == 0) {
        hikaru_copy(config->workspaces[0], HIKARU_NAME_LEN, "default");
        config->workspace_count = 1;
    }
    if (config->binding_count == 0) {
        struct hikaru_config defaults;
        hikaru_config_defaults(&defaults);
        memcpy(config->bindings, defaults.bindings, sizeof(defaults.bindings[0]) * (size_t)defaults.binding_count);
        config->binding_count = defaults.binding_count;
    }
    if (config->terminal[0] == '\0') {
        hikaru_copy(config->terminal, sizeof(config->terminal), "ghostty");
    }
    if (config->locker[0] == '\0') {
        hikaru_copy(config->locker, sizeof(config->locker), "swaylock");
    }
    return true;
}

bool hikaru_config_load_path(struct hikaru_config *config, const char *path) {
    FILE *file = fopen(path, "r");
    if (file == NULL) {
        return fail_parse(config, "unable to open configuration");
    }
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return fail_parse(config, "unable to read configuration");
    }
    const long size = ftell(file);
    if (size < 0 || size > 65536) {
        fclose(file);
        return fail_parse(config, "configuration too large");
    }
    if (fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return fail_parse(config, "unable to read configuration");
    }
    char *text = calloc((size_t)size + 1, 1);
    if (text == NULL || fread(text, 1, (size_t)size, file) != (size_t)size) {
        free(text);
        fclose(file);
        return fail_parse(config, "unable to read configuration");
    }
    fclose(file);
    const bool ok = hikaru_config_parse(config, text);
    free(text);
    return ok;
}

bool hikaru_config_load(struct hikaru_config *config) {
    const char *explicit_path = getenv("HIKARU_CONFIG");
    if (explicit_path != NULL && explicit_path[0] != '\0') {
        return hikaru_config_load_path(config, explicit_path);
    }
    char path[512];
    const char *config_home = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    if (config_home != NULL && snprintf(path, sizeof(path), "%s/hikaru/hikaru.conf", config_home) > 0 &&
        hikaru_config_load_path(config, path)) {
        return true;
    }
    if (home != NULL && snprintf(path, sizeof(path), "%s/.config/hikaru/hikaru.conf", home) > 0 &&
        hikaru_config_load_path(config, path)) {
        return true;
    }
    if (hikaru_config_load_path(config, "/etc/hikaru/hikaru.conf")) {
        return true;
    }
    hikaru_config_defaults(config);
    config->error[0] = '\0';
    return true;
}

bool hikaru_config_apply_state(const struct hikaru_config *config, struct hikaru_state *state) {
    if (config == NULL || state == NULL) {
        return false;
    }
    for (int index = 0; index < config->workspace_count; ++index) {
        if (index == 0) {
            hikaru_copy(state->workspaces[0].name, sizeof(state->workspaces[0].name), config->workspaces[0]);
        } else if (index >= state->workspace_count &&
            !hikaru_state_add_workspace(state, config->workspaces[index])) {
            return false;
        }
        if (!hikaru_state_ensure_sheets(state, index, config->sheets_per_workspace)) {
            return false;
        }
        for (int sheet = 0; sheet < state->sheet_count; ++sheet) {
            if (state->sheets[sheet].workspace_index == index) {
                state->sheets[sheet].layout = config->layout;
            }
        }
    }
    return hikaru_state_is_valid(state);
}

bool hikaru_config_resolve_binding(const struct hikaru_config *config, uint32_t modifiers,
        xkb_keysym_t symbol, struct hikaru_action *action) {
    if (config == NULL || action == NULL) {
        return false;
    }
    const uint32_t relevant = modifiers & (HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT | HIKARU_MOD_CTRL | HIKARU_MOD_ALT);
    for (int index = 0; index < config->binding_count; ++index) {
        const struct hikaru_binding *binding = &config->bindings[index];
        if (binding->modifiers == relevant && binding->symbol == symbol) {
            *action = (struct hikaru_action){ .type = binding->action, .target_id = binding->target_id,
                .edges = binding->edges };
            return true;
        }
    }
    return false;
}
