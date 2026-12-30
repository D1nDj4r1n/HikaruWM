/* Configuration is text parsed into structs. A failed parse does not change
 * a running session. apply_state copies onto a candidate and publishes only
 * when that candidate is valid. See docs/ARC/INTERN-READING.md section 3.
 */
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

static void add_gesture(struct hikaru_config *config, int fingers, enum hikaru_gesture_kind kind,
        enum hikaru_gesture_direction direction, const char *action_name);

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

static bool token_ok(const char *token);

/* Splits a program and its literal arguments into command. Every word must
 * pass token_ok: no path, no shell syntax. */
static bool parse_command(char *cursor, struct hikaru_exec *command) {
    command->argc = 0;
    while (isspace((unsigned char)*cursor)) {
        cursor += 1;
    }
    while (*cursor != '\0') {
        if (command->argc >= HIKARU_MAX_ARGV) {
            return false;
        }
        char *token = cursor;
        while (*cursor != '\0' && !isspace((unsigned char)*cursor)) {
            cursor += 1;
        }
        if (*cursor != '\0') {
            *cursor++ = '\0';
            while (isspace((unsigned char)*cursor)) {
                cursor += 1;
            }
        }
        if (!token_ok(token)) {
            return false;
        }
        hikaru_copy(command->argv[command->argc], HIKARU_ARGV_LEN, token);
        command->argc += 1;
    }
    return command->argc > 0;
}

static void set_terminal(struct hikaru_config *config, const struct hikaru_exec *command) {
    config->terminal_command = *command;
    hikaru_copy(config->terminal_command.name, sizeof(config->terminal_command.name), "terminal");
    hikaru_copy(config->terminal, sizeof(config->terminal), command->argv[0]);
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
    const struct hikaru_exec terminal = { .argv = {"foot"}, .argc = 1 };
    set_terminal(config, &terminal);
    hikaru_copy(config->locker, sizeof(config->locker), "hikaru-lock");
    hikaru_copy(config->xkb_layout, sizeof(config->xkb_layout), "us");
    config->cursor_size = 24;
    config->repeat_rate = 30;
    config->repeat_delay = 500;
    config->sheets_per_workspace = HIKARU_MAX_SHEETS_PER_WORKSPACE;
    config->layout = HIKARU_LAYOUT_GRID;
    config->tap_to_click = true;
    config->natural_scroll = true;
    config->disable_while_typing = true;
    config->middle_emulation = true;
    /* A one-pixel border on every window, gaps 0. Focus shows only as the
     * border color (ADR 0018). Colors are Hikaru noir (ADR 0026): ink, edge
     * and smoke greys, paper white for focus, red for urgency and modes. */
    set_color(&config->appearance.background, 0x0b, 0x0b, 0x0c);
    set_color(&config->appearance.focused, 0xf1, 0xee, 0xe8);
    set_color(&config->appearance.inactive, 0x3a, 0x3a, 0x3e);
    set_color(&config->appearance.unfocused, 0x2c, 0x2c, 0x30);
    set_color(&config->appearance.urgent, 0xe0, 0x28, 0x3c);
    config->appearance.border_px = 1;
    config->appearance.resize_edge_px = 4;
    config->appearance.animation_ms = 0;
    config->focus_follows_mouse = true;
    config->night_light = false;
    config->night_light_from = 20 * 60;
    config->night_light_to = 6 * 60;
    config->night_light_temperature = 4000;
    config->idle_lock_limit = HIKARU_IDLE_LIMIT_DEFAULT;
    const char *launcher[] = {"hikaru-menu"};
    const char *browser[] = {"firefox"};
    const char *screenshot[] = {"hikaru-screenshot"};
    const char *brighter[] = {"brightnessctl", "set", "+5%"};
    const char *dimmer[] = {"brightnessctl", "set", "5%-"};
    const char *louder[] = {"wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", "5%+"};
    const char *quieter[] = {"wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", "5%-"};
    const char *mute[] = {"wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "toggle"};
    const char *dismiss[] = {"makoctl", "dismiss"};
    add_exec(config, "launcher", launcher, 1);
    add_exec(config, "browser", browser, 1);
    add_exec(config, "screenshot", screenshot, 1);
    add_exec(config, "brighter", brighter, 3);
    add_exec(config, "dimmer", dimmer, 3);
    add_exec(config, "louder", louder, 4);
    add_exec(config, "quieter", quieter, 4);
    add_exec(config, "mute", mute, 3);
    add_exec(config, "dismiss", dismiss, 2);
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
    add_binding(config, 0, XKB_KEY_XF86AudioRaiseVolume, HIKARU_ACTION_EXEC, 5);
    add_binding(config, 0, XKB_KEY_XF86AudioLowerVolume, HIKARU_ACTION_EXEC, 6);
    add_binding(config, 0, XKB_KEY_XF86AudioMute, HIKARU_ACTION_EXEC, 7);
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
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_n, HIKARU_ACTION_EXEC, 8);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_N, HIKARU_ACTION_EXEC, 8);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_s, HIKARU_ACTION_TOGGLE_FLOAT, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_space, HIKARU_ACTION_TOGGLE_FLOAT, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_c, HIKARU_ACTION_LAYOUT_CYCLE, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_space, HIKARU_ACTION_LAYOUT_CYCLE, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_ALT, XKB_KEY_s, HIKARU_ACTION_LAYOUT, HIKARU_LAYOUT_SPLIT);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_ALT, XKB_KEY_t, HIKARU_ACTION_LAYOUT, HIKARU_LAYOUT_STACK);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_ALT, XKB_KEY_f, HIKARU_ACTION_LAYOUT, HIKARU_LAYOUT_FULL);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_ALT, XKB_KEY_g, HIKARU_ACTION_LAYOUT, HIKARU_LAYOUT_GRID);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_ALT, XKB_KEY_c, HIKARU_ACTION_LAYOUT, HIKARU_LAYOUT_SCROLL);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_g, HIKARU_ACTION_GROUP_TOGGLE, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_CTRL, XKB_KEY_g, HIKARU_ACTION_GROUP_NEXT, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_CTRL | HIKARU_MOD_SHIFT, XKB_KEY_g, HIKARU_ACTION_GROUP_ONLY, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_CTRL | HIKARU_MOD_SHIFT, XKB_KEY_G, HIKARU_ACTION_GROUP_ONLY, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_CTRL | HIKARU_MOD_SHIFT, XKB_KEY_v, HIKARU_ACTION_GROUP_CONSUME, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_CTRL | HIKARU_MOD_SHIFT, XKB_KEY_V, HIKARU_ACTION_GROUP_CONSUME, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_CTRL, XKB_KEY_n, HIKARU_ACTION_SHEET_NEXT, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_CTRL, XKB_KEY_p, HIKARU_ACTION_SHEET_PREVIOUS, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_CTRL, XKB_KEY_c, HIKARU_ACTION_CLIPBOARD_TAKE, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_CTRL, XKB_KEY_v, HIKARU_ACTION_CLIPBOARD_GIVE, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_m, HIKARU_ACTION_LOCKER, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_M, HIKARU_ACTION_LOCKER, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_c, HIKARU_ACTION_RELOAD, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_C, HIKARU_ACTION_RELOAD, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_r, HIKARU_ACTION_MODE, HIKARU_MODE_RESIZE);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_r, HIKARU_ACTION_MODE, HIKARU_MODE_MOVE);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_R, HIKARU_ACTION_MODE, HIKARU_MODE_MOVE);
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
    static const xkb_keysym_t shifted_digits[HIKARU_MAX_SHEETS_PER_WORKSPACE] = {
        XKB_KEY_exclam, XKB_KEY_at, XKB_KEY_numbersign, XKB_KEY_dollar, XKB_KEY_percent,
        XKB_KEY_asciicircum
    };
    for (int sheet = 0; sheet < HIKARU_MAX_SHEETS_PER_WORKSPACE; ++sheet) {
        add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_1 + sheet, HIKARU_ACTION_SHEET, sheet);
        add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_1 + sheet, HIKARU_ACTION_MOVE_SHEET, sheet);
        add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, shifted_digits[sheet], HIKARU_ACTION_MOVE_SHEET, sheet);
    }
    for (int workspace = 0; workspace < HIKARU_MAX_WORKSPACES; ++workspace) {
        add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_CTRL, XKB_KEY_1 + workspace,
            HIKARU_ACTION_MOVE_WORKSPACE, workspace);
        add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_ALT, XKB_KEY_1 + workspace,
            HIKARU_ACTION_WORKSPACE, workspace);
    }
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_bracketright, HIKARU_ACTION_MOVE_OUTPUT, -1);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_bracketleft, HIKARU_ACTION_MOVE_OUTPUT, -2);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_CTRL, XKB_KEY_bracketright, HIKARU_ACTION_FOCUS_OUTPUT, -1);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_CTRL, XKB_KEY_bracketleft, HIKARU_ACTION_FOCUS_OUTPUT, -2);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_u, HIKARU_ACTION_FOCUS_URGENT, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_grave, HIKARU_ACTION_FOCUS_BACK, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_grave, HIKARU_ACTION_WORKSPACE_BACK, 0);
    add_binding(config, HIKARU_MOD_LOGO | HIKARU_MOD_SHIFT, XKB_KEY_asciitilde, HIKARU_ACTION_WORKSPACE_BACK, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_minus, HIKARU_ACTION_SCRATCHPAD, 0);
    add_binding(config, HIKARU_MOD_LOGO, XKB_KEY_o, HIKARU_ACTION_MODE, HIKARU_MODE_OVERVIEW);
    add_gesture(config, 3, HIKARU_GESTURE_SWIPE, HIKARU_GESTURE_LEFT, "workspace-previous");
    add_gesture(config, 3, HIKARU_GESTURE_SWIPE, HIKARU_GESTURE_RIGHT, "workspace-next");
    add_gesture(config, 3, HIKARU_GESTURE_SWIPE, HIKARU_GESTURE_UP, "sheet-previous");
    add_gesture(config, 3, HIKARU_GESTURE_SWIPE, HIKARU_GESTURE_DOWN, "sheet-next");
}

static void add_gesture(struct hikaru_config *config, int fingers, enum hikaru_gesture_kind kind,
        enum hikaru_gesture_direction direction, const char *action_name) {
    struct hikaru_action action;
    if (config->gesture_count >= HIKARU_MAX_GESTURES || !hikaru_action_parse(action_name, &action)) {
        return;
    }
    config->gestures[config->gesture_count++] = (struct hikaru_gesture){
        .fingers = fingers, .kind = kind, .direction = direction,
        .action = action.type, .target_id = action.target_id
    };
}

static bool fail_parse(struct hikaru_config *config, const char *message) {
    hikaru_copy(config->error, sizeof(config->error), message);
    return false;
}

static bool parse_switch(const char *text, bool *value);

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

/* A time in seconds, or off, which is 0. */
static bool parse_seconds(const char *text, int *seconds) {
    if (strcmp(text, "off") == 0) {
        *seconds = 0;
        return true;
    }
    return parse_number(text, 0, HIKARU_IDLE_MAX_SECONDS, seconds);
}

/* H:MM or HH:MM, digits only. sscanf("%d") overflowed on long numbers and
 * accepted signs and blanks. */
static bool parse_clock(const char *text, int *minute) {
    if (text == NULL) {
        return false;
    }
    int hour = 0;
    size_t digits = 0;
    while (digits < 2 && text[digits] >= '0' && text[digits] <= '9') {
        hour = hour * 10 + (text[digits] - '0');
        digits += 1;
    }
    const char *rest = text + digits;
    if (digits == 0 || rest[0] != ':' || rest[1] < '0' || rest[1] > '9' ||
        rest[2] < '0' || rest[2] > '9' || rest[3] != '\0') {
        return false;
    }
    const int min = (rest[1] - '0') * 10 + (rest[2] - '0');
    if (hour > 23 || min > 59) {
        return false;
    }
    *minute = hour * 60 + min;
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

static bool parse_scale(const char *text, float *value) {
    char *end = NULL;
    errno = 0;
    const float parsed = strtof(text, &end);
    if (text == end || *end != '\0' || errno == ERANGE || !(parsed >= 0.25f && parsed <= 8.0f)) {
        return false;
    }
    *value = parsed;
    return true;
}

static bool parse_mode(const char *text, int *width, int *height, int *refresh_mhz) {
    const char *separator = strchr(text, 'x');
    char width_text[16];
    char height_text[16];
    if (separator == NULL || separator == text) {
        return false;
    }
    const size_t width_length = (size_t)(separator - text);
    if (width_length == 0 || width_length >= sizeof(width_text)) {
        return false;
    }
    memcpy(width_text, text, width_length);
    width_text[width_length] = '\0';
    if (!parse_number(width_text, 1, 65535, width)) {
        return false;
    }
    const char *rest = separator + 1;
    const char *at = strchr(rest, '@');
    if (at == NULL) {
        if (!parse_number(rest, 1, 65535, height)) {
            return false;
        }
        *refresh_mhz = 0;
        return true;
    }
    const size_t height_length = (size_t)(at - rest);
    if (height_length == 0 || height_length >= sizeof(height_text)) {
        return false;
    }
    memcpy(height_text, rest, height_length);
    height_text[height_length] = '\0';
    if (!parse_number(height_text, 1, 65535, height)) {
        return false;
    }
    char *end = NULL;
    errno = 0;
    const float hertz = strtof(at + 1, &end);
    if (at[1] == '\0' || end == at + 1 || *end != '\0' || errno == ERANGE ||
        !(hertz >= 1.0f && hertz <= 1000.0f)) {
        return false;
    }
    const int millihertz = (int)(hertz * 1000.0f + 0.5f);
    if (millihertz < 1) {
        return false;
    }
    *refresh_mhz = millihertz;
    return true;
}

static bool parse_position(const char *text, int *x, int *y) {
    const char *comma = strchr(text, ',');
    char x_text[16];
    if (comma == NULL || comma == text || strchr(comma + 1, ',') != NULL) {
        return false;
    }
    const size_t length = (size_t)(comma - text);
    if (length == 0 || length >= sizeof(x_text)) {
        return false;
    }
    memcpy(x_text, text, length);
    x_text[length] = '\0';
    return parse_number(x_text, -32768, 32767, x) && parse_number(comma + 1, -32768, 32767, y);
}

static bool parse_transform_name(const char *text, enum hikaru_output_transform *transform) {
    static const struct {
        const char *name;
        enum hikaru_output_transform value;
    } names[] = {
        {"normal", HIKARU_TRANSFORM_NORMAL},
        {"0", HIKARU_TRANSFORM_NORMAL},
        {"90", HIKARU_TRANSFORM_90},
        {"180", HIKARU_TRANSFORM_180},
        {"270", HIKARU_TRANSFORM_270},
        {"flipped", HIKARU_TRANSFORM_FLIPPED},
        {"flipped-90", HIKARU_TRANSFORM_FLIPPED_90},
        {"flipped-180", HIKARU_TRANSFORM_FLIPPED_180},
        {"flipped-270", HIKARU_TRANSFORM_FLIPPED_270}
    };
    for (size_t index = 0; index < sizeof(names) / sizeof(names[0]); ++index) {
        if (strcmp(text, names[index].name) == 0) {
            *transform = names[index].value;
            return true;
        }
    }
    return false;
}

static bool take_token(char **cursor, char **token) {
    char *text = *cursor;
    if (text == NULL || *text == '\0') {
        return false;
    }
    *token = text;
    while (*text != '\0' && !isspace((unsigned char)*text)) {
        text += 1;
    }
    if (*text != '\0') {
        *text++ = '\0';
        while (isspace((unsigned char)*text)) {
            text += 1;
        }
    }
    *cursor = text;
    return true;
}

static bool parse_output_line(struct hikaru_config *config, char *argument) {
    char *cursor = argument;
    char *name = NULL;
    if (!take_token(&cursor, &name) || !token_ok(name) || strlen(name) >= HIKARU_NAME_LEN) {
        return fail_parse(config, "invalid output name");
    }
    struct hikaru_output_profile profile;
    memset(&profile, 0, sizeof(profile));
    profile.enabled = -1;
    hikaru_copy(profile.name, sizeof(profile.name), name);
    bool seen_mode = false;
    bool seen_position = false;
    bool seen_scale = false;
    bool seen_transform = false;
    bool seen_enabled = false;
    bool seen_workspace = false;
    bool seen_serial = false;
    bool seen_adaptive = false;
    while (*cursor != '\0') {
        char *token = NULL;
        if (!take_token(&cursor, &token)) {
            break;
        }
        if (strcmp(token, "mode") == 0) {
            char *value = NULL;
            if (seen_mode || !take_token(&cursor, &value) ||
                !parse_mode(value, &profile.width, &profile.height, &profile.refresh_mhz)) {
                return fail_parse(config, "invalid output mode");
            }
            seen_mode = true;
            profile.has_mode = true;
        } else if (strcmp(token, "position") == 0) {
            char *value = NULL;
            if (seen_position || !take_token(&cursor, &value) ||
                !parse_position(value, &profile.x, &profile.y)) {
                return fail_parse(config, "invalid output position");
            }
            seen_position = true;
            profile.has_position = true;
        } else if (strcmp(token, "scale") == 0) {
            char *value = NULL;
            if (seen_scale || !take_token(&cursor, &value) || !parse_scale(value, &profile.scale)) {
                return fail_parse(config, "invalid output scale");
            }
            seen_scale = true;
            profile.has_scale = true;
        } else if (strcmp(token, "transform") == 0) {
            char *value = NULL;
            if (seen_transform || !take_token(&cursor, &value) ||
                !parse_transform_name(value, &profile.transform)) {
                return fail_parse(config, "invalid output transform");
            }
            seen_transform = true;
            profile.has_transform = true;
        } else if (strcmp(token, "enable") == 0 || strcmp(token, "disable") == 0) {
            if (seen_enabled) {
                return fail_parse(config, "invalid output enable");
            }
            seen_enabled = true;
            profile.enabled = strcmp(token, "enable") == 0 ? 1 : 0;
        } else if (strcmp(token, "workspace") == 0) {
            char *value = NULL;
            if (seen_workspace || !take_token(&cursor, &value) || !token_ok(value) ||
                strlen(value) >= HIKARU_NAME_LEN) {
                return fail_parse(config, "invalid output workspace");
            }
            seen_workspace = true;
            hikaru_copy(profile.workspace, sizeof(profile.workspace), value);
        } else if (strcmp(token, "serial") == 0) {
            char *value = NULL;
            if (seen_serial || !take_token(&cursor, &value) || !token_ok(value) ||
                strlen(value) >= HIKARU_OUTPUT_SERIAL_LEN) {
                return fail_parse(config, "invalid output serial");
            }
            seen_serial = true;
            hikaru_copy(profile.serial, sizeof(profile.serial), value);
        } else if (strcmp(token, "adaptive-sync") == 0) {
            char *value = NULL;
            bool enabled = false;
            if (seen_adaptive || !take_token(&cursor, &value) || !parse_switch(value, &enabled)) {
                return fail_parse(config, "invalid output adaptive sync");
            }
            seen_adaptive = true;
            profile.has_adaptive_sync = true;
            profile.adaptive_sync = enabled;
        } else {
            return fail_parse(config, "invalid output option");
        }
    }
    int slot = -1;
    for (int index = 0; index < config->output_profile_count; ++index) {
        const struct hikaru_output_profile *existing = &config->output_profiles[index];
        const bool same_serial = profile.serial[0] != '\0' &&
            strcmp(existing->serial, profile.serial) == 0;
        const bool same_connector = profile.serial[0] == '\0' && existing->serial[0] == '\0' &&
            strcmp(existing->name, profile.name) == 0;
        if (same_serial || same_connector) {
            slot = index;
            break;
        }
    }
    if (slot < 0) {
        if (config->output_profile_count >= HIKARU_MAX_OUTPUT_PROFILES) {
            return fail_parse(config, "too many output profiles");
        }
        slot = config->output_profile_count++;
    }
    config->output_profiles[slot] = profile;
    return true;
}

static bool parse_accel(const char *text, double *value) {
    char *end = NULL;
    errno = 0;
    const double parsed = strtod(text, &end);
    if (text == NULL || text == end || *end != '\0' || errno == ERANGE ||
        !(parsed >= -1.0 && parsed <= 1.0)) {
        return false;
    }
    *value = parsed;
    return true;
}

static bool parse_factor(const char *text, double minimum, double maximum, double *value) {
    char *end = NULL;
    errno = 0;
    const double parsed = strtod(text, &end);
    if (text == NULL || text == end || *end != '\0' || errno == ERANGE ||
        !(parsed >= minimum && parsed <= maximum)) {
        return false;
    }
    *value = parsed;
    return true;
}

static bool parse_click_method(const char *text, enum hikaru_click_method *method) {
    if (strcmp(text, "none") == 0) {
        *method = HIKARU_CLICK_NONE;
    } else if (strcmp(text, "button-areas") == 0) {
        *method = HIKARU_CLICK_BUTTON_AREAS;
    } else if (strcmp(text, "clickfinger") == 0) {
        *method = HIKARU_CLICK_CLICKFINGER;
    } else {
        return false;
    }
    return true;
}

static bool title_token_ok(const char *token) {
    if (token == NULL || token[0] == '\0' || strlen(token) >= HIKARU_TITLE_LEN) {
        return false;
    }
    for (const unsigned char *letter = (const unsigned char *)token; *letter != '\0'; ++letter) {
        if (*letter < ' ' || *letter == 0x7f) {
            return false;
        }
    }
    return true;
}

static bool take_phrase(char **cursor, char **token, char *storage, size_t storage_size) {
    char *text = *cursor;
    while (text != NULL && isspace((unsigned char)*text)) {
        text += 1;
    }
    if (text != NULL && *text == '"') {
        size_t length = 0;
        text += 1;
        while (text[length] != '\0' && text[length] != '"') {
            length += 1;
        }
        if (text[length] != '"' || length == 0 || length >= storage_size) {
            return false;
        }
        memcpy(storage, text, length);
        storage[length] = '\0';
        text += length + 1;
        while (isspace((unsigned char)*text)) {
            text += 1;
        }
        *cursor = text;
        *token = storage;
        return true;
    }
    return take_token(cursor, token);
}

static bool app_id_ok(const char *token) {
    if (token == NULL || token[0] == '\0' || strlen(token) >= HIKARU_TITLE_LEN) {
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

static bool parse_window_rule(struct hikaru_config *config, char *argument) {
    char *cursor = argument;
    char *app_id = NULL;
    if (!take_token(&cursor, &app_id) || !app_id_ok(app_id)) {
        return fail_parse(config, "invalid window rule");
    }
    struct hikaru_window_rule rule;
    memset(&rule, 0, sizeof(rule));
    rule.sheet_ordinal = -1;
    if (strcmp(app_id, "*") != 0) {
        hikaru_copy(rule.app_id, sizeof(rule.app_id), app_id);
    }
    bool seen_workspace = false;
    bool seen_sheet = false;
    bool seen_arrangement = false;
    bool seen_title = false;
    bool seen_type = false;
    while (*cursor != '\0') {
        char *token = NULL;
        if (!take_token(&cursor, &token)) {
            break;
        }
        if (strcmp(token, "workspace") == 0) {
            char *value = NULL;
            if (seen_workspace || !take_token(&cursor, &value) || !token_ok(value) ||
                strlen(value) >= HIKARU_NAME_LEN) {
                return fail_parse(config, "invalid window rule workspace");
            }
            seen_workspace = true;
            hikaru_copy(rule.workspace, sizeof(rule.workspace), value);
        } else if (strcmp(token, "sheet") == 0) {
            char *value = NULL;
            int number = 0;
            if (seen_sheet || !take_token(&cursor, &value) ||
                !parse_number(value, 1, HIKARU_MAX_SHEETS_PER_WORKSPACE, &number)) {
                return fail_parse(config, "invalid window rule sheet");
            }
            seen_sheet = true;
            rule.sheet_ordinal = number - 1;
        } else if (strcmp(token, "tiled") == 0 || strcmp(token, "floating") == 0) {
            if (seen_arrangement) {
                return fail_parse(config, "invalid window rule arrangement");
            }
            seen_arrangement = true;
            rule.arrangement = strcmp(token, "floating") == 0 ?
                HIKARU_RULE_ARRANGE_FLOATING : HIKARU_RULE_ARRANGE_TILED;
        } else if (strcmp(token, "title") == 0) {
            char storage[HIKARU_TITLE_LEN];
            char *value = NULL;
            if (seen_title || !take_phrase(&cursor, &value, storage, sizeof(storage)) ||
                !title_token_ok(value)) {
                return fail_parse(config, "invalid window rule title");
            }
            seen_title = true;
            hikaru_copy(rule.title, sizeof(rule.title), value);
        } else if (strcmp(token, "type") == 0) {
            char *value = NULL;
            if (seen_type || !take_token(&cursor, &value)) {
                return fail_parse(config, "invalid window rule type");
            }
            if (strcmp(value, "dialog") == 0) {
                rule.type = HIKARU_RULE_TYPE_DIALOG;
            } else if (strcmp(value, "normal") == 0) {
                rule.type = HIKARU_RULE_TYPE_NORMAL;
            } else if (strcmp(value, "any") == 0) {
                rule.type = HIKARU_RULE_TYPE_ANY;
            } else {
                return fail_parse(config, "invalid window rule type");
            }
            seen_type = true;
        } else {
            return fail_parse(config, "invalid window rule");
        }
    }
    if (!seen_workspace && !seen_sheet && !seen_arrangement) {
        return fail_parse(config, "window rule needs a placement");
    }
    int slot = -1;
    for (int index = 0; index < config->window_rule_count; ++index) {
        const struct hikaru_window_rule *existing = &config->window_rules[index];
        if (strcmp(existing->app_id, rule.app_id) == 0 && strcmp(existing->title, rule.title) == 0 &&
            existing->type == rule.type) {
            slot = index;
            break;
        }
    }
    if (slot < 0) {
        if (config->window_rule_count >= HIKARU_MAX_WINDOW_RULES) {
            return fail_parse(config, "too many window rules");
        }
        slot = config->window_rule_count++;
    }
    config->window_rules[slot] = rule;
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

static char *skip_space(char *text) {
    while (isspace((unsigned char)*text)) {
        text += 1;
    }
    return text;
}

static bool read_input_name(char **cursor, char *name, size_t name_size) {
    char *text = skip_space(*cursor);
    if (*text == '"') {
        size_t length = 0;
        text += 1;
        while (*text != '\0' && *text != '"') {
            const unsigned char byte = (unsigned char)*text;
            if (byte < 0x20 || byte == 0x7f || length + 1 >= name_size) {
                return false;
            }
            name[length++] = *text++;
        }
        if (*text != '"' || length == 0) {
            return false;
        }
        name[length] = '\0';
        *cursor = text + 1;
        return true;
    }
    char *token = NULL;
    if (!take_token(&text, &token) || !token_ok(token)) {
        return false;
    }
    hikaru_copy(name, name_size, token);
    *cursor = text;
    return true;
}

static int replace_input_profile(struct hikaru_config *config, const char *name) {
    for (int index = 0; index < config->input_profile_count; ++index) {
        if (strcmp(config->input_profiles[index].name, name) == 0) {
            memset(&config->input_profiles[index], 0, sizeof(config->input_profiles[index]));
            hikaru_copy(config->input_profiles[index].name, HIKARU_INPUT_NAME_LEN, name);
            return index;
        }
    }
    if (config->input_profile_count >= HIKARU_MAX_INPUT_PROFILES) {
        return -1;
    }
    const int slot = config->input_profile_count++;
    memset(&config->input_profiles[slot], 0, sizeof(config->input_profiles[slot]));
    hikaru_copy(config->input_profiles[slot].name, HIKARU_INPUT_NAME_LEN, name);
    return slot;
}

static bool parse_input_line(struct hikaru_config *config, char *argument) {
    char name[HIKARU_INPUT_NAME_LEN];
    char *cursor = argument;
    if (!read_input_name(&cursor, name, sizeof(name))) {
        return fail_parse(config, "invalid input device name");
    }
    const int slot = replace_input_profile(config, name);
    if (slot < 0) {
        return fail_parse(config, "too many input profiles");
    }
    struct hikaru_input_profile *profile = &config->input_profiles[slot];
    for (;;) {
        char *key = NULL;
        char *value = NULL;
        bool enabled = false;
        cursor = skip_space(cursor);
        if (*cursor == '\0') {
            return true;
        }
        if (!take_token(&cursor, &key) || !take_token(&cursor, &value)) {
            return fail_parse(config, "input setting needs a value");
        }
        if (strcmp(key, "tap") == 0) {
            if (!parse_switch(value, &enabled)) {
                return fail_parse(config, "expected on or off");
            }
            profile->has_tap = true;
            profile->tap_to_click = enabled;
        } else if (strcmp(key, "natural-scroll") == 0) {
            if (!parse_switch(value, &enabled)) {
                return fail_parse(config, "expected on or off");
            }
            profile->has_natural_scroll = true;
            profile->natural_scroll = enabled;
        } else if (strcmp(key, "dwt") == 0) {
            if (!parse_switch(value, &enabled)) {
                return fail_parse(config, "expected on or off");
            }
            profile->has_dwt = true;
            profile->disable_while_typing = enabled;
        } else if (strcmp(key, "middle-emulation") == 0) {
            if (!parse_switch(value, &enabled)) {
                return fail_parse(config, "expected on or off");
            }
            profile->has_middle = true;
            profile->middle_emulation = enabled;
        } else if (strcmp(key, "left-handed") == 0) {
            if (!parse_switch(value, &enabled)) {
                return fail_parse(config, "expected on or off");
            }
            profile->has_left_handed = true;
            profile->left_handed = enabled;
        } else if (strcmp(key, "accel") == 0) {
            if (!parse_accel(value, &profile->accel)) {
                return fail_parse(config, "pointer-accel must be -1 to 1");
            }
            profile->has_accel = true;
        } else if (strcmp(key, "accel-profile") == 0) {
            if (strcmp(value, "adaptive") == 0) {
                profile->accel_profile = HIKARU_POINTER_ACCEL_ADAPTIVE;
            } else if (strcmp(value, "flat") == 0) {
                profile->accel_profile = HIKARU_POINTER_ACCEL_FLAT;
            } else {
                return fail_parse(config, "pointer-accel-profile must be adaptive or flat");
            }
        } else if (strcmp(key, "click-method") == 0) {
            if (!parse_click_method(value, &profile->click_method)) {
                return fail_parse(config, "click-method must be none, button-areas, or clickfinger");
            }
        } else if (strcmp(key, "drag-lock") == 0) {
            if (!parse_switch(value, &enabled)) {
                return fail_parse(config, "expected on or off");
            }
            profile->has_drag_lock = true;
            profile->drag_lock = enabled;
        } else if (strcmp(key, "scroll-factor") == 0) {
            if (!parse_factor(value, 0.1, 10.0, &profile->scroll_factor)) {
                return fail_parse(config, "scroll-factor must be 0.1 to 10");
            }
            profile->has_scroll_factor = true;
        } else if (strcmp(key, "events") == 0) {
            if (strcmp(value, "enabled") == 0) {
                profile->send_events = HIKARU_SEND_EVENTS_ENABLED;
            } else if (strcmp(value, "disabled") == 0) {
                profile->send_events = HIKARU_SEND_EVENTS_DISABLED;
            } else {
                return fail_parse(config, "events must be enabled or disabled");
            }
        } else if (strcmp(key, "map-to-output") == 0) {
            if (strcmp(value, "none") == 0) {
                profile->map_output[0] = '\0';
            } else if (!token_ok(value) || strlen(value) >= HIKARU_NAME_LEN) {
                return fail_parse(config, "invalid map-to-output");
            } else {
                hikaru_copy(profile->map_output, sizeof(profile->map_output), value);
            }
            profile->has_map_output = true;
        } else if (strcmp(key, "calibration") == 0) {
            double matrix[6];
            if (!parse_factor(value, -10.0, 10.0, &matrix[0])) {
                return fail_parse(config, "calibration needs six coefficients");
            }
            for (int index = 1; index < 6; ++index) {
                char *coefficient = NULL;
                if (!take_token(&cursor, &coefficient) ||
                    !parse_factor(coefficient, -10.0, 10.0, &matrix[index])) {
                    return fail_parse(config, "calibration needs six coefficients");
                }
            }
            memcpy(profile->calibration, matrix, sizeof(matrix));
            profile->has_calibration = true;
        } else {
            return fail_parse(config, "unknown input setting");
        }
    }
}

static bool parse_gesture(struct hikaru_config *config, char *argument) {
    char *cursor = argument;
    char *token = NULL;
    int fingers = 0;
    enum hikaru_gesture_kind kind = HIKARU_GESTURE_SWIPE;
    enum hikaru_gesture_direction direction = HIKARU_GESTURE_NONE;
    enum hikaru_action_type action = HIKARU_ACTION_FOCUS_VIEW;
    int target = 0;
    if (!take_token(&cursor, &token) || !parse_number(token, 2, 5, &fingers) ||
        !take_token(&cursor, &token)) {
        return fail_parse(config, "invalid gesture");
    }
    if (strcmp(token, "swipe") == 0) kind = HIKARU_GESTURE_SWIPE;
    else if (strcmp(token, "pinch") == 0) kind = HIKARU_GESTURE_PINCH;
    else if (strcmp(token, "hold") == 0) kind = HIKARU_GESTURE_HOLD;
    else return fail_parse(config, "invalid gesture");
    if (!take_token(&cursor, &token)) {
        return fail_parse(config, "invalid gesture");
    }
    if (strcmp(token, "left") == 0) direction = HIKARU_GESTURE_LEFT;
    else if (strcmp(token, "right") == 0) direction = HIKARU_GESTURE_RIGHT;
    else if (strcmp(token, "up") == 0) direction = HIKARU_GESTURE_UP;
    else if (strcmp(token, "down") == 0) direction = HIKARU_GESTURE_DOWN;
    else if (strcmp(token, "in") == 0) direction = HIKARU_GESTURE_IN;
    else if (strcmp(token, "out") == 0) direction = HIKARU_GESTURE_OUT;
    else if (strcmp(token, "none") == 0) direction = HIKARU_GESTURE_NONE;
    else return fail_parse(config, "invalid gesture direction");
    if ((kind == HIKARU_GESTURE_SWIPE && direction != HIKARU_GESTURE_LEFT &&
            direction != HIKARU_GESTURE_RIGHT && direction != HIKARU_GESTURE_UP &&
            direction != HIKARU_GESTURE_DOWN) ||
        (kind == HIKARU_GESTURE_PINCH && direction != HIKARU_GESTURE_IN &&
            direction != HIKARU_GESTURE_OUT) ||
        (kind == HIKARU_GESTURE_HOLD && direction != HIKARU_GESTURE_NONE)) {
        return fail_parse(config, "invalid gesture direction");
    }
    cursor = skip_space(cursor);
    if (cursor[0] == '\0' || !parse_action(cursor, &action, &target)) {
        return fail_parse(config, "invalid gesture action");
    }
    for (int index = 0; index < config->gesture_count; ++index) {
        struct hikaru_gesture *existing = &config->gestures[index];
        if (existing->fingers == fingers && existing->kind == kind && existing->direction == direction) {
            existing->action = action;
            existing->target_id = target;
            return true;
        }
    }
    if (config->gesture_count >= HIKARU_MAX_GESTURES) {
        return fail_parse(config, "too many gestures");
    }
    config->gestures[config->gesture_count++] = (struct hikaru_gesture){
        .fingers = fingers, .kind = kind, .direction = direction, .action = action, .target_id = target
    };
    return true;
}

/* NAME #rrggbb. The name is that of a jail and of a directory. */
static bool parse_jail(struct hikaru_config *config, char *argument) {
    char *rest = NULL;
    const char *name = strtok_r(argument, " \t", &rest);
    const char *color = strtok_r(NULL, " \t", &rest);
    struct hikaru_jail jail = {0};
    if (name == NULL || color == NULL || strtok_r(NULL, " \t", &rest) != NULL ||
        !parse_color(color, &jail.color)) {
        return fail_parse(config, "jail needs a name and a color such as #5f87af");
    }
    bool ok = isalnum((unsigned char)name[0]) && strlen(name) < sizeof(jail.name) &&
        strcmp(name, HIKARU_JAIL_UNKNOWN) != 0;
    for (const char *letter = name; ok && *letter != '\0'; ++letter) {
        ok = isalnum((unsigned char)*letter) || strchr("._-", *letter) != NULL;
    }
    if (!ok) {
        return fail_parse(config, "invalid jail name");
    }
    hikaru_copy(jail.name, sizeof(jail.name), name);
    int index = 0;
    while (index < config->jail_count && strcmp(config->jails[index].name, name) != 0) {
        index += 1;
    }
    if (index == HIKARU_MAX_JAILS) {
        return fail_parse(config, "too many jails");
    }
    config->jails[index] = jail;
    config->jail_count += index == config->jail_count ? 1 : 0;
    return true;
}

/* any, off, or the exec commands that may copy the screen. */
static bool resolve_capture(struct hikaru_config *config, char *names) {
    if (strcmp(names, "any") == 0) {
        config->capture = HIKARU_CAPTURE_ANY;
        return true;
    }
    if (strcmp(names, "off") == 0) {
        config->capture = HIKARU_CAPTURE_OFF;
        return true;
    }
    config->capture = HIKARU_CAPTURE_COMMANDS;
    char *rest = NULL;
    for (char *name = strtok_r(names, " \t", &rest); name != NULL; name = strtok_r(NULL, " \t", &rest)) {
        const int index = command_index(config, name);
        if (index < 0) {
            char message[sizeof(config->error)];
            snprintf(message, sizeof(message), "capture: no exec command is called %.64s", name);
            return fail_parse(config, message);
        }
        config->commands[index].capture = true;
    }
    return true;
}

/* *line_number is the file line being parsed, or 0 once the line loop ends,
 * so the caller can tell a line error from a whole-file one. */
static bool parse_text(struct hikaru_config *config, const char *text, int *line_number) {
    hikaru_config_defaults(config);
    config->binding_count = 0;
    config->workspace_count = 0;
    if (text == NULL) {
        return fail_parse(config, "missing configuration text");
    }
    char line[512];
    char capture[sizeof(line)] = "any";
    bool limit_given = false;
    const char *cursor = text;
    while (*cursor != '\0') {
        size_t length = 0;
        while (cursor[length] != '\0' && cursor[length] != '\n') {
            length += 1;
        }
        *line_number += 1;
        /* Never split a line: its tail would be read as a setting of its own. */
        if (length >= sizeof(line)) {
            return fail_parse(config, "line is too long");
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
        if (strcmp(start, "terminal") == 0) {
            struct hikaru_exec command = {0};
            if (!parse_command(argument, &command)) {
                return fail_parse(config, "command must be an unqualified name");
            }
            set_terminal(config, &command);
        } else if (strcmp(start, "locker") == 0) {
            if (!token_ok(argument)) {
                return fail_parse(config, "command must be an unqualified name");
            }
            hikaru_copy(config->locker, sizeof(config->locker), argument);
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
            struct hikaru_exec command = {0};
            if (!command_name_ok(name) || !parse_command(cursor, &command)) {
                return fail_parse(config, "invalid exec command");
            }
            int index = command_index(config, name);
            if (index < 0) {
                if (config->command_count >= HIKARU_MAX_COMMANDS) {
                    return fail_parse(config, "too many exec commands");
                }
                index = config->command_count++;
            }
            hikaru_copy(command.name, sizeof(command.name), name);
            config->commands[index] = command;
        } else if (strcmp(start, "jail") == 0) {
            if (!parse_jail(config, argument)) {
                return false;
            }
        } else if (strcmp(start, "capture") == 0) {
            /* Names are looked up at the end: exec lines may follow. */
            if (argument[0] == '\0' || strlen(argument) >= sizeof(capture)) {
                return fail_parse(config, "capture needs any, off, or names of exec commands");
            }
            hikaru_copy(capture, sizeof(capture), argument);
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
        } else if (strcmp(start, "focus-border") == 0) {
            /* Obsolete since ADR 0018: one border width for every window.
             * Still parsed so an older file loads; it has no effect. */
            int ignored = 0;
            config->focus_border_obsolete = true;
            if (!parse_number(argument, 0, 32, &ignored)) {
                return fail_parse(config, "focus-border out of range");
            }
        } else if (strcmp(start, "resize-edge") == 0) {
            if (!parse_number(argument, 0, 32, &config->appearance.resize_edge_px)) {
                return fail_parse(config, "resize-edge out of range");
            }
        } else if (strcmp(start, "animation-ms") == 0) {
            if (!parse_number(argument, 0, 1000, &config->appearance.animation_ms)) {
                return fail_parse(config, "animation-ms out of range");
            }
        } else if (strcmp(start, "gamma-temperature") == 0) {
            int temperature = 0;
            if (!parse_number(argument, 0, 25000, &temperature) ||
                (temperature != 0 && temperature < 1000)) {
                return fail_parse(config, "gamma-temperature must be 0 or 1000-25000");
            }
            config->gamma_temperature = temperature;
        } else if (strcmp(start, "focus-follows-mouse") == 0) {
            if (!parse_switch(argument, &config->focus_follows_mouse)) {
                return fail_parse(config, "expected on or off");
            }
        } else if (strcmp(start, "night-light") == 0) {
            if (!parse_switch(argument, &config->night_light)) {
                return fail_parse(config, "expected on or off");
            }
        } else if (strcmp(start, "night-light-from") == 0) {
            int minute = 0;
            if (!parse_clock(argument, &minute) || minute == config->night_light_to) {
                return fail_parse(config, "night-light-from must be HH:MM and differ from night-light-to");
            }
            config->night_light_from = minute;
        } else if (strcmp(start, "night-light-to") == 0) {
            int minute = 0;
            if (!parse_clock(argument, &minute) || minute == config->night_light_from) {
                return fail_parse(config, "night-light-to must be HH:MM and differ from night-light-from");
            }
            config->night_light_to = minute;
        } else if (strcmp(start, "night-light-temperature") == 0) {
            int temperature = 0;
            if (!parse_number(argument, 1000, 25000, &temperature)) {
                return fail_parse(config, "night-light-temperature must be 1000-25000");
            }
            config->night_light_temperature = temperature;
        } else if (strcmp(start, "allow-tearing") == 0) {
            if (!parse_switch(argument, &config->allow_tearing)) {
                return fail_parse(config, "expected on or off");
            }
        } else if (strcmp(start, "blur") == 0) {
            if (strcmp(argument, "off") == 0) {
                config->blur = HIKARU_BLUR_OFF;
            } else if (strcmp(argument, "dim") == 0) {
                config->blur = HIKARU_BLUR_DIM;
            } else {
                return fail_parse(config, "blur must be off or dim");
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
        } else if (strcmp(start, "pointer-accel") == 0) {
            if (!parse_accel(argument, &config->pointer_accel)) {
                return fail_parse(config, "pointer-accel must be -1 to 1");
            }
            config->has_pointer_accel = true;
        } else if (strcmp(start, "pointer-accel-profile") == 0) {
            if (strcmp(argument, "adaptive") == 0) {
                config->pointer_accel_profile = HIKARU_POINTER_ACCEL_ADAPTIVE;
            } else if (strcmp(argument, "flat") == 0) {
                config->pointer_accel_profile = HIKARU_POINTER_ACCEL_FLAT;
            } else {
                return fail_parse(config, "pointer-accel-profile must be adaptive or flat");
            }
        } else if (strcmp(start, "click-method") == 0) {
            if (!parse_click_method(argument, &config->click_method)) {
                return fail_parse(config, "click-method must be none, button-areas, or clickfinger");
            }
        } else if (strcmp(start, "drag-lock") == 0) {
            if (!parse_switch(argument, &config->drag_lock)) {
                return fail_parse(config, "expected on or off");
            }
            config->has_drag_lock = true;
        } else if (strcmp(start, "scroll-factor") == 0) {
            if (!parse_factor(argument, 0.1, 10.0, &config->scroll_factor)) {
                return fail_parse(config, "scroll-factor must be 0.1 to 10");
            }
            config->has_scroll_factor = true;
        } else if (strcmp(start, "shortcuts-inhibit") == 0) {
            if (strcmp(argument, "on") == 0) {
                config->shortcut_inhibit = HIKARU_SHORTCUT_INHIBIT_ON;
            } else if (strcmp(argument, "fullscreen") == 0) {
                config->shortcut_inhibit = HIKARU_SHORTCUT_INHIBIT_FULLSCREEN;
            } else if (strcmp(argument, "off") == 0) {
                config->shortcut_inhibit = HIKARU_SHORTCUT_INHIBIT_OFF;
            } else {
                return fail_parse(config, "shortcuts-inhibit must be on, fullscreen, or off");
            }
        } else if (strcmp(start, "window-rule") == 0) {
            if (!parse_window_rule(config, argument)) {
                return false;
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
        } else if (strcmp(start, "idle-lock") == 0) {
            if (!parse_seconds(argument, &config->idle_lock)) {
                return fail_parse(config, "idle-lock must be off or at most 86400 seconds");
            }
        } else if (strcmp(start, "idle-lock-limit") == 0) {
            if (!parse_seconds(argument, &config->idle_lock_limit)) {
                return fail_parse(config, "idle-lock-limit must be off or at most 86400 seconds");
            }
            limit_given = true;
        } else if (strcmp(start, "sheets") == 0) {
            if (!parse_number(argument, 1, HIKARU_MAX_SHEETS_PER_WORKSPACE, &config->sheets_per_workspace)) {
                return fail_parse(config, "sheets must be 1-6");
            }
        } else if (strcmp(start, "layout") == 0) {
            if (strcmp(argument, "split") == 0) config->layout = HIKARU_LAYOUT_SPLIT;
            else if (strcmp(argument, "stack") == 0) config->layout = HIKARU_LAYOUT_STACK;
            else if (strcmp(argument, "full") == 0) config->layout = HIKARU_LAYOUT_FULL;
            else if (strcmp(argument, "grid") == 0) config->layout = HIKARU_LAYOUT_GRID;
            else if (strcmp(argument, "scroll") == 0) config->layout = HIKARU_LAYOUT_SCROLL;
            else return fail_parse(config, "layout must be split, stack, full, grid, or scroll");
        } else if (strcmp(start, "input") == 0) {
            if (!parse_input_line(config, argument)) {
                return false;
            }
        } else if (strcmp(start, "output") == 0) {
            if (!parse_output_line(config, argument)) {
                return false;
            }
        } else if (strcmp(start, "workspace") == 0) {
            if (argument[0] == '\0' || config->workspace_count >= HIKARU_MAX_WORKSPACES) {
                return fail_parse(config, "invalid workspace");
            }
            hikaru_copy(config->workspaces[config->workspace_count++], HIKARU_NAME_LEN, argument);
        } else if (strcmp(start, "gesture") == 0) {
            if (!parse_gesture(config, argument)) {
                return false;
            }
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
    *line_number = 0;
    if (config->workspace_count == 0) {
        hikaru_copy(config->workspaces[0], HIKARU_NAME_LEN, "default");
        config->workspace_count = 1;
    }
    for (int index = 0; index < config->window_rule_count; ++index) {
        const char *workspace = config->window_rules[index].workspace;
        if (workspace[0] == '\0') {
            continue;
        }
        bool found = false;
        for (int name = 0; name < config->workspace_count; ++name) {
            if (strcmp(config->workspaces[name], workspace) == 0) {
                found = true;
                break;
            }
        }
        if (!found) {
            return fail_parse(config, "window rule workspace is unknown");
        }
    }
    if (!resolve_capture(config, capture)) {
        return false;
    }
    if (config->idle_lock_limit != 0 && config->idle_lock_limit < config->idle_lock) {
        if (limit_given) {
            return fail_parse(config, "idle-lock-limit is shorter than idle-lock");
        }
        config->idle_lock_limit = config->idle_lock;
    }
    if (config->binding_count == 0) {
        struct hikaru_config defaults;
        hikaru_config_defaults(&defaults);
        memcpy(config->bindings, defaults.bindings, sizeof(defaults.bindings[0]) * (size_t)defaults.binding_count);
        config->binding_count = defaults.binding_count;
    }
    if (config->terminal_command.argc < 1) {
        const struct hikaru_exec terminal = { .argv = {"foot"}, .argc = 1 };
        set_terminal(config, &terminal);
    }
    if (config->locker[0] == '\0') {
        hikaru_copy(config->locker, sizeof(config->locker), "hikaru-lock");
    }
    return true;
}

bool hikaru_config_parse(struct hikaru_config *config, const char *text) {
    int line_number = 0;
    if (parse_text(config, text, &line_number)) {
        return true;
    }
    if (line_number > 0) {
        char message[sizeof(config->error)];
        if (snprintf(message, sizeof(message), "line %d: %s", line_number, config->error) > 0) {
            hikaru_copy(config->error, sizeof(config->error), message);
        }
    }
    return false;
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

static bool readable_at(char *path, size_t size, const char *directory, const char *suffix) {
    const int length = snprintf(path, size, "%s%s", directory, suffix);
    return length > 0 && (size_t)length < size && access(path, R_OK) == 0;
}

bool hikaru_config_find(char *path, size_t size) {
    if (path == NULL || size == 0) {
        return false;
    }
    path[0] = '\0';
    /* An explicit file is returned even when unreadable; loading reports why.
     * One too long for path leaves it empty, which fails to open. */
    const char *explicit_path = getenv("HIKARU_CONFIG");
    if (explicit_path != NULL && explicit_path[0] != '\0') {
        if (strlen(explicit_path) < size) {
            memcpy(path, explicit_path, strlen(explicit_path) + 1);
        }
        return true;
    }
    const char *config_home = getenv("XDG_CONFIG_HOME");
    if (config_home != NULL && readable_at(path, size, config_home, "/hikaru/hikaru.conf")) {
        return true;
    }
    const char *home = getenv("HOME");
    if (home != NULL && readable_at(path, size, home, "/.config/hikaru/hikaru.conf")) {
        return true;
    }
    /* HIKARU_SYSCONFDIR replaces both system locations when it is set. */
    const char *system_dir = getenv("HIKARU_SYSCONFDIR");
    if (system_dir != NULL && system_dir[0] != '\0') {
        return readable_at(path, size, system_dir, "/hikaru/hikaru.conf");
    }
#ifdef HIKARU_SYSCONFDIR
    if (readable_at(path, size, HIKARU_SYSCONFDIR, "/hikaru/hikaru.conf")) {
        return true;
    }
#endif
    return readable_at(path, size, "/etc", "/hikaru/hikaru.conf");
}

bool hikaru_config_load(struct hikaru_config *config) {
    char path[4096];
    if (hikaru_config_find(path, sizeof(path))) {
        return hikaru_config_load_path(config, path);
    }
    hikaru_config_defaults(config);
    config->error[0] = '\0';
    return true;
}

bool hikaru_config_apply_state(const struct hikaru_config *config, struct hikaru_state *state) {
    if (config == NULL || state == NULL || !hikaru_state_is_valid(state) ||
        config->workspace_count < 1 || config->workspace_count > HIKARU_MAX_WORKSPACES ||
        config->sheets_per_workspace < 1 ||
            config->sheets_per_workspace > HIKARU_MAX_SHEETS_PER_WORKSPACE ||
        config->layout < HIKARU_LAYOUT_SPLIT || config->layout > HIKARU_LAYOUT_SCROLL ||
        config->appearance.border_px < 0 || config->appearance.border_px > 32 ||
        config->appearance.resize_edge_px < 0 || config->appearance.resize_edge_px > 32 ||
        config->appearance.animation_ms < 0 || config->appearance.animation_ms > 1000 ||
        config->appearance.gap_inner < 0 || config->appearance.gap_inner > 256 ||
        config->appearance.gap_outer < 0 || config->appearance.gap_outer > 256 ||
        config->window_rule_count < 0 || config->window_rule_count > HIKARU_MAX_WINDOW_RULES ||
        config->shortcut_inhibit < HIKARU_SHORTCUT_INHIBIT_ON ||
        config->shortcut_inhibit > HIKARU_SHORTCUT_INHIBIT_OFF ||
        config->blur < HIKARU_BLUR_OFF || config->blur > HIKARU_BLUR_DIM ||
        (config->gamma_temperature != 0 &&
            (config->gamma_temperature < 1000 || config->gamma_temperature > 25000)) ||
        config->night_light_from < 0 || config->night_light_from > 1439 ||
        config->night_light_to < 0 || config->night_light_to > 1439 ||
        config->night_light_from == config->night_light_to ||
        config->night_light_temperature < 1000 || config->night_light_temperature > 25000) {
        return false;
    }
    hikaru_state next = *state;
    next.appearance = config->appearance;
    next.shortcut_inhibit = config->shortcut_inhibit;
    next.gamma_temperature = config->gamma_temperature;
    next.focus_follows_mouse = config->focus_follows_mouse;
    next.night_light = config->night_light;
    next.night_light_from = config->night_light_from;
    next.night_light_to = config->night_light_to;
    next.night_light_temperature = config->night_light_temperature;
    next.idle.lock_after = config->idle_lock;
    next.idle.lock_limit = config->idle_lock_limit;
    next.security.capture = config->capture;
    memcpy(next.jails, config->jails, sizeof(next.jails));
    next.jail_count = config->jail_count;
    next.allow_tearing = config->allow_tearing;
    next.blur = config->blur;
    next.window_rule_count = config->window_rule_count;
    if (config->window_rule_count > 0) {
        memcpy(next.window_rules, config->window_rules,
            sizeof(config->window_rules[0]) * (size_t)config->window_rule_count);
    }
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
    /* A keymap that fails to build is rejected before Core changes. A keymap
     * that builds replaces the live map without restarting the session. */
    return current != NULL && next != NULL;
}

const struct hikaru_output_profile *hikaru_config_find_output(const struct hikaru_config *config,
        const char *name, const char *serial) {
    const struct hikaru_output_profile *fallback = NULL;
    const struct hikaru_output_profile *named = NULL;
    const struct hikaru_output_profile *by_serial = NULL;
    if (config == NULL || name == NULL || name[0] == '\0') {
        return NULL;
    }
    for (int index = 0; index < config->output_profile_count; ++index) {
        const struct hikaru_output_profile *profile = &config->output_profiles[index];
        if (serial != NULL && serial[0] != '\0' && profile->serial[0] != '\0' &&
            strcmp(profile->serial, serial) == 0) {
            by_serial = profile;
        }
        if (profile->serial[0] != '\0') {
            continue;
        }
        if (strcmp(profile->name, name) == 0) {
            named = profile;
        } else if (strcmp(profile->name, "*") == 0) {
            fallback = profile;
        }
    }
    if (by_serial != NULL) {
        return by_serial;
    }
    return named != NULL ? named : fallback;
}

static void overlay_input_profile(struct hikaru_input_settings *out,
        const struct hikaru_input_profile *profile) {
    if (profile->has_tap) {
        out->tap_to_click = profile->tap_to_click;
    }
    if (profile->has_natural_scroll) {
        out->natural_scroll = profile->natural_scroll;
    }
    if (profile->has_dwt) {
        out->disable_while_typing = profile->disable_while_typing;
    }
    if (profile->has_middle) {
        out->middle_emulation = profile->middle_emulation;
    }
    if (profile->has_left_handed) {
        out->has_left_handed = true;
        out->left_handed = profile->left_handed;
    }
    if (profile->has_accel) {
        out->has_pointer_accel = true;
        out->pointer_accel = profile->accel;
    }
    if (profile->accel_profile == HIKARU_POINTER_ACCEL_ADAPTIVE ||
        profile->accel_profile == HIKARU_POINTER_ACCEL_FLAT) {
        out->pointer_accel_profile = profile->accel_profile;
    }
    if (profile->click_method != HIKARU_CLICK_DEFAULT) {
        out->click_method = profile->click_method;
    }
    if (profile->has_drag_lock) {
        out->has_drag_lock = true;
        out->drag_lock = profile->drag_lock;
    }
    if (profile->has_scroll_factor) {
        out->has_scroll_factor = true;
        out->scroll_factor = profile->scroll_factor;
    }
    if (profile->has_calibration) {
        out->has_calibration = true;
        memcpy(out->calibration, profile->calibration, sizeof(out->calibration));
    }
    if (profile->send_events != HIKARU_SEND_EVENTS_DEFAULT) {
        out->send_events = profile->send_events;
    }
    if (profile->has_map_output) {
        out->has_map_output = true;
        hikaru_copy(out->map_output, sizeof(out->map_output), profile->map_output);
    }
}

void hikaru_config_input_effective(const struct hikaru_config *config,
        const char *device_name, struct hikaru_input_settings *out) {
    const struct hikaru_input_profile *star = NULL;
    const struct hikaru_input_profile *named = NULL;
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (config == NULL) {
        return;
    }
    out->tap_to_click = config->tap_to_click;
    out->natural_scroll = config->natural_scroll;
    out->disable_while_typing = config->disable_while_typing;
    out->middle_emulation = config->middle_emulation;
    out->has_pointer_accel = config->has_pointer_accel;
    out->pointer_accel = config->pointer_accel;
    out->pointer_accel_profile = config->pointer_accel_profile;
    out->click_method = config->click_method;
    out->has_drag_lock = config->has_drag_lock;
    out->drag_lock = config->drag_lock;
    out->has_scroll_factor = config->has_scroll_factor;
    out->scroll_factor = config->scroll_factor;
    for (int index = 0; index < config->input_profile_count; ++index) {
        const struct hikaru_input_profile *profile = &config->input_profiles[index];
        if (strcmp(profile->name, "*") == 0) {
            star = profile;
        } else if (device_name != NULL && strcmp(profile->name, device_name) == 0) {
            named = profile;
        }
    }
    if (star != NULL) {
        overlay_input_profile(out, star);
    }
    if (named != NULL) {
        overlay_input_profile(out, named);
    }
}

void hikaru_output_config_apply_profile(struct hikaru_output_config *config,
        const struct hikaru_output_profile *profile) {
    if (config == NULL || profile == NULL) {
        return;
    }
    if (profile->has_mode) {
        config->width = profile->width;
        config->height = profile->height;
        config->refresh_mhz = profile->refresh_mhz;
    }
    if (profile->has_position) {
        config->x = profile->x;
        config->y = profile->y;
        config->custom_position = true;
    }
    if (profile->has_scale) {
        config->scale = profile->scale;
    }
    if (profile->has_transform) {
        config->transform = profile->transform;
    }
    if (profile->enabled == 0 || profile->enabled == 1) {
        config->enabled = profile->enabled == 1;
    }
    if (profile->has_adaptive_sync) {
        config->adaptive_sync = profile->adaptive_sync;
    }
}

static bool output_mode_differs(const struct hikaru_output_config *left,
        const struct hikaru_output_config *right) {
    return left->width != right->width || left->height != right->height ||
        left->refresh_mhz != right->refresh_mhz || left->scale != right->scale ||
        left->transform != right->transform;
}

bool hikaru_output_profile_steps(const struct hikaru_output_config *base,
        const struct hikaru_output_profile *profile, bool uncommitted,
        struct hikaru_output_profile_steps *steps) {
    if (base == NULL || profile == NULL || steps == NULL) {
        return false;
    }
    memset(steps, 0, sizeof(*steps));
    steps->first = *base;
    hikaru_output_config_apply_profile(&steps->first, profile);
    if (!hikaru_output_config_is_valid(&steps->first)) {
        return false;
    }
    if (!steps->first.enabled && (uncommitted || output_mode_differs(base, &steps->first))) {
        steps->second = steps->first;
        steps->first.enabled = true;
        steps->has_second = true;
    }
    return true;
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

bool hikaru_config_gesture_binds(const struct hikaru_config *config, int fingers,
        enum hikaru_gesture_kind kind) {
    if (config == NULL) {
        return false;
    }
    for (int index = 0; index < config->gesture_count; ++index) {
        if (config->gestures[index].fingers == fingers && config->gestures[index].kind == kind) {
            return true;
        }
    }
    return false;
}

bool hikaru_config_resolve_gesture(const struct hikaru_config *config, int fingers,
        enum hikaru_gesture_kind kind, enum hikaru_gesture_direction direction,
        struct hikaru_action *action) {
    if (config == NULL || action == NULL) {
        return false;
    }
    for (int index = 0; index < config->gesture_count; ++index) {
        const struct hikaru_gesture *gesture = &config->gestures[index];
        if (gesture->fingers == fingers && gesture->kind == kind && gesture->direction == direction) {
            *action = (struct hikaru_action){ .type = gesture->action, .target_id = gesture->target_id };
            return true;
        }
    }
    return false;
}
