/* hikaru-bar: a read-only status bar for one output. A separate Wayland
 * client: it reads Hikaru's state over the control socket (subscribe, then
 * the ordinary inspection commands) and draws with pixman and fcft. It
 * changes nothing in Hikaru. See docs/ADR/0024-HIKARU-BAR.md. */
#ifndef HIKARU_BAR_H
#define HIKARU_BAR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BAR_MAX_WORKSPACES 16
#define BAR_MAX_SHEETS 16
#define BAR_NAME_LEN 64
#define BAR_TITLE_LEN 512

/* Logical pixels; multiplied by the output scale when drawn. */
#define BAR_SURFACE_HEIGHT 48
#define BAR_ISLAND_TOP 8
#define BAR_ISLAND_HEIGHT 34

enum bar_link {
    BAR_LINK_OFFLINE,
    BAR_LINK_ETHERNET,
    BAR_LINK_WIFI
};

enum bar_zfs_health {
    BAR_ZFS_NONE,      /* no zpool, or no pools: the gauge is hidden */
    BAR_ZFS_ONLINE,
    BAR_ZFS_DEGRADED,
    BAR_ZFS_FAULTED    /* FAULTED, UNAVAIL, SUSPENDED, REMOVED, OFFLINE */
};

struct bar_workspace {
    char name[BAR_NAME_LEN];
    int windows;
    bool shown;        /* on some enabled output */
};

struct bar_model {
    int workspace_count;
    struct bar_workspace workspaces[BAR_MAX_WORKSPACES];
    int focused_workspace;
    /* Sheets of the focused workspace, in order. */
    int sheet_count;
    int focused_sheet;
    bool sheet_used[BAR_MAX_SHEETS];
    int scratch_hidden;
    bool scratch_shown;
    char mode[24];
    bool has_window;
    char title[BAR_TITLE_LEN];
    char app[BAR_NAME_LEN];
    /* The jail that the window is from, empty for this system, and the color
     * of its frame, 0xRRGGBB. */
    char jail[BAR_NAME_LEN];
    uint32_t jail_color;
    int arrange;       /* 0 tiled, 1 floating, 2 maximized, 3 fullscreen */
    /* A text that the user carries from one clipboard to another: its length,
     * 0 for none, the jail it is from, empty for this system, and the color. */
    int carry_length;
    char carry_from[BAR_NAME_LEN];
    uint32_t carry_color;
    enum bar_link link;
    char address[64];
    enum bar_zfs_health zfs;
    int zfs_capacity;  /* the fullest pool, percent */
    char time[16];
    char date[32];
};

/* Hikaru's inspection replies (state, focus, outputs, workspaces, sheets,
 * views), as hikaructl prints them, into the Hikaru part of the model. */
void bar_model_from_ipc(struct bar_model *model, const char *state, const char *focus,
    const char *outputs, const char *workspaces, const char *sheets, const char *views);

/* "zpool list -H -o name,health,capacity" output. */
void bar_model_zfs(struct bar_model *model, const char *zpool_list);

/* The interface of the default route in FreeBSD "route -n get default"
 * output, or in Linux /proc/net/route. Empty when there is none. */
void bar_route_get_interface(const char *text, char *iface, size_t size);
void bar_proc_route_interface(const char *text, char *iface, size_t size);

/* Percent-decodes an IPC token (titles, names) into out. */
void bar_decode(const char *token, size_t token_length, char *out, size_t size);

#endif
