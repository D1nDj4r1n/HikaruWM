#include "hikaru_text.h"

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wayland-server-core.h>

/* At most so many programs may be slow to read the same text. */
#define SENDERS_PER_TEXT 16

struct hikaru_text {
    int holders;
    int senders;
    int length;
    size_t size;
    char bytes[];
};

/* A compiler may leave out a memset before free. */
static void wipe(void *memory, size_t size) {
    volatile unsigned char *byte = memory;
    while (size-- > 0) {
        *byte++ = 0;
    }
}

/* The bytes of the character that begins here, or 0 when it is not UTF-8. */
static size_t decode(const unsigned char *bytes, size_t size, uint32_t *character) {
    static const struct { unsigned char mask, lead; uint32_t least; } forms[] = {
        { 0x80, 0x00, 0 }, { 0xe0, 0xc0, 0x80 }, { 0xf0, 0xe0, 0x800 }, { 0xf8, 0xf0, 0x10000 }
    };
    size_t length = 1;
    while (length <= 4 && (bytes[0] & forms[length - 1].mask) != forms[length - 1].lead) {
        length += 1;
    }
    if (length > 4 || length > size) {
        return 0;
    }
    uint32_t value = bytes[0] & (unsigned char)~forms[length - 1].mask;
    for (size_t index = 1; index < length; ++index) {
        if ((bytes[index] & 0xc0) != 0x80) {
            return 0;
        }
        value = value << 6 | (bytes[index] & 0x3f);
    }
    if (value < forms[length - 1].least || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) {
        return 0;
    }
    *character = value;
    return length;
}

struct hikaru_text *hikaru_text_new(const char *bytes, size_t size) {
    if (size > HIKARU_TEXT_LIMIT) {
        return NULL;
    }
    struct hikaru_text *text = malloc(sizeof(*text) + size);
    if (text == NULL) {
        return NULL;
    }
    *text = (struct hikaru_text){ .holders = 1 };
    size_t length;
    for (size_t offset = 0; offset < size; offset += length) {
        uint32_t character;
        length = decode((const unsigned char *)bytes + offset, size - offset, &character);
        if (length == 0) {
            hikaru_text_let_go(text);
            return NULL;
        }
        if (character == '\t' || character == '\n' ||
            (character >= 0x20 && !(character >= 0x7f && character <= 0x9f))) {
            memcpy(text->bytes + text->size, bytes + offset, length);
            text->size += length;
            text->length += 1;
        }
    }
    if (text->length == 0) {
        hikaru_text_let_go(text);
        return NULL;
    }
    return text;
}

struct hikaru_text *hikaru_text_hold(struct hikaru_text *text) {
    text->holders += 1;
    return text;
}

void hikaru_text_let_go(struct hikaru_text *text) {
    if (text != NULL && --text->holders == 0) {
        wipe(text->bytes, text->size);
        free(text);
    }
}

int hikaru_text_length(const struct hikaru_text *text) {
    return text->length;
}

/* ---- to a program that pastes ---- */

struct sender {
    struct hikaru_text *text;
    size_t sent;
    int fd;
    struct wl_event_source *writable;
    struct wl_list link;
};

static void sender_finish(struct sender *sender) {
    if (sender->writable != NULL) {
        wl_event_source_remove(sender->writable);
    }
    close(sender->fd);
    wl_list_remove(&sender->link);
    sender->text->senders -= 1;
    hikaru_text_let_go(sender->text);
    free(sender);
}

/* Whether there is more to write, once the other side has read. */
static bool sender_write(struct sender *sender) {
    const struct hikaru_text *text = sender->text;
    while (sender->sent < text->size) {
        const ssize_t written = write(sender->fd, text->bytes + sender->sent, text->size - sender->sent);
        if (written >= 0) {
            sender->sent += (size_t)written;
        } else if (errno != EINTR) {
            return errno == EAGAIN;
        }
    }
    return false;
}

static int sender_writable(int fd, uint32_t mask, void *data) {
    (void)fd;
    if ((mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) || !sender_write(data)) {
        sender_finish(data);
    }
    return 0;
}

void hikaru_text_senders_init(struct hikaru_text_senders *senders, struct wl_event_loop *loop) {
    senders->loop = loop;
    wl_list_init(&senders->list);
}

void hikaru_text_senders_finish(struct hikaru_text_senders *senders) {
    struct sender *sender, *next;
    wl_list_for_each_safe(sender, next, &senders->list, link) {
        sender_finish(sender);
    }
}

/* The other program chose fd. A pipe or a socket is told not to wait; a file
 * could, on a dead network share, and Hikaru with it. */
static bool never_waits(int fd) {
    struct stat status;
    const int flags = fcntl(fd, F_GETFL);
    return flags >= 0 && fstat(fd, &status) == 0 && (S_ISFIFO(status.st_mode) || S_ISSOCK(status.st_mode)) &&
        fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

void hikaru_text_send(struct hikaru_text_senders *senders, struct hikaru_text *text, int fd) {
    struct sender *sender = text->senders < SENDERS_PER_TEXT && never_waits(fd) ? calloc(1, sizeof(*sender)) : NULL;
    if (sender == NULL) {
        close(fd);
        return;
    }
    sender->fd = fd;
    sender->text = hikaru_text_hold(text);
    text->senders += 1;
    wl_list_insert(&senders->list, &sender->link);
    /* Most texts fit into the pipe at once. */
    if (sender_write(sender)) {
        sender->writable = wl_event_loop_add_fd(senders->loop, fd, WL_EVENT_WRITABLE, sender_writable, sender);
    }
    if (sender->writable == NULL) {
        sender_finish(sender);
    }
}

/* ---- from the program that has it ---- */

struct hikaru_text_receiver {
    int fd;
    struct wl_event_source *readable;
    struct wl_event_source *deadline;
    void (*done)(void *data, struct hikaru_text *text, const char *problem);
    void *data;
    size_t size;
    /* One more, to see that it is too much. */
    char bytes[HIKARU_TEXT_LIMIT + 1];
};

void hikaru_text_receive_cancel(struct hikaru_text_receiver *receiver) {
    if (receiver == NULL) {
        return;
    }
    if (receiver->readable != NULL) {
        wl_event_source_remove(receiver->readable);
    }
    if (receiver->deadline != NULL) {
        wl_event_source_remove(receiver->deadline);
    }
    close(receiver->fd);
    wipe(receiver->bytes, receiver->size);
    free(receiver);
}

static void receiver_finish(struct hikaru_text_receiver *receiver, const char *problem) {
    struct hikaru_text *text = problem == NULL ? hikaru_text_new(receiver->bytes, receiver->size) : NULL;
    if (problem == NULL && text == NULL) {
        problem = receiver->size == 0 ? "it was empty" : "it is not text";
    }
    void (*done)(void *data, struct hikaru_text *text, const char *problem) = receiver->done;
    void *data = receiver->data;
    hikaru_text_receive_cancel(receiver);
    done(data, text, problem);
}

static int receiver_readable(int fd, uint32_t mask, void *data) {
    struct hikaru_text_receiver *receiver = data;
    (void)mask;
    for (;;) {
        const ssize_t count = read(fd, receiver->bytes + receiver->size, sizeof(receiver->bytes) - receiver->size);
        if (count > 0) {
            receiver->size += (size_t)count;
            if (receiver->size > HIKARU_TEXT_LIMIT) {
                receiver_finish(receiver, "it is too long");
                return 0;
            }
        } else if (count == 0) {
            receiver_finish(receiver, NULL);
            return 0;
        } else if (errno == EAGAIN) {
            return 0;
        } else if (errno != EINTR) {
            receiver_finish(receiver, "it could not be read");
            return 0;
        }
    }
}

static int receiver_late(void *data) {
    receiver_finish(data, "the program did not answer");
    return 0;
}

struct hikaru_text_receiver *hikaru_text_receive(struct wl_event_loop *loop, int wait_ms, int *fd,
        void (*done)(void *data, struct hikaru_text *text, const char *problem), void *data) {
    int ends[2];
    if (pipe(ends) != 0) {
        return NULL;
    }
    struct hikaru_text_receiver *receiver = malloc(sizeof(*receiver));
    if (receiver == NULL) {
        close(ends[0]);
        close(ends[1]);
        return NULL;
    }
    receiver->fd = ends[0];
    receiver->done = done;
    receiver->data = data;
    receiver->size = 0;
    receiver->deadline = wl_event_loop_add_timer(loop, receiver_late, receiver);
    receiver->readable = NULL;
    /* Only this end does not wait: the program may not expect that of its. */
    if (receiver->deadline != NULL && wl_event_source_timer_update(receiver->deadline, wait_ms) == 0 &&
        fcntl(ends[0], F_SETFD, FD_CLOEXEC) == 0 && fcntl(ends[1], F_SETFD, FD_CLOEXEC) == 0 &&
        fcntl(ends[0], F_SETFL, O_NONBLOCK) == 0) {
        receiver->readable = wl_event_loop_add_fd(loop, ends[0], WL_EVENT_READABLE, receiver_readable, receiver);
    }
    if (receiver->readable == NULL) {
        hikaru_text_receive_cancel(receiver);
        close(ends[1]);
        return NULL;
    }
    *fd = ends[1];
    return receiver;
}
