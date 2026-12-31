#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hikaru_core.h"
#include "hikaru_ipc.h"

static void test_ipc_commands(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "HEADLESS-1", 800, 600));
    assert(hikaru_state_add_view(&state, "terminal", 0, 0));
    assert(hikaru_state_add_view(&state, "editor", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(hikaru_state_set_mark(&state, "a", state.views[0].id));
    char reply[2048];
    assert(hikaru_ipc_handle_command(&state, NULL, NULL, "state", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "name=Hikaru") != NULL);
    assert(strstr(reply, "OK") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, NULL, "views", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "terminal") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, NULL, "focus", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "view=0") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, NULL, "views", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "minimized=0") != NULL);
    assert(strstr(reply, "content=none") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, NULL, "workspaces", reply, sizeof(reply)) > 0);
    assert(hikaru_ipc_handle_command(&state, NULL, NULL, "sheets", reply, sizeof(reply)) > 0);
    assert(hikaru_ipc_handle_command(&state, NULL, NULL, "marks", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "name=a") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, NULL, "security", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "capture_advertised=0") != NULL);
    assert(strstr(reply, "sandbox_filter=1") != NULL);
    assert(strstr(reply, "xwayland=") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, NULL, "views", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "scanout_candidate=0") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, NULL, "input", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "touches=") != NULL);
    assert(strstr(reply, "shortcut_inhibit=0") != NULL);
    assert(strstr(reply, "ime=0") != NULL);
    assert(strstr(reply, "ime_grab=0") != NULL);
    assert(strstr(reply, " modifiers=none\nOK\n") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, NULL, "renderer", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "scanout=0 failed=0 drawing=software gpu_resets=0\nOK\n") != NULL);
    assert(hikaru_state_connect_client(&state) >= 0);
    assert(hikaru_ipc_handle_command(&state, NULL, NULL, "clients", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "phase=") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, NULL, "surfaces", reply, sizeof(reply)) > 0);
    assert(strstr(reply, "OK") != NULL);
    int result = hikaru_ipc_handle_command(&state, NULL, NULL, "reload", reply, sizeof(reply));
    assert((result & HIKARU_IPC_FLAG_RELOAD) != 0);
    assert((result & ~HIKARU_IPC_FLAG_MASK) < (int)sizeof(reply));
    assert(strstr(reply, "reload-requested") != NULL);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "lock", reply, sizeof(reply));
    assert((result & HIKARU_IPC_FLAG_LOCKER) != 0);
    assert((result & ~HIKARU_IPC_FLAG_MASK) == (int)strlen(reply));
    assert((result & ~HIKARU_IPC_FLAG_MASK) < 64);
    assert(state.lock == HIKARU_LOCK_NORMAL);
    /* A text that the user carries: from where and how long it is, but not for
     * others. Only a key moves it, not a program that asks here. */
    assert(hikaru_ipc_handle_command(&state, NULL, NULL, "state", reply, sizeof(reply)) > 0);
    assert(strstr(reply, " primary=-1 carry=none carry_length=0 carry_from= carry_from_color=\nOK\n") != NULL);
    state.jails[0] = (struct hikaru_jail){ .name = "a b", .color = {0x5f, 0x87, 0xaf} };
    state.jail_count = 1;
    state.carry = (struct hikaru_carry){ .phase = HIKARU_CARRY_TAKEN, .from = "a b", .length = 42 };
    assert(hikaru_ipc_handle_command(&state, NULL, NULL, "state", reply, sizeof(reply)) > 0);
    assert(strstr(reply, " carry=taken carry_length=42 carry_from=a%20b carry_from_color=5f87af\nOK\n") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, NULL, "redacted state", reply, sizeof(reply)) > 0);
    assert(strstr(reply, " carry=taken carry_length=0 carry_from=[redacted] ") != NULL);
    const char *const by_key[] = { "action clipboard-take", "action clipboard-give" };
    for (int index = 0; index < 2; ++index) {
        result = hikaru_ipc_handle_command(&state, NULL, NULL, by_key[index], reply, sizeof(reply));
        assert(result > 0 && strstr(reply, "ERR unknown-action") != NULL && state.carry.phase == HIKARU_CARRY_TAKEN);
    }
    state.carry = (struct hikaru_carry){0};
    state.jail_count = 0;
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "not-a-command", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "ERR") != NULL);
    assert(hikaru_ipc_handle_command(&state, NULL, NULL, "state", reply, 4) < 0);

    struct hikaru_action parsed;
    assert(hikaru_action_parse("sheet-2", &parsed) && parsed.type == HIKARU_ACTION_SHEET && parsed.target_id == 1);
    assert(hikaru_action_parse("workspace-3", &parsed) && parsed.type == HIKARU_ACTION_WORKSPACE && parsed.target_id == 2);
    assert(!hikaru_action_parse("pointer-move", &parsed));

    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action focus-next", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "OK action=focus-next") != NULL);
    assert(state.focus.view_index == 1);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action focus-view 0", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "OK") != NULL);
    assert(state.focus.view_index == 0);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action sheet 2", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "OK action=sheet") != NULL);
    assert(state.focus.sheet_index == 1);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action sheet-1", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "OK") != NULL);
    assert(state.focus.sheet_index == 0);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action mark-set b", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "OK") != NULL);
    assert(hikaru_state_mark_view(&state, "b") == state.views[state.focus.view_index].id);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action layout-cycle", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "OK") != NULL);
    assert(state.sheets[state.focus.sheet_index].layout == HIKARU_LAYOUT_SCROLL);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action layout-cycle", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "OK") != NULL);
    assert(state.sheets[state.focus.sheet_index].layout == HIKARU_LAYOUT_SPLIT);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action group-assign g", reply, sizeof(reply));
    assert(result > 0);
    const int grouped_index = state.focus.view_index;
    assert(grouped_index >= 0);
    const int group_id = state.views[grouped_index].group_id;
    assert(group_id >= 0);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action group-toggle", reply, sizeof(reply));
    assert(result > 0);
    const int group_index = hikaru_state_group_index_from_id(&state, group_id);
    assert(group_index >= 0 && state.groups[group_index].hidden);
    assert(state.focus.view_index != grouped_index);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action group-toggle", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "OK") != NULL);
    assert(!state.groups[group_index].hidden);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action fullscreen", reply, sizeof(reply));
    assert(result > 0);
    assert(state.views[state.focus.view_index].arrangement == HIKARU_ARRANGE_FULLSCREEN);
    const int minimized_index = state.focus.view_index;
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action minimize", reply, sizeof(reply));
    assert(result > 0);
    assert(state.views[minimized_index].minimized);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action terminal", reply, sizeof(reply));
    assert((result & HIKARU_IPC_FLAG_TERMINAL) != 0);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action stop", reply, sizeof(reply));
    assert((result & HIKARU_IPC_FLAG_STOP) != 0);
    assert(state.input.stop_requested);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action lock", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "ERR unknown-action") != NULL);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action mark-set", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "ERR unknown-action") != NULL);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action sheet", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "ERR unknown-action") != NULL);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action sheet 2 extra", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "ERR unknown-action") != NULL);

    assert(hikaru_state_add_output(&state, "HEADLESS-2", 1024, 768));
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "outputs", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "enabled=1") != NULL);
    /* Refresh, rotation, and orientation come from Core; a rotated 1024x768
     * panel stands as a portrait. Make and model need the output adapter. */
    state.outputs[1].refresh_mhz = 59951;
    state.outputs[1].transform = HIKARU_TRANSFORM_270;
    snprintf(state.outputs[1].serial, sizeof(state.outputs[1].serial), "AB 12");
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "outputs", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, " refresh=59.951 transform=270 orientation=portrait ") != NULL);
    assert(strstr(reply, " transform=normal orientation=landscape ") != NULL);
    assert(strstr(reply, " make= model= serial=AB%2012 physical=0x0mm\n") != NULL);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "redacted outputs", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "serial=[redacted]") != NULL && strstr(reply, "AB%2012") == NULL);
    /* subscribe only answers; the transport keeps the connection. */
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "subscribe", reply, sizeof(reply));
    assert((result & HIKARU_IPC_FLAG_SUBSCRIBE) && strcmp(reply, "OK subscribed\n") == 0);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "redacted subscribe", reply, sizeof(reply));
    assert(result & HIKARU_IPC_FLAG_SUBSCRIBE);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "subscribe now", reply, sizeof(reply));
    assert(!(result & HIKARU_IPC_FLAG_SUBSCRIBE) && strstr(reply, "ERR unknown-command") != NULL);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "modes", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "modes output=1 name=HEADLESS-2 count=0 listed=0\n") != NULL);
    assert(strstr(reply, "\nOK\n") != NULL && strstr(reply, "mode output=") == NULL);
    state.outputs[1].refresh_mhz = 0;
    state.outputs[1].transform = HIKARU_TRANSFORM_NORMAL;
    state.outputs[1].serial[0] = '\0';
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "output-disable 1", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "OK output-disable id=1") != NULL);
    assert(state.outputs[1].state == HIKARU_OUTPUT_DISABLED);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "outputs", reply, sizeof(reply));
    assert(strstr(reply, "enabled=0") != NULL);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "output-enable 1", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "OK output-enable id=1") != NULL);
    assert(state.outputs[1].state == HIKARU_OUTPUT_ACTIVE);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "output-disable", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "ERR unknown-output") != NULL);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "output-disable 99", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "ERR output-rejected") != NULL);
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action move-output-next", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "OK action=move-output-next") != NULL);
    assert(state.focus.output_id == 1);

    struct hikaru_change_set changes;
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKING, &changes));
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKED, &changes));
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action layout-cycle", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "ERR action-rejected") != NULL);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "output-disable 1", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "ERR action-rejected") != NULL);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "output-power off", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "OK output-power off") != NULL);
    assert(state.outputs[0].state == HIKARU_OUTPUT_ACTIVE && !state.outputs[0].powered);
    assert(state.outputs[1].state == HIKARU_OUTPUT_ACTIVE && !state.outputs[1].powered);
    assert(state.lock == HIKARU_LOCK_LOCKED && !state.security.session_contents_exposed);
    struct hikaru_box geometry;
    assert(hikaru_state_output_geometry(&state, state.outputs[0].id, &geometry));
    assert(hikaru_state_is_valid(&state));
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "outputs", reply, sizeof(reply));
    assert(strstr(reply, "powered=0") != NULL);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "output-power on", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "OK output-power on") != NULL);
    assert(state.outputs[0].state == HIKARU_OUTPUT_ACTIVE && state.outputs[0].powered);
    assert(state.outputs[1].powered);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "action exec", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "ERR unknown-action") != NULL);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "redacted output-power off", reply, sizeof(reply));
    assert(strcmp(reply, "ERR redacted-inspection-only\n") == 0);
    assert(state.outputs[0].state == HIKARU_OUTPUT_ACTIVE && state.outputs[0].powered);
    struct hikaru_output_config pending = {
        .width = state.outputs[1].width + 8, .height = state.outputs[1].height,
        .refresh_mhz = state.outputs[1].refresh_mhz, .scale = state.outputs[1].scale,
        .transform = state.outputs[1].transform, .enabled = true
    };
    assert(hikaru_state_prepare_output(&state, state.outputs[1].id, &pending, &changes));
    assert(state.outputs[1].state == HIKARU_OUTPUT_RECONFIGURING);
    result = hikaru_ipc_handle_command(&state, NULL, NULL, "output-power off", reply, sizeof(reply));
    assert(result > 0 && strstr(reply, "ERR output-rejected") != NULL);
    assert(state.outputs[0].powered);
    assert(hikaru_state_finish_output(&state, &changes, false));
    assert(state.outputs[1].state == HIKARU_OUTPUT_ACTIVE);
}

static void check_complete(const char *reply, int length, const char *row, int count) {
    assert(length > 3 && length < HIKARU_IPC_REPLY_CAPACITY);
    assert((size_t)length == strlen(reply));
    assert(strcmp(reply + length - 3, "OK\n") == 0);
    int rows = 0;
    for (const char *cursor = reply; (cursor = strstr(cursor, row)) != NULL; ++cursor) {
        rows += 1;
    }
    assert(rows == count);
    for (int index = 0; index < length; ++index) {
        const unsigned char ch = (unsigned char)reply[index];
        assert(ch == '\n' || (ch >= ' ' && ch < 0x7f));
    }
}

static void test_complete_safe_diagnostics(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "display", 800, 600));
    while (state.view_count < HIKARU_MAX_VIEWS) {
        assert(hikaru_state_add_view(&state, "private-document", 0, 0));
        struct hikaru_view *view = &state.views[state.view_count - 1];
        memset(view->title, '\033', sizeof(view->title) - 1);
        memset(view->app_id, '%', sizeof(view->app_id) - 1);
    }
    /* Only the locker may fill the last places. */
    const int client = hikaru_state_connect_locker(&state);
    while (state.surface_count < HIKARU_MAX_SURFACES) {
        assert(hikaru_state_create_surface(&state, client) >= 0);
    }
    const hikaru_state before = state;
    char *reply = malloc(HIKARU_IPC_REPLY_CAPACITY);
    assert(reply != NULL);
    int size = hikaru_ipc_handle_command(&state, NULL, NULL, "views", reply, HIKARU_IPC_REPLY_CAPACITY);
    check_complete(reply, size, "view id=", HIKARU_MAX_VIEWS);
    assert(size > 8192 && strstr(reply, "title=%1B%1B") != NULL && strstr(reply, "app=%25%25") != NULL);
    size = hikaru_ipc_handle_command(&state, NULL, NULL, "surfaces", reply, HIKARU_IPC_REPLY_CAPACITY);
    check_complete(reply, size, "surface id=", HIKARU_MAX_SURFACES);
    assert(size > 8192);
    size = hikaru_ipc_handle_command(&state, NULL, NULL, "redacted views", reply, HIKARU_IPC_REPLY_CAPACITY);
    check_complete(reply, size, "view id=", HIKARU_MAX_VIEWS);
    assert(strstr(reply, "title=[redacted] app=[redacted]") != NULL);
    assert(strstr(reply, "%1B") == NULL && strstr(reply, "%25") == NULL);
    const char *mutations[] = {"redacted action stop", "redacted reload", "redacted lock"};
    for (size_t index = 0; index < sizeof(mutations) / sizeof(mutations[0]); ++index) {
        size = hikaru_ipc_handle_command(&state, NULL, NULL, mutations[index], reply, HIKARU_IPC_REPLY_CAPACITY);
        assert(size == (int)strlen("ERR redacted-inspection-only\n"));
        assert(strcmp(reply, "ERR redacted-inspection-only\n") == 0);
    }
    assert(memcmp(&state, &before, sizeof(state)) == 0);
    strcpy(state.views[0].title, "private\nOK\n\033[2J a=b%\\\xC5\x82");
    size = hikaru_ipc_handle_command(&state, NULL, NULL, "views", reply, HIKARU_IPC_REPLY_CAPACITY);
    check_complete(reply, size, "view id=", HIKARU_MAX_VIEWS);
    assert(strstr(reply, "title=private%0AOK%0A%1B[2J%20a%3Db%25%5C%C5%82") != NULL);
    strcpy(state.outputs[0].name, "private\nname");
    strcpy(state.workspaces[0].name, "private\nname");
    strcpy(state.sheets[0].name, "private\nname");
    assert(hikaru_state_set_mark(&state, "private\nname", state.views[0].id));
    const char *commands[] = {"outputs", "workspaces", "sheets", "marks"};
    for (size_t index = 0; index < sizeof(commands) / sizeof(commands[0]); ++index) {
        assert(hikaru_ipc_handle_command(&state, NULL, NULL, commands[index], reply, HIKARU_IPC_REPLY_CAPACITY) > 0);
        assert(strstr(reply, "name=private%0Aname") != NULL);
        char redacted[64];
        snprintf(redacted, sizeof(redacted), "redacted %s", commands[index]);
        assert(hikaru_ipc_handle_command(&state, NULL, NULL, redacted, reply, HIKARU_IPC_REPLY_CAPACITY) > 0);
        assert(strstr(reply, "private") == NULL && strstr(reply, "name=[redacted]") != NULL);
    }
    free(reply);
}

int main(void) {
    test_ipc_commands();
    test_complete_safe_diagnostics();
    return 0;
}
