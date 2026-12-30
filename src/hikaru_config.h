#ifndef HIKARU_CONFIG_H
#define HIKARU_CONFIG_H

#include "hikaru_core.h"

#include <stdint.h>
#include <xkbcommon/xkbcommon.h>

/* Three hours: a long film with nobody at the keyboard. */
#define HIKARU_IDLE_LIMIT_DEFAULT 10800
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
    /* Named by a capture line: may copy the screen when its key starts it. */
    bool capture;
};

/* One wildcard plus one profile per connected output. A named profile replaces
 * `*` entirely; fields are not merged. */
#define HIKARU_MAX_OUTPUT_PROFILES (HIKARU_MAX_OUTPUTS + 1)

enum hikaru_pointer_accel_profile {
    HIKARU_POINTER_ACCEL_DEFAULT = 0,
    HIKARU_POINTER_ACCEL_ADAPTIVE,
    HIKARU_POINTER_ACCEL_FLAT
};

enum hikaru_click_method {
    HIKARU_CLICK_DEFAULT = 0,
    HIKARU_CLICK_NONE,
    HIKARU_CLICK_BUTTON_AREAS,
    HIKARU_CLICK_CLICKFINGER
};

enum hikaru_send_events {
    HIKARU_SEND_EVENTS_DEFAULT = 0,
    HIKARU_SEND_EVENTS_ENABLED,
    HIKARU_SEND_EVENTS_DISABLED
};

enum hikaru_gesture_kind {
    HIKARU_GESTURE_SWIPE = 0,
    HIKARU_GESTURE_PINCH,
    HIKARU_GESTURE_HOLD
};

/* One wildcard plus named libinput devices. A later line for the same name
 * replaces that profile. Effective settings field-merge global, then `*`,
 * then the device name. */
#define HIKARU_MAX_INPUT_PROFILES 16
#define HIKARU_INPUT_NAME_LEN 128

struct hikaru_input_profile {
    char name[HIKARU_INPUT_NAME_LEN];
    bool has_tap;
    bool tap_to_click;
    bool has_natural_scroll;
    bool natural_scroll;
    bool has_dwt;
    bool disable_while_typing;
    bool has_middle;
    bool middle_emulation;
    bool has_left_handed;
    bool left_handed;
    bool has_accel;
    double accel;
    enum hikaru_pointer_accel_profile accel_profile;
    enum hikaru_click_method click_method;
    bool has_drag_lock;
    bool drag_lock;
    bool has_scroll_factor;
    double scroll_factor;
    bool has_calibration;
    double calibration[6];
    enum hikaru_send_events send_events;
    bool has_map_output;
    char map_output[HIKARU_NAME_LEN];
};

struct hikaru_input_settings {
    bool tap_to_click;
    bool natural_scroll;
    bool disable_while_typing;
    bool middle_emulation;
    bool has_left_handed;
    bool left_handed;
    bool has_pointer_accel;
    double pointer_accel;
    enum hikaru_pointer_accel_profile pointer_accel_profile;
    enum hikaru_click_method click_method;
    bool has_drag_lock;
    bool drag_lock;
    bool has_scroll_factor;
    double scroll_factor;
    bool has_calibration;
    double calibration[6];
    enum hikaru_send_events send_events;
    bool has_map_output;
    char map_output[HIKARU_NAME_LEN];
};

struct hikaru_output_profile {
    char name[HIKARU_NAME_LEN];
    char serial[HIKARU_OUTPUT_SERIAL_LEN];
    bool has_mode;
    int width;
    int height;
    int refresh_mhz;
    bool has_position;
    int x;
    int y;
    bool has_scale;
    float scale;
    bool has_transform;
    enum hikaru_output_transform transform;
    /* -1 leaves the base enabled bit unchanged. 0 disables. 1 enables. */
    int enabled;
    bool has_adaptive_sync;
    bool adaptive_sync;
    char workspace[HIKARU_NAME_LEN];
};

struct hikaru_gesture {
    int fingers;
    enum hikaru_gesture_kind kind;
    enum hikaru_gesture_direction direction;
    enum hikaru_action_type action;
    int target_id;
};

#define HIKARU_MAX_GESTURES 16

struct hikaru_output_profile_steps {
    struct hikaru_output_config first;
    struct hikaru_output_config second;
    bool has_second;
};

struct hikaru_config {
    /* Program name of the terminal command, for logs and checks. */
    char terminal[HIKARU_COMMAND_LEN];
    /* The terminal command with its arguments, e.g. foot -e tmux. */
    struct hikaru_exec terminal_command;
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
    bool has_pointer_accel;
    double pointer_accel;
    enum hikaru_pointer_accel_profile pointer_accel_profile;
    enum hikaru_click_method click_method;
    bool has_drag_lock;
    bool drag_lock;
    bool has_scroll_factor;
    double scroll_factor;
    enum hikaru_shortcut_inhibit shortcut_inhibit;
    int gamma_temperature;
    bool focus_follows_mouse;
    bool night_light;
    int night_light_from;
    int night_light_to;
    int night_light_temperature;
    /* Seconds without input until the lock, and the most of them a window that
     * keeps the screen awake may ask for. 0: off, and without end. */
    int idle_lock;
    int idle_lock_limit;
    enum hikaru_capture_policy capture;
    bool allow_tearing;
    enum hikaru_blur blur;
    struct hikaru_input_profile input_profiles[HIKARU_MAX_INPUT_PROFILES];
    int input_profile_count;
    struct hikaru_window_rule window_rules[HIKARU_MAX_WINDOW_RULES];
    int window_rule_count;
    struct hikaru_appearance appearance;
    struct hikaru_jail jails[HIKARU_MAX_JAILS];
    int jail_count;
    struct hikaru_exec commands[HIKARU_MAX_COMMANDS];
    int command_count;
    char workspaces[HIKARU_MAX_WORKSPACES][HIKARU_NAME_LEN];
    int workspace_count;
    struct hikaru_binding bindings[HIKARU_MAX_BINDINGS];
    int binding_count;
    struct hikaru_gesture gestures[HIKARU_MAX_GESTURES];
    int gesture_count;
    struct hikaru_output_profile output_profiles[HIKARU_MAX_OUTPUT_PROFILES];
    int output_profile_count;
    /* The file has a focus-border line, which no longer has an effect. */
    bool focus_border_obsolete;
    char error[256];
};

void hikaru_config_defaults(struct hikaru_config *config);
bool hikaru_config_parse(struct hikaru_config *config, const char *text);
bool hikaru_config_load_path(struct hikaru_config *config, const char *path);
/* The file hikaru_config_load reads, in its search order: HIKARU_CONFIG,
 * XDG_CONFIG_HOME, ~/.config, then the system directory. False when none
 * exists and the compiled defaults apply. */
bool hikaru_config_find(char *path, size_t size);
bool hikaru_config_load(struct hikaru_config *config);
bool hikaru_config_apply_state(const struct hikaru_config *config, struct hikaru_state *state);
bool hikaru_config_can_reload(const struct hikaru_config *current, const struct hikaru_config *next);
bool hikaru_config_resolve_binding(const struct hikaru_config *config, uint32_t modifiers,
    xkb_keysym_t symbol, struct hikaru_action *action);
/* True when any gesture of this finger count and kind is configured. */
bool hikaru_config_gesture_binds(const struct hikaru_config *config, int fingers,
    enum hikaru_gesture_kind kind);
bool hikaru_config_resolve_gesture(const struct hikaru_config *config, int fingers,
    enum hikaru_gesture_kind kind, enum hikaru_gesture_direction direction,
    struct hikaru_action *action);
/* `serial` may be NULL. A profile serial matches before the connector name.
 * A serial-specific profile does not apply to a different panel on that connector. */
const struct hikaru_output_profile *hikaru_config_find_output(const struct hikaru_config *config,
    const char *name, const char *serial);
void hikaru_output_config_apply_profile(struct hikaru_output_config *config,
    const struct hikaru_output_profile *profile);
/* `uncommitted` is true when Core has not finished a mode for this output.
 * Disabling then needs an enabled commit of the same mode first: prepare
 * rejects a disable from CREATED and a disable that also changes mode. */
bool hikaru_output_profile_steps(const struct hikaru_output_config *base,
    const struct hikaru_output_profile *profile, bool uncommitted,
    struct hikaru_output_profile_steps *steps);
/* `device_name` may be NULL. Unset profile fields keep the previous layer. */
void hikaru_config_input_effective(const struct hikaru_config *config,
    const char *device_name, struct hikaru_input_settings *out);

#endif
