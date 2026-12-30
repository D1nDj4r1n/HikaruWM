/* An open menu holds the keyboard and the pointer for its program
 * (xdg_popup.grab), as long as that program has the focus. Hikaru's own keys
 * work all the same, and no program takes the input by opening a menu in the
 * background. wlroots leaves all of this to the compositor: it does not even
 * look at the serial that comes with the request. */
#include <assert.h>
#include "hikaru_evdev.h"
#include <stdio.h>
#include <unistd.h>
#include <wlr/types/wlr_seat.h>

#include "scene_client.h"
#include "scene_session.h"

#define GREEN 0x20cc20u
#define BLUE 0x2020ccu
#define GREY 0x808080u

#define CONFIG "border 2\ngap-inner 0\ngap-outer 0\nanimation-ms 0\n" \
    "exec note true\nbind Super+p exec note\nbind Super+l lock\n"

static bool gets_keys(struct session *session, struct client *client) {
    assert(client_sync(client));
    const int before = client_key_events(client);
    session_type(session, KEY_A);
    assert(client_sync(client));
    return client_key_events(client) == before + 2;
}

static bool held(const struct session *session) {
    return wlr_seat_keyboard_has_grab(session->seat) || wlr_seat_pointer_has_grab(session->seat);
}

static void focus(struct session *session, struct client *client, double x) {
    session_point(session, x, 300);
    session_press(session, true);
    session_press(session, false);
    assert(client_sync(client) && client_has_keyboard(client) && client_has_pointer(client));
}

int main(void) {
    static struct session session;
    alarm(25);
    session_start(&session, CONFIG "focus-follows-mouse off\n", 800, 600);
    session.lock.locker = "cat";
    struct client *left = client_connect(session.socket, session_pump, &session);
    struct client *right = client_connect(session.socket, session_pump, &session);
    assert(left != NULL && right != NULL);
    struct window *first = window_open(left, "left", GREEN);
    window_open(right, "right", BLUE);
    focus(&session, left, 200);

    /* A key that moves the focus closes the menu of the program it leaves. */
    struct window *menu = window_popup(first, 20, 20, 100, 80, GREY, true);
    assert(held(&session) && gets_keys(&session, left) && !window_dismissed(menu));
    session_type_super(&session, KEY_TAB);
    assert(client_sync(left) && window_dismissed(menu) && !held(&session));
    assert(!gets_keys(&session, left) && gets_keys(&session, right));
    window_close(menu);

    /* One that is never shown does not turn Hikaru's keys off either. */
    focus(&session, left, 200);
    menu = window_hidden_popup(first);
    assert(held(&session));
    session_type_super(&session, KEY_TAB);
    assert(client_sync(left) && !held(&session) && gets_keys(&session, right));
    window_close(menu);

    /* A command leaves the menu open: its picture may be what is wanted. */
    focus(&session, left, 200);
    menu = window_popup(first, 20, 20, 100, 80, GREY, true);
    const size_t running = session.processes.count;
    session_type_super(&session, KEY_P);
    assert(session.processes.count == running + 1);
    assert(client_sync(left) && !window_dismissed(menu) && gets_keys(&session, left));
    /* So does whatever happens elsewhere without taking the focus. */
    struct window *later = window_open(right, "later", BLUE);
    window_close(later);
    assert(client_sync(right) && client_sync(left) && !window_dismissed(menu) && gets_keys(&session, left));
    window_close(menu);

    /* A program in the background gets nothing by opening one. */
    focus(&session, right, 600);
    menu = window_popup(first, 20, 20, 100, 80, GREY, true);
    assert(!held(&session) && window_dismissed(menu));
    assert(gets_keys(&session, right) && !gets_keys(&session, left));
    session_point(&session, 610, 300);
    assert(client_sync(right) && client_has_pointer(right));
    window_close(menu);

    /* With the keyboard it may, wherever the pointer is: a menu key. */
    focus(&session, left, 200);
    session_point(&session, 600, 300);
    assert(client_sync(left) && client_has_keyboard(left) && !client_has_pointer(left));
    menu = window_popup(first, 20, 20, 100, 80, GREY, true);
    assert(held(&session) && !window_dismissed(menu) && gets_keys(&session, left));
    window_close(menu);

    /* With the pointer it may, too: a panel has no keyboard focus. */
    focus(&session, right, 600);
    session_point(&session, 200, 300);
    assert(client_sync(left) && client_has_pointer(left) && !client_has_keyboard(left));
    menu = window_popup(first, 20, 20, 100, 80, GREY, true);
    assert(held(&session) && !window_dismissed(menu));
    window_close(menu);
    assert(client_sync(left) && !held(&session));

    /* The focus does not follow the pointer away from an open menu. */
    session_configure(&session, CONFIG "focus-follows-mouse on\n");
    session_point(&session, 600, 300);
    session_point(&session, 200, 300);
    assert(client_sync(left) && client_has_keyboard(left));
    menu = window_popup(first, 20, 20, 100, 80, GREY, true);
    session_point(&session, 600, 300);
    assert(client_sync(right) && client_sync(left));
    assert(!window_dismissed(menu) && !client_has_pointer(right) && gets_keys(&session, left));
    session_press(&session, true);
    session_press(&session, false);
    assert(client_sync(left) && client_sync(right) && window_dismissed(menu) && !held(&session));
    session_point(&session, 601, 300);
    assert(client_sync(right) && client_has_pointer(right) && gets_keys(&session, right));
    window_close(menu);
    session_configure(&session, CONFIG "focus-follows-mouse off\n");

    /* The key that locks works over a menu, too. */
    focus(&session, left, 200);
    menu = window_popup(first, 20, 20, 100, 80, GREY, true);
    session_type_super(&session, KEY_L);
    assert(session.core.lock != HIKARU_LOCK_NORMAL && !held(&session));
    assert(client_sync(left) && window_dismissed(menu) && !gets_keys(&session, left));

    client_disconnect(left);
    client_disconnect(right);
    session_finish(&session);
    puts("An open menu held the input for the program in focus, and for nobody else.");
    return 0;
}
