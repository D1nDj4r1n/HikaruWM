/* A Wayland client that lives in the process of the compositor it talks to
 * (scene_session.h), so that one test sees both sides. Nothing here blocks:
 * whoever waits lets the compositor run in between. */
#ifndef HIKARU_SCENE_CLIENT_H
#define HIKARU_SCENE_CLIENT_H

#include <stdbool.h>
#include <stddef.h>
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
/* One that has no seat yet, so no keyboard, pointer, or clipboard, and one that
 * asks for it now. Then: one that gives it back and stays. */
struct client *client_connect_seatless(const char *socket, void (*pump)(void *data), void *data);
void client_take_seat(struct client *client);
void client_release_seat(struct client *client);
void client_disconnect(struct client *client);
/* As most programs do: from now on the client draws once for all that came
 * together, a window only when its size is new, and its cursor when the pointer
 * comes to one of its windows. */
void client_draw_sparingly(struct client *client);
/* Until the compositor has answered everything so far. False once it has
 * ended the connection. */
bool client_sync(struct client *client);
/* One turn for every client of the test, and for the compositor in between. */
void clients_turn(void);
/* Whether the compositor has not ended the connection. */
bool client_alive(const struct client *client);
/* How many globals the compositor offers, and the interface of each. */
int client_global_count(const struct client *client);
const char *client_global(const struct client *client, int index);
bool client_sees(const struct client *client, const char *interface);
/* The number of a global, which is the same for every client, or 0. Binding
 * one that a client was not offered ends its connection. */
uint32_t client_global_number(const struct client *client, const char *interface);
void client_bind_screencopy(struct client *client, uint32_t number);

/* A toplevel window that fills whatever size it is given with its color. */
struct window *window_open(struct client *client, const char *app_id, uint32_t color);
void window_close(struct window *window);
/* From now on this size, whatever the compositor says. 0: the given one. */
void window_draw(struct window *window, int width, int height);

/* A surface along the top edge of the output (layer-shell): a panel, which
 * keeps its height for itself, a notification over everything, or a menu,
 * which takes the keyboard. Or a wallpaper, behind everything and as large as
 * the output. */
enum panel_kind { PANEL_BAR, PANEL_NOTIFICATION, PANEL_MENU, PANEL_WALLPAPER };
struct window *window_panel(struct client *client, enum panel_kind kind, int height, uint32_t color);
/* The part of what it draws that counts as the window, without shadows. */
void window_geometry(struct window *window, int x, int y, int width, int height);
/* A surface that belongs to the window, at this place in it, also outside. */
void window_attach(struct window *window, int x, int y, int width, int height, uint32_t color);
void window_fullscreen(struct window *window, bool on);
void window_maximize(struct window *window, bool on);
/* The size that the compositor gave it last. */
void window_given_size(const struct window *window, int *width, int *height);
/* Asks for the focus with the last button or key the client got. */
void window_activate(struct window *window);
/* A menu on a window or on another menu, at this place in it. One with a grab
 * has the keyboard and the pointer until it closes. */
struct window *window_popup(struct window *parent, int x, int y, int width, int height, uint32_t color, bool grab);
/* One that asks to be moved to where there is room for it. */
struct window *window_sliding_popup(struct window *parent, int x, int y, int width, int height, uint32_t color);
/* One that takes the grab and is never shown. */
struct window *window_hidden_popup(struct window *parent);
/* The compositor told the menu to close. */
bool window_dismissed(const struct window *window);

/* Whether one of its surfaces has the keyboard, or the pointer, and how often
 * a key was pressed or released there. */
bool client_has_keyboard(const struct client *client);
bool client_has_pointer(const struct client *client);
/* How often the pointer came to one of its windows. */
int client_pointer_visits(const struct client *client);
int client_key_events(const struct client *client);
/* Fingers that came, moved, or left on its surfaces, and how often the
 * compositor took them away. */
int client_touch_events(const struct client *client);
int client_touch_cancels(const struct client *client);
/* A cursor of this size, while the pointer is on one of its windows, and what
 * a program can change about it later. */
void client_cursor(struct client *client, int width, int height, int hotspot_x, int hotspot_y);
void client_cursor_change(struct client *client, int width, int height, int dx, int dy);
/* Asks to hold the pointer in place while it is on this window, as games do,
 * and whether the client holds it now. */
void window_hold_pointer(struct window *window);
bool client_holds_pointer(const struct client *client);
/* Changes with every button that is pressed on a window of the client. */
uint32_t client_button_serial(const struct client *client);
/* While a button is held on one of the client's windows: a drag with a
 * picture of this size and color. One without data stays in the client. */
void client_drag(struct client *client, struct window *from, bool data, int width, int height, uint32_t color);
/* The client forgets a drag that ended without telling it. */
void client_end_drag(struct client *client);

/* A paste gets what was copied last (COPIED, as with Ctrl+C) or marked last
 * (MARKED, for the middle button). To offer something takes a key, a button,
 * or a window that got the keyboard: the client uses the last of them. */
enum pick { COPIED, MARKED };
void client_copy(struct client *client, enum pick pick, const char *text);
/* The same with bytes that may be anything, offered as one type or several,
 * each on a line of its own. */
void client_copy_bytes(struct client *client, enum pick pick, const char *types, const void *bytes, size_t size);
/* Offers what it already offers as one more type. */
void client_add_type(struct client *client, enum pick pick, const char *type);
void client_copy_nothing(struct client *client, enum pick pick);
/* Has nothing to offer any more, and does not say so to the seat. */
void client_drop_copy(struct client *client, enum pick pick);
/* Whether the compositor told it that its copy is no longer offered. */
bool client_copy_replaced(const struct client *client, enum pick pick);
/* From now on who pastes waits for this client. */
void client_ignore_pastes(struct client *client);
/* The types of what the client could paste now, or NULL when that is nothing,
 * and those of everything that it was ever offered. */
const char *client_offered(const struct client *client, enum pick pick);
const char *client_ever_offered(const struct client *client);
/* Pastes text, or something as this type: all of it, to be freed. NULL when
 * nothing is offered, and empty when the compositor refuses. */
char *client_paste(struct client *client, enum pick pick);
char *client_paste_as(struct client *client, enum pick pick, const char *type, size_t *size);
/* The same with an offer that is no longer valid, as a program that does not
 * keep to the protocol would. */
char *client_paste_outdated(struct client *client, enum pick pick);
/* Pastes, closes its end without reading, and says how it went on. */
bool client_paste_and_leave(struct client *client, enum pick pick);
/* Whether a drag with data is over one of its windows. */
bool client_dragged_over(const struct client *client);

/* As a locker does: asks for the lock, covers the output, unlocks. */
void client_lock(struct client *client);
void client_cover(struct client *client, uint32_t color);
void client_unlock(struct client *client);

/* The whole first output, or another. Free it with picture_free. */
struct picture client_capture(struct client *client);
struct picture client_capture_output(struct client *client, int output);
uint32_t picture_at(const struct picture *picture, int x, int y);
void picture_free(struct picture *picture);

#endif
