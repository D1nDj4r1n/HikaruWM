#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "hikaru_config.h"
#include "hikaru_core.h"

static void test_defaults_and_parse(void) {
    struct hikaru_config config;
    hikaru_config_defaults(&config);
    assert(strcmp(config.terminal, "ghostty") == 0);
    assert(strcmp(config.locker, "hikaru-lock") == 0);
    assert(config.workspace_count == 4);
    assert(config.sheets_per_workspace == 9);
    assert(config.layout == HIKARU_LAYOUT_GRID);
    assert(config.appearance.border_px == 0);
    assert(config.binding_count > 0);

    struct hikaru_action action = {0};
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_Return, &action));
    assert(action.type == HIKARU_ACTION_TERMINAL);
    assert(!hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_o, &action));
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 0), XKB_KEY_m, &action));
    assert(action.type == HIKARU_ACTION_LOCKER);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 0), XKB_KEY_M, &action));
    assert(action.type == HIKARU_ACTION_LOCKER);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_d, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 0);
    assert(config.command_count == 5);
    assert(strcmp(config.commands[0].argv[0], "wmenu-run") == 0);
    assert(strcmp(config.commands[1].argv[0], "firefox") == 0);
    assert(strcmp(config.commands[2].argv[0], "hikaru-screenshot") == 0);
    assert(strcmp(config.commands[3].argv[0], "brightnessctl") == 0);
    assert(strcmp(config.commands[3].argv[2], "+5%") == 0);
    assert(strcmp(config.commands[4].argv[0], "brightnessctl") == 0);
    assert(strcmp(config.commands[4].argv[2], "5%-") == 0);
    assert(hikaru_config_resolve_binding(&config, 0, XKB_KEY_XF86MonBrightnessUp, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 3);
    assert(hikaru_config_resolve_binding(&config, 0, XKB_KEY_XF86MonBrightnessDown, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 4);
    assert(!hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_e, &action));
    assert(hikaru_config_resolve_binding(&config, 0, XKB_KEY_Print, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 2);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_r, &action));
    assert(action.type == HIKARU_ACTION_MODE && action.target_id == HIKARU_MODE_RESIZE);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_h, &action));
    assert(action.type == HIKARU_ACTION_FOCUS_DIR && action.target_id == HIKARU_DIR_LEFT);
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
    assert(!hikaru_config_parse(&config, "exec launcher wmenu-run;id\n"));
    assert(!hikaru_config_parse(&config, "exec launcher $(wmenu-run)\n"));
    assert(!hikaru_config_parse(&config, "exec launcher /usr/bin/wmenu-run\n"));
    assert(!hikaru_config_parse(&config, "bind Super+a close\nbind Super+a close\n"));
    assert(strstr(config.error, "duplicate") != NULL);
    assert(hikaru_config_parse(&config,
        "exec notes ghostty -e nvim\n"
        "bind Super+e exec notes\n"));
    {
        int notes = -1;
        for (int index = 0; index < config.command_count; ++index) {
            if (strcmp(config.commands[index].name, "notes") == 0) {
                notes = index;
            }
        }
        assert(notes >= 0 && config.commands[notes].argc == 3);
        assert(strcmp(config.commands[notes].argv[0], "ghostty") == 0);
        assert(strcmp(config.commands[notes].argv[1], "-e") == 0);
        assert(strcmp(config.commands[notes].argv[2], "nvim") == 0);
        assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_e, &action));
        assert(action.type == HIKARU_ACTION_EXEC && action.target_id == notes);
    }
    assert(hikaru_config_parse(&config, "border 2\ngap-inner 8\ngap-outer 4\ncolor-focused #89b4fa\n"));
    assert(config.appearance.border_px == 2 && config.appearance.gap_inner == 8);
    assert(config.appearance.gap_outer == 4 && config.appearance.focused.r == 0x89);
    assert(!hikaru_config_parse(&config, "border 33\n"));
    assert(!hikaru_config_parse(&config, "font JetBrainsMono\n"));
    assert(!hikaru_config_parse(&config, "unknown-key value\n"));
    assert(!hikaru_config_parse(&config, "layout spiral\n"));
    const char *bad_numbers[] = {
        "repeat-rate text\n", "repeat-rate\n", "repeat-rate 201\n",
        "repeat-delay 10ms\n", "repeat-delay -1\n", "sheets 3junk\n",
        "sheets 999999999999999999999999999999999999\n"
    };
    for (size_t index = 0; index < sizeof(bad_numbers) / sizeof(bad_numbers[0]); ++index) {
        assert(!hikaru_config_parse(&config, bad_numbers[index]));
    }
    assert(hikaru_config_parse(&config, "repeat-rate 0\nrepeat-delay 2000\nsheets 1\n"));
    assert(config.repeat_rate == 0 && config.repeat_delay == 2000 && config.sheets_per_workspace == 1);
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

    assert(hikaru_state_add_output(&state, "HEADLESS-1", 800, 600));
    assert(hikaru_state_add_view(&state, "editor", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(hikaru_state_set_mark(&state, "a", state.views[0].id));
    const hikaru_state snapshot = state;
    assert(hikaru_config_parse(&config,
        "workspace renamed\nworkspace b\nworkspace c\nworkspace d\n"
        "workspace e\nworkspace f\nworkspace g\nworkspace h\n"
        "layout full\nsheets 9\n"));
    /* Eight workspaces need 72 sheets. Failure occurs after earlier staged
     * names/layouts/additions; no partial state may reach the running session. */
    assert(!hikaru_config_apply_state(&config, &state));
    assert(memcmp(&state, &snapshot, sizeof(state)) == 0);
    config.workspace_count = HIKARU_MAX_WORKSPACES + 1;
    assert(!hikaru_config_apply_state(&config, &state));
    assert(memcmp(&state, &snapshot, sizeof(state)) == 0);
    config.workspace_count = 4;
    assert(hikaru_config_apply_state(&config, &state));
    assert(strcmp(state.workspaces[0].name, "renamed") == 0);
    assert(state.sheets[0].layout == HIKARU_LAYOUT_FULL);
    assert(state.focus.view_index == snapshot.focus.view_index);
    assert(hikaru_state_mark_view(&state, "a") == snapshot.views[0].id);
    assert(state.workspace_count == snapshot.workspace_count && state.sheet_count == snapshot.sheet_count);
}

static void test_reload_scope(void) {
    struct hikaru_config current, next;
    hikaru_config_defaults(&current);
    next = current;
    next.repeat_rate = 40;
    next.layout = HIKARU_LAYOUT_STACK;
    assert(hikaru_config_can_reload(&current, &next));
    strcpy(next.xkb_layout, "pl");
    assert(!hikaru_config_can_reload(&current, &next));
    next = current;
    strcpy(next.xkb_variant, "dvorak");
    assert(!hikaru_config_can_reload(&current, &next));
    next = current;
    strcpy(next.xkb_options, "caps:escape");
    assert(!hikaru_config_can_reload(&current, &next));
}

static void test_load_file_boundaries(void) {
    char directory[] = "/tmp/hikaru-config-XXXXXX";
    assert(mkdtemp(directory) != NULL);
    char path[256];
    assert(snprintf(path, sizeof(path), "%s/config", directory) > 0);
    struct hikaru_config config;
    assert(mkfifo(path, 0600) == 0);
    alarm(2);
    assert(!hikaru_config_load_path(&config, path));
    alarm(0);
    assert(unlink(path) == 0);
    assert(!hikaru_config_load_path(&config, directory));
    FILE *file = fopen(path, "w");
    assert(file != NULL);
    const char binary[] = "layout stack\n\0layout spiral\n";
    assert(fwrite(binary, 1, sizeof(binary) - 1, file) == sizeof(binary) - 1);
    assert(fclose(file) == 0);
    assert(!hikaru_config_load_path(&config, path));
    file = fopen(path, "w");
    assert(file != NULL && ftruncate(fileno(file), 65537) == 0 && fclose(file) == 0);
    assert(!hikaru_config_load_path(&config, path));
    file = fopen(path, "w");
    assert(file != NULL && fputs("layout stack\n", file) >= 0 && fclose(file) == 0);
    assert(hikaru_config_load_path(&config, path) && config.layout == HIKARU_LAYOUT_STACK);
    assert(unlink(path) == 0 && rmdir(directory) == 0);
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

static void test_sample_configuration(const char *path) {
    struct hikaru_config config;
    struct hikaru_action action = {0};
    hikaru_state state;
    assert(hikaru_config_load_path(&config, path));
    assert(strcmp(config.xkb_layout, "eu") == 0);
    assert(config.layout == HIKARU_LAYOUT_GRID);
    assert(config.appearance.border_px == 0);
    assert(config.appearance.gap_inner == 8 && config.appearance.gap_outer == 4);
    assert(config.appearance.background.r == 0x1e && config.appearance.focused.b == 0xfa);
    assert(strcmp(config.cursor_theme, "catppuccin-mocha") == 0 && config.cursor_size == 24);
    assert(config.tap_to_click && config.natural_scroll && config.disable_while_typing && config.middle_emulation);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_Return, &action));
    assert(action.type == HIKARU_ACTION_TERMINAL);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_d, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 0);
    assert(strcmp(config.commands[0].argv[0], "wmenu-run") == 0);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_b, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 1);
    assert(strcmp(config.commands[1].argv[0], "firefox") == 0);
    assert(!hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_e, &action));
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 0), XKB_KEY_M, &action));
    assert(action.type == HIKARU_ACTION_LOCKER);
    assert(strcmp(config.locker, "hikaru-lock") == 0);
    assert(strcmp(config.autostart, "hikaru-autostart") == 0);
    assert(hikaru_config_resolve_binding(&config, 0, XKB_KEY_XF86MonBrightnessUp, &action));
    assert(action.type == HIKARU_ACTION_EXEC);
    assert(strcmp(config.commands[action.target_id].argv[0], "brightnessctl") == 0);
    assert(strcmp(config.commands[action.target_id].argv[2], "+5%") == 0);
    assert(hikaru_config_resolve_binding(&config, 0, XKB_KEY_XF86MonBrightnessDown, &action));
    assert(action.type == HIKARU_ACTION_EXEC);
    assert(strcmp(config.commands[action.target_id].argv[2], "5%-") == 0);
    assert(config.binding_count > 0 && config.binding_count < HIKARU_MAX_BINDINGS);
    hikaru_state_init(&state);
    assert(hikaru_config_apply_state(&config, &state));
    assert(hikaru_state_is_valid(&state));
}

int main(int argc, char **argv) {
    test_defaults_and_parse();
    test_apply_and_reload_bounds();
    test_reload_scope();
    test_load_file_boundaries();
    test_load_rejects_present_invalid_file();
    if (argc == 2) {
        test_sample_configuration(argv[1]);
    }
    return 0;
}
