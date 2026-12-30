/* Text between two programs (hikaru_text.h): what counts as text, and that no
 * program can make Hikaru wait, by what it writes, reads, or does not. */
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <wayland-server-core.h>

#include "hikaru_text.h"

static struct wl_event_loop *loop;
static struct hikaru_text_senders senders;

/* The loop never waits here: what is ready happens, and nothing else. */
static void turn(void) {
    assert(wl_event_loop_dispatch(loop, 0) >= 0);
}

static int open_files(void) {
    int count = 0;
    for (int fd = 0; fd < 1024; ++fd) {
        count += fcntl(fd, F_GETFD) != -1;
    }
    return count;
}

/* All that has come so far, and whether that was the end. */
static size_t take(int fd, char *bytes, size_t size, bool *end) {
    size_t used = 0;
    ssize_t count;
    while ((count = read(fd, bytes + used, size - used)) > 0) {
        used += (size_t)count;
    }
    assert(count == 0 || errno == EAGAIN);
    *end = count == 0 && used < size;
    return used;
}

static void pipe_for_reading(int ends[2]) {
    assert(pipe(ends) == 0 && fcntl(ends[0], F_SETFL, O_NONBLOCK) == 0);
}

/* ---- what is text ---- */

/* expected: NULL when it is none. */
static void check_text(const char *bytes, size_t size, const char *expected, int length) {
    struct hikaru_text *text = hikaru_text_new(bytes, size);
    assert((text != NULL) == (expected != NULL));
    if (text == NULL) {
        return;
    }
    assert(hikaru_text_length(text) == length);
    int ends[2];
    pipe_for_reading(ends);
    hikaru_text_send(&senders, text, ends[1]);
    hikaru_text_let_go(text);
    char result[256];
    bool end;
    const size_t used = take(ends[0], result, sizeof(result), &end);
    if (!end || used != strlen(expected) || memcmp(result, expected, used) != 0) {
        fprintf(stderr, "\"%.*s\" instead of \"%s\"\n", (int)used, result, expected);
        abort();
    }
    close(ends[0]);
}

#define CHECK_TEXT(bytes, expected, length) check_text(bytes, sizeof(bytes) - 1, expected, length)

static void test_what_is_text(void) {
    CHECK_TEXT("plain", "plain", 5);
    CHECK_TEXT("Za\xc5\xbc\xc3\xb3\xc5\x82\xc4\x87", "Za\xc5\xbc\xc3\xb3\xc5\x82\xc4\x87", 6);
    CHECK_TEXT("\xe2\x82\xac \xf0\x9f\x8c\x99", "\xe2\x82\xac \xf0\x9f\x8c\x99", 3);
    CHECK_TEXT("one\n\ttwo\r\n", "one\n\ttwo\n", 9);
    /* Nothing that a terminal would obey: ESC, BEL, DEL, the one-character
     * CSI, or the end of a bracketed paste. */
    CHECK_TEXT("a\x1b[31mb\x07\x7f" "c", "a[31mbc", 7);
    CHECK_TEXT("a\xc2\x9b" "31mb\xc2\x80\xc2\x9f\xc2\xa0", "a31mb\xc2\xa0", 6);
    CHECK_TEXT("x\x1b[201~\nrm", "x[201~\nrm", 9);
    CHECK_TEXT("with\0a zero", "witha zero", 10);
    /* Nothing, or nothing that shows. */
    CHECK_TEXT("", NULL, 0);
    CHECK_TEXT("\x1b\x07\r", NULL, 0);
    /* Not UTF-8: Latin-2, cut short, a stray or missing byte, longer than it
     * has to be, half a pair, and beyond the last character. */
    CHECK_TEXT("za\xbf\xf3\xb3\xe6", NULL, 0);
    CHECK_TEXT("\xe2\x82", NULL, 0);
    CHECK_TEXT("a\x80", NULL, 0);
    CHECK_TEXT("\xc5z", NULL, 0);
    CHECK_TEXT("\xc0\xaf", NULL, 0);
    CHECK_TEXT("\xe0\x80\xaf", NULL, 0);
    CHECK_TEXT("\xf0\x80\x80\xaf", NULL, 0);
    CHECK_TEXT("\xed\xa0\x80", NULL, 0);
    CHECK_TEXT("\xed\x9f\xbf\xee\x80\x80", "\xed\x9f\xbf\xee\x80\x80", 2);
    CHECK_TEXT("\xf4\x8f\xbf\xbf", "\xf4\x8f\xbf\xbf", 1);
    CHECK_TEXT("\xf4\x90\x80\x80", NULL, 0);
    CHECK_TEXT("\xf8\x88\x80\x80\x80", NULL, 0);

    char *much = malloc(HIKARU_TEXT_LIMIT + 1);
    assert(much != NULL);
    memset(much, 'x', HIKARU_TEXT_LIMIT + 1);
    struct hikaru_text *text = hikaru_text_new(much, HIKARU_TEXT_LIMIT);
    assert(text != NULL && hikaru_text_length(text) == HIKARU_TEXT_LIMIT);
    hikaru_text_let_go(text);
    assert(hikaru_text_new(much, HIKARU_TEXT_LIMIT + 1) == NULL);
    free(much);
}

/* ---- to programs that paste ---- */

static struct hikaru_text *long_text(size_t size) {
    char *bytes = malloc(size);
    assert(bytes != NULL);
    for (size_t index = 0; index < size; ++index) {
        bytes[index] = (char)('a' + index % 23);
    }
    struct hikaru_text *text = hikaru_text_new(bytes, size);
    assert(text != NULL);
    free(bytes);
    return text;
}

static void test_sending(void) {
    const size_t size = 700000;
    struct hikaru_text *text = long_text(size);
    int ends[2];
    /* More than a pipe holds arrives as it is read, also after the text was
     * replaced. */
    pipe_for_reading(ends);
    hikaru_text_send(&senders, text, ends[1]);
    hikaru_text_let_go(text);
    char *result = malloc(size + 1);
    assert(result != NULL);
    size_t used = 0;
    bool end = false;
    for (int turns = 0; !end; ++turns) {
        assert(turns < 2000);
        const size_t before = used;
        used += take(ends[0], result + used, size + 1 - used, &end);
        assert(used - before < size);
        turn();
    }
    assert(used == size);
    for (size_t index = 0; index < size; ++index) {
        assert(result[index] == (char)('a' + index % 23));
    }
    free(result);
    close(ends[0]);

    /* A program that goes away in the middle, and one that never reads. */
    text = long_text(size);
    pipe_for_reading(ends);
    hikaru_text_send(&senders, text, ends[1]);
    close(ends[0]);
    turn();
    assert(wl_list_empty(&senders.list));
    int waiting[16][2];
    for (int index = 0; index < 16; ++index) {
        pipe_for_reading(waiting[index]);
        hikaru_text_send(&senders, text, waiting[index][1]);
    }
    turn();
    assert(wl_list_length(&senders.list) == 16);
    /* That many may be slow with one text. The next is told that there is
     * nothing. Another text is not theirs. */
    char some[16];
    pipe_for_reading(ends);
    hikaru_text_send(&senders, text, ends[1]);
    assert(read(ends[0], some, sizeof(some)) == 0);
    close(ends[0]);
    struct hikaru_text *other = hikaru_text_new("other", 5);
    pipe_for_reading(ends);
    hikaru_text_send(&senders, other, ends[1]);
    assert(read(ends[0], some, sizeof(some)) == 5);
    close(ends[0]);
    hikaru_text_let_go(other);
    close(waiting[0][0]);
    turn();
    assert(wl_list_length(&senders.list) == 15);
    pipe_for_reading(waiting[0]);
    hikaru_text_send(&senders, text, waiting[0][1]);
    assert(wl_list_length(&senders.list) == 16);
    hikaru_text_let_go(text);
    /* They do not outlive the session. */
    hikaru_text_senders_finish(&senders);
    assert(wl_list_empty(&senders.list));
    for (int index = 0; index < 16; ++index) {
        close(waiting[index][0]);
    }

    /* A socket will do. A file could make Hikaru wait. */
    text = hikaru_text_new("text", 4);
    int pair[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    hikaru_text_send(&senders, text, pair[1]);
    assert(read(pair[0], some, sizeof(some)) == 4 && memcmp(some, "text", 4) == 0);
    close(pair[0]);
    FILE *file = tmpfile();
    assert(file != NULL);
    const int copy = dup(fileno(file));
    assert(copy >= 0);
    hikaru_text_send(&senders, text, copy);
    assert(fcntl(copy, F_GETFD) == -1 && lseek(fileno(file), 0, SEEK_END) == 0);
    fclose(file);
    hikaru_text_send(&senders, text, -1);
    hikaru_text_let_go(text);
}

/* ---- from the program that has it ---- */

struct result {
    int calls;
    struct hikaru_text *text;
    const char *problem;
};

static void done(void *data, struct hikaru_text *text, const char *problem) {
    struct result *result = data;
    result->calls += 1;
    result->text = text;
    result->problem = problem;
    assert((text == NULL) == (problem != NULL));
}

static struct hikaru_text_receiver *receive(struct result *result, int wait_ms, int *fd) {
    *result = (struct result){0};
    struct hikaru_text_receiver *receiver = hikaru_text_receive(loop, wait_ms, fd, done, result);
    assert(receiver != NULL && (fcntl(*fd, F_GETFL) & O_NONBLOCK) == 0);
    assert((fcntl(*fd, F_GETFD) & FD_CLOEXEC) != 0);
    return receiver;
}

static void test_receiving(void) {
    struct result result;
    int fd;
    receive(&result, 10000, &fd);
    assert(write(fd, "one ", 4) == 4);
    turn();
    assert(write(fd, "text", 4) == 4);
    turn();
    assert(result.calls == 0);
    close(fd);
    turn();
    assert(result.calls == 1 && result.text != NULL && hikaru_text_length(result.text) == 8);
    hikaru_text_let_go(result.text);

    receive(&result, 10000, &fd);
    close(fd);
    turn();
    assert(result.calls == 1 && strstr(result.problem, "empty") != NULL);

    receive(&result, 10000, &fd);
    assert(write(fd, "\xff\xfe", 2) == 2);
    close(fd);
    turn();
    assert(result.calls == 1 && strstr(result.problem, "not text") != NULL);

    /* Just enough, and one byte too many. */
    char *much = malloc(HIKARU_TEXT_LIMIT + 1);
    assert(much != NULL);
    memset(much, 'x', HIKARU_TEXT_LIMIT + 1);
    for (size_t extra = 0; extra < 2; ++extra) {
        receive(&result, 10000, &fd);
        assert(fcntl(fd, F_SETFL, O_NONBLOCK) == 0);
        for (size_t sent = 0; sent < HIKARU_TEXT_LIMIT + extra && result.calls == 0;) {
            const ssize_t written = write(fd, much + sent, HIKARU_TEXT_LIMIT + extra - sent);
            assert(written > 0 || errno == EAGAIN);
            sent += written > 0 ? (size_t)written : 0;
            turn();
        }
        close(fd);
        turn();
        assert(result.calls == 1);
        assert(extra == 0 ? hikaru_text_length(result.text) == HIKARU_TEXT_LIMIT :
            strstr(result.problem, "too long") != NULL);
        hikaru_text_let_go(result.text);
    }
    free(much);

    /* Who never finishes is not waited for, nor is who writes forever. */
    receive(&result, 30, &fd);
    assert(write(fd, "part", 4) == 4);
    turn();
    assert(result.calls == 0 && wl_event_loop_dispatch(loop, 5000) >= 0);
    assert(result.calls == 1 && strstr(result.problem, "did not answer") != NULL);
    assert(write(fd, "more", 4) == -1 && errno == EPIPE);
    close(fd);

    /* Nobody wants it any more. */
    hikaru_text_receive_cancel(receive(&result, 10, &fd));
    assert(write(fd, "x", 1) == -1 && errno == EPIPE);
    close(fd);
    assert(wl_event_loop_dispatch(loop, 30) >= 0);
    assert(result.calls == 0);
    hikaru_text_receive_cancel(NULL);
}

int main(void) {
    alarm(25);
    signal(SIGPIPE, SIG_IGN);
    loop = wl_event_loop_create();
    assert(loop != NULL);
    hikaru_text_senders_init(&senders, loop);
    /* The loop opens one for all its timers with the first of them. */
    struct result unused;
    int fd;
    hikaru_text_receive_cancel(receive(&unused, 10, &fd));
    close(fd);
    turn();
    const int files = open_files();
    test_what_is_text();
    test_sending();
    test_receiving();
    turn();
    assert(open_files() == files);
    hikaru_text_senders_finish(&senders);
    wl_event_loop_destroy(loop);
    puts("Text was text, and nobody could make Hikaru wait.");
    return 0;
}
