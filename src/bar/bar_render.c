/* Draws the bar: three floating islands on a transparent strip. Shapes are
 * anti-aliased by a coverage mask computed here (rounded rectangles, dots,
 * the ZFS ring); glyphs come from fcft. Colors are Catppuccin Mocha, the
 * palette of Hikaru's borders, foot, tmux, and mako. */
#include "bar_render.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BAR_PI 3.14159265358979323846

/* Catppuccin Mocha. */
#define C_CRUST 0x11111bu
#define C_BASE 0x1e1e2eu
#define C_SURFACE0 0x313244u
#define C_SURFACE1 0x45475au
#define C_OVERLAY0 0x6c7086u
#define C_SUBTEXT0 0xa6adc8u
#define C_TEXT 0xcdd6f4u
#define C_LAVENDER 0xb4befeu
#define C_BLUE 0x89b4fau
#define C_SKY 0x89dcebu
#define C_TEAL 0x94e2d5u
#define C_GREEN 0xa6e3a1u
#define C_YELLOW 0xf9e2afu
#define C_PEACH 0xfab387u
#define C_RED 0xf38ba8u
#define C_MAUVE 0xcba6f7u
#define C_PINK 0xf5c2e7u

/* Nerd Font code points (glyphnames.json names in comments). */
#define I_LOGO 0xf0ae2u        /* md-star_four_points: hikaru, "to shine" */
#define I_HOME 0xf02dcu        /* md-home */
#define I_CODE 0xf0169u        /* md-code_braces */
#define I_FLASK 0xf0093u       /* md-flask */
#define I_CHAT 0xf0b79u        /* md-chat */
#define I_WEB 0xf059fu         /* md-web */
#define I_MAIL 0xf01eeu        /* md-email */
#define I_MUSIC 0xf075au       /* md-music */
#define I_GAME 0xf0297u        /* md-gamepad_variant */
#define I_NOTES 0xf082eu       /* md-notebook */
#define I_GHOST 0xf02a0u       /* md-ghost */
#define I_MOVE 0xf01beu        /* md-cursor_move */
#define I_RESIZE 0xf0a68u      /* md-resize */
#define I_MARK 0xf00c0u        /* md-bookmark */
#define I_GROUP 0xf02c3u       /* md-group */
#define I_SHEET 0xf0328u       /* md-layers */
#define I_WORKSPACE 0xf037au   /* md-monitor_multiple */
#define I_OVERVIEW 0xf0570u    /* md-view_grid */
#define I_ALERT 0xf0028u       /* md-alert_circle */
#define I_APP 0xf08c6u         /* md-application */
#define I_TERMINAL 0xe795u     /* dev-terminal */
#define I_VIM 0xe62bu          /* custom-vim */
#define I_FIREFOX 0xf0239u     /* md-firefox */
#define I_CHROME 0xf02afu      /* md-google_chrome */
#define I_FOLDER 0xf024bu      /* md-folder */
#define I_PLAY 0xf040cu        /* md-play_circle */
#define I_IMAGE 0xf02e9u       /* md-image */
#define I_MONITOR 0xf0379u     /* md-monitor */
#define I_FLOAT 0xf0e59u       /* md-picture_in_picture_top_right */
#define I_MAXIMIZE 0xf05afu    /* md-window_maximize */
#define I_FULLSCREEN 0xf0293u  /* md-fullscreen */
#define I_WIFI 0xf05a9u        /* md-wifi */
#define I_ETHERNET 0xf0200u    /* md-ethernet */
#define I_OFFLINE 0xf0319u     /* md-lan_disconnect */
#define I_DISK 0xf01bcu        /* md-database */

struct canvas {
    pixman_image_t *image;
    int width;
    int height;
    int s;  /* scale */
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

/* Coverage of an axis-aligned rounded box of size w x h, radius r, at the
 * pixel centre (px, py), from its signed distance. */
static double rounded_coverage(double px, double py, double w, double h, double r) {
    const double qx = fabs(px - w / 2) - (w / 2 - r);
    const double qy = fabs(py - h / 2) - (h / 2 - r);
    const double ox = qx > 0 ? qx : 0;
    const double oy = qy > 0 ? qy : 0;
    const double inside = qx > qy ? qx : qy;
    const double distance = sqrt(ox * ox + oy * oy) + (inside < 0 ? inside : 0) - r;
    const double coverage = 0.5 - distance;
    return coverage < 0 ? 0 : coverage > 1 ? 1 : coverage;
}

/* Fills a rounded box (buffer pixels) with source. */
static void fill_rounded_with(struct canvas *canvas, pixman_image_t *source, int x, int y,
        int width, int height, int radius) {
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
            coverage[row * stride + column] = (uint8_t)(255 * rounded_coverage(column + 0.5, row + 0.5,
                width, height, r) + 0.5);
        }
    }
    composite_mask(canvas, source, coverage, stride, x, y, width, height);
    free(coverage);
}

static void fill_rounded(struct canvas *canvas, int x, int y, int width, int height, int radius,
        uint32_t rgb, double alpha) {
    const pixman_color_t color = premultiplied(rgb, alpha);
    pixman_image_t *source = pixman_image_create_solid_fill(&color);
    if (source != NULL) {
        fill_rounded_with(canvas, source, x, y, width, height, radius);
        pixman_image_unref(source);
    }
}

/* Left-to-right gradient fill of a rounded box. */
static void fill_rounded_gradient(struct canvas *canvas, int x, int y, int width, int height, int radius,
        uint32_t from, uint32_t to) {
    const pixman_point_fixed_t start = { 0, 0 };
    const pixman_point_fixed_t end = { pixman_int_to_fixed(width), 0 };
    pixman_gradient_stop_t stops[2] = {
        { pixman_int_to_fixed(0), premultiplied(from, 1) },
        { pixman_int_to_fixed(1), premultiplied(to, 1) }
    };
    pixman_image_t *source = pixman_image_create_linear_gradient(&start, &end, stops, 2);
    if (source != NULL) {
        fill_rounded_with(canvas, source, x, y, width, height, radius);
        pixman_image_unref(source);
    }
}

static void fill_circle(struct canvas *canvas, int cx, int cy, int diameter, uint32_t rgb, double alpha) {
    fill_rounded(canvas, cx - diameter / 2, cy - diameter / 2, diameter, diameter, diameter / 2, rgb, alpha);
}

/* A ring around (cx, cy): the whole track, then fraction of it clockwise
 * from the top in rgb. */
static void draw_ring(struct canvas *canvas, int cx, int cy, int radius, int thickness, double fraction,
        uint32_t rgb, uint32_t track) {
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
    for (int row = 0; row < size; ++row) {
        for (int column = 0; column < size; ++column) {
            const double dx = column + 0.5 - centre;
            const double dy = row + 0.5 - centre;
            const double distance = sqrt(dx * dx + dy * dy);
            double coverage = thickness / 2.0 + 0.5 - fabs(distance - radius);
            coverage = coverage < 0 ? 0 : coverage > 1 ? 1 : coverage;
            ring[row * stride + column] = (uint8_t)(255 * coverage + 0.5);
            double angle = atan2(dx, -dy);
            if (angle < 0) {
                angle += 2 * BAR_PI;
            }
            if (angle <= limit) {
                arc[row * stride + column] = (uint8_t)(255 * coverage + 0.5);
            }
        }
    }
    const pixman_color_t track_color = premultiplied(track, 1);
    const pixman_color_t arc_color = premultiplied(rgb, 1);
    pixman_image_t *track_source = pixman_image_create_solid_fill(&track_color);
    pixman_image_t *arc_source = pixman_image_create_solid_fill(&arc_color);
    if (track_source != NULL && arc_source != NULL) {
        composite_mask(canvas, track_source, ring, stride, cx - size / 2, cy - size / 2, size, size);
        composite_mask(canvas, arc_source, arc, stride, cx - size / 2, cy - size / 2, size, size);
    }
    if (track_source != NULL) pixman_image_unref(track_source);
    if (arc_source != NULL) pixman_image_unref(arc_source);
    free(ring);
    free(arc);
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

/* An icon centred on (cx, cy) by its own ink box. */
static void draw_icon(struct canvas *canvas, struct fcft_font *font, uint32_t codepoint, int cx, int cy,
        uint32_t rgb) {
    const struct fcft_glyph *glyph = glyph_of(font, codepoint);
    if (glyph != NULL) {
        blit_glyph(canvas, glyph, cx - glyph->width / 2, cy - glyph->height / 2, rgb);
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
    const struct fcft_glyph *ellipsis = glyph_of(font, 0x2026u);
    const int ellipsis_width = ellipsis != NULL ? ellipsis->advance.x : 0;
    const unsigned char *cursor = (const unsigned char *)text;
    int width = 0;
    if (fits != NULL) {
        *fits = strlen(text);
    }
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

/* Draws text from x at baseline y; returns the width used. A text wider
 * than max_width (if > 0) ends in an ellipsis. */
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
            blit_glyph(canvas, glyph, pen + glyph->x, y - glyph->y, rgb);
            pen += glyph->advance.x;
        }
    }
    if (cut) {
        const struct fcft_glyph *ellipsis = glyph_of(font, 0x2026u);
        if (ellipsis != NULL) {
            blit_glyph(canvas, ellipsis, pen + ellipsis->x, y - ellipsis->y, rgb);
            pen += ellipsis->advance.x;
        }
    }
    return pen - x;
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

static uint32_t workspace_icon(const char *name) {
    static const struct { const char *word; uint32_t icon; } icons[] = {
        { "default", I_HOME }, { "home", I_HOME }, { "dev", I_CODE }, { "code", I_CODE },
        { "research", I_FLASK }, { "lab", I_FLASK }, { "comm", I_CHAT }, { "chat", I_CHAT },
        { "web", I_WEB }, { "browse", I_WEB }, { "mail", I_MAIL }, { "music", I_MUSIC },
        { "game", I_GAME }, { "note", I_NOTES }
    };
    for (size_t index = 0; index < sizeof(icons) / sizeof(icons[0]); ++index) {
        if (contains(name, icons[index].word)) {
            return icons[index].icon;
        }
    }
    return 0;
}

static void app_icon(const struct bar_model *model, uint32_t *icon, uint32_t *rgb) {
    static const struct { const char *word; uint32_t icon; uint32_t rgb; } apps[] = {
        { "vim", I_VIM, C_GREEN }, { "firefox", I_FIREFOX, C_PEACH }, { "librewolf", I_FIREFOX, C_PEACH },
        { "chrom", I_CHROME, C_YELLOW }, { "foot", I_TERMINAL, C_GREEN }, { "term", I_TERMINAL, C_GREEN },
        { "tmux", I_TERMINAL, C_GREEN }, { "kitty", I_TERMINAL, C_GREEN }, { "mail", I_MAIL, C_BLUE },
        { "thunderbird", I_MAIL, C_BLUE }, { "thunar", I_FOLDER, C_YELLOW }, { "pcmanfm", I_FOLDER, C_YELLOW },
        { "nautilus", I_FOLDER, C_YELLOW }, { "mpv", I_PLAY, C_RED }, { "vlc", I_PLAY, C_PEACH },
        { "imv", I_IMAGE, C_PINK }, { "feh", I_IMAGE, C_PINK }
    };
    /* The title first: nvim runs inside a terminal. */
    for (size_t index = 0; index < sizeof(apps) / sizeof(apps[0]); ++index) {
        if (contains(model->title, apps[index].word) && apps[index].icon == I_VIM) {
            *icon = I_VIM;
            *rgb = C_GREEN;
            return;
        }
    }
    for (size_t index = 0; index < sizeof(apps) / sizeof(apps[0]); ++index) {
        if (contains(model->app, apps[index].word)) {
            *icon = apps[index].icon;
            *rgb = apps[index].rgb;
            return;
        }
    }
    *icon = I_APP;
    *rgb = C_BLUE;
}

static uint32_t mode_icon(const char *mode) {
    if (strcmp(mode, "move") == 0) return I_MOVE;
    if (strcmp(mode, "resize") == 0) return I_RESIZE;
    if (strncmp(mode, "mark", 4) == 0) return I_MARK;
    if (strcmp(mode, "group") == 0) return I_GROUP;
    if (strcmp(mode, "sheet") == 0) return I_SHEET;
    if (strcmp(mode, "workspace") == 0) return I_WORKSPACE;
    if (strcmp(mode, "overview") == 0) return I_OVERVIEW;
    return I_ALERT;
}

/* An island: soft shadow, hairline edge, translucent base. */
static void island(struct canvas *canvas, int x, int width) {
    const int s = canvas->s;
    const int y = BAR_ISLAND_TOP * s;
    const int height = BAR_ISLAND_HEIGHT * s;
    const int radius = 14 * s;
    fill_rounded(canvas, x - s, y + s, width + 2 * s, height + 2 * s, radius + s, C_CRUST, 0.35);
    fill_rounded(canvas, x, y, width, height, radius, C_SURFACE0, 0.95);
    fill_rounded(canvas, x + s, y + s, width - 2 * s, height - 2 * s, radius - s, C_BASE, 0.94);
}

/* Width of the sheet indicator row inside the workspace pill. */
static int sheets_width(const struct bar_model *model, int s) {
    if (model->sheet_count <= 1) {
        return 0;
    }
    return (model->sheet_count - 1) * 11 * s + 18 * s;
}

static int left_width(const struct bar_model *model, struct bar_fonts *fonts) {
    const int s = fonts->scale;
    int width = 12 * s + 22 * s + 8 * s;   /* padding, logo, gap */
    for (int index = 0; index < model->workspace_count; ++index) {
        if (index == model->focused_workspace) {
            const int dots = sheets_width(model, s);
            width += 12 * s + 20 * s + (dots > 0 ? 10 * s + dots : 0) + 12 * s + 4 * s;
        } else {
            width += 32 * s;
        }
    }
    if (model->scratch_hidden > 0 || model->scratch_shown) {
        width += 36 * s;
    }
    if (strcmp(model->mode, "normal") != 0) {
        width += 40 * s;
    }
    return width + 8 * s;
}

static void draw_left(struct canvas *canvas, const struct bar_model *model, struct bar_fonts *fonts) {
    const int s = canvas->s;
    const int x0 = 12 * s;
    const int cy = (BAR_ISLAND_TOP + BAR_ISLAND_HEIGHT / 2) * s;
    island(canvas, x0, left_width(model, fonts));
    int x = x0 + 12 * s;
    draw_icon(canvas, fonts->icon, I_LOGO, x + 11 * s, cy, C_LAVENDER);
    x += 22 * s + 8 * s;
    for (int index = 0; index < model->workspace_count; ++index) {
        const struct bar_workspace *workspace = &model->workspaces[index];
        const uint32_t icon = workspace_icon(workspace->name);
        if (index == model->focused_workspace) {
            const int dots = sheets_width(model, s);
            const int pill = 12 * s + 20 * s + (dots > 0 ? 10 * s + dots : 0) + 12 * s;
            fill_rounded_gradient(canvas, x, cy - 13 * s, pill, 26 * s, 13 * s, C_MAUVE, C_BLUE);
            const int icon_x = x + 12 * s + 10 * s;
            if (icon != 0) {
                draw_icon(canvas, fonts->icon, icon, icon_x, cy, C_CRUST);
            } else {
                char letter[2] = { (char)toupper((unsigned char)workspace->name[0]), '\0' };
                const int w = text_width(fonts->bold, letter, 0, NULL);
                draw_text(canvas, fonts->bold, letter, icon_x - w / 2,
                    cy + (fonts->bold->ascent - fonts->bold->descent) / 2, C_CRUST, 0);
            }
            int dx = x + 12 * s + 20 * s + 10 * s;
            for (int sheet = 0; dots > 0 && sheet < model->sheet_count; ++sheet) {
                if (sheet == model->focused_sheet) {
                    fill_rounded(canvas, dx, cy - 3 * s, 16 * s, 6 * s, 3 * s, C_CRUST, 0.95);
                    dx += 16 * s + 5 * s;
                } else {
                    fill_circle(canvas, dx + 3 * s, cy, 6 * s, C_CRUST,
                        model->sheet_used[sheet] ? 0.85 : 0.3);
                    dx += 6 * s + 5 * s;
                }
            }
            x += pill + 4 * s;
        } else {
            const uint32_t rgb = workspace->shown ? C_SKY : workspace->windows > 0 ? C_TEXT : C_OVERLAY0;
            const int cx = x + 16 * s;
            if (icon != 0) {
                draw_icon(canvas, fonts->icon, icon, cx, cy - (workspace->windows > 0 ? s : 0), rgb);
            } else {
                char letter[2] = { (char)toupper((unsigned char)workspace->name[0]), '\0' };
                const int w = text_width(fonts->bold, letter, 0, NULL);
                draw_text(canvas, fonts->bold, letter, cx - w / 2,
                    cy + (fonts->bold->ascent - fonts->bold->descent) / 2, rgb, 0);
            }
            if (workspace->windows > 0) {
                fill_circle(canvas, cx, cy + 11 * s, 4 * s, rgb, 0.9);
            }
            x += 32 * s;
        }
    }
    if (model->scratch_hidden > 0 || model->scratch_shown) {
        const uint32_t rgb = model->scratch_shown ? C_PEACH : C_MAUVE;
        const int cx = x + 16 * s;
        draw_icon(canvas, fonts->icon, I_GHOST, cx, cy, rgb);
        if (model->scratch_hidden > 0) {
            char count[16];
            snprintf(count, sizeof(count), "%d", model->scratch_hidden > 9 ? 9 : model->scratch_hidden);
            const int bx = cx + 10 * s;
            const int by = cy - 9 * s;
            fill_circle(canvas, bx, by, 14 * s, rgb, 1);
            const int w = text_width(fonts->small_bold, count, 0, NULL);
            draw_text(canvas, fonts->small_bold, count, bx - w / 2,
                by + (fonts->small_bold->ascent - fonts->small_bold->descent) / 2, C_CRUST, 0);
        }
        x += 36 * s;
    }
    if (strcmp(model->mode, "normal") != 0) {
        fill_rounded(canvas, x + 2 * s, cy - 13 * s, 34 * s, 26 * s, 13 * s, C_RED, 1);
        draw_icon(canvas, fonts->icon, mode_icon(model->mode), x + 19 * s, cy, C_CRUST);
    }
}

static void draw_centre(struct canvas *canvas, const struct bar_model *model, struct bar_fonts *fonts) {
    const int s = canvas->s;
    const int cy = (BAR_ISLAND_TOP + BAR_ISLAND_HEIGHT / 2) * s;
    if (!model->has_window) {
        const int width = 46 * s;
        island(canvas, canvas->width / 2 - width / 2, width);
        draw_icon(canvas, fonts->icon, I_MONITOR, canvas->width / 2, cy, C_OVERLAY0);
        return;
    }
    uint32_t icon = I_APP;
    uint32_t icon_rgb = C_BLUE;
    app_icon(model, &icon, &icon_rgb);
    uint32_t badge = 0;
    uint32_t badge_rgb = C_TEXT;
    if (model->arrange == 1) {
        badge = I_FLOAT;
        badge_rgb = C_YELLOW;
    } else if (model->arrange == 2) {
        badge = I_MAXIMIZE;
        badge_rgb = C_SKY;
    } else if (model->arrange == 3) {
        badge = I_FULLSCREEN;
        badge_rgb = C_RED;
    }
    const char *shown = model->title[0] != '\0' ? model->title : model->app;
    const int max_title = 820 * s;
    int title = text_width(fonts->text, shown, 0, NULL);
    if (title > max_title) {
        title = max_title;
    }
    const int width = 16 * s + 22 * s + 10 * s + title + (badge != 0 ? 12 * s + 18 * s : 0) + 18 * s;
    const int x = canvas->width / 2 - width / 2;
    island(canvas, x, width);
    /* An accent line under the title, in the app's color. */
    fill_rounded(canvas, x + 18 * s, (BAR_ISLAND_TOP + BAR_ISLAND_HEIGHT) * s - 3 * s,
        width - 36 * s, 2 * s, s, icon_rgb, 0.55);
    draw_icon(canvas, fonts->icon, icon, x + 16 * s + 11 * s, cy, icon_rgb);
    const int baseline = cy + (fonts->text->ascent - fonts->text->descent) / 2;
    draw_text(canvas, fonts->text, shown, x + 16 * s + 22 * s + 10 * s, baseline, C_TEXT, max_title);
    if (badge != 0) {
        draw_icon(canvas, fonts->icon_small, badge, x + width - 18 * s - 9 * s, cy, badge_rgb);
    }
}

static int right_width(const struct bar_model *model, struct bar_fonts *fonts) {
    const int s = fonts->scale;
    int width = 14 * s + 22 * s;   /* padding, network icon */
    if (model->link != BAR_LINK_OFFLINE && model->address[0] != '\0') {
        width += 8 * s + text_width(fonts->small, model->address, 0, NULL);
    }
    if (model->zfs != BAR_ZFS_NONE) {
        width += 16 * s + 26 * s;
    }
    const int time = text_width(fonts->bold, model->time, 0, NULL);
    const int date = text_width(fonts->small, model->date, 0, NULL);
    width += 16 * s + (time > date ? time : date) + 14 * s;
    return width;
}

static void draw_right(struct canvas *canvas, const struct bar_model *model, struct bar_fonts *fonts) {
    const int s = canvas->s;
    const int cy = (BAR_ISLAND_TOP + BAR_ISLAND_HEIGHT / 2) * s;
    const int width = right_width(model, fonts);
    const int x0 = canvas->width - 12 * s - width;
    island(canvas, x0, width);
    int x = x0 + 14 * s;
    uint32_t icon = I_OFFLINE;
    uint32_t rgb = C_RED;
    if (model->link == BAR_LINK_WIFI) {
        icon = I_WIFI;
        rgb = C_TEAL;
    } else if (model->link == BAR_LINK_ETHERNET) {
        icon = I_ETHERNET;
        rgb = C_SKY;
    }
    draw_icon(canvas, fonts->icon, icon, x + 11 * s, cy, rgb);
    x += 22 * s;
    if (model->link != BAR_LINK_OFFLINE && model->address[0] != '\0') {
        x += 8 * s;
        x += draw_text(canvas, fonts->small, model->address, x,
            cy + (fonts->small->ascent - fonts->small->descent) / 2, C_SUBTEXT0, 0);
    }
    if (model->zfs != BAR_ZFS_NONE) {
        x += 16 * s;
        uint32_t ring = C_GREEN;
        if (model->zfs == BAR_ZFS_FAULTED) ring = C_RED;
        else if (model->zfs == BAR_ZFS_DEGRADED || model->zfs_capacity >= 90) ring = C_PEACH;
        else if (model->zfs_capacity >= 80) ring = C_YELLOW;
        const double fraction = model->zfs == BAR_ZFS_FAULTED ? 1.0 : model->zfs_capacity / 100.0;
        draw_ring(canvas, x + 13 * s, cy, 10 * s, 3 * s, fraction, ring, C_SURFACE1);
        draw_icon(canvas, fonts->icon_small, I_DISK, x + 13 * s, cy, ring);
        x += 26 * s;
    }
    x += 16 * s;
    const int time = text_width(fonts->bold, model->time, 0, NULL);
    const int date = text_width(fonts->small, model->date, 0, NULL);
    const int column = time > date ? time : date;
    draw_text(canvas, fonts->bold, model->time, x + column - time, cy + 1 * s, C_TEXT, 0);
    draw_text(canvas, fonts->small, model->date, x + column - date, cy + 1 * s + fonts->small->ascent + s,
        C_SUBTEXT0, 0);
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
    if (fonts->text == NULL || fonts->bold == NULL || fonts->small == NULL || fonts->small_bold == NULL ||
        fonts->icon == NULL || fonts->icon_small == NULL) {
        return;
    }
    draw_right(&canvas, model, fonts);
    draw_left(&canvas, model, fonts);
    draw_centre(&canvas, model, fonts);
}

static struct fcft_font *load(int pixels, const char *weight) {
    const char *names[] = { "JetBrainsMono Nerd Font", "Symbols Nerd Font", "monospace" };
    char attributes[96];
    snprintf(attributes, sizeof(attributes), "pixelsize=%d%s%s", pixels, weight != NULL ? ":weight=" : "",
        weight != NULL ? weight : "");
    return fcft_from_name(3, names, attributes);
}

bool bar_fonts_load(struct bar_fonts *fonts, int scale) {
    const int s = scale > 0 ? scale : 1;
    *fonts = (struct bar_fonts){
        .text = load(14 * s, NULL),
        .bold = load(15 * s, "bold"),
        .small = load(11 * s, NULL),
        .small_bold = load(10 * s, "bold"),
        .icon = load(18 * s, NULL),
        .icon_small = load(12 * s, NULL),
        .scale = s
    };
    return fonts->text != NULL && fonts->bold != NULL && fonts->small != NULL &&
        fonts->small_bold != NULL && fonts->icon != NULL && fonts->icon_small != NULL;
}

void bar_fonts_free(struct bar_fonts *fonts) {
    struct fcft_font *list[] = { fonts->text, fonts->bold, fonts->small, fonts->small_bold,
        fonts->icon, fonts->icon_small };
    for (size_t index = 0; index < sizeof(list) / sizeof(list[0]); ++index) {
        if (list[index] != NULL) {
            fcft_destroy(list[index]);
        }
    }
    *fonts = (struct bar_fonts){0};
}
