/* What the pointer meets on a scene that changes under it. */
#include <assert.h>
#include "hikaru_evdev.h"
#include <stdio.h>
#include <unistd.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>

#include "scene_client.h"
#include "scene_session.h"

#define GREEN 0x20cc20u
#define BLUE 0x2020ccu

static uint32_t pixel(struct client *client, int x, int y) {
    struct picture picture = client_capture(client);
    const uint32_t color = picture_at(&picture, x, y);
    picture_free(&picture);
    return color;
}

/* A window that grows under a still pointer takes the next click. It used to
 * be lost: only motion looked again at what is there. */
static void test_click_without_motion(struct session *session, struct client *client) {
    struct window *first = window_open(client, "first", GREEN);
    struct window *second = window_open(client, "second", BLUE);
    session_point(session, 600, 300);
    assert(client_sync(client) && pixel(client, 600, 300) == BLUE);
    window_close(second);
    assert(client_sync(client) && pixel(client, 600, 300) == GREEN);
    const uint32_t before = client_button_serial(client);
    session_press(session, true);
    assert(client_sync(client) && client_button_serial(client) != before);
    session_press(session, false);
    window_close(first);
    assert(client_sync(client));
}

/* A window holds the pointer while it has the keyboard, too. It used to keep
 * it after a key had moved the focus on, with no way to get the pointer back
 * but to make the window go away. */
static void test_held_pointer(struct session *session, struct client *client) {
    struct client *other = client_connect(session->socket, session_pump, session);
    assert(other != NULL);
    struct window *game = window_open(client, "game", GREEN);
    struct window *window = window_open(other, "window", BLUE);
    session_point(session, 200, 300);
    session_press(session, true);
    session_press(session, false);
    window_hold_pointer(game);
    assert(client_holds_pointer(client) && client_has_keyboard(client));
    session_point(session, 210, 300);
    assert(session->core.input.pointer_x == 200);

    session_type_super(session, KEY_TAB);
    assert(client_sync(client) && !client_holds_pointer(client) && client_sync(other) && client_has_keyboard(other));
    session_point(session, 210, 300);
    assert(session->core.input.pointer_x == 210 && client_sync(client) && !client_holds_pointer(client));
    session_point(session, 600, 300);
    session_point(session, 220, 300);
    assert(session->core.input.pointer_x == 220 && client_sync(client) && client_has_pointer(client));
    assert(!client_holds_pointer(client));
    session_press(session, true);
    session_press(session, false);
    assert(client_sync(client) && client_holds_pointer(client));
    window_close(game);
    window_close(window);
    client_disconnect(other);
    assert(client_sync(client));
}

/* The picture that a client gives a drag is drawn at the pointer, above
 * everything, and takes no input from what is below it. It used to stay in
 * the corner of the layout. */
static void test_drag_icon(struct session *session, struct client *client) {
    struct window *window = window_open(client, "drag", GREEN);
    session_point(session, 200, 150);
    session_press(session, true);
    assert(client_sync(client));
    client_drag(client, window, true, 20, 10, BLUE);
    assert(session->seat->drag != NULL && session->seat->drag->icon != NULL);
    assert(pixel(client, 205, 155) == BLUE && pixel(client, 5, 5) == GREEN);

    session_point(session, 400, 300);
    assert(pixel(client, 400, 300) == BLUE && pixel(client, 419, 309) == BLUE);
    assert(pixel(client, 399, 300) == GREEN && pixel(client, 420, 309) == GREEN && pixel(client, 205, 155) == GREEN);
    /* The drag is over the window, not over its own picture. */
    assert(session->seat->drag->focus != NULL &&
        session->seat->drag->focus != session->seat->drag->icon->surface);

    /* Something else changes meanwhile. */
    struct window *second = window_open(client, "later", GREEN);
    session_act(session, HIKARU_ACTION_FOCUS_NEXT, 0);
    assert(pixel(client, 405, 305) == BLUE);
    window_close(second);
    assert(client_sync(client));
    session_press(session, false);
    assert(client_sync(client) && session->seat->drag == NULL && session->shell.drag_icon == NULL);
    assert(pixel(client, 405, 305) == GREEN);

    /* Locking ends a drag, and its picture is part of what a lock hides. */
    session_press(session, true);
    assert(client_sync(client));
    client_drag(client, window, true, 20, 10, BLUE);
    assert(session->shell.drag_icon != NULL);
    assert(session->shell.drag_icon->node.parent == session->outputs.content);
    struct hikaru_change_set changes;
    assert(hikaru_state_set_lock(&session->core, HIKARU_LOCK_LOCKING, &changes));
    hikaru_shell_reconcile(&session->shell, &changes);
    assert(session->seat->drag == NULL && session->shell.drag_icon == NULL);
}

int main(void) {
    static struct session session;
    alarm(25);
    session_start(&session, "border 2\ngap-inner 0\ngap-outer 0\nanimation-ms 0\nfocus-follows-mouse off\n", 800, 600);
    struct client *client = client_connect(session.socket, session_pump, &session);
    assert(client != NULL);
    test_click_without_motion(&session, client);
    test_held_pointer(&session, client);
    test_drag_icon(&session, client);
    client_disconnect(client);
    session_finish(&session);
    puts("The pointer meets what is drawn under it.");
    return 0;
}
