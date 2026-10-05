/* Network and ZFS facts for the bar. getifaddrs for addresses; route(8) on
 * FreeBSD and /proc/net/route on Linux for the default route; zpool(8) for
 * pools. Tools run through posix_spawnp without a shell, with a deadline,
 * read through a pipe that the bar's poll loop watches: a hung pool never
 * freezes the bar. */
#define _DEFAULT_SOURCE
#include "bar_probe.h"

#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

long long bar_now_ms(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (long long)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

void bar_probe_init(struct bar_probe *probe) {
    *probe = (struct bar_probe){ .pid = -1, .fd = -1 };
}

bool bar_probe_start(struct bar_probe *probe, char *const argv[], long long now_ms) {
    if (probe->pid > 0) {
        return false;
    }
    int pipe_fds[2];
    if (pipe(pipe_fds) != 0) {
        return false;
    }
    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions) != 0) {
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        return false;
    }
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&actions, pipe_fds[1], STDOUT_FILENO);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addclose(&actions, pipe_fds[0]);
    posix_spawn_file_actions_addclose(&actions, pipe_fds[1]);
    pid_t pid = -1;
    const int error = posix_spawnp(&pid, argv[0], &actions, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    close(pipe_fds[1]);
    if (error != 0) {
        close(pipe_fds[0]);
        return false;
    }
    fcntl(pipe_fds[0], F_SETFL, fcntl(pipe_fds[0], F_GETFL) | O_NONBLOCK);
    fcntl(pipe_fds[0], F_SETFD, FD_CLOEXEC);
    probe->pid = pid;
    probe->fd = pipe_fds[0];
    probe->used = 0;
    probe->output[0] = '\0';
    probe->deadline_ms = now_ms + 5000;
    return true;
}

void bar_probe_stop(struct bar_probe *probe) {
    if (probe->fd >= 0) {
        close(probe->fd);
        probe->fd = -1;
    }
    if (probe->pid > 0) {
        kill(probe->pid, SIGKILL);
        while (waitpid(probe->pid, NULL, 0) < 0 && errno == EINTR) {
        }
        probe->pid = -1;
    }
}

bool bar_probe_read(struct bar_probe *probe, long long now_ms) {
    if (probe->pid <= 0) {
        return false;
    }
    for (;;) {
        if (probe->used + 1 >= sizeof(probe->output)) {
            break;
        }
        const ssize_t bytes = read(probe->fd, probe->output + probe->used,
            sizeof(probe->output) - 1 - probe->used);
        if (bytes > 0) {
            probe->used += (size_t)bytes;
            continue;
        }
        if (bytes < 0 && errno == EINTR) {
            continue;
        }
        if (bytes < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            if (now_ms < probe->deadline_ms) {
                probe->output[probe->used] = '\0';
                return false;
            }
        }
        break;
    }
    probe->output[probe->used] = '\0';
    /* EOF, a full buffer, or the deadline: the result is what was read. */
    close(probe->fd);
    probe->fd = -1;
    if (waitpid(probe->pid, NULL, WNOHANG) == 0) {
        kill(probe->pid, SIGKILL);
        while (waitpid(probe->pid, NULL, 0) < 0 && errno == EINTR) {
        }
    }
    probe->pid = -1;
    return true;
}

static bool is_wireless(const char *iface) {
#ifdef __linux__
    char path[128];
    struct stat info;
    snprintf(path, sizeof(path), "/sys/class/net/%s/wireless", iface);
    return stat(path, &info) == 0;
#else
    /* FreeBSD names every 802.11 interface wlanN. */
    return strncmp(iface, "wlan", 4) == 0;
#endif
}

void bar_link_of(const char *iface, enum bar_link *link, char *address, size_t size) {
    *link = BAR_LINK_OFFLINE;
    address[0] = '\0';
    if (iface == NULL || iface[0] == '\0') {
        return;
    }
    struct ifaddrs *list = NULL;
    if (getifaddrs(&list) != 0) {
        return;
    }
    bool running = false;
    for (struct ifaddrs *entry = list; entry != NULL; entry = entry->ifa_next) {
        if (entry->ifa_name == NULL || strcmp(entry->ifa_name, iface) != 0) {
            continue;
        }
        if ((entry->ifa_flags & IFF_UP) && (entry->ifa_flags & IFF_RUNNING)) {
            running = true;
        }
        if (entry->ifa_addr != NULL && entry->ifa_addr->sa_family == AF_INET && address[0] == '\0') {
            const struct sockaddr_in *inet = (const struct sockaddr_in *)(const void *)entry->ifa_addr;
            if (inet_ntop(AF_INET, &inet->sin_addr, address, (socklen_t)size) == NULL) {
                address[0] = '\0';
            }
        }
    }
    freeifaddrs(list);
    if (running && address[0] != '\0') {
        *link = is_wireless(iface) ? BAR_LINK_WIFI : BAR_LINK_ETHERNET;
    } else {
        address[0] = '\0';
    }
}

bool bar_default_interface_direct(char *iface, size_t size) {
#ifdef __linux__
    iface[0] = '\0';
    FILE *file = fopen("/proc/net/route", "r");
    if (file == NULL) {
        return true;
    }
    char text[8192];
    const size_t read_bytes = fread(text, 1, sizeof(text) - 1, file);
    fclose(file);
    text[read_bytes] = '\0';
    bar_proc_route_interface(text, iface, size);
    return true;
#else
    (void)iface;
    (void)size;
    return false;
#endif
}
