/* The driver resets the GPU under a running session. The renderer is lost with
 * the picture of every window, and used to take the session with it. Now all
 * of it has to be there again, also what no program would draw by itself: a
 * wallpaper, a panel, a window nobody types in. */
#include <assert.h>
#include "hikaru_evdev.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <wlr/backend/headless.h>
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_seat.h>

#include "hikaru_ipc.h"
#include "scene_client.h"
#include "scene_session.h"
#include "software_gpu.h"

#define GREEN 0x20cc20u
#define RED 0xcc2020u
#define YELLOW 0xcccc20u
#define BLUE 0x2020ccu
#define GREY 0x808080u
#define PAPER 0xf1eee8u

/* Workspaces. */
#define HERE 0
#define ELSEWHERE 1

/* Every frame of the output while the session is locked: the last one, and
 * whether something of a program was in any. */
struct watch {
    struct wl_listener commit;
    bool locked;
    bool leaked;
    struct picture last;
};

static int64_t milliseconds(void) {
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static void look_at_frame(struct wl_listener *listener, void *data) {
    struct watch *watch = wl_container_of(listener, watch, commit);
    const struct wlr_output_event_commit *event = data;
    struct wlr_buffer *shown = event->state->buffer;
    void *pixels;
    uint32_t format;
    size_t stride;
    if (!watch->locked || (event->state->committed & WLR_OUTPUT_STATE_BUFFER) == 0) {
        return;
    }
    assert(wlr_buffer_begin_data_ptr_access(shown, WLR_BUFFER_DATA_PTR_ACCESS_READ, &pixels, &format, &stride));
    picture_free(&watch->last);
    watch->last = (struct picture){ .width = shown->width, .height = shown->height,
        .pixels = calloc((size_t)shown->width * (size_t)shown->height, 4) };
    assert(watch->last.pixels != NULL);
    for (int y = 0; y < shown->height; ++y) {
        const uint32_t *row = (const uint32_t *)((const char *)pixels + (size_t)y * stride);
        for (int x = 0; x < shown->width; ++x) {
            const uint32_t color = row[x] & 0xffffffu;
            watch->last.pixels[y * shown->width + x] = color;
            watch->leaked = watch->leaked || color == GREEN;
        }
    }
    wlr_buffer_end_data_ptr_access(shown);
}

static bool same(const struct picture *one, const struct picture *other) {
    return one->width == other->width && one->height == other->height &&
        memcmp(one->pixels, other->pixels, (size_t)one->width * (size_t)one->height * 4) == 0;
}

static struct hikaru_output_binding *first_output(struct session *session) {
    return hikaru_output_binding_from_id(&session->outputs, session->core.outputs[0].id);
}

static void draw(struct session *session) {
    first_output(session)->output->needs_frame = true;
    wlr_output_schedule_frame(first_output(session)->output);
}

/* The next frame finds the GPU reset. Everything is as before after it, and
 * then nothing is drawn any more: a window without its picture makes wlroots
 * draw all the time. */
static void reset(struct session *session, struct client *observer) {
    const unsigned int before = session->outputs.renderer_changes;
    const int64_t start = milliseconds();
    software_gpu_reset();
    draw(session);
    while (session->outputs.renderer_changes == before) {
        assert(milliseconds() - start < 5000);
        session_pump(session);
    }
    /* Everybody was asked to draw again, and nobody has yet. What happens in
     * between, as here a new title or a panel, does not take that back. */
    const struct hikaru_change_set title = { .flags = HIKARU_CHANGE_VIEWS };
    hikaru_shell_reconcile(&session->shell, &title);
    hikaru_shell_layers_arrange(&session->shell);
    assert(session->outputs.renderer_changes == before + 1 && !session->renderer.failed);
    assert(client_sync(observer) && client_sync(observer));
    for (int turn = 0; turn < 40; ++turn) clients_turn();
    const uint64_t frames = first_output(session)->submitted_frames;
    for (int turn = 0; turn < 60; ++turn) clients_turn();
    assert(first_output(session)->submitted_frames == frames);
}

static void expect(struct client *observer, const struct picture *before) {
    struct picture after = client_capture(observer);
    if (!same(before, &after)) {
        for (int index = 0; index < before->width * before->height; ++index) {
            if (before->pixels[index] != after.pixels[index]) {
                fprintf(stderr, "at %d,%d: %06x before, %06x after\n", index % before->width,
                    index / before->width, before->pixels[index], after.pixels[index]);
                break;
            }
        }
        abort();
    }
    picture_free(&after);
}

static void expect_size(const struct window *window, int width, int height) {
    int given_width, given_height;
    window_given_size(window, &given_width, &given_height);
    assert(given_width == width && given_height == height);
}

/* The size of the program's cursor, which no theme has. */
#define OWN_CURSOR 43

static uint32_t cursor_width(struct session *session) {
    const struct wlr_output_cursor *cursor;
    wl_list_for_each(cursor, &first_output(session)->output->cursors, link) {
        if (cursor->visible) {
            return cursor->width;
        }
    }
    return 0;
}

struct people {
    struct client *desktop;
    struct client *wallpaper;
    struct client *program;
    struct client *locker;
};

/* What hikaructl renderer says about it. */
static bool reported(struct session *session, const char *drawing, unsigned int resets) {
    char reply[256], expected[64];
    assert(hikaru_ipc_handle_command(&session->core, &session->outputs, &session->shell, "renderer",
        reply, sizeof(reply)) > 0);
    snprintf(expected, sizeof(expected), " drawing=%s gpu_resets=%u\nOK\n", drawing, resets);
    return strstr(reply, expected) != NULL;
}

static void test_windows(struct session *session, const struct people *people) {
    int width, height;
    struct window *wallpaper = window_panel(people->wallpaper, PANEL_WALLPAPER, 0, BLUE);
    struct window *bar = window_panel(people->desktop, PANEL_BAR, 30, GREY);
    session_act(session, HIKARU_ACTION_WORKSPACE, ELSEWHERE);
    struct window *hidden = window_open(people->program, "hidden", YELLOW);
    struct picture elsewhere = client_capture(people->desktop);
    session_act(session, HIKARU_ACTION_WORKSPACE, HERE);
    struct window *left = window_open(people->program, "left", GREEN);
    struct window *right = window_open(people->program, "right", RED);
    assert(client_sync(people->desktop) && client_sync(people->program));
    window_given_size(right, &width, &height);
    struct picture here = client_capture(people->desktop);
    assert(picture_at(&here, 320, 10) == GREY && picture_at(&here, 100, 200) == GREEN);

    assert(reported(session, "gpu", 0));
    reset(session, people->desktop);
    assert(reported(session, "gpu", 1));
    expect(people->desktop, &here);
    expect_size(right, width, height);
    expect_size(bar, 640, 30);
    expect_size(wallpaper, 640, 384);
    /* A window nobody saw then is there too. */
    session_act(session, HIKARU_ACTION_WORKSPACE, ELSEWHERE);
    assert(client_sync(people->program));
    expect(people->desktop, &elsewhere);
    session_act(session, HIKARU_ACTION_WORKSPACE, HERE);

    /* And again: the first time is not the only one. */
    reset(session, people->desktop);
    expect(people->desktop, &here);

    /* A window that has chosen its own size keeps it, and its place. */
    session_act(session, HIKARU_ACTION_TOGGLE_FLOAT, 0);
    assert(client_sync(people->program) && client_sync(people->program));
    window_given_size(right, &width, &height);
    struct picture floating = client_capture(people->desktop);
    assert(!same(&here, &floating));
    reset(session, people->desktop);
    expect(people->desktop, &floating);
    expect_size(right, width, height);
    session_act(session, HIKARU_ACTION_TOGGLE_FLOAT, 0);
    assert(client_sync(people->program) && client_sync(people->program));
    expect(people->desktop, &here);

    /* Every monitor shows its own part again: this one the workspace of the
     * hidden window, where the one in focus moves. */
    struct wlr_output *second = wlr_headless_add_output(session->backend, 320, 192);
    assert(second != NULL);
    session_act(session, HIKARU_ACTION_MOVE_OUTPUT, -1);
    for (int turn = 0; turn < 20; ++turn) clients_turn();
    struct picture there = client_capture_output(people->desktop, 1);
    assert(picture_at(&there, 10, 100) == YELLOW && picture_at(&there, 310, 100) == GREEN);
    reset(session, people->desktop);
    struct picture again = client_capture_output(people->desktop, 1);
    assert(same(&there, &again));
    picture_free(&again);
    picture_free(&there);
    wlr_output_destroy(second);
    for (int turn = 0; turn < 20; ++turn) clients_turn();

    picture_free(&floating);
    picture_free(&here);
    picture_free(&elsewhere);
    window_close(hidden);
    window_close(left);
    window_close(right);
    window_close(bar);
    window_close(wallpaper);
}

/* Nobody sees what is in a menu that lost its picture, so it closes, and does
 * not keep the keyboard. The cursor is the one that the program wants. */
static void test_menu_and_cursor(struct session *session, const struct people *people) {
    struct window *window = window_open(people->program, "program", GREEN);
    session_point(session, 300, 200);
    assert(client_sync(people->program) && client_has_pointer(people->program));
    client_cursor(people->program, OWN_CURSOR, OWN_CURSOR, 5, 5);
    assert(cursor_width(session) == OWN_CURSOR);
    reset(session, people->program);
    assert(client_has_pointer(people->program) && cursor_width(session) == OWN_CURSOR);

    session_press(session, true);
    session_press(session, false);
    assert(client_sync(people->program));
    struct window *menu = window_popup(window, 50, 50, 100, 80, BLUE, true);
    assert(wlr_seat_keyboard_has_grab(session->seat));
    reset(session, people->program);
    assert(window_dismissed(menu) && !wlr_seat_keyboard_has_grab(session->seat));
    assert(client_has_keyboard(people->program));
    window_close(menu);

    /* While a button is held the window keeps the pointer, and any cursor is
     * better than none. */
    session_press(session, true);
    const int visits = client_pointer_visits(people->program);
    reset(session, people->program);
    assert(client_has_pointer(people->program) && client_pointer_visits(people->program) == visits);
    assert(cursor_width(session) != 0);
    session_press(session, false);
    window_close(window);
}

static void draw_locked(struct session *session) {
    draw(session);
    for (int turn = 0; turn < 60; ++turn) clients_turn();
}

/* The lock screen comes back, and not a pixel of a window before it. */
static void test_lock(struct session *session, const struct people *people, struct watch *watch) {
    struct window *window = window_open(people->program, "program", GREEN);
    struct picture before = client_capture(people->desktop);
    client_lock(people->locker);
    client_cover(people->locker, PAPER);
    assert(session->core.lock == HIKARU_LOCK_LOCKED);
    watch->locked = true;
    draw_locked(session);
    assert(picture_at(&watch->last, 100, 100) == PAPER);
    struct picture cover = watch->last;
    watch->last = (struct picture){0};
    const unsigned int changes = session->outputs.renderer_changes;
    software_gpu_reset();
    draw_locked(session);
    assert(session->outputs.renderer_changes == changes + 1 && session->core.lock == HIKARU_LOCK_LOCKED);
    assert(same(&watch->last, &cover) && !watch->leaked);
    picture_free(&cover);
    const int typed = client_key_events(people->locker);
    session_type(session, KEY_S);
    assert(client_sync(people->locker) && client_key_events(people->locker) == typed + 2);
    watch->locked = false;
    client_unlock(people->locker);
    assert(session->core.lock == HIKARU_LOCK_NORMAL);
    assert(client_sync(people->program) && client_sync(people->program));
    expect(people->desktop, &before);
    picture_free(&before);
    window_close(window);
}

/* Nothing is drawn while the screen is off, so only turning it on again shows
 * that the GPU was reset. The screen comes on all the same. */
static void test_dark(struct session *session, const struct people *people) {
    const int output = session->core.outputs[0].id;
    const unsigned int changes = session->outputs.renderer_changes;
    struct window *window = window_open(people->program, "program", GREEN);
    struct picture before = client_capture(people->desktop);
    assert(hikaru_output_set_power(&session->outputs, output, false));
    software_gpu_reset();
    assert(hikaru_output_set_power(&session->outputs, output, true));
    assert(session->outputs.renderer_changes == changes + 1);
    assert(client_sync(people->program) && client_sync(people->program));
    expect(people->desktop, &before);
    picture_free(&before);
    window_close(window);
}

/* The same with a GPU that does not come back. */
static void test_dark_for_good(void) {
    static struct session session;
    session_start(&session, "border 2\ncapture any\n", 640, 384);
    struct client *program = client_connect(session.socket, session_pump, &session);
    struct window *window = window_open(program, "program", GREEN);
    struct picture before = client_capture(program);
    assert(reported(&session, "gpu", 0));
    assert(hikaru_output_set_power(&session.outputs, session.core.outputs[0].id, false));
    software_gpu_break();
    assert(hikaru_output_set_power(&session.outputs, session.core.outputs[0].id, true));
    assert(reported(&session, "software", 2));
    assert(client_sync(program) && client_sync(program));
    expect(program, &before);
    picture_free(&before);
    window_close(window);
    client_disconnect(program);
    session_finish(&session);
    software_gpu_repair();
}

/* A GPU that is lost again and again: the processor draws from then on. */
static void test_gone_for_good(struct session *session, const struct people *people) {
    struct window *window = window_open(people->program, "program", GREEN);
    struct picture before = client_capture(people->desktop);
    const unsigned int changes = session->outputs.renderer_changes;
    const int64_t start = milliseconds();
    software_gpu_break();
    draw(session);
    while (session->outputs.renderer_changes < changes + 2 || session->outputs.renderer_frames == 0) {
        assert(milliseconds() - start < 5000);
        clients_turn();
    }
    assert(client_sync(people->program) && client_sync(people->program));
    assert(session->outputs.renderer_changes == changes + 2);
    assert(wlr_renderer_is_pixman(session->renderer.renderer) &&
        session->outputs.renderer == session->renderer.renderer);
    assert(reported(session, "software", changes + 2));
    expect(people->desktop, &before);
    /* It is a session as any other: windows open, monitors come and go. */
    struct window *second = window_open(people->program, "second", RED);
    assert(client_sync(people->program));
    struct picture both = client_capture(people->desktop);
    assert(picture_at(&both, 100, 200) == GREEN && picture_at(&both, 500, 200) == RED);
    picture_free(&both);
    struct wlr_output *monitor = wlr_headless_add_output(session->backend, 320, 192);
    assert(monitor != NULL && monitor->renderer == session->renderer.renderer);
    for (int turn = 0; turn < 20; ++turn) clients_turn();
    wlr_output_destroy(monitor);
    for (int turn = 0; turn < 20; ++turn) clients_turn();
    assert(session->outputs.renderer_changes == changes + 2 && !session->outputs.failed);
    picture_free(&before);
    window_close(second);
    window_close(window);
}

int main(void) {
    static struct session session;
    alarm(50);
    assert(setenv("HIKARU_TEST_GPU", "1", 1) == 0);
    test_dark_for_good();
    session_start(&session, "border 2\ngap-inner 0\ngap-outer 0\nanimation-ms 0\ncapture any\n"
        "workspace here\nworkspace elsewhere\n", 640, 384);
    const struct people people = {
        .desktop = client_connect(session.socket, session_pump, &session),
        .wallpaper = client_connect(session.socket, session_pump, &session),
        .program = client_connect(session.socket, session_pump, &session),
        .locker = client_connect(session.socket, session_pump, &session)
    };
    assert(people.desktop != NULL && people.wallpaper != NULL && people.program != NULL && people.locker != NULL);
    client_draw_sparingly(people.desktop);
    client_draw_sparingly(people.wallpaper);
    client_draw_sparingly(people.program);
    client_draw_sparingly(people.locker);
    struct watch watch = { .commit.notify = look_at_frame };
    wl_signal_add(&first_output(&session)->output->events.commit, &watch.commit);
    test_windows(&session, &people);
    test_menu_and_cursor(&session, &people);
    test_lock(&session, &people, &watch);
    test_dark(&session, &people);
    test_gone_for_good(&session, &people);
    wl_list_remove(&watch.commit.link);
    picture_free(&watch.last);
    client_disconnect(people.desktop);
    client_disconnect(people.wallpaper);
    client_disconnect(people.program);
    client_disconnect(people.locker);
    session_finish(&session);
    puts("The session and all its windows outlived the GPU.");
    return 0;
}
