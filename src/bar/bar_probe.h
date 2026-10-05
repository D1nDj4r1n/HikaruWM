#ifndef HIKARU_BAR_PROBE_H
#define HIKARU_BAR_PROBE_H

#include "bar.h"

#include <stdbool.h>
#include <sys/types.h>

/* A tool run without a shell, its standard output collected without
 * blocking the bar. */
struct bar_probe {
    pid_t pid;
    int fd;              /* read end of its stdout, or -1 */
    char output[8192];
    size_t used;
    long long deadline_ms;
};

void bar_probe_init(struct bar_probe *probe);
/* Starts argv[0] (found on PATH) unless one is already running. */
bool bar_probe_start(struct bar_probe *probe, char *const argv[], long long now_ms);
/* Reads what is available. True once the tool exited (or was killed at its
 * deadline); output then holds its NUL-terminated stdout. */
bool bar_probe_read(struct bar_probe *probe, long long now_ms);
void bar_probe_stop(struct bar_probe *probe);

/* The link type and IPv4 address of interface iface (getifaddrs). */
void bar_link_of(const char *iface, enum bar_link *link, char *address, size_t size);

/* Linux: the default route's interface from /proc/net/route. Elsewhere
 * false; the caller asks route(8) through a probe. */
bool bar_default_interface_direct(char *iface, size_t size);

long long bar_now_ms(void);

#endif
