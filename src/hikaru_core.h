#ifndef HIKARU_CORE_H
#define HIKARU_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HIKARU_MAX_WORKSPACES 6
#define HIKARU_MAX_SHEETS_PER_WORKSPACE 6
#define HIKARU_MAX_SHEETS (HIKARU_MAX_WORKSPACES * HIKARU_MAX_SHEETS_PER_WORKSPACE)
#define HIKARU_MAX_VIEWS 128
#define HIKARU_MAX_OUTPUTS 8
#define HIKARU_MAX_MARKS 64
#define HIKARU_MAX_CLIENTS 128
#define HIKARU_MAX_SURFACES 1024
#define HIKARU_MAX_GROUPS 32

/* Preferred minimum logical edge of a tiled grid cell. Smaller outputs still
 * show one cell rather than overlapping or discarding views. */
#define HIKARU_GRID_MIN_TILE 160
/* A usable area wider than 16:9 centers one tiled window at this ratio.
 * Fullscreen and maximize still cover the output. */
#define HIKARU_GRID_WIDE_NUM 16
#define HIKARU_GRID_WIDE_DEN 9

/* The tables are everybody's. The clients of jails together may fill half of
 * each, and nobody but the locker the last places: whatever the others open,
 * a locked session can be unlocked. */
#define HIKARU_LOCKER_CLIENTS 4
#define HIKARU_LOCKER_SURFACES 32
#define HIKARU_MAX_JAILS 16
/* Width of the frame that marks a window from a jail, inside its border, and
 * the menus of such a window. */
#define HIKARU_JAIL_FRAME_PX 4
/* The largest cursor that a client from a jail may set, in logical pixels.
 * It is drawn over everything and has no frame. */
#define HIKARU_JAIL_CURSOR_MAX 128

#define HIKARU_NAME_LEN 32
#define HIKARU_TITLE_LEN 256
/* EDID serials are short. Longer strings are truncated on both sides of a match. */
#define HIKARU_OUTPUT_SERIAL_LEN 64
#define HIKARU_MAX_WINDOW_RULES 32
/* One credit per terminal/exec. A failed spawn can still grant the next client. */
#define HIKARU_LAUNCH_FOCUS_MAX 8

enum hikaru_layout_mode {
    HIKARU_LAYOUT_SPLIT = 0,
    HIKARU_LAYOUT_STACK,
    HIKARU_LAYOUT_FULL,
    HIKARU_LAYOUT_GRID,
    /* One column per tiled view. The focused column is scrolled into the output. */
    HIKARU_LAYOUT_SCROLL
};

enum hikaru_view_arrangement {
    HIKARU_ARRANGE_TILED = 0,
    HIKARU_ARRANGE_FLOATING,
    HIKARU_ARRANGE_MAXIMIZED,
    HIKARU_ARRANGE_FULLSCREEN
};

enum hikaru_edge {
    HIKARU_EDGE_TOP = 1 << 0,
    HIKARU_EDGE_BOTTOM = 1 << 1,
    HIKARU_EDGE_LEFT = 1 << 2,
    HIKARU_EDGE_RIGHT = 1 << 3
};

enum hikaru_direction {
    HIKARU_DIR_LEFT = 0,
    HIKARU_DIR_DOWN,
    HIKARU_DIR_UP,
    HIKARU_DIR_RIGHT
};

struct hikaru_color {
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

struct hikaru_appearance {
    int border_px;
    int gap_inner;
    int gap_outer;
    struct hikaru_color background;
    struct hikaru_color focused;
    struct hikaru_color inactive;
    struct hikaru_color unfocused;
    struct hikaru_color urgent;
    /* Inside margin that starts a pointer resize. 0 leaves the edge to the client. */
    int resize_edge_px;
    /* 0 snaps geometry. A positive value lerps position and then stops. */
    int animation_ms;
};

enum hikaru_blur {
    HIKARU_BLUR_OFF = 0,
    /* Flat opacity on unfocused window buffers. wlroots 0.20 has no blur pass. */
    HIKARU_BLUR_DIM
};

enum hikaru_input_mode {
    HIKARU_MODE_NORMAL = 0,
    HIKARU_MODE_MOVE,
    HIKARU_MODE_RESIZE,
    HIKARU_MODE_MARK,
    HIKARU_MODE_MARK_JUMP,
    HIKARU_MODE_GROUP,
    HIKARU_MODE_SHEET,
    HIKARU_MODE_WORKSPACE,
    HIKARU_MODE_OVERVIEW
};

enum hikaru_lock_phase {
    HIKARU_LOCK_NORMAL = 0,
    HIKARU_LOCK_LOCKING,
    HIKARU_LOCK_LOCKED,
    HIKARU_LOCK_UNLOCKING
};

enum hikaru_client_phase {
    HIKARU_CLIENT_CONNECTING = 0,
    HIKARU_CLIENT_CONNECTED,
    HIKARU_CLIENT_SURFACES_CREATED,
    HIKARU_CLIENT_MAPPED,
    HIKARU_CLIENT_ACTIVE,
    HIKARU_CLIENT_UNMAPPING,
    HIKARU_CLIENT_DESTROYING,
    HIKARU_CLIENT_DESTROYED
};

struct hikaru_workspace {
    char name[HIKARU_NAME_LEN];
    int id;
    int last_sheet_index;
};

struct hikaru_sheet {
    char name[HIKARU_NAME_LEN];
    int workspace_index;
    int id;
    int last_view_id;
    enum hikaru_layout_mode layout;
    /* Last tiled view that selected the visible grid page. -1 if unset. */
    int grid_anchor_id;
};

struct hikaru_group {
    char name[HIKARU_NAME_LEN];
    int id;
    bool hidden;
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

/* The label of a client that is not from here, and nobody can say from where.
 * No jail in the configuration may be called that. */
#define HIKARU_JAIL_UNKNOWN "unknown"

/* A jail, a guest, or a container whose windows are marked (ADR 0031). */
struct hikaru_jail {
    char name[HIKARU_NAME_LEN];
    struct hikaru_color color;
};

/* What the kernel says about the process at the other end of a socket. */
enum hikaru_peer_place {
    /* It runs where Hikaru runs. */
    HIKARU_PEER_HERE = 0,
    /* It runs in a jail of this system. */
    HIKARU_PEER_JAILED,
    /* It is not shown to us: in a jail (security.bsd.see_jail_proc=0),
     * somebody else's, or gone already. */
    HIKARU_PEER_HIDDEN
};

struct hikaru_client {
    int id;
    enum hikaru_client_phase phase;
    /* The jail it is from, or empty for this system. Decided when it connects,
     * by hikaru_jail_label. This says where a window comes from, for the
     * person in front of it. It is a hint and NOT a trust boundary. */
    char jail[HIKARU_NAME_LEN];
    bool locker;
    /* Set on the client that connects after terminal/exec. Cleared on its first map. */
    bool focus_on_map;
    /* Belongs to a program that the user started to copy the screen. */
    bool capture_granted;
};

enum hikaru_rule_arrangement {
    HIKARU_RULE_ARRANGE_UNSET = 0,
    HIKARU_RULE_ARRANGE_TILED,
    HIKARU_RULE_ARRANGE_FLOATING
};

/* Filters on a window rule. ANY matches a toplevel and a dialog. */
enum hikaru_rule_type {
    HIKARU_RULE_TYPE_ANY = 0,
    HIKARU_RULE_TYPE_NORMAL,
    HIKARU_RULE_TYPE_DIALOG
};

struct hikaru_window_rule {
    char app_id[HIKARU_TITLE_LEN];
    /* Empty matches any title. Otherwise a case-sensitive substring. */
    char title[HIKARU_TITLE_LEN];
    char workspace[HIKARU_NAME_LEN];
    /* -1 leaves the sheet alone. Otherwise a 0-based ordinal in the workspace. */
    int sheet_ordinal;
    enum hikaru_rule_arrangement arrangement;
    enum hikaru_rule_type type;
};

enum hikaru_shortcut_inhibit {
    HIKARU_SHORTCUT_INHIBIT_ON = 0,
    HIKARU_SHORTCUT_INHIBIT_FULLSCREEN,
    HIKARU_SHORTCUT_INHIBIT_OFF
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
    char title[HIKARU_TITLE_LEN];
    char app_id[HIKARU_TITLE_LEN];
    int id;
    int surface_id;
    int parent_view_id;
    int width;
    int height;
    int workspace_index;
    int sheet_index;
    int group_id;
    int stack_rank;
    int floating_x;
    int floating_y;
    enum hikaru_view_arrangement arrangement;
    enum hikaru_view_arrangement restored_arrangement;
    int content_type;
    bool mapped;
    bool focused;
    bool minimized;
    bool close_requested;
    bool urgent;
    /* A window of wl-copy or wl-paste that has not had the keyboard yet. */
    bool clipboard_waits;
    int tile_order;
    int tile_span;
    int tile_span_y;
    /* Last committed xdg window geometry. This is content size, not the outer box. */
    int committed_width;
    int committed_height;
    int min_width;
    int min_height;
    int max_width;
    int max_height;
    /* width/height and floating_x/y are an intentional outer floating box. */
    bool floating_valid;
    /* Membership survives hide. Stashed views are omitted from layout. */
    bool scratchpad_member;
    bool scratchpad_stashed;
    /* Highest window-rule score already applied. -1 until the first match. */
    int rule_match_score;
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
    int x;
    int y;
    bool custom_position;
    /* Desired variable refresh. A backend that cannot do it rejects the commit. */
    bool adaptive_sync;
};

struct hikaru_box {
    int x;
    int y;
    int width;
    int height;
};

/* Stacking bands, bottom to top. Inside a band, the more recently focused
 * window is higher (stack_rank). */
enum hikaru_stack_layer {
    HIKARU_STACK_TILED,
    HIKARU_STACK_FLOATING,
    HIKARU_STACK_FULLSCREEN
};

struct hikaru_view_presentation {
    struct hikaru_box geometry;
    int output_id;
    bool visible;
    bool activated;
    unsigned tiled_edges;
    enum hikaru_stack_layer stack_layer;
    /* The layout chose the size: what the client draws past geometry is cut
     * off instead of covering a neighbor. */
    bool clip_content;
};

enum hikaru_change_flag {
    HIKARU_CHANGE_OUTPUT_CONFIGURE = 1 << 0,
    HIKARU_CHANGE_VIEWS = 1 << 1,
    HIKARU_CHANGE_FOCUS = 1 << 2,
    HIKARU_CHANGE_SELECTION = 1 << 3,
    HIKARU_CHANGE_CURSOR = 1 << 4,
    HIKARU_CHANGE_CLOSE = 1 << 5,
    HIKARU_CHANGE_STOP = 1 << 6,
    HIKARU_CHANGE_TERMINAL = 1 << 7,
    HIKARU_CHANGE_LOCK = 1 << 8,
    HIKARU_CHANGE_MODE = 1 << 9,
    HIKARU_CHANGE_RELOAD = 1 << 10,
    /* Something about state.carry. */
    HIKARU_CHANGE_CARRY = 1 << 11,
    HIKARU_CHANGE_LOCKER = 1 << 12,
    HIKARU_CHANGE_OUTPUT_LAYOUT = 1 << 13,
    HIKARU_CHANGE_MARKS = 1 << 14,
    HIKARU_CHANGE_EXEC = 1 << 15,
    HIKARU_CHANGE_OUTPUT_POWER = 1 << 16,
    /* A title or app_id changed: nothing to lay out, only to report. */
    HIKARU_CHANGE_TITLE = 1 << 17
};

/* Copied, for Ctrl+V, and marked, for the middle button. */
enum hikaru_selection {
    HIKARU_SELECTION_CLIPBOARD,
    HIKARU_SELECTION_PRIMARY,
    HIKARU_SELECTION_COUNT
};

#define HIKARU_SELECTION_NONE -1
/* Not a client's: a text that Hikaru itself has. */
#define HIKARU_SELECTION_KEPT -2

/* What is pasted in one place, which is this system or a jail. A window is
 * offered what was copied in its own place and nothing else. A place where
 * nothing is offered has no entry. The contents are never in Core. */
struct hikaru_clipboard {
    /* Empty: this system. */
    char jail[HIKARU_NAME_LEN];
    /* A client from there, or one of the above. */
    int owner[HIKARU_SELECTION_COUNT];
};

/* A text on its way from the clipboard of one place into that of another. It
 * takes a key at each end, so nothing gets across that the user did not send,
 * and Hikaru reads it at the first one: what the program copies later is not
 * in it. The text itself is not in Core. */
enum hikaru_carry_phase {
    HIKARU_CARRY_NONE,
    /* The program that copied it is asked for it. */
    HIKARU_CARRY_TAKING,
    HIKARU_CARRY_TAKEN,
    /* It is in the other clipboard now, and carried no more. */
    HIKARU_CARRY_GIVEN
};

struct hikaru_carry {
    enum hikaru_carry_phase phase;
    /* Another one with each take. */
    unsigned number;
    /* Jails, or empty: this system. */
    char from[HIKARU_NAME_LEN];
    char to[HIKARU_NAME_LEN];
    /* In characters, for the user to compare with what they copied. */
    int length;
};

struct hikaru_change_set {
    unsigned flags;
    int output_id;
    int view_id;
    int command_index;
    uint64_t serial;
};

struct hikaru_output {
    char name[HIKARU_NAME_LEN];
    char serial[HIKARU_OUTPUT_SERIAL_LEN];
    int width;
    int height;
    int refresh_mhz;
    float scale;
    enum hikaru_output_transform transform;
    int id;
    int workspace_index;
    int layout_x;
    int layout_y;
    bool layout_explicit;
    int inset_top;
    int inset_right;
    int inset_bottom;
    int inset_left;
    hikaru_output_state state;
    hikaru_output_state previous_state;
    struct hikaru_output_config pending;
    uint64_t config_serial;
    bool powered;
    bool adaptive_sync;
};

enum hikaru_paused_output_progress {
    /* Expected back. Its workspace waits for it. */
    HIKARU_PAUSED_OUTPUT_AWAITED,
    /* The seat came back with other outputs and without this one. Should it
     * still come, it gets its configuration, and its workspace when free. */
    HIKARU_PAUSED_OUTPUT_MISSING,
    HIKARU_PAUSED_OUTPUT_RETURNED
};

/* An output as it was when the seat was given up. */
struct hikaru_paused_output {
    char name[HIKARU_NAME_LEN];
    char serial[HIKARU_OUTPUT_SERIAL_LEN];
    struct hikaru_output_config config;
    int workspace_index;
    enum hikaru_paused_output_progress progress;
};

/* The seat is given up for another virtual terminal or for suspend. The DRM
 * backend then takes every output away and later announces them as new ones,
 * which is not an unplug: they return to what they showed (ADR 0028). */
struct hikaru_seat_pause {
    /* From the first output taken away until hikaru_state_resume_outputs. */
    bool active;
    int output_count;
    /* In the order Core had them, which places outputs without a position. */
    struct hikaru_paused_output outputs[HIKARU_MAX_OUTPUTS];
};

#define HIKARU_IDLE_MAX_SECONDS 86400

/* The lock of a session nobody uses (ADR 0029). Times are milliseconds of one
 * monotonic clock, which the adapters read. */
struct hikaru_idle_state {
    /* Seconds without input. 0 switches the lock off. */
    int lock_after;
    /* The same while a window in sight asks to keep the screen awake, as for a
     * film. Never less than lock_after; with 0 such a window holds the lock
     * off for as long as it likes. */
    int lock_limit;
    bool inhibited;
    int64_t last_input_ms;
    /* The last input, or the end of the last such request. */
    int64_t waiting_since_ms;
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
    HIKARU_ACTION_POINTER_SURFACE,
    HIKARU_ACTION_WORKSPACE,
    HIKARU_ACTION_SHEET,
    HIKARU_ACTION_MOVE_SHEET,
    HIKARU_ACTION_MOVE_WORKSPACE,
    HIKARU_ACTION_MOVE_OUTPUT,
    HIKARU_ACTION_MARK_SET,
    HIKARU_ACTION_MARK_JUMP,
    HIKARU_ACTION_MARK_CLEAR,
    HIKARU_ACTION_GROUP_ASSIGN,
    HIKARU_ACTION_GROUP_TOGGLE,
    HIKARU_ACTION_LAYOUT_CYCLE,
    HIKARU_ACTION_TOGGLE_FLOAT,
    HIKARU_ACTION_MAXIMIZE,
    HIKARU_ACTION_FULLSCREEN,
    HIKARU_ACTION_MINIMIZE,
    HIKARU_ACTION_MODE,
    HIKARU_ACTION_MODE_SYMBOL,
    HIKARU_ACTION_LOCK,
    HIKARU_ACTION_LOCK_READY,
    HIKARU_ACTION_UNLOCK,
    HIKARU_ACTION_LOCKER,
    HIKARU_ACTION_RELOAD,
    HIKARU_ACTION_RESIZE_EDGES,
    HIKARU_ACTION_FOCUS_DIR,
    HIKARU_ACTION_MOVE_DIR,
    HIKARU_ACTION_EXEC,
    HIKARU_ACTION_SCRATCHPAD,
    HIKARU_ACTION_LAYOUT,
    HIKARU_ACTION_FOCUS_URGENT,
    HIKARU_ACTION_FOCUS_BACK,
    HIKARU_ACTION_WORKSPACE_BACK,
    HIKARU_ACTION_FOCUS_OUTPUT,
    /* Focus the view under the pointer when focus_follows_mouse is set. */
    HIKARU_ACTION_POINTER_FOCUS,
    HIKARU_ACTION_SHEET_NEXT,
    HIKARU_ACTION_SHEET_PREVIOUS,
    HIKARU_ACTION_WORKSPACE_NEXT,
    HIKARU_ACTION_WORKSPACE_PREVIOUS,
    HIKARU_ACTION_GROUP_NEXT,
    HIKARU_ACTION_GROUP_ONLY,
    HIKARU_ACTION_GROUP_CONSUME,
    /* The target is the client that has the keyboard. */
    HIKARU_ACTION_CLIPBOARD_TAKE,
    HIKARU_ACTION_CLIPBOARD_GIVE
};

/* Classified from a completed swipe. Pinch and hold use the later values. */
enum hikaru_gesture_direction {
    HIKARU_GESTURE_NONE = 0,
    HIKARU_GESTURE_LEFT,
    HIKARU_GESTURE_RIGHT,
    HIKARU_GESTURE_UP,
    HIKARU_GESTURE_DOWN,
    HIKARU_GESTURE_IN,
    HIKARU_GESTURE_OUT
};

struct hikaru_action {
    enum hikaru_action_type type;
    int target_id;
    double x;
    double y;
    uint32_t edges;
};

struct hikaru_input_state {
    int keyboard_count;
    int pointer_count;
    int touch_count;
    double pointer_x;
    double pointer_y;
    int pointer_surface_id;
    bool stop_requested;
    uint32_t pressed_keys[32];
    size_t pressed_key_count;
    int grab_view_id;
    int grab_origin_x;
    int grab_origin_y;
    int grab_geom_x;
    int grab_geom_y;
    int grab_width;
    int grab_height;
    uint32_t resize_edges;
};

/* Who may copy the screen while the session is not locked (ADR 0030). */
enum hikaru_capture_policy {
    /* Every client that can bind the protocol; sandboxed ones and those from
     * jails cannot. */
    HIKARU_CAPTURE_ANY = 0,
    /* Clients with a grant: commands the configuration names, started by
     * their key. */
    HIKARU_CAPTURE_COMMANDS,
    HIKARU_CAPTURE_OFF
};

struct hikaru_security_state {
    bool capture_advertised;
    bool session_contents_exposed;
    enum hikaru_capture_policy capture;
};

typedef struct hikaru_state {
    struct hikaru_client clients[HIKARU_MAX_CLIENTS];
    struct hikaru_surface_node surfaces[HIKARU_MAX_SURFACES];
    struct hikaru_workspace workspaces[HIKARU_MAX_WORKSPACES];
    struct hikaru_sheet sheets[HIKARU_MAX_SHEETS];
    struct hikaru_view views[HIKARU_MAX_VIEWS];
    struct hikaru_output outputs[HIKARU_MAX_OUTPUTS];
    struct hikaru_mark marks[HIKARU_MAX_MARKS];
    struct hikaru_group groups[HIKARU_MAX_GROUPS];
    int workspace_count;
    int sheet_count;
    int view_count;
    int next_view_id;
    int output_count;
    int next_output_id;
    struct hikaru_seat_pause seat_pause;
    int mark_count;
    int client_count;
    int next_client_id;
    int surface_count;
    int next_surface_id;
    int group_count;
    int next_group_id;
    int next_stack_rank;
    struct hikaru_window_rule window_rules[HIKARU_MAX_WINDOW_RULES];
    int window_rule_count;
    enum hikaru_shortcut_inhibit shortcut_inhibit;
    int launch_focus;
    /* -1 when unset. A shown scratchpad restores this view id on hide. */
    int scratchpad_return_id;
    int scratchpad_recent_id;
    /* The window that has lent the keyboard to a clipboard tool, or -1. */
    int clipboard_return_id;
    /* -1 when unset. focus-back toggles to this view id. */
    int focus_return_id;
    /* -1 when unset. workspace-back toggles to this workspace index. */
    int workspace_return_index;
    /* 0 leaves gamma to an external client. Otherwise kelvin, 1000..25000. */
    int gamma_temperature;
    /* When set, pointer motion focuses the view under the cursor. */
    bool focus_follows_mouse;
    /* Local clock window. Outside it the effective temperature is 6500. */
    bool night_light;
    int night_light_from;
    int night_light_to;
    int night_light_temperature;
    struct hikaru_idle_state idle;
    struct hikaru_jail jails[HIKARU_MAX_JAILS];
    int jail_count;
    bool allow_tearing;
    enum hikaru_blur blur;
    struct hikaru_clipboard clipboards[HIKARU_MAX_CLIENTS];
    int clipboard_count;
    struct hikaru_carry carry;
    enum hikaru_input_mode mode;
    int mode_target;
    enum hikaru_lock_phase lock;
    struct hikaru_security_state security;
    struct hikaru_appearance appearance;
    struct hikaru_focus focus;
    struct hikaru_input_state input;
} hikaru_state;

void hikaru_state_init(struct hikaru_state *state);
bool hikaru_state_is_valid(const struct hikaru_state *state);
int hikaru_state_client_index_from_id(const struct hikaru_state *state, int client_id);
int hikaru_state_surface_index_from_id(const struct hikaru_state *state, int surface_id);
int hikaru_state_view_index_from_id(const struct hikaru_state *state, int view_id);
int hikaru_state_group_index_from_id(const struct hikaru_state *state, int group_id);
int hikaru_state_first_sheet(const struct hikaru_state *state, int workspace_index);
int hikaru_state_sheet_ordinal(const struct hikaru_state *state, int workspace_index, int ordinal);
int hikaru_state_connect_client(struct hikaru_state *state);
/* A client from the jail of this name (see hikaru_jail_label), and the
 * program that asks for the password of a locked session. */
int hikaru_state_connect_jailed(struct hikaru_state *state, const char *jail);
int hikaru_state_connect_locker(struct hikaru_state *state);
/* Where a client is from: empty for this system. socket_jail is the jail whose
 * socket it came through, or NULL for the session's own. The kernel's word
 * counts first; a process it does not show is taken for a jailed one. */
void hikaru_jail_label(char label[HIKARU_NAME_LEN], const char *socket_jail, enum hikaru_peer_place place,
    const char *kernel_jail);
/* The jail of a client or of a view's client, or NULL. */
const char *hikaru_state_client_jail(const struct hikaru_state *state, int client_id);
const char *hikaru_state_view_jail(const struct hikaru_state *state, int view_id);
/* Whether a view gets the focus because its program asks for it (activation,
 * fullscreen, maximize). One from a jail does only while the focus is in that
 * jail already, or nowhere, and never while the session is locked: what the
 * user types is for the window they chose. */
bool hikaru_state_view_may_take_focus(const struct hikaru_state *state, int view_id);
/* The color of its frame. A jail within a jail has the outer one's unless it
 * has one of its own. */
struct hikaru_color hikaru_state_jail_color(const struct hikaru_state *state, const char *jail);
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
/* border_px for every view, or 0 when the box is too small for it. */
int hikaru_border_inset(const struct hikaru_state *state, int outer_width, int outer_height);
/* From a view's edge to its content: the border, and the frame of a jail. */
int hikaru_state_view_inset(const struct hikaru_state *state, int view_id, int outer_width, int outer_height);
/* Edges of an inside margin. A window smaller than twice the margin returns none. */
uint32_t hikaru_pointer_resize_edges(const struct hikaru_box *geometry,
    double x, double y, int margin);
/* Horizontal when |dx| is larger. Below 15 logical pixels on both axes is none. */
enum hikaru_gesture_direction hikaru_gesture_direction(double dx, double dy);
struct hikaru_box hikaru_lerp_box(struct hikaru_box from, struct hikaru_box to,
    int elapsed_ms, int duration_ms);
#define HIKARU_NEUTRAL_TEMPERATURE 6500
/* Writes a color-temperature ramp. 6500 is near identity. 1000 is red. */
bool hikaru_gamma_ramp(uint16_t *red, uint16_t *green, uint16_t *blue,
    size_t size, int temperature);
/* minute_of_day is 0..1439. Night light off returns gamma_temperature.
 * Inside the window returns night_light_temperature. Outside returns 6500. */
int hikaru_effective_gamma_temperature(const struct hikaru_state *state, int minute_of_day);
/* Milliseconds until the next night-light boundary. -1 when the schedule is off. */
int hikaru_night_light_delay_ms(const struct hikaru_state *state, int minute_of_day, int second);
/* Fullscreen video or game on this output, and only when allow_tearing is set. */
bool hikaru_tearing_wanted(const struct hikaru_state *state, int output_id);
bool hikaru_state_view_size(struct hikaru_state *state, int view_id, int width, int height,
    struct hikaru_change_set *changes);
/* Record a client commit. Does not replace an established outer floating box
 * with the committed content size. */
bool hikaru_state_view_commit_content(struct hikaru_state *state, int view_id,
    int width, int height, int min_width, int min_height, int max_width, int max_height,
    struct hikaru_change_set *changes);
bool hikaru_state_view_float(struct hikaru_state *state, int view_id, int x, int y, int width, int height,
    struct hikaru_change_set *changes);
bool hikaru_state_view_arrangement(struct hikaru_state *state, int view_id,
    enum hikaru_view_arrangement arrangement, struct hikaru_change_set *changes);
bool hikaru_state_view_minimize(struct hikaru_state *state, int view_id, bool minimized,
    struct hikaru_change_set *changes);
bool hikaru_state_view_content_type(struct hikaru_state *state, int view_id, int content_type,
    struct hikaru_change_set *changes);
/* `changes` may be NULL. A more specific window rule is applied when the title changes. */
bool hikaru_state_view_title(struct hikaru_state *state, int view_id, const char *title,
    struct hikaru_change_set *changes);
bool hikaru_state_view_app_id(struct hikaru_state *state, int view_id, const char *app_id,
    struct hikaru_change_set *changes);
bool hikaru_state_set_output_serial(struct hikaru_state *state, int output_id, const char *serial);
/* `fullscreen` is the focused surface's view arrangement, not a global mode. */
bool hikaru_shortcut_inhibit_allowed(const struct hikaru_state *state, bool fullscreen);
bool hikaru_state_view_presentation(const struct hikaru_state *state, int view_id,
    struct hikaru_view_presentation *presentation);
/* A client copied something, or without a source takes back what is offered in
 * its place. Only the one whose window has the focus may. */
bool hikaru_state_request_selection(struct hikaru_state *state, enum hikaru_selection selection, int client_id,
    bool has_source, struct hikaru_change_set *changes);
/* XWayland may own selection without native keyboard focus. Unknown clients and
 * non-NORMAL lock still refuse. It takes back only its own. */
bool hikaru_state_bridge_selection(struct hikaru_state *state, enum hikaru_selection selection, int client_id,
    bool has_source, struct hikaru_change_set *changes);
/* What was offered in this jail, NULL: on this system, is gone. */
void hikaru_state_clear_selection(struct hikaru_state *state, enum hikaru_selection selection, const char *jail);
/* Hikaru has a text to offer there, and will not need another program for it. */
bool hikaru_state_keep_selection(struct hikaru_state *state, enum hikaru_selection selection, const char *jail);
/* The client whose copy is pasted there, or HIKARU_SELECTION_NONE or _KEPT. */
int hikaru_state_selection_owner(const struct hikaru_state *state, enum hikaru_selection selection,
    const char *jail);
/* The text that a take has asked for is this long, or 0: it did not come. */
bool hikaru_state_carry_taken(struct hikaru_state *state, int length, struct hikaru_change_set *changes);
/* The jail of the window in focus, or NULL. */
const char *hikaru_state_focus_jail(const struct hikaru_state *state);
bool hikaru_state_apply_action(struct hikaru_state *state, const struct hikaru_action *action,
    struct hikaru_change_set *changes);
bool hikaru_action_parse(const char *name, struct hikaru_action *action);
bool hikaru_state_input_devices(struct hikaru_state *state, int keyboards, int pointers);
bool hikaru_state_input_touches(struct hikaru_state *state, int touches);
void hikaru_state_input_key(struct hikaru_state *state, uint32_t keycode, bool pressed);
bool hikaru_state_add_workspace(struct hikaru_state *state, const char *name);
bool hikaru_state_add_sheet(struct hikaru_state *state, int workspace_index, const char *name);
bool hikaru_state_ensure_sheets(struct hikaru_state *state, int workspace_index, int count);
bool hikaru_state_set_sheet_layout(struct hikaru_state *state, int sheet_index,
    enum hikaru_layout_mode layout);
bool hikaru_state_add_view(struct hikaru_state *state, const char *title, int workspace_index, int sheet_index);
bool hikaru_state_destroy_view(struct hikaru_state *state, int view_index);
bool hikaru_state_set_focus(struct hikaru_state *state, int workspace_index, int sheet_index, int view_index);
int hikaru_state_output_index_from_id(const struct hikaru_state *state, int output_id);
bool hikaru_state_detect_output(struct hikaru_state *state, const char *name);
bool hikaru_state_create_output(struct hikaru_state *state, int output_id);
bool hikaru_output_config_is_valid(const struct hikaru_output_config *config);
bool hikaru_state_prepare_output(struct hikaru_state *state, int output_id,
    const struct hikaru_output_config *config, struct hikaru_change_set *changes);
bool hikaru_state_finish_output(struct hikaru_state *state,
    const struct hikaru_change_set *changes, bool accepted);
bool hikaru_state_output_geometry(const struct hikaru_state *state, int output_id,
    struct hikaru_box *geometry);
bool hikaru_state_add_output(struct hikaru_state *state, const char *name, int width, int height);
bool hikaru_state_configure_output(struct hikaru_state *state, int output_index, int width, int height);
bool hikaru_state_disable_output(struct hikaru_state *state, int output_index);
bool hikaru_state_set_output_power(struct hikaru_state *state, int output_id, bool powered,
    struct hikaru_change_set *changes);
bool hikaru_state_destroy_output(struct hikaru_state *state, int output_index);
/* Remembers every output, to call before the backend takes the first one away
 * with the seat. Further calls until the seat returns change nothing. */
void hikaru_state_pause_outputs(struct hikaru_state *state);
/* For an output just announced, with its serial set: whether it is a monitor
 * the pause took away, and the configuration it had. Another monitor on the
 * same connector gets false. Either way it is no longer expected. */
bool hikaru_state_claim_paused_output(struct hikaru_state *state, int output_id,
    struct hikaru_output_config *config);
/* The seat is back and the backend has announced what it found. Returns the
 * focus to the output that shows the focused workspace; false when no pause
 * was active. */
bool hikaru_state_resume_outputs(struct hikaru_state *state);
bool hikaru_state_reassign_output_workspace(struct hikaru_state *state, int output_index, int workspace_index);
bool hikaru_state_set_mark(struct hikaru_state *state, const char *name, int view_id);
bool hikaru_state_clear_mark(struct hikaru_state *state, const char *name);
int hikaru_state_mark_view(const struct hikaru_state *state, const char *name);
int hikaru_state_ensure_group(struct hikaru_state *state, const char *name);
bool hikaru_state_assign_group(struct hikaru_state *state, int view_id, int group_id);
/* Lasts until the client disconnects. False for an unknown client and for one
 * from a jail, which may never. */
bool hikaru_state_grant_capture(struct hikaru_state *state, int client_id);
/* Whether this client may copy the screen now. */
bool hikaru_state_may_capture(const struct hikaru_state *state, int client_id);
void hikaru_state_note_input(struct hikaru_state *state, int64_t now_ms);
/* Whether a window in sight asks to keep the screen awake. True when that is
 * news, which moves the time below. */
bool hikaru_state_set_idle_inhibited(struct hikaru_state *state, bool inhibited, int64_t now_ms);
/* Milliseconds until the session is to lock for want of input: 0 when it is
 * due, -1 when it is off, held off, or locked already. */
int64_t hikaru_state_idle_lock_delay(const struct hikaru_state *state, int64_t now_ms);
bool hikaru_state_set_lock(struct hikaru_state *state, enum hikaru_lock_phase phase,
    struct hikaru_change_set *changes);
bool hikaru_state_set_mode(struct hikaru_state *state, enum hikaru_input_mode mode,
    struct hikaru_change_set *changes);
bool hikaru_state_set_output_insets(struct hikaru_state *state, int output_id,
    int top, int right, int bottom, int left, struct hikaru_change_set *changes);
bool hikaru_state_view_set_urgent(struct hikaru_state *state, int view_id, bool urgent,
    struct hikaru_change_set *changes);

#endif
