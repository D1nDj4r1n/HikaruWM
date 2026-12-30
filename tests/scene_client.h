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

/* A menu on a window or on another menu, at this place in it. One with a grab
 * has the keyboard and the pointer until it closes. */
struct window *window_popup(struct window *parent, int x, int y, int width, int height, uint32_t color, bool grab);
/* One that takes the grab and is never shown. */
struct window *window_hidden_popup(struct window *parent);
/* The compositor told the menu to close. */
bool window_dismissed(const struct window *window);

/* Whether one of its surfaces has the keyboard, or the pointer, and how often
 * a key was pressed or released there. */
bool client_has_keyboard(const struct client *client);
bool client_has_pointer(const struct client *client);
int client_key_events(const struct client *client);
/* Fingers that came, moved, or left on its surfaces, and how often the
 * compositor took them away. */
int client_touch_events(const struct client *client);
int client_touch_cancels(const struct client *client);
/* Changes with every button that is pressed on a window of the client. */
uint32_t client_button_serial(const struct client *client);
/* While a button is held on one of the client's windows: a drag with a
 * picture of this size and color. One without data stays in the client. */
void client_drag(struct client *client, struct window *from, bool data, int width, int height, uint32_t color);
/* The client forgets a drag that ended without telling it. */
void client_end_drag(struct client *client);

/* As a locker does: asks for the lock, covers the output, unlocks. */
void client_lock(struct client *client);
void client_cover(struct client *client, uint32_t color);
void client_unlock(struct client *client);

/* The whole output. Free it with picture_free. */
struct picture client_capture(struct client *client);
uint32_t picture_at(const struct picture *picture, int x, int y);
void picture_free(struct picture *picture);

#endif
