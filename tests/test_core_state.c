#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hikaru_core.h"

static void test_output_identity(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_workspace(&state, "external"));
    assert(hikaru_state_add_sheet(&state, 1, "external"));
    assert(hikaru_state_add_output(&state, "eDP-1", 1920, 1080));
    assert(hikaru_state_add_output(&state, "DP-1", 2560, 1440));
    const int surviving_id = state.outputs[1].id;
    assert(hikaru_state_reassign_output_workspace(&state, 1, 1));
    assert(hikaru_state_set_focus(&state, 1, 1, -1));
    assert(hikaru_state_destroy_output(&state, 0));
    assert(state.outputs[0].id == surviving_id);
    assert(state.outputs[0].workspace_index == 1);
    assert(hikaru_state_add_output(&state, "eDP-1", 1920, 1080));
    assert(state.outputs[1].id > surviving_id);
    assert(hikaru_state_is_valid(&state));
    assert(hikaru_state_output_index_from_id(&state, surviving_id) == 0);
    assert(hikaru_state_output_index_from_id(&state, 0) == -1);
    state.next_output_id = INT_MAX;
    hikaru_state snapshot = state;
    assert(!hikaru_state_add_output(&state, "exhausted", 800, 600));
    assert(memcmp(&snapshot, &state, sizeof(state)) == 0);
}

static void test_output_transactions(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_workspace(&state, "research"));
    assert(hikaru_state_add_sheet(&state, 1, "notes"));
    assert(hikaru_state_add_view(&state, "Terminal", 1, 1));
    assert(hikaru_state_set_focus(&state, 1, 1, 0));
    assert(hikaru_state_detect_output(&state, "eDP-1"));
    const int output_id = state.outputs[0].id;
    assert(state.outputs[0].state == HIKARU_OUTPUT_DETECTED);
    assert(hikaru_state_is_valid(&state));
    struct hikaru_change_set changes;
    struct hikaru_output_config config = {
        .width = 1920, .height = 1080, .refresh_mhz = 60000, .scale = 1.0f, .enabled = true
    };
    assert(!hikaru_state_prepare_output(&state, output_id, &config, &changes));
    assert(hikaru_state_create_output(&state, output_id));
    assert(!hikaru_state_create_output(&state, output_id));
    assert(hikaru_state_prepare_output(&state, output_id, &config, &changes));
    assert(state.outputs[0].state == HIKARU_OUTPUT_CONFIGURED);
    assert(state.outputs[0].width == 0);
    assert(hikaru_state_is_valid(&state));
    const struct hikaru_change_set stale = changes;
    assert(hikaru_state_finish_output(&state, &changes, false));
    assert(state.outputs[0].state == HIKARU_OUTPUT_CREATED);
    assert(hikaru_state_prepare_output(&state, output_id, &config, &changes));
    assert(!hikaru_state_finish_output(&state, &stale, true));
    assert(hikaru_state_finish_output(&state, &changes, true));
    assert(state.outputs[0].state == HIKARU_OUTPUT_ACTIVE);
    assert(!hikaru_state_finish_output(&state, &changes, true));
    struct hikaru_box geometry;
    assert(hikaru_state_output_geometry(&state, output_id, &geometry));
    assert(geometry.x == 0 && geometry.width == 1920 && geometry.height == 1080);
    assert(hikaru_state_prepare_output(&state, output_id, &config, &changes));
    assert(changes.flags == 0);
    config.scale = 1.5f;
    config.transform = HIKARU_TRANSFORM_90;
    assert(hikaru_state_prepare_output(&state, output_id, &config, &changes));
    assert(state.outputs[0].state == HIKARU_OUTPUT_RECONFIGURING);
    assert(hikaru_state_output_geometry(&state, output_id, &geometry));
    assert(geometry.width == 1920);
    assert(hikaru_state_finish_output(&state, &changes, true));
    assert(hikaru_state_output_geometry(&state, output_id, &geometry));
    assert(geometry.width == 720 && geometry.height == 1280);
    assert(hikaru_state_add_output(&state, "DP-1", 2560, 1440));
    const int external_id = state.outputs[1].id;
    assert(hikaru_state_output_geometry(&state, external_id, &geometry));
    assert(geometry.x == 720 && geometry.width == 2560);
    config.width = 3840;
    assert(hikaru_state_prepare_output(&state, output_id, &config, &changes));
    assert(hikaru_state_finish_output(&state, &changes, false));
    assert(state.outputs[0].width == 1920 && state.outputs[0].scale == 1.5f);
    config.scale = NAN;
    const hikaru_state snapshot = state;
    assert(!hikaru_state_prepare_output(&state, output_id, &config, &changes));
    assert(memcmp(&state, &snapshot, sizeof(state)) == 0);
    assert(hikaru_state_disable_output(&state, 0));
    assert(!hikaru_state_output_geometry(&state, output_id, &geometry));
    assert(hikaru_state_output_geometry(&state, external_id, &geometry));
    assert(geometry.x == 0);
    assert(hikaru_state_set_focus(&state, 1, 1, 0));
    assert(hikaru_state_destroy_output(&state, 1));
    assert(state.focus.workspace_index == 1 && state.focus.sheet_index == 1);
    assert(state.focus.view_index == -1 && !state.views[0].focused);
    assert(hikaru_state_destroy_output(&state, 0));
    assert(!hikaru_state_finish_output(&state, &changes, true));
    assert(hikaru_state_is_valid(&state));
}

static void test_output_focus_repair(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_workspace(&state, "research"));
    assert(hikaru_state_add_sheet(&state, 1, "notes"));
    assert(hikaru_state_add_view(&state, "Terminal", 0, 0));
    assert(hikaru_state_add_view(&state, "Browser", 1, 1));
    assert(hikaru_state_add_output(&state, "eDP-1", 1920, 1080));
    assert(hikaru_state_add_output(&state, "DP-1", 2560, 1440));
    assert(hikaru_state_reassign_output_workspace(&state, 1, 1));
    assert(hikaru_state_set_focus(&state, 1, 1, 1));
    assert(hikaru_state_set_mark(&state, "browser", state.views[1].id));
    assert(hikaru_state_destroy_output(&state, 1));
    assert(state.outputs[0].workspace_index == 1);
    assert(state.focus.workspace_index == 1 && state.focus.sheet_index == 1);
    assert(state.focus.output_id == state.outputs[0].id);
    assert(state.focus.view_index == 1 && state.views[1].focused && !state.views[0].focused);
    assert(state.workspace_count == 2 && state.view_count == 2 && state.mark_count == 1);
    hikaru_state snapshot = state;
    assert(!hikaru_state_set_focus(&state, 0, 1, 0));
    assert(!hikaru_state_add_view(&state, "Invalid ownership", 0, 1));
    assert(memcmp(&snapshot, &state, sizeof(state)) == 0);
    assert(hikaru_state_disable_output(&state, 0));
    assert(state.focus.output_id == -1);
    assert(state.focus.view_index == -1 && !state.views[1].focused);
    assert(state.focus.workspace_index == 1 && state.focus.sheet_index == 1);
    assert(hikaru_state_configure_output(&state, 0, 1920, 1080));
    assert(state.focus.view_index == 1);
    assert(hikaru_state_is_valid(&state));
}

static void test_client_ownership(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "headless", 800, 600));
    const int first_client = hikaru_state_connect_client(&state);
    const int second_client = hikaru_state_connect_client(&state);
    assert(state.clients[0].phase == HIKARU_CLIENT_CONNECTING);
    assert(state.clients[1].phase == HIKARU_CLIENT_CONNECTING);
    const int root = hikaru_state_create_surface(&state, first_client);
    assert(state.clients[0].phase == HIKARU_CLIENT_SURFACES_CREATED);
    const int dialog = hikaru_state_create_surface(&state, first_client);
    const int popup = hikaru_state_create_surface(&state, first_client);
    const int subsurface = hikaru_state_create_surface(&state, first_client);
    const int foreign = hikaru_state_create_surface(&state, second_client);
    assert(first_client >= 0 && second_client > first_client && root >= 0 && foreign > root);
    assert(hikaru_state_surface_role(&state, root, HIKARU_SURFACE_TOPLEVEL, -1));
    assert(hikaru_state_surface_role(&state, dialog, HIKARU_SURFACE_TOPLEVEL, -1));
    assert(hikaru_state_surface_role(&state, foreign, HIKARU_SURFACE_TOPLEVEL, -1));
    assert(hikaru_state_surface_role(&state, popup, HIKARU_SURFACE_POPUP, root));
    assert(hikaru_state_surface_role(&state, subsurface, HIKARU_SURFACE_SUBSURFACE, popup));
    assert(!hikaru_state_surface_role(&state, root, HIKARU_SURFACE_TOPLEVEL, foreign));
    assert(!hikaru_state_surface_role(&state, popup, HIKARU_SURFACE_POPUP, foreign));
    assert(!hikaru_state_surface_role(&state, popup, HIKARU_SURFACE_POPUP, subsurface));
    struct hikaru_change_set changes;
    const int root_view = hikaru_state_manage_view(&state, root, &changes);
    const int dialog_view = hikaru_state_manage_view(&state, dialog, &changes);
    const int foreign_view = hikaru_state_manage_view(&state, foreign, &changes);
    assert(root_view >= 0 && dialog_view > root_view && foreign_view > dialog_view);
    assert(!state.views[0].mapped);
    assert(hikaru_state_manage_view(&state, root, &changes) == -1);
    assert(hikaru_state_parent_view(&state, dialog_view, root_view));
    assert(!hikaru_state_parent_view(&state, root_view, dialog_view));
    assert(!hikaru_state_parent_view(&state, dialog_view, foreign_view));
    struct hikaru_surface_tree tree;
    assert(hikaru_state_surface_tree(&state, subsurface, &tree));
    assert(tree.root_id == root && tree.view_id == root_view && tree.client_id == first_client);
    assert(hikaru_state_surface_map(&state, root, true, &changes));
    assert(state.clients[0].phase == HIKARU_CLIENT_MAPPED || state.clients[0].phase == HIKARU_CLIENT_ACTIVE);
    assert(hikaru_state_request_selection(&state, HIKARU_SELECTION_CLIPBOARD, first_client, true, &changes));
    assert(hikaru_state_selection_owner(&state, HIKARU_SELECTION_CLIPBOARD, NULL) == first_client);
    assert(hikaru_state_request_selection(&state, HIKARU_SELECTION_PRIMARY, first_client, true, &changes));
    assert(hikaru_state_selection_owner(&state, HIKARU_SELECTION_PRIMARY, NULL) == first_client);
    assert(!hikaru_state_request_selection(&state, HIKARU_SELECTION_CLIPBOARD, second_client, true, &changes));
    assert(!hikaru_state_request_selection(&state, HIKARU_SELECTION_PRIMARY, second_client, true, &changes));
    assert(hikaru_state_surface_map(&state, dialog, true, &changes));
    assert(state.focus.view_index == 1);
    assert(hikaru_state_set_mark(&state, "dialog", dialog_view));
    assert(hikaru_state_surface_map(&state, dialog, false, &changes));
    assert(state.focus.view_index == 0 && state.mark_count == 1);
    struct hikaru_view_presentation presentation;
    assert(hikaru_state_view_presentation(&state, dialog_view, &presentation));
    assert(!presentation.visible && !presentation.activated);
    assert(hikaru_state_view_size(&state, root_view, 500, 400, &changes));
    assert(hikaru_state_view_presentation(&state, root_view, &presentation));
    assert(presentation.visible && presentation.activated);
    assert(state.views[0].width == 500 && state.views[0].height == 400);
    assert(presentation.geometry.width == 800 && presentation.geometry.height == 600);
    assert(presentation.geometry.x == 0 && presentation.geometry.y == 0);
    assert(!hikaru_state_view_size(&state, root_view, INT_MAX, 400, &changes));
    assert(hikaru_state_is_valid(&state));
    assert(hikaru_state_surface_map(&state, dialog, true, &changes));
    assert(state.views[1].id == dialog_view && state.focus.view_index == 1);
    assert(hikaru_state_surface_map(&state, foreign, true, &changes));
    assert(state.focus.view_index == 1);
    assert(!hikaru_state_request_selection(&state, HIKARU_SELECTION_CLIPBOARD, second_client, true, &changes));
    assert(hikaru_state_set_focus(&state, state.views[2].workspace_index, state.views[2].sheet_index, 2));
    assert(!hikaru_state_request_selection(&state, HIKARU_SELECTION_CLIPBOARD, first_client, false, &changes));
    assert(hikaru_state_disconnect_client(&state, first_client, &changes));
    assert(hikaru_state_selection_owner(&state, HIKARU_SELECTION_CLIPBOARD, NULL) == HIKARU_SELECTION_NONE);
    assert(hikaru_state_selection_owner(&state, HIKARU_SELECTION_PRIMARY, NULL) == HIKARU_SELECTION_NONE);
    assert(state.client_count == 1 && state.surface_count == 1 && state.view_count == 1);
    assert(state.views[0].id == foreign_view && state.focus.view_index == 0 && state.mark_count == 0);
    assert(hikaru_state_is_valid(&state));
    assert(!hikaru_state_surface_map(&state, root, true, &changes));
    assert(hikaru_state_create_surface(&state, first_client) == -1);
    assert(hikaru_state_disconnect_client(&state, second_client, &changes));
    assert(state.surface_count == 0 && state.view_count == 0 && state.focus.view_index == -1);
    assert(hikaru_state_is_valid(&state));
}

static void test_selection_bridge(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "headless", 800, 600));
    const int first_client = hikaru_state_connect_client(&state);
    const int second_client = hikaru_state_connect_client(&state);
    const int root = hikaru_state_create_surface(&state, first_client);
    assert(hikaru_state_surface_role(&state, root, HIKARU_SURFACE_TOPLEVEL, -1));
    struct hikaru_change_set changes;
    assert(hikaru_state_manage_view(&state, root, &changes) >= 0);
    assert(hikaru_state_surface_map(&state, root, true, &changes));
    const enum hikaru_selection clipboard = HIKARU_SELECTION_CLIPBOARD, primary = HIKARU_SELECTION_PRIMARY;
    assert(hikaru_state_request_selection(&state, clipboard, first_client, true, &changes));
    assert(!hikaru_state_request_selection(&state, clipboard, second_client, true, &changes));
    assert(!hikaru_state_request_selection(&state, primary, second_client, true, &changes));
    /* An X11 program that quits takes back its own copy, not a newer one. */
    assert(!hikaru_state_bridge_selection(&state, clipboard, second_client, false, &changes));
    assert(hikaru_state_selection_owner(&state, clipboard, NULL) == first_client);
    assert(hikaru_state_bridge_selection(&state, clipboard, second_client, true, &changes));
    assert(hikaru_state_selection_owner(&state, clipboard, NULL) == second_client);
    assert(hikaru_state_bridge_selection(&state, primary, second_client, true, &changes));
    assert(hikaru_state_selection_owner(&state, primary, NULL) == second_client);
    assert(!hikaru_state_bridge_selection(&state, clipboard, 9999, true, &changes));
    struct hikaru_action action = { .type = HIKARU_ACTION_LOCK };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.lock == HIKARU_LOCK_LOCKING);
    assert(!hikaru_state_bridge_selection(&state, clipboard, second_client, true, &changes));
    assert(!hikaru_state_bridge_selection(&state, primary, second_client, false, &changes));
    assert(!hikaru_state_request_selection(&state, clipboard, first_client, true, &changes));
    action.type = HIKARU_ACTION_LOCK_READY;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.lock == HIKARU_LOCK_LOCKED);
    assert(!hikaru_state_bridge_selection(&state, clipboard, second_client, false, &changes));
    action.type = HIKARU_ACTION_UNLOCK;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.lock == HIKARU_LOCK_NORMAL);
    assert(hikaru_state_bridge_selection(&state, clipboard, second_client, false, &changes));
    assert(hikaru_state_selection_owner(&state, clipboard, NULL) == HIKARU_SELECTION_NONE);
    assert(hikaru_state_bridge_selection(&state, primary, second_client, false, &changes));
    assert(hikaru_state_selection_owner(&state, primary, NULL) == HIKARU_SELECTION_NONE);
    assert(hikaru_state_is_valid(&state));
}

/* A client from there, NULL: from here, and the window it opens. */
struct test_place {
    int client;
    int view;
};

static struct test_place place_in(hikaru_state *state, const char *jail) {
    struct hikaru_change_set changes;
    struct test_place place;
    place.client = jail == NULL ? hikaru_state_connect_client(state) : hikaru_state_connect_jailed(state, jail);
    const int surface = hikaru_state_create_surface(state, place.client);
    assert(surface >= 0 && hikaru_state_surface_role(state, surface, HIKARU_SURFACE_TOPLEVEL, -1));
    place.view = hikaru_state_manage_view(state, surface, &changes);
    assert(place.view >= 0 && hikaru_state_surface_map(state, surface, true, &changes));
    return place;
}

static void focus_place(hikaru_state *state, struct test_place place) {
    struct hikaru_change_set changes;
    const struct hikaru_action focus = { .type = HIKARU_ACTION_FOCUS_VIEW, .target_id = place.view };
    assert(hikaru_state_apply_action(state, &focus, &changes));
}

/* This system and each jail have a clipboard and a primary selection. */
static void test_clipboards(void) {
    hikaru_state state;
    struct hikaru_change_set changes;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    const struct test_place here = place_in(&state, NULL), one = place_in(&state, "a"), two = place_in(&state, "a"),
        other = place_in(&state, "b");
    for (int number = 0; number < HIKARU_SELECTION_COUNT; ++number) {
        const enum hikaru_selection selection = (enum hikaru_selection)number;
        focus_place(&state, here);
        assert(hikaru_state_focus_jail(&state) == NULL);
        assert(hikaru_state_request_selection(&state, selection, here.client, true, &changes));
        assert(changes.flags == HIKARU_CHANGE_SELECTION);
        assert(!hikaru_state_request_selection(&state, selection, one.client, true, &changes));
        focus_place(&state, one);
        assert(strcmp(hikaru_state_focus_jail(&state), "a") == 0);
        assert(hikaru_state_selection_owner(&state, selection, "a") == HIKARU_SELECTION_NONE);
        assert(hikaru_state_request_selection(&state, selection, one.client, true, &changes));
        focus_place(&state, two);
        assert(hikaru_state_request_selection(&state, selection, two.client, true, &changes));
        assert(hikaru_state_selection_owner(&state, selection, NULL) == here.client);
        assert(hikaru_state_selection_owner(&state, selection, "a") == two.client);
        assert(hikaru_state_selection_owner(&state, selection, "b") == HIKARU_SELECTION_NONE);
        assert(hikaru_state_selection_owner(&state, selection, "nowhere") == HIKARU_SELECTION_NONE);
        /* X11 programs are part of this system, whatever has the focus. */
        assert(hikaru_state_bridge_selection(&state, selection, here.client, false, &changes));
        assert(hikaru_state_selection_owner(&state, selection, NULL) == HIKARU_SELECTION_NONE);
        assert(hikaru_state_selection_owner(&state, selection, "a") == two.client);
        assert(hikaru_state_is_valid(&state));
        focus_place(&state, one);
        assert(hikaru_state_request_selection(&state, selection, one.client, false, &changes));
        assert(hikaru_state_selection_owner(&state, selection, "a") == HIKARU_SELECTION_NONE);
    }
    assert(state.clipboard_count == 0);

    /* The two do not mix. */
    assert(hikaru_state_request_selection(&state, HIKARU_SELECTION_PRIMARY, one.client, true, &changes));
    assert(hikaru_state_selection_owner(&state, HIKARU_SELECTION_CLIPBOARD, "a") == HIKARU_SELECTION_NONE);
    focus_place(&state, other);
    assert(hikaru_state_request_selection(&state, HIKARU_SELECTION_CLIPBOARD, other.client, true, &changes));
    assert(state.clipboard_count == 2 && hikaru_state_is_valid(&state));
    hikaru_state_clear_selection(&state, HIKARU_SELECTION_PRIMARY, "b");
    hikaru_state_clear_selection(&state, HIKARU_SELECTION_PRIMARY, NULL);
    assert(hikaru_state_selection_owner(&state, HIKARU_SELECTION_PRIMARY, "a") == one.client);
    assert(hikaru_state_selection_owner(&state, HIKARU_SELECTION_CLIPBOARD, "b") == other.client);
    hikaru_state_clear_selection(&state, HIKARU_SELECTION_PRIMARY, "a");
    assert(state.clipboard_count == 1);

    /* A text that Hikaru keeps for a place does not go with one client, and
     * goes with the last. A place without clients has nothing. */
    assert(hikaru_state_keep_selection(&state, HIKARU_SELECTION_CLIPBOARD, "a"));
    assert(hikaru_state_keep_selection(&state, HIKARU_SELECTION_PRIMARY, NULL));
    assert(!hikaru_state_keep_selection(&state, HIKARU_SELECTION_CLIPBOARD, "nowhere"));
    assert(hikaru_state_disconnect_client(&state, one.client, &changes));
    assert(hikaru_state_selection_owner(&state, HIKARU_SELECTION_CLIPBOARD, "a") == HIKARU_SELECTION_KEPT);
    assert(hikaru_state_is_valid(&state));
    assert(hikaru_state_disconnect_client(&state, two.client, &changes));
    assert(hikaru_state_selection_owner(&state, HIKARU_SELECTION_CLIPBOARD, "a") == HIKARU_SELECTION_NONE);
    assert(hikaru_state_selection_owner(&state, HIKARU_SELECTION_PRIMARY, NULL) == HIKARU_SELECTION_KEPT);
    assert(hikaru_state_selection_owner(&state, HIKARU_SELECTION_CLIPBOARD, "b") == other.client);
    assert(!hikaru_state_keep_selection(&state, HIKARU_SELECTION_CLIPBOARD, "a"));
    assert(hikaru_state_is_valid(&state));

    /* What cannot be: a copy of another place, of nobody, or two clipboards
     * for one place. */
    const hikaru_state good = state;
    for (int index = 0; index < state.clipboard_count; ++index) {
        state = good;
        state.clipboards[index].owner[HIKARU_SELECTION_PRIMARY] =
            state.clipboards[index].jail[0] == '\0' ? other.client : here.client;
        assert(!hikaru_state_is_valid(&state));
        state.clipboards[index].owner[HIKARU_SELECTION_PRIMARY] = 9999;
        assert(!hikaru_state_is_valid(&state));
        state.clipboards[index].owner[HIKARU_SELECTION_PRIMARY] = HIKARU_SELECTION_NONE;
        state.clipboards[index].owner[HIKARU_SELECTION_CLIPBOARD] = HIKARU_SELECTION_NONE;
        assert(!hikaru_state_is_valid(&state));
    }
    state = good;
    state.clipboards[state.clipboard_count++] = state.clipboards[0];
    assert(!hikaru_state_is_valid(&state));
    state = good;
    snprintf(state.clipboards[0].jail, sizeof(state.clipboards[0].jail), "nowhere");
    assert(!hikaru_state_is_valid(&state));
    state = good;
    state.clipboard_count = HIKARU_MAX_CLIENTS + 1;
    assert(!hikaru_state_is_valid(&state));
}

/* wl-copy and wl-paste open a window of one pixel, for a moment: without the
 * keyboard they could not use the clipboard, and would wait for it forever. */
static struct test_place clipboard_tool(hikaru_state *state, const char *jail, const char *app_id) {
    struct hikaru_change_set changes;
    struct test_place tool;
    tool.client = jail == NULL ? hikaru_state_connect_client(state) : hikaru_state_connect_jailed(state, jail);
    const int surface = hikaru_state_create_surface(state, tool.client);
    assert(surface >= 0 && hikaru_state_surface_role(state, surface, HIKARU_SURFACE_TOPLEVEL, -1));
    tool.view = hikaru_state_manage_view(state, surface, &changes);
    assert(tool.view >= 0 && hikaru_state_view_app_id(state, tool.view, app_id, &changes));
    assert(hikaru_state_surface_map(state, surface, true, &changes));
    return tool;
}

static bool has_focus(const hikaru_state *state, struct test_place place) {
    return state->focus.view_index >= 0 && state->views[state->focus.view_index].id == place.view;
}

static void test_clipboard_tools(void) {
    static const char name[] = "io.github.bugaevc.wl-clipboard";
    hikaru_state state;
    struct hikaru_change_set changes;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    const struct test_place here = place_in(&state, NULL), one = place_in(&state, "a"), other = place_in(&state, "b");
    static const struct { const char *jail; bool here, one, other; } expected[] = {
        { NULL, true, true, true }, { "a", false, true, false }, { "b", false, false, true }
    };
    for (int number = 0; number < 3; ++number) {
        const struct test_place places[] = { here, one, other };
        const bool takes[] = { expected[number].here, expected[number].one, expected[number].other };
        for (int from = 0; from < 3; ++from) {
            struct hikaru_view_presentation before, during, after;
            focus_place(&state, places[from]);
            assert(hikaru_state_view_presentation(&state, places[from].view, &before) && before.visible);
            const struct test_place tool = clipboard_tool(&state, expected[number].jail, name);
            assert(has_focus(&state, tool) == takes[from]);
            /* No other window moves for it, */
            assert(hikaru_state_view_presentation(&state, places[from].view, &during) && during.visible);
            assert(memcmp(&before.geometry, &during.geometry, sizeof(before.geometry)) == 0);
            assert(hikaru_state_disconnect_client(&state, tool.client, &changes));
            /* and the keyboard goes back. */
            assert(has_focus(&state, places[from]) && hikaru_state_is_valid(&state));
            assert(hikaru_state_view_presentation(&state, places[from].view, &after));
            assert(after.activated && memcmp(&before.geometry, &after.geometry, sizeof(before.geometry)) == 0);
        }
    }
    /* Nor does it end a fullscreen. */
    focus_place(&state, here);
    const struct hikaru_action fullscreen = { .type = HIKARU_ACTION_FULLSCREEN };
    assert(hikaru_state_apply_action(&state, &fullscreen, &changes));
    const struct test_place tool = clipboard_tool(&state, NULL, name);
    struct hikaru_view_presentation shown;
    assert(has_focus(&state, tool) && hikaru_state_view_presentation(&state, here.view, &shown));
    assert(shown.visible && shown.geometry.width == 800 && shown.geometry.height == 600);
    assert(hikaru_state_disconnect_client(&state, tool.client, &changes) && has_focus(&state, here));
    assert(hikaru_state_view_presentation(&state, here.view, &shown) && shown.geometry.height == 600);
    assert(state.views[state.focus.view_index].arrangement == HIKARU_ARRANGE_FULLSCREEN);
    assert(hikaru_state_apply_action(&state, &fullscreen, &changes));
    /* Other windows wait until they are asked for. */
    const struct test_place stranger = clipboard_tool(&state, NULL, "org.example.wl-clipboard");
    assert(!has_focus(&state, stranger) && hikaru_state_disconnect_client(&state, stranger.client, &changes));

    /* A slow command may end when the user is elsewhere, or away. Then its
     * tool has the keyboard as soon as it may, where the user is by then. */
    const struct hikaru_action second_sheet = { .type = HIKARU_ACTION_SHEET, .target_id = 1 };
    assert(hikaru_state_ensure_sheets(&state, 0, 2) && hikaru_state_apply_action(&state, &second_sheet, &changes));
    const struct test_place elsewhere = place_in(&state, NULL);
    focus_place(&state, elsewhere);
    const struct test_place late[2] = { clipboard_tool(&state, "a", name), clipboard_tool(&state, "a", name) };
    assert(has_focus(&state, elsewhere) && state.focus.sheet_index == 1);
    focus_place(&state, other);
    assert(has_focus(&state, other));
    focus_place(&state, one);
    assert(has_focus(&state, late[0]) && state.focus.sheet_index == 0 && hikaru_state_is_valid(&state));
    assert(hikaru_state_disconnect_client(&state, late[0].client, &changes));
    assert(has_focus(&state, late[1]) && state.focus.sheet_index == 0);
    /* Once. One that does not close cannot keep the user out of other windows. */
    focus_place(&state, one);
    assert(has_focus(&state, one));
    focus_place(&state, here);
    focus_place(&state, one);
    assert(has_focus(&state, one) && hikaru_state_disconnect_client(&state, late[1].client, &changes));

    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKING, &changes));
    const struct test_place asleep = clipboard_tool(&state, "a", name);
    assert(!has_focus(&state, asleep) && hikaru_state_is_valid(&state));
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_NORMAL, &changes));
    assert(has_focus(&state, asleep) && hikaru_state_disconnect_client(&state, asleep.client, &changes));
    assert(has_focus(&state, one));

    /* The window before is still the window before. */
    const struct hikaru_action back = { .type = HIKARU_ACTION_FOCUS_BACK };
    focus_place(&state, here);
    focus_place(&state, one);
    const struct test_place quick = clipboard_tool(&state, "a", name);
    assert(has_focus(&state, quick) && hikaru_state_disconnect_client(&state, quick.client, &changes));
    assert(has_focus(&state, one) && hikaru_state_apply_action(&state, &back, &changes) && has_focus(&state, here));
    const struct test_place slow = clipboard_tool(&state, NULL, name);
    assert(has_focus(&state, slow));
    focus_place(&state, other);
    assert(hikaru_state_apply_action(&state, &back, &changes) && has_focus(&state, here));
    assert(hikaru_state_disconnect_client(&state, slow.client, &changes) && hikaru_state_is_valid(&state));
    /* A mouse on the move does not take the keyboard from it. */
    state.focus_follows_mouse = true;
    const struct hikaru_action hover = { .type = HIKARU_ACTION_POINTER_FOCUS, .target_id = other.view };
    const struct test_place moving = clipboard_tool(&state, NULL, name);
    assert(!hikaru_state_apply_action(&state, &hover, &changes) && has_focus(&state, moving));
    assert(hikaru_state_disconnect_client(&state, moving.client, &changes) && has_focus(&state, here));
    assert(hikaru_state_apply_action(&state, &hover, &changes) && has_focus(&state, other));
    state.focus_follows_mouse = false;
    focus_place(&state, here);
    /* Two at once take turns. */
    const struct test_place first = clipboard_tool(&state, NULL, name), second = clipboard_tool(&state, NULL, name);
    assert(has_focus(&state, first) && hikaru_state_disconnect_client(&state, first.client, &changes));
    assert(has_focus(&state, second) && hikaru_state_disconnect_client(&state, second.client, &changes));
    assert(has_focus(&state, here));
    /* The window that lent the keyboard may close first. */
    focus_place(&state, other);
    const struct test_place last = clipboard_tool(&state, NULL, name);
    assert(has_focus(&state, last) && hikaru_state_disconnect_client(&state, other.client, &changes));
    assert(has_focus(&state, last) && hikaru_state_is_valid(&state));
    assert(hikaru_state_disconnect_client(&state, last.client, &changes));
    assert(has_focus(&state, here) && hikaru_state_is_valid(&state));
}

static bool carry(hikaru_state *state, enum hikaru_action_type type, struct test_place place, unsigned flags) {
    struct hikaru_change_set changes;
    const struct hikaru_action action = { .type = type, .target_id = place.client };
    if (!hikaru_state_apply_action(state, &action, &changes)) {
        return false;
    }
    assert(changes.flags == flags);
    return true;
}

static bool take(hikaru_state *state, struct test_place place) {
    return carry(state, HIKARU_ACTION_CLIPBOARD_TAKE, place, HIKARU_CHANGE_CARRY);
}

static bool give(hikaru_state *state, struct test_place place) {
    return carry(state, HIKARU_ACTION_CLIPBOARD_GIVE, place, HIKARU_CHANGE_CARRY | HIKARU_CHANGE_SELECTION);
}

static bool taken(hikaru_state *state, int length) {
    struct hikaru_change_set changes;
    return hikaru_state_carry_taken(state, length, &changes) && changes.flags == HIKARU_CHANGE_CARRY;
}

/* A key takes a text from the clipboard of one place, and a key gives it to
 * another. */
static void test_carry(void) {
    hikaru_state state;
    struct hikaru_change_set changes;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    const struct test_place here = place_in(&state, NULL), one = place_in(&state, "a"), other = place_in(&state, "b"),
        nobody = { .client = -1, .view = -1 };
    const enum hikaru_selection clipboard = HIKARU_SELECTION_CLIPBOARD, primary = HIKARU_SELECTION_PRIMARY;
    const struct hikaru_carry *carried = &state.carry;
    assert(carried->phase == HIKARU_CARRY_NONE);
    /* There is nothing to take, and what is only marked does not count. */
    focus_place(&state, here);
    assert(hikaru_state_request_selection(&state, primary, here.client, true, &changes));
    assert(!take(&state, here) && !give(&state, one) && !taken(&state, 5));
    assert(carried->phase == HIKARU_CARRY_NONE);

    assert(hikaru_state_request_selection(&state, clipboard, here.client, true, &changes));
    assert(!take(&state, nobody) && take(&state, here));
    assert(carried->phase == HIKARU_CARRY_TAKING && strcmp(carried->from, "") == 0);
    /* The program has not answered yet. */
    assert(!give(&state, one) && hikaru_state_is_valid(&state));
    assert(taken(&state, 11) && carried->phase == HIKARU_CARRY_TAKEN && carried->length == 11);
    assert(!taken(&state, 12) && carried->length == 11);
    /* It has nowhere to go but to another place. */
    assert(!give(&state, here) && !give(&state, nobody) && carried->phase == HIKARU_CARRY_TAKEN);
    assert(give(&state, one));
    assert(carried->phase == HIKARU_CARRY_GIVEN && strcmp(carried->to, "a") == 0);
    assert(hikaru_state_selection_owner(&state, clipboard, "a") == HIKARU_SELECTION_KEPT);
    assert(hikaru_state_selection_owner(&state, primary, "a") == HIKARU_SELECTION_NONE);
    assert(hikaru_state_selection_owner(&state, clipboard, NULL) == here.client);
    assert(hikaru_state_is_valid(&state));
    /* And only once. */
    assert(!give(&state, other) && !give(&state, one));
    /* From there it can go on, with a key at each end again. */
    unsigned number = carried->number;
    assert(take(&state, one) && carried->number != number && strcmp(carried->from, "a") == 0);
    assert(taken(&state, 11) && give(&state, other));
    assert(hikaru_state_selection_owner(&state, clipboard, "b") == HIKARU_SELECTION_KEPT);

    /* No answer, no text. */
    assert(take(&state, here) && taken(&state, 0) && carried->phase == HIKARU_CARRY_NONE);
    assert(!give(&state, one) && !taken(&state, 5));
    /* A take forgets the one before, also when there is nothing to take now. */
    assert(take(&state, here) && taken(&state, 5));
    number = carried->number;
    assert(take(&state, one) && carried->phase == HIKARU_CARRY_TAKING && carried->number != number);
    assert(!give(&state, other) && taken(&state, 5));
    hikaru_state_clear_selection(&state, clipboard, "b");
    assert(take(&state, other) && carried->phase == HIKARU_CARRY_NONE && !give(&state, here));
    assert(!take(&state, other));

    /* A locked session carries nothing, and does not find it again later. */
    for (int answered = 0; answered < 2; ++answered) {
        assert(take(&state, here) && (!answered || taken(&state, 5)));
        const hikaru_state before = state;
        assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKING, &changes));
        assert(carried->phase == HIKARU_CARRY_NONE && !taken(&state, 5) && !take(&state, here) && !give(&state, one));
        assert(hikaru_state_is_valid(&state));
        state.carry = before.carry;
        assert(!hikaru_state_is_valid(&state));
        state.carry = (struct hikaru_carry){0};
        assert(hikaru_state_set_lock(&state, HIKARU_LOCK_NORMAL, &changes));
        assert(!give(&state, one));
    }

    /* The place it is from may be gone by now. */
    focus_place(&state, one);
    assert(hikaru_state_request_selection(&state, clipboard, one.client, true, &changes));
    assert(take(&state, one) && taken(&state, 5) && hikaru_state_disconnect_client(&state, one.client, &changes));
    assert(give(&state, here) && strcmp(carried->from, "a") == 0 && strcmp(carried->to, "") == 0);
    assert(hikaru_state_selection_owner(&state, clipboard, NULL) == HIKARU_SELECTION_KEPT);
    assert(hikaru_state_is_valid(&state));
    state.carry.phase = HIKARU_CARRY_TAKEN;
    state.carry.length = 0;
    assert(!hikaru_state_is_valid(&state));
}

static void test_input_actions(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    struct hikaru_change_set changes;
    struct hikaru_action action = { .type = HIKARU_ACTION_FOCUS_NEXT };
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    assert(hikaru_state_add_output(&state, "headless", 800, 600));
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    assert(hikaru_state_add_view(&state, "first", 0, 0));
    assert(hikaru_state_add_view(&state, "second", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.focus.view_index == 1);
    action.type = HIKARU_ACTION_FOCUS_PREVIOUS;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.focus.view_index == 0);
    action.type = HIKARU_ACTION_CLOSE;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[0].close_requested && changes.view_id == state.views[0].id);
    assert(hikaru_state_apply_action(&state, &action, &changes) && changes.flags == 0);
    action = (struct hikaru_action){ .type = HIKARU_ACTION_POINTER_MOVE, .x = 1000, .y = -50 };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.input.pointer_x == 799 && state.input.pointer_y == 0);
    action.x = NAN;
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    assert(hikaru_state_input_devices(&state, 2, 1));
    assert(!hikaru_state_input_devices(&state, -1, 1));
    assert(hikaru_state_is_valid(&state));
}

static void test_layout_sheets_groups_lock(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_set_sheet_layout(&state, 0, HIKARU_LAYOUT_SPLIT));
    assert(hikaru_state_add_view(&state, "one", 0, 0));
    assert(hikaru_state_add_view(&state, "two", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    struct hikaru_view_presentation first, second;
    assert(hikaru_state_view_presentation(&state, state.views[0].id, &first));
    assert(hikaru_state_view_presentation(&state, state.views[1].id, &second));
    assert(first.visible && second.visible);
    assert(first.geometry.width == 400 && second.geometry.x == 400);
    struct hikaru_change_set changes;
    struct hikaru_action action = { .type = HIKARU_ACTION_LAYOUT_CYCLE };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.sheets[0].layout == HIKARU_LAYOUT_STACK);
    assert(hikaru_state_view_presentation(&state, state.views[0].id, &first));
    assert(hikaru_state_view_presentation(&state, state.views[1].id, &second));
    assert(first.visible && !second.visible);
    action.type = HIKARU_ACTION_SHEET;
    action.target_id = 1;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.focus.sheet_index == 1);
    assert(hikaru_state_view_presentation(&state, state.views[0].id, &first));
    assert(!first.visible);
    action.type = HIKARU_ACTION_SHEET;
    action.target_id = 0;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.focus.view_index == 0);
    action = (struct hikaru_action){ .type = HIKARU_ACTION_FULLSCREEN };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[0].arrangement == HIKARU_ARRANGE_FULLSCREEN);
    assert(hikaru_state_view_presentation(&state, state.views[0].id, &first));
    assert(hikaru_state_view_presentation(&state, state.views[1].id, &second));
    assert(first.visible && first.geometry.width == 800 && !second.visible);
    action.type = HIKARU_ACTION_FULLSCREEN;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(hikaru_state_set_sheet_layout(&state, 0, HIKARU_LAYOUT_SPLIT));
    const int group = hikaru_state_ensure_group(&state, "dev");
    assert(group >= 0);
    assert(hikaru_state_assign_group(&state, state.views[1].id, group));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_FOCUS_VIEW, .target_id = state.views[1].id };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    action.type = HIKARU_ACTION_GROUP_TOGGLE;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.groups[0].hidden);
    assert(hikaru_state_view_presentation(&state, state.views[1].id, &second));
    assert(!second.visible);
    assert(state.focus.view_index == 0 && state.views[0].focused && !state.views[1].focused);
    action.type = HIKARU_ACTION_GROUP_TOGGLE;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(!state.groups[0].hidden);
    assert(hikaru_state_view_presentation(&state, state.views[1].id, &second));
    assert(second.visible);
    action = (struct hikaru_action){ .type = HIKARU_ACTION_FOCUS_VIEW, .target_id = state.views[1].id };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    action.type = HIKARU_ACTION_GROUP_TOGGLE;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.groups[0].hidden);
    assert(state.focus.view_index == 0 && state.views[0].focused && !state.views[1].focused);
    assert(hikaru_state_set_mark(&state, "a", state.views[0].id));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MARK_JUMP, .target_id = 'a' };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.focus.view_index == 0);
    action.type = HIKARU_ACTION_LOCK;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.lock == HIKARU_LOCK_LOCKING);
    assert(!state.security.session_contents_exposed);
    assert(hikaru_state_view_presentation(&state, state.views[0].id, &first));
    assert(!first.visible && state.focus.view_index == -1);
    action.type = HIKARU_ACTION_CLOSE;
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    action.type = HIKARU_ACTION_LOCK_READY;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.lock == HIKARU_LOCK_LOCKED);
    action.type = HIKARU_ACTION_LOCK;
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    assert(state.lock == HIKARU_LOCK_LOCKED);
    action.type = HIKARU_ACTION_UNLOCK;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.lock == HIKARU_LOCK_UNLOCKING);
    assert(!state.security.session_contents_exposed);
    assert(state.focus.view_index == -1);
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.lock == HIKARU_LOCK_NORMAL && state.focus.view_index == 0);
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_MARK };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.mode == HIKARU_MODE_MARK);
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE_SYMBOL, .target_id = 'b' };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.mode == HIKARU_MODE_NORMAL && hikaru_state_mark_view(&state, "b") == state.views[0].id);
    assert(hikaru_state_is_valid(&state));
}

static void test_layout_full_and_group_assign(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_add_view(&state, "one", 0, 0));
    assert(hikaru_state_add_view(&state, "two", 0, 0));
    assert(hikaru_state_view_float(&state, state.views[1].id, 40, 50, 200, 120, &(struct hikaru_change_set){0}));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(hikaru_state_set_sheet_layout(&state, 0, HIKARU_LAYOUT_FULL));
    struct hikaru_view_presentation first, second;
    assert(hikaru_state_view_presentation(&state, state.views[0].id, &first));
    assert(hikaru_state_view_presentation(&state, state.views[1].id, &second));
    assert(first.visible && first.geometry.width == 800 && !second.visible);
    assert(hikaru_state_set_focus(&state, 0, 0, 1));
    assert(hikaru_state_view_presentation(&state, state.views[0].id, &first));
    assert(hikaru_state_view_presentation(&state, state.views[1].id, &second));
    assert(!first.visible && second.visible && second.geometry.width == 800);
    struct hikaru_change_set changes;
    struct hikaru_action action = { .type = HIKARU_ACTION_GROUP_ASSIGN, .target_id = 'd' };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert((changes.flags & HIKARU_CHANGE_VIEWS) != 0);
    assert(state.views[1].group_id >= 0);
    assert(hikaru_state_is_valid(&state));
}

static void test_move_grab_stays_output_relative(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_workspace(&state, "development"));
    assert(hikaru_state_add_sheet(&state, 1, "code"));
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_add_output(&state, "DP-1", 1024, 768));
    assert(hikaru_state_reassign_output_workspace(&state, 1, 1));
    assert(hikaru_state_add_view(&state, "terminal", 1, 1));
    assert(hikaru_state_view_float(&state, state.views[0].id, 30, 40, 320, 240, &(struct hikaru_change_set){0}));
    assert(hikaru_state_set_focus(&state, 1, 1, 0));
    struct hikaru_change_set changes;
    struct hikaru_action action = { .type = HIKARU_ACTION_POINTER_MOVE, .x = 900, .y = 80 };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_MOVE };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_POINTER_MOVE, .x = 940, .y = 120 };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[0].arrangement == HIKARU_ARRANGE_FLOATING);
    assert(state.views[0].floating_x == 70);
    assert(state.views[0].floating_y == 80);
    assert(state.views[0].workspace_index == 1);
    struct hikaru_view_presentation presentation;
    assert(hikaru_state_view_presentation(&state, state.views[0].id, &presentation));
    assert(presentation.visible && presentation.geometry.x == 870 && presentation.geometry.y == 80);
    action = (struct hikaru_action){ .type = HIKARU_ACTION_POINTER_MOVE, .x = 100, .y = 90 };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[0].workspace_index == 0);
    assert(state.focus.workspace_index == 0);
    assert(hikaru_state_view_presentation(&state, state.views[0].id, &presentation));
    assert(presentation.output_id == state.outputs[0].id);
    assert(hikaru_state_is_valid(&state));
}

static void test_arrangement_restore_and_titles(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_add_view(&state, "one", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    struct hikaru_change_set changes;
    assert(hikaru_state_view_float(&state, state.views[0].id, 40, 50, 320, 240, &changes));
    assert(state.views[0].arrangement == HIKARU_ARRANGE_FLOATING);
    assert(hikaru_state_view_arrangement(&state, state.views[0].id, HIKARU_ARRANGE_FULLSCREEN, &changes));
    assert(state.views[0].arrangement == HIKARU_ARRANGE_FULLSCREEN);
    assert(state.views[0].restored_arrangement == HIKARU_ARRANGE_FLOATING);
    struct hikaru_action action = { .type = HIKARU_ACTION_FULLSCREEN };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[0].arrangement == HIKARU_ARRANGE_FLOATING);
    char title[HIKARU_TITLE_LEN + 32];
    memset(title, 'a', sizeof(title) - 1);
    title[sizeof(title) - 1] = '\0';
    assert(hikaru_state_view_title(&state, state.views[0].id, title, NULL));
    assert(strlen(state.views[0].title) == HIKARU_TITLE_LEN - 1);
    assert(state.views[0].title[0] == 'a');
    assert(hikaru_state_is_valid(&state));
}

static void test_output_layout_and_move(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_workspace(&state, "development"));
    assert(hikaru_state_add_sheet(&state, 1, "code"));
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_add_output(&state, "DP-1", 1024, 768));
    struct hikaru_box geometry;
    assert(hikaru_state_output_geometry(&state, state.outputs[1].id, &geometry));
    assert(geometry.x == 800);
    struct hikaru_output_config config = {
        .width = 1024, .height = 768, .refresh_mhz = 0, .scale = 1.0f,
        .enabled = true, .x = 2400, .y = 40, .custom_position = true
    };
    struct hikaru_change_set changes;
    assert(hikaru_state_prepare_output(&state, state.outputs[1].id, &config, &changes));
    assert(changes.flags == HIKARU_CHANGE_OUTPUT_LAYOUT);
    assert(hikaru_state_output_geometry(&state, state.outputs[1].id, &geometry));
    assert(geometry.x == 2400 && geometry.y == 40);
    assert(hikaru_state_output_geometry(&state, state.outputs[0].id, &geometry));
    assert(geometry.x == 0);
    assert(hikaru_state_add_view(&state, "terminal", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(hikaru_state_reassign_output_workspace(&state, 1, 1));
    struct hikaru_action action = { .type = HIKARU_ACTION_MOVE_OUTPUT, .target_id = -1 };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[0].workspace_index == 1);
    assert(state.focus.output_id == state.outputs[1].id);
    action.target_id = -2;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[0].workspace_index == 0);
    assert(state.focus.output_id == state.outputs[0].id);
    assert(hikaru_state_is_valid(&state));
}

static void test_output_reenable_workspace_and_same_workspace_move(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_add_output(&state, "DP-1", 1024, 768));
    assert(state.outputs[0].workspace_index == 0 && state.outputs[1].workspace_index == 0);
    assert(hikaru_state_add_view(&state, "terminal", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(state.focus.output_id == state.outputs[0].id);
    struct hikaru_change_set changes;
    struct hikaru_action action = { .type = HIKARU_ACTION_MOVE_OUTPUT, .target_id = -1 };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.focus.output_id == state.outputs[1].id);
    struct hikaru_view_presentation presentation;
    assert(hikaru_state_view_presentation(&state, state.views[0].id, &presentation));
    assert(presentation.output_id == state.outputs[1].id);
    action.target_id = -2;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.focus.output_id == state.outputs[0].id);

    hikaru_state_init(&state);
    assert(hikaru_state_add_workspace(&state, "development"));
    assert(hikaru_state_add_sheet(&state, 1, "code"));
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_add_output(&state, "DP-1", 1024, 768));
    assert(state.outputs[0].workspace_index == 0);
    assert(state.outputs[1].workspace_index == 1);
    assert(hikaru_state_add_view(&state, "terminal", 1, 1));
    assert(hikaru_state_set_focus(&state, 1, 1, 0));
    assert(state.focus.output_id == state.outputs[1].id);
    assert(hikaru_state_disable_output(&state, 1));
    assert(state.outputs[1].state == HIKARU_OUTPUT_DISABLED);
    assert(state.outputs[0].workspace_index == 1);
    assert(state.focus.output_id == state.outputs[0].id);
    assert(state.focus.view_index == 0);
    assert(hikaru_state_configure_output(&state, 1, 1024, 768));
    assert(state.outputs[1].state == HIKARU_OUTPUT_ACTIVE);
    assert(state.outputs[0].workspace_index == 1);
    assert(state.outputs[1].workspace_index == 0);
    assert(state.focus.output_id == state.outputs[0].id);
    assert(state.views[0].workspace_index == 1);
    assert(hikaru_state_is_valid(&state));
}

static void test_output_power_preserves_workspace(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_workspace(&state, "external"));
    assert(hikaru_state_add_sheet(&state, 1, "notes"));
    assert(hikaru_state_add_output(&state, "eDP-1", 1920, 1080));
    assert(hikaru_state_add_output(&state, "DP-1", 2560, 1440));
    assert(hikaru_state_reassign_output_workspace(&state, 1, 1));
    assert(hikaru_state_add_view(&state, "Terminal", 0, 0));
    assert(hikaru_state_add_view(&state, "Browser", 1, 1));
    assert(hikaru_state_set_focus(&state, 1, 1, 1));
    assert(hikaru_state_set_mark(&state, "browser", state.views[1].id));
    assert(state.outputs[0].powered && state.outputs[1].powered);
    const int left_workspace = state.outputs[0].workspace_index;
    const int right_workspace = state.outputs[1].workspace_index;
    const int focus_output = state.focus.output_id;
    struct hikaru_box geometry;
    assert(hikaru_state_output_geometry(&state, state.outputs[0].id, &geometry));
    const int left_x = geometry.x;
    struct hikaru_change_set changes;
    assert(hikaru_state_set_output_power(&state, state.outputs[0].id, false, &changes));
    assert(changes.flags == HIKARU_CHANGE_OUTPUT_POWER);
    assert(state.outputs[0].state == HIKARU_OUTPUT_ACTIVE && !state.outputs[0].powered);
    assert(state.outputs[0].workspace_index == left_workspace);
    assert(state.outputs[1].workspace_index == right_workspace);
    assert(state.focus.output_id == focus_output && state.focus.view_index == 1);
    assert(state.views[1].workspace_index == 1 && state.mark_count == 1);
    assert(hikaru_state_output_geometry(&state, state.outputs[0].id, &geometry));
    assert(geometry.x == left_x && geometry.width == 1920);
    assert(hikaru_state_set_output_power(&state, state.outputs[1].id, false, &changes));
    assert(!state.outputs[1].powered);
    assert(state.outputs[1].state == HIKARU_OUTPUT_ACTIVE);
    assert(hikaru_state_set_output_power(&state, state.outputs[0].id, true, &changes));
    assert(hikaru_state_set_output_power(&state, state.outputs[1].id, true, &changes));
    assert(state.outputs[0].powered && state.outputs[1].powered);
    assert(state.outputs[0].workspace_index == left_workspace);
    assert(state.outputs[1].workspace_index == right_workspace);
    assert(hikaru_state_set_output_power(&state, state.outputs[0].id, true, &changes));
    assert(changes.flags == 0);
    hikaru_state snapshot = state;
    assert(!hikaru_state_set_output_power(&state, 99, false, &changes));
    assert(memcmp(&snapshot, &state, sizeof(state)) == 0);
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKING, &changes));
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKED, &changes));
    assert(!state.security.session_contents_exposed);
    assert(hikaru_state_set_output_power(&state, state.outputs[0].id, false, &changes));
    assert(hikaru_state_set_output_power(&state, state.outputs[1].id, false, &changes));
    assert(state.lock == HIKARU_LOCK_LOCKED && !state.security.session_contents_exposed);
    assert(state.outputs[0].workspace_index == left_workspace);
    assert(hikaru_state_output_geometry(&state, state.outputs[0].id, &geometry));
    assert(hikaru_state_set_output_power(&state, state.outputs[0].id, true, &changes));
    assert(hikaru_state_set_output_power(&state, state.outputs[1].id, true, &changes));
    assert(state.lock == HIKARU_LOCK_LOCKED && !state.security.session_contents_exposed);
    assert(hikaru_state_disable_output(&state, 0));
    assert(state.outputs[0].state == HIKARU_OUTPUT_DISABLED);
    assert(!hikaru_state_output_geometry(&state, state.outputs[0].id, &geometry));
    assert(state.outputs[0].powered);
    assert(hikaru_state_is_valid(&state));
}

static void fill_capacity_name(char *name, size_t size, char prefix, int index) {
    assert(size >= 4);
    name[0] = prefix;
    name[1] = (char)('0' + (index / 10) % 10);
    name[2] = (char)('0' + index % 10);
    name[3] = '\0';
}

static void test_capacity_exhaustion(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    while (state.client_count < HIKARU_MAX_CLIENTS - HIKARU_LOCKER_CLIENTS) {
        assert(hikaru_state_connect_client(&state) >= 0);
    }
    hikaru_state snapshot = state;
    assert(hikaru_state_connect_client(&state) < 0);
    assert(memcmp(&snapshot, &state, sizeof(state)) == 0);
    assert(hikaru_state_is_valid(&state));

    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    const int client = hikaru_state_connect_client(&state);
    while (state.surface_count < HIKARU_MAX_SURFACES - HIKARU_LOCKER_SURFACES) {
        assert(hikaru_state_create_surface(&state, client) >= 0);
    }
    snapshot = state;
    assert(hikaru_state_create_surface(&state, client) < 0);
    assert(memcmp(&snapshot, &state, sizeof(state)) == 0);

    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    while (state.view_count < HIKARU_MAX_VIEWS) {
        assert(hikaru_state_add_view(&state, "View", 0, 0));
    }
    snapshot = state;
    assert(!hikaru_state_add_view(&state, "Overflow", 0, 0));
    assert(memcmp(&snapshot, &state, sizeof(state)) == 0);

    const int view_id = state.views[0].id;
    while (state.mark_count < HIKARU_MAX_MARKS) {
        char name[4];
        fill_capacity_name(name, sizeof(name), 'm', state.mark_count);
        assert(hikaru_state_set_mark(&state, name, view_id));
    }
    snapshot = state;
    assert(!hikaru_state_set_mark(&state, "overflow", view_id));
    assert(memcmp(&snapshot, &state, sizeof(state)) == 0);

    while (state.group_count < HIKARU_MAX_GROUPS) {
        char name[4];
        fill_capacity_name(name, sizeof(name), 'g', state.group_count);
        assert(hikaru_state_ensure_group(&state, name) >= 0);
    }
    snapshot = state;
    assert(hikaru_state_ensure_group(&state, "overflow") < 0);
    assert(memcmp(&snapshot, &state, sizeof(state)) == 0);

    hikaru_state_init(&state);
    while (state.workspace_count < HIKARU_MAX_WORKSPACES) {
        char name[4];
        fill_capacity_name(name, sizeof(name), 'w', state.workspace_count);
        assert(hikaru_state_add_workspace(&state, name));
    }
    snapshot = state;
    assert(!hikaru_state_add_workspace(&state, "overflow"));
    assert(memcmp(&snapshot, &state, sizeof(state)) == 0);
    while (state.sheet_count < HIKARU_MAX_SHEETS_PER_WORKSPACE) {
        char name[4];
        fill_capacity_name(name, sizeof(name), 's', state.sheet_count);
        assert(hikaru_state_add_sheet(&state, 0, name));
    }
    snapshot = state;
    assert(!hikaru_state_add_sheet(&state, 0, "overflow"));
    assert(!hikaru_state_ensure_sheets(&state, 0, HIKARU_MAX_SHEETS_PER_WORKSPACE + 1));
    assert(memcmp(&snapshot, &state, sizeof(state)) == 0);
    for (int workspace = 1; workspace < state.workspace_count; ++workspace) {
        assert(hikaru_state_ensure_sheets(&state, workspace, HIKARU_MAX_SHEETS_PER_WORKSPACE));
    }
    snapshot = state;
    assert(!hikaru_state_add_sheet(&state, 1, "overflow"));
    assert(memcmp(&snapshot, &state, sizeof(state)) == 0);
    assert(state.sheet_count == HIKARU_MAX_SHEETS);
    assert(hikaru_state_is_valid(&state));
}

static void test_client_phases_and_group_focus(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    const int idle = hikaru_state_connect_client(&state);
    assert(state.clients[0].phase == HIKARU_CLIENT_CONNECTING);
    struct hikaru_change_set changes;
    assert(hikaru_state_disconnect_client(&state, idle, &changes));
    assert(state.client_count == 0);

    const int client = hikaru_state_connect_client(&state);
    const int root = hikaru_state_create_surface(&state, client);
    const int extra = hikaru_state_create_surface(&state, client);
    assert(state.clients[0].phase == HIKARU_CLIENT_SURFACES_CREATED);
    assert(hikaru_state_surface_role(&state, root, HIKARU_SURFACE_TOPLEVEL, -1));
    assert(hikaru_state_surface_role(&state, extra, HIKARU_SURFACE_TOPLEVEL, -1));
    const int root_view = hikaru_state_manage_view(&state, root, &changes);
    const int extra_view = hikaru_state_manage_view(&state, extra, &changes);
    assert(root_view >= 0 && extra_view >= 0);
    assert(hikaru_state_surface_map(&state, root, true, &changes));
    assert(state.clients[0].phase == HIKARU_CLIENT_MAPPED || state.clients[0].phase == HIKARU_CLIENT_ACTIVE);
    assert(hikaru_state_surface_map(&state, extra, true, &changes));
    assert(hikaru_state_set_focus(&state, 0, 0, hikaru_state_view_index_from_id(&state, extra_view)));
    assert(state.clients[0].phase == HIKARU_CLIENT_ACTIVE);
    assert(hikaru_state_surface_map(&state, extra, false, &changes));
    assert(state.clients[0].phase == HIKARU_CLIENT_ACTIVE || state.clients[0].phase == HIKARU_CLIENT_MAPPED);
    assert(hikaru_state_surface_map(&state, root, false, &changes));
    assert(state.clients[0].phase == HIKARU_CLIENT_UNMAPPING);

    assert(hikaru_state_surface_map(&state, root, true, &changes));
    assert(hikaru_state_surface_map(&state, extra, true, &changes));
    const int group = hikaru_state_ensure_group(&state, "hidden");
    assert(hikaru_state_assign_group(&state, extra_view, group));
    assert(hikaru_state_set_focus(&state, 0, 0, hikaru_state_view_index_from_id(&state, extra_view)));
    struct hikaru_action action = { .type = HIKARU_ACTION_GROUP_TOGGLE };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    const int extra_index = hikaru_state_view_index_from_id(&state, extra_view);
    assert(extra_index >= 0 && state.groups[0].hidden);
    assert(state.focus.view_index != extra_index);
    action = (struct hikaru_action){ .type = HIKARU_ACTION_FOCUS_VIEW, .target_id = extra_view };
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    assert(hikaru_state_is_valid(&state));
}

static void test_minimize_marks_layout_and_content(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_workspace(&state, "development"));
    assert(hikaru_state_add_sheet(&state, 1, "code"));
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_add_output(&state, "DP-1", 1024, 768));
    assert(state.outputs[0].workspace_index == 0);
    assert(state.outputs[1].workspace_index == 1);

    struct hikaru_output_config explicit_left = {
        .width = 800, .height = 600, .refresh_mhz = 0, .scale = 1.0f,
        .enabled = true, .x = 0, .y = 0, .custom_position = true
    };
    struct hikaru_change_set changes;
    assert(hikaru_state_prepare_output(&state, state.outputs[0].id, &explicit_left, &changes));
    struct hikaru_box geometry;
    assert(hikaru_state_output_geometry(&state, state.outputs[1].id, &geometry));
    assert(geometry.x == 800);

    assert(hikaru_state_add_view(&state, "one", 0, 0));
    assert(hikaru_state_add_view(&state, "two", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 1));
    struct hikaru_action action = { .type = HIKARU_ACTION_MINIMIZE };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[1].minimized);
    assert(state.focus.view_index == 0);
    struct hikaru_view_presentation presentation;
    assert(hikaru_state_view_presentation(&state, state.views[1].id, &presentation));
    assert(!presentation.visible);
    action = (struct hikaru_action){ .type = HIKARU_ACTION_FOCUS_VIEW, .target_id = state.views[1].id };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(!state.views[1].minimized);
    assert(state.focus.view_index == 1);

    action = (struct hikaru_action){ .type = HIKARU_ACTION_MARK_SET, .target_id = 'z' };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert((changes.flags & HIKARU_CHANGE_MARKS) != 0);
    assert(hikaru_state_mark_view(&state, "z") == state.views[1].id);

    assert(hikaru_state_view_content_type(&state, state.views[1].id, 2, &changes));
    assert(state.views[1].content_type == 2);
    assert((changes.flags & HIKARU_CHANGE_VIEWS) != 0);

    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(hikaru_state_ensure_sheets(&state, 1, 2));
    const int first_dev_sheet = hikaru_state_first_sheet(&state, 1);
    const int second_dev_sheet = hikaru_state_sheet_ordinal(&state, 1, 1);
    assert(first_dev_sheet >= 0 && second_dev_sheet >= 0 && second_dev_sheet != first_dev_sheet);
    state.workspaces[1].last_sheet_index = second_dev_sheet;
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MOVE_WORKSPACE, .target_id = 1 };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[0].workspace_index == 1);
    assert(state.views[0].sheet_index == second_dev_sheet);
    assert(hikaru_state_is_valid(&state));
}

static void test_packed_outputs_avoid_explicit_and_each_other(void) {
    /* The explicit output must reserve its box regardless of discovery order. */
    for (int explicit_index = 0; explicit_index < 3; ++explicit_index) {
        hikaru_state state;
        hikaru_state_init(&state);
        const char *names[] = { "eDP-1", "DP-1", "DP-2" };
        for (int index = 0; index < 3; ++index) {
            assert(hikaru_state_add_output(&state, names[index], 800, 600));
        }
        const int explicit_id = state.outputs[explicit_index].id;
        struct hikaru_output_config config = {
            .width = 800, .height = 600, .scale = 1.0f, .enabled = true,
            .custom_position = true, .x = 0, .y = 0
        };
        struct hikaru_change_set changes;
        assert(hikaru_state_prepare_output(&state, explicit_id, &config, &changes));
        struct hikaru_box box;
        int expected_x = 800;
        for (int index = 0; index < 3; ++index) {
            assert(hikaru_state_output_geometry(&state, state.outputs[index].id, &box));
            assert(box.x == (index == explicit_index ? 0 : expected_x));
            assert(box.y == 0 && box.width == 800 && box.height == 600);
            if (index != explicit_index) {
                expected_x += 800;
            }
        }
        /* Geometry queries are pure and do not depend on query order. */
        hikaru_state snapshot = state;
        for (int index = 2; index >= 0; --index) {
            assert(hikaru_state_output_geometry(&state, state.outputs[index].id, &box));
        }
        assert(memcmp(&snapshot, &state, sizeof(state)) == 0);

        assert(hikaru_state_disable_output(&state, explicit_index));
        expected_x = 0;
        for (int index = 0; index < 3; ++index) {
            if (index == explicit_index) {
                assert(!hikaru_state_output_geometry(&state, explicit_id, &box));
                continue;
            }
            assert(hikaru_state_output_geometry(&state, state.outputs[index].id, &box));
            assert(box.x == expected_x);
            expected_x += 800;
        }
        assert(hikaru_state_configure_output(&state, explicit_index, 800, 600));
        int last_auto = explicit_index == 2 ? 1 : 2;
        assert(hikaru_state_output_geometry(&state, state.outputs[last_auto].id, &box));
        assert(box.x == 1600);
        assert(hikaru_state_destroy_output(&state, explicit_index));
        assert(hikaru_state_output_geometry(&state, state.outputs[1].id, &box));
        assert(box.x == 800);
        assert(hikaru_state_is_valid(&state));
    }
}

static void test_packed_output_coordinate_limit(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    const int width = INT_MAX / HIKARU_MAX_OUTPUTS;
    const char *names[] = { "DP-1", "DP-2", "DP-3", "DP-4", "DP-5", "DP-6", "DP-7", "DP-8" };
    for (int index = 0; index < HIKARU_MAX_OUTPUTS; ++index) {
        assert(hikaru_state_add_output(&state, names[index], width, 600));
    }
    struct hikaru_output_config config = {
        .width = width, .height = 600, .scale = 1.0f, .enabled = true,
        .custom_position = true, .x = 32767
    };
    struct hikaru_change_set changes;
    assert(hikaru_state_prepare_output(&state, state.outputs[0].id, &config, &changes));
    struct hikaru_box box;
    assert(hikaru_state_output_geometry(&state, state.outputs[6].id, &box));
    assert((int64_t)box.x + box.width <= INT_MAX);
    const struct hikaru_box snapshot = box;
    assert(!hikaru_state_output_geometry(&state, state.outputs[7].id, &box));
    assert(memcmp(&snapshot, &box, sizeof(box)) == 0);
}

static void test_packed_outputs_with_scaled_obstacles(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "DP-1", 1200, 900));
    assert(hikaru_state_add_output(&state, "DP-2", 1200, 900));
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_add_output(&state, "DP-3", 800, 600));
    /* Discover the right obstacle first to require another collision pass. */
    struct hikaru_output_config config = {
        .width = 1200, .height = 900, .scale = 1.5f,
        .transform = HIKARU_TRANSFORM_90, .enabled = true,
        .custom_position = true, .x = 500, .y = -100
    };
    struct hikaru_change_set changes;
    assert(hikaru_state_prepare_output(&state, state.outputs[0].id, &config, &changes));
    assert(hikaru_state_finish_output(&state, &changes, true));
    config.x = -100;
    assert(hikaru_state_prepare_output(&state, state.outputs[1].id, &config, &changes));
    assert(hikaru_state_finish_output(&state, &changes, true));
    struct hikaru_box box;
    assert(hikaru_state_output_geometry(&state, state.outputs[0].id, &box));
    assert(box.x == 500 && box.y == -100 && box.width == 600 && box.height == 800);
    assert(hikaru_state_output_geometry(&state, state.outputs[2].id, &box));
    assert(box.x == 1100);
    assert(hikaru_state_output_geometry(&state, state.outputs[3].id, &box));
    assert(box.x == 1900);
    /* A box touching the packed row vertically must not reserve horizontal space. */
    config.x = 500;
    config.y = -800;
    assert(hikaru_state_prepare_output(&state, state.outputs[0].id, &config, &changes));
    assert(hikaru_state_output_geometry(&state, state.outputs[2].id, &box));
    assert(box.x == 500);
    assert(hikaru_state_output_geometry(&state, state.outputs[3].id, &box));
    assert(box.x == 1300);
}

static void test_directional_resize_and_gaps(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_set_sheet_layout(&state, 0, HIKARU_LAYOUT_SPLIT));
    assert(hikaru_state_add_view(&state, "left", 0, 0));
    assert(hikaru_state_add_view(&state, "right", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    struct hikaru_change_set changes;
    struct hikaru_action action = { .type = HIKARU_ACTION_FOCUS_DIR, .target_id = HIKARU_DIR_RIGHT };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.focus.view_index == 1);
    action.target_id = HIKARU_DIR_LEFT;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.focus.view_index == 0);
    action.target_id = HIKARU_DIR_UP;
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MOVE_DIR, .target_id = HIKARU_DIR_RIGHT };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    struct hikaru_view_presentation moved;
    assert(hikaru_state_view_presentation(&state, state.views[0].id, &moved));
    assert(moved.geometry.x == 400);
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_RESIZE };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE_SYMBOL, .target_id = 'j' };
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    assert(state.mode == HIKARU_MODE_RESIZE);
    action.target_id = 'h';
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[0].tile_span == 390 || state.views[1].tile_span == 390);
    const int moving = state.focus.view_index;
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MOVE_SHEET, .target_id = 1 };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[moving].sheet_index == 1);
    const int removed = state.views[moving].id;
    assert(hikaru_state_destroy_view(&state, moving));
    assert(state.focus.view_index < 0 || state.views[state.focus.view_index].id != removed);
    assert(hikaru_state_is_valid(&state));

    hikaru_state floating;
    hikaru_state_init(&floating);
    assert(hikaru_state_add_output(&floating, "eDP-1", 800, 600));
    assert(hikaru_state_add_view(&floating, "float", 0, 0));
    assert(hikaru_state_set_focus(&floating, 0, 0, 0));
    floating.views[0].arrangement = HIKARU_ARRANGE_FLOATING;
    floating.views[0].floating_x = 40;
    floating.views[0].floating_y = 40;
    floating.views[0].width = 200;
    floating.views[0].height = 160;
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MOVE_DIR, .target_id = HIKARU_DIR_RIGHT };
    assert(hikaru_state_apply_action(&floating, &action, &changes));
    assert(floating.views[0].floating_x == 64);
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_RESIZE };
    assert(hikaru_state_apply_action(&floating, &action, &changes));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE_SYMBOL, .target_id = 'l' };
    assert(hikaru_state_apply_action(&floating, &action, &changes));
    assert(floating.views[0].width == 210);
    action.target_id = 'j';
    assert(hikaru_state_apply_action(&floating, &action, &changes));
    assert(floating.views[0].height == 170);
    assert(floating.mode == HIKARU_MODE_RESIZE);

    hikaru_state gapped;
    hikaru_state_init(&gapped);
    assert(hikaru_state_add_output(&gapped, "eDP-1", 800, 600));
    assert(hikaru_state_set_sheet_layout(&gapped, 0, HIKARU_LAYOUT_SPLIT));
    gapped.appearance.gap_outer = 4;
    gapped.appearance.gap_inner = 8;
    assert(hikaru_state_add_view(&gapped, "one", 0, 0));
    assert(hikaru_state_add_view(&gapped, "two", 0, 0));
    struct hikaru_view_presentation first, second;
    assert(hikaru_state_view_presentation(&gapped, gapped.views[0].id, &first));
    assert(hikaru_state_view_presentation(&gapped, gapped.views[1].id, &second));
    assert(first.geometry.x == 4 && first.geometry.width == 392);
    assert(second.geometry.x == 404 && second.geometry.width == 392);
    assert(hikaru_state_destroy_output(&gapped, 0));
    assert(gapped.output_count == 0);
    assert(hikaru_state_is_valid(&gapped));
}

static int rectangles_overlap(struct hikaru_box a, struct hikaru_box b) {
    return a.width > 0 && b.width > 0 && a.height > 0 && b.height > 0 &&
        a.x < b.x + b.width && b.x < a.x + a.width &&
        a.y < b.y + b.height && b.y < a.y + a.height;
}

static void assert_visible_tiles(hikaru_state *state, int expected) {
    struct hikaru_box output;
    assert(state->output_count > 0);
    assert(hikaru_state_output_geometry(state, state->outputs[0].id, &output));
    struct hikaru_box boxes[HIKARU_MAX_VIEWS];
    int count = 0;
    for (int index = 0; index < state->view_count; ++index) {
        const struct hikaru_view *view = &state->views[index];
        if (view->arrangement != HIKARU_ARRANGE_TILED || view->sheet_index != state->focus.sheet_index ||
            view->workspace_index != state->focus.workspace_index) {
            continue;
        }
        struct hikaru_view_presentation presentation;
        assert(hikaru_state_view_presentation(state, view->id, &presentation));
        if (!presentation.visible) {
            continue;
        }
        assert(presentation.geometry.width > 0 && presentation.geometry.height > 0);
        assert(presentation.geometry.x >= output.x && presentation.geometry.y >= output.y);
        assert(presentation.geometry.x <= output.x + output.width - presentation.geometry.width);
        assert(presentation.geometry.y <= output.y + output.height - presentation.geometry.height);
        boxes[count++] = presentation.geometry;
    }
    assert(count == expected);
    for (int left = 0; left < count; ++left) {
        for (int right = left + 1; right < count; ++right) {
            assert(!rectangles_overlap(boxes[left], boxes[right]));
        }
    }
}

/* Three outputs with a workspace each, the second one focused, and on the
 * first a mode, scale, and place set while running. */
static void three_outputs(hikaru_state *state) {
    struct hikaru_change_set changes;
    hikaru_state_init(state);
    assert(hikaru_state_add_sheet(state, 0, "second"));
    assert(hikaru_state_add_workspace(state, "research"));
    assert(hikaru_state_add_sheet(state, 1, "notes"));
    assert(hikaru_state_add_workspace(state, "chat"));
    assert(hikaru_state_add_sheet(state, 2, "talk"));
    assert(hikaru_state_add_sheet(state, 2, "later"));
    assert(hikaru_state_add_output(state, "DP-1", 2560, 1080));
    assert(hikaru_state_add_output(state, "HDMI-A-1", 1920, 1080));
    assert(hikaru_state_add_output(state, "eDP-1", 1920, 1200));
    assert(hikaru_state_set_output_serial(state, state->outputs[0].id, "WIDE1"));
    assert(hikaru_state_set_output_serial(state, state->outputs[1].id, "TV2"));
    /* DP-1 shows chat (its second sheet), HDMI-A-1 default (its second
     * sheet, focused), eDP-1 research. */
    assert(hikaru_state_reassign_output_workspace(state, 0, 1));
    assert(hikaru_state_reassign_output_workspace(state, 2, 2));
    assert(hikaru_state_reassign_output_workspace(state, 1, 0));
    assert(hikaru_state_reassign_output_workspace(state, 0, 2));
    assert(hikaru_state_reassign_output_workspace(state, 2, 1));
    assert(hikaru_state_add_view(state, "chat window", 2, 4));
    assert(hikaru_state_add_view(state, "first", 0, 1));
    assert(hikaru_state_add_view(state, "second", 0, 1));
    assert(hikaru_state_add_view(state, "third", 0, 1));
    assert(hikaru_state_set_focus(state, 2, 4, 0));
    assert(hikaru_state_set_focus(state, 0, 1, 1));
    assert(hikaru_state_set_focus(state, 0, 1, 2));
    /* A mode, scale, and place set while running, not by the backend. */
    const struct hikaru_output_config wide = {
        .width = 3440, .height = 1440, .refresh_mhz = 99982, .scale = 1.25f,
        .enabled = true, .x = -100, .y = 200, .custom_position = true, .adaptive_sync = true
    };
    assert(hikaru_state_prepare_output(state, state->outputs[0].id, &wide, &changes));
    assert(hikaru_state_finish_output(state, &changes, true));
    assert(state->focus.output_id == state->outputs[1].id);
    assert(state->focus_return_id == state->views[1].id);
    assert(hikaru_state_is_valid(state));
}

/* Another virtual terminal or a suspend: nothing but the outputs' ids may
 * differ once the seat is back. */
static void take_outputs_away(hikaru_state *state) {
    /* The backend destroys them one by one; the first tells Core why. */
    while (state->output_count > 0) {
        hikaru_state_pause_outputs(state);
        assert(hikaru_state_destroy_output(state, 0));
        assert(state->focus.view_index == -1 && state->focus.output_id == -1);
        assert(hikaru_state_is_valid(state));
    }
}

/* A backend announces an output with its own preferred mode. The same monitor
 * on the same connector takes back what it had; returns whether it did. */
static bool announce_output(hikaru_state *state, const char *name, const char *serial) {
    struct hikaru_output_config config = {
        .width = 1024, .height = 768, .refresh_mhz = 60000, .scale = 1.0f, .enabled = true
    };
    struct hikaru_change_set changes;
    assert(hikaru_state_detect_output(state, name));
    const int id = state->next_output_id - 1;
    assert(hikaru_state_create_output(state, id));
    assert(hikaru_state_set_output_serial(state, id, serial));
    const bool same = hikaru_state_claim_paused_output(state, id, &config);
    assert(hikaru_state_prepare_output(state, id, &config, &changes));
    assert(hikaru_state_finish_output(state, &changes, true));
    return same;
}

static const struct hikaru_output *output_called(const hikaru_state *state, const char *name) {
    for (int index = 0; index < state->output_count; ++index) {
        if (strcmp(state->outputs[index].name, name) == 0) {
            return &state->outputs[index];
        }
    }
    fprintf(stderr, "no output %s\n", name);
    abort();
}

static void test_seat_return_restores_outputs(void) {
    hikaru_state before;
    three_outputs(&before);
    /* Every order the connectors may be scanned in. */
    static const char *const orders[][3] = {
        { "DP-1", "HDMI-A-1", "eDP-1" }, { "eDP-1", "HDMI-A-1", "DP-1" },
        { "HDMI-A-1", "eDP-1", "DP-1" }, { "eDP-1", "DP-1", "HDMI-A-1" }
    };
    for (size_t order = 0; order < sizeof(orders) / sizeof(orders[0]); ++order) {
        hikaru_state state = before;
        /* Twice: leaving again must work like the first time. */
        for (int round = 0; round < 2; ++round) {
            take_outputs_away(&state);
            for (int index = 0; index < 3; ++index) {
                const char *name = orders[order][index];
                const char *serial = output_called(&before, name)->serial;
                assert(announce_output(&state, name, serial));
            }
            assert(hikaru_state_resume_outputs(&state));
            assert(!hikaru_state_resume_outputs(&state));
            assert(hikaru_state_is_valid(&state));
            assert(state.output_count == 3);
            for (int index = 0; index < 3; ++index) {
                const struct hikaru_output *was = &before.outputs[index];
                const struct hikaru_output *is = &state.outputs[index];
                struct hikaru_box old_box, new_box;
                assert(strcmp(was->name, is->name) == 0 && is->id != was->id);
                assert(is->workspace_index == was->workspace_index);
                assert(is->width == was->width && is->height == was->height);
                assert(is->refresh_mhz == was->refresh_mhz && is->scale == was->scale);
                assert(is->layout_explicit == was->layout_explicit && is->adaptive_sync == was->adaptive_sync);
                assert(hikaru_state_output_geometry(&before, was->id, &old_box));
                assert(hikaru_state_output_geometry(&state, is->id, &new_box));
                assert(memcmp(&old_box, &new_box, sizeof(old_box)) == 0);
            }
            assert(strcmp(state.outputs[1].name, "HDMI-A-1") == 0);
            assert(state.focus.output_id == state.outputs[1].id);
            assert(state.focus.workspace_index == 0 && state.focus.sheet_index == 1);
            assert(state.focus.view_index == 2 && state.views[2].focused);
            assert(state.focus_return_id == before.focus_return_id);
            assert(state.workspaces[2].last_sheet_index == 4);
        }
    }
}

static void test_seat_return_with_late_outputs(void) {
    /* Slow monitors: the seat is back, none has answered yet. They come one
     * by one, the focused one last, and nobody takes its workspace. */
    hikaru_state state;
    three_outputs(&state);
    take_outputs_away(&state);
    assert(hikaru_state_resume_outputs(&state));
    assert(state.output_count == 0 && hikaru_state_is_valid(&state));
    assert(announce_output(&state, "eDP-1", ""));
    assert(state.outputs[0].workspace_index == 1);
    assert(state.focus.output_id == state.outputs[0].id && state.focus.workspace_index == 1);
    assert(announce_output(&state, "DP-1", "WIDE1"));
    assert(announce_output(&state, "HDMI-A-1", "TV2"));
    assert(output_called(&state, "DP-1")->workspace_index == 2);
    assert(output_called(&state, "HDMI-A-1")->workspace_index == 0);
    assert(state.workspaces[0].last_sheet_index == 1 && state.workspaces[2].last_sheet_index == 4);
    assert(hikaru_state_is_valid(&state));

    /* The seat is lost again before every monitor is back: the one still
     * missing keeps its place. */
    three_outputs(&state);
    take_outputs_away(&state);
    assert(hikaru_state_resume_outputs(&state));
    assert(announce_output(&state, "eDP-1", ""));
    take_outputs_away(&state);
    assert(announce_output(&state, "HDMI-A-1", "TV2"));
    assert(announce_output(&state, "eDP-1", ""));
    assert(announce_output(&state, "DP-1", "WIDE1"));
    assert(hikaru_state_resume_outputs(&state));
    assert(output_called(&state, "DP-1")->workspace_index == 2);
    assert(output_called(&state, "DP-1")->width == 3440);
    assert(output_called(&state, "HDMI-A-1")->workspace_index == 0);
    assert(output_called(&state, "eDP-1")->workspace_index == 1);
    assert(hikaru_state_is_valid(&state));
}

static void test_seat_return_without_an_output(void) {
    /* The focused monitor was unplugged meanwhile: like any unplug, its
     * workspace goes on where the focus goes. */
    hikaru_state state;
    three_outputs(&state);
    take_outputs_away(&state);
    assert(announce_output(&state, "DP-1", "WIDE1"));
    assert(announce_output(&state, "eDP-1", ""));
    assert(hikaru_state_resume_outputs(&state));
    assert(hikaru_state_is_valid(&state));
    assert(state.focus.workspace_index == 0 && state.focus.view_index == 2);
    assert(state.outputs[0].workspace_index == 0 && state.outputs[1].workspace_index == 1);
    /* Plugged in later it is configured as before; its workspace is taken. */
    assert(announce_output(&state, "HDMI-A-1", "TV2"));
    assert(output_called(&state, "HDMI-A-1")->width == 1920);
    assert(output_called(&state, "HDMI-A-1")->workspace_index == 2);
    /* Once it is back, an ordinary unplug and plug is ordinary. */
    const int index = (int)(output_called(&state, "HDMI-A-1") - state.outputs);
    assert(hikaru_state_destroy_output(&state, index));
    assert(!announce_output(&state, "HDMI-A-1", "TV2"));

    /* Another monitor on the same cable shows the workspace, but does not
     * inherit a mode it may not have. */
    three_outputs(&state);
    take_outputs_away(&state);
    assert(!announce_output(&state, "DP-1", "OTHER"));
    assert(state.outputs[0].width == 1024 && state.outputs[0].workspace_index == 2);
    assert(announce_output(&state, "HDMI-A-1", "TV2"));
    assert(announce_output(&state, "eDP-1", ""));
    assert(hikaru_state_resume_outputs(&state));
    assert(state.focus.view_index == 2 && hikaru_state_is_valid(&state));

    /* Core goes on while nothing is shown: a window closes, and actions wait
     * for an output as they do without any. */
    three_outputs(&state);
    take_outputs_away(&state);
    const int closed_id = state.views[2].id;
    assert(hikaru_state_destroy_view(&state, 2));
    struct hikaru_change_set changes;
    const struct hikaru_action elsewhere = { .type = HIKARU_ACTION_WORKSPACE, .target_id = 2 };
    assert(!hikaru_state_apply_action(&state, &elsewhere, &changes));
    assert(announce_output(&state, "HDMI-A-1", "TV2"));
    assert(announce_output(&state, "DP-1", "WIDE1"));
    assert(announce_output(&state, "eDP-1", ""));
    assert(hikaru_state_resume_outputs(&state));
    assert(hikaru_state_is_valid(&state));
    assert(state.focus.workspace_index == 0 && state.focus.sheet_index == 1);
    assert(state.focus.output_id == output_called(&state, "HDMI-A-1")->id);
    assert(state.focus.view_index >= 0 && state.views[state.focus.view_index].id != closed_id);
    assert(hikaru_state_apply_action(&state, &elsewhere, &changes));
    assert(state.focus.output_id == output_called(&state, "DP-1")->id);
}

static void test_seat_pause_keeps_scratchpad_and_lock(void) {
    hikaru_state state;
    struct hikaru_change_set changes;
    three_outputs(&state);
    const struct hikaru_action scratchpad = { .type = HIKARU_ACTION_SCRATCHPAD };
    assert(hikaru_state_apply_action(&state, &scratchpad, &changes));
    assert(state.views[2].scratchpad_stashed);
    assert(hikaru_state_apply_action(&state, &scratchpad, &changes));
    assert(!state.views[2].scratchpad_stashed && state.focus.view_index == 2);
    const hikaru_state shown = state;
    take_outputs_away(&state);
    assert(!state.views[2].scratchpad_stashed);
    assert(announce_output(&state, "DP-1", "WIDE1"));
    assert(announce_output(&state, "HDMI-A-1", "TV2"));
    assert(announce_output(&state, "eDP-1", ""));
    assert(hikaru_state_resume_outputs(&state));
    assert(!state.views[2].scratchpad_stashed && state.focus.view_index == 2);
    /* Its monitor stays away and nothing shows its workspace: put away. */
    state = shown;
    assert(hikaru_state_set_focus(&state, 1, 2, -1));
    take_outputs_away(&state);
    assert(announce_output(&state, "eDP-1", ""));
    assert(hikaru_state_resume_outputs(&state));
    assert(state.views[2].scratchpad_stashed && hikaru_state_is_valid(&state));

    /* Locked: outputs may come and go, no window gets the focus. */
    three_outputs(&state);
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKING, &changes));
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKED, &changes));
    assert(state.focus.view_index == -1);
    take_outputs_away(&state);
    assert(announce_output(&state, "HDMI-A-1", "TV2"));
    assert(announce_output(&state, "DP-1", "WIDE1"));
    assert(announce_output(&state, "eDP-1", ""));
    assert(hikaru_state_resume_outputs(&state));
    assert(state.lock == HIKARU_LOCK_LOCKED && !state.security.session_contents_exposed);
    assert(state.focus.view_index == -1 && !state.views[2].focused);
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_UNLOCKING, &changes));
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_NORMAL, &changes));
    assert(state.focus.view_index == 2 && state.focus.output_id == output_called(&state, "HDMI-A-1")->id);
}

static bool labelled(const char *socket_jail, enum hikaru_peer_place place, const char *kernel_jail,
        const char *expected) {
    char label[HIKARU_NAME_LEN];
    memset(label, 'x', sizeof(label));
    hikaru_jail_label(label, socket_jail, place, kernel_jail);
    return strcmp(label, expected) == 0;
}

/* Where a client is from. The kernel's word counts before the socket, and a
 * process that the kernel does not show is not taken for one of ours. */
static void test_jail_label(void) {
    assert(labelled(NULL, HIKARU_PEER_HERE, "", ""));
    assert(labelled("guest", HIKARU_PEER_HERE, "", "guest"));
    assert(labelled(NULL, HIKARU_PEER_JAILED, "browser", "browser"));
    assert(labelled("browser", HIKARU_PEER_JAILED, "browser", "browser"));
    assert(labelled("mail", HIKARU_PEER_JAILED, "browser", "browser"));
    assert(labelled("mail", HIKARU_PEER_HIDDEN, "", "mail"));
    assert(labelled(NULL, HIKARU_PEER_HIDDEN, "", "unknown"));
    assert(labelled("mail", HIKARU_PEER_JAILED, "", "mail"));
    assert(labelled(NULL, HIKARU_PEER_JAILED, "", "unknown"));
    assert(labelled(NULL, HIKARU_PEER_JAILED, "a-jail-whose-name-is-longer-than-a-label-can-be",
        "a-jail-whose-name-is-longer-tha"));
}

/* A window from a jail has a frame in the jail's color inside its border,
 * whatever its arrangement, and is always cut to its content. */
static void test_jail_views(void) {
    hikaru_state state;
    struct hikaru_change_set changes;
    struct hikaru_view_presentation shown;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    state.appearance.border_px = 2;
    state.jails[0] = (struct hikaru_jail){ .name = "browser", .color = {0x5f, 0x87, 0xaf} };
    state.jail_count = 1;
    assert(hikaru_state_is_valid(&state));
    const int host = hikaru_state_connect_client(&state);
    const int jailed = hikaru_state_connect_jailed(&state, "browser");
    const int nested = hikaru_state_connect_jailed(&state, "browser.sub");
    const int other = hikaru_state_connect_jailed(&state, "unknown");
    assert(host >= 0 && jailed >= 0 && nested >= 0 && other >= 0);
    assert(hikaru_state_client_jail(&state, host) == NULL && hikaru_state_client_jail(&state, 999) == NULL);
    assert(strcmp(hikaru_state_client_jail(&state, jailed), "browser") == 0);
    const struct hikaru_color blue = hikaru_state_jail_color(&state, "browser");
    assert(blue.r == 0x5f && blue.g == 0x87 && blue.b == 0xaf);
    assert(hikaru_state_jail_color(&state, "browser.sub").b == 0xaf);
    /* Unless it has a line of its own, wherever that is. */
    state.jails[1] = (struct hikaru_jail){ .name = "browser.sub", .color = {1, 2, 3} };
    state.jail_count = 2;
    assert(hikaru_state_jail_color(&state, "browser.sub").b == 3 && hikaru_state_jail_color(&state, "browser").b == 0xaf);
    state.jails[1] = state.jails[0];
    state.jails[0] = (struct hikaru_jail){ .name = "browser.sub", .color = {1, 2, 3} };
    assert(hikaru_state_jail_color(&state, "browser.sub").b == 3 && hikaru_state_jail_color(&state, "browser").b == 0xaf);
    state.jails[0] = state.jails[1];
    state.jail_count = 1;
    /* No line for it in the configuration: red, which asks to be looked at. */
    const struct hikaru_color red = hikaru_state_jail_color(&state, "browserish");
    assert(red.r == state.appearance.urgent.r && red.g == state.appearance.urgent.g &&
        red.b == state.appearance.urgent.b);

    int views[2];
    const int clients[2] = { host, jailed };
    for (int index = 0; index < 2; ++index) {
        const int surface = hikaru_state_create_surface(&state, clients[index]);
        assert(surface >= 0 && hikaru_state_surface_role(&state, surface, HIKARU_SURFACE_TOPLEVEL, -1));
        views[index] = hikaru_state_manage_view(&state, surface, &changes);
        assert(views[index] >= 0 && hikaru_state_surface_map(&state, surface, true, &changes));
    }
    assert(hikaru_state_view_jail(&state, views[0]) == NULL && hikaru_state_view_jail(&state, 999) == NULL);
    assert(strcmp(hikaru_state_view_jail(&state, views[1]), "browser") == 0);
    assert(hikaru_state_view_inset(&state, views[0], 800, 600) == 2);
    assert(hikaru_state_view_inset(&state, views[1], 800, 600) == 2 + HIKARU_JAIL_FRAME_PX);
    assert(hikaru_state_view_inset(&state, views[1], 12, 600) == 0);
    state.appearance.border_px = 0;
    assert(hikaru_state_view_inset(&state, views[0], 800, 600) == 0);
    assert(hikaru_state_view_inset(&state, views[1], 800, 600) == HIKARU_JAIL_FRAME_PX);
    state.appearance.border_px = 2;

    /* Floating: sized around the content with border and frame, and cut. */
    for (int index = 0; index < 2; ++index) {
        assert(hikaru_state_view_float(&state, views[index], 50, 60, 300, 200, &changes));
        assert(hikaru_state_view_presentation(&state, views[index], &shown) && shown.visible);
        assert(shown.clip_content == (index == 1));
    }
    const int dialog_surface = hikaru_state_create_surface(&state, jailed);
    assert(hikaru_state_surface_role(&state, dialog_surface, HIKARU_SURFACE_TOPLEVEL, -1));
    const int dialog = hikaru_state_manage_view(&state, dialog_surface, &changes);
    assert(hikaru_state_parent_view(&state, dialog, views[1]));
    assert(hikaru_state_surface_map(&state, dialog_surface, true, &changes));
    assert(hikaru_state_view_commit_content(&state, dialog, 200, 100, 0, 0, 0, 0, &changes));
    assert(hikaru_state_view_presentation(&state, dialog, &shown));
    assert(shown.geometry.width == 200 + 2 * (2 + HIKARU_JAIL_FRAME_PX));
    assert(shown.geometry.height == 100 + 2 * (2 + HIKARU_JAIL_FRAME_PX));
    assert(shown.clip_content && strcmp(hikaru_state_view_jail(&state, dialog), "browser") == 0);
    assert(hikaru_state_is_valid(&state));

    state.jails[1] = state.jails[0];
    state.jail_count = 2;
    assert(!hikaru_state_is_valid(&state));
    state.jail_count = HIKARU_MAX_JAILS + 1;
    assert(!hikaru_state_is_valid(&state));
}

/* When the window in focus goes away, the one before it gets the keyboard,
 * and not the newest, which may have opened just now. */
static void test_focus_after_closing(void) {
    hikaru_state state;
    struct hikaru_change_set changes;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    int views[4], surfaces[4];
    for (int index = 0; index < 4; ++index) {
        const int client = hikaru_state_connect_client(&state);
        surfaces[index] = hikaru_state_create_surface(&state, client);
        assert(hikaru_state_surface_role(&state, surfaces[index], HIKARU_SURFACE_TOPLEVEL, -1));
        views[index] = hikaru_state_manage_view(&state, surfaces[index], &changes);
        assert(views[index] >= 0 && hikaru_state_surface_map(&state, surfaces[index], true, &changes));
    }
    const int order[] = { 1, 0, 2 };
    for (int index = 0; index < 3; ++index) {
        const struct hikaru_action focus = { .type = HIKARU_ACTION_FOCUS_VIEW, .target_id = views[order[index]] };
        assert(hikaru_state_apply_action(&state, &focus, &changes));
    }
    /* Unmapped, as a program does that closes its window itself. */
    assert(hikaru_state_surface_map(&state, surfaces[2], false, &changes));
    assert(state.views[state.focus.view_index].id == views[0]);
    assert(hikaru_state_destroy_surface(&state, surfaces[0], &changes));
    /* That was all Core remembers; any window is better than none. */
    assert(state.focus.view_index >= 0 && state.views[state.focus.view_index].mapped);
    assert(hikaru_state_is_valid(&state));
}

/* What a panel keeps for itself it keeps from every window but a fullscreen
 * one, which has the output. */
static void test_panels_and_arrangements(void) {
    hikaru_state state;
    struct hikaru_change_set changes;
    struct hikaru_view_presentation shown;
    hikaru_state_init(&state);
    state.appearance.gap_outer = 6;
    assert(hikaru_state_add_output(&state, "DP-1", 2560, 1080) && hikaru_state_add_view(&state, "window", 0, 0));
    state.views[0].mapped = true;
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(hikaru_state_set_output_insets(&state, state.outputs[0].id, 48, 0, 10, 0, &changes));
    const int view = state.views[0].id;
    const struct hikaru_action maximize = { .type = HIKARU_ACTION_MAXIMIZE };
    const struct hikaru_action fullscreen = { .type = HIKARU_ACTION_FULLSCREEN };
    assert(hikaru_state_apply_action(&state, &maximize, &changes));
    assert(hikaru_state_view_presentation(&state, view, &shown) && shown.visible);
    assert(shown.geometry.x == 0 && shown.geometry.y == 48 && shown.geometry.width == 2560 && shown.geometry.height == 1022);
    assert(shown.stack_layer == HIKARU_STACK_TILED);
    assert(hikaru_state_apply_action(&state, &fullscreen, &changes));
    assert(hikaru_state_view_presentation(&state, view, &shown) && shown.stack_layer == HIKARU_STACK_FULLSCREEN);
    assert(shown.geometry.y == 0 && shown.geometry.width == 2560 && shown.geometry.height == 1080);
    assert(hikaru_state_apply_action(&state, &fullscreen, &changes));
    state.views[0].arrangement = HIKARU_ARRANGE_TILED;
    state.sheets[0].layout = HIKARU_LAYOUT_FULL;
    assert(hikaru_state_view_presentation(&state, view, &shown) && shown.visible);
    assert(shown.geometry.y == 48 && shown.geometry.width == 2560 && shown.geometry.height == 1022);
}

/* A window from a jail does not pull the focus out of another one, or away
 * from a window of this system. The user moves it. */
static void test_jail_focus(void) {
    hikaru_state state;
    struct hikaru_change_set changes;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    const char *jails[4] = { NULL, "a", "a", "b" };
    int views[4];
    for (int index = 0; index < 4; ++index) {
        const int client = jails[index] == NULL ? hikaru_state_connect_client(&state) :
            hikaru_state_connect_jailed(&state, jails[index]);
        const int surface = hikaru_state_create_surface(&state, client);
        assert(surface >= 0 && hikaru_state_surface_role(&state, surface, HIKARU_SURFACE_TOPLEVEL, -1));
        views[index] = hikaru_state_manage_view(&state, surface, &changes);
        /* Nobody has the focus yet. */
        assert(index > 0 || hikaru_state_view_may_take_focus(&state, views[index]));
        assert(views[index] >= 0 && hikaru_state_surface_map(&state, surface, true, &changes));
    }
    static const bool expected[4][4] = {
        { true, false, false, false }, { true, true, true, false },
        { true, true, true, false }, { true, false, false, true }
    };
    for (int focused = 0; focused < 4; ++focused) {
        const struct hikaru_action focus = { .type = HIKARU_ACTION_FOCUS_VIEW, .target_id = views[focused] };
        assert(hikaru_state_apply_action(&state, &focus, &changes));
        for (int index = 0; index < 4; ++index) {
            assert(hikaru_state_view_may_take_focus(&state, views[index]) == expected[focused][index]);
        }
    }
    assert(!hikaru_state_view_may_take_focus(&state, 999));
    /* An empty desktop is anybody's, as for a window that opens there. */
    const struct hikaru_action away = { .type = HIKARU_ACTION_WORKSPACE, .target_id = 1 };
    assert(state.workspace_count == 1 && hikaru_state_add_workspace(&state, "empty"));
    assert(hikaru_state_ensure_sheets(&state, 1, 1) && hikaru_state_apply_action(&state, &away, &changes));
    assert(state.focus.view_index < 0 && hikaru_state_view_may_take_focus(&state, views[1]));
    /* A locked session names no window in focus, and is nobody's. */
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKING, &changes));
    assert(!hikaru_state_view_may_take_focus(&state, views[1]) && hikaru_state_view_may_take_focus(&state, views[0]));
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_NORMAL, &changes));
    assert(hikaru_state_view_may_take_focus(&state, views[1]));

    /* Copying the screen is nothing for a jail, whatever the setting. */
    const int jailed = state.surfaces[hikaru_state_surface_index_from_id(&state,
        state.views[hikaru_state_view_index_from_id(&state, views[1])].surface_id)].client_id;
    state.security.capture = HIKARU_CAPTURE_ANY;
    assert(!hikaru_state_may_capture(&state, jailed));
    assert(!hikaru_state_grant_capture(&state, jailed));
}

/* Clients of jails may fill half of each table, whichever jail they are from,
 * and nobody but the locker the last places. A launch gives them no focus. */
static void test_client_limits(void) {
    static hikaru_state state;
    struct hikaru_change_set changes;
    hikaru_state_init(&state);
    int jailed = -1, count = 0;
    for (int next; (next = hikaru_state_connect_jailed(&state, count % 2 ? "a" : "b")) >= 0; ++count) jailed = next;
    assert(count == HIKARU_MAX_CLIENTS / 2);
    int surfaces = 0;
    while (hikaru_state_create_surface(&state, jailed) >= 0) surfaces += 1;
    assert(surfaces == HIKARU_MAX_SURFACES / 2);
    int host = -1;
    for (int next; (next = hikaru_state_connect_client(&state)) >= 0; ++count) host = next;
    assert(count == HIKARU_MAX_CLIENTS - HIKARU_LOCKER_CLIENTS && host >= 0);
    while (hikaru_state_create_surface(&state, host) >= 0) surfaces += 1;
    assert(surfaces == HIKARU_MAX_SURFACES - HIKARU_LOCKER_SURFACES);
    const int locker = hikaru_state_connect_locker(&state);
    assert(locker >= 0 && hikaru_state_client_jail(&state, locker) == NULL);
    for (int index = 0; index < HIKARU_LOCKER_SURFACES; ++index) {
        assert(hikaru_state_create_surface(&state, locker) >= 0);
    }
    assert(hikaru_state_create_surface(&state, locker) < 0 && hikaru_state_is_valid(&state));
    /* What a jail gives back it may use again. */
    assert(hikaru_state_disconnect_client(&state, jailed, &changes));
    jailed = hikaru_state_connect_jailed(&state, "a");
    assert(jailed >= 0 && hikaru_state_connect_jailed(&state, "a") < 0);
    assert(hikaru_state_create_surface(&state, jailed) >= 0);

    hikaru_state_init(&state);
    state.launch_focus = 1;
    jailed = hikaru_state_connect_jailed(&state, "a");
    assert(jailed >= 0 && state.launch_focus == 1 &&
        !state.clients[hikaru_state_client_index_from_id(&state, jailed)].focus_on_map);
    host = hikaru_state_connect_client(&state);
    assert(state.launch_focus == 0 && state.clients[hikaru_state_client_index_from_id(&state, host)].focus_on_map);
}

/* Half of the windows is the most that jails may open, too. */
static void test_jail_view_limit(void) {
    static hikaru_state state;
    struct hikaru_change_set changes;
    hikaru_state_init(&state);
    const int jailed = hikaru_state_connect_jailed(&state, "a");
    const int host = hikaru_state_connect_client(&state);
    int views = 0;
    for (;; ++views) {
        const int surface = hikaru_state_create_surface(&state, jailed);
        assert(surface >= 0 && hikaru_state_surface_role(&state, surface, HIKARU_SURFACE_TOPLEVEL, -1));
        if (hikaru_state_manage_view(&state, surface, &changes) < 0) break;
    }
    assert(views == HIKARU_MAX_VIEWS / 2);
    const int surface = hikaru_state_create_surface(&state, host);
    assert(surface >= 0 && hikaru_state_surface_role(&state, surface, HIKARU_SURFACE_TOPLEVEL, -1));
    assert(hikaru_state_manage_view(&state, surface, &changes) >= 0);
}

/* Who may copy the screen: everybody, the clients that were granted it, or
 * nobody. Never while the session is not NORMAL, and never an unknown one. */
static void test_capture_policy(void) {
    hikaru_state state;
    struct hikaru_change_set changes;
    hikaru_state_init(&state);
    const int plain = hikaru_state_connect_client(&state);
    const int chosen = hikaru_state_connect_client(&state);
    assert(plain >= 0 && chosen >= 0 && state.security.capture == HIKARU_CAPTURE_ANY);
    assert(hikaru_state_may_capture(&state, plain) && hikaru_state_may_capture(&state, chosen));
    assert(!hikaru_state_may_capture(&state, -1) && !hikaru_state_may_capture(&state, 99));
    state.security.capture = HIKARU_CAPTURE_COMMANDS;
    assert(hikaru_state_is_valid(&state));
    assert(!hikaru_state_may_capture(&state, plain) && !hikaru_state_may_capture(&state, chosen));
    assert(hikaru_state_grant_capture(&state, chosen) && !hikaru_state_grant_capture(&state, 99));
    assert(!hikaru_state_may_capture(&state, plain) && hikaru_state_may_capture(&state, chosen));
    state.security.capture = HIKARU_CAPTURE_OFF;
    assert(!hikaru_state_may_capture(&state, plain) && !hikaru_state_may_capture(&state, chosen));

    state.security.capture = HIKARU_CAPTURE_COMMANDS;
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKING, &changes));
    assert(!hikaru_state_may_capture(&state, chosen));
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKED, &changes));
    assert(!hikaru_state_may_capture(&state, chosen));
    state.security.capture = HIKARU_CAPTURE_ANY;
    assert(!hikaru_state_may_capture(&state, chosen));
    state.security.capture = HIKARU_CAPTURE_COMMANDS;
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_UNLOCKING, &changes));
    assert(!hikaru_state_may_capture(&state, chosen));
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_NORMAL, &changes));
    assert(hikaru_state_may_capture(&state, chosen));

    /* The grant goes with the client. */
    assert(hikaru_state_disconnect_client(&state, chosen, &changes));
    assert(!hikaru_state_may_capture(&state, chosen));
    const int next = hikaru_state_connect_client(&state);
    assert(next >= 0 && !hikaru_state_may_capture(&state, next));
    state.security.capture = (enum hikaru_capture_policy)3;
    assert(!hikaru_state_is_valid(&state) && !hikaru_state_may_capture(&state, plain));
}

/* When a session without input is to lock. Times are milliseconds of a clock
 * that only goes forward. */
static void test_idle_lock_delay(void) {
    hikaru_state state;
    struct hikaru_change_set changes;
    hikaru_state_init(&state);
    hikaru_state_note_input(&state, 1000);
    assert(hikaru_state_idle_lock_delay(&state, 1000) == -1);
    state.idle.lock_after = 300;
    state.idle.lock_limit = 3600;
    assert(hikaru_state_is_valid(&state));
    assert(hikaru_state_idle_lock_delay(&state, 1000) == 300000);
    assert(hikaru_state_idle_lock_delay(&state, 200000) == 101000);
    assert(hikaru_state_idle_lock_delay(&state, 301000) == 0);
    assert(hikaru_state_idle_lock_delay(&state, 90000000) == 0);
    hikaru_state_note_input(&state, 200000);
    assert(hikaru_state_idle_lock_delay(&state, 301000) == 199000);

    /* A film: a window in sight asks to keep the screen awake. */
    assert(hikaru_state_set_idle_inhibited(&state, true, 250000));
    assert(!hikaru_state_set_idle_inhibited(&state, true, 260000));
    assert(hikaru_state_idle_lock_delay(&state, 600000) == 200000 + 3600000 - 600000);
    /* It ends, and the wait starts there, not at the last input. */
    assert(hikaru_state_set_idle_inhibited(&state, false, 2000000));
    assert(hikaru_state_idle_lock_delay(&state, 2000000) == 300000);
    /* Nobody was there for the limit: no window stretches it. */
    assert(hikaru_state_set_idle_inhibited(&state, true, 2100000));
    assert(hikaru_state_set_idle_inhibited(&state, false, 3700000));
    assert(hikaru_state_idle_lock_delay(&state, 3700000) == 100000);
    assert(hikaru_state_set_idle_inhibited(&state, true, 3700001));
    assert(hikaru_state_idle_lock_delay(&state, 3800000) == 0);
    /* Without a limit it may hold the lock off for good. */
    state.idle.lock_limit = 0;
    assert(hikaru_state_is_valid(&state));
    assert(hikaru_state_idle_lock_delay(&state, 90000000) == -1);
    assert(hikaru_state_set_idle_inhibited(&state, false, 90000000));
    assert(hikaru_state_idle_lock_delay(&state, 90000000) == 300000);

    /* Locked, or on the way there, it is nothing to wait for. */
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKING, &changes));
    assert(hikaru_state_idle_lock_delay(&state, 99000000) == -1);
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKED, &changes));
    assert(hikaru_state_idle_lock_delay(&state, 99000000) == -1);

    state.idle.lock_limit = 299;
    assert(!hikaru_state_is_valid(&state));
    state.idle.lock_limit = 300;
    assert(hikaru_state_is_valid(&state));
    state.idle.lock_after = -1;
    assert(!hikaru_state_is_valid(&state));
}

/* Plain hotplug while locked: the focused output goes, another takes over,
 * a new one comes. Core must not name a focused window until the unlock. */
static void test_hotplug_while_locked(void) {
    hikaru_state state;
    struct hikaru_change_set changes;
    three_outputs(&state);
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKING, &changes));
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKED, &changes));
    assert(hikaru_state_destroy_output(&state, 1));
    assert(state.focus.view_index == -1);
    assert(hikaru_state_destroy_output(&state, 1));
    assert(hikaru_state_destroy_output(&state, 0));
    assert(state.focus.view_index == -1);
    assert(hikaru_state_add_output(&state, "DP-3", 1920, 1080));
    assert(state.focus.view_index == -1);
    for (int index = 0; index < state.view_count; ++index) {
        assert(!state.views[index].focused);
    }
    assert(hikaru_state_is_valid(&state));
}

static void test_floating_geometry_contract(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    state.appearance.border_px = 2;
    assert(hikaru_state_add_view(&state, "term", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    struct hikaru_view_presentation tiled;
    assert(hikaru_state_view_presentation(&state, state.views[0].id, &tiled));
    assert(tiled.visible && tiled.geometry.width == 800 && tiled.geometry.height == 600);
    assert(state.views[0].arrangement == HIKARU_ARRANGE_TILED);
    struct hikaru_change_set changes;
    struct hikaru_action action = { .type = HIKARU_ACTION_TOGGLE_FLOAT };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[0].arrangement == HIKARU_ARRANGE_FLOATING);
    assert(state.views[0].floating_valid);
    assert(state.views[0].width == 800 && state.views[0].height == 600);
    const int inset = hikaru_border_inset(&state, 800, 600);
    assert(inset == 2);
    for (int cycle = 0; cycle < 5; ++cycle) {
        assert(hikaru_state_view_commit_content(&state, state.views[0].id,
            800 - inset * 2, 600 - inset * 2, 0, 0, 0, 0, &changes));
        assert(state.views[0].width == 800 && state.views[0].height == 600);
        struct hikaru_view_presentation again;
        assert(hikaru_state_view_presentation(&state, state.views[0].id, &again));
        assert(again.geometry.width == 800 && again.geometry.height == 600);
        assert(again.geometry.x == tiled.geometry.x && again.geometry.y == tiled.geometry.y);
    }
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[0].arrangement == HIKARU_ARRANGE_TILED);
    assert(state.views[0].width == 800 && state.views[0].height == 600);
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[0].arrangement == HIKARU_ARRANGE_FLOATING);
    assert(state.views[0].width == 800 && state.views[0].height == 600);

    state.appearance.border_px = 0;
    assert(hikaru_border_inset(&state, 800, 600) == 0);
    for (int cycle = 0; cycle < 5; ++cycle) {
        assert(hikaru_state_view_commit_content(&state, state.views[0].id, 796, 596, 0, 0, 0, 0, &changes));
        assert(state.views[0].width == 800 && state.views[0].height == 600);
    }
    state.appearance.border_px = 2;
    state.views[0].width = 400;
    state.views[0].height = 300;
    assert(hikaru_state_view_commit_content(&state, state.views[0].id, 200, 200, 500, 400, 0, 0, &changes));
    assert(state.views[0].width == 504 && state.views[0].height == 404);
    assert(hikaru_state_view_commit_content(&state, state.views[0].id, 200, 200, 500, 400, 0, 0, &changes));
    assert(state.views[0].width == 504 && state.views[0].height == 404);
    assert(hikaru_border_inset(&state, 3, 3) == 0);
}

static void test_adaptive_grid_and_sheet_switch(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(state.sheets[0].layout == HIKARU_LAYOUT_GRID);
    assert(hikaru_state_add_output(&state, "eDP-1", 1920, 1080));
    const int counts[] = {1, 2, 3, 4, 5, 6, 8, 12};
    for (int sample = 0; sample < 8; ++sample) {
        hikaru_state grid;
        hikaru_state_init(&grid);
        assert(hikaru_state_add_output(&grid, "eDP-1", 1920, 1080));
        for (int view = 0; view < counts[sample]; ++view) {
            char title[16];
            assert(snprintf(title, sizeof(title), "v%d", view) > 0);
            assert(hikaru_state_add_view(&grid, title, 0, 0));
        }
        assert(hikaru_state_set_focus(&grid, 0, 0, 0));
        assert_visible_tiles(&grid, counts[sample]);
        struct hikaru_view_presentation first, again;
        assert(hikaru_state_view_presentation(&grid, grid.views[0].id, &first));
        assert(hikaru_state_view_presentation(&grid, grid.views[0].id, &again));
        assert(first.geometry.x == again.geometry.x && first.geometry.y == again.geometry.y &&
            first.geometry.width == again.geometry.width && first.geometry.height == again.geometry.height);
        if (counts[sample] == 1) {
            assert(grid.views[0].arrangement == HIKARU_ARRANGE_TILED);
            assert(first.geometry.x == 0 && first.geometry.y == 0);
            assert(first.geometry.width == 1920 && first.geometry.height == 1080);
        }
        if (counts[sample] == 2) {
            struct hikaru_view_presentation second;
            assert(hikaru_state_view_presentation(&grid, grid.views[1].id, &second));
            assert(first.geometry.y == second.geometry.y);
            assert(second.geometry.x > first.geometry.x);
        }
        if (counts[sample] == 4) {
            struct hikaru_view_presentation third;
            assert(hikaru_state_view_presentation(&grid, grid.views[2].id, &third));
            assert(third.geometry.y > first.geometry.y);
            assert(first.geometry.width == 960 && first.geometry.height == 540);
        }
    }

    hikaru_state portrait;
    hikaru_state_init(&portrait);
    assert(hikaru_state_add_output(&portrait, "eDP-1", 1080, 1920));
    assert(hikaru_state_add_view(&portrait, "a", 0, 0));
    assert(hikaru_state_add_view(&portrait, "b", 0, 0));
    assert(hikaru_state_set_focus(&portrait, 0, 0, 0));
    struct hikaru_view_presentation top, bottom;
    assert(hikaru_state_view_presentation(&portrait, portrait.views[0].id, &top));
    assert(hikaru_state_view_presentation(&portrait, portrait.views[1].id, &bottom));
    assert(top.geometry.x == bottom.geometry.x);
    assert(bottom.geometry.y > top.geometry.y);
    assert_visible_tiles(&portrait, 2);

    hikaru_state narrow;
    hikaru_state_init(&narrow);
    assert(hikaru_state_add_output(&narrow, "eDP-1", 180, 900));
    for (int view = 0; view < 4; ++view) {
        char title[16];
        assert(snprintf(title, sizeof(title), "n%d", view) > 0);
        assert(hikaru_state_add_view(&narrow, title, 0, 0));
    }
    assert(hikaru_state_set_focus(&narrow, 0, 0, 0));
    assert_visible_tiles(&narrow, 4);

    hikaru_state short_output;
    hikaru_state_init(&short_output);
    assert(hikaru_state_add_output(&short_output, "eDP-1", 1920, 120));
    for (int view = 0; view < 3; ++view) {
        char title[16];
        assert(snprintf(title, sizeof(title), "s%d", view) > 0);
        assert(hikaru_state_add_view(&short_output, title, 0, 0));
    }
    assert(hikaru_state_set_focus(&short_output, 0, 0, 0));
    assert_visible_tiles(&short_output, 3);

    hikaru_state overflow;
    hikaru_state_init(&overflow);
    assert(hikaru_state_add_output(&overflow, "eDP-1", 200, 180));
    for (int view = 0; view < 6; ++view) {
        char title[16];
        assert(snprintf(title, sizeof(title), "o%d", view) > 0);
        assert(hikaru_state_add_view(&overflow, title, 0, 0));
    }
    assert(hikaru_state_set_focus(&overflow, 0, 0, 0));
    assert_visible_tiles(&overflow, 1);
    struct hikaru_change_set changes;
    struct hikaru_action next = { .type = HIKARU_ACTION_FOCUS_NEXT };
    for (int step = 0; step < 5; ++step) {
        assert(hikaru_state_apply_action(&overflow, &next, &changes));
        assert_visible_tiles(&overflow, 1);
        struct hikaru_view_presentation focused;
        assert(hikaru_state_view_presentation(&overflow, overflow.views[overflow.focus.view_index].id, &focused));
        assert(focused.visible);
    }
    assert(overflow.focus.view_index == 5);

    hikaru_state gapped;
    hikaru_state_init(&gapped);
    assert(hikaru_state_add_output(&gapped, "eDP-1", 800, 600));
    gapped.appearance.gap_outer = 40;
    gapped.appearance.gap_inner = 100;
    assert(hikaru_state_set_output_insets(&gapped, gapped.outputs[0].id, 20, 0, 0, 10, &changes));
    for (int view = 0; view < 4; ++view) {
        char title[16];
        assert(snprintf(title, sizeof(title), "g%d", view) > 0);
        assert(hikaru_state_add_view(&gapped, title, 0, 0));
    }
    assert(hikaru_state_set_focus(&gapped, 0, 0, 0));
    assert_visible_tiles(&gapped, 4);

    hikaru_state mixed;
    hikaru_state_init(&mixed);
    assert(hikaru_state_add_output(&mixed, "eDP-1", 1920, 1080));
    assert(hikaru_state_add_view(&mixed, "tiled-a", 0, 0));
    assert(hikaru_state_add_view(&mixed, "tiled-b", 0, 0));
    assert(hikaru_state_add_view(&mixed, "float", 0, 0));
    assert(hikaru_state_view_float(&mixed, mixed.views[2].id, 30, 40, 320, 240, &changes));
    assert(hikaru_state_set_focus(&mixed, 0, 0, 0));
    assert_visible_tiles(&mixed, 2);
    struct hikaru_view_presentation floating;
    assert(hikaru_state_view_presentation(&mixed, mixed.views[2].id, &floating));
    assert(floating.visible && floating.geometry.width == 320 && floating.geometry.height == 240);

    assert(hikaru_state_set_focus(&mixed, 0, 0, 0));
    struct hikaru_action fullscreen = { .type = HIKARU_ACTION_FULLSCREEN };
    assert(hikaru_state_apply_action(&mixed, &fullscreen, &changes));
    assert(mixed.views[0].arrangement == HIKARU_ARRANGE_FULLSCREEN);
    struct hikaru_view_presentation full;
    assert(hikaru_state_view_presentation(&mixed, mixed.views[0].id, &full));
    assert(full.geometry.width == 1920 && full.geometry.height == 1080);
    assert(hikaru_state_apply_action(&mixed, &fullscreen, &changes));
    assert(mixed.views[0].arrangement == HIKARU_ARRANGE_TILED);
    assert_visible_tiles(&mixed, 2);

    struct hikaru_action maximize = { .type = HIKARU_ACTION_MAXIMIZE };
    assert(hikaru_state_apply_action(&mixed, &maximize, &changes));
    assert(mixed.views[0].arrangement == HIKARU_ARRANGE_MAXIMIZED);
    assert(hikaru_state_apply_action(&mixed, &maximize, &changes));
    assert(mixed.views[0].arrangement == HIKARU_ARRANGE_TILED);

    const int removed = mixed.views[0].id;
    assert(hikaru_state_destroy_view(&mixed, 0));
    assert(hikaru_state_view_index_from_id(&mixed, removed) < 0);
    assert(hikaru_state_is_valid(&mixed));
    assert_visible_tiles(&mixed, 1);

    hikaru_state sheets;
    hikaru_state_init(&sheets);
    assert(hikaru_state_add_output(&sheets, "eDP-1", 1920, 1080));
    assert(hikaru_state_ensure_sheets(&sheets, 0, 2));
    assert(hikaru_state_add_view(&sheets, "sheet-a", 0, 0));
    assert(hikaru_state_add_view(&sheets, "sheet-b", 0, 1));
    assert(hikaru_state_set_focus(&sheets, 0, 0, 0));
    struct hikaru_view_presentation before;
    assert(hikaru_state_view_presentation(&sheets, sheets.views[0].id, &before));
    const int saved_width = sheets.views[0].width;
    const int saved_x = sheets.views[0].floating_x;
    struct hikaru_box output_before;
    assert(hikaru_state_output_geometry(&sheets, sheets.outputs[0].id, &output_before));
    struct hikaru_action sheet = { .type = HIKARU_ACTION_SHEET, .target_id = 1 };
    assert(hikaru_state_apply_action(&sheets, &sheet, &changes));
    struct hikaru_view_presentation hidden;
    assert(hikaru_state_view_presentation(&sheets, sheets.views[0].id, &hidden));
    assert(!hidden.visible);
    assert(sheets.views[0].width == saved_width && sheets.views[0].floating_x == saved_x);
    struct hikaru_view_presentation shown;
    assert(hikaru_state_view_presentation(&sheets, sheets.views[1].id, &shown));
    assert(shown.visible && shown.geometry.x == before.geometry.x && shown.geometry.width == before.geometry.width);
    struct hikaru_box output_after;
    assert(hikaru_state_output_geometry(&sheets, sheets.outputs[0].id, &output_after));
    assert(output_after.x == output_before.x && output_after.y == output_before.y);
    sheet.target_id = 0;
    assert(hikaru_state_apply_action(&sheets, &sheet, &changes));
    struct hikaru_view_presentation restored;
    assert(hikaru_state_view_presentation(&sheets, sheets.views[0].id, &restored));
    assert(restored.visible && restored.geometry.x == before.geometry.x &&
        restored.geometry.width == before.geometry.width && restored.geometry.height == before.geometry.height);
    sheet.target_id = 1;
    assert(hikaru_state_apply_action(&sheets, &sheet, &changes));
    struct hikaru_action move = { .type = HIKARU_ACTION_MOVE_SHEET, .target_id = 0 };
    assert(hikaru_state_set_focus(&sheets, 0, 1, 1));
    assert(hikaru_state_apply_action(&sheets, &move, &changes));
    assert(sheets.views[1].sheet_index == 0);
    assert(hikaru_state_view_presentation(&sheets, sheets.views[1].id, &shown));
    assert(shown.visible);

    hikaru_state workspaces;
    hikaru_state_init(&workspaces);
    assert(hikaru_state_add_workspace(&workspaces, "research"));
    assert(hikaru_state_add_sheet(&workspaces, 1, "notes"));
    assert(hikaru_state_add_output(&workspaces, "eDP-1", 1920, 1080));
    assert(hikaru_state_add_view(&workspaces, "home", 0, 0));
    assert(hikaru_state_add_view(&workspaces, "notes", 1, 1));
    assert(hikaru_state_set_focus(&workspaces, 0, 0, 0));
    const int home_width = workspaces.views[0].width;
    struct hikaru_action workspace = { .type = HIKARU_ACTION_WORKSPACE, .target_id = 1 };
    assert(hikaru_state_apply_action(&workspaces, &workspace, &changes));
    assert(workspaces.focus.workspace_index == 1);
    assert(workspaces.views[0].width == home_width);
    struct hikaru_view_presentation home;
    assert(hikaru_state_view_presentation(&workspaces, workspaces.views[0].id, &home));
    assert(!home.visible);
    workspace.target_id = 0;
    assert(hikaru_state_apply_action(&workspaces, &workspace, &changes));
    assert(hikaru_state_view_presentation(&workspaces, workspaces.views[0].id, &home));
    assert(home.visible && home.geometry.width == 1920);

    struct hikaru_output_config scaled = {
        .width = 1920, .height = 1080, .scale = 2.0f, .enabled = true
    };
    assert(hikaru_state_view_float(&workspaces, workspaces.views[0].id, 20, 20, 400, 300, &changes));
    assert(hikaru_state_prepare_output(&workspaces, workspaces.outputs[0].id, &scaled, &changes));
    assert(hikaru_state_finish_output(&workspaces, &changes, true));
    assert(workspaces.views[0].width == 400 && workspaces.views[0].height == 300);
    struct hikaru_box logical;
    assert(hikaru_state_output_geometry(&workspaces, workspaces.outputs[0].id, &logical));
    assert(logical.width == 960 && logical.height == 540);
    struct hikaru_view_presentation scaled_view;
    assert(hikaru_state_view_presentation(&workspaces, workspaces.views[0].id, &scaled_view));
    assert(scaled_view.geometry.width == 400 && scaled_view.geometry.height == 300);

    assert(hikaru_state_configure_output(&workspaces, 0, 1280, 720));
    assert(hikaru_state_is_valid(&workspaces));
    assert(hikaru_state_destroy_output(&workspaces, 0));
    assert(workspaces.view_count == 2);
    assert(hikaru_state_view_presentation(&workspaces, workspaces.views[0].id, &home));
    assert(!home.visible);

    struct hikaru_action resize = { .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_RESIZE };
    hikaru_state columns;
    hikaru_state_init(&columns);
    assert(hikaru_state_add_output(&columns, "eDP-1", 1920, 1080));
    assert(hikaru_state_add_view(&columns, "a", 0, 0));
    assert(hikaru_state_add_view(&columns, "b", 0, 0));
    assert(hikaru_state_set_focus(&columns, 0, 0, 0));
    assert(hikaru_state_apply_action(&columns, &resize, &changes));
    struct hikaru_action symbol = { .type = HIKARU_ACTION_MODE_SYMBOL, .target_id = 'l' };
    assert(hikaru_state_apply_action(&columns, &symbol, &changes));
    struct hikaru_view_presentation grown;
    struct hikaru_view_presentation neighbor;
    assert(hikaru_state_view_presentation(&columns, columns.views[0].id, &grown));
    assert(hikaru_state_view_presentation(&columns, columns.views[1].id, &neighbor));
    assert(columns.views[0].arrangement == HIKARU_ARRANGE_TILED);
    assert(columns.views[1].arrangement == HIKARU_ARRANGE_TILED);
    assert(grown.geometry.width == 970 && neighbor.geometry.width == 950);
    assert(grown.geometry.height == 1080 && neighbor.geometry.height == 1080);
    assert(grown.geometry.x + grown.geometry.width <= neighbor.geometry.x);

    hikaru_state rows;
    hikaru_state_init(&rows);
    assert(hikaru_state_add_output(&rows, "eDP-1", 1920, 1080));
    assert(hikaru_state_add_view(&rows, "a", 0, 0));
    assert(hikaru_state_add_view(&rows, "b", 0, 0));
    assert(hikaru_state_add_view(&rows, "c", 0, 0));
    assert(hikaru_state_add_view(&rows, "d", 0, 0));
    assert(hikaru_state_set_focus(&rows, 0, 0, 0));
    assert(hikaru_state_apply_action(&rows, &resize, &changes));
    symbol.target_id = 'j';
    assert(hikaru_state_apply_action(&rows, &symbol, &changes));
    struct hikaru_view_presentation upper;
    struct hikaru_view_presentation lower;
    assert(hikaru_state_view_presentation(&rows, rows.views[0].id, &upper));
    assert(hikaru_state_view_presentation(&rows, rows.views[2].id, &lower));
    assert(rows.views[0].arrangement == HIKARU_ARRANGE_TILED);
    assert(rows.views[2].arrangement == HIKARU_ARRANGE_TILED);
    assert(upper.geometry.height == 550 && lower.geometry.height == 530);
    assert(upper.geometry.width == 960 && lower.geometry.width == 960);
    assert(upper.geometry.y + upper.geometry.height <= lower.geometry.y);

    hikaru_state alone;
    hikaru_state_init(&alone);
    assert(hikaru_state_add_output(&alone, "eDP-1", 1920, 1080));
    assert(hikaru_state_add_view(&alone, "only", 0, 0));
    assert(hikaru_state_set_focus(&alone, 0, 0, 0));
    assert(hikaru_state_apply_action(&alone, &resize, &changes));
    symbol.target_id = 'h';
    assert(hikaru_state_apply_action(&alone, &symbol, &changes));
    struct hikaru_view_presentation shrunk;
    assert(hikaru_state_view_presentation(&alone, alone.views[0].id, &shrunk));
    assert(alone.views[0].arrangement == HIKARU_ARRANGE_FLOATING);
    assert(shrunk.geometry.width == 1910 && shrunk.geometry.height == 1080);
    assert(shrunk.geometry.x == 0 && shrunk.geometry.y == 0);
    (void)state;
}

static void test_portrait_and_multi_output_focus(void) {
    hikaru_state state;
    hikaru_state_init(&state);
    assert(hikaru_state_add_workspace(&state, "external"));
    assert(hikaru_state_add_sheet(&state, 1, "portrait"));
    assert(hikaru_state_add_output(&state, "eDP-1", 1920, 1080));
    assert(hikaru_state_add_output(&state, "DP-1", 1920, 1080));
    assert(state.outputs[0].workspace_index == 0);
    assert(state.outputs[1].workspace_index == 1);
    struct hikaru_output_config portrait = {
        .width = 1920, .height = 1080, .refresh_mhz = 0, .scale = 1.0f,
        .transform = HIKARU_TRANSFORM_90, .enabled = true
    };
    struct hikaru_change_set changes;
    assert(hikaru_state_prepare_output(&state, state.outputs[1].id, &portrait, &changes));
    assert(hikaru_state_finish_output(&state, &changes, true));
    struct hikaru_box geometry;
    assert(hikaru_state_output_geometry(&state, state.outputs[1].id, &geometry));
    assert(geometry.x == 1920 && geometry.y == 0);
    assert(geometry.width == 1080 && geometry.height == 1920);
    assert(hikaru_state_add_view(&state, "home", 0, 0));
    assert(hikaru_state_add_view(&state, "upper", 1, 1));
    assert(hikaru_state_add_view(&state, "lower", 1, 1));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    struct hikaru_view_presentation upper;
    struct hikaru_view_presentation lower;
    assert(hikaru_state_view_presentation(&state, state.views[1].id, &upper));
    assert(hikaru_state_view_presentation(&state, state.views[2].id, &lower));
    assert(upper.visible && lower.visible);
    assert(upper.geometry.x == 1920 && lower.geometry.x == 1920);
    assert(upper.geometry.width == 1080 && lower.geometry.width == 1080);
    assert(upper.geometry.height == 960 && lower.geometry.height == 960);
    assert(upper.geometry.y + upper.geometry.height <= lower.geometry.y);
    assert(lower.geometry.y + lower.geometry.height <= 1920);

    struct hikaru_action down = { .type = HIKARU_ACTION_FOCUS_DIR, .target_id = HIKARU_DIR_DOWN };
    assert(!hikaru_state_apply_action(&state, &down, &changes));
    assert(state.focus.output_id == state.outputs[0].id);
    struct hikaru_action right = { .type = HIKARU_ACTION_FOCUS_DIR, .target_id = HIKARU_DIR_RIGHT };
    assert(hikaru_state_apply_action(&state, &right, &changes));
    assert(state.focus.view_index == 1);
    assert(state.focus.workspace_index == 1);
    assert(state.focus.output_id == state.outputs[1].id);
    assert(state.outputs[0].workspace_index == 0);
    assert(state.outputs[1].workspace_index == 1);
    assert(hikaru_state_apply_action(&state, &down, &changes));
    assert(state.focus.view_index == 2 && state.focus.output_id == state.outputs[1].id);
    struct hikaru_action left = { .type = HIKARU_ACTION_FOCUS_DIR, .target_id = HIKARU_DIR_LEFT };
    assert(hikaru_state_apply_action(&state, &left, &changes));
    assert(state.focus.view_index == 0 && state.focus.output_id == state.outputs[0].id);
    assert(state.outputs[0].workspace_index == 0 && state.outputs[1].workspace_index == 1);

    struct hikaru_action pointer = { .type = HIKARU_ACTION_POINTER_MOVE, .x = 1930, .y = 10 };
    assert(hikaru_state_apply_action(&state, &pointer, &changes));
    assert(state.focus.output_id == state.outputs[1].id);
    assert(state.focus.workspace_index == 1);
    assert(state.outputs[0].workspace_index == 0);
    assert(state.outputs[1].workspace_index == 1);
    struct hikaru_action workspace = { .type = HIKARU_ACTION_WORKSPACE, .target_id = 0 };
    assert(hikaru_state_apply_action(&state, &workspace, &changes));
    assert(state.focus.output_id == state.outputs[0].id);
    assert(state.focus.workspace_index == 0);
    assert(state.outputs[0].workspace_index == 0);
    assert(state.outputs[1].workspace_index == 1);
    assert(state.input.pointer_x < 1920);
    workspace.target_id = 1;
    assert(hikaru_state_apply_action(&state, &workspace, &changes));
    assert(state.focus.output_id == state.outputs[1].id);
    assert(state.outputs[0].workspace_index == 0);
    assert(state.outputs[1].workspace_index == 1);
    assert(state.input.pointer_x >= 1920);

    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKING, &changes));
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKED, &changes));
    const int locked_output = state.focus.output_id;
    pointer.x = 100;
    pointer.y = 100;
    assert(hikaru_state_apply_action(&state, &pointer, &changes));
    assert(state.focus.output_id == locked_output);
    assert(state.lock == HIKARU_LOCK_LOCKED);
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_UNLOCKING, &changes));
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_NORMAL, &changes));

    hikaru_state one;
    hikaru_state_init(&one);
    assert(hikaru_state_add_workspace(&one, "research"));
    assert(hikaru_state_add_sheet(&one, 1, "notes"));
    assert(hikaru_state_add_output(&one, "eDP-1", 1920, 1080));
    assert(hikaru_state_add_view(&one, "home", 0, 0));
    assert(hikaru_state_add_view(&one, "notes", 1, 1));
    assert(hikaru_state_set_focus(&one, 0, 0, 0));
    workspace.target_id = 1;
    assert(hikaru_state_apply_action(&one, &workspace, &changes));
    assert(one.outputs[0].workspace_index == 1);
    assert(one.focus.workspace_index == 1);
    workspace.target_id = 0;
    assert(hikaru_state_apply_action(&one, &workspace, &changes));
    assert(one.outputs[0].workspace_index == 0);

    hikaru_state disabled;
    hikaru_state_init(&disabled);
    assert(hikaru_state_add_workspace(&disabled, "external"));
    assert(hikaru_state_add_sheet(&disabled, 1, "notes"));
    assert(hikaru_state_add_output(&disabled, "eDP-1", 800, 600));
    assert(hikaru_state_add_output(&disabled, "DP-1", 800, 600));
    assert(hikaru_state_add_view(&disabled, "home", 0, 0));
    assert(hikaru_state_add_view(&disabled, "notes", 1, 1));
    assert(hikaru_state_set_focus(&disabled, 0, 0, 0));
    assert(hikaru_state_disable_output(&disabled, 1));
    assert(disabled.outputs[0].workspace_index == 0);
    workspace.target_id = 1;
    assert(hikaru_state_apply_action(&disabled, &workspace, &changes));
    assert(disabled.outputs[0].workspace_index == 1);
    assert(disabled.focus.output_id == disabled.outputs[0].id);

    hikaru_state stacked;
    hikaru_state_init(&stacked);
    assert(hikaru_state_add_workspace(&stacked, "below"));
    assert(hikaru_state_add_sheet(&stacked, 1, "lower"));
    assert(hikaru_state_add_output(&stacked, "eDP-1", 1920, 1080));
    assert(hikaru_state_add_output(&stacked, "DP-1", 1920, 1080));
    struct hikaru_output_config below = {
        .width = 1920, .height = 1080, .refresh_mhz = 0, .scale = 1.0f,
        .enabled = true, .x = 0, .y = 1080, .custom_position = true
    };
    assert(hikaru_state_prepare_output(&stacked, stacked.outputs[1].id, &below, &changes));
    assert(changes.flags == HIKARU_CHANGE_OUTPUT_LAYOUT);
    assert(hikaru_state_output_geometry(&stacked, stacked.outputs[1].id, &geometry));
    assert(geometry.x == 0 && geometry.y == 1080);
    assert(hikaru_state_add_view(&stacked, "home", 0, 0));
    assert(hikaru_state_add_view(&stacked, "lower", 1, 1));
    assert(hikaru_state_set_focus(&stacked, 0, 0, 0));
    assert(hikaru_state_apply_action(&stacked, &down, &changes));
    assert(stacked.focus.workspace_index == 1);
    assert(stacked.focus.output_id == stacked.outputs[1].id);
    assert(stacked.outputs[0].workspace_index == 0);
    assert(stacked.outputs[1].workspace_index == 1);
    struct hikaru_action up = { .type = HIKARU_ACTION_FOCUS_DIR, .target_id = HIKARU_DIR_UP };
    assert(hikaru_state_apply_action(&stacked, &up, &changes));
    assert(stacked.focus.workspace_index == 0);
    assert(stacked.focus.output_id == stacked.outputs[0].id);
    assert(stacked.outputs[1].workspace_index == 1);
    assert(hikaru_state_is_valid(&state));
    assert(hikaru_state_is_valid(&one));
    assert(hikaru_state_is_valid(&disabled));
    assert(hikaru_state_is_valid(&stacked));
}

static void test_ultrawide_grid(void) {
    struct hikaru_change_set changes;
    struct hikaru_view_presentation first;
    struct hikaru_view_presentation second;
    hikaru_state wide;
    hikaru_state pair;
    hikaru_state five;
    hikaru_state qhd;
    hikaru_state superwide;
    hikaru_state band;

    hikaru_state_init(&wide);
    assert(hikaru_state_add_output(&wide, "DP-1", 3440, 1440));
    assert(hikaru_state_add_view(&wide, "editor", 0, 0));
    assert(hikaru_state_set_focus(&wide, 0, 0, 0));
    assert(hikaru_state_view_presentation(&wide, wide.views[0].id, &first));
    assert(wide.views[0].arrangement == HIKARU_ARRANGE_TILED);
    assert(first.visible);
    assert(first.geometry.width == 1440 * 16 / 9);
    assert(first.geometry.height == 1440);
    assert(first.geometry.x == (3440 - first.geometry.width) / 2);
    assert(first.geometry.y == 0);
    /* Every shown window is tiled on all edges, so clients draw square
     * corners and no shadows, even the centered column (ADR 0018). */
    assert(first.tiled_edges == (HIKARU_EDGE_TOP | HIKARU_EDGE_BOTTOM | HIKARU_EDGE_LEFT | HIKARU_EDGE_RIGHT));

    struct hikaru_action fullscreen = { .type = HIKARU_ACTION_FULLSCREEN };
    assert(hikaru_state_apply_action(&wide, &fullscreen, &changes));
    assert(hikaru_state_view_presentation(&wide, wide.views[0].id, &first));
    assert(first.geometry.x == 0 && first.geometry.width == 3440 && first.geometry.height == 1440);
    assert(hikaru_state_apply_action(&wide, &fullscreen, &changes));
    assert(hikaru_state_view_presentation(&wide, wide.views[0].id, &first));
    assert(first.geometry.width == 2560 && first.geometry.x == 440);

    struct hikaru_action maximize = { .type = HIKARU_ACTION_MAXIMIZE };
    assert(hikaru_state_apply_action(&wide, &maximize, &changes));
    assert(hikaru_state_view_presentation(&wide, wide.views[0].id, &first));
    assert(first.geometry.width == 3440 && first.geometry.x == 0);
    assert(hikaru_state_apply_action(&wide, &maximize, &changes));
    assert(wide.views[0].arrangement == HIKARU_ARRANGE_TILED);

    struct hikaru_action resize = { .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_RESIZE };
    struct hikaru_action symbol = { .type = HIKARU_ACTION_MODE_SYMBOL, .target_id = 'l' };
    assert(hikaru_state_apply_action(&wide, &resize, &changes));
    assert(hikaru_state_apply_action(&wide, &symbol, &changes));
    assert(wide.views[0].arrangement == HIKARU_ARRANGE_FLOATING);
    assert(wide.views[0].width == 2560 + 10);

    hikaru_state_init(&pair);
    assert(hikaru_state_add_output(&pair, "DP-1", 3440, 1440));
    assert(hikaru_state_add_view(&pair, "a", 0, 0));
    assert(hikaru_state_add_view(&pair, "b", 0, 0));
    assert(hikaru_state_set_focus(&pair, 0, 0, 0));
    assert(hikaru_state_view_presentation(&pair, pair.views[0].id, &first));
    assert(hikaru_state_view_presentation(&pair, pair.views[1].id, &second));
    assert(first.geometry.y == second.geometry.y);
    assert(first.geometry.height == 1440 && second.geometry.height == 1440);
    assert(second.geometry.x == first.geometry.x + first.geometry.width);
    assert(first.geometry.width + second.geometry.width == 3440);

    hikaru_state_init(&five);
    assert(hikaru_state_add_output(&five, "DP-1", 3440, 1440));
    for (int view = 0; view < 5; ++view) {
        char title[16];
        assert(snprintf(title, sizeof(title), "u%d", view) > 0);
        assert(hikaru_state_add_view(&five, title, 0, 0));
    }
    assert(hikaru_state_set_focus(&five, 0, 0, 0));
    assert_visible_tiles(&five, 5);
    assert(hikaru_state_view_presentation(&five, five.views[0].id, &first));
    assert(hikaru_state_view_presentation(&five, five.views[3].id, &second));
    assert(first.geometry.height < 1440);
    assert(first.geometry.height * 2 == 1440);
    assert(second.geometry.y == first.geometry.y + first.geometry.height);
    assert(first.geometry.width > 1000 && first.geometry.width < 1300);
    {
        int covered = 0;
        for (int view = 0; view < 3; ++view) {
            struct hikaru_view_presentation tile;
            assert(hikaru_state_view_presentation(&five, five.views[view].id, &tile));
            assert(tile.geometry.y == first.geometry.y);
            covered += tile.geometry.width;
        }
        assert(covered == 3440);
    }

    hikaru_state_init(&qhd);
    assert(hikaru_state_add_output(&qhd, "DP-1", 2560, 1440));
    assert(hikaru_state_add_view(&qhd, "fullhd-ratio", 0, 0));
    assert(hikaru_state_set_focus(&qhd, 0, 0, 0));
    assert(hikaru_state_view_presentation(&qhd, qhd.views[0].id, &first));
    assert(first.geometry.x == 0 && first.geometry.width == 2560 && first.geometry.height == 1440);

    hikaru_state_init(&superwide);
    assert(hikaru_state_add_output(&superwide, "DP-1", 5120, 1440));
    assert(hikaru_state_add_view(&superwide, "column", 0, 0));
    assert(hikaru_state_set_focus(&superwide, 0, 0, 0));
    assert(hikaru_state_view_presentation(&superwide, superwide.views[0].id, &first));
    assert(first.geometry.width == 2560 && first.geometry.height == 1440);
    assert(first.geometry.x == (5120 - 2560) / 2);

    hikaru_state_init(&band);
    assert(hikaru_state_add_output(&band, "DP-1", 3840, 1080));
    assert(hikaru_state_add_view(&band, "column", 0, 0));
    assert(hikaru_state_set_focus(&band, 0, 0, 0));
    assert(hikaru_state_view_presentation(&band, band.views[0].id, &first));
    assert(first.geometry.width == 1920 && first.geometry.height == 1080);
    assert(first.geometry.x == (3840 - 1920) / 2);
}

static void test_map_focus_launch_and_rules(void) {
    hikaru_state state;
    struct hikaru_change_set changes;
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_add_workspace(&state, "research"));
    assert(hikaru_state_add_sheet(&state, 1, "notes"));

    const int editor_client = hikaru_state_connect_client(&state);
    const int editor_surface = hikaru_state_create_surface(&state, editor_client);
    assert(hikaru_state_surface_role(&state, editor_surface, HIKARU_SURFACE_TOPLEVEL, -1));
    const int editor = hikaru_state_manage_view(&state, editor_surface, &changes);
    assert(hikaru_state_surface_map(&state, editor_surface, true, &changes));
    const int editor_index = hikaru_state_view_index_from_id(&state, editor);
    assert(state.focus.view_index == editor_index && !state.views[editor_index].urgent);

    const int other_client = hikaru_state_connect_client(&state);
    const int other_surface = hikaru_state_create_surface(&state, other_client);
    assert(hikaru_state_surface_role(&state, other_surface, HIKARU_SURFACE_TOPLEVEL, -1));
    const int other = hikaru_state_manage_view(&state, other_surface, &changes);
    assert(hikaru_state_surface_map(&state, other_surface, true, &changes));
    const int other_index = hikaru_state_view_index_from_id(&state, other);
    assert(state.focus.view_index == editor_index);
    assert(state.views[other_index].urgent);

    const int dialog_surface = hikaru_state_create_surface(&state, editor_client);
    assert(hikaru_state_surface_role(&state, dialog_surface, HIKARU_SURFACE_TOPLEVEL, -1));
    const int dialog = hikaru_state_manage_view(&state, dialog_surface, &changes);
    assert(hikaru_state_parent_view(&state, dialog, editor));
    assert(hikaru_state_surface_map(&state, dialog_surface, true, &changes));
    const int dialog_index = hikaru_state_view_index_from_id(&state, dialog);
    assert(state.focus.view_index == dialog_index);

    struct hikaru_action action = { .type = HIKARU_ACTION_TERMINAL };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.launch_focus == 1);
    const int launched_client = hikaru_state_connect_client(&state);
    const int launched_client_index = hikaru_state_client_index_from_id(&state, launched_client);
    assert(state.launch_focus == 0 && state.clients[launched_client_index].focus_on_map);
    const int launched_surface = hikaru_state_create_surface(&state, launched_client);
    assert(hikaru_state_surface_role(&state, launched_surface, HIKARU_SURFACE_TOPLEVEL, -1));
    const int launched = hikaru_state_manage_view(&state, launched_surface, &changes);
    assert(hikaru_state_surface_map(&state, launched_surface, true, &changes));
    const int launched_index = hikaru_state_view_index_from_id(&state, launched);
    assert(state.focus.view_index == launched_index);
    assert(!state.clients[launched_client_index].focus_on_map);
    assert(!state.views[launched_index].urgent);

    const int late_surface = hikaru_state_create_surface(&state, launched_client);
    assert(hikaru_state_surface_role(&state, late_surface, HIKARU_SURFACE_TOPLEVEL, -1));
    const int late = hikaru_state_manage_view(&state, late_surface, &changes);
    assert(hikaru_state_surface_map(&state, late_surface, true, &changes));
    const int late_index = hikaru_state_view_index_from_id(&state, late);
    assert(state.focus.view_index == launched_index && state.views[late_index].urgent);
    assert(hikaru_state_parent_view(&state, late, launched));
    assert(state.focus.view_index == late_index);

    memset(&state.window_rules[0], 0, sizeof(state.window_rules[0]));
    snprintf(state.window_rules[0].app_id, sizeof(state.window_rules[0].app_id), "firefox");
    snprintf(state.window_rules[0].workspace, sizeof(state.window_rules[0].workspace), "research");
    state.window_rules[0].sheet_ordinal = -1;
    state.window_rules[0].arrangement = HIKARU_RULE_ARRANGE_FLOATING;
    state.window_rule_count = 1;
    assert(hikaru_state_view_app_id(&state, other, "firefox", &changes));
    assert(state.views[other_index].workspace_index == 1);
    assert(state.views[other_index].arrangement == HIKARU_ARRANGE_FLOATING);
    assert(state.focus.view_index == late_index);
    assert(hikaru_state_view_app_id(&state, other, "firefox", &changes));
    assert(changes.flags == 0);
    assert(hikaru_state_set_focus(&state, 0, 0, editor_index));
    assert(hikaru_state_view_app_id(&state, editor, "firefox", &changes));
    assert(state.focus.workspace_index == 1);
    assert(state.focus.view_index == editor_index);
    assert(state.views[editor_index].arrangement == HIKARU_ARRANGE_FLOATING);
    assert(hikaru_state_is_valid(&state));
}

static void test_session_gaps(void) {
    struct hikaru_change_set changes;
    struct hikaru_view_presentation first;
    struct hikaru_view_presentation second;
    struct hikaru_action scratch = { .type = HIKARU_ACTION_SCRATCHPAD };
    struct hikaru_action overview = { .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_OVERVIEW };
    struct hikaru_action parsed;
    hikaru_state state;
    uint16_t red[8], green[8], blue[8];
    struct hikaru_box mid;

    hikaru_state_init(&state);
    assert(state.scratchpad_return_id == -1);
    /* One width for every window; Core alone starts without a border. */
    assert(hikaru_border_inset(&state, 800, 600) == 0);
    state.appearance.border_px = 2;
    assert(hikaru_border_inset(&state, 800, 600) == 2);
    state.appearance.border_px = 0;
    mid = hikaru_lerp_box((struct hikaru_box){0, 0, 0, 0}, (struct hikaru_box){100, 50, 10, 20}, 50, 100);
    assert(mid.x == 50 && mid.y == 25 && mid.width == 5 && mid.height == 10);
    assert(hikaru_gamma_ramp(red, green, blue, 8, 1000));
    assert(red[7] > green[7] && green[7] > blue[7] && blue[7] == 0);
    assert(hikaru_gamma_ramp(red, green, blue, 8, 6500));
    assert(red[7] > 60000 && green[7] > 60000 && blue[7] > 60000);
    assert(!hikaru_gamma_ramp(red, green, blue, 1, 6500));

    assert(hikaru_state_add_output(&state, "DP-1", 1920, 1080));
    assert(hikaru_state_add_view(&state, "editor", 0, 0));
    assert(hikaru_state_add_view(&state, "notes", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(hikaru_state_apply_action(&state, &scratch, &changes));
    assert(state.views[0].scratchpad_stashed);
    assert(state.focus.view_index == 1);
    assert(hikaru_state_apply_action(&state, &scratch, &changes));
    assert(!state.views[0].scratchpad_stashed);
    assert(state.views[0].arrangement == HIKARU_ARRANGE_FLOATING);
    assert(state.focus.view_index == 0);
    assert(state.scratchpad_return_id == state.views[1].id);
    assert(hikaru_state_apply_action(&state, &scratch, &changes));
    assert(state.views[0].scratchpad_stashed);
    assert(state.focus.view_index == 1);

    assert(hikaru_state_set_sheet_layout(&state, 0, HIKARU_LAYOUT_SCROLL));
    assert(hikaru_state_view_presentation(&state, state.views[1].id, &second));
    assert(second.visible && second.geometry.width == 1920 && second.geometry.x == 0);
    assert(hikaru_state_view_presentation(&state, state.views[0].id, &first));
    assert(!first.visible);
    assert(hikaru_state_set_focus(&state, 0, 0, 1));
    state.views[0].scratchpad_stashed = false;
    state.views[0].scratchpad_member = false;
    state.views[0].arrangement = HIKARU_ARRANGE_TILED;
    assert(hikaru_state_set_sheet_layout(&state, 0, HIKARU_LAYOUT_SCROLL));
    assert(hikaru_state_view_presentation(&state, state.views[1].id, &second));
    assert(second.visible);
    assert(hikaru_state_view_presentation(&state, state.views[0].id, &first));
    assert(!first.visible);

    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "DP-1", 3440, 1440));
    assert(hikaru_state_add_view(&state, "left", 0, 0));
    assert(hikaru_state_add_view(&state, "right", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(hikaru_state_set_sheet_layout(&state, 0, HIKARU_LAYOUT_SCROLL));
    assert(hikaru_state_view_presentation(&state, state.views[0].id, &first));
    assert(first.visible && first.geometry.width == 2560 && first.geometry.x == 0);

    hikaru_state_init(&state);
    assert(hikaru_state_add_sheet(&state, 0, "other"));
    assert(hikaru_state_add_output(&state, "DP-1", 800, 600));
    assert(hikaru_state_add_view(&state, "sheet-a", 0, 0));
    assert(hikaru_state_add_view(&state, "sheet-b", 0, 1));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(hikaru_state_view_presentation(&state, state.views[1].id, &second));
    assert(!second.visible);
    assert(hikaru_state_apply_action(&state, &overview, &changes));
    assert(state.mode == HIKARU_MODE_OVERVIEW);
    assert(hikaru_state_view_presentation(&state, state.views[0].id, &first));
    assert(hikaru_state_view_presentation(&state, state.views[1].id, &second));
    assert(first.visible && second.visible);
    assert(hikaru_state_set_focus(&state, 0, 1, 1));
    overview.target_id = HIKARU_MODE_NORMAL;
    assert(hikaru_state_apply_action(&state, &overview, &changes));
    assert(state.mode == HIKARU_MODE_NORMAL);
    assert(state.focus.sheet_index == 1);
    assert(state.focus.view_index == 1);

    hikaru_state_init(&state);
    assert(hikaru_state_add_workspace(&state, "research"));
    assert(hikaru_state_add_sheet(&state, 1, "notes"));
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_add_output(&state, "DP-1", 800, 600));
    assert(state.outputs[0].workspace_index != state.outputs[1].workspace_index);
    assert(hikaru_state_add_view(&state, "term", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(hikaru_state_apply_action(&state, &scratch, &changes));
    assert(hikaru_state_apply_action(&state, &scratch, &changes));
    assert(!state.views[0].scratchpad_stashed);
    assert(hikaru_state_destroy_output(&state, 0));
    assert(state.views[0].scratchpad_stashed);
    assert(hikaru_state_is_valid(&state));

    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "DP-1", 800, 600));
    assert(hikaru_state_add_view(&state, "video", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    state.views[0].arrangement = HIKARU_ARRANGE_FULLSCREEN;
    state.views[0].content_type = 2;
    assert(!hikaru_tearing_wanted(&state, state.outputs[0].id));
    state.allow_tearing = true;
    assert(hikaru_tearing_wanted(&state, state.outputs[0].id));
    state.views[0].content_type = 0;
    assert(!hikaru_tearing_wanted(&state, state.outputs[0].id));

    assert(hikaru_action_parse("scratchpad", &parsed) && parsed.type == HIKARU_ACTION_SCRATCHPAD);
    assert(hikaru_action_parse("layout-split", &parsed) && parsed.target_id == HIKARU_LAYOUT_SPLIT);
    assert(hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.sheets[state.focus.sheet_index].layout == HIKARU_LAYOUT_SPLIT);
    assert(hikaru_action_parse("layout-stack", &parsed) && parsed.target_id == HIKARU_LAYOUT_STACK);
    assert(hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.sheets[state.focus.sheet_index].layout == HIKARU_LAYOUT_STACK);
    assert(hikaru_action_parse("layout-full", &parsed) && parsed.target_id == HIKARU_LAYOUT_FULL);
    assert(hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.sheets[state.focus.sheet_index].layout == HIKARU_LAYOUT_FULL);
    assert(hikaru_action_parse("layout-grid", &parsed) && parsed.target_id == HIKARU_LAYOUT_GRID);
    assert(hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.sheets[state.focus.sheet_index].layout == HIKARU_LAYOUT_GRID);
    assert(hikaru_action_parse("layout-scroll", &parsed) && parsed.target_id == HIKARU_LAYOUT_SCROLL);
    assert(hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.sheets[state.focus.sheet_index].layout == HIKARU_LAYOUT_SCROLL);
    assert(hikaru_action_parse("overview", &parsed) && parsed.target_id == HIKARU_MODE_OVERVIEW);
    assert(hikaru_state_is_valid(&state));
}

static void test_keyboard_navigation(void) {
    hikaru_state state;
    struct hikaru_change_set changes;
    struct hikaru_action parsed;

    hikaru_state_init(&state);
    assert(state.focus_return_id == -1);
    assert(state.workspace_return_index == -1);
    assert(hikaru_state_add_output(&state, "DP-1", 800, 600));
    assert(hikaru_state_add_view(&state, "editor", 0, 0));
    assert(hikaru_state_add_view(&state, "notes", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(state.focus_return_id == -1);
    assert(hikaru_state_set_focus(&state, 0, 0, 1));
    assert(state.focus_return_id == state.views[0].id);
    assert(hikaru_action_parse("focus-back", &parsed) && parsed.type == HIKARU_ACTION_FOCUS_BACK);
    assert(hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.focus.view_index == 0);
    assert(state.focus_return_id == state.views[1].id);
    assert(hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.focus.view_index == 1);
    assert(hikaru_state_is_valid(&state));

    const int editor_id = state.views[0].id;
    assert(hikaru_state_destroy_view(&state, 0));
    assert(state.focus_return_id == -1);
    assert(!hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.focus.view_index == 0);
    assert(state.views[0].id != editor_id);
    assert(hikaru_state_is_valid(&state));

    hikaru_state_init(&state);
    assert(hikaru_state_add_workspace(&state, "research"));
    assert(hikaru_state_add_sheet(&state, 1, "notes"));
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_add_output(&state, "DP-1", 800, 600));
    assert(hikaru_state_add_view(&state, "term", 0, 0));
    assert(hikaru_state_add_view(&state, "browser", 1, 1));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    state.views[1].urgent = true;
    assert(hikaru_action_parse("focus-urgent", &parsed) && parsed.type == HIKARU_ACTION_FOCUS_URGENT);
    assert(hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.focus.view_index == 1);
    assert(state.focus.workspace_index == 1);
    assert(state.focus.output_id == state.outputs[1].id);
    assert(!state.views[1].urgent);
    assert(state.views[0].workspace_index == 0);
    assert(state.views[1].workspace_index == 1);
    assert(state.outputs[0].workspace_index == 0);
    assert(state.outputs[1].workspace_index == 1);
    assert(state.focus_return_id == state.views[0].id);
    assert(hikaru_action_parse("focus-back", &parsed));
    assert(hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.focus.view_index == 0);
    assert(state.focus.output_id == state.outputs[0].id);
    assert(state.outputs[0].workspace_index == 0);
    assert(state.outputs[1].workspace_index == 1);

    state.views[1].minimized = true;
    state.views[1].urgent = true;
    assert(hikaru_action_parse("focus-urgent", &parsed));
    assert(hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.focus.view_index == 1);
    assert(!state.views[1].minimized);
    assert(!state.views[1].urgent);

    state.views[0].urgent = true;
    state.views[0].scratchpad_member = true;
    state.views[0].scratchpad_stashed = true;
    assert(!hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.focus.view_index == 1);
    assert(state.views[0].urgent);
    state.views[0].scratchpad_stashed = false;
    state.views[0].scratchpad_member = false;
    state.views[0].urgent = false;

    const int group = hikaru_state_ensure_group(&state, "batch");
    assert(group >= 0);
    assert(hikaru_state_assign_group(&state, state.views[0].id, group));
    state.groups[hikaru_state_group_index_from_id(&state, group)].hidden = true;
    state.views[0].urgent = true;
    assert(!hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.focus.view_index == 1);
    state.groups[hikaru_state_group_index_from_id(&state, group)].hidden = false;
    state.views[0].urgent = false;
    state.views[0].group_id = -1;

    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKING, &changes));
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKED, &changes));
    state.views[0].urgent = true;
    assert(!hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.views[0].urgent);
    assert(state.lock == HIKARU_LOCK_LOCKED);

    hikaru_state_init(&state);
    assert(hikaru_state_add_workspace(&state, "research"));
    assert(hikaru_state_add_sheet(&state, 1, "notes"));
    assert(hikaru_state_add_output(&state, "DP-1", 800, 600));
    assert(hikaru_state_add_view(&state, "home", 0, 0));
    assert(hikaru_state_add_view(&state, "away", 1, 1));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    struct hikaru_action workspace = { .type = HIKARU_ACTION_WORKSPACE, .target_id = 1 };
    assert(hikaru_state_apply_action(&state, &workspace, &changes));
    assert(state.focus.workspace_index == 1);
    assert(state.workspace_return_index == 0);
    assert(state.focus_return_id == state.views[0].id);
    assert(hikaru_action_parse("workspace-back", &parsed) && parsed.type == HIKARU_ACTION_WORKSPACE_BACK);
    assert(hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.focus.workspace_index == 0);
    assert(state.focus.view_index == 0);
    assert(state.workspace_return_index == 1);
    assert(hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.focus.workspace_index == 1);
    assert(state.focus.view_index == 1);
    assert(hikaru_state_is_valid(&state));

    hikaru_state_init(&state);
    assert(hikaru_state_add_workspace(&state, "external"));
    assert(hikaru_state_add_sheet(&state, 1, "desk"));
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_add_output(&state, "DP-1", 800, 600));
    assert(hikaru_state_add_view(&state, "left", 0, 0));
    assert(hikaru_state_add_view(&state, "right", 1, 1));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(hikaru_action_parse("focus-output-next", &parsed) && parsed.type == HIKARU_ACTION_FOCUS_OUTPUT);
    assert(parsed.target_id == -1);
    assert(hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.focus.output_id == state.outputs[1].id);
    assert(state.focus.view_index == 1);
    assert(state.views[0].workspace_index == 0);
    assert(state.views[1].workspace_index == 1);
    assert(state.outputs[0].workspace_index == 0);
    assert(state.outputs[1].workspace_index == 1);
    assert(hikaru_action_parse("focus-output-previous", &parsed));
    assert(parsed.target_id == -2);
    assert(hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.focus.output_id == state.outputs[0].id);
    assert(state.focus.view_index == 0);
    assert(state.views[0].workspace_index == 0);
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_add_view(&state, "only", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(hikaru_action_parse("focus-output-next", &parsed));
    assert(!hikaru_state_apply_action(&state, &parsed, &changes));
    assert(state.focus.view_index == 0);
    parsed.type = HIKARU_ACTION_FOCUS_URGENT;
    assert(!hikaru_state_apply_action(&state, &parsed, &changes));
    assert(hikaru_state_is_valid(&state));
}

/* ADR 0022: floating windows above tiles, tiles cut to their box, and a
 * floating window that is not held inside one output. */
static void test_float_layers_and_outputs(void) {
    hikaru_state state;
    struct hikaru_change_set changes;
    struct hikaru_view_presentation presentation;
    struct hikaru_action action;

    hikaru_state_init(&state);
    assert(hikaru_state_add_workspace(&state, "second"));
    assert(hikaru_state_add_sheet(&state, 1, "main"));
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_add_output(&state, "DP-1", 1024, 768));
    assert(hikaru_state_reassign_output_workspace(&state, 1, 1));
    assert(hikaru_state_add_view(&state, "tiled", 0, 0));
    assert(hikaru_state_add_view(&state, "float", 0, 0));
    assert(hikaru_state_view_float(&state, state.views[1].id, 700, 100, 200, 120, &changes));
    assert(hikaru_state_set_focus(&state, 0, 0, 1));

    assert(hikaru_state_view_presentation(&state, state.views[0].id, &presentation));
    assert(presentation.visible && presentation.stack_layer == HIKARU_STACK_TILED && presentation.clip_content);
    assert(hikaru_state_view_presentation(&state, state.views[1].id, &presentation));
    assert(presentation.visible && presentation.stack_layer == HIKARU_STACK_FLOATING &&
        !presentation.clip_content);
    /* 700 + 200 runs 100 px past the 800 px output: shown where it was put,
     * not pushed back to 600. */
    assert(presentation.geometry.x == 700 && presentation.geometry.width == 200);

    /* A keyboard step that puts its center on DP-1 moves it to DP-1's
     * workspace in the same place on the screen, and focus goes with it. */
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MOVE_DIR, .target_id = HIKARU_DIR_RIGHT };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[1].workspace_index == 1);
    assert(state.views[1].floating_x == 724 - 800);
    assert(state.focus.view_index == 1 && state.focus.output_id == state.outputs[1].id);
    assert(hikaru_state_view_presentation(&state, state.views[1].id, &presentation));
    assert(presentation.visible && presentation.output_id == state.outputs[1].id);
    assert(presentation.geometry.x == 724 && presentation.geometry.y == 100);

    /* Pushed far off the layout, 64 px stay on its output. */
    state.views[1].floating_x = 5000;
    state.views[1].floating_y = -5000;
    assert(hikaru_state_view_presentation(&state, state.views[1].id, &presentation));
    assert(presentation.geometry.x == 800 + 1024 - 64);
    assert(presentation.geometry.y == -120 + 64);

    assert(hikaru_state_view_arrangement(&state, state.views[1].id, HIKARU_ARRANGE_FULLSCREEN, &changes));
    assert(hikaru_state_view_presentation(&state, state.views[1].id, &presentation));
    assert(presentation.stack_layer == HIKARU_STACK_FULLSCREEN && presentation.clip_content);
    assert(hikaru_state_is_valid(&state));
}

static void test_pointer_drag_and_move_mode(void) {
    hikaru_state state;
    struct hikaru_change_set changes;
    struct hikaru_view_presentation presentation;
    struct hikaru_action action;
    int tiled_order;

    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_add_view(&state, "one", 0, 0));
    assert(hikaru_state_add_view(&state, "two", 0, 0));
    assert(hikaru_state_view_float(&state, state.views[0].id, 30, 40, 200, 120, &changes));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_POINTER_MOVE, .x = 50, .y = 50 };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_MOVE };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_POINTER_MOVE, .x = 790, .y = 50 };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[0].arrangement == HIKARU_ARRANGE_FLOATING);
    assert(state.views[0].floating_x == 770);
    assert(state.views[0].floating_y == 40);
    assert(hikaru_state_view_presentation(&state, state.views[0].id, &presentation));
    assert(presentation.geometry.x == 770 && presentation.geometry.y == 40);
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_NORMAL };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.mode == HIKARU_MODE_NORMAL);
    /* It may hang over the edge; HIKARU_FLOAT_GRIP (64) pixels stay on the
     * output to grab it again (ADR 0022). */
    assert(state.views[0].floating_x == 736);
    assert(hikaru_state_view_presentation(&state, state.views[0].id, &presentation));
    assert(presentation.geometry.x == 736);

    tiled_order = state.views[1].tile_order;
    assert(hikaru_state_set_focus(&state, 0, 0, 1));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_MOVE };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE_SYMBOL, .target_id = 'l' };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.mode == HIKARU_MODE_MOVE);
    assert(state.views[1].arrangement == HIKARU_ARRANGE_FLOATING);
    assert(state.views[1].tile_order == tiled_order);
    assert(state.views[0].arrangement == HIKARU_ARRANGE_FLOATING);
    assert(state.views[1].floating_x == 24);
    action = (struct hikaru_action){ .type = HIKARU_ACTION_POINTER_FOCUS, .target_id = state.views[0].id };
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_NORMAL };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    state.focus_follows_mouse = false;
    action = (struct hikaru_action){ .type = HIKARU_ACTION_POINTER_FOCUS, .target_id = state.views[0].id };
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    state.focus_follows_mouse = true;
    action = (struct hikaru_action){ .type = HIKARU_ACTION_POINTER_FOCUS, .target_id = state.views[0].id };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.focus.view_index == 0);

    state.night_light = true;
    state.night_light_from = 20 * 60;
    state.night_light_to = 6 * 60;
    state.night_light_temperature = 4000;
    assert(hikaru_effective_gamma_temperature(&state, 21 * 60) == 4000);
    assert(hikaru_effective_gamma_temperature(&state, 5 * 60) == 4000);
    assert(hikaru_effective_gamma_temperature(&state, 12 * 60) == 6500);
    assert(hikaru_effective_gamma_temperature(&state, 6 * 60) == 6500);
    assert(hikaru_effective_gamma_temperature(&state, 20 * 60) == 4000);
    assert(hikaru_night_light_delay_ms(&state, 19 * 60 + 59, 50) == 10000);
    state.night_light = false;
    state.gamma_temperature = 4500;
    assert(hikaru_effective_gamma_temperature(&state, 21 * 60) == 4500);
    assert(hikaru_night_light_delay_ms(&state, 100, 0) == -1);
    assert(hikaru_action_parse("mode-move", &action));
    assert(action.type == HIKARU_ACTION_MODE && action.target_id == HIKARU_MODE_MOVE);

    assert(hikaru_state_view_arrangement(&state, state.views[0].id, HIKARU_ARRANGE_FULLSCREEN, &changes));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_MOVE };
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    assert(state.mode == HIKARU_MODE_NORMAL);
    assert(state.views[0].arrangement == HIKARU_ARRANGE_FULLSCREEN);
    assert(hikaru_state_view_float(&state, state.views[0].id, 30, 40, 200, 120, &changes));
    assert(hikaru_state_set_focus(&state, 0, 0, 0));

    action = (struct hikaru_action){ .type = HIKARU_ACTION_POINTER_MOVE, .x = 50, .y = 50 };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE, .target_id = HIKARU_MODE_MOVE };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_POINTER_MOVE, .x = 790, .y = 50 };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[0].floating_x == 770);
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKING, &changes));
    assert(state.mode == HIKARU_MODE_NORMAL);
    assert(state.input.grab_view_id == -1);
    assert(state.views[0].floating_x == 736);
    assert(changes.flags & HIKARU_CHANGE_MODE);
    action = (struct hikaru_action){ .type = HIKARU_ACTION_POINTER_MOVE, .x = 790, .y = 80 };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[0].floating_x == 736);
    assert(hikaru_state_is_valid(&state));
}

static void test_session_ergonomics(void) {
    hikaru_state state;
    struct hikaru_change_set changes;
    struct hikaru_action action;
    struct hikaru_box box = { .x = 10, .y = 20, .width = 200, .height = 100 };
    struct hikaru_box tiny = { .x = 0, .y = 0, .width = 8, .height = 40 };

    hikaru_state_init(&state);
    assert(state.appearance.resize_edge_px == 4);
    assert(hikaru_pointer_resize_edges(&box, 12, 50, 4) == HIKARU_EDGE_LEFT);
    assert(hikaru_pointer_resize_edges(&box, 12, 22, 4) == (HIKARU_EDGE_LEFT | HIKARU_EDGE_TOP));
    assert(hikaru_pointer_resize_edges(&box, 206, 50, 4) == HIKARU_EDGE_RIGHT);
    assert(hikaru_pointer_resize_edges(&box, 100, 50, 4) == 0);
    assert(hikaru_pointer_resize_edges(&box, 9, 50, 4) == 0);
    assert(hikaru_pointer_resize_edges(&tiny, 1, 10, 4) == 0);
    assert(hikaru_pointer_resize_edges(&box, 12, 22, 0) == 0);
    assert(hikaru_pointer_resize_edges(&box, 12, 50, INT_MAX) == 0);
    assert(hikaru_gesture_direction(20, 1) == HIKARU_GESTURE_RIGHT);
    assert(hikaru_gesture_direction(-20, 1) == HIKARU_GESTURE_LEFT);
    assert(hikaru_gesture_direction(1, -20) == HIKARU_GESTURE_UP);
    assert(hikaru_gesture_direction(1, 20) == HIKARU_GESTURE_DOWN);
    assert(hikaru_gesture_direction(20, 20) == HIKARU_GESTURE_DOWN);
    assert(hikaru_gesture_direction(14, 14) == HIKARU_GESTURE_NONE);
    assert(hikaru_action_parse("sheet-next", &action));
    assert(action.type == HIKARU_ACTION_SHEET_NEXT);
    assert(hikaru_action_parse("sheet-previous", &action));
    assert(action.type == HIKARU_ACTION_SHEET_PREVIOUS);
    assert(hikaru_action_parse("sheet-2", &action));
    assert(action.type == HIKARU_ACTION_SHEET && action.target_id == 1);
    assert(hikaru_action_parse("workspace-next", &action));
    assert(action.type == HIKARU_ACTION_WORKSPACE_NEXT);
    assert(hikaru_action_parse("workspace-previous", &action));
    assert(action.type == HIKARU_ACTION_WORKSPACE_PREVIOUS);
    assert(hikaru_action_parse("group-next", &action));
    assert(action.type == HIKARU_ACTION_GROUP_NEXT);
    assert(hikaru_action_parse("group-only", &action));
    assert(action.type == HIKARU_ACTION_GROUP_ONLY);
    assert(hikaru_action_parse("group-consume", &action));
    assert(action.type == HIKARU_ACTION_GROUP_CONSUME);

    assert(hikaru_state_add_output(&state, "DP-1", 800, 600));
    struct hikaru_output_config config = {
        .width = 800, .height = 600, .scale = 1.0f, .enabled = true, .adaptive_sync = true
    };
    assert(hikaru_state_prepare_output(&state, state.outputs[0].id, &config, &changes));
    assert(changes.flags == HIKARU_CHANGE_OUTPUT_CONFIGURE);
    assert(hikaru_state_finish_output(&state, &changes, true));
    assert(state.outputs[0].adaptive_sync);
    assert(state.outputs[0].state == HIKARU_OUTPUT_ACTIVE);
    assert(hikaru_state_prepare_output(&state, state.outputs[0].id, &config, &changes));
    assert(changes.flags == 0);

    /* A mode changes the border color only, never its width, so entering a
     * mode does not resize any client (ADR 0018). */
    state.appearance.border_px = 0;
    state.mode = HIKARU_MODE_MOVE;
    assert(hikaru_border_inset(&state, 200, 100) == 0);
    state.appearance.border_px = 2;
    state.mode = HIKARU_MODE_MARK;
    assert(hikaru_border_inset(&state, 200, 100) == 2);
    assert(hikaru_border_inset(&state, 4, 4) == 0);
    state.mode = HIKARU_MODE_NORMAL;
    assert(hikaru_border_inset(&state, 200, 100) == 2);
    state.appearance.border_px = 0;

    assert(hikaru_state_add_workspace(&state, "research"));
    assert(hikaru_state_add_sheet(&state, 1, "notes"));
    memset(state.window_rules, 0, sizeof(state.window_rules));
    snprintf(state.window_rules[0].app_id, sizeof(state.window_rules[0].app_id), "firefox");
    snprintf(state.window_rules[0].workspace, sizeof(state.window_rules[0].workspace), "research");
    state.window_rules[0].sheet_ordinal = -1;
    state.window_rules[0].arrangement = HIKARU_RULE_ARRANGE_TILED;
    state.window_rules[0].type = HIKARU_RULE_TYPE_ANY;
    snprintf(state.window_rules[1].app_id, sizeof(state.window_rules[1].app_id), "firefox");
    snprintf(state.window_rules[1].title, sizeof(state.window_rules[1].title), "Picture-in-Picture");
    state.window_rules[1].sheet_ordinal = -1;
    state.window_rules[1].arrangement = HIKARU_RULE_ARRANGE_FLOATING;
    state.window_rules[1].type = HIKARU_RULE_TYPE_ANY;
    state.window_rules[2].sheet_ordinal = -1;
    state.window_rules[2].arrangement = HIKARU_RULE_ARRANGE_TILED;
    state.window_rules[2].type = HIKARU_RULE_TYPE_DIALOG;
    state.window_rule_count = 3;

    assert(hikaru_state_add_view(&state, "browser", 0, 0));
    assert(hikaru_state_add_view(&state, "dialog", 0, 0));
    assert(state.views[0].rule_match_score == -1);
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(hikaru_state_view_title(&state, state.views[0].id, "Picture-in-Picture", &changes));
    assert(state.views[0].rule_match_score == -1);
    assert(state.views[0].workspace_index == 0);
    assert(hikaru_state_view_app_id(&state, state.views[0].id, "firefox", &changes));
    assert(state.views[0].rule_match_score == 2);
    assert(state.views[0].arrangement == HIKARU_ARRANGE_FLOATING);
    assert(state.views[0].workspace_index == 0);
    assert(hikaru_state_view_title(&state, state.views[0].id, "Mozilla Firefox", &changes));
    assert(state.views[0].rule_match_score == 2);
    assert(state.views[0].workspace_index == 0);
    assert(state.views[0].arrangement == HIKARU_ARRANGE_FLOATING);
    state.views[1].parent_view_id = state.views[0].id;
    state.views[1].arrangement = HIKARU_ARRANGE_FLOATING;
    state.views[1].restored_arrangement = HIKARU_ARRANGE_FLOATING;
    assert(hikaru_state_view_title(&state, state.views[1].id, "Save", &changes));
    assert(state.views[1].rule_match_score == 1);
    assert(state.views[1].arrangement == HIKARU_ARRANGE_FLOATING);
    assert(state.views[1].workspace_index == 0);

    const int group_b = hikaru_state_ensure_group(&state, "b");
    assert(group_b >= 0);
    assert(hikaru_state_assign_group(&state, state.views[0].id, group_b));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_GROUP_NEXT };
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    action.type = HIKARU_ACTION_GROUP_ONLY;
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    const int group_a = hikaru_state_ensure_group(&state, "a");
    assert(hikaru_state_assign_group(&state, state.views[1].id, group_a));
    action.type = HIKARU_ACTION_GROUP_NEXT;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.focus.view_index == 1);
    assert(!state.groups[hikaru_state_group_index_from_id(&state, group_a)].hidden);
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.focus.view_index == 0);
    assert(hikaru_state_add_view(&state, "loose", 0, 0));
    action.type = HIKARU_ACTION_GROUP_ONLY;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.groups[hikaru_state_group_index_from_id(&state, group_a)].hidden);
    assert(!state.groups[hikaru_state_group_index_from_id(&state, group_b)].hidden);
    struct hikaru_view_presentation hidden, loose;
    assert(hikaru_state_view_presentation(&state, state.views[1].id, &hidden));
    assert(hikaru_state_view_presentation(&state, state.views[2].id, &loose));
    assert(!hidden.visible && loose.visible);
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(!state.groups[hikaru_state_group_index_from_id(&state, group_a)].hidden);
    assert(hikaru_state_add_view(&state, "other", 0, 0));
    assert(hikaru_state_set_focus(&state, 0, 0, 2));
    state.focus_return_id = state.views[2].id;
    action.type = HIKARU_ACTION_GROUP_CONSUME;
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    state.focus_return_id = state.views[3].id;
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[2].group_id < 0);
    state.focus_return_id = state.views[0].id;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[2].group_id == group_b);
    assert(!hikaru_state_apply_action(&state, &action, &changes));

    action.type = HIKARU_ACTION_SHEET_NEXT;
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    assert(hikaru_state_add_sheet(&state, 0, "two"));
    const int first_sheet = state.focus.sheet_index;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.focus.sheet_index != first_sheet);
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.focus.sheet_index == first_sheet);
    action.type = HIKARU_ACTION_SHEET_PREVIOUS;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.focus.sheet_index != first_sheet);
    action.type = HIKARU_ACTION_WORKSPACE_NEXT;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.focus.workspace_index == 1);
    action.type = HIKARU_ACTION_WORKSPACE_PREVIOUS;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.focus.workspace_index == 0);
    assert(hikaru_state_is_valid(&state));
}

/* Regressions found by the 2026-10-04 review (GATES E66). */
static void test_review_regressions(void) {
    struct hikaru_action action;
    struct hikaru_change_set changes;
    hikaru_state state;

    /* Binding names take one digit in range: no "2x", no overflow. */
    assert(hikaru_action_parse("sheet-2", &action) && action.type == HIKARU_ACTION_SHEET && action.target_id == 1);
    assert(hikaru_action_parse("move-workspace-6", &action) && action.target_id == 5);
    assert(!hikaru_action_parse("sheet-2x", &action));
    assert(!hikaru_action_parse("sheet-7", &action));
    assert(!hikaru_action_parse("sheet-0", &action));
    assert(!hikaru_action_parse("workspace-", &action));
    assert(!hikaru_action_parse("sheet-2147483648", &action));
    assert(!hikaru_action_parse("move-sheet--2147483648", &action));
    assert(hikaru_action_parse("sheet-next", &action) && action.type == HIKARU_ACTION_SHEET_NEXT);

    /* Core refuses a sheet ordinal outside 0..5 instead of computing +1. */
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_SHEET, .target_id = 2147483647 };
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    action.target_id = -5;
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    assert(hikaru_state_is_valid(&state));

    /* A new output never shows a workspace that has no sheet. */
    hikaru_state_init(&state);
    assert(hikaru_state_add_workspace(&state, "empty"));
    assert(hikaru_state_add_output(&state, "A", 800, 600));
    assert(hikaru_state_add_output(&state, "B", 800, 600));
    assert(state.outputs[1].workspace_index == 0);
    assert(hikaru_state_is_valid(&state));

    /* Joining a hidden group through mode-group moves focus off the view. */
    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    assert(hikaru_state_add_view(&state, "editor", 0, 0));
    assert(hikaru_state_add_view(&state, "notes", 0, 0));
    const int group = hikaru_state_ensure_group(&state, "w");
    assert(group >= 0 && hikaru_state_assign_group(&state, state.views[1].id, group));
    state.groups[hikaru_state_group_index_from_id(&state, group)].hidden = true;
    assert(hikaru_state_set_focus(&state, 0, 0, 0));
    assert(hikaru_state_set_mode(&state, HIKARU_MODE_GROUP, &changes));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_MODE_SYMBOL, .target_id = 'w' };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.views[0].group_id == group && state.focus.view_index != 0);
    assert((changes.flags & HIKARU_CHANGE_FOCUS) != 0);
    assert(hikaru_state_is_valid(&state));

    /* While locked the pointer may still only name a surface Core knows. */
    assert(hikaru_state_set_lock(&state, HIKARU_LOCK_LOCKING, &changes));
    action = (struct hikaru_action){ .type = HIKARU_ACTION_POINTER_SURFACE, .target_id = 12345 };
    assert(!hikaru_state_apply_action(&state, &action, &changes));
    assert(state.input.pointer_surface_id == -1);
    assert(hikaru_state_is_valid(&state));
}

int main(void) {
    test_packed_output_coordinate_limit();
    test_packed_outputs_with_scaled_obstacles();
    test_packed_outputs_avoid_explicit_and_each_other();
    test_input_actions();
    test_directional_resize_and_gaps();
    test_client_ownership();
    test_selection_bridge();
    test_clipboards();
    test_carry();
    test_clipboard_tools();
    test_output_identity();
    test_output_transactions();
    test_output_focus_repair();
    test_hotplug_while_locked();
    test_idle_lock_delay();
    test_capture_policy();
    test_jail_label();
    test_jail_views();
    test_jail_focus();
    test_panels_and_arrangements();
    test_focus_after_closing();
    test_client_limits();
    test_jail_view_limit();
    test_seat_return_restores_outputs();
    test_seat_return_with_late_outputs();
    test_seat_return_without_an_output();
    test_seat_pause_keeps_scratchpad_and_lock();
    test_floating_geometry_contract();
    test_adaptive_grid_and_sheet_switch();
    test_ultrawide_grid();
    test_layout_sheets_groups_lock();
    test_layout_full_and_group_assign();
    test_move_grab_stays_output_relative();
    test_arrangement_restore_and_titles();
    test_output_layout_and_move();
    test_portrait_and_multi_output_focus();
    test_output_reenable_workspace_and_same_workspace_move();
    test_output_power_preserves_workspace();
    test_capacity_exhaustion();
    test_minimize_marks_layout_and_content();
    test_client_phases_and_group_focus();
    test_map_focus_launch_and_rules();
    test_session_gaps();
    test_keyboard_navigation();
    test_pointer_drag_and_move_mode();
    test_float_layers_and_outputs();
    test_session_ergonomics();
    test_review_regressions();
    hikaru_state state;

    hikaru_state_init(&state);
    assert(hikaru_state_is_valid(&state));
    assert(state.workspace_count == 1);
    assert(state.sheet_count == 1);

    assert(hikaru_state_add_workspace(&state, "research"));
    assert(hikaru_state_add_sheet(&state, 1, "notes"));
    assert(hikaru_state_add_view(&state, "Firefox", 1, 1));
    assert(hikaru_state_set_focus(&state, 1, 1, 0));
    assert(state.focus.workspace_index == 1);
    assert(state.focus.sheet_index == 1);
    assert(state.focus.view_index == 0);

    assert(hikaru_state_set_mark(&state, "a", state.views[0].id));
    assert(hikaru_state_clear_mark(&state, "a"));
    assert(hikaru_state_set_mark(&state, "b", state.views[0].id));
    assert(state.mark_count == 1);

    assert(hikaru_state_add_view(&state, "Terminal", 1, 1));
    const int removed_id = state.views[0].id;
    const int surviving_id = state.views[1].id;
    assert(hikaru_state_set_mark(&state, "c", state.views[1].id));
    assert(hikaru_state_set_focus(&state, 1, 1, 1));
    assert(hikaru_state_destroy_view(&state, 0));
    assert(state.view_count == 1);
    assert(state.views[0].id == surviving_id);
    assert(state.focus.view_index == 0);
    assert(state.mark_count == 1);
    assert(state.marks[0].view_id == surviving_id);
    assert(strcmp(state.marks[0].name, "c") == 0);
    assert(!hikaru_state_set_mark(&state, "stale", removed_id));
    assert(hikaru_state_set_mark(&state, "c", surviving_id));
    assert(hikaru_state_add_view(&state, "New terminal", 1, 1));
    assert(state.views[1].id > surviving_id);
    assert(hikaru_state_destroy_view(&state, 1));
    assert(hikaru_state_is_valid(&state));

    assert(hikaru_state_add_output(&state, "eDP-1", 1920, 1080));
    assert(state.output_count == 1);
    assert(state.outputs[0].state == HIKARU_OUTPUT_ACTIVE);
    assert(hikaru_state_configure_output(&state, 0, 2560, 1440));
    assert(state.outputs[0].width == 2560);
    assert(state.outputs[0].height == 1440);

    assert(hikaru_state_add_output(&state, "DP-1", 2560, 1440));
    assert(state.output_count == 2);
    assert(state.outputs[1].state == HIKARU_OUTPUT_ACTIVE);

    assert(hikaru_state_disable_output(&state, 1));
    assert(state.outputs[1].state == HIKARU_OUTPUT_DISABLED);

    assert(hikaru_state_destroy_output(&state, 1));
    assert(state.output_count == 1);
    assert(state.outputs[0].workspace_index == 1);

    assert(hikaru_state_reassign_output_workspace(&state, 0, 0));
    assert(hikaru_state_is_valid(&state));

    assert(hikaru_state_destroy_view(&state, 0));
    assert(state.focus.view_index == -1);
    assert(state.mark_count == 0);
    assert(!hikaru_state_set_mark(&state, "stale", surviving_id));
    assert(hikaru_state_is_valid(&state));
    state.next_view_id = INT_MAX - 1;
    assert(hikaru_state_add_view(&state, "Last identity", 1, 1));
    assert(state.views[0].id == INT_MAX - 1);
    hikaru_state snapshot = state;
    assert(!hikaru_state_add_view(&state, "Exhausted", 1, 1));
    assert(memcmp(&state, &snapshot, sizeof(state)) == 0);
    assert(hikaru_state_set_mark(&state, "last", state.views[0].id));
    assert(hikaru_state_is_valid(&state));
    state.marks[0].view_id = removed_id;
    assert(!hikaru_state_is_valid(&state));
    state.marks[0].view_id = state.views[0].id;
    state.views[0].id = state.next_view_id;
    assert(!hikaru_state_is_valid(&state));

    return 0;
}
