#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static int usage(void) {
    puts("Usage: hikaructl [--socket PATH] COMMAND [ARG...]\n"
         "Inspect:  state outputs views focus workspaces sheets groups marks\n"
         "          clients surfaces input renderer damage security\n"
         "Control:  lock reload\n"
         "          output-disable ID output-enable ID\n"
         "          action ACTION [ARG]\n"
         "Actions:  close focus-next focus-previous focus-view ID\n"
         "          sheet N workspace N move-sheet N move-workspace N\n"
         "          move-output-next move-output-previous\n"
         "          mark-set L mark-jump L mark-clear L group-assign L group-toggle [L]\n"
         "          layout-cycle toggle-float maximize fullscreen minimize\n"
         "          terminal stop\n"
         "Bind names such as sheet-2 are also accepted. Mutations use Core actions.");
    return 0;
}

int main(int argc, char **argv) {
    const char *path = NULL;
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
            return 1;
        }
        path = generated;
    }
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("hikaructl: socket");
        return 1;
    }
    struct sockaddr_un address = { .sun_family = AF_UNIX };
    if (strlen(path) >= sizeof(address.sun_path)) {
        close(fd);
        return 1;
    }
    memcpy(address.sun_path, path, strlen(path) + 1);
    if (connect(fd, (struct sockaddr *)&address, sizeof(address)) != 0) {
        fprintf(stderr, "hikaructl: cannot connect to %s: %s\n", path, strerror(errno));
        close(fd);
        return 1;
    }
    if (send(fd, command, strlen(command), 0) < 0) {
        perror("hikaructl: send");
        close(fd);
        return 1;
    }
    shutdown(fd, SHUT_WR);
    char buffer[8192];
    ssize_t bytes;
    int status = 0;
    int first = 1;
    while ((bytes = recv(fd, buffer, sizeof(buffer), 0)) > 0) {
        if (first) {
            if (bytes >= 3 && memcmp(buffer, "ERR", 3) == 0) {
                status = 1;
            }
            first = 0;
        }
        if (fwrite(buffer, 1, (size_t)bytes, stdout) != (size_t)bytes) {
            close(fd);
            return 1;
        }
    }
    close(fd);
    if (bytes < 0) {
        return 1;
    }
    return status;
}
