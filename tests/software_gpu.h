/* A GPU where there is none. wlroots draws with OpenGL as on a real card
 * (GLES2), Mesa does that with the processor, and plain memory takes the place
 * of the buffers of a GPU. Without this, tests see only the renderer that
 * wlroots uses when there is no card, and that is never lost.
 *
 * Linked into a test, or loaded into hikaru itself with LD_PRELOAD and the
 * environment that software_gpu_use sets. */
#ifndef HIKARU_SOFTWARE_GPU_H
#define HIKARU_SOFTWARE_GPU_H

#include <stdbool.h>

/* For what wlroots creates in this process from here on. */
void software_gpu_use(void);
bool software_gpu_used(void);
struct wlr_allocator;
struct wlr_renderer;
/* Whether Mesa takes memory for a buffer. */
bool software_gpu_draws(struct wlr_renderer *renderer, struct wlr_allocator *allocator);
/* The driver resets the GPU, as it does with one that hangs: everything that
 * OpenGL has made is lost. wlroots hears of it with the next frame. */
void software_gpu_reset(void);
/* From now on it does that again and again, or no more. */
void software_gpu_break(void);
void software_gpu_repair(void);

#endif
