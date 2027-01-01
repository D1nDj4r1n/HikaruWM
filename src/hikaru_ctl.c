/* hikaructl: a small client of the local socket. It prints replies. It does
 * not contain compositor policy. See docs/ARC/INTERN-READING.md section 9.
 */

#include <errno.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "hikaru_ipc_wire.h"

static int64_t now_ms(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        return -1;
    }
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static bool wait_ready(int fd, short events, int64_t deadline) {
    for (;;) {
        const int64_t now = now_ms();
        if (now < 0) return false;
        if (now >= deadline) {
            errno = ETIMEDOUT;
            return false;
        }
        struct pollfd peer = { .fd = fd, .events = events };
        const int ready = poll(&peer, 1, (int)(deadline - now));
        if (ready < 0 && errno == EINTR) continue;
        if (ready == 0) errno = ETIMEDOUT;
        if (ready <= 0) return false;
        if (peer.revents & POLLNVAL) {
            errno = EBADF;
            return false;
        }
        /* recv must drain bytes before EOF even when POLLHUP is present. */
        if (peer.revents & (events | POLLHUP | POLLERR)) return true;
    }
}

/* A final OK line completes a snapshot; ERR is a single-line response. Validate
 * the entire bounded frame before exposing any bytes to the caller's terminal. */
static int reply_status(const char *reply, size_t size) {
    if (size == 0 || reply[size - 1] != '\n') return -1;
    size_t start = 0;
    for (size_t index = 0; index < size; ++index) {
        const unsigned char ch = (unsigned char)reply[index];
        if (ch != '\n') {
            if (ch < ' ' || ch >= 0x7f) return -1;
            continue;
        }
        const size_t length = index - start;
        if (length == 0) return -1;
        const bool ok = length >= 2 && memcmp(reply + start, "OK", 2) == 0 &&
            (length == 2 || reply[start + 2] == ' ');
        const bool error = length >= 4 && memcmp(reply + start, "ERR ", 4) == 0;
        if (ok || error) {
            if (index + 1 != size || (error && start != 0)) return -1;
            return error ? 1 : 0;
        }
        start = index + 1;
    }
    return -1;
}

/* subscribe: the first line ("OK subscribed" or "ERR ...") within the
 * deadline, then every line as it comes, without a deadline, until Hikaru
 * closes the connection. Each line is flushed, so a pipe reader sees it at
 * once. 0 when the subscription ran, 1 otherwise. */
static int stream_lines(int fd, int64_t deadline) {
    char line[256];
    size_t used = 0;
    bool first = true;
    for (;;) {
        if (first) {
            if (!wait_ready(fd, POLLIN, deadline)) {
                perror("hikaructl: reply wait");
                return 1;
            }
        } else {
            struct pollfd entry = { .fd = fd, .events = POLLIN };
            if (poll(&entry, 1, -1) < 0) {
                if (errno == EINTR) {
                    continue;
                }
                perror("hikaructl: poll");
                return 1;
            }
        }
        char byte;
        const ssize_t bytes = recv(fd, &byte, 1, 0);
        if (bytes < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
            continue;
        }
        if (bytes <= 0) {
            if (bytes < 0) {
                perror("hikaructl: recv");
            }
            return first ? 1 : 0;
        }
        if (byte != '\n' && (byte < ' ' || byte == 0x7f || used + 1 >= sizeof(line))) {
            fprintf(stderr, "hikaructl: invalid stream line\n");
            return 1;
        }
        if (byte != '\n') {
            line[used++] = byte;
            continue;
        }
        line[used] = '\0';
        used = 0;
        if (first) {
            first = false;
            if (strncmp(line, "OK", 2) != 0) {
                fprintf(stderr, "hikaructl: %s\n", line);
                return 1;
            }
        }
        if (printf("%s\n", line) < 0 || fflush(stdout) != 0) {
            return 1;
        }
    }
}

static int usage(void) {
    puts("Usage: hikaructl [--socket PATH] [--redact] COMMAND [ARG...]\n"
         "Inspect:  state outputs modes views focus workspaces sheets groups marks\n"
         "          subscribe (prints \"changed\" on every change until Hikaru exits)\n"
         "          clients surfaces jails input renderer damage security\n"
         "Control:  lock reload\n"
         "          output-disable ID output-enable ID\n"
         "          output-power off|on\n"
         "          action ACTION [ARG]\n"
         "Actions:  close focus-next focus-previous focus-left focus-down focus-up focus-right\n"
         "          move-left move-down move-up move-right focus-view ID\n"
         "          sheet N workspace N move-sheet N move-workspace N\n"
         "          move-output-next move-output-previous\n"
         "          focus-output-next focus-output-previous focus-urgent focus-back workspace-back\n"
         "          mark-set L mark-jump L mark-clear L group-assign L group-toggle [L]\n"
         "          group-next group-only group-consume sheet-next sheet-previous\n"
         "          workspace-next workspace-previous\n"
         "          layout-cycle layout-split layout-stack layout-full layout-grid layout-scroll\n"
         "          toggle-float maximize fullscreen minimize\n"
         "          terminal stop\n"
         "Bind names such as sheet-2 are also accepted. Mutations use Core actions.\n"
         "--redact hides names, titles and app IDs in inspection replies.\n"
         "Strings use percent-encoded ASCII. Network deadline: 3 seconds.");
    return 0;
}

int main(int argc, char **argv) {
    const char *path = NULL;
    bool redact = false;
    char assembled[256];
    assembled[0] = '\0';
    size_t used = 0;
    for (int index = 1; index < argc; ++index) {
        if (strcmp(argv[index], "--help") == 0) {
            return usage();
        }
        if (strcmp(argv[index], "--version") == 0) {
            puts("hikaructl " HIKARU_VERSION);
            return 0;
        }
        if (strcmp(argv[index], "--socket") == 0 && index + 1 < argc) {
            path = argv[++index];
            continue;
        }
        if (strcmp(argv[index], "--redact") == 0) {
            redact = true;
            continue;
        }
        if (argv[index][0] == '-') {
            fprintf(stderr, "hikaructl: unknown arguments; use --help\n");
            return 1;
        }
        const size_t length = strlen(argv[index]);
        if (length == 0 || used + (used > 0 ? 1 : 0) + length >= sizeof(assembled)) {
            fprintf(stderr, "hikaructl: command too long\n");
            return 1;
        }
        if (used > 0) {
            assembled[used++] = ' ';
        }
        memcpy(assembled + used, argv[index], length + 1);
        used += length;
    }
    if (assembled[0] == '\0') {
        return usage();
    }
    if (redact) {
        if (used + 9 >= sizeof(assembled)) {
            fprintf(stderr, "hikaructl: command too long\n");
            return 1;
        }
        memmove(assembled + 9, assembled, used + 1);
        memcpy(assembled, "redacted ", 9);
        used += 9;
    }
    const char *command = assembled;
    char generated[256];
    if (path == NULL) {
        const char *runtime = getenv("XDG_RUNTIME_DIR");
        const char *display = getenv("WAYLAND_DISPLAY");
        if (runtime == NULL || display == NULL) {
            fprintf(stderr, "hikaructl: XDG_RUNTIME_DIR and WAYLAND_DISPLAY are required\n");
            return 1;
        }
        if (snprintf(generated, sizeof(generated), "%s/hikaru-%s.sock", runtime, display) >= (int)sizeof(generated)) {
            fprintf(stderr, "hikaructl: control socket path is too long\n");
            return 1;
        }
        path = generated;
    }
    const int64_t started = now_ms();
    if (started < 0) {
        perror("hikaructl: clock");
        return 1;
    }
    const int64_t deadline = started + HIKARU_CTL_TIMEOUT_MS;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        perror("hikaructl: socket");
        return 1;
    }
    struct sockaddr_un address = { .sun_family = AF_UNIX };
    if (strlen(path) >= sizeof(address.sun_path)) {
        fprintf(stderr, "hikaructl: control socket path is too long: %s\n", path);
        close(fd);
        return 1;
    }
    memcpy(address.sun_path, path, strlen(path) + 1);
    if (connect(fd, (struct sockaddr *)&address, sizeof(address)) != 0) {
        fprintf(stderr, "hikaructl: cannot connect to %s: %s\n", path, strerror(errno));
        close(fd);
        return 1;
    }
    size_t sent = 0;
    while (sent < used) {
        if (!wait_ready(fd, POLLOUT, deadline)) {
            perror("hikaructl: send wait");
            close(fd);
            return 1;
        }
        const ssize_t bytes = send(fd, command + sent, used - sent, MSG_NOSIGNAL);
        if (bytes < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
            continue;
        }
        if (bytes <= 0) {
            perror("hikaructl: send");
            close(fd);
            return 1;
        }
        sent += (size_t)bytes;
    }
    if (shutdown(fd, SHUT_WR) != 0) {
        perror("hikaructl: shutdown");
        close(fd);
        return 1;
    }
    if (strcmp(assembled, "subscribe") == 0 || strcmp(assembled, "redacted subscribe") == 0) {
        const int streamed = stream_lines(fd, deadline);
        close(fd);
        return streamed;
    }
    char *buffer = malloc(HIKARU_IPC_REPLY_CAPACITY);
    if (buffer == NULL) {
        close(fd);
        return 1;
    }
    size_t received = 0;
    int status = 1;
    for (;;) {
        if (!wait_ready(fd, POLLIN, deadline)) {
            perror("hikaructl: reply wait");
            break;
        }
        const ssize_t bytes = recv(fd, buffer + received, HIKARU_IPC_REPLY_CAPACITY - received, 0);
        if (bytes < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
            continue;
        }
        if (bytes < 0) {
            perror("hikaructl: recv");
            break;
        }
        if (bytes == 0) {
            const int parsed = reply_status(buffer, received);
            if (parsed < 0) {
                fprintf(stderr, "hikaructl: invalid or incomplete reply\n");
            } else if (fwrite(buffer, 1, received, stdout) == received && fflush(stdout) == 0) {
                status = parsed;
            }
            break;
        }
        received += (size_t)bytes;
        if (received >= HIKARU_IPC_REPLY_CAPACITY) {
            fprintf(stderr, "hikaructl: reply too large\n");
            break;
        }
    }
    free(buffer);
    close(fd);
    return status;
}
