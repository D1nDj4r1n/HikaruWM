/* Deterministic CLI transport faults; no socket syscalls or Wayland needed.
 * The separate test_ctl.py exercises actual Unix streams on supported hosts. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

int test_socket(int domain, int type, int protocol);
int test_connect(int fd, const struct sockaddr *address, socklen_t length);
ssize_t test_send(int fd, const void *buffer, size_t length, int flags);
int test_shutdown(int fd, int how);
ssize_t test_recv(int fd, void *buffer, size_t length, int flags);
int test_close(int fd);
int test_poll(struct pollfd *fds, nfds_t count, int timeout);

#define poll test_poll
#define socket test_socket
#define connect test_connect
#define send test_send
#define shutdown test_shutdown
#define recv test_recv
#define close test_close
#define main hikaru_ctl_main
#include "../src/hikaru_ctl.c"
#undef main
#undef socket
#undef connect
#undef send
#undef shutdown
#undef recv
#undef close
#undef poll

#include <assert.h>

static const char *response;
static size_t response_offset, request_offset;
static size_t chunk;
static int interrupt_send, interrupt_recv, interrupt_poll;

int test_poll(struct pollfd *fds, nfds_t count, int timeout) {
    assert(count == 1 && fds[0].fd == 123);
    assert(timeout > 0 && timeout <= HIKARU_CTL_TIMEOUT_MS);
    if (interrupt_poll) {
        interrupt_poll = 0;
        errno = EINTR;
        return -1;
    }
    fds[0].revents = fds[0].events;
    return 1;
}

int test_socket(int domain, int type, int protocol) {
    assert(domain == AF_UNIX && type == (SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC) && protocol == 0);
    return 123;
}

int test_connect(int fd, const struct sockaddr *address, socklen_t length) {
    assert(fd == 123 && address->sa_family == AF_UNIX && length == sizeof(struct sockaddr_un));
    return 0;
}

ssize_t test_send(int fd, const void *buffer, size_t length, int flags) {
    assert(fd == 123);
    (void)flags;
    if (interrupt_send) {
        interrupt_send = 0;
        errno = EINTR;
        return -1;
    }
    /* A successful send may transfer only one byte. */
    assert(length == strlen("state") - request_offset);
    assert(memcmp(buffer, (const char *)"state" + request_offset, length) == 0);
    request_offset += 1;
    return 1;
}

int test_shutdown(int fd, int how) {
    assert(fd == 123 && how == SHUT_WR);
    return 0;
}

ssize_t test_recv(int fd, void *buffer, size_t length, int flags) {
    assert(fd == 123 && flags == 0);
    if (interrupt_recv) {
        interrupt_recv = 0;
        errno = EINTR;
        return -1;
    }
    size_t count = strlen(response) - response_offset;
    if (count > chunk) count = chunk;
    if (count > length) count = length;
    memcpy(buffer, response + response_offset, count);
    response_offset += count;
    return (ssize_t)count;
}

int test_close(int fd) {
    assert(fd == 123);
    return 0;
}

static void check(const char *reply, int expected, size_t size, int interrupt) {
    response = reply;
    response_offset = request_offset = 0;
    chunk = size;
    interrupt_send = interrupt_recv = interrupt_poll = interrupt;
    char *args[] = { "hikaructl", "--socket", "/unused-test.sock", "state", NULL };
    assert(hikaru_ctl_main(4, args) == expected);
    assert(request_offset == strlen("state"));
}

int main(void) {
    check("ERR rejected\n", 1, 1, 0);
    check("", 1, 1, 0);
    check("name=Hikaru\nO", 1, 1, 0);
    check("ERR rejected\n", 1, 8192, 0);
    check("name=Hikaru\nOK\n", 0, 1, 0);
    check("OK reload-applied\n", 0, 8192, 1);
    check("name=Hikaru\n", 1, 1, 0);
    check("OKAY\n", 1, 1, 0);
    check("OK\nextra\n", 1, 8192, 0);
    check("name=Hikaru\nERR rejected\n", 1, 1, 0);
    check("name=\033[2J\nOK\n", 1, 1, 0);
    assert(reply_status("data=\0x\nOK\n", sizeof("data=\0x\nOK\n") - 1) == -1);
    assert(reply_status("data=\x9b\nOK\n", sizeof("data=\x9b\nOK\n") - 1) == -1);
    return 0;
}
