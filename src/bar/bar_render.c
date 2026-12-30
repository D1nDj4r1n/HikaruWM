/* Draws the bar in a noir style: three floating ink islands on a
 * transparent strip, paper-white and greys, one red for what needs the eye
 * (the current sheet, an input mode, a lost network, a sick pool). Light
 * falls through blinds across the centre island. Shapes and Hikaru's own
 * icons (bar_icons.c) are anti-aliased coverage masks computed here; only
 * text comes from fcft. See docs/ADR/0025-BAR-NOIR.md. */
#include "bar_render.h"

#include "bar_icons.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BAR_PI 3.14159265358979323846

/* Noir: ink to paper, and one red. */
#define C_VOID 0x000000u
#define C_INK 0x0b0b0cu
#define C_INK_TOP 0x161618u
#define C_EDGE 0x2c2c30u
#define C_SMOKE 0x3a3a3eu
#define C_ASH 0x6e6e73u
#define C_SILVER 0xb6b6bbu
#define C_PAPER 0xf1eee8u
#define C_RED 0xe0283cu

/* Icon sizes, logical pixels. */
#define ICON 20
#define ICON_SMALL 14

struct canvas {
    pixman_image_t *image;
    int width;
    int height;
    int s;          /* scale */
    bool measure;   /* lay out only: nothing is drawn */
};

static pixman_color_t premultiplied(uint32_t rgb, double alpha) {
    const double a = alpha < 0 ? 0 : alpha > 1 ? 1 : alpha;
    return (pixman_color_t){
        .red = (uint16_t)(((rgb >> 16) & 0xff) * 257 * a),
        .green = (uint16_t)(((rgb >> 8) & 0xff) * 257 * a),
        .blue = (uint16_t)((rgb & 0xff) * 257 * a),
        .alpha = (uint16_t)(65535 * a)
    };
}

static void composite_mask(struct canvas *canvas, pixman_image_t *source, const uint8_t *coverage,
        int stride, int x, int y, int width, int height) {
    pixman_image_t *mask = pixman_image_create_bits(PIXMAN_a8, width, height,
        (uint32_t *)(void *)coverage, stride);
    if (mask == NULL) {
        return;
    }
    pixman_image_composite32(PIXMAN_OP_OVER, source, mask, canvas->image, 0, 0, 0, 0, x, y, width, height);
    pixman_image_unref(mask);
}

static void composite_solid(struct canvas *canvas, uint32_t rgb, double alpha, const uint8_t *coverage,
        int stride, int x, int y, int width, int height) {
    const pixman_color_t color = premultiplied(rgb, alpha);
    pixman_image_t *source = pixman_image_create_solid_fill(&color);
    if (source != NULL) {
        composite_mask(canvas, source, coverage, stride, x, y, width, height);
        pixman_image_unref(source);
    }
}

static double clamp01(double value) {
    return value < 0 ? 0 : value > 1 ? 1 : value;
}

/* Coverage of an axis-aligned rounded box of size w x h, radius r, at the
 * pixel centre (px, py), from its signed distance. */
static double rounded_coverage(double px, double py, double w, double h, double r) {
    const double qx = fabs(px - w / 2) - (w / 2 - r);
    const double qy = fabs(py - h / 2) - (h / 2 - r);
    const double ox = qx > 0 ? qx : 0;
    const double oy = qy > 0 ? qy : 0;
    const double inside = qx > qy ? qx : qy;
    const double distance = sqrt(ox * ox + oy * oy) + (inside < 0 ? inside : 0) - r;
    return clamp01(0.5 - distance);
}

/* Light through blinds: diagonal bands, brightest at the left end. */
static double blinds_coverage(double px, double py, double w, int s) {
    const double period = 13.0 * s;
    const double band = 5.0 * s;
    double u = fmod(px + py * 0.7, period);
    if (u < 0) {
        u += period;
    }
    const double edge = u < band ? fmin(u, band - u) : -fmin(u - band, period - u);
    const double fade = 1.0 - px / w;
    return clamp01(edge + 0.5) * fade * fade;
}

/* Fills a rounded box (buffer pixels) with source, optionally only where
 * the blinds let light through. */
static void fill_rounded_with(struct canvas *canvas, pixman_image_t *source, int x, int y,
        int width, int height, int radius, bool blinds) {
    if (width <= 0 || height <= 0) {
        return;
    }
    const int stride = (width + 3) & ~3;
    uint8_t *coverage = calloc((size_t)stride * (size_t)height, 1);
    if (coverage == NULL) {
        return;
    }
    const double r = radius * 2 > height ? height / 2.0 : radius;
    for (int row = 0; row < height; ++row) {
        for (int column = 0; column < width; ++column) {
            double value = rounded_coverage(column + 0.5, row + 0.5, width, height, r);
            if (blinds && value > 0) {
                value *= blinds_coverage(column + 0.5, row + 0.5, width, canvas->s);
            }
            coverage[row * stride + column] = (uint8_t)(255 * value + 0.5);
        }
    }
    composite_mask(canvas, source, coverage, stride, x, y, width, height);
    free(coverage);
}

static void fill_rounded(struct canvas *canvas, int x, int y, int width, int height, int radius,
        uint32_t rgb, double alpha) {
    if (canvas->measure) {
        return;
    }
    const pixman_color_t color = premultiplied(rgb, alpha);
    pixman_image_t *source = pixman_image_create_solid_fill(&color);
    if (source != NULL) {
        fill_rounded_with(canvas, source, x, y, width, height, radius, false);
        pixman_image_unref(source);
    }
}

/* Top-to-bottom gradient fill of a rounded box. */
static void fill_rounded_vertical(struct canvas *canvas, int x, int y, int width, int height, int radius,
        uint32_t top, uint32_t bottom, double alpha) {
    if (canvas->measure) {
        return;
    }
    const pixman_point_fixed_t start = { 0, 0 };
    const pixman_point_fixed_t end = { 0, pixman_int_to_fixed(height) };
    pixman_gradient_stop_t stops[2] = {
        { pixman_int_to_fixed(0), premultiplied(top, alpha) },
        { pixman_int_to_fixed(1), premultiplied(bottom, alpha) }
    };
    pixman_image_t *source = pixman_image_create_linear_gradient(&start, &end, stops, 2);
    if (source != NULL) {
        fill_rounded_with(canvas, source, x, y, width, height, radius, false);
        pixman_image_unref(source);
    }
}

static void fill_blinds(struct canvas *canvas, int x, int y, int width, int height, int radius,
        double alpha) {
    if (canvas->measure) {
        return;
    }
    const pixman_color_t color = premultiplied(C_PAPER, alpha);
    pixman_image_t *source = pixman_image_create_solid_fill(&color);
    if (source != NULL) {
        fill_rounded_with(canvas, source, x, y, width, height, radius, true);
        pixman_image_unref(source);
    }
}

/* A ring around (cx, cy): the whole track, then fraction of it clockwise
 * from the top in rgb, with a round head. */
static void draw_ring(struct canvas *canvas, int cx, int cy, int radius, int thickness, double fraction,
        uint32_t rgb, uint32_t track) {
    if (canvas->measure) {
        return;
    }
    const int size = radius * 2 + thickness + 2;
    const int stride = (size + 3) & ~3;
    uint8_t *ring = calloc((size_t)stride * (size_t)size, 1);
    uint8_t *arc = calloc((size_t)stride * (size_t)size, 1);
    if (ring == NULL || arc == NULL) {
        free(ring);
        free(arc);
        return;
    }
    const double centre = size / 2.0;
    const double limit = fraction * 2 * BAR_PI;
    const double head_x = centre + radius * sin(limit);
    const double head_y = centre - radius * cos(limit);
    for (int row = 0; row < size; ++row) {
        for (int column = 0; column < size; ++column) {
            const double dx = column + 0.5 - centre;
            const double dy = row + 0.5 - centre;
            const double distance = sqrt(dx * dx + dy * dy);
            const double coverage = clamp01(thickness / 2.0 + 0.5 - fabs(distance - radius));
            ring[row * stride + column] = (uint8_t)(255 * coverage + 0.5);
            double angle = atan2(dx, -dy);
            if (angle < 0) {
                angle += 2 * BAR_PI;
            }
            double value = angle <= limit ? coverage : 0;
            if (fraction > 0) {
                const double hx = column + 0.5 - head_x, hy = row + 0.5 - head_y;
                const double head = clamp01(thickness / 2.0 + 0.5 - sqrt(hx * hx + hy * hy));
                value = value > head ? value : head;
            }
            arc[row * stride + column] = (uint8_t)(255 * value + 0.5);
        }
    }
    composite_solid(canvas, track, 1, ring, stride, cx - size / 2, cy - size / 2, size, size);
    composite_solid(canvas, rgb, 1, arc, stride, cx - size / 2, cy - size / 2, size, size);
    free(ring);
    free(arc);
}

/* One of Hikaru's icons, size logical pixels, centred on (cx, cy). */
static void draw_icon(struct canvas *canvas, enum bar_icon icon, int size, int cx, int cy, uint32_t rgb,
        double alpha) {
    if (canvas->measure) {
        return;
    }
    const int pixels = size * canvas->s;
    const int stride = (pixels + 3) & ~3;
    uint8_t *coverage = calloc((size_t)stride * (size_t)pixels, 1);
    if (coverage == NULL) {
        return;
    }
    if (bar_icon_rasterize(icon, pixels, coverage, stride)) {
        composite_solid(canvas, rgb, alpha, coverage, stride, cx - pixels / 2, cy - pixels / 2, pixels, pixels);
    }
    free(coverage);
}

/* A hairline between groups, 16 logical pixels tall. */
static void separator(struct canvas *canvas, int x, int cy) {
    const int s = canvas->s;
    fill_rounded(canvas, x, cy - 8 * s, s, 16 * s, 0, C_SMOKE, 1);
}

static const struct fcft_glyph *glyph_of(struct fcft_font *font, uint32_t codepoint) {
    return font != NULL ? fcft_rasterize_char_utf32(font, codepoint, FCFT_SUBPIXEL_NONE) : NULL;
}

static void blit_glyph(struct canvas *canvas, const struct fcft_glyph *glyph, int x, int y, uint32_t rgb) {
    if (glyph == NULL || glyph->pix == NULL) {
        return;
    }
    if (pixman_image_get_format(glyph->pix) == PIXMAN_a8r8g8b8) {
        pixman_image_composite32(PIXMAN_OP_OVER, glyph->pix, NULL, canvas->image, 0, 0, 0, 0,
            x, y, glyph->width, glyph->height);
        return;
    }
    const pixman_color_t color = premultiplied(rgb, 1);
    pixman_image_t *source = pixman_image_create_solid_fill(&color);
    if (source != NULL) {
        pixman_image_composite32(PIXMAN_OP_OVER, source, glyph->pix, canvas->image, 0, 0, 0, 0,
            x, y, glyph->width, glyph->height);
        pixman_image_unref(source);
    }
}

/* Next code point of UTF-8 text, or U+FFFD for a broken sequence. */
static uint32_t next_codepoint(const unsigned char **cursor) {
    const unsigned char *p = *cursor;
    uint32_t cp;
    int extra;
    if (p[0] < 0x80) {
        *cursor = p + 1;
        return p[0];
    } else if ((p[0] & 0xe0) == 0xc0) {
        cp = p[0] & 0x1fu;
        extra = 1;
    } else if ((p[0] & 0xf0) == 0xe0) {
        cp = p[0] & 0x0fu;
        extra = 2;
    } else if ((p[0] & 0xf8) == 0xf0) {
        cp = p[0] & 0x07u;
        extra = 3;
    } else {
        *cursor = p + 1;
        return 0xfffdu;
    }
    for (int index = 1; index <= extra; ++index) {
        if ((p[index] & 0xc0) != 0x80) {
            *cursor = p + index;
            return 0xfffdu;
        }
        cp = (cp << 6) | (p[index] & 0x3fu);
    }
    *cursor = p + extra + 1;
    return cp;
}

/* Width of text in pixels; with max_width > 0 and text wider than that,
 * *fits is the byte count that fits next to an ellipsis. */
static int text_width(struct fcft_font *font, const char *text, int max_width, size_t *fits) {
    if (fits != NULL) {
        *fits = strlen(text);
    }
    if (font == NULL) {
        return 0;
    }
    const struct fcft_glyph *ellipsis = glyph_of(font, 0x2026u);
    const int ellipsis_width = ellipsis != NULL ? ellipsis->advance.x : 0;
    const unsigned char *cursor = (const unsigned char *)text;
    int width = 0;
    bool marked = false;
    while (*cursor != '\0') {
        const unsigned char *before = cursor;
        const struct fcft_glyph *glyph = glyph_of(font, next_codepoint(&cursor));
        const int advance = glyph != NULL ? glyph->advance.x : 0;
        if (max_width > 0 && fits != NULL && !marked && width + advance + ellipsis_width > max_width) {
            *fits = (size_t)(before - (const unsigned char *)text);
            marked = true;
        }
        width += advance;
    }
    return width;
}

/* Draws text from x at baseline y; returns the width used, also when only
 * measuring. A text wider than max_width (if > 0) ends in an ellipsis. */
static int draw_text(struct canvas *canvas, struct fcft_font *font, const char *text, int x, int y,
        uint32_t rgb, int max_width) {
    if (font == NULL) {
        return 0;
    }
    size_t fits = 0;
    const int full = text_width(font, text, max_width, &fits);
    const bool cut = max_width > 0 && full > max_width;
    const unsigned char *cursor = (const unsigned char *)text;
    const unsigned char *stop = cut ? cursor + fits : cursor + strlen(text);
    int pen = x;
    while (cursor < stop && *cursor != '\0') {
        const struct fcft_glyph *glyph = glyph_of(font, next_codepoint(&cursor));
        if (glyph != NULL) {
            if (!canvas->measure) {
                blit_glyph(canvas, glyph, pen + glyph->x, y - glyph->y, rgb);
            }
            pen += glyph->advance.x;
        }
    }
    if (cut) {
        const struct fcft_glyph *ellipsis = glyph_of(font, 0x2026u);
        if (ellipsis != NULL) {
            if (!canvas->measure) {
                blit_glyph(canvas, ellipsis, pen + ellipsis->x, y - ellipsis->y, rgb);
            }
            pen += ellipsis->advance.x;
        }
    }
    return pen - x;
}

/* The baseline that centres a line of font on cy. */
static int centred_baseline(struct fcft_font *font, int cy) {
    return font != NULL ? cy + (font->ascent - font->descent) / 2 : cy;
}

static bool contains(const char *haystack, const char *needle) {
    char lower[BAR_TITLE_LEN];
    size_t index = 0;
    for (; haystack[index] != '\0' && index + 1 < sizeof(lower); ++index) {
        lower[index] = (char)tolower((unsigned char)haystack[index]);
    }
    lower[index] = '\0';
    return strstr(lower, needle) != NULL;
}

static enum bar_icon workspace_icon(const char *name) {
    static const struct { const char *word; enum bar_icon icon; } icons[] = {
        { "default", BAR_ICON_HOME }, { "home", BAR_ICON_HOME }, { "dev", BAR_ICON_CODE },
        { "code", BAR_ICON_CODE }, { "research", BAR_ICON_FLASK }, { "lab", BAR_ICON_FLASK },
        { "comm", BAR_ICON_CHAT }, { "chat", BAR_ICON_CHAT }, { "web", BAR_ICON_GLOBE },
        { "browse", BAR_ICON_GLOBE }, { "mail", BAR_ICON_MAIL }, { "music", BAR_ICON_MUSIC },
        { "game", BAR_ICON_GAME }, { "note", BAR_ICON_NOTES }
    };
    for (size_t index = 0; index < sizeof(icons) / sizeof(icons[0]); ++index) {
        if (contains(name, icons[index].word)) {
            return icons[index].icon;
        }
    }
    return BAR_ICON_NONE;
}

static enum bar_icon app_icon(const struct bar_model *model) {
    static const struct { const char *word; enum bar_icon icon; } apps[] = {
        { "firefox", BAR_ICON_BROWSER }, { "librewolf", BAR_ICON_BROWSER }, { "chrom", BAR_ICON_BROWSER },
        { "foot", BAR_ICON_TERMINAL }, { "term", BAR_ICON_TERMINAL }, { "tmux", BAR_ICON_TERMINAL },
        { "kitty", BAR_ICON_TERMINAL }, { "mail", BAR_ICON_MAIL }, { "thunderbird", BAR_ICON_MAIL },
        { "thunar", BAR_ICON_FOLDER }, { "pcmanfm", BAR_ICON_FOLDER }, { "nautilus", BAR_ICON_FOLDER },
        { "mpv", BAR_ICON_PLAY }, { "vlc", BAR_ICON_PLAY }, { "imv", BAR_ICON_IMAGE }, { "feh", BAR_ICON_IMAGE }
    };
    /* The title first: nvim runs inside a terminal. */
    if (contains(model->title, "vim")) {
        return BAR_ICON_VIM;
    }
    for (size_t index = 0; index < sizeof(apps) / sizeof(apps[0]); ++index) {
        if (contains(model->app, apps[index].word)) {
            return apps[index].icon;
        }
    }
    return BAR_ICON_APP;
}

static enum bar_icon mode_icon(const char *mode) {
    if (strcmp(mode, "move") == 0) return BAR_ICON_MOVE;
    if (strcmp(mode, "resize") == 0) return BAR_ICON_RESIZE;
    if (strncmp(mode, "mark", 4) == 0) return BAR_ICON_MARK;
    if (strcmp(mode, "group") == 0) return BAR_ICON_GROUP;
    if (strcmp(mode, "sheet") == 0) return BAR_ICON_SHEET;
    if (strcmp(mode, "workspace") == 0) return BAR_ICON_WORKSPACE;
    if (strcmp(mode, "overview") == 0) return BAR_ICON_OVERVIEW;
    return BAR_ICON_ALERT;
}

/* An island: a deep shadow, a hairline edge, ink with a faint sheen at the
 * top, and for the centre light through blinds. */
static void island(struct canvas *canvas, int x, int width, bool blinds) {
    const int s = canvas->s;
    const int y = BAR_ISLAND_TOP * s;
    const int height = BAR_ISLAND_HEIGHT * s;
    const int radius = 9 * s;
    fill_rounded(canvas, x - 2 * s, y, width + 4 * s, height + 4 * s, radius + 2 * s, C_VOID, 0.35);
    fill_rounded(canvas, x, y, width, height, radius, C_EDGE, 0.95);
    fill_rounded_vertical(canvas, x + s, y + s, width - 2 * s, height - 2 * s, radius - s, C_INK_TOP, C_INK,
        0.96);
    if (blinds) {
        fill_blinds(canvas, x + s, y + s, width - 2 * s, height - 2 * s, radius - s, 0.07);
    }
}

/* A workspace without an icon shows its initial. */
static void draw_initial(struct canvas *canvas, struct bar_fonts *fonts, const char *name, int cx, int cy,
        uint32_t rgb) {
    char letter[2] = { (char)toupper((unsigned char)name[0]), '\0' };
    const int w = text_width(fonts->bold, letter, 0, NULL);
    draw_text(canvas, fonts->bold, letter, cx - w / 2, centred_baseline(fonts->bold, cy), rgb, 0);
}

/* The name of a jail in its color. Returns its width. */
static int draw_jail(struct canvas *canvas, struct bar_fonts *fonts, const char *name, uint32_t rgb, int x, int cy) {
    const int s = canvas->s;
    const unsigned light = ((rgb >> 16) & 0xff) * 299 + ((rgb >> 8) & 0xff) * 587 + (rgb & 0xff) * 114;
    const int text = text_width(fonts->small_bold, name, 0, NULL);
    fill_rounded(canvas, x, cy - 10 * s, text + 14 * s, 20 * s, 5 * s, rgb, 1);
    draw_text(canvas, fonts->small_bold, name, x + 7 * s, centred_baseline(fonts->small_bold, cy),
        light > 128000 ? C_INK : C_PAPER, 0);
    return text + 14 * s;
}

/* The text that the user carries to another clipboard: where it is from, and
 * its length, which should be that of what they copied. Returns its width. */
static int draw_carry(struct canvas *canvas, const struct bar_model *model, struct bar_fonts *fonts, int x0, int cy) {
    const int s = canvas->s;
    int x = x0 + 6 * s;
    draw_icon(canvas, BAR_ICON_CARRY, ICON - 2, x + ICON / 2 * s, cy, C_PAPER, 1);
    x += ICON * s + 6 * s;
    if (model->carry_from[0] != '\0') {
        x += draw_jail(canvas, fonts, model->carry_from, model->carry_color, x, cy) + 7 * s;
    }
    char length[16];
    snprintf(length, sizeof(length), model->carry_length < 10000 ? "%d" : "%dk",
        model->carry_length < 10000 ? model->carry_length : model->carry_length / 1000);
    return x + draw_text(canvas, fonts->small, length, x, centred_baseline(fonts->small, cy), C_SILVER, 0) + 4 * s - x0;
}

/* The left island from x0; returns its width. */
static int draw_left(struct canvas *canvas, const struct bar_model *model, struct bar_fonts *fonts, int x0) {
    const int s = canvas->s;
    const int cy = (BAR_ISLAND_TOP + BAR_ISLAND_HEIGHT / 2) * s;
    int x = x0 + 12 * s;
    draw_icon(canvas, BAR_ICON_LOGO, ICON, x + ICON / 2 * s, cy, C_PAPER, 1);
    x += ICON * s + 10 * s;
    separator(canvas, x, cy);
    x += s + 8 * s;
    for (int index = 0; index < model->workspace_count; ++index) {
        const struct bar_workspace *workspace = &model->workspaces[index];
        const enum bar_icon icon = workspace_icon(workspace->name);
        if (index == model->focused_workspace) {
            /* Paper under the light: the current workspace, its sheets as
             * ink ticks, the current sheet in red. */
            const bool dots = model->sheet_count > 1;
            const int ticks = dots ? 14 * s + (model->sheet_count - 1) * 9 * s : 0;
            const int pill = 10 * s + ICON * s + (dots ? 9 * s + ticks : 0) + 10 * s;
            fill_rounded(canvas, x, cy - 13 * s, pill, 26 * s, 7 * s, C_PAPER, 1);
            const int icon_x = x + 10 * s + ICON / 2 * s;
            if (icon != BAR_ICON_NONE) {
                draw_icon(canvas, icon, ICON, icon_x, cy, C_INK, 1);
            } else {
                draw_initial(canvas, fonts, workspace->name, icon_x, cy, C_INK);
            }
            int dx = x + 10 * s + ICON * s + 9 * s;
            for (int sheet = 0; dots && sheet < model->sheet_count; ++sheet) {
                if (sheet == model->focused_sheet) {
                    fill_rounded(canvas, dx, cy - 2 * s, 14 * s, 4 * s, s, C_RED, 1);
                    dx += 14 * s + 4 * s;
                } else {
                    fill_rounded(canvas, dx, cy - 2 * s, 5 * s, 5 * s, s, C_INK,
                        model->sheet_used[sheet] ? 0.9 : 0.22);
                    dx += 5 * s + 4 * s;
                }
            }
            x += pill + 4 * s;
        } else {
            /* Shown on another output: paper with a line; with windows:
             * silver with a dot; empty: ash. */
            const uint32_t rgb = workspace->shown ? C_PAPER : workspace->windows > 0 ? C_SILVER : C_ASH;
            const int cx = x + 16 * s;
            const int lift = workspace->shown || workspace->windows > 0 ? s : 0;
            if (icon != BAR_ICON_NONE) {
                draw_icon(canvas, icon, ICON - 2, cx, cy - lift, rgb, 1);
            } else {
                draw_initial(canvas, fonts, workspace->name, cx, cy - lift, rgb);
            }
            if (workspace->shown) {
                fill_rounded(canvas, cx - 5 * s, cy + 11 * s, 10 * s, 2 * s, s, rgb, 1);
            } else if (workspace->windows > 0) {
                fill_rounded(canvas, cx - 2 * s, cy + 10 * s, 4 * s, 4 * s, 2 * s, rgb, 1);
            }
            x += 32 * s;
        }
    }
    if (model->scratch_hidden > 0 || model->scratch_shown) {
        x += 2 * s;
        const uint32_t rgb = model->scratch_shown ? C_PAPER : C_SILVER;
        const int cx = x + 15 * s;
        draw_icon(canvas, BAR_ICON_GHOST, ICON - 2, cx, cy, rgb, 1);
        if (model->scratch_hidden > 0) {
            char count[16];
            snprintf(count, sizeof(count), "%d", model->scratch_hidden > 9 ? 9 : model->scratch_hidden);
            const int bx = cx + 9 * s;
            const int by = cy - 8 * s;
            fill_rounded(canvas, bx - 7 * s, by - 7 * s, 14 * s, 14 * s, 7 * s, C_INK, 1);
            fill_rounded(canvas, bx - 6 * s, by - 6 * s, 12 * s, 12 * s, 6 * s, C_PAPER, 1);
            const int w = text_width(fonts->small_bold, count, 0, NULL);
            draw_text(canvas, fonts->small_bold, count, bx - w / 2, centred_baseline(fonts->small_bold, by),
                C_INK, 0);
        }
        x += 34 * s;
    }
    if (strcmp(model->mode, "normal") != 0) {
        fill_rounded(canvas, x + 2 * s, cy - 13 * s, 34 * s, 26 * s, 7 * s, C_RED, 1);
        draw_icon(canvas, mode_icon(model->mode), ICON - 2, x + 19 * s, cy, C_PAPER, 1);
        x += 38 * s;
    }
    if (model->carry_length > 0) {
        x += draw_carry(canvas, model, fonts, x, cy);
    }
    return x + 8 * s - x0;
}

/* The centre island, centred on the output; returns its width. */
static int draw_centre(struct canvas *canvas, const struct bar_model *model, struct bar_fonts *fonts, int x0) {
    const int s = canvas->s;
    const int cy = (BAR_ISLAND_TOP + BAR_ISLAND_HEIGHT / 2) * s;
    if (!model->has_window) {
        draw_icon(canvas, BAR_ICON_MONITOR, ICON - 2, x0 + 24 * s, cy, C_ASH, 1);
        return 48 * s;
    }
    enum bar_icon badge = BAR_ICON_NONE;
    if (model->arrange == 1) {
        badge = BAR_ICON_FLOAT;
    } else if (model->arrange == 2) {
        badge = BAR_ICON_MAXIMIZE;
    } else if (model->arrange == 3) {
        badge = BAR_ICON_FULLSCREEN;
    }
    const char *shown = model->title[0] != '\0' ? model->title : model->app;
    int x = x0 + 16 * s;
    draw_icon(canvas, app_icon(model), ICON, x + ICON / 2 * s, cy, C_PAPER, 1);
    x += ICON * s + 11 * s;
    separator(canvas, x, cy);
    x += s + 11 * s;
    int room = 820 * s;
    if (model->jail[0] != '\0') {
        /* Where the window is from, before the title: the title is the
         * program's own word. */
        const int label = draw_jail(canvas, fonts, model->jail, model->jail_color, x, cy) + 10 * s;
        x += label;
        room -= label;
    }
    x += draw_text(canvas, fonts->text, shown, x, centred_baseline(fonts->text, cy), C_PAPER, room);
    if (badge != BAR_ICON_NONE) {
        x += 12 * s;
        draw_icon(canvas, badge, ICON_SMALL, x + ICON_SMALL / 2 * s, cy, C_SILVER, 1);
        x += ICON_SMALL * s;
    }
    const int width = x + 18 * s - x0;
    /* The one red line: under the middle of the title. */
    fill_rounded(canvas, x0 + width / 2 - 12 * s, (BAR_ISLAND_TOP + BAR_ISLAND_HEIGHT) * s - 4 * s,
        24 * s, 2 * s, s, C_RED, 0.9);
    return width;
}

/* The right island from x0; returns its width. */
static int draw_right(struct canvas *canvas, const struct bar_model *model, struct bar_fonts *fonts, int x0) {
    const int s = canvas->s;
    const int cy = (BAR_ISLAND_TOP + BAR_ISLAND_HEIGHT / 2) * s;
    int x = x0 + 14 * s;
    enum bar_icon icon = BAR_ICON_OFFLINE;
    uint32_t rgb = C_RED;
    if (model->link == BAR_LINK_WIFI) {
        icon = BAR_ICON_WIFI;
        rgb = C_SILVER;
    } else if (model->link == BAR_LINK_ETHERNET) {
        icon = BAR_ICON_ETHERNET;
        rgb = C_SILVER;
    }
    draw_icon(canvas, icon, ICON - 2, x + ICON / 2 * s, cy, rgb, 1);
    x += ICON * s;
    if (model->link != BAR_LINK_OFFLINE && model->address[0] != '\0') {
        x += 9 * s;
        x += draw_text(canvas, fonts->small, model->address, x, centred_baseline(fonts->small, cy), C_SILVER, 0);
    }
    if (model->zfs != BAR_ZFS_NONE) {
        x += 13 * s;
        separator(canvas, x, cy);
        x += s + 13 * s;
        const bool alarm = model->zfs != BAR_ZFS_ONLINE || model->zfs_capacity >= 90;
        const uint32_t ring = alarm ? C_RED : model->zfs_capacity >= 80 ? C_SILVER : C_PAPER;
        const double fraction = model->zfs == BAR_ZFS_FAULTED ? 1.0 : model->zfs_capacity / 100.0;
        draw_ring(canvas, x + 12 * s, cy, 10 * s, 2 * s + s / 2, fraction, ring, C_SMOKE);
        draw_icon(canvas, BAR_ICON_ZFS, 10, x + 12 * s, cy, ring, 1);
        x += 24 * s;
    }
    x += 13 * s;
    separator(canvas, x, cy);
    x += s + 13 * s;
    const int time = text_width(fonts->bold, model->time, 0, NULL);
    const int date = text_width(fonts->small, model->date, 0, NULL);
    const int column = time > date ? time : date;
    if (fonts->bold != NULL && fonts->small != NULL) {
        draw_text(canvas, fonts->bold, model->time, x + column - time, cy + 1 * s, C_PAPER, 0);
        draw_text(canvas, fonts->small, model->date, x + column - date, cy + 1 * s + fonts->small->ascent + s,
            C_ASH, 0);
    }
    return x + column + 14 * s - x0;
}

void bar_render(pixman_image_t *target, const struct bar_model *model, struct bar_fonts *fonts) {
    struct canvas canvas = {
        .image = target,
        .width = pixman_image_get_width(target),
        .height = pixman_image_get_height(target),
        .s = fonts->scale > 0 ? fonts->scale : 1
    };
    const pixman_color_t clear = { 0, 0, 0, 0 };
    pixman_image_t *transparent = pixman_image_create_solid_fill(&clear);
    if (transparent != NULL) {
        pixman_image_composite32(PIXMAN_OP_SRC, transparent, NULL, target, 0, 0, 0, 0, 0, 0,
            canvas.width, canvas.height);
        pixman_image_unref(transparent);
    }
    /* Each island is laid out once without drawing, for its width, then
     * drawn over its background: one code path for both. */
    const int s = canvas.s;
    struct canvas measure = canvas;
    measure.measure = true;

    const int right = draw_right(&measure, model, fonts, 0);
    const int right_x = canvas.width - 12 * s - right;
    island(&canvas, right_x, right, false);
    draw_right(&canvas, model, fonts, right_x);

    const int left = draw_left(&measure, model, fonts, 12 * s);
    island(&canvas, 12 * s, left, false);
    draw_left(&canvas, model, fonts, 12 * s);

    const int centre = draw_centre(&measure, model, fonts, 0);
    const int centre_x = canvas.width / 2 - centre / 2;
    island(&canvas, centre_x, centre, model->has_window);
    draw_centre(&canvas, model, fonts, centre_x);
}

static struct fcft_font *load(int pixels, const char *weight) {
    /* One fontconfig pattern listing families: fontconfig picks the first
     * installed one. (As separate names, fcft would take the best match of
     * the first, installed or not, and use the others only for missing
     * glyphs.) */
    const char *names[] = { "JetBrains Mono,JetBrainsMono Nerd Font,DejaVu Sans Mono,monospace" };
    char attributes[96];
    snprintf(attributes, sizeof(attributes), "pixelsize=%d%s%s", pixels, weight != NULL ? ":weight=" : "",
        weight != NULL ? weight : "");
    return fcft_from_name(sizeof(names) / sizeof(names[0]), names, attributes);
}

bool bar_fonts_load(struct bar_fonts *fonts, int scale) {
    const int s = scale > 0 ? scale : 1;
    *fonts = (struct bar_fonts){
        .text = load(14 * s, NULL),
        .bold = load(15 * s, "bold"),
        .small = load(11 * s, NULL),
        .small_bold = load(10 * s, "bold"),
        .scale = s
    };
    return fonts->text != NULL && fonts->bold != NULL && fonts->small != NULL && fonts->small_bold != NULL;
}

void bar_fonts_free(struct bar_fonts *fonts) {
    struct fcft_font *list[] = { fonts->text, fonts->bold, fonts->small, fonts->small_bold };
    for (size_t index = 0; index < sizeof(list) / sizeof(list[0]); ++index) {
        if (list[index] != NULL) {
            fcft_destroy(list[index]);
        }
    }
    *fonts = (struct bar_fonts){0};
}
