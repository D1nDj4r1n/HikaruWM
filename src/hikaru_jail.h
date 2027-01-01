/* One restricted Wayland socket for each jail in the configuration. */
#ifndef HIKARU_JAIL_H
#define HIKARU_JAIL_H

#include "hikaru_shell.h"

#include <stdbool.h>
#include <stddef.h>
#include <sys/un.h>

struct hikaru_jail_adapter;

struct hikaru_jail_socket {
    struct hikaru_jail_adapter *adapter;
    /* Empty for a free entry. */
    char name[HIKARU_NAME_LEN];
    char path[sizeof(((struct sockaddr_un *)0)->sun_path)];
    int fd;
    struct wl_event_source *source;
};

struct hikaru_jail_adapter {
    struct hikaru_shell_adapter *shell;
    struct hikaru_jail_socket sockets[HIKARU_MAX_JAILS];
    /* Held while this session has the sockets; a second one gets none. */
    int lock_fd;
};

/* The directory that is to be mounted into the jail of this name. It holds
 * the socket "wayland-0" and nothing else, and stays the same across logins:
 * $XDG_STATE_HOME/hikaru/jails/NAME, below ~/.local/state unless set. NULL
 * for the one that holds them all. */
bool hikaru_jail_directory(const char *name, char *path, size_t size);

void hikaru_jails_init(struct hikaru_jail_adapter *adapter, struct hikaru_shell_adapter *shell);
/* Opens and closes sockets until they are those of Core's jails. One that
 * cannot be opened is logged; the session goes on without it. */
void hikaru_jails_follow(struct hikaru_jail_adapter *adapter);
/* Where a jail's socket is, or NULL when it has none. */
const char *hikaru_jails_path(const struct hikaru_jail_adapter *adapter, const char *name);
void hikaru_jails_finish(struct hikaru_jail_adapter *adapter);

#endif
