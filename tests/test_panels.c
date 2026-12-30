/* Windows next to panels (layer-shell). A panel is above windows and keeps
 * its place from them; a fullscreen window is above panels, a notification
 * above everything, and a menu that has the keyboard is never hidden. */
#include <assert.h>
#include <stdio.h>
#include <unistd.h>

#include "scene_client.h"
#include "scene_session.h"

#define GREEN 0x20cc20u
#define GREY 0x808080u
#define YELLOW 0xcccc20u
#define BLUE 0x2020ccu
#define PAPER 0xf1eee8u

static uint32_t pixel(struct client *client, int x, int y) {
    struct picture picture = client_capture(client);
    const uint32_t color = picture_at(&picture, x, y);
    picture_free(&picture);
    return color;
}

/* A panel 48 pixels high, and the window right below it. */
static void expect_below_the_panel(struct client *client) {
    assert(pixel(client, 400, 0) == GREY && pixel(client, 400, 47) == GREY);
    assert(pixel(client, 400, 48) == PAPER && pixel(client, 400, 50) == GREEN && pixel(client, 400, 597) == GREEN);
}

int main(void) {
    static struct session session;
    alarm(25);
    session_start(&session, "border 2\ngap-inner 0\ngap-outer 0\nanimation-ms 0\nfocus-follows-mouse off\n", 800, 600);
    struct client *desktop = client_connect(session.socket, session_pump, &session);
    struct client *client = client_connect(session.socket, session_pump, &session);
    assert(desktop != NULL && client != NULL);
    struct window *panel = window_panel(desktop, PANEL_BAR, 48, GREY);
    struct window *window = window_open(client, "window", GREEN);
    expect_below_the_panel(client);
    window_maximize(window, true);
    expect_below_the_panel(client);
    window_maximize(window, false);

    window_fullscreen(window, true);
    assert(pixel(client, 400, 0) == PAPER && pixel(client, 400, 2) == GREEN && pixel(client, 400, 40) == GREEN);
    /* Also over a panel that comes later, and whatever changes meanwhile. */
    window_close(panel);
    panel = window_panel(desktop, PANEL_BAR, 48, GREY);
    assert(pixel(client, 400, 40) == GREEN);
    struct window *notification = window_panel(desktop, PANEL_NOTIFICATION, 30, YELLOW);
    assert(pixel(client, 400, 10) == YELLOW && pixel(client, 400, 40) == GREEN);
    window_close(notification);
    assert(pixel(client, 400, 10) == GREEN);

    /* A menu opened by a key: whoever types has to see it. */
    struct window *menu = window_panel(desktop, PANEL_MENU, 20, BLUE);
    assert(client_has_keyboard(desktop) && client_sync(client) && !client_has_keyboard(client));
    assert(pixel(client, 400, 10) == BLUE);
    window_close(menu);
    assert(client_sync(client) && client_has_keyboard(client) && pixel(client, 400, 10) == GREEN);

    window_fullscreen(window, false);
    expect_below_the_panel(client);
    client_disconnect(client);
    client_disconnect(desktop);
    session_finish(&session);
    puts("Panels, windows, and fullscreen kept their places.");
    return 0;
}
