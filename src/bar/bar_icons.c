/* hikaru-bar's own icons. Each icon is a list of shapes on a 24-unit grid
 * (0,0 top left): strokes with round ends, arcs, discs, rounded boxes and
 * outlines, and filled polygons. A pixel's coverage comes from its signed
 * distance to each shape; shapes are joined in order, and an erasing shape
 * cuts what came before it (the ghost's eyes, the gap around a slash). */
#include "bar_icons.h"

#include <math.h>
#include <stddef.h>

enum shape_kind {
    SHAPE_END,
    SHAPE_LINE,   /* x0 y0 x1 y1 */
    SHAPE_ARC,    /* cx cy r from to: degrees clockwise from 12 o'clock */
    SHAPE_DISC,   /* cx cy r */
    SHAPE_BOX,    /* x y w h radius, filled */
    SHAPE_FRAME,  /* x y w h radius, outlined */
    SHAPE_POLY    /* count points, filled */
};

struct shape {
    enum shape_kind kind;
    bool erase;
    int count;
    double width;     /* stroke width of lines, arcs, and frames */
    double v[20];
};

#define STROKE 2.0
#define LINE(x0, y0, x1, y1) { .kind = SHAPE_LINE, .width = STROKE, .v = { x0, y0, x1, y1 } }
#define LINEW(w, x0, y0, x1, y1) { .kind = SHAPE_LINE, .width = (w), .v = { x0, y0, x1, y1 } }
#define CUT_LINE(w, x0, y0, x1, y1) { .kind = SHAPE_LINE, .erase = true, .width = (w), .v = { x0, y0, x1, y1 } }
#define ARC(cx, cy, r, from, to) { .kind = SHAPE_ARC, .width = STROKE, .v = { cx, cy, r, from, to } }
#define RING(cx, cy, r) ARC(cx, cy, r, 0, 360)
#define DISC(cx, cy, r) { .kind = SHAPE_DISC, .v = { cx, cy, r } }
#define CUT_DISC(cx, cy, r) { .kind = SHAPE_DISC, .erase = true, .v = { cx, cy, r } }
#define BOX(x, y, w, h, r) { .kind = SHAPE_BOX, .v = { x, y, w, h, r } }
#define CUT_BOX(x, y, w, h, r) { .kind = SHAPE_BOX, .erase = true, .v = { x, y, w, h, r } }
#define FRAME(x, y, w, h, r) { .kind = SHAPE_FRAME, .width = STROKE, .v = { x, y, w, h, r } }
#define POLY(n, ...) { .kind = SHAPE_POLY, .count = (n), .v = { __VA_ARGS__ } }
#define END { .kind = SHAPE_END }

/* Hikaru, "to shine": a four-point star and a spark. */
static const struct shape logo[] = {
    POLY(8, 11, 1.5, 13.2, 8.8, 20.5, 11, 13.2, 13.2, 11, 20.5, 8.8, 13.2, 1.5, 11, 8.8, 8.8),
    POLY(8, 19, 15.5, 19.8, 18.2, 22.5, 19, 19.8, 19.8, 19, 22.5, 18.2, 19.8, 15.5, 19, 18.2, 18.2),
    END
};

static const struct shape home[] = {
    LINE(3, 11, 12, 3.5), LINE(12, 3.5, 21, 11),
    LINE(5.5, 9.5, 5.5, 20.5), LINE(5.5, 20.5, 18.5, 20.5), LINE(18.5, 20.5, 18.5, 9.5),
    LINE(10, 20.5, 10, 15), LINE(10, 15, 14, 15), LINE(14, 15, 14, 20.5),
    END
};

static const struct shape code[] = {
    LINE(8, 6, 2.5, 12), LINE(2.5, 12, 8, 18),
    LINE(16, 6, 21.5, 12), LINE(21.5, 12, 16, 18),
    LINE(14, 4, 10, 20),
    END
};

static const struct shape flask[] = {
    LINE(8, 3, 16, 3),
    LINE(9.5, 3, 9.5, 9), LINE(14.5, 3, 14.5, 9),
    LINE(9.5, 9, 4.2, 18.8), LINE(14.5, 9, 19.8, 18.8),
    LINE(4.2, 18.8, 5.8, 21), LINE(5.8, 21, 18.2, 21), LINE(18.2, 21, 19.8, 18.8),
    POLY(6, 7.4, 14, 16.6, 14, 18.9, 18.6, 17.8, 20, 6.2, 20, 5.1, 18.6),
    END
};

static const struct shape chat[] = {
    FRAME(3, 4, 18, 13, 4),
    LINE(7.5, 17, 6, 21), LINE(6, 21, 11.5, 17),
    DISC(8, 10.5, 1.3), DISC(12, 10.5, 1.3), DISC(16, 10.5, 1.3),
    END
};

/* Meridians are circle arcs through the poles and (8, 12) or (16, 12). */
static const struct shape globe[] = {
    RING(12, 12, 9),
    LINE(3, 12, 21, 12),
    ARC(3.875, 12, 12.125, 42.07, 137.93),
    ARC(20.125, 12, 12.125, 222.07, 317.93),
    END
};

static const struct shape mail[] = {
    FRAME(2.5, 5, 19, 14, 2.5),
    LINE(3.5, 6.5, 12, 13), LINE(12, 13, 20.5, 6.5),
    END
};

static const struct shape music[] = {
    LINEW(2.6, 9, 5.5, 19, 3.5),
    LINE(9, 5.5, 9, 17.5), LINE(19, 3.5, 19, 15.5),
    DISC(6.6, 17.6, 2.7), DISC(16.6, 15.6, 2.7),
    END
};

static const struct shape game[] = {
    FRAME(2, 7, 20, 11, 5.5),
    LINE(7, 10.5, 7, 14.5), LINE(5, 12.5, 9, 12.5),
    DISC(15.5, 11, 1.4), DISC(18, 13.8, 1.4),
    END
};

static const struct shape notes[] = {
    FRAME(5, 2.5, 14, 19, 2),
    LINE(9, 7.5, 15, 7.5), LINE(9, 11.5, 15, 11.5), LINE(9, 15.5, 13, 15.5),
    END
};

/* A clipboard, and an arrow: its text goes elsewhere. */
static const struct shape carry[] = {
    FRAME(4.5, 4.5, 15, 17, 2.5),
    CUT_BOX(7, 1, 10, 6.5, 1.5), BOX(8.5, 2.5, 7, 4, 1.5),
    LINE(8, 14, 15.5, 14), LINE(12.5, 11, 15.5, 14), LINE(15.5, 14, 12.5, 17),
    END
};

static const struct shape ghost[] = {
    DISC(12, 10, 7.5),
    BOX(4.5, 10, 15, 9, 0),
    POLY(9, 4.5, 18.5, 4.5, 21.5, 7, 19.4, 9.5, 21.5, 12, 19.4, 14.5, 21.5, 17, 19.4, 19.5, 21.5, 19.5, 18.5),
    CUT_DISC(9.3, 10, 1.7), CUT_DISC(14.7, 10, 1.7),
    END
};

static const struct shape move[] = {
    LINE(12, 2.5, 12, 21.5), LINE(2.5, 12, 21.5, 12),
    LINE(9.3, 5.2, 12, 2.5), LINE(12, 2.5, 14.7, 5.2),
    LINE(9.3, 18.8, 12, 21.5), LINE(12, 21.5, 14.7, 18.8),
    LINE(5.2, 9.3, 2.5, 12), LINE(2.5, 12, 5.2, 14.7),
    LINE(18.8, 9.3, 21.5, 12), LINE(21.5, 12, 18.8, 14.7),
    END
};

static const struct shape resize[] = {
    LINE(4.5, 19.5, 19.5, 4.5),
    LINE(4.5, 13, 4.5, 19.5), LINE(4.5, 19.5, 11, 19.5),
    LINE(13, 4.5, 19.5, 4.5), LINE(19.5, 4.5, 19.5, 11),
    END
};

static const struct shape mark[] = {
    POLY(5, 6, 2.5, 18, 2.5, 18, 21.5, 12, 16.5, 6, 21.5),
    END
};

static const struct shape group[] = {
    FRAME(2, 7, 12, 10, 5),
    FRAME(10, 7, 12, 10, 5),
    END
};

static const struct shape sheet[] = {
    LINE(12, 3, 21, 7.5), LINE(21, 7.5, 12, 12), LINE(12, 12, 3, 7.5), LINE(3, 7.5, 12, 3),
    LINE(3, 12, 12, 16.5), LINE(12, 16.5, 21, 12),
    LINE(3, 16.5, 12, 21), LINE(12, 21, 21, 16.5),
    END
};

static const struct shape workspace[] = {
    FRAME(7, 2.5, 15, 10, 1.5),
    CUT_BOX(1, 6, 18, 14, 2.5),
    FRAME(2.5, 7.5, 15, 10, 1.5),
    LINE(10, 17.5, 10, 21), LINE(6.5, 21, 13.5, 21),
    END
};

static const struct shape overview[] = {
    FRAME(3, 3, 7.5, 7.5, 1.5), FRAME(13.5, 3, 7.5, 7.5, 1.5),
    FRAME(3, 13.5, 7.5, 7.5, 1.5), FRAME(13.5, 13.5, 7.5, 7.5, 1.5),
    END
};

static const struct shape alert[] = {
    RING(12, 12, 9),
    LINE(12, 7, 12, 13),
    DISC(12, 16.8, 1.4),
    END
};

static const struct shape app[] = {
    FRAME(2.5, 4, 19, 16, 2.5),
    LINE(2.5, 9, 21.5, 9),
    DISC(6, 6.5, 0.9), DISC(8.8, 6.5, 0.9),
    END
};

static const struct shape terminal[] = {
    FRAME(2, 4, 20, 16, 2.5),
    LINE(6.5, 9, 10, 12), LINE(10, 12, 6.5, 15),
    LINE(12, 15.5, 17.5, 15.5),
    END
};

/* A diamond holding a V, after Vim's mark. */
static const struct shape vim[] = {
    LINE(12, 1.8, 22.2, 12), LINE(22.2, 12, 12, 22.2), LINE(12, 22.2, 1.8, 12), LINE(1.8, 12, 12, 1.8),
    LINEW(2.2, 8, 8, 12, 16.5), LINEW(2.2, 12, 16.5, 16, 8),
    END
};

/* A compass: the needle points north-east. */
static const struct shape browser[] = {
    RING(12, 12, 9),
    POLY(4, 16.4, 7.6, 13.6, 13.6, 7.6, 16.4, 10.4, 10.4),
    CUT_DISC(12, 12, 1.1),
    END
};

static const struct shape folder[] = {
    LINE(3, 19, 3, 5), LINE(3, 5, 9, 5), LINE(9, 5, 11, 7.5), LINE(11, 7.5, 21, 7.5),
    LINE(21, 7.5, 21, 19), LINE(21, 19, 3, 19),
    END
};

static const struct shape play[] = {
    RING(12, 12, 9),
    POLY(3, 10, 8, 16.5, 12, 10, 16),
    END
};

static const struct shape image[] = {
    FRAME(2.5, 4, 19, 16, 2.5),
    DISC(8.5, 9.5, 1.8),
    LINE(3.5, 18, 10, 12), LINE(10, 12, 14, 16), LINE(14, 16, 16.5, 13.5), LINE(16.5, 13.5, 20.5, 17.5),
    END
};

static const struct shape monitor[] = {
    FRAME(2, 3.5, 20, 13.5, 2),
    LINE(12, 17, 12, 20.5), LINE(7.5, 20.5, 16.5, 20.5),
    END
};

static const struct shape floating[] = {
    FRAME(2, 4, 20, 16, 2),
    BOX(11, 10, 8, 7, 1.5),
    END
};

static const struct shape maximize[] = {
    FRAME(3, 3, 18, 18, 2),
    LINEW(3, 4, 7.5, 20, 7.5),
    END
};

static const struct shape fullscreen[] = {
    LINE(3, 8.5, 3, 3), LINE(3, 3, 8.5, 3),
    LINE(15.5, 3, 21, 3), LINE(21, 3, 21, 8.5),
    LINE(21, 15.5, 21, 21), LINE(21, 21, 15.5, 21),
    LINE(8.5, 21, 3, 21), LINE(3, 21, 3, 15.5),
    END
};

static const struct shape wifi[] = {
    ARC(12, 20, 14, -45, 45),
    ARC(12, 20, 9.5, -45, 45),
    ARC(12, 20, 5, -45, 45),
    DISC(12, 19.5, 1.7),
    END
};

/* Three hosts on a line. */
static const struct shape ethernet[] = {
    FRAME(9, 2.5, 6, 5, 1),
    FRAME(2.5, 16.5, 6, 5, 1), FRAME(15.5, 16.5, 6, 5, 1),
    LINE(12, 7.5, 12, 12), LINE(5.5, 12, 18.5, 12),
    LINE(5.5, 12, 5.5, 16.5), LINE(18.5, 12, 18.5, 16.5),
    END
};

static const struct shape offline[] = {
    ARC(12, 20, 14, -45, 45),
    ARC(12, 20, 9.5, -45, 45),
    ARC(12, 20, 5, -45, 45),
    DISC(12, 19.5, 1.7),
    CUT_LINE(5.5, 3, 3, 21, 21),
    LINE(3.5, 3.5, 20.5, 20.5),
    END
};

static const struct shape zfs[] = {
    LINEW(2.4, 7, 6, 17, 6), LINEW(2.4, 17, 6, 7, 18), LINEW(2.4, 7, 18, 17, 18),
    END
};

static const struct shape *const icons[BAR_ICON_COUNT] = {
    [BAR_ICON_LOGO] = logo,
    [BAR_ICON_HOME] = home,
    [BAR_ICON_CODE] = code,
    [BAR_ICON_FLASK] = flask,
    [BAR_ICON_CHAT] = chat,
    [BAR_ICON_GLOBE] = globe,
    [BAR_ICON_MAIL] = mail,
    [BAR_ICON_MUSIC] = music,
    [BAR_ICON_GAME] = game,
    [BAR_ICON_NOTES] = notes,
    [BAR_ICON_GHOST] = ghost,
    [BAR_ICON_CARRY] = carry,
    [BAR_ICON_MOVE] = move,
    [BAR_ICON_RESIZE] = resize,
    [BAR_ICON_MARK] = mark,
    [BAR_ICON_GROUP] = group,
    [BAR_ICON_SHEET] = sheet,
    [BAR_ICON_WORKSPACE] = workspace,
    [BAR_ICON_OVERVIEW] = overview,
    [BAR_ICON_ALERT] = alert,
    [BAR_ICON_APP] = app,
    [BAR_ICON_TERMINAL] = terminal,
    [BAR_ICON_VIM] = vim,
    [BAR_ICON_BROWSER] = browser,
    [BAR_ICON_FOLDER] = folder,
    [BAR_ICON_PLAY] = play,
    [BAR_ICON_IMAGE] = image,
    [BAR_ICON_MONITOR] = monitor,
    [BAR_ICON_FLOAT] = floating,
    [BAR_ICON_MAXIMIZE] = maximize,
    [BAR_ICON_FULLSCREEN] = fullscreen,
    [BAR_ICON_WIFI] = wifi,
    [BAR_ICON_ETHERNET] = ethernet,
    [BAR_ICON_OFFLINE] = offline,
    [BAR_ICON_ZFS] = zfs
};

#define ICON_PI 3.14159265358979323846

static double clamp01(double value) {
    return value < 0 ? 0 : value > 1 ? 1 : value;
}

static double segment_distance(double px, double py, double x0, double y0, double x1, double y1) {
    const double ex = x1 - x0, ey = y1 - y0;
    const double wx = px - x0, wy = py - y0;
    const double length = ex * ex + ey * ey;
    const double t = length > 0 ? clamp01((wx * ex + wy * ey) / length) : 0;
    const double dx = wx - ex * t, dy = wy - ey * t;
    return sqrt(dx * dx + dy * dy);
}

/* Signed distance to a rounded box, negative inside. */
static double box_distance(double px, double py, const double *v) {
    const double half_w = v[2] / 2, half_h = v[3] / 2;
    double radius = v[4];
    if (radius > half_w) radius = half_w;
    if (radius > half_h) radius = half_h;
    const double qx = fabs(px - (v[0] + half_w)) - (half_w - radius);
    const double qy = fabs(py - (v[1] + half_h)) - (half_h - radius);
    const double ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    const double inside = qx > qy ? qx : qy;
    return sqrt(ox * ox + oy * oy) + (inside < 0 ? inside : 0) - radius;
}

/* Distance to the middle of an arc's stroke, with round ends. */
static double arc_distance(double px, double py, const double *v) {
    const double dx = px - v[0], dy = py - v[1];
    const double radius = v[2], from = v[3], span = v[4] - v[3];
    if (span >= 360) {
        return fabs(sqrt(dx * dx + dy * dy) - radius);
    }
    double angle = atan2(dx, -dy) * 180 / ICON_PI - from;
    angle = fmod(angle + 720, 360);
    if (angle <= span) {
        return fabs(sqrt(dx * dx + dy * dy) - radius);
    }
    const double a0 = from * ICON_PI / 180, a1 = v[4] * ICON_PI / 180;
    const double x0 = v[0] + radius * sin(a0), y0 = v[1] - radius * cos(a0);
    const double x1 = v[0] + radius * sin(a1), y1 = v[1] - radius * cos(a1);
    const double d0 = sqrt((px - x0) * (px - x0) + (py - y0) * (py - y0));
    const double d1 = sqrt((px - x1) * (px - x1) + (py - y1) * (py - y1));
    return d0 < d1 ? d0 : d1;
}

/* Signed distance to a simple polygon, negative inside (even-odd). */
static double poly_distance(double px, double py, const double *v, int count) {
    double best = INFINITY;
    bool inside = false;
    for (int i = 0, j = count - 1; i < count; j = i++) {
        const double xi = v[2 * i], yi = v[2 * i + 1], xj = v[2 * j], yj = v[2 * j + 1];
        const double d = segment_distance(px, py, xi, yi, xj, yj);
        if (d < best) {
            best = d;
        }
        if ((yi > py) != (yj > py) && px < (xj - xi) * (py - yi) / (yj - yi) + xi) {
            inside = !inside;
        }
    }
    return inside ? -best : best;
}

/* Signed distance in grid units; strokes are at least min_width wide. */
static double shape_distance(const struct shape *shape, double px, double py, double min_width) {
    const double half = (shape->width > min_width ? shape->width : min_width) / 2;
    const double *v = shape->v;
    switch (shape->kind) {
    case SHAPE_LINE:
        return segment_distance(px, py, v[0], v[1], v[2], v[3]) - half;
    case SHAPE_ARC:
        return arc_distance(px, py, v) - half;
    case SHAPE_DISC:
        return sqrt((px - v[0]) * (px - v[0]) + (py - v[1]) * (py - v[1])) - v[2];
    case SHAPE_BOX:
        return box_distance(px, py, v);
    case SHAPE_FRAME:
        return fabs(box_distance(px, py, v)) - half;
    case SHAPE_POLY:
        return poly_distance(px, py, v, shape->count);
    case SHAPE_END:
        break;
    }
    return INFINITY;
}

bool bar_icon_rasterize(enum bar_icon icon, int size, uint8_t *coverage, int stride) {
    if ((int)icon <= BAR_ICON_NONE || icon >= BAR_ICON_COUNT || icons[icon] == NULL ||
        size < 4 || size > 512 || coverage == NULL || stride < size) {
        return false;
    }
    const double units_per_pixel = 24.0 / size;
    /* Below about 1.2 pixels a stroke turns grey instead of thin. */
    const double min_width = 1.2 * units_per_pixel;
    for (int row = 0; row < size; ++row) {
        for (int column = 0; column < size; ++column) {
            const double px = (column + 0.5) * units_per_pixel;
            const double py = (row + 0.5) * units_per_pixel;
            double value = 0;
            for (const struct shape *shape = icons[icon]; shape->kind != SHAPE_END; ++shape) {
                const double c = clamp01(0.5 - shape_distance(shape, px, py, min_width) / units_per_pixel);
                if (shape->erase) {
                    value = value < 1 - c ? value : 1 - c;
                } else if (c > value) {
                    value = c;
                }
            }
            coverage[(size_t)row * (size_t)stride + (size_t)column] = (uint8_t)(255 * value + 0.5);
        }
    }
    return true;
}
