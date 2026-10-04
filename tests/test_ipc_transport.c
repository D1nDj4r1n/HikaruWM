/* Real Unix sockets and Wayland event sources. Only send fault injection is
 * substituted, around the production implementation, for deterministic writes. */
#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static ssize_t transport_send(int fd, const void *buffer, size_t length, int flags);
#define send transport_send
#include "../src/hikaru_ipc.c"
#undef send

static bool inject_send;
static unsigned send_calls;
static unsigned short_sends;
static unsigned would_block;

static ssize_t transport_send(int fd, const void *buffer, size_t length, int flags) {
    assert(flags & MSG_NOSIGNAL);
    if (inject_send) {
        send_calls += 1;
        if (send_calls == 1 || send_calls % 3 == 0) {
            errno = send_calls == 1 ? EINTR : EAGAIN;
            would_block += send_calls != 1;
            return -1;
        }
        if (length > 7) {
            length = 7;
            short_sends += 1;
        }
    }
    return send(fd, buffer, length, flags);
}

static int64_t now_ms(void) {
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static void pump(struct hikaru_ipc *ipc, int timeout) {
    assert(wl_event_loop_dispatch(wl_display_get_event_loop(ipc->display), timeout) >= 0);
}

static int connect_peer(struct hikaru_ipc *ipc) {
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    assert(fd >= 0);
    struct sockaddr_un address = { .sun_family = AF_UNIX };
    assert(strlen(ipc->path) < sizeof(address.sun_path));
    strcpy(address.sun_path, ipc->path);
    assert(connect(fd, (struct sockaddr *)&address, sizeof(address)) == 0);
    assert(fcntl(fd, F_SETFL, O_NONBLOCK) == 0);
    pump(ipc, 0);
    return fd;
}

static size_t read_reply(struct hikaru_ipc *ipc, int fd, char *reply, size_t capacity) {
    const int64_t deadline = now_ms() + HIKARU_IPC_TIMEOUT_MS + 1000;
    size_t used = 0;
    for (;;) {
        assert(now_ms() < deadline);
        pump(ipc, 1);
        assert(used + 1 < capacity);
        const ssize_t bytes = recv(fd, reply + used, capacity - used - 1, 0);
        if (bytes == 0) {
            reply[used] = '\0';
            return used;
        }
        if (bytes < 0) {
            assert(errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR);
        } else {
            used += (size_t)bytes;
        }
    }
}

static void exchange(struct hikaru_ipc *ipc, const char *request, size_t size,
        const char *expected) {
    const int fd = connect_peer(ipc);
    if (size > 0) {
        assert(send(fd, request, size, MSG_NOSIGNAL) == (ssize_t)size);
    }
    assert(shutdown(fd, SHUT_WR) == 0);
    char reply[8192];
    read_reply(ipc, fd, reply, sizeof(reply));
    assert(strcmp(reply, expected) == 0);
    close(fd);
}

static void test_framing(struct hikaru_ipc *ipc) {
    const int silent = connect_peer(ipc);
    const int split = connect_peer(ipc);
    const char request[] = "action focus-next\r\n";
    const int previous_focus = ipc->core->focus.view_index;
    for (size_t index = 0; index < sizeof(request) - 1; ++index) {
        assert(send(split, request + index, 1, MSG_NOSIGNAL) == 1);
        pump(ipc, 0);
        assert(ipc->core->focus.view_index == previous_focus);
    }
    assert(shutdown(split, SHUT_WR) == 0);
    char reply[8192];
    read_reply(ipc, split, reply, sizeof(reply));
    assert(strstr(reply, "OK action=focus-next") == reply);
    assert(ipc->core->focus.view_index != previous_focus);
    close(split);
    close(silent);
    pump(ipc, 0);

    const hikaru_state snapshot = *ipc->core;
    exchange(ipc, "", 0, "ERR empty-request\n");
    exchange(ipc, "\n", 1, "ERR empty-request\n");
    exchange(ipc, " \t\r\n", 4, "ERR empty-request\n");
    const char nul[] = "action focus-next\0ignored";
    exchange(ipc, nul, sizeof(nul) - 1, "ERR invalid-request\n");
    const char multiple[] = "action focus-next\naction focus-next\n";
    exchange(ipc, multiple, sizeof(multiple) - 1, "ERR invalid-request\n");
    char oversized[HIKARU_IPC_MAX_REQUEST + 1];
    memset(oversized, ' ', sizeof(oversized));
    memcpy(oversized, "action focus-next", strlen("action focus-next"));
    exchange(ipc, oversized, sizeof(oversized), "ERR request-too-large\n");
    assert(memcmp(ipc->core, &snapshot, sizeof(snapshot)) == 0);
    /* Exactly the limit is accepted as a frame, then rejected by the parser. */
    memset(oversized, 'x', sizeof(oversized));
    exchange(ipc, oversized, HIKARU_IPC_MAX_REQUEST, "ERR unknown-command\n");
}

static void test_partial_reply(struct hikaru_ipc *ipc) {
    char expected[8192];
    const int length = hikaru_ipc_handle_command(ipc->core, NULL, NULL,
        "state", expected, sizeof(expected));
    assert(length > 7);
    inject_send = true;
    exchange(ipc, "state", 5, expected);
    inject_send = false;
    assert(short_sends > 0 && would_block > 0 && send_calls > 3);
    assert(ipc->client_count == 0);
}

static void await_expiry(struct hikaru_ipc *ipc) {
    const int64_t deadline = now_ms() + HIKARU_IPC_TIMEOUT_MS + 1000;
    while (ipc->client_count > 0) {
        assert(now_ms() < deadline);
        pump(ipc, 10);
    }
}

static void test_limits(struct hikaru_ipc *ipc) {
    int peers[HIKARU_IPC_MAX_CLIENTS];
    for (size_t index = 0; index < HIKARU_IPC_MAX_CLIENTS; ++index) {
        peers[index] = connect_peer(ipc);
    }
    assert(ipc->client_count == HIKARU_IPC_MAX_CLIENTS);
    const int excess = connect_peer(ipc);
    char reply[8192];
    assert(read_reply(ipc, excess, reply, sizeof(reply)) == 0);
    close(excess);
    assert(ipc->client_count == HIKARU_IPC_MAX_CLIENTS);
    close(peers[0]);
    pump(ipc, 0);
    assert(ipc->client_count == HIKARU_IPC_MAX_CLIENTS - 1);
    exchange(ipc, "no-such-command", 15, "ERR unknown-command\n");
    const hikaru_state snapshot = *ipc->core;
    /* Even a valid prefix is never executed without request EOF. */
    assert(send(peers[1], "action focus-next", 17, MSG_NOSIGNAL) == 17);
    pump(ipc, 0);
    await_expiry(ipc);
    assert(memcmp(ipc->core, &snapshot, sizeof(snapshot)) == 0);
    for (size_t index = 1; index < HIKARU_IPC_MAX_CLIENTS; ++index) {
        assert(read_reply(ipc, peers[index], reply, sizeof(reply)) == 0);
        close(peers[index]);
    }
}

static void test_backpressure(struct hikaru_ipc *ipc) {
    while (ipc->core->view_count < 40) {
        assert(hikaru_state_add_view(ipc->core, "terminal", 0, 0));
    }
    char expected[8192];
    const int expected_size = hikaru_ipc_handle_command(ipc->core, NULL, NULL,
        "views", expected, sizeof(expected));
    assert(expected_size > 4608 && expected_size < (int)sizeof(expected));
    const int fd = connect_peer(ipc);
    struct hikaru_ipc_client *client = wl_container_of(ipc->clients.next, client, link);
    /* A unix(4) stream writer is limited by its own send buffer on Linux and
     * FreeBSD 14, and by the peer's receive buffer on FreeBSD 15 and later.
     * Shrink both so the reply cannot fit on any of them. */
    const int small_buffer = 1024;
    assert(setsockopt(client->fd, SOL_SOCKET, SO_SNDBUF, &small_buffer, sizeof(small_buffer)) == 0);
    assert(setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &small_buffer, sizeof(small_buffer)) == 0);
    assert(send(fd, "views", 5, MSG_NOSIGNAL) == 5);
    assert(shutdown(fd, SHUT_WR) == 0);
    pump(ipc, 0);
    assert(ipc->client_count == 1);
    assert(client->reply_sent > 0 && client->reply_sent < client->reply_size);
    exchange(ipc, "no-such-command", 15, "ERR unknown-command\n");
    await_expiry(ipc);
    char reply[8192];
    const size_t received = read_reply(ipc, fd, reply, sizeof(reply));
    assert(received > 0 && received < (size_t)expected_size);
    assert(memcmp(reply, expected, received) == 0);
    close(fd);
}

/* Reads until exactly expected arrived, then checks nothing more follows. */
static void expect_stream(struct hikaru_ipc *ipc, int fd, const char *expected) {
    const size_t length = strlen(expected);
    const int64_t deadline = now_ms() + 2000;
    char buffer[256];
    size_t used = 0;
    assert(length < sizeof(buffer));
    while (used < length) {
        assert(now_ms() < deadline);
        pump(ipc, 1);
        const ssize_t bytes = recv(fd, buffer + used, length - used, 0);
        if (bytes < 0) {
            assert(errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR);
            continue;
        }
        assert(bytes > 0);
        used += (size_t)bytes;
    }
    assert(memcmp(buffer, expected, length) == 0);
    pump(ipc, 0);
    char extra;
    assert(recv(fd, &extra, 1, 0) < 0 && (errno == EAGAIN || errno == EWOULDBLOCK));
}

static int subscribe_peer(struct hikaru_ipc *ipc) {
    const int fd = connect_peer(ipc);
    assert(send(fd, "subscribe", 9, MSG_NOSIGNAL) == 9);
    assert(shutdown(fd, SHUT_WR) == 0);
    return fd;
}

static void test_subscribe(struct hikaru_ipc *ipc) {
    hikaru_ipc_notify(ipc);
    assert(ipc->notify_idle == NULL);
    const int first = subscribe_peer(ipc);
    expect_stream(ipc, first, "OK subscribed\n");
    assert(ipc->subscriber_count == 1 && ipc->client_count == 1);

    /* Not bound by the request lifetime. */
    const int64_t past = now_ms() + HIKARU_IPC_TIMEOUT_MS + 300;
    while (now_ms() < past) {
        pump(ipc, 20);
    }
    assert(ipc->client_count == 1);

    /* Changes in one pass are one line. */
    hikaru_ipc_notify(ipc);
    hikaru_ipc_notify(ipc);
    hikaru_ipc_notify(ipc);
    expect_stream(ipc, first, "changed\n");
    hikaru_ipc_notify(ipc);
    pump(ipc, 0);
    hikaru_ipc_notify(ipc);
    expect_stream(ipc, first, "changed\nchanged\n");

    /* A line cut short by the socket is completed before another starts:
     * the stream is whole "changed" lines, never "chan" + "changed". */
    inject_send = true;
    send_calls = 0;
    short_sends = 0;
    for (int round = 0; round < 6; ++round) {
        hikaru_ipc_notify(ipc);
        pump(ipc, 0);
    }
    inject_send = false;
    for (int round = 0; round < 4; ++round) {
        pump(ipc, 1);
    }
    char stream[256];
    ssize_t got = recv(first, stream, sizeof(stream), 0);
    assert(got > 0 && got % 8 == 0);
    for (ssize_t offset = 0; offset < got; offset += 8) {
        assert(memcmp(stream + offset, "changed\n", 8) == 0);
    }
    assert(short_sends > 0);

    int others[HIKARU_IPC_MAX_SUBSCRIBERS];
    for (size_t index = 1; index < HIKARU_IPC_MAX_SUBSCRIBERS; ++index) {
        others[index] = subscribe_peer(ipc);
        expect_stream(ipc, others[index], "OK subscribed\n");
    }
    assert(ipc->subscriber_count == HIKARU_IPC_MAX_SUBSCRIBERS);
    exchange(ipc, "subscribe", 9, "ERR too-many-subscribers\n");
    exchange(ipc, "no-such-command", 15, "ERR unknown-command\n");
    assert(ipc->subscriber_count == HIKARU_IPC_MAX_SUBSCRIBERS);

    /* Gone subscribers are dropped by a hangup or the next line at latest. */
    close(first);
    for (size_t index = 1; index < HIKARU_IPC_MAX_SUBSCRIBERS; ++index) {
        close(others[index]);
    }
    const int64_t deadline = now_ms() + 2000;
    while (ipc->client_count > 0) {
        assert(now_ms() < deadline);
        hikaru_ipc_notify(ipc);
        pump(ipc, 5);
    }
    assert(ipc->subscriber_count == 0);

    /* Finishing with a subscriber and a pending notification. */
    const int last = subscribe_peer(ipc);
    expect_stream(ipc, last, "OK subscribed\n");
    hikaru_ipc_notify(ipc);
    assert(ipc->notify_idle != NULL);
    hikaru_ipc_finish(ipc);
    assert(ipc->notify_idle == NULL && ipc->client_count == 0 && ipc->subscriber_count == 0);
    close(last);
}

static void count_terminal(void *data) {
    unsigned *count = data;
    *count += 1;
}

static void test_full_snapshot(struct hikaru_ipc *ipc) {
    while (ipc->core->view_count < HIKARU_MAX_VIEWS) {
        assert(hikaru_state_add_view(ipc->core, "terminal", 0, 0));
    }
    for (int index = 0; index < ipc->core->view_count; ++index) {
        struct hikaru_view *view = &ipc->core->views[index];
        memset(view->title, '\033', sizeof(view->title) - 1);
        memset(view->app_id, '\377', sizeof(view->app_id) - 1);
    }
    char *expected = malloc(HIKARU_IPC_REPLY_CAPACITY);
    char *reply = malloc(HIKARU_IPC_REPLY_CAPACITY);
    assert(expected != NULL && reply != NULL);
    const int size = hikaru_ipc_handle_command(ipc->core, NULL, NULL, "views",
        expected, HIKARU_IPC_REPLY_CAPACITY);
    assert(size > 8192);
    const int fd = connect_peer(ipc);
    assert(send(fd, "views", 5, MSG_NOSIGNAL) == 5);
    assert(shutdown(fd, SHUT_WR) == 0);
    const size_t received = read_reply(ipc, fd, reply, HIKARU_IPC_REPLY_CAPACITY);
    assert(received == (size_t)size && memcmp(reply, expected, received) == 0);
    assert(ipc->client_count == 0);
    close(fd);
    free(reply);
    free(expected);
}

static void test_disconnect_and_finish(struct hikaru_ipc *ipc) {
    unsigned terminals = 0;
    ipc->terminal = count_terminal;
    ipc->userdata = &terminals;
    const int fd = connect_peer(ipc);
    assert(send(fd, "action terminal", 15, MSG_NOSIGNAL) == 15);
    close(fd);
    pump(ipc, 0);
    assert(terminals == 1 && ipc->client_count == 0);
    pump(ipc, 0);
    assert(terminals == 1);
    const int unfinished = connect_peer(ipc);
    assert(send(unfinished, "action terminal", 15, MSG_NOSIGNAL) == 15);
    pump(ipc, 0);
    hikaru_ipc_finish(ipc);
    assert(ipc->client_count == 0 && wl_list_empty(&ipc->clients));
    pump(ipc, 0);
    assert(terminals == 1);
    close(unfinished);
    hikaru_ipc_finish(ipc);
}

int main(void) {
    alarm(20);
    char directory[] = "/tmp/hikaru-ipc-XXXXXX";
    assert(mkdtemp(directory) != NULL);
    assert(setenv("XDG_RUNTIME_DIR", directory, 1) == 0);
    hikaru_state core;
    hikaru_state_init(&core);
    assert(hikaru_state_add_output(&core, "HEADLESS-1", 800, 600));
    assert(hikaru_state_add_view(&core, "terminal", 0, 0));
    assert(hikaru_state_add_view(&core, "editor", 0, 0));
    assert(hikaru_state_set_focus(&core, 0, 0, 0));
    struct wl_display *display = wl_display_create();
    assert(display != NULL);
    struct hikaru_ipc ipc;
    assert(hikaru_ipc_init(&ipc, &core, NULL, NULL, display, "transport-test"));
    test_framing(&ipc);
    test_partial_reply(&ipc);
    test_limits(&ipc);
    test_backpressure(&ipc);
    test_full_snapshot(&ipc);
    test_subscribe(&ipc);
    assert(hikaru_ipc_init(&ipc, &core, NULL, NULL, display, "transport-test"));
    test_disconnect_and_finish(&ipc);
    wl_display_destroy(display);
    assert(rmdir(directory) == 0);
    return 0;
}
