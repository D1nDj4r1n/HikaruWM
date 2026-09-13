#ifndef HIKARU_CORE_H
#define HIKARU_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HIKARU_MAX_WORKSPACES 8
#define HIKARU_MAX_SHEETS 8
#define HIKARU_MAX_VIEWS 128
#define HIKARU_MAX_OUTPUTS 8
#define HIKARU_MAX_MARKS 64
#define HIKARU_MAX_CLIENTS 128
#define HIKARU_MAX_SURFACES 1024

#define HIKARU_NAME_LEN 32

struct hikaru_workspace {
    char name[HIKARU_NAME_LEN];
    int id;
};

struct hikaru_sheet {
    char name[HIKARU_NAME_LEN];
    int workspace_index;
    int id;
};

enum hikaru_surface_role {
    HIKARU_SURFACE_NONE,
    HIKARU_SURFACE_TOPLEVEL,
    HIKARU_SURFACE_POPUP,
    HIKARU_SURFACE_SUBSURFACE
};

enum hikaru_surface_phase {
    HIKARU_SURFACE_CREATED,
    HIKARU_SURFACE_MAPPED,
    HIKARU_SURFACE_UNMAPPED
};

struct hikaru_client {
    int id;
};

struct hikaru_surface_node {
    int id;
    int client_id;
    int parent_id;
    enum hikaru_surface_role role;
    enum hikaru_surface_phase phase;
};

struct hikaru_surface_tree {
    int root_id;
    int client_id;
    int view_id;
};

struct hikaru_view {
    char title[HIKARU_NAME_LEN];
    int id;
    int surface_id;
    int parent_view_id;
    int width;
    int height;
    int workspace_index;
    int sheet_index;
    bool mapped;
    bool focused;
    bool close_requested;
};

typedef enum hikaru_output_state {
    HIKARU_OUTPUT_DETECTED = 0,
    HIKARU_OUTPUT_CREATED,
    HIKARU_OUTPUT_CONFIGURED,
    HIKARU_OUTPUT_ACTIVE,
    HIKARU_OUTPUT_RECONFIGURING,
    HIKARU_OUTPUT_DISABLED,
    HIKARU_OUTPUT_DESTROYED
} hikaru_output_state;

enum hikaru_output_transform {
    HIKARU_TRANSFORM_NORMAL,
    HIKARU_TRANSFORM_90,
    HIKARU_TRANSFORM_180,
    HIKARU_TRANSFORM_270,
    HIKARU_TRANSFORM_FLIPPED,
    HIKARU_TRANSFORM_FLIPPED_90,
    HIKARU_TRANSFORM_FLIPPED_180,
    HIKARU_TRANSFORM_FLIPPED_270
};

struct hikaru_output_config {
    int width;
    int height;
    int refresh_mhz;
    float scale;
    enum hikaru_output_transform transform;
    bool enabled;
};

struct hikaru_box {
    int x;
    int y;
    int width;
    int height;
};

struct hikaru_view_presentation {
    struct hikaru_box geometry;
    int output_id;
    bool visible;
    bool activated;
};

enum hikaru_change_flag {
    HIKARU_CHANGE_OUTPUT_CONFIGURE = 1 << 0,
    HIKARU_CHANGE_VIEWS = 1 << 1,
    HIKARU_CHANGE_FOCUS = 1 << 2,
    HIKARU_CHANGE_SELECTION = 1 << 3,
    HIKARU_CHANGE_CURSOR = 1 << 4,
    HIKARU_CHANGE_CLOSE = 1 << 5,
    HIKARU_CHANGE_STOP = 1 << 6,
    HIKARU_CHANGE_TERMINAL = 1 << 7
};

struct hikaru_change_set {
    unsigned flags;
    int output_id;
    int view_id;
    uint64_t serial;
};

struct hikaru_output {
    char name[HIKARU_NAME_LEN];
    int width;
    int height;
    int refresh_mhz;
    float scale;
    enum hikaru_output_transform transform;
    int id;
    int workspace_index;
    hikaru_output_state state;
    hikaru_output_state previous_state;
    struct hikaru_output_config pending;
    uint64_t config_serial;
};

struct hikaru_mark {
    char name[HIKARU_NAME_LEN];
    int view_id;
    bool valid;
};

struct hikaru_focus {
    int output_id;
    int workspace_index;
    int sheet_index;
    int view_index;
};

enum hikaru_action_type {
    HIKARU_ACTION_FOCUS_VIEW,
    HIKARU_ACTION_FOCUS_NEXT,
    HIKARU_ACTION_FOCUS_PREVIOUS,
    HIKARU_ACTION_CLOSE,
    HIKARU_ACTION_STOP,
    HIKARU_ACTION_TERMINAL,
    HIKARU_ACTION_POINTER_MOVE,
    HIKARU_ACTION_POINTER_SURFACE
};

struct hikaru_action {
    enum hikaru_action_type type;
    int target_id;
    double x;
    double y;
};

struct hikaru_input_state {
    int keyboard_count;
    int pointer_count;
    double pointer_x;
    double pointer_y;
    int pointer_surface_id;
    bool stop_requested;
    uint32_t pressed_keys[32];
    size_t pressed_key_count;
};

typedef struct hikaru_state {
    struct hikaru_client clients[HIKARU_MAX_CLIENTS];
    struct hikaru_surface_node surfaces[HIKARU_MAX_SURFACES];
    struct hikaru_workspace workspaces[HIKARU_MAX_WORKSPACES];
    struct hikaru_sheet sheets[HIKARU_MAX_SHEETS];
    struct hikaru_view views[HIKARU_MAX_VIEWS];
    struct hikaru_output outputs[HIKARU_MAX_OUTPUTS];
    struct hikaru_mark marks[HIKARU_MAX_MARKS];
    int workspace_count;
    int sheet_count;
    int view_count;
    int next_view_id;
    int output_count;
    int next_output_id;
    int mark_count;
    int client_count;
    int next_client_id;
    int surface_count;
    int next_surface_id;
    int selection_client_id;
    struct hikaru_focus focus;
    struct hikaru_input_state input;
} hikaru_state;

void hikaru_state_init(struct hikaru_state *state);
bool hikaru_state_is_valid(const struct hikaru_state *state);
int hikaru_state_client_index_from_id(const struct hikaru_state *state, int client_id);
int hikaru_state_surface_index_from_id(const struct hikaru_state *state, int surface_id);
int hikaru_state_view_index_from_id(const struct hikaru_state *state, int view_id);
int hikaru_state_connect_client(struct hikaru_state *state);
int hikaru_state_create_surface(struct hikaru_state *state, int client_id);
bool hikaru_state_surface_tree(const struct hikaru_state *state, int surface_id,
    struct hikaru_surface_tree *tree);
bool hikaru_state_surface_role(struct hikaru_state *state, int surface_id,
    enum hikaru_surface_role role, int parent_id);
int hikaru_state_manage_view(struct hikaru_state *state, int surface_id,
    struct hikaru_change_set *changes);
bool hikaru_state_surface_map(struct hikaru_state *state, int surface_id, bool mapped,
    struct hikaru_change_set *changes);
bool hikaru_state_destroy_surface(struct hikaru_state *state, int surface_id,
    struct hikaru_change_set *changes);
bool hikaru_state_disconnect_client(struct hikaru_state *state, int client_id,
    struct hikaru_change_set *changes);
bool hikaru_state_parent_view(struct hikaru_state *state, int view_id, int parent_view_id);
bool hikaru_state_view_size(struct hikaru_state *state, int view_id, int width, int height,
    struct hikaru_change_set *changes);
bool hikaru_state_view_presentation(const struct hikaru_state *state, int view_id,
    struct hikaru_view_presentation *presentation);
bool hikaru_state_request_selection(struct hikaru_state *state, int client_id, bool has_source,
    struct hikaru_change_set *changes);
void hikaru_state_clear_selection(struct hikaru_state *state);
bool hikaru_state_apply_action(struct hikaru_state *state, const struct hikaru_action *action,
    struct hikaru_change_set *changes);
bool hikaru_state_input_devices(struct hikaru_state *state, int keyboards, int pointers);
void hikaru_state_input_key(struct hikaru_state *state, uint32_t keycode, bool pressed);
bool hikaru_state_add_workspace(struct hikaru_state *state, const char *name);
bool hikaru_state_add_sheet(struct hikaru_state *state, int workspace_index, const char *name);
bool hikaru_state_add_view(struct hikaru_state *state, const char *title, int workspace_index, int sheet_index);
bool hikaru_state_destroy_view(struct hikaru_state *state, int view_index);
bool hikaru_state_set_focus(struct hikaru_state *state, int workspace_index, int sheet_index, int view_index);
int hikaru_state_output_index_from_id(const struct hikaru_state *state, int output_id);
bool hikaru_state_detect_output(struct hikaru_state *state, const char *name);
bool hikaru_state_create_output(struct hikaru_state *state, int output_id);
bool hikaru_state_prepare_output(struct hikaru_state *state, int output_id,
    const struct hikaru_output_config *config, struct hikaru_change_set *changes);
bool hikaru_state_finish_output(struct hikaru_state *state,
    const struct hikaru_change_set *changes, bool accepted);
bool hikaru_state_output_geometry(const struct hikaru_state *state, int output_id,
    struct hikaru_box *geometry);
bool hikaru_state_add_output(struct hikaru_state *state, const char *name, int width, int height);
bool hikaru_state_configure_output(struct hikaru_state *state, int output_index, int width, int height);
bool hikaru_state_disable_output(struct hikaru_state *state, int output_index);
bool hikaru_state_destroy_output(struct hikaru_state *state, int output_index);
bool hikaru_state_reassign_output_workspace(struct hikaru_state *state, int output_index, int workspace_index);
bool hikaru_state_set_mark(struct hikaru_state *state, const char *name, int view_id);
bool hikaru_state_clear_mark(struct hikaru_state *state, const char *name);

#endif
