#ifndef HIKARU_RENDERER_H
#define HIKARU_RENDERER_H

#include <stdbool.h>
#include <wayland-server-core.h>

struct hikaru_input_adapter;
struct hikaru_shell_adapter;
struct wlr_allocator;
struct wlr_backend;
struct wlr_renderer;

/* What draws the screen, and what makes the buffers that it draws into. Both
 * work on the GPU, and that can be lost at any moment: the driver resets a GPU
 * that hangs, whichever program made it hang. Then everything in the renderer
 * is gone, the picture of every window too. The session goes on with a new
 * renderer, or without the GPU when that does not come back. */
struct hikaru_renderer {
    struct wl_display *display;
    struct wlr_backend *backend;
    struct wlr_renderer *renderer;
    struct wlr_allocator *allocator;
    struct hikaru_shell_adapter *shell;
    struct hikaru_input_adapter *input;
    struct wl_listener lost;
    bool is_lost;
    /* From the loss until all windows were asked to draw themselves again. */
    struct wl_event_source *recovery;
    /* Nothing can draw any more, and the session ends. */
    bool failed;
};

bool hikaru_renderer_init(struct hikaru_renderer *adapter, struct wl_display *display,
    struct wlr_backend *backend);
/* Who draws with it, once they are there and before the backend starts. */
void hikaru_renderer_follow(struct hikaru_renderer *adapter, struct hikaru_shell_adapter *shell,
    struct hikaru_input_adapter *input);
/* Last, after the outputs and the backend. */
void hikaru_renderer_finish(struct hikaru_renderer *adapter);

#endif
