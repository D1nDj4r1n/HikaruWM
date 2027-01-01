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
    assert(strcmp(config.terminal, "foot") == 0);
    assert(config.terminal_command.argc == 1 && strcmp(config.terminal_command.argv[0], "foot") == 0);
    assert(strcmp(config.locker, "hikaru-lock") == 0);
    assert(config.workspace_count == 4);
    assert(config.sheets_per_workspace == 6);
    assert(config.layout == HIKARU_LAYOUT_GRID);
    assert(config.appearance.border_px == 1);
    assert(config.binding_count > 0);

    struct hikaru_action action = {0};
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_Return, &action));
    assert(action.type == HIKARU_ACTION_TERMINAL);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_o, &action));
    assert(action.type == HIKARU_ACTION_MODE && action.target_id == HIKARU_MODE_OVERVIEW);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_minus, &action));
    assert(action.type == HIKARU_ACTION_SCRATCHPAD);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 3), XKB_KEY_s, &action));
    assert(action.type == HIKARU_ACTION_LAYOUT && action.target_id == HIKARU_LAYOUT_SPLIT);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 3), XKB_KEY_t, &action));
    assert(action.type == HIKARU_ACTION_LAYOUT && action.target_id == HIKARU_LAYOUT_STACK);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 3), XKB_KEY_f, &action));
    assert(action.type == HIKARU_ACTION_LAYOUT && action.target_id == HIKARU_LAYOUT_FULL);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 3), XKB_KEY_g, &action));
    assert(action.type == HIKARU_ACTION_LAYOUT && action.target_id == HIKARU_LAYOUT_GRID);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 3), XKB_KEY_c, &action));
    assert(action.type == HIKARU_ACTION_LAYOUT && action.target_id == HIKARU_LAYOUT_SCROLL);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_u, &action));
    assert(action.type == HIKARU_ACTION_FOCUS_URGENT);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_grave, &action));
    assert(action.type == HIKARU_ACTION_FOCUS_BACK);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 0), XKB_KEY_grave, &action));
    assert(action.type == HIKARU_ACTION_WORKSPACE_BACK);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 0), XKB_KEY_asciitilde, &action));
    assert(action.type == HIKARU_ACTION_WORKSPACE_BACK);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 2), XKB_KEY_bracketright, &action));
    assert(action.type == HIKARU_ACTION_FOCUS_OUTPUT && action.target_id == -1);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 2), XKB_KEY_bracketleft, &action));
    assert(action.type == HIKARU_ACTION_FOCUS_OUTPUT && action.target_id == -2);
    assert(!config.focus_border_obsolete);
    assert(config.appearance.animation_ms == 0);
    assert(!config.allow_tearing);
    assert(config.blur == HIKARU_BLUR_OFF);
    assert(config.gamma_temperature == 0);
    assert(config.focus_follows_mouse);
    assert(!config.night_light);
    assert(config.night_light_from == 20 * 60 && config.night_light_to == 6 * 60);
    assert(config.night_light_temperature == 4000);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 0), XKB_KEY_R, &action));
    assert(action.type == HIKARU_ACTION_MODE && action.target_id == HIKARU_MODE_MOVE);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 2), XKB_KEY_c, &action));
    assert(action.type == HIKARU_ACTION_CLIPBOARD_TAKE);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 2), XKB_KEY_v, &action));
    assert(action.type == HIKARU_ACTION_CLIPBOARD_GIVE);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 0), XKB_KEY_m, &action));
    assert(action.type == HIKARU_ACTION_LOCKER);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 0), XKB_KEY_M, &action));
    assert(action.type == HIKARU_ACTION_LOCKER);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_d, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 0);
    assert(config.command_count == 9);
    assert(strcmp(config.commands[0].argv[0], "hikaru-menu") == 0);
    assert(strcmp(config.commands[1].argv[0], "firefox") == 0);
    assert(strcmp(config.commands[2].argv[0], "hikaru-screenshot") == 0);
    assert(strcmp(config.commands[3].argv[0], "brightnessctl") == 0);
    assert(strcmp(config.commands[3].argv[2], "+5%") == 0);
    assert(strcmp(config.commands[4].argv[0], "brightnessctl") == 0);
    assert(strcmp(config.commands[4].argv[2], "5%-") == 0);
    assert(strcmp(config.commands[8].name, "dismiss") == 0);
    assert(strcmp(config.commands[8].argv[0], "makoctl") == 0);
    assert(strcmp(config.commands[8].argv[1], "dismiss") == 0);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 0), XKB_KEY_n, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 8);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_n, &action));
    assert(action.type == HIKARU_ACTION_MINIMIZE);
    assert(hikaru_config_resolve_binding(&config, 0, XKB_KEY_XF86MonBrightnessUp, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 3);
    assert(hikaru_config_resolve_binding(&config, 0, XKB_KEY_XF86MonBrightnessDown, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 4);
    assert(strcmp(config.commands[5].argv[0], "wpctl") == 0);
    assert(strcmp(config.commands[5].argv[2], "@DEFAULT_AUDIO_SINK@") == 0);
    assert(strcmp(config.commands[5].argv[3], "5%+") == 0);
    assert(strcmp(config.commands[6].argv[3], "5%-") == 0);
    assert(strcmp(config.commands[7].argv[1], "set-mute") == 0);
    assert(hikaru_config_resolve_binding(&config, 0, XKB_KEY_XF86AudioRaiseVolume, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 5);
    assert(hikaru_config_resolve_binding(&config, 0, XKB_KEY_XF86AudioLowerVolume, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 6);
    assert(hikaru_config_resolve_binding(&config, 0, XKB_KEY_XF86AudioMute, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 7);
    assert(!hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_e, &action));
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_6, &action));
    assert(action.type == HIKARU_ACTION_SHEET && action.target_id == 5);
    assert(!hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_7, &action));
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 3), XKB_KEY_6, &action));
    assert(action.type == HIKARU_ACTION_WORKSPACE && action.target_id == 5);
    assert(!hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 3), XKB_KEY_7, &action));
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 2), XKB_KEY_6, &action));
    assert(action.type == HIKARU_ACTION_MOVE_WORKSPACE && action.target_id == 5);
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
    /* terminal takes literal arguments like exec: foot running tmux. */
    assert(hikaru_config_parse(&config, "terminal foot -e tmux new-session -A -s main\n"));
    assert(strcmp(config.terminal, "foot") == 0 && config.terminal_command.argc == 7);
    assert(strcmp(config.terminal_command.argv[2], "tmux") == 0);
    assert(strcmp(config.terminal_command.argv[6], "main") == 0);
    assert(!hikaru_config_parse(&config, "terminal foot -e $(tmux)\n"));
    assert(!hikaru_config_parse(&config, "terminal foot -e /usr/bin/tmux\n"));
    assert(!hikaru_config_parse(&config, "terminal a b c d e f g h i\n"));
    assert(!hikaru_config_parse(&config, "terminal\n"));
    assert(!hikaru_config_parse(&config, "exec launcher wmenu-run;id\n"));
    assert(!hikaru_config_parse(&config, "exec launcher $(wmenu-run)\n"));
    assert(!hikaru_config_parse(&config, "exec launcher /usr/bin/wmenu-run\n"));
    assert(!hikaru_config_parse(&config, "bind Super+a close\nbind Super+a close\n"));
    assert(strstr(config.error, "duplicate") != NULL);
    /* Errors name the file line; comments and blank lines count. */
    assert(!hikaru_config_parse(&config, "terminal foot\n\n# note\nbnd Super+x close\n"));
    assert(strcmp(config.error, "line 4: unknown configuration key") == 0);
    assert(!hikaru_config_parse(&config, "gap-inner 999"));
    assert(strcmp(config.error, "line 1: gap-inner out of range") == 0);
    /* A line longer than the parser buffer is an error, never two settings. */
    {
        char text[1200];
        memset(text, 'x', sizeof(text));
        memcpy(text, "terminal foot\n# ", 16);
        memcpy(text + 600, "\nbind Super+x stop\n", 19);
        text[619] = '\0';
        assert(!hikaru_config_parse(&config, text));
        assert(strcmp(config.error, "line 2: line is too long") == 0);
        memset(text, 'x', sizeof(text));
        memcpy(text, "# ", 2);
        text[511] = '\0';
        assert(hikaru_config_parse(&config, text));
    }
    /* A check after the last line has no single line to name. */
    assert(!hikaru_config_parse(&config, "workspace main\nwindow-rule firefox workspace web\n"));
    assert(strcmp(config.error, "window rule workspace is unknown") == 0);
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
    assert(strstr(config.error, "grid") != NULL);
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

static bool finish_output_config(hikaru_state *state, int output_id,
        const struct hikaru_output_config *config) {
    struct hikaru_change_set changes;
    if (!hikaru_state_prepare_output(state, output_id, config, &changes)) {
        return false;
    }
    if (changes.flags == 0 || changes.flags == HIKARU_CHANGE_OUTPUT_LAYOUT) {
        return true;
    }
    return changes.flags == HIKARU_CHANGE_OUTPUT_CONFIGURE &&
        hikaru_state_finish_output(state, &changes, true);
}

static void test_output_profiles(void) {
    struct hikaru_config config;
    struct hikaru_output_config base = {
        .width = 1920, .height = 1080, .refresh_mhz = 60000, .scale = 1.0f,
        .transform = HIKARU_TRANSFORM_NORMAL, .enabled = true
    };
    struct hikaru_output_config overlaid;
    struct hikaru_output_profile_steps steps;
    const struct hikaru_output_profile *star;
    const struct hikaru_output_profile *named;
    char many[768];
    size_t used = 0;

    assert(hikaru_config_parse(&config,
        "workspace default\n"
        "workspace development\n"
        "output * scale 2 transform 90\n"
        "output DP-1\n"
        "output HDMI-A-1 mode 2560x1440@144 position 0,0 transform normal workspace development\n"
        "output DP-2 mode 1920x1080@59.94 position 2560,0 transform 270 enable\n"
        "output eDP-1 disable workspace default\n"));
    star = hikaru_config_find_output(&config, "HDMI-A-2", NULL);
    assert(star != NULL && strcmp(star->name, "*") == 0);
    assert(star->has_scale && star->scale == 2.0f);
    assert(star->has_transform && star->transform == HIKARU_TRANSFORM_90);
    named = hikaru_config_find_output(&config, "DP-1", NULL);
    assert(named != NULL && strcmp(named->name, "DP-1") == 0);
    assert(!named->has_scale && !named->has_transform && named->enabled < 0);
    overlaid = base;
    hikaru_output_config_apply_profile(&overlaid, named);
    assert(overlaid.scale == 1.0f && overlaid.transform == HIKARU_TRANSFORM_NORMAL && overlaid.enabled);
    hikaru_output_config_apply_profile(&overlaid, star);
    assert(overlaid.scale == 2.0f && overlaid.transform == HIKARU_TRANSFORM_90);
    named = hikaru_config_find_output(&config, "HDMI-A-1", NULL);
    assert(named->has_mode && named->width == 2560 && named->height == 1440);
    assert(named->refresh_mhz == 144000 && named->has_position && named->x == 0 && named->y == 0);
    assert(strcmp(named->workspace, "development") == 0);
    named = hikaru_config_find_output(&config, "DP-2", NULL);
    assert(named->refresh_mhz == 59940 && named->transform == HIKARU_TRANSFORM_270 && named->enabled == 1);
    named = hikaru_config_find_output(&config, "eDP-1", NULL);
    assert(named->enabled == 0 && strcmp(named->workspace, "default") == 0);

    assert(hikaru_config_parse(&config, "output * transform 90\noutput * scale 1.5\n"));
    star = hikaru_config_find_output(&config, "DP-9", NULL);
    assert(star != NULL && star->has_scale && !star->has_transform && star->scale == 1.5f);
    assert(config.output_profile_count == 1);
    assert(hikaru_config_parse(&config, "output DP-1 workspace missing\n"));
    named = hikaru_config_find_output(&config, "DP-1", NULL);
    assert(named != NULL && strcmp(named->workspace, "missing") == 0);

    assert(!hikaru_config_parse(&config, "output\n"));
    assert(strstr(config.error, "output name") != NULL);
    assert(!hikaru_config_parse(&config, "output DP-1 mode\n"));
    assert(!hikaru_config_parse(&config, "output DP-1 mode 1920x1080 mode 1280x720\n"));
    assert(!hikaru_config_parse(&config, "output DP-1 scale 9\n"));
    assert(!hikaru_config_parse(&config, "output DP-1 transform sideways\n"));
    assert(!hikaru_config_parse(&config, "output DP-1 position 40000,0\n"));
    assert(!hikaru_config_parse(&config, "output DP-1 enable disable\n"));
    assert(!hikaru_config_parse(&config, "output DP-1 workspace\n"));
    assert(!hikaru_config_parse(&config, "output DP-1 foo\n"));
    for (int index = 0; index < HIKARU_MAX_OUTPUT_PROFILES; ++index) {
        const int wrote = snprintf(many + used, sizeof(many) - used, "output OUT-%d scale 1\n", index);
        assert(wrote > 0 && used + (size_t)wrote < sizeof(many));
        used += (size_t)wrote;
    }
    assert(hikaru_config_parse(&config, many));
    assert(config.output_profile_count == HIKARU_MAX_OUTPUT_PROFILES);
    assert(used + 24 < sizeof(many));
    assert(snprintf(many + used, sizeof(many) - used, "output EXTRA scale 1\n") > 0);
    assert(!hikaru_config_parse(&config, many));
    assert(strstr(config.error, "too many") != NULL);

    {
        struct hikaru_output_profile bad = {0};
        bad.enabled = -1;
        bad.has_mode = true;
        bad.width = 1;
        bad.height = 1;
        bad.has_scale = true;
        bad.scale = 8.0f;
        assert(!hikaru_output_profile_steps(&base, &bad, false, &steps));
    }

    assert(hikaru_config_parse(&config,
        "workspace default\nworkspace development\n"
        "output DP-1 transform 90 position 1920,0 disable workspace development\n"));
    {
        hikaru_state state;
        struct hikaru_change_set ignored;
        int output_id;
        int development = -1;
        hikaru_state_init(&state);
        assert(hikaru_config_apply_state(&config, &state));
        assert(hikaru_state_detect_output(&state, "DP-1"));
        output_id = state.outputs[0].id;
        assert(hikaru_state_create_output(&state, output_id));
        named = hikaru_config_find_output(&config, "DP-1", NULL);
        assert(hikaru_output_profile_steps(&base, named, true, &steps));
        assert(steps.has_second && steps.first.enabled && !steps.second.enabled);
        assert(steps.first.transform == HIKARU_TRANSFORM_90 && steps.first.custom_position);
        assert(!hikaru_state_prepare_output(&state, output_id, &steps.second, &ignored));
        assert(state.outputs[0].state == HIKARU_OUTPUT_CREATED);
        assert(finish_output_config(&state, output_id, &steps.first));
        assert(state.outputs[0].state == HIKARU_OUTPUT_ACTIVE);
        assert(state.outputs[0].transform == HIKARU_TRANSFORM_90);
        assert(finish_output_config(&state, output_id, &steps.second));
        assert(state.outputs[0].state == HIKARU_OUTPUT_DISABLED);
        assert(state.outputs[0].layout_explicit && state.outputs[0].layout_x == 1920);
        for (int index = 0; index < state.workspace_count; ++index) {
            if (strcmp(state.workspaces[index].name, "development") == 0) {
                development = index;
            }
        }
        assert(development > 0);
        assert(hikaru_state_reassign_output_workspace(&state, 0, development));
        assert(state.outputs[0].workspace_index == development);
    }

    assert(hikaru_config_parse(&config, "output HDMI-A-1 position 0,1080\n"));
    {
        hikaru_state state;
        struct hikaru_output_config current = {
            .width = 1920, .height = 1080, .scale = 1.0f, .enabled = true
        };
        hikaru_state_init(&state);
        assert(hikaru_state_add_output(&state, "HDMI-A-1", 1920, 1080));
        named = hikaru_config_find_output(&config, "HDMI-A-1", NULL);
        assert(hikaru_output_profile_steps(&current, named, false, &steps));
        assert(!steps.has_second && steps.first.enabled && steps.first.custom_position);
        assert(steps.first.y == 1080 && steps.first.transform == HIKARU_TRANSFORM_NORMAL);
        assert(finish_output_config(&state, state.outputs[0].id, &steps.first));
        assert(state.outputs[0].state == HIKARU_OUTPUT_ACTIVE);
        assert(state.outputs[0].layout_explicit && state.outputs[0].layout_y == 1080);
    }

    assert(hikaru_config_parse(&config, "output HDMI-A-1 transform 90 disable\n"));
    {
        hikaru_state state;
        struct hikaru_output_config current = {
            .width = 2560, .height = 1440, .scale = 1.0f, .enabled = true
        };
        hikaru_state_init(&state);
        assert(hikaru_state_add_output(&state, "HDMI-A-1", 2560, 1440));
        named = hikaru_config_find_output(&config, "HDMI-A-1", NULL);
        assert(hikaru_output_profile_steps(&current, named, false, &steps));
        assert(steps.has_second && steps.first.enabled && !steps.second.enabled);
        assert(steps.first.transform == HIKARU_TRANSFORM_90);
        assert(finish_output_config(&state, state.outputs[0].id, &steps.first));
        assert(state.outputs[0].state == HIKARU_OUTPUT_ACTIVE);
        assert(state.outputs[0].transform == HIKARU_TRANSFORM_90);
        assert(finish_output_config(&state, state.outputs[0].id, &steps.second));
        assert(state.outputs[0].state == HIKARU_OUTPUT_DISABLED);
        assert(state.outputs[0].transform == HIKARU_TRANSFORM_90);
    }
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
    assert(sheets == 6);

    assert(hikaru_state_add_output(&state, "HEADLESS-1", 800, 600));
    assert(hikaru_state_add_view(&state, "editor", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(hikaru_state_set_mark(&state, "a", state.views[0].id));
    const hikaru_state snapshot = state;
    config.sheets_per_workspace = HIKARU_MAX_SHEETS_PER_WORKSPACE + 1;
    assert(!hikaru_config_apply_state(&config, &state));
    assert(memcmp(&state, &snapshot, sizeof(state)) == 0);
    config.sheets_per_workspace = HIKARU_MAX_SHEETS_PER_WORKSPACE;
    config.workspace_count = HIKARU_MAX_WORKSPACES + 1;
    assert(!hikaru_config_apply_state(&config, &state));
    assert(memcmp(&state, &snapshot, sizeof(state)) == 0);
    assert(!hikaru_config_parse(&config,
        "workspace a\nworkspace b\nworkspace c\nworkspace d\n"
        "workspace e\nworkspace f\nworkspace g\n"));
    assert(!hikaru_config_parse(&config, "sheets 7\n"));
    assert(!hikaru_config_parse(&config, "window-rule firefox sheet 7\n"));
    assert(memcmp(&state, &snapshot, sizeof(state)) == 0);
    assert(hikaru_config_parse(&config,
        "workspace renamed\nworkspace b\nworkspace c\nworkspace d\n"
        "layout full\nsheets 6\n"));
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
    assert(hikaru_config_can_reload(&current, &next));
    next = current;
    strcpy(next.xkb_variant, "dvorak");
    assert(hikaru_config_can_reload(&current, &next));
    next = current;
    strcpy(next.xkb_options, "caps:escape");
    assert(hikaru_config_can_reload(&current, &next));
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

static void write_text(const char *path, const char *text) {
    FILE *file = fopen(path, "w");
    assert(file != NULL && fputs(text, file) >= 0 && fclose(file) == 0);
}

/* Search order below HIKARU_CONFIG: XDG_CONFIG_HOME, ~/.config, then the system
 * directory. HIKARU_SYSCONFDIR names that directory and replaces the compiled
 * one and /etc, which is also how the test setup keeps installs out. */
static void test_load_search_order(void) {
    char root[] = "/tmp/hikaru-search-XXXXXX";
    assert(mkdtemp(root) != NULL);
    char home[256], xdg[256], system[256], path[512];
    assert(snprintf(home, sizeof(home), "%s/home", root) > 0 && mkdir(home, 0700) == 0);
    assert(snprintf(xdg, sizeof(xdg), "%s/xdg", root) > 0 && mkdir(xdg, 0700) == 0);
    assert(snprintf(system, sizeof(system), "%s/etc", root) > 0 && mkdir(system, 0700) == 0);
    assert(snprintf(path, sizeof(path), "%s/hikaru", system) > 0 && mkdir(path, 0700) == 0);
    unsetenv("HIKARU_CONFIG");
    assert(setenv("HOME", home, 1) == 0 && setenv("XDG_CONFIG_HOME", xdg, 1) == 0);
    assert(setenv("HIKARU_SYSCONFDIR", system, 1) == 0);
    struct hikaru_config config;

    /* Nothing anywhere: compiled defaults, four workspaces. */
    assert(hikaru_config_load(&config) && config.workspace_count == 4 && config.appearance.border_px == 1);

    /* An installed system sample is found. */
    char system_file[512];
    assert(snprintf(system_file, sizeof(system_file), "%s/hikaru/hikaru.conf", system) > 0);
    write_text(system_file, "border 7\n");
    assert(hikaru_config_load(&config) && config.appearance.border_px == 7);

    /* ~/.config wins over the system file. */
    char user_dir[512], user_file[512];
    assert(snprintf(user_dir, sizeof(user_dir), "%s/.config", home) > 0 && mkdir(user_dir, 0700) == 0);
    assert(snprintf(user_dir, sizeof(user_dir), "%s/.config/hikaru", home) > 0 && mkdir(user_dir, 0700) == 0);
    assert(snprintf(user_file, sizeof(user_file), "%s/hikaru.conf", user_dir) > 0);
    write_text(user_file, "border 5\n");
    assert(hikaru_config_load(&config) && config.appearance.border_px == 5);

    /* XDG_CONFIG_HOME wins over ~/.config. */
    char xdg_dir[512], xdg_file[512];
    assert(snprintf(xdg_dir, sizeof(xdg_dir), "%s/hikaru", xdg) > 0 && mkdir(xdg_dir, 0700) == 0);
    assert(snprintf(xdg_file, sizeof(xdg_file), "%s/hikaru.conf", xdg_dir) > 0);
    write_text(xdg_file, "border 3\n");
    assert(hikaru_config_load(&config) && config.appearance.border_px == 3);

    /* HIKARU_CONFIG wins over everything. */
    char explicit_file[512];
    assert(snprintf(explicit_file, sizeof(explicit_file), "%s/explicit.conf", root) > 0);
    write_text(explicit_file, "border 1\n");
    assert(setenv("HIKARU_CONFIG", explicit_file, 1) == 0);
    assert(hikaru_config_load(&config) && config.appearance.border_px == 1);
    unsetenv("HIKARU_CONFIG");

    assert(unlink(explicit_file) == 0 && unlink(xdg_file) == 0 && rmdir(xdg_dir) == 0);
    assert(unlink(user_file) == 0 && rmdir(user_dir) == 0);
    assert(snprintf(user_dir, sizeof(user_dir), "%s/.config", home) > 0 && rmdir(user_dir) == 0);
    assert(unlink(system_file) == 0);
    assert(snprintf(path, sizeof(path), "%s/hikaru", system) > 0 && rmdir(path) == 0);
    assert(rmdir(system) == 0 && rmdir(xdg) == 0 && rmdir(home) == 0 && rmdir(root) == 0);
    unsetenv("HIKARU_SYSCONFDIR");
    unsetenv("XDG_CONFIG_HOME");
}

static void test_sample_configuration(const char *path) {
    struct hikaru_config config;
    struct hikaru_action action = {0};
    hikaru_state state;
    assert(hikaru_config_load_path(&config, path));
    assert(strcmp(config.xkb_layout, "eu") == 0);
    assert(config.layout == HIKARU_LAYOUT_GRID);
    assert(config.appearance.border_px == 2);
    assert(config.appearance.gap_inner == 8 && config.appearance.gap_outer == 4);
    /* Hikaru noir (ADR 0026), the same as the compiled defaults. */
    struct hikaru_config defaults;
    hikaru_config_defaults(&defaults);
    assert(config.appearance.background.r == 0x0b && config.appearance.background.g == 0x0b &&
        config.appearance.background.b == 0x0c);
    assert(config.appearance.focused.r == 0xf1 && config.appearance.focused.g == 0xee &&
        config.appearance.focused.b == 0xe8);
    assert(config.appearance.inactive.r == 0x3a && config.appearance.inactive.g == 0x3a &&
        config.appearance.inactive.b == 0x3e);
    assert(config.appearance.unfocused.r == 0x2c && config.appearance.unfocused.g == 0x2c &&
        config.appearance.unfocused.b == 0x30);
    assert(config.appearance.urgent.r == 0xe0 && config.appearance.urgent.g == 0x28 &&
        config.appearance.urgent.b == 0x3c);
    assert(memcmp(&config.appearance.background, &defaults.appearance.background, sizeof(struct hikaru_color)) == 0);
    assert(memcmp(&config.appearance.focused, &defaults.appearance.focused, sizeof(struct hikaru_color)) == 0);
    assert(memcmp(&config.appearance.inactive, &defaults.appearance.inactive, sizeof(struct hikaru_color)) == 0);
    assert(memcmp(&config.appearance.unfocused, &defaults.appearance.unfocused, sizeof(struct hikaru_color)) == 0);
    assert(memcmp(&config.appearance.urgent, &defaults.appearance.urgent, sizeof(struct hikaru_color)) == 0);
    assert(strcmp(config.cursor_theme, "Adwaita") == 0 && config.cursor_size == 24);
    assert(config.tap_to_click && config.natural_scroll && config.disable_while_typing && config.middle_emulation);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_Return, &action));
    assert(action.type == HIKARU_ACTION_TERMINAL);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_d, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 0);
    assert(strcmp(config.commands[0].argv[0], "hikaru-menu") == 0);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_b, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 1);
    assert(strcmp(config.commands[1].argv[0], "firefox") == 0);
    assert(!hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_e, &action));
    assert(config.sheets_per_workspace == 6);
    assert(config.workspace_count == 4);
    assert(strcmp(config.workspaces[2], "research") == 0);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_6, &action));
    assert(action.type == HIKARU_ACTION_SHEET && action.target_id == 5);
    assert(!hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_7, &action));
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 3), XKB_KEY_6, &action));
    assert(action.type == HIKARU_ACTION_WORKSPACE && action.target_id == 5);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 0), XKB_KEY_M, &action));
    assert(action.type == HIKARU_ACTION_LOCKER);
    assert(strcmp(config.locker, "hikaru-lock") == 0);
    /* Stasis locks there, and it hears of films that Hikaru does not. */
    assert(config.idle_lock == 0);
    assert(config.capture == HIKARU_CAPTURE_COMMANDS && config.commands[2].capture);
    assert(strcmp(config.commands[2].argv[0], "hikaru-screenshot") == 0 && !config.commands[1].capture);
    assert(strcmp(config.autostart, "hikaru-autostart") == 0);
    assert(hikaru_config_resolve_binding(&config, 0, XKB_KEY_XF86MonBrightnessUp, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 3);
    assert(strcmp(config.commands[action.target_id].argv[0], "brightnessctl") == 0);
    assert(strcmp(config.commands[action.target_id].argv[2], "+5%") == 0);
    assert(hikaru_config_resolve_binding(&config, 0, XKB_KEY_XF86MonBrightnessDown, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 4);
    assert(strcmp(config.commands[action.target_id].argv[2], "5%-") == 0);
    assert(hikaru_config_resolve_binding(&config, 0, XKB_KEY_XF86AudioRaiseVolume, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 5);
    assert(strcmp(config.commands[action.target_id].argv[0], "wpctl") == 0);
    assert(hikaru_config_resolve_binding(&config, 0, XKB_KEY_XF86AudioMute, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 7);
    assert(config.binding_count > 0 && config.binding_count < HIKARU_MAX_BINDINGS);
    assert(config.command_count == 9);
    assert(strcmp(config.commands[8].argv[0], "makoctl") == 0);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 0), XKB_KEY_N, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 8);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_n, &action));
    assert(action.type == HIKARU_ACTION_MINIMIZE);
    assert(!config.focus_border_obsolete);
    assert(config.appearance.animation_ms == 0);
    assert(!config.allow_tearing && config.blur == HIKARU_BLUR_OFF && config.gamma_temperature == 0);
    assert(!config.focus_follows_mouse && config.night_light);
    assert(config.night_light_from == 20 * 60 && config.night_light_to == 6 * 60);
    assert(config.night_light_temperature == 4000);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 0), XKB_KEY_R, &action));
    assert(action.type == HIKARU_ACTION_MODE && action.target_id == HIKARU_MODE_MOVE);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_minus, &action));
    assert(action.type == HIKARU_ACTION_SCRATCHPAD);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 3), XKB_KEY_s, &action));
    assert(action.type == HIKARU_ACTION_LAYOUT && action.target_id == HIKARU_LAYOUT_SPLIT);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 3), XKB_KEY_t, &action));
    assert(action.type == HIKARU_ACTION_LAYOUT && action.target_id == HIKARU_LAYOUT_STACK);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 3), XKB_KEY_f, &action));
    assert(action.type == HIKARU_ACTION_LAYOUT && action.target_id == HIKARU_LAYOUT_FULL);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 3), XKB_KEY_g, &action));
    assert(action.type == HIKARU_ACTION_LAYOUT && action.target_id == HIKARU_LAYOUT_GRID);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 3), XKB_KEY_c, &action));
    assert(action.type == HIKARU_ACTION_LAYOUT && action.target_id == HIKARU_LAYOUT_SCROLL);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_u, &action));
    assert(action.type == HIKARU_ACTION_FOCUS_URGENT);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_grave, &action));
    assert(action.type == HIKARU_ACTION_FOCUS_BACK);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 0), XKB_KEY_asciitilde, &action));
    assert(action.type == HIKARU_ACTION_WORKSPACE_BACK);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 2), XKB_KEY_bracketleft, &action));
    assert(action.type == HIKARU_ACTION_FOCUS_OUTPUT && action.target_id == -2);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_o, &action));
    assert(action.type == HIKARU_ACTION_MODE && action.target_id == HIKARU_MODE_OVERVIEW);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 2), XKB_KEY_n, &action));
    assert(action.type == HIKARU_ACTION_SHEET_NEXT);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 2), XKB_KEY_p, &action));
    assert(action.type == HIKARU_ACTION_SHEET_PREVIOUS);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 2), XKB_KEY_g, &action));
    assert(action.type == HIKARU_ACTION_GROUP_NEXT);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 2) | (1u << 0), XKB_KEY_G, &action));
    assert(action.type == HIKARU_ACTION_GROUP_ONLY);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 2) | (1u << 0), XKB_KEY_V, &action));
    assert(action.type == HIKARU_ACTION_GROUP_CONSUME);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_n, &action));
    assert(action.type == HIKARU_ACTION_MINIMIZE);
    assert(!hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_e, &action));
    assert(config.appearance.resize_edge_px == 4);
    assert(config.gesture_count == 4);
    assert(hikaru_config_resolve_gesture(&config, 3, HIKARU_GESTURE_SWIPE, HIKARU_GESTURE_LEFT, &action));
    assert(action.type == HIKARU_ACTION_WORKSPACE_PREVIOUS);
    assert(!hikaru_config_gesture_binds(&config, 3, HIKARU_GESTURE_PINCH));
    hikaru_state_init(&state);
    assert(hikaru_config_apply_state(&config, &state));
    assert(hikaru_state_is_valid(&state));
}

static void test_session_policies(void) {
    struct hikaru_config config;
    const struct hikaru_output_profile *profile;
    hikaru_state state;
    struct hikaru_change_set changes;

    hikaru_config_defaults(&config);
    assert(!config.has_pointer_accel);
    assert(config.pointer_accel_profile == HIKARU_POINTER_ACCEL_DEFAULT);
    assert(config.shortcut_inhibit == HIKARU_SHORTCUT_INHIBIT_ON);
    assert(config.window_rule_count == 0);
    assert(hikaru_config_parse(&config,
        "workspace default\n"
        "workspace research\n"
        "pointer-accel -0.25\n"
        "pointer-accel-profile flat\n"
        "shortcuts-inhibit fullscreen\n"
        "window-rule firefox workspace research sheet 2 floating\n"
        "window-rule org.gnome.Nautilus tiled\n"
        "output DP-1 mode 1920x1080\n"
        "output HDMI-A-1 serial ABC123 mode 3440x1440 workspace research\n"));
    assert(config.has_pointer_accel && config.pointer_accel == -0.25);
    assert(config.pointer_accel_profile == HIKARU_POINTER_ACCEL_FLAT);
    assert(config.shortcut_inhibit == HIKARU_SHORTCUT_INHIBIT_FULLSCREEN);
    assert(config.window_rule_count == 2);
    assert(strcmp(config.window_rules[0].app_id, "firefox") == 0);
    assert(strcmp(config.window_rules[0].workspace, "research") == 0);
    assert(config.window_rules[0].sheet_ordinal == 1);
    assert(config.window_rules[0].arrangement == HIKARU_RULE_ARRANGE_FLOATING);
    assert(config.window_rules[1].arrangement == HIKARU_RULE_ARRANGE_TILED);
    assert(config.window_rules[1].workspace[0] == '\0');
    profile = hikaru_config_find_output(&config, "HDMI-A-1", NULL);
    assert(profile == NULL || strcmp(profile->name, "HDMI-A-1") != 0 || profile->serial[0] == '\0');
    profile = hikaru_config_find_output(&config, "DP-2", "ABC123");
    assert(profile != NULL && strcmp(profile->serial, "ABC123") == 0);
    assert(profile->width == 3440 && strcmp(profile->workspace, "research") == 0);
    profile = hikaru_config_find_output(&config, "HDMI-A-1", "other");
    assert(profile == NULL);
    profile = hikaru_config_find_output(&config, "DP-1", "ABC123");
    assert(profile != NULL && strcmp(profile->serial, "ABC123") == 0);
    profile = hikaru_config_find_output(&config, "DP-1", NULL);
    assert(profile != NULL && strcmp(profile->name, "DP-1") == 0 && profile->serial[0] == '\0');
    assert(hikaru_config_parse(&config,
        "output DP-1 mode 1920x1080\n"
        "output DP-1 serial ABC123 mode 3440x1440\n"));
    assert(config.output_profile_count == 2);
    assert(hikaru_config_parse(&config, "output DP-1 serial ABC123 mode 1x1\noutput HDMI-A-1 serial ABC123 mode 2x2\n"));
    assert(config.output_profile_count == 1);
    profile = hikaru_config_find_output(&config, "eDP-1", "ABC123");
    assert(profile != NULL && profile->width == 2);
    assert(!hikaru_config_parse(&config, "pointer-accel 1.5\n"));
    assert(!hikaru_config_parse(&config, "pointer-accel-profile custom\n"));
    assert(!hikaru_config_parse(&config, "shortcuts-inhibit maybe\n"));
    assert(!hikaru_config_parse(&config, "window-rule firefox\n"));
    assert(!hikaru_config_parse(&config, "window-rule firefox workspace missing\n"));
    assert(!hikaru_config_parse(&config, "output DP-1 serial\n"));
    hikaru_state_init(&state);
    assert(hikaru_config_parse(&config,
        "workspace default\n"
        "workspace research\n"
        "shortcuts-inhibit off\n"
        "window-rule firefox workspace research floating\n"));
    assert(hikaru_config_apply_state(&config, &state));
    assert(state.shortcut_inhibit == HIKARU_SHORTCUT_INHIBIT_OFF);
    assert(state.window_rule_count == 1);
    assert(!hikaru_shortcut_inhibit_allowed(&state, true));
    state.shortcut_inhibit = HIKARU_SHORTCUT_INHIBIT_FULLSCREEN;
    assert(hikaru_shortcut_inhibit_allowed(&state, true));
    assert(!hikaru_shortcut_inhibit_allowed(&state, false));
    state.shortcut_inhibit = HIKARU_SHORTCUT_INHIBIT_ON;
    assert(hikaru_shortcut_inhibit_allowed(&state, false));
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_set_output_serial(&state, state.outputs[0].id, "ABC123"));
    assert(strcmp(state.outputs[0].serial, "ABC123") == 0);
    assert(hikaru_state_add_view(&state, "editor", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(hikaru_state_add_view(&state, "browser", 0, 0));
    assert(hikaru_state_view_app_id(&state, state.views[1].id, "firefox", &changes));
    assert(state.views[1].workspace_index == 1);
    assert(state.views[1].arrangement == HIKARU_ARRANGE_FLOATING);
    assert(state.focus.view_index == 0);
    assert(changes.flags & HIKARU_CHANGE_VIEWS);
    assert(hikaru_state_is_valid(&state));
}

static void test_session_gaps(void) {
    struct hikaru_config config;
    struct hikaru_input_settings other;
    struct hikaru_input_settings named;
    struct hikaru_input_settings replaced;
    hikaru_state state;

    hikaru_config_defaults(&config);
    assert(hikaru_config_parse(&config,
        "focus-border 3\n"
        "animation-ms 120\n"
        "allow-tearing on\n"
        "blur dim\n"
        "gamma-temperature 4000\n"
        "layout scroll\n"
        "pointer-accel 0.5\n"
        "pointer-accel-profile adaptive\n"
        "tap-to-click on\n"
        "input * tap off accel -0.2\n"
        "input \"Logitech MX Master\" left-handed on accel 0.1 accel-profile flat\n"));
    /* Obsolete: still parsed so older files load, recorded, and without effect. */
    assert(config.focus_border_obsolete);
    assert(config.appearance.animation_ms == 120);
    assert(config.allow_tearing);
    assert(config.blur == HIKARU_BLUR_DIM);
    assert(config.gamma_temperature == 4000);
    assert(config.layout == HIKARU_LAYOUT_SCROLL);
    hikaru_config_input_effective(&config, "Other Mouse", &other);
    assert(!other.tap_to_click);
    assert(other.has_pointer_accel && other.pointer_accel == -0.2);
    assert(other.pointer_accel_profile == HIKARU_POINTER_ACCEL_ADAPTIVE);
    assert(!other.has_left_handed);
    hikaru_config_input_effective(&config, "Logitech MX Master", &named);
    assert(!named.tap_to_click);
    assert(named.has_left_handed && named.left_handed);
    assert(named.has_pointer_accel && named.pointer_accel == 0.1);
    assert(named.pointer_accel_profile == HIKARU_POINTER_ACCEL_FLAT);
    assert(hikaru_config_parse(&config,
        "input * tap off\n"
        "input * natural-scroll off\n"));
    hikaru_config_input_effective(&config, "Other Mouse", &replaced);
    assert(replaced.tap_to_click);
    assert(!replaced.natural_scroll);
    assert(!replaced.has_pointer_accel);
    hikaru_state_init(&state);
    assert(hikaru_config_parse(&config,
        "focus-border 4\n"
        "animation-ms 0\n"
        "allow-tearing off\n"
        "blur off\n"
        "gamma-temperature 0\n"
        "layout scroll\n"));
    assert(hikaru_config_apply_state(&config, &state));
    assert(config.focus_border_obsolete);
    assert(state.appearance.animation_ms == 0);
    assert(!state.allow_tearing);
    assert(state.blur == HIKARU_BLUR_OFF);
    assert(state.gamma_temperature == 0);
    assert(state.focus_follows_mouse && !state.night_light);
    assert(state.sheets[0].layout == HIKARU_LAYOUT_SCROLL);
    assert(!hikaru_config_parse(&config, "focus-border 33\n"));
    assert(!hikaru_config_parse(&config, "animation-ms 1001\n"));
    assert(!hikaru_config_parse(&config, "blur gaussian\n"));
    assert(!hikaru_config_parse(&config, "gamma-temperature 500\n"));
    /* Jails, guests, and containers, each with the color of its frame. */
    assert(hikaru_config_parse(&config, "") && config.jail_count == 0);
    assert(hikaru_config_parse(&config, "jail browser #5f87af\njail bank.2 #AF875F\n") && config.jail_count == 2);
    assert(strcmp(config.jails[0].name, "browser") == 0 && config.jails[0].color.g == 0x87);
    assert(strcmp(config.jails[1].name, "bank.2") == 0 && config.jails[1].color.r == 0xaf);
    /* The last line for a name counts. */
    assert(hikaru_config_parse(&config, "jail browser #5f87af\njail browser #000001\n"));
    assert(config.jail_count == 1 && config.jails[0].color.b == 1);
    /* The name is also that of a directory. */
    const char *bad_jails[] = { "jail\n", "jail browser\n", "jail browser blue\n", "jail browser #5f87af 4\n",
        "jail ../up #5f87af\n", "jail a/b #5f87af\n", "jail .hidden #5f87af\n", "jail -x #5f87af\n",
        "jail unknown #5f87af\n", "jail a-name-of-thirty-two-characters- #5f87af\n" };
    for (size_t index = 0; index < sizeof(bad_jails) / sizeof(bad_jails[0]); ++index) {
        assert(!hikaru_config_parse(&config, bad_jails[index]));
    }
    {
        char many[HIKARU_MAX_JAILS * 24 + 32] = "";
        for (int index = 0; index < HIKARU_MAX_JAILS; ++index) {
            snprintf(many + strlen(many), sizeof(many) - strlen(many), "jail j%d #010203\n", index);
        }
        assert(hikaru_config_parse(&config, many) && config.jail_count == HIKARU_MAX_JAILS);
        hikaru_state jail_state;
        hikaru_state_init(&jail_state);
        assert(hikaru_config_apply_state(&config, &jail_state) && jail_state.jail_count == HIKARU_MAX_JAILS);
        assert(strcmp(jail_state.jails[3].name, "j3") == 0 && jail_state.jails[3].color.g == 2);
        strcat(many, "jail more #010203\n");
        assert(!hikaru_config_parse(&config, many));
        assert(hikaru_config_parse(&config, "") && hikaru_config_apply_state(&config, &jail_state));
        assert(jail_state.jail_count == 0);
    }
    /* Who may copy the screen: every program unless said otherwise. */
    assert(hikaru_config_parse(&config, "") && config.capture == HIKARU_CAPTURE_ANY);
    assert(hikaru_config_parse(&config, "capture off\n") && config.capture == HIKARU_CAPTURE_OFF);
    assert(hikaru_config_parse(&config, "capture screenshot\n") && config.capture == HIKARU_CAPTURE_COMMANDS);
    for (int index = 0; index < config.command_count; ++index) {
        assert(config.commands[index].capture == (strcmp(config.commands[index].name, "screenshot") == 0));
    }
    /* The order of the lines does not matter, and the last capture counts. */
    assert(hikaru_config_parse(&config,
        "capture any\ncapture record  shot\nexec shot grim\nexec record wf-recorder -f film\nexec shot grim -t jpeg\n"));
    assert(config.capture == HIKARU_CAPTURE_COMMANDS);
    for (int index = 0; index < config.command_count; ++index) {
        assert(config.commands[index].capture == (strcmp(config.commands[index].name, "shot") == 0 ||
            strcmp(config.commands[index].name, "record") == 0));
    }
    assert(hikaru_config_parse(&config, "capture screenshot\ncapture any\n") && config.capture == HIKARU_CAPTURE_ANY);
    for (int index = 0; index < config.command_count; ++index) {
        assert(!config.commands[index].capture);
    }
    assert(!hikaru_config_parse(&config, "capture\n"));
    assert(!hikaru_config_parse(&config, "capture recorder\n") && strstr(config.error, "recorder") != NULL);
    assert(!hikaru_config_parse(&config, "capture screenshot any\n"));
    assert(!hikaru_config_parse(&config, "capture off screenshot\n"));
    {
        hikaru_state capture_state;
        hikaru_state_init(&capture_state);
        assert(hikaru_config_parse(&config, "capture screenshot\n"));
        assert(hikaru_config_apply_state(&config, &capture_state));
        assert(capture_state.security.capture == HIKARU_CAPTURE_COMMANDS);
        assert(capture_state.security.session_contents_exposed);
    }
    /* Lock without input: off unless asked for. */
    assert(hikaru_config_parse(&config, "") && config.idle_lock == 0 && config.idle_lock_limit == 10800);
    assert(hikaru_config_parse(&config, "idle-lock 300\n") && config.idle_lock == 300);
    assert(config.idle_lock_limit == 10800);
    assert(hikaru_config_parse(&config, "idle-lock off\n") && config.idle_lock == 0);
    assert(hikaru_config_parse(&config, "idle-lock 0\n") && config.idle_lock == 0);
    /* The limit follows a longer wait, and must not be shorter when given. */
    assert(hikaru_config_parse(&config, "idle-lock 20000\n") && config.idle_lock_limit == 20000);
    assert(hikaru_config_parse(&config, "idle-lock-limit 300\nidle-lock 300\n") && config.idle_lock_limit == 300);
    assert(hikaru_config_parse(&config, "idle-lock 300\nidle-lock-limit off\n") && config.idle_lock_limit == 0);
    assert(!hikaru_config_parse(&config, "idle-lock 300\nidle-lock-limit 299\n"));
    assert(!hikaru_config_parse(&config, "idle-lock -1\n"));
    assert(!hikaru_config_parse(&config, "idle-lock 5m\n"));
    assert(!hikaru_config_parse(&config, "idle-lock 86401\n"));
    {
        hikaru_state idle_state;
        hikaru_state_init(&idle_state);
        hikaru_state_note_input(&idle_state, 5000);
        assert(hikaru_config_parse(&config, "idle-lock 60\nidle-lock-limit 120\n"));
        assert(hikaru_config_apply_state(&config, &idle_state));
        assert(idle_state.idle.lock_after == 60 && idle_state.idle.lock_limit == 120);
        /* A reload does not count as input. */
        assert(idle_state.idle.last_input_ms == 5000);
        config.idle_lock_limit = 30;
        assert(!hikaru_config_apply_state(&config, &idle_state));
    }
    assert(!hikaru_config_parse(&config, "night-light-from 25:00\n"));
    /* Clock values are H:MM or HH:MM digits; no signs, blanks, or overflow. */
    assert(hikaru_config_parse(&config, "night-light-from 7:30\n") && config.night_light_from == 7 * 60 + 30);
    assert(!hikaru_config_parse(&config, "night-light-from 20:0\n"));
    assert(!hikaru_config_parse(&config, "night-light-from +20:00\n"));
    assert(!hikaru_config_parse(&config, "night-light-from 99999999999:00\n"));
    assert(!hikaru_config_parse(&config, "night-light-from 20:00x\n"));
    assert(!hikaru_config_parse(&config, "night-light-from 20:00\nnight-light-to 20:00\n"));
    assert(!hikaru_config_parse(&config, "night-light-temperature 500\n"));
    assert(!hikaru_config_parse(&config, "focus-follows-mouse maybe\n"));
    assert(hikaru_config_parse(&config,
        "night-light on\n"
        "night-light-from 20:00\n"
        "night-light-to 06:00\n"
        "night-light-temperature 3500\n"
        "focus-follows-mouse off\n"));
    assert(hikaru_config_apply_state(&config, &state));
    assert(state.night_light && state.night_light_temperature == 3500 && !state.focus_follows_mouse);
    assert(hikaru_effective_gamma_temperature(&state, 21 * 60) == 3500);
    assert(hikaru_effective_gamma_temperature(&state, 12 * 60) == 6500);
    assert(!hikaru_config_parse(&config, "allow-tearing maybe\n"));
    assert(!hikaru_config_parse(&config, "input \"unterminated\n"));
    assert(!hikaru_config_parse(&config, "input * accel 2\n"));
    assert(hikaru_state_is_valid(&state));
}

static void test_session_ergonomics_config(void) {
    struct hikaru_config config;
    struct hikaru_action action;
    struct hikaru_input_settings settings;
    const struct hikaru_output_profile *profile;

    hikaru_config_defaults(&config);
    assert(config.appearance.resize_edge_px == 4);
    assert(config.gesture_count == 4);
    assert(config.click_method == HIKARU_CLICK_DEFAULT);
    assert(!config.has_drag_lock && !config.has_scroll_factor);
    assert(hikaru_config_gesture_binds(&config, 3, HIKARU_GESTURE_SWIPE));
    assert(!hikaru_config_gesture_binds(&config, 2, HIKARU_GESTURE_SWIPE));
    assert(hikaru_config_resolve_gesture(&config, 3, HIKARU_GESTURE_SWIPE, HIKARU_GESTURE_DOWN, &action));
    assert(action.type == HIKARU_ACTION_SHEET_NEXT);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 2), XKB_KEY_n, &action));
    assert(action.type == HIKARU_ACTION_SHEET_NEXT);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_n, &action));
    assert(action.type == HIKARU_ACTION_MINIMIZE);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 2), XKB_KEY_g, &action));
    assert(action.type == HIKARU_ACTION_GROUP_NEXT);
    assert(hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_g, &action));
    assert(action.type == HIKARU_ACTION_GROUP_TOGGLE);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 0), XKB_KEY_G, &action));
    assert(action.type == HIKARU_ACTION_MODE && action.target_id == HIKARU_MODE_GROUP);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 2) | (1u << 0), XKB_KEY_v, &action));
    assert(action.type == HIKARU_ACTION_GROUP_CONSUME);
    assert(hikaru_config_resolve_binding(&config, (1u << 6) | (1u << 2) | (1u << 0), XKB_KEY_V, &action));
    assert(action.type == HIKARU_ACTION_GROUP_CONSUME);
    assert(!hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_e, &action));

    assert(hikaru_config_parse(&config,
        "workspace default\n"
        "workspace research\n"
        "output DP-1 adaptive-sync on\n"
        "window-rule firefox title Picture-in-Picture floating\n"
        "window-rule * type dialog floating\n"
        "window-rule firefox title \"Save As\" workspace research floating\n"
        "click-method clickfinger\n"
        "drag-lock on\n"
        "scroll-factor 1.5\n"
        "resize-edge 6\n"
        "input * click-method button-areas\n"
        "input \"Touchpad\" events disabled map-to-output DP-1 "
        "calibration 1 0 0 0 1 0 drag-lock off scroll-factor 2\n"
        "gesture 3 swipe left workspace-next\n"
        "gesture 4 pinch out sheet-next\n"
        "gesture 3 hold none focus-urgent\n"));
    profile = hikaru_config_find_output(&config, "DP-1", NULL);
    assert(profile != NULL && profile->has_adaptive_sync && profile->adaptive_sync);
    assert(config.window_rule_count == 3);
    assert(strcmp(config.window_rules[0].app_id, "firefox") == 0);
    assert(strcmp(config.window_rules[0].title, "Picture-in-Picture") == 0);
    assert(config.window_rules[0].arrangement == HIKARU_RULE_ARRANGE_FLOATING);
    assert(config.window_rules[0].type == HIKARU_RULE_TYPE_ANY);
    assert(config.window_rules[1].app_id[0] == '\0');
    assert(config.window_rules[1].type == HIKARU_RULE_TYPE_DIALOG);
    assert(strcmp(config.window_rules[2].title, "Save As") == 0);
    assert(strcmp(config.window_rules[2].workspace, "research") == 0);
    assert(config.click_method == HIKARU_CLICK_CLICKFINGER);
    assert(config.has_drag_lock && config.drag_lock);
    assert(config.has_scroll_factor && config.scroll_factor == 1.5);
    assert(config.appearance.resize_edge_px == 6);
    hikaru_config_input_effective(&config, "Touchpad", &settings);
    assert(settings.click_method == HIKARU_CLICK_BUTTON_AREAS);
    assert(settings.send_events == HIKARU_SEND_EVENTS_DISABLED);
    assert(settings.has_map_output && strcmp(settings.map_output, "DP-1") == 0);
    assert(settings.has_calibration && settings.calibration[0] == 1.0 && settings.calibration[4] == 1.0);
    assert(settings.has_drag_lock && !settings.drag_lock);
    assert(settings.has_scroll_factor && settings.scroll_factor == 2.0);
    hikaru_config_input_effective(&config, "Mouse", &settings);
    assert(settings.click_method == HIKARU_CLICK_BUTTON_AREAS);
    assert(settings.has_scroll_factor && settings.scroll_factor == 1.5);
    assert(!settings.has_calibration && settings.send_events == HIKARU_SEND_EVENTS_DEFAULT);
    assert(config.gesture_count == 6);
    assert(hikaru_config_resolve_gesture(&config, 3, HIKARU_GESTURE_SWIPE, HIKARU_GESTURE_LEFT, &action));
    assert(action.type == HIKARU_ACTION_WORKSPACE_NEXT);
    assert(hikaru_config_resolve_gesture(&config, 3, HIKARU_GESTURE_SWIPE, HIKARU_GESTURE_RIGHT, &action));
    assert(action.type == HIKARU_ACTION_WORKSPACE_NEXT);
    assert(hikaru_config_resolve_gesture(&config, 4, HIKARU_GESTURE_PINCH, HIKARU_GESTURE_OUT, &action));
    assert(action.type == HIKARU_ACTION_SHEET_NEXT);
    assert(hikaru_config_gesture_binds(&config, 3, HIKARU_GESTURE_HOLD));
    assert(hikaru_config_parse(&config,
        "input \"Touchpad\" events disabled\n"
        "input \"Touchpad\" tap off\n"));
    hikaru_config_input_effective(&config, "Touchpad", &settings);
    assert(settings.send_events == HIKARU_SEND_EVENTS_DEFAULT);
    assert(!settings.has_calibration && settings.tap_to_click == false);

    assert(!hikaru_config_parse(&config, "output DP-1 adaptive-sync maybe\n"));
    assert(!hikaru_config_parse(&config, "resize-edge 33\n"));
    assert(!hikaru_config_parse(&config, "resize-edge -1\n"));
    assert(!hikaru_config_parse(&config, "click-method maybe\n"));
    assert(!hikaru_config_parse(&config, "scroll-factor 0\n"));
    assert(!hikaru_config_parse(&config, "scroll-factor 11\n"));
    assert(!hikaru_config_parse(&config, "gesture 3 swipe in workspace-next\n"));
    assert(!hikaru_config_parse(&config, "gesture 1 swipe left workspace-next\n"));
    assert(!hikaru_config_parse(&config, "gesture 3 hold left focus-urgent\n"));
    assert(!hikaru_config_parse(&config, "window-rule * title Picture\n"));
    assert(!hikaru_config_parse(&config, "window-rule * type popup floating\n"));
    assert(!hikaru_config_parse(&config, "input \"Touchpad\" calibration 1 0 0 0 1\n"));
    assert(!hikaru_config_parse(&config, "input \"Touchpad\" map-to-output\n"));
    assert(!hikaru_config_parse(&config, "input \"Touchpad\" events maybe\n"));
}

static void test_freebsd_configuration(const char *linux_path) {
    char path[512];
    const char *slash = strrchr(linux_path, '/');
    struct hikaru_config config;
    struct hikaru_action action;
    hikaru_state state;
    int wrote;
    if (slash == NULL) {
        wrote = snprintf(path, sizeof(path), "hikaru.freebsd.conf");
    } else {
        wrote = snprintf(path, sizeof(path), "%.*s/hikaru.freebsd.conf",
            (int)(slash - linux_path), linux_path);
    }
    assert(wrote > 0 && (size_t)wrote < sizeof(path));
    assert(hikaru_config_load_path(&config, path));
    assert(strcmp(config.terminal, "foot") == 0);
    assert(strcmp(config.xkb_layout, "us") == 0);
    assert(strcmp(config.locker, "hikaru-lock") == 0);
    assert(config.idle_lock == 300 && config.idle_lock_limit == 10800);
    assert(config.capture == HIKARU_CAPTURE_COMMANDS && config.commands[2].capture);
    assert(strcmp(config.commands[2].argv[0], "hikaru-screenshot") == 0 && !config.commands[1].capture);
    assert(strcmp(config.autostart, "hikaru-autostart") == 0);
    assert(config.command_count == 9);
    assert(strcmp(config.commands[3].argv[0], "backlight") == 0);
    assert(strcmp(config.commands[3].argv[1], "incr") == 0);
    assert(strcmp(config.commands[3].argv[2], "5") == 0);
    assert(strcmp(config.commands[4].argv[0], "backlight") == 0);
    assert(strcmp(config.commands[4].argv[1], "decr") == 0);
    assert(strcmp(config.commands[5].argv[0], "mixer") == 0);
    assert(strcmp(config.commands[5].argv[1], "vol=+5%") == 0);
    assert(strcmp(config.commands[6].argv[1], "vol=-5%") == 0);
    assert(strcmp(config.commands[7].argv[1], "vol.mute=toggle") == 0);
    assert(config.layout == HIKARU_LAYOUT_GRID);
    assert(config.appearance.border_px == 2);
    assert(config.appearance.gap_inner == 8 && config.appearance.gap_outer == 4);
    assert(config.appearance.background.r == 0x0b && config.appearance.background.g == 0x0b &&
        config.appearance.background.b == 0x0c);
    assert(config.appearance.focused.r == 0xf1 && config.appearance.focused.g == 0xee &&
        config.appearance.focused.b == 0xe8);
    assert(config.appearance.inactive.r == 0x3a && config.appearance.inactive.g == 0x3a &&
        config.appearance.inactive.b == 0x3e);
    assert(config.appearance.unfocused.r == 0x2c && config.appearance.unfocused.g == 0x2c &&
        config.appearance.unfocused.b == 0x30);
    assert(config.appearance.urgent.r == 0xe0 && config.appearance.urgent.g == 0x28 &&
        config.appearance.urgent.b == 0x3c);
    assert(strcmp(config.cursor_theme, "Adwaita") == 0);
    assert(!config.focus_follows_mouse);
    assert(!hikaru_config_resolve_binding(&config, 1u << 6, XKB_KEY_e, &action));
    assert(hikaru_config_resolve_binding(&config, 0, XKB_KEY_XF86MonBrightnessUp, &action));
    assert(action.type == HIKARU_ACTION_EXEC && action.target_id == 3);
    hikaru_state_init(&state);
    assert(hikaru_config_apply_state(&config, &state));
    assert(hikaru_state_is_valid(&state));
}

int main(int argc, char **argv) {
    test_defaults_and_parse();
    test_output_profiles();
    test_session_policies();
    test_session_gaps();
    test_apply_and_reload_bounds();
    test_reload_scope();
    test_session_ergonomics_config();
    test_load_file_boundaries();
    test_load_rejects_present_invalid_file();
    test_load_search_order();
    if (argc == 2) {
        test_sample_configuration(argv[1]);
        test_freebsd_configuration(argv[1]);
    }
    return 0;
}
