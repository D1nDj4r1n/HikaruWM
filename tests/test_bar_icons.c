/* hikaru-bar's own icons: every icon draws, within its box, differently
 * from every other; bad arguments write nothing; erasing shapes cut; the
 * distance math keeps symmetric drawings symmetric. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bar/bar_icons.h"

#define MAX 64

static uint8_t sheets[BAR_ICON_COUNT][20 * 20];

static int at(const uint8_t *coverage, int stride, int x, int y) {
    return coverage[y * stride + x];
}

static void test_every_icon(void) {
    for (int icon = BAR_ICON_NONE + 1; icon < BAR_ICON_COUNT; ++icon) {
        static const int sizes[] = { 14, 20, 48, MAX };
        for (size_t index = 0; index < sizeof(sizes) / sizeof(sizes[0]); ++index) {
            const int size = sizes[index];
            uint8_t coverage[MAX * MAX];
            memset(coverage, 0x77, sizeof(coverage));
            assert(bar_icon_rasterize((enum bar_icon)icon, size, coverage, MAX));
            int ink = 0, full = 0;
            for (int y = 0; y < size; ++y) {
                for (int x = 0; x < size; ++x) {
                    ink += at(coverage, MAX, x, y);
                    full += at(coverage, MAX, x, y) == 255;
                }
                /* Past the box's width the row is untouched. */
                for (int x = size; x < MAX; ++x) {
                    assert(at(coverage, MAX, x, y) == 0x77);
                }
            }
            const double fraction = ink / (255.0 * size * size);
            if (fraction < 0.03 || fraction > 0.6) {
                fprintf(stderr, "icon %d at %d px: ink %.3f\n", icon, size, fraction);
                abort();
            }
            /* Strokes are solid in their middle from 20 pixels up. */
            assert(size < 20 || full > 0);
        }
        assert(bar_icon_rasterize((enum bar_icon)icon, 20, sheets[icon], 20));
    }
    for (int a = BAR_ICON_NONE + 1; a < BAR_ICON_COUNT; ++a) {
        uint8_t again[20 * 20];
        assert(bar_icon_rasterize((enum bar_icon)a, 20, again, 20));
        assert(memcmp(again, sheets[a], sizeof(again)) == 0);
        for (int b = a + 1; b < BAR_ICON_COUNT; ++b) {
            int differing = 0;
            for (size_t index = 0; index < sizeof(again); ++index) {
                differing += abs(sheets[a][index] - sheets[b][index]) > 64;
            }
            if (differing < 8) {
                fprintf(stderr, "icons %d and %d look alike\n", a, b);
                abort();
            }
        }
    }
}

static void test_bad_arguments(void) {
    uint8_t coverage[MAX * MAX];
    memset(coverage, 0x77, sizeof(coverage));
    assert(!bar_icon_rasterize(BAR_ICON_NONE, 20, coverage, MAX));
    assert(!bar_icon_rasterize(BAR_ICON_COUNT, 20, coverage, MAX));
    assert(!bar_icon_rasterize((enum bar_icon)-1, 20, coverage, MAX));
    assert(!bar_icon_rasterize(BAR_ICON_HOME, 3, coverage, MAX));
    assert(!bar_icon_rasterize(BAR_ICON_HOME, 513, coverage, MAX));
    assert(!bar_icon_rasterize(BAR_ICON_HOME, 20, coverage, 19));
    assert(!bar_icon_rasterize(BAR_ICON_HOME, 20, NULL, 20));
    for (size_t index = 0; index < sizeof(coverage); ++index) {
        assert(coverage[index] == 0x77);
    }
}

static void test_shapes(void) {
    uint8_t coverage[48 * 48];
    /* The ghost's eyes are cut out of its filled head. At 48 px one grid
     * unit is two pixels: the left eye is at (9.3, 10), the head solid at
     * (12, 14). */
    assert(bar_icon_rasterize(BAR_ICON_GHOST, 48, coverage, 48));
    assert(at(coverage, 48, 18, 20) == 0);
    assert(at(coverage, 48, 24, 28) == 255);
    assert(at(coverage, 48, 1, 1) == 0);

    /* House, cross of arrows, and grid are mirror images of themselves. */
    static const enum bar_icon symmetric[] = { BAR_ICON_HOME, BAR_ICON_MOVE, BAR_ICON_OVERVIEW, BAR_ICON_PLAY };
    for (size_t index = 0; index < sizeof(symmetric) / sizeof(symmetric[0]); ++index) {
        assert(bar_icon_rasterize(symmetric[index], 48, coverage, 48));
        for (int y = 0; y < 48; ++y) {
            for (int x = 0; x < 24; ++x) {
                const int left = at(coverage, 48, x, y), right = at(coverage, 48, 47 - x, y);
                if (symmetric[index] != BAR_ICON_PLAY) {
                    assert(abs(left - right) <= 2);
                }
                /* The play triangle is symmetric top to bottom. */
                const int top = at(coverage, 48, y, x), bottom = at(coverage, 48, y, 47 - x);
                if (symmetric[index] != BAR_ICON_HOME) {
                    assert(abs(top - bottom) <= 2);
                }
            }
        }
    }

    /* The offline slash has a clear gap on both sides where it crosses
     * the outer arc, so it reads as a cut, not a thicker arc. */
    uint8_t wifi[48 * 48], offline[48 * 48];
    assert(bar_icon_rasterize(BAR_ICON_WIFI, 48, wifi, 48));
    assert(bar_icon_rasterize(BAR_ICON_OFFLINE, 48, offline, 48));
    int cut = 0;
    for (size_t index = 0; index < sizeof(wifi); ++index) {
        cut += wifi[index] == 255 && offline[index] == 0;
    }
    assert(cut > 10);
}

int main(void) {
    test_every_icon();
    test_bad_arguments();
    test_shapes();
    return 0;
}
