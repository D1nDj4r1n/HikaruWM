#ifndef HIKARU_BAR_RENDER_H
#define HIKARU_BAR_RENDER_H

#include "bar.h"

#include <fcft/fcft.h>
#include <pixman.h>

struct bar_fonts {
    struct fcft_font *text;
    struct fcft_font *bold;
    struct fcft_font *small;
    struct fcft_font *small_bold;
    struct fcft_font *icon;
    struct fcft_font *icon_small;
    int scale;
};

/* fcft_init must have run. The fonts are the first installed of
 * JetBrainsMono Nerd Font, Symbols Nerd Font, and monospace, at sizes for
 * this integer scale. */
bool bar_fonts_load(struct bar_fonts *fonts, int scale);
void bar_fonts_free(struct bar_fonts *fonts);

/* Draws the bar into target (premultiplied ARGB, buffer pixels), clearing
 * it first. The layout is for one output: islands left, centre, right. */
void bar_render(pixman_image_t *target, const struct bar_model *model, struct bar_fonts *fonts);

#endif
