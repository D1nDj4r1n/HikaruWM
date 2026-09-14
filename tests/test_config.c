#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "hikaru_config.h"
#include "hikaru_core.h"

static void test_defaults_and_parse(void) {
    struct hikaru_config config;
    hikaru_config_defaults(&config);
    assert(strcmp(config.terminal, "ghostty") == 0);
    assert(strcmp(config.locker, "swaylock") == 0);
    assert(config.workspace_count == 4);
    assert(config.sheets_per_workspace == 9);
    assert(config.binding_count > 0);

    struct hikaru_action action = {0};
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_Return, &action));
    assert(action.type == HIKARU_ACTION_TERMINAL);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_o, &action));
    assert(action.type == HIKARU_ACTION_LOCKER);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 2), XKB_KEY_1, &action));
    assert(action.type == HIKARU_ACTION_MOVE_WORKSPACE && action.target_id == 0);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_bracketright, &action));
    assert(action.type == HIKARU_ACTION_MOVE_OUTPUT && action.target_id == -1);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_bracketleft, &action));
    assert(action.type == HIKARU_ACTION_MOVE_OUTPUT && action.target_id == -2);

    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_n, &action));
    assert(action.type == HIKARU_ACTION_MINIMIZE);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 3), XKB_KEY_1, &action));
    assert(action.type == HIKARU_ACTION_WORKSPACE && action.target_id == 0);

    assert(hikaru_config_parse(&config,
        "terminal foot\n"
        "locker swaylock\n"
        "workspace coding\n"
        "layout stack\n"
        "sheets 3\n"
        "bind Super+x close\n"
        "bind Super+Ctrl+2 move-workspace-2\n"
        "bind Super+Alt+3 workspace-3\n"
        "bind Super+n minimize\n"
        "bind Super+bracketright move-output-next\n"));
    assert(strcmp(config.terminal, "foot") == 0);
    assert(config.workspace_count == 1);
    assert(strcmp(config.workspaces[0], "coding") == 0);
    assert(config.layout == HIKARU_LAYOUT_STACK);
    assert(config.sheets_per_workspace == 3);
    assert(config.binding_count == 5);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_x, &action));
    assert(action.type == HIKARU_ACTION_CLOSE);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 2), XKB_KEY_2, &action));
    assert(action.type == HIKARU_ACTION_MOVE_WORKSPACE && action.target_id == 1);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 3), XKB_KEY_3, &action));
    assert(action.type == HIKARU_ACTION_WORKSPACE && action.target_id == 2);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_n, &action));
    assert(action.type == HIKARU_ACTION_MINIMIZE);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_bracketright, &action));
    assert(action.type == HIKARU_ACTION_MOVE_OUTPUT && action.target_id == -1);

    assert(!hikaru_config_parse(&config, "terminal /bin/sh\n"));
    assert(strstr(config.error, "unqualified") != NULL);
    assert(!hikaru_config_parse(&config, "unknown-key value\n"));
    assert(!hikaru_config_parse(&config, "layout spiral\n"));
}

static void test_apply_and_reload_bounds(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    struct hikaru_config config;
    hikaru_config_defaults(&config);
    assert(hikaru_config_apply_state(&config, &state));
    assert(state.workspace_count == 4);
    assert(hikaru_state_is_valid(&state));
    int sheets = 0;
    for (int index = 0; index < state.sheet_count; ++index) {
        if (state.sheets[index].workspace_index == 0) {
            sheets += 1;
        }
    }
    assert(sheets == 9);
}

static void test_load_rejects_present_invalid_file(void) {
    char path[128];
    assert(snprintf(path, sizeof(path), "/tmp/hikaru-invalid-conf-%d", (int)getpid()) > 0);
    FILE *file = fopen(path, "w");
    assert(file != NULL);
    assert(fputs("layout spiral\n", file) >= 0);
    assert(fclose(file) == 0);
    assert(setenv("HIKARU_CONFIG", path, 1) == 0);
    struct hikaru_config config;
    assert(!hikaru_config_load(&config));
    assert(config.error[0] != '\0');
    unsetenv("HIKARU_CONFIG");
    assert(unlink(path) == 0);
}

int main(void) {
    test_defaults_and_parse();
    test_apply_and_reload_bounds();
    test_load_rejects_present_invalid_file();
    return 0;
}
