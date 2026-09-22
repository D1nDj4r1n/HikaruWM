#include "hikaru_config.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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

static void set_color(struct hikaru_color *color, uint8_t red, uint8_t green, uint8_t blue) {
    color->r = red;
    color->g = green;
    color->b = blue;
}

static bool add_exec(struct hikaru_config *config, const char *name, const char *const *argv, int argc) {
    if (config->command_count >= HIKARU_MAX_COMMANDS || argc < 1 || argc > HIKARU_MAX_ARGV) {
        return false;
    }
    struct hikaru_exec *command = &config->commands[config->command_count++];
    memset(command, 0, sizeof(*command));
    hikaru_copy(command->name, sizeof(command->name), name);
    command->argc = argc;
    for (int index = 0; index < argc; ++index) {
        hikaru_copy(command->argv[index], sizeof(command->argv[index]), argv[index]);
    }
    return true;
}

void hikaru_config_defaults(struct hikaru_config *config) {
    memset(config, 0, sizeof(*config));
    hikaru_copy(config->terminal, sizeof(config->terminal), "ghostty");
    hikaru_copy(config->locker, sizeof(config->locker), "hikaru-lock");
    hikaru_copy(config->xkb_layout, sizeof(config->xkb_layout), "us");
    config->cursor_size = 24;
    config->repeat_rate = 30;
    config->repeat_delay = 500;
    config->sheets_per_workspace = 9;
    config->layout = HIKARU_LAYOUT_GRID;
    config->tap_to_click = true;
    config->natural_scroll = true;
    config->disable_while_typing = true;
    config->middle_emulation = true;
    /* Gaps and border stay 0 until a configuration file sets them. Colors are
     * Catppuccin Mocha so a later border width has a defined palette. */
    set_color(&config->appearance.background, 0x1e, 0x1e, 0x2e);
    set_color(&config->appearance.focused, 0x89, 0xb4, 0xfa);
    set_color(&config->appearance.inactive, 0x58, 0x5b, 0x70);
    set_color(&config->appearance.unfocused, 0x31, 0x32, 0x44);
    set_color(&config->appearance.urgent, 0xf3, 0x8b, 0xa8);
    const char *launcher[] = {"wmenu-run"};
    const char *browser[] = {"firefox"};
    const char *screenshot[] = {"hikaru-screenshot"};
    const char *brighter[] = {"brightnessctl", "set", "+5%"};
    const char *dimmer[] = {"brightnessctl", "set", "5%-"};
    add_exec(config, "launcher", launcher, 1);
    add_exec(config, "browser", browser, 1);
    add_exec(config, "screenshot", screenshot, 1);
    add_exec(config, "brighter", brighter, 3);
    add_exec(config, "dimmer", dimmer, 3);
    hikaru_copy(config->workspaces[0], sizeof(config->workspaces[0]), "default");
    hikaru_copy(config->workspaces[1], sizeof(config->workspaces[1]), "development");
    hikaru_copy(config->workspaces[2], sizeof(config->workspaces[2]), "research");
    hikaru_copy(config->workspaces[3], sizeof(config->workspaces[3]), "communication");
    config->workspace_count = 4;
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_Return, HIKARU_ACTION_TERMINAL, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_d, HIKARU_ACTION_EXEC, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_b, HIKARU_ACTION_EXEC, 1);
    add_binding(config, 0, XKB_KEY_Print, HIKARU_ACTION_EXEC, 2);
    add_binding(config, 0, XKB_KEY_XF86MonBrightnessUp, HIKARU_ACTION_EXEC, 3);
    add_binding(config, 0, XKB_KEY_XF86MonBrightnessDown, HIKARU_ACTION_EXEC, 4);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_q, HIKARU_ACTION_CLOSE, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_q, HIKARU_ACTION_CLOSE, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_Q, HIKARU_ACTION_CLOSE, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_Tab, HIKARU_ACTION_FOCUS_NEXT, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_Tab, HIKARU_ACTION_FOCUS_PREVIOUS, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_ISO_Left_Tab, HIKARU_ACTION_FOCUS_PREVIOUS, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_Escape, HIKARU_ACTION_STOP, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_f, HIKARU_ACTION_FULLSCREEN, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_m, HIKARU_ACTION_MAXIMIZE, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_n, HIKARU_ACTION_MINIMIZE, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_s, HIKARU_ACTION_TOGGLE_FLOAT, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_space, HIKARU_ACTION_TOGGLE_FLOAT, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_c, HIKARU_ACTION_LAYOUT_CYCLE, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_space, HIKARU_ACTION_LAYOUT_CYCLE, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_g, HIKARU_ACTION_GROUP_TOGGLE, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_m, HIKARU_ACTION_LOCKER, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_M, HIKARU_ACTION_LOCKER, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_c, HIKARU_ACTION_RELOAD, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_C, HIKARU_ACTION_RELOAD, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_r, HIKARU_ACTION_MODE, HIKARU_MODE_RESIZE);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_h, HIKARU_ACTION_FOCUS_DIR, HIKARU_DIR_LEFT);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_j, HIKARU_ACTION_FOCUS_DIR, HIKARU_DIR_DOWN);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_k, HIKARU_ACTION_FOCUS_DIR, HIKARU_DIR_UP);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_l, HIKARU_ACTION_FOCUS_DIR, HIKARU_DIR_RIGHT);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_h, HIKARU_ACTION_MOVE_DIR, HIKARU_DIR_LEFT);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_H, HIKARU_ACTION_MOVE_DIR, HIKARU_DIR_LEFT);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_j, HIKARU_ACTION_MOVE_DIR, HIKARU_DIR_DOWN);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_J, HIKARU_ACTION_MOVE_DIR, HIKARU_DIR_DOWN);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_k, HIKARU_ACTION_MOVE_DIR, HIKARU_DIR_UP);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_K, HIKARU_ACTION_MOVE_DIR, HIKARU_DIR_UP);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_l, HIKARU_ACTION_MOVE_DIR, HIKARU_DIR_RIGHT);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_L, HIKARU_ACTION_MOVE_DIR, HIKARU_DIR_RIGHT);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_quotedbl, HIKARU_ACTION_MODE, HIKARU_MODE_MARK);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_apostrophe, HIKARU_ACTION_MODE, HIKARU_MODE_MARK_JUMP);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_G, HIKARU_ACTION_MODE, HIKARU_MODE_GROUP);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_comma, HIKARU_ACTION_MODE, HIKARU_MODE_SHEET);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_period, HIKARU_ACTION_MODE, HIKARU_MODE_WORKSPACE);
    static const xkb_keysym_t shifted_digits[9] = {
        XKB_KEY_exclam, XKB_KEY_at, XKB_KEY_numbersign, XKB_KEY_dollar, XKB_KEY_percent,
        XKB_KEY_asciicircum, XKB_KEY_ampersand, XKB_KEY_asterisk, XKB_KEY_parenleft
    };
    for (int sheet = 0; sheet < 9; ++sheet) {
        add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_1 + sheet, HIKARU_ACTION_SHEET, sheet);
        add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_1 + sheet, HIKARU_ACTION_MOVE_SHEET, sheet);
        add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, shifted_digits[sheet], HIKARU_ACTION_MOVE_SHEET, sheet);
    }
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

static bool parse_number(const char *text, int minimum, int maximum, int *value) {
    char *end = NULL;
    errno = 0;
    const long parsed = strtol(text, &end, 10);
    if (text == end || *end != '\0' || errno == ERANGE || parsed < minimum || parsed > maximum) {
        return false;
    }
    *value = (int)parsed;
    return true;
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
    struct hikaru_action parsed;
    if (!hikaru_action_parse(name, &parsed)) {
        return false;
    }
    *action = parsed.type;
    *target = parsed.target_id;
    return true;
}

static bool token_ok(const char *token) {
    if (token == NULL || token[0] == '\0' || strcmp(token, ".") == 0 || strcmp(token, "..") == 0 ||
        strlen(token) >= HIKARU_ARGV_LEN) {
        return false;
    }
    for (const unsigned char *letter = (const unsigned char *)token; *letter != '\0'; ++letter) {
        if (*letter <= ' ' || *letter == '/' || *letter == 0x7f || *letter == '$' || *letter == '`' ||
            *letter == ';' || *letter == '|' || *letter == '&' || *letter == '<' || *letter == '>' ||
            *letter == '\\' || *letter == '\'' || *letter == '"' || *letter == '(' || *letter == ')') {
            return false;
        }
    }
    return true;
}

static bool command_name_ok(const char *name) {
    if (!token_ok(name) || strlen(name) >= HIKARU_NAME_LEN ||
        !((name[0] >= 'A' && name[0] <= 'Z') || (name[0] >= 'a' && name[0] <= 'z'))) {
        return false;
    }
    return true;
}

static int command_index(const struct hikaru_config *config, const char *name) {
    for (int index = 0; index < config->command_count; ++index) {
        if (strcmp(config->commands[index].name, name) == 0) {
            return index;
        }
    }
    return -1;
}

static bool parse_color(const char *text, struct hikaru_color *color) {
    if (text == NULL || text[0] != '#' || strlen(text) != 7) {
        return false;
    }
    unsigned value = 0;
    for (int index = 1; index < 7; ++index) {
        const char letter = text[index];
        unsigned digit;
        if (letter >= '0' && letter <= '9') digit = (unsigned)(letter - '0');
        else if (letter >= 'a' && letter <= 'f') digit = (unsigned)(letter - 'a' + 10);
        else if (letter >= 'A' && letter <= 'F') digit = (unsigned)(letter - 'A' + 10);
        else return false;
        value = (value << 4) | digit;
    }
    color->r = (uint8_t)((value >> 16) & 0xffu);
    color->g = (uint8_t)((value >> 8) & 0xffu);
    color->b = (uint8_t)(value & 0xffu);
    return true;
}

static bool parse_switch(const char *text, bool *value) {
    if (strcmp(text, "on") == 0 || strcmp(text, "true") == 0 || strcmp(text, "yes") == 0) {
        *value = true;
        return true;
    }
    if (strcmp(text, "off") == 0 || strcmp(text, "false") == 0 || strcmp(text, "no") == 0) {
        *value = false;
        return true;
    }
    return false;
}

static bool autostart_ok(const char *text) {
    if (text == NULL || text[0] == '\0' || strlen(text) >= HIKARU_AUTOSTART_LEN) {
        return false;
    }
    if (text[0] != '/') {
        return token_ok(text);
    }
    bool dotdot = false;
    for (const unsigned char *letter = (const unsigned char *)text; *letter != '\0'; ++letter) {
        if (*letter <= ' ' || *letter == 0x7f || *letter == '$' || *letter == '`' || *letter == ';' ||
            *letter == '|' || *letter == '&' || *letter == '<' || *letter == '>' || *letter == '\\' ||
            *letter == '\'' || *letter == '"') {
            return false;
        }
        if (*letter == '.' && letter[1] == '.' && (letter == (const unsigned char *)text || letter[-1] == '/') &&
            (letter[2] == '/' || letter[2] == '\0')) {
            dotdot = true;
        }
    }
    return !dotdot;
}

static xkb_keysym_t shifted_symbol(xkb_keysym_t symbol) {
    if (symbol >= XKB_KEY_a && symbol <= XKB_KEY_z) {
        return XKB_KEY_A + (symbol - XKB_KEY_a);
    }
    static const xkb_keysym_t digits[10] = {
        XKB_KEY_parenright, XKB_KEY_exclam, XKB_KEY_at, XKB_KEY_numbersign, XKB_KEY_dollar,
        XKB_KEY_percent, XKB_KEY_asciicircum, XKB_KEY_ampersand, XKB_KEY_asterisk, XKB_KEY_parenleft
    };
    if (symbol >= XKB_KEY_0 && symbol <= XKB_KEY_9) {
        return digits[symbol - XKB_KEY_0];
    }
    return XKB_KEY_NoSymbol;
}

static bool binding_exists(const struct hikaru_config *config, uint32_t modifiers, xkb_keysym_t symbol) {
    for (int index = 0; index < config->binding_count; ++index) {
        if (config->bindings[index].modifiers == modifiers && config->bindings[index].symbol == symbol) {
            return true;
        }
    }
    return false;
}

static bool push_binding(struct hikaru_config *config, uint32_t modifiers, xkb_keysym_t symbol,
        enum hikaru_action_type action, int target) {
    if (binding_exists(config, modifiers, symbol)) {
        return fail_parse(config, "duplicate binding");
    }
    if (config->binding_count >= HIKARU_MAX_BINDINGS) {
        return fail_parse(config, "too many bindings");
    }
    config->bindings[config->binding_count++] = (struct hikaru_binding){
        .modifiers = modifiers, .symbol = symbol, .action = action, .target_id = target
    };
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
    if (strncmp(action_name, "exec ", 5) == 0) {
        const char *name = action_name + 5;
        while (isspace((unsigned char)*name)) {
            name += 1;
        }
        const int index = command_index(config, name);
        if (*name == '\0' || strchr(name, ' ') != NULL || index < 0) {
            return fail_parse(config, "unknown exec command");
        }
        action = HIKARU_ACTION_EXEC;
        target = index;
    } else if (!parse_action(action_name, &action, &target)) {
        return fail_parse(config, "unknown bind action");
    }
    if (!push_binding(config, modifiers, symbol, action, target)) {
        return false;
    }
    if ((modifiers & HIKARU_MOD_SHIFT) != 0) {
        const xkb_keysym_t alias = shifted_symbol(symbol);
        if (alias != XKB_KEY_NoSymbol && alias != symbol &&
            !push_binding(config, modifiers, alias, action, target)) {
            return false;
        }
    }
    return true;
}

bool hikaru_config_parse(struct hikaru_config *config, const char *text) {
    hikaru_config_defaults(config);
    config->binding_count = 0;
    config->workspace_count = 0;
    if (text == NULL) {
        return fail_parse(config, "missing configuration text");
    }
    char line[512];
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
            if (!token_ok(argument)) {
                return fail_parse(config, "command must be an unqualified name");
            }
            if (strcmp(start, "terminal") == 0) {
                hikaru_copy(config->terminal, sizeof(config->terminal), argument);
            } else {
                hikaru_copy(config->locker, sizeof(config->locker), argument);
            }
        } else if (strcmp(start, "exec") == 0) {
            char *cursor = argument;
            char *name = cursor;
            while (*cursor != '\0' && !isspace((unsigned char)*cursor)) {
                cursor += 1;
            }
            if (*cursor != '\0') {
                *cursor++ = '\0';
                while (isspace((unsigned char)*cursor)) {
                    cursor += 1;
                }
            }
            if (!command_name_ok(name) || cursor[0] == '\0') {
                return fail_parse(config, "invalid exec command");
            }
            char *tokens[HIKARU_MAX_ARGV];
            int argc = 0;
            while (*cursor != '\0') {
                if (argc >= HIKARU_MAX_ARGV) {
                    return fail_parse(config, "invalid exec command");
                }
                tokens[argc++] = cursor;
                while (*cursor != '\0' && !isspace((unsigned char)*cursor)) {
                    cursor += 1;
                }
                if (*cursor != '\0') {
                    *cursor++ = '\0';
                    while (isspace((unsigned char)*cursor)) {
                        cursor += 1;
                    }
                }
                if (!token_ok(tokens[argc - 1])) {
                    return fail_parse(config, "invalid exec command");
                }
            }
            int index = command_index(config, name);
            if (index < 0) {
                if (config->command_count >= HIKARU_MAX_COMMANDS) {
                    return fail_parse(config, "too many exec commands");
                }
                index = config->command_count++;
                memset(&config->commands[index], 0, sizeof(config->commands[index]));
                hikaru_copy(config->commands[index].name, sizeof(config->commands[index].name), name);
            }
            config->commands[index].argc = argc;
            for (int token = 0; token < argc; ++token) {
                hikaru_copy(config->commands[index].argv[token], HIKARU_ARGV_LEN, tokens[token]);
            }
        } else if (strcmp(start, "autostart") == 0) {
            if (!autostart_ok(argument)) {
                return fail_parse(config, "invalid autostart command");
            }
            hikaru_copy(config->autostart, sizeof(config->autostart), argument);
        } else if (strcmp(start, "cursor-theme") == 0) {
            if (argument[0] == '\0' || strlen(argument) >= sizeof(config->cursor_theme) ||
                strchr(argument, '/') != NULL || strchr(argument, ' ') != NULL) {
                return fail_parse(config, "invalid cursor theme");
            }
            hikaru_copy(config->cursor_theme, sizeof(config->cursor_theme), argument);
        } else if (strcmp(start, "cursor-size") == 0) {
            if (!parse_number(argument, 1, 128, &config->cursor_size)) {
                return fail_parse(config, "cursor-size out of range");
            }
        } else if (strcmp(start, "border") == 0) {
            if (!parse_number(argument, 0, 32, &config->appearance.border_px)) {
                return fail_parse(config, "border out of range");
            }
        } else if (strcmp(start, "gap-inner") == 0) {
            if (!parse_number(argument, 0, 256, &config->appearance.gap_inner)) {
                return fail_parse(config, "gap-inner out of range");
            }
        } else if (strcmp(start, "gap-outer") == 0) {
            if (!parse_number(argument, 0, 256, &config->appearance.gap_outer)) {
                return fail_parse(config, "gap-outer out of range");
            }
        } else if (strcmp(start, "color-background") == 0) {
            if (!parse_color(argument, &config->appearance.background)) {
                return fail_parse(config, "invalid color");
            }
        } else if (strcmp(start, "color-focused") == 0) {
            if (!parse_color(argument, &config->appearance.focused)) {
                return fail_parse(config, "invalid color");
            }
        } else if (strcmp(start, "color-inactive") == 0) {
            if (!parse_color(argument, &config->appearance.inactive)) {
                return fail_parse(config, "invalid color");
            }
        } else if (strcmp(start, "color-unfocused") == 0) {
            if (!parse_color(argument, &config->appearance.unfocused)) {
                return fail_parse(config, "invalid color");
            }
        } else if (strcmp(start, "color-urgent") == 0) {
            if (!parse_color(argument, &config->appearance.urgent)) {
                return fail_parse(config, "invalid color");
            }
        } else if (strcmp(start, "tap-to-click") == 0) {
            if (!parse_switch(argument, &config->tap_to_click)) {
                return fail_parse(config, "expected on or off");
            }
        } else if (strcmp(start, "natural-scroll") == 0) {
            if (!parse_switch(argument, &config->natural_scroll)) {
                return fail_parse(config, "expected on or off");
            }
        } else if (strcmp(start, "disable-while-typing") == 0) {
            if (!parse_switch(argument, &config->disable_while_typing)) {
                return fail_parse(config, "expected on or off");
            }
        } else if (strcmp(start, "middle-emulation") == 0) {
            if (!parse_switch(argument, &config->middle_emulation)) {
                return fail_parse(config, "expected on or off");
            }
        } else if (strcmp(start, "xkb-layout") == 0) {
            hikaru_copy(config->xkb_layout, sizeof(config->xkb_layout), argument);
        } else if (strcmp(start, "xkb-variant") == 0) {
            hikaru_copy(config->xkb_variant, sizeof(config->xkb_variant), argument);
        } else if (strcmp(start, "xkb-options") == 0) {
            hikaru_copy(config->xkb_options, sizeof(config->xkb_options), argument);
        } else if (strcmp(start, "repeat-rate") == 0) {
            if (!parse_number(argument, 0, 200, &config->repeat_rate)) {
                return fail_parse(config, "repeat-rate out of range");
            }
        } else if (strcmp(start, "repeat-delay") == 0) {
            if (!parse_number(argument, 0, 2000, &config->repeat_delay)) {
                return fail_parse(config, "repeat-delay out of range");
            }
        } else if (strcmp(start, "sheets") == 0) {
            if (!parse_number(argument, 1, 9, &config->sheets_per_workspace)) {
                return fail_parse(config, "sheets must be 1-9");
            }
        } else if (strcmp(start, "layout") == 0) {
            if (strcmp(argument, "split") == 0) config->layout = HIKARU_LAYOUT_SPLIT;
            else if (strcmp(argument, "stack") == 0) config->layout = HIKARU_LAYOUT_STACK;
            else if (strcmp(argument, "full") == 0) config->layout = HIKARU_LAYOUT_FULL;
            else if (strcmp(argument, "grid") == 0) config->layout = HIKARU_LAYOUT_GRID;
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
        hikaru_copy(config->locker, sizeof(config->locker), "hikaru-lock");
    }
    return true;
}

bool hikaru_config_load_path(struct hikaru_config *config, const char *path) {
    /* A FIFO/device must not block the compositor during a reload. Check the
     * opened descriptor, not the path before opening (which can change). */
    const int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) {
        return fail_parse(config, "unable to open configuration");
    }
    struct stat metadata;
    if (fstat(fd, &metadata) != 0 || !S_ISREG(metadata.st_mode) ||
        metadata.st_size < 0 || metadata.st_size > 65536) {
        close(fd);
        return fail_parse(config, "configuration must be a regular file of at most 65536 bytes");
    }
    FILE *file = fdopen(fd, "r");
    if (file == NULL) {
        close(fd);
        return fail_parse(config, "unable to read configuration");
    }
    const size_t size = (size_t)metadata.st_size;
    char *text = calloc(size + 1, 1);
    if (text == NULL || fread(text, 1, size, file) != size ||
        fgetc(file) != EOF || ferror(file)) {
        free(text);
        fclose(file);
        return fail_parse(config, "unable to read configuration or file changed size");
    }
    fclose(file);
    const bool ok = memchr(text, '\0', size) != NULL ?
        fail_parse(config, "configuration contains NUL bytes") : hikaru_config_parse(config, text);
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
        access(path, R_OK) == 0) {
        return hikaru_config_load_path(config, path);
    }
    if (home != NULL && snprintf(path, sizeof(path), "%s/.config/hikaru/hikaru.conf", home) > 0 &&
        access(path, R_OK) == 0) {
        return hikaru_config_load_path(config, path);
    }
    if (access("/etc/hikaru/hikaru.conf", R_OK) == 0) {
        return hikaru_config_load_path(config, "/etc/hikaru/hikaru.conf");
    }
    hikaru_config_defaults(config);
    config->error[0] = '\0';
    return true;
}

bool hikaru_config_apply_state(const struct hikaru_config *config, struct hikaru_state *state) {
    if (config == NULL || state == NULL || !hikaru_state_is_valid(state) ||
        config->workspace_count < 1 || config->workspace_count > HIKARU_MAX_WORKSPACES ||
        config->sheets_per_workspace < 1 || config->sheets_per_workspace > 9 ||
        config->layout < HIKARU_LAYOUT_SPLIT || config->layout > HIKARU_LAYOUT_GRID ||
        config->appearance.border_px < 0 || config->appearance.border_px > 32 ||
        config->appearance.gap_inner < 0 || config->appearance.gap_inner > 256 ||
        config->appearance.gap_outer < 0 || config->appearance.gap_outer > 256) {
        return false;
    }
    hikaru_state next = *state;
    next.appearance = config->appearance;
    for (int index = 0; index < config->workspace_count; ++index) {
        if (index == 0) {
            hikaru_copy(next.workspaces[0].name, sizeof(next.workspaces[0].name), config->workspaces[0]);
        } else if (index >= next.workspace_count &&
            !hikaru_state_add_workspace(&next, config->workspaces[index])) {
            return false;
        }
        if (!hikaru_state_ensure_sheets(&next, index, config->sheets_per_workspace)) {
            return false;
        }
        for (int sheet = 0; sheet < next.sheet_count; ++sheet) {
            if (next.sheets[sheet].workspace_index == index) {
                next.sheets[sheet].layout = config->layout;
            }
        }
    }
    if (!hikaru_state_is_valid(&next)) {
        return false;
    }
    *state = next;
    return true;
}

bool hikaru_config_can_reload(const struct hikaru_config *current, const struct hikaru_config *next) {
    /* Keyboard-group keymap updates are fallible per keyboard. Keep the live
     * map until a session restart. */
    return current != NULL && next != NULL &&
        strcmp(current->xkb_layout, next->xkb_layout) == 0 &&
        strcmp(current->xkb_variant, next->xkb_variant) == 0 &&
        strcmp(current->xkb_options, next->xkb_options) == 0;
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
