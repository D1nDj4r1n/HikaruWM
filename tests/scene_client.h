/* A Wayland client that lives in the process of the compositor it talks to
 * (scene_session.h), so that one test sees both sides. Nothing here blocks:
 * whoever waits lets the compositor run in between. */
#ifndef HIKARU_SCENE_CLIENT_H
#define HIKARU_SCENE_CLIENT_H

#include <stdbool.h>
#include <stdint.h>

struct client;
struct window;

/* Rows of 0xRRGGBB. */
struct picture {
    int width;
    int height;
    uint32_t *pixels;
};

/* pump gives the compositor one turn. NULL when nobody listens there. */
struct client *client_connect(const char *socket, void (*pump)(void *data), void *data);
void client_disconnect(struct client *client);
/* Until the compositor has answered everything so far. False once it has
 * ended the connection. */
bool client_sync(struct client *client);
/* How many globals the compositor offers, and the interface of each. */
int client_global_count(const struct client *client);
const char *client_global(const struct client *client, int index);
bool client_sees(const struct client *client, const char *interface);

/* A toplevel window that fills whatever size it is given with its color. */
struct window *window_open(struct client *client, const char *app_id, uint32_t color);
void window_close(struct window *window);
/* From now on this size, whatever the compositor says. 0: the given one. */
void window_draw(struct window *window, int width, int height);

/* Changes with every button that is pressed on a window of the client. */
uint32_t client_button_serial(const struct client *client);
/* While a button is held on one of the client's windows: a drag with a
 * picture of this size and color. */
void client_drag(struct client *client, struct window *from, int width, int height, uint32_t color);

/* The whole output. Free it with picture_free. */
struct picture client_capture(struct client *client);
uint32_t picture_at(const struct picture *picture, int x, int y);
void picture_free(struct picture *picture);

#endif
