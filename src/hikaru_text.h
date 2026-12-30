#ifndef HIKARU_TEXT_H
#define HIKARU_TEXT_H

#include <stddef.h>
#include <wayland-util.h>

/* Text that Hikaru itself has for a while, between the program that copied it
 * and the ones that paste it (hikaru_clipboard.c). Nothing here waits for
 * another program: who reads or writes too slowly is served by the event
 * loop, or not at all. */

struct wl_event_loop;

/* More than this many bytes are refused, not cut: half a command is another
 * command. */
#define HIKARU_TEXT_LIMIT (1024 * 1024)

/* Everybody who has it holds it; the last one to let go wipes it. */
struct hikaru_text;

/* Another program's bytes as text: UTF-8, without the control characters that
 * a terminal would obey. Only tab and newline stay. NULL when they are not
 * UTF-8, too many, or nothing is left of them. */
struct hikaru_text *hikaru_text_new(const char *bytes, size_t size);
struct hikaru_text *hikaru_text_hold(struct hikaru_text *text);
void hikaru_text_let_go(struct hikaru_text *text);
/* Characters, not bytes. */
int hikaru_text_length(const struct hikaru_text *text);

/* The texts on their way to programs that paste. */
struct hikaru_text_senders {
    struct wl_event_loop *loop;
    struct wl_list list;
};
void hikaru_text_senders_init(struct hikaru_text_senders *senders, struct wl_event_loop *loop);
void hikaru_text_senders_finish(struct hikaru_text_senders *senders);
/* Writes all of it to fd, a pipe or a socket, as fast as it is read there, and
 * closes fd. */
void hikaru_text_send(struct hikaru_text_senders *senders, struct hikaru_text *text, int fd);

/* A text on its way from the program that has it. */
struct hikaru_text_receiver;
/* What is written to *fd, which is for that program, until it closes it. Then
 * calls done, once, with a text to let go, or with NULL and the reason why
 * there is none. NULL when this cannot begin. */
struct hikaru_text_receiver *hikaru_text_receive(struct wl_event_loop *loop, int wait_ms, int *fd,
    void (*done)(void *data, struct hikaru_text *text, const char *problem), void *data);
/* Instead of done. */
void hikaru_text_receive_cancel(struct hikaru_text_receiver *receiver);

#endif
