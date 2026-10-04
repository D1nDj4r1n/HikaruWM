/* An X11 client whose only window is override-redirect, as a menu or a
 * tooltip is. It maps the window, moves it once, and waits to be killed. */
#include <stdio.h>
#include <unistd.h>
#include <xcb/xcb.h>

int main(void) {
    xcb_connection_t *connection = xcb_connect(NULL, NULL);
    if (xcb_connection_has_error(connection)) {
        fprintf(stderr, "test_x11_override_client: cannot connect to DISPLAY\n");
        return 1;
    }
    xcb_screen_t *screen = xcb_setup_roots_iterator(xcb_get_setup(connection)).data;
    const xcb_window_t window = xcb_generate_id(connection);
    const uint32_t values[] = { screen->white_pixel, 1 };
    xcb_create_window(connection, XCB_COPY_FROM_PARENT, window, screen->root, 50, 50, 120, 80, 0,
        XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual,
        XCB_CW_BACK_PIXEL | XCB_CW_OVERRIDE_REDIRECT, values);
    xcb_map_window(connection, window);
    xcb_flush(connection);
    sleep(1);
    /* A menu places itself; the compositor follows without a request. */
    const uint32_t position[] = { 70, 90 };
    xcb_configure_window(connection, window, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, position);
    xcb_flush(connection);
    for (;;) {
        pause();
    }
}
