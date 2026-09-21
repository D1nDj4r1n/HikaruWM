#ifndef HIKARU_CONFIG_H
#define HIKARU_CONFIG_H

#include "hikaru_core.h"

#include <stdint.h>
#include <xkbcommon/xkbcommon.h>

#define HIKARU_MAX_BINDINGS 160
#define HIKARU_COMMAND_LEN 128
#define HIKARU_MAX_COMMANDS 16
#define HIKARU_MAX_ARGV 8
#define HIKARU_ARGV_LEN 64
#define HIKARU_AUTOSTART_LEN 512

struct hikaru_binding {
    uint32_t modifiers;
    xkb_keysym_t symbol;
    enum hikaru_action_type action;
    int target_id;
    uint32_t edges;
};

struct hikaru_exec {
    char name[HIKARU_NAME_LEN];
    char argv[HIKARU_MAX_ARGV][HIKARU_ARGV_LEN];
    int argc;
};

struct hikaru_config {
    char terminal[HIKARU_COMMAND_LEN];
    char locker[HIKARU_COMMAND_LEN];
    char autostart[HIKARU_AUTOSTART_LEN];
    char xkb_layout[HIKARU_NAME_LEN];
    char xkb_variant[HIKARU_NAME_LEN];
    char xkb_options[HIKARU_NAME_LEN];
    char cursor_theme[64];
    int cursor_size;
    int repeat_rate;
    int repeat_delay;
    int sheets_per_workspace;
    enum hikaru_layout_mode layout;
    bool tap_to_click;
    bool natural_scroll;
    bool disable_while_typing;
    bool middle_emulation;
    struct hikaru_appearance appearance;
    struct hikaru_exec commands[HIKARU_MAX_COMMANDS];
    int command_count;
    char workspaces[HIKARU_MAX_WORKSPACES][HIKARU_NAME_LEN];
    int workspace_count;
    struct hikaru_binding bindings[HIKARU_MAX_BINDINGS];
    int binding_count;
    char error[256];
};

void hikaru_config_defaults(struct hikaru_config *config);
bool hikaru_config_parse(struct hikaru_config *config, const char *text);
bool hikaru_config_load_path(struct hikaru_config *config, const char *path);
bool hikaru_config_load(struct hikaru_config *config);
bool hikaru_config_apply_state(const struct hikaru_config *config, struct hikaru_state *state);
bool hikaru_config_can_reload(const struct hikaru_config *current, const struct hikaru_config *next);
bool hikaru_config_resolve_binding(const struct hikaru_config *config, uint32_t modifiers,
    xkb_keysym_t symbol, struct hikaru_action *action);

#endif
