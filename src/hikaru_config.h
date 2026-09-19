#ifndef HIKARU_CONFIG_H
#define HIKARU_CONFIG_H

#include "hikaru_core.h"

#include <stdint.h>
#include <xkbcommon/xkbcommon.h>

#define HIKARU_MAX_BINDINGS 96
#define HIKARU_COMMAND_LEN 128

struct hikaru_binding {
    uint32_t modifiers;
    xkb_keysym_t symbol;
    enum hikaru_action_type action;
    int target_id;
    uint32_t edges;
};

struct hikaru_config {
    char terminal[HIKARU_COMMAND_LEN];
    char locker[HIKARU_COMMAND_LEN];
    char xkb_layout[HIKARU_NAME_LEN];
    char xkb_variant[HIKARU_NAME_LEN];
    char xkb_options[HIKARU_NAME_LEN];
    int repeat_rate;
    int repeat_delay;
    int sheets_per_workspace;
    enum hikaru_layout_mode layout;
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
