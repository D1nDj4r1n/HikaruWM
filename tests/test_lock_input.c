/* While the session is locked, the keyboard and the pointer are the locker's
 * alone. An open menu has grabbed both (xdg_popup.grab), and wlroots goes on
 * asking the grab before it moves the focus: the password typed to unlock
 * used to go to the program with the menu. */
#include <assert.h>
#include "hikaru_evdev.h"
#include <stdio.h>
#include <unistd.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_seat.h>

#include "scene_client.h"
#include "scene_session.h"

#define GREEN 0x20cc20u
#define BLUE 0x2020ccu
#define BLACK 0x000000u

struct people {
    struct client *program;
    struct client *locker;
};

/* What is typed reaches the locker, or nobody, and never the program. */
static void type_password(struct session *session, const struct people *people, bool locker_ready) {
    const int program = client_key_events(people->program), locker = client_key_events(people->locker);
    session_type(session, KEY_S);
    session_type(session, KEY_E);
    assert(client_sync(people->program) && client_sync(people->locker));
    assert(client_key_events(people->program) == program);
    assert(client_key_events(people->locker) == locker + (locker_ready ? 4 : 0));
    assert(!client_has_keyboard(people->program) && client_has_keyboard(people->locker) == locker_ready);
    session_point(session, session->core.input.pointer_x + 1, 200);
    assert(client_sync(people->program) && client_sync(people->locker));
    assert(!client_has_pointer(people->program) && client_has_pointer(people->locker) == locker_ready);
}

static void unlock(struct session *session, const struct people *people) {
    client_unlock(people->locker);
    assert(session->core.lock == HIKARU_LOCK_NORMAL);
    assert(client_sync(people->program) && client_has_keyboard(people->program));
    const int before = client_key_events(people->program);
    session_type(session, KEY_S);
    assert(client_sync(people->program) && client_key_events(people->program) == before + 2);
}

static void test_open_menu(struct session *session, const struct people *people, struct window *window) {
    struct window *menu = window_popup(window, 50, 50, 100, 80, BLUE, true);
    assert(wlr_seat_keyboard_has_grab(session->seat) && client_has_keyboard(people->program));
    client_lock(people->locker);
    type_password(session, people, false);
    client_cover(people->locker, BLACK);
    type_password(session, people, true);
    assert(window_dismissed(menu));
    window_close(menu);
    unlock(session, people);
}

/* A program notices that it lost the keyboard, and answers with a menu. */
static void test_menu_while_locked(struct session *session, const struct people *people, struct window *window) {
    client_lock(people->locker);
    struct window *early = window_popup(window, 50, 50, 100, 80, BLUE, true);
    type_password(session, people, false);
    client_cover(people->locker, BLACK);
    type_password(session, people, true);
    struct window *late = window_popup(window, 60, 60, 100, 80, BLUE, true);
    type_password(session, people, true);
    window_close(late);
    struct window *hidden = window_hidden_popup(window);
    assert(!wlr_seat_keyboard_has_grab(session->seat) && !wlr_seat_pointer_has_grab(session->seat));
    assert(window_dismissed(hidden));
    type_password(session, people, true);
    window_close(hidden);
    window_close(early);
    unlock(session, people);
}

static void test_drag(struct session *session, const struct people *people, struct window *window, bool data) {
    session_point(session, 300, 200);
    session_press(session, true);
    assert(client_sync(people->program));
    client_drag(people->program, window, data, 20, 10, BLUE);
    assert(session->seat->drag != NULL);
    client_lock(people->locker);
    client_cover(people->locker, BLACK);
    assert(session->seat->drag == NULL && session->shell.drag_icon == NULL);
    type_password(session, people, true);
    session_press(session, false);
    unlock(session, people);
    client_end_drag(people->program);
}

/* A finger that stays on the screen is not the program's any more. */
static void test_finger(struct session *session, const struct people *people) {
    session_touch(session, 300, 200);
    assert(client_sync(people->program) && client_touch_events(people->program) == 1);
    client_lock(people->locker);
    client_cover(people->locker, BLACK);
    assert(client_sync(people->program) && client_touch_cancels(people->program) == 1);
    session_touch(session, 310, 210);
    session_touch(session, -1, -1);
    assert(client_sync(people->program) && client_touch_events(people->program) == 1);
    /* The next one is the locker's, and stays so. */
    session_touch(session, 300, 200);
    hikaru_lock_reconcile(&session->lock);
    session_touch(session, 310, 210);
    session_touch(session, -1, -1);
    assert(client_sync(people->locker) && client_touch_events(people->locker) == 3 &&
        client_touch_cancels(people->locker) == 0);
    unlock(session, people);
    assert(client_touch_events(people->program) == 1);
}

int main(void) {
    static struct session session;
    alarm(25);
    session_start(&session, "border 2\ngap-inner 0\ngap-outer 0\nanimation-ms 0\n", 800, 600);
    struct people people = {
        .program = client_connect(session.socket, session_pump, &session),
        .locker = client_connect(session.socket, session_pump, &session)
    };
    assert(people.program != NULL && people.locker != NULL);
    struct window *window = window_open(people.program, "program", GREEN);
    session_point(&session, 300, 200);
    test_open_menu(&session, &people, window);
    test_menu_while_locked(&session, &people, window);
    test_drag(&session, &people, window, true);
    test_drag(&session, &people, window, false);
    test_finger(&session, &people);
    client_disconnect(people.program);
    client_disconnect(people.locker);
    session_finish(&session);
    puts("Only the locker had the input of the locked session.");
    return 0;
}
