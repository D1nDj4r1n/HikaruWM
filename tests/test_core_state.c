#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stddef.h>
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
    assert(hikaru_state_request_selection(&state, first_client, true, &changes));
    assert(state.selection_client_id == first_client);
    assert(hikaru_state_request_primary_selection(&state, first_client, true, &changes));
    assert(state.primary_selection_client_id == first_client);
    assert(!hikaru_state_request_selection(&state, second_client, true, &changes));
    assert(!hikaru_state_request_primary_selection(&state, second_client, true, &changes));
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
    assert(!hikaru_state_request_selection(&state, first_client, false, &changes));
    assert(hikaru_state_disconnect_client(&state, first_client, &changes));
    assert(state.selection_client_id == -1);
    assert(state.primary_selection_client_id == -1);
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
    assert(hikaru_state_request_selection(&state, first_client, true, &changes));
    assert(!hikaru_state_request_selection(&state, second_client, true, &changes));
    assert(!hikaru_state_request_primary_selection(&state, second_client, true, &changes));
    assert(hikaru_state_bridge_selection(&state, second_client, true, &changes));
    assert(state.selection_client_id == second_client);
    assert(hikaru_state_bridge_primary_selection(&state, second_client, true, &changes));
    assert(state.primary_selection_client_id == second_client);
    assert(!hikaru_state_bridge_selection(&state, 9999, true, &changes));
    struct hikaru_action action = { .type = HIKARU_ACTION_LOCK };
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.lock == HIKARU_LOCK_LOCKING);
    assert(!hikaru_state_bridge_selection(&state, second_client, true, &changes));
    assert(!hikaru_state_bridge_primary_selection(&state, first_client, false, &changes));
    assert(!hikaru_state_request_selection(&state, first_client, true, &changes));
    action.type = HIKARU_ACTION_LOCK_READY;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.lock == HIKARU_LOCK_LOCKED);
    assert(!hikaru_state_bridge_selection(&state, second_client, false, &changes));
    action.type = HIKARU_ACTION_UNLOCK;
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(hikaru_state_apply_action(&state, &action, &changes));
    assert(state.lock == HIKARU_LOCK_NORMAL);
    assert(hikaru_state_bridge_selection(&state, second_client, false, &changes));
    assert(state.selection_client_id == -1);
    assert(hikaru_state_bridge_primary_selection(&state, second_client, false, &changes));
    assert(state.primary_selection_client_id == -1);
    assert(hikaru_state_is_valid(&state));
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
    assert(hikaru_state_view_title(&state, state.views[0].id, title));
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
    while (state.client_count < HIKARU_MAX_CLIENTS) {
        assert(hikaru_state_connect_client(&state) >= 0);
    }
    hikaru_state snapshot = state;
    assert(hikaru_state_connect_client(&state) < 0);
    assert(memcmp(&snapshot, &state, sizeof(state)) == 0);
    assert(hikaru_state_is_valid(&state));

    hikaru_state_init(&state);
    assert(hikaru_state_add_output(&state, "eDP-1", 800, 600));
    const int client = hikaru_state_connect_client(&state);
    while (state.surface_count < HIKARU_MAX_SURFACES) {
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
    while (state.sheet_count < HIKARU_MAX_SHEETS) {
        char name[4];
        fill_capacity_name(name, sizeof(name), 's', state.sheet_count);
        assert(hikaru_state_add_sheet(&state, 0, name));
    }
    snapshot = state;
    assert(!hikaru_state_add_sheet(&state, 0, "overflow"));
    assert(memcmp(&snapshot, &state, sizeof(state)) == 0);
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

int main(void) {
    test_packed_output_coordinate_limit();
    test_packed_outputs_with_scaled_obstacles();
    test_packed_outputs_avoid_explicit_and_each_other();
    test_input_actions();
    test_directional_resize_and_gaps();
    test_client_ownership();
    test_selection_bridge();
    test_output_identity();
    test_output_transactions();
    test_output_focus_repair();
    test_layout_sheets_groups_lock();
    test_layout_full_and_group_assign();
    test_move_grab_stays_output_relative();
    test_arrangement_restore_and_titles();
    test_output_layout_and_move();
    test_output_reenable_workspace_and_same_workspace_move();
    test_output_power_preserves_workspace();
    test_capacity_exhaustion();
    test_minimize_marks_layout_and_content();
    test_client_phases_and_group_focus();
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
