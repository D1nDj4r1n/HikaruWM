/* hikaru-bar's own icons: small vector drawings on a 24-unit grid, turned
 * into anti-aliased coverage from signed distances. No icon font is used.
 * Pure: no pixman, no Wayland. See docs/ADR/0025-BAR-NOIR.md. */
#ifndef HIKARU_BAR_ICONS_H
#define HIKARU_BAR_ICONS_H

#include <stdbool.h>
#include <stdint.h>

enum bar_icon {
    BAR_ICON_NONE,
    BAR_ICON_LOGO,
    BAR_ICON_HOME,
    BAR_ICON_CODE,
    BAR_ICON_FLASK,
    BAR_ICON_CHAT,
    BAR_ICON_GLOBE,
    BAR_ICON_MAIL,
    BAR_ICON_MUSIC,
    BAR_ICON_GAME,
    BAR_ICON_NOTES,
    BAR_ICON_GHOST,
    BAR_ICON_CARRY,
    BAR_ICON_MOVE,
    BAR_ICON_RESIZE,
    BAR_ICON_MARK,
    BAR_ICON_GROUP,
    BAR_ICON_SHEET,
    BAR_ICON_WORKSPACE,
    BAR_ICON_OVERVIEW,
    BAR_ICON_ALERT,
    BAR_ICON_APP,
    BAR_ICON_TERMINAL,
    BAR_ICON_VIM,
    BAR_ICON_BROWSER,
    BAR_ICON_FOLDER,
    BAR_ICON_PLAY,
    BAR_ICON_IMAGE,
    BAR_ICON_MONITOR,
    BAR_ICON_FLOAT,
    BAR_ICON_MAXIMIZE,
    BAR_ICON_FULLSCREEN,
    BAR_ICON_WIFI,
    BAR_ICON_ETHERNET,
    BAR_ICON_OFFLINE,
    BAR_ICON_ZFS,
    BAR_ICON_COUNT
};

/* Writes the icon's coverage (0 none, 255 full) into a size x size box of
 * coverage, stride bytes per row, overwriting it. False, and nothing
 * written, for BAR_ICON_NONE, an unknown icon, or size outside 4..512. */
bool bar_icon_rasterize(enum bar_icon icon, int size, uint8_t *coverage, int stride);

#endif
