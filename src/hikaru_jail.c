/* A Wayland socket for each jail (ADR 0031). Its clients see only what an
 * application needs (jail_may_see in hikaru_shell.c), and their windows have a
 * frame in the color of the jail.
 *
 * Each socket is alone in a directory, so that this directory can be mounted
 * into the jail and nothing else comes with it: not the session's own Wayland
 * socket, not the control socket. Everybody in the jail may connect, whatever
 * their uid there. On this side nobody else gets that far, because the
 * directory above is closed.
 *
 * The jail may be hostile and, where it can write to the mount, change what
 * is in there. So nothing in it is opened, followed, or trusted: the socket
 * is removed and made anew. */
#define _GNU_SOURCE
#include "hikaru_jail.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wayland-server-core.h>

/* Connections taken in one go, before the rest of the session gets its turn. */
#define HIKARU_JAIL_ACCEPT_MAX 8

bool hikaru_jail_directory(const char *name, char *path, size_t size) {
    const char *state = getenv("XDG_STATE_HOME");
    const char *home = getenv("HOME");
    int written = -1;
    if (state != NULL && state[0] == '/') {
        written = snprintf(path, size, "%s/hikaru/jails%s%s", state, name != NULL ? "/" : "",
            name != NULL ? name : "");
    } else if (home != NULL && home[0] == '/') {
        written = snprintf(path, size, "%s/.local/state/hikaru/jails%s%s", home, name != NULL ? "/" : "",
            name != NULL ? name : "");
    }
    return written > 0 && (size_t)written < size;
}

/* Creates a directory, and what is missing above it for this user alone. */
static bool make_directory(const char *path, mode_t mode) {
    char part[4096];
    const size_t length = strlen(path);
    if (length >= sizeof(part)) {
        return false;
    }
    memcpy(part, path, length + 1);
    for (char *slash = strchr(part + 1, '/'); slash != NULL; slash = strchr(slash + 1, '/')) {
        *slash = '\0';
        if (mkdir(part, 0700) != 0 && errno != EEXIST) {
            return false;
        }
        *slash = '/';
    }
    return mkdir(part, mode) == 0 || errno == EEXIST;
}

/* A directory of ours, not a link to one, without these permissions. */
static bool is_our_directory(const char *path, mode_t forbidden) {
    struct stat metadata;
    return lstat(path, &metadata) == 0 && S_ISDIR(metadata.st_mode) && metadata.st_uid == geteuid() &&
        (metadata.st_mode & forbidden) == 0;
}

static int handle_connection(int fd, uint32_t mask, void *data) {
    struct hikaru_jail_socket *entry = data;
    struct hikaru_shell_adapter *shell = entry->adapter->shell;
    (void)mask;
    for (int count = 0; count < HIKARU_JAIL_ACCEPT_MAX; ++count) {
        const int client = accept4(fd, NULL, NULL, SOCK_CLOEXEC);
        if (client < 0) {
            break;
        }
        /* handle_new_client in the shell runs within this call. */
        shell->connecting_jail = entry->name;
        if (wl_client_create(shell->display, client) == NULL) {
            close(client);
        }
        shell->connecting_jail = NULL;
    }
    return 0;
}

static void close_socket(struct hikaru_jail_socket *entry) {
    if (entry->source != NULL) {
        wl_event_source_remove(entry->source);
    }
    if (entry->fd >= 0) {
        close(entry->fd);
    }
    if (entry->path[0] != '\0') {
        unlink(entry->path);
    }
    *entry = (struct hikaru_jail_socket){ .adapter = entry->adapter, .fd = -1 };
}

/* The sockets are always in the same place, so one session has them all.
 * False when that is another one, or the place is not ours alone. */
static bool own_the_place(struct hikaru_jail_adapter *adapter) {
    if (adapter->lock_fd >= 0) {
        return true;
    }
    char path[4096];
    if (!hikaru_jail_directory(NULL, path, sizeof(path) - sizeof("/.lock")) || !make_directory(path, 0700) ||
        !is_our_directory(path, 0077)) {
        fprintf(stderr, "Hikaru: no sockets for jails: %s must be yours, with mode 700\n", path);
        return false;
    }
    strcat(path, "/.lock");
    const int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    struct flock whole = { .l_type = F_WRLCK, .l_whence = SEEK_SET };
    if (fd < 0 || fcntl(fd, F_SETLK, &whole) != 0) {
        fprintf(stderr, "Hikaru: no sockets for jails: another session has them\n");
        if (fd >= 0) {
            close(fd);
        }
        return false;
    }
    adapter->lock_fd = fd;
    return true;
}

/* NULL, or why there is none. */
static const char *open_socket(struct hikaru_jail_socket *entry) {
    char directory[4096];
    struct sockaddr_un address = { .sun_family = AF_UNIX };
    if (!hikaru_jail_directory(entry->name, directory, sizeof(directory))) {
        return "HOME is not set";
    }
    const int length = snprintf(address.sun_path, sizeof(address.sun_path), "%s/wayland-0", directory);
    if (length <= 0 || (size_t)length >= sizeof(address.sun_path)) {
        return "its path is too long for a socket";
    }
    /* What is made here is for every uid in the jail, whatever ours masks. */
    const mode_t mask = umask(0);
    const char *problem = NULL;
    if (!make_directory(directory, 0755) || !is_our_directory(directory, 0022)) {
        problem = "its directory must be yours, and nobody else may write to it";
    } else if (unlink(address.sun_path) != 0 && errno != ENOENT) {
        problem = strerror(errno);
    } else {
        entry->fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        if (entry->fd < 0 || bind(entry->fd, (struct sockaddr *)&address, sizeof(address)) != 0) {
            problem = strerror(errno);
        } else {
            memcpy(entry->path, address.sun_path, sizeof(entry->path));
            problem = listen(entry->fd, 32) != 0 ? strerror(errno) : NULL;
        }
    }
    umask(mask);
    if (problem != NULL) {
        return problem;
    }
    entry->source = wl_event_loop_add_fd(wl_display_get_event_loop(entry->adapter->shell->display), entry->fd,
        WL_EVENT_READABLE, handle_connection, entry);
    return entry->source != NULL ? NULL : "out of memory";
}

static bool is_configured(const hikaru_state *core, const char *name) {
    for (int index = 0; index < core->jail_count; ++index) {
        if (strcmp(core->jails[index].name, name) == 0) {
            return true;
        }
    }
    return false;
}

void hikaru_jails_init(struct hikaru_jail_adapter *adapter, struct hikaru_shell_adapter *shell) {
    *adapter = (struct hikaru_jail_adapter){ .shell = shell, .lock_fd = -1 };
    for (int index = 0; index < HIKARU_MAX_JAILS; ++index) {
        adapter->sockets[index] = (struct hikaru_jail_socket){ .adapter = adapter, .fd = -1 };
    }
}

void hikaru_jails_follow(struct hikaru_jail_adapter *adapter) {
    const hikaru_state *core = adapter->shell->core;
    for (int index = 0; index < HIKARU_MAX_JAILS; ++index) {
        struct hikaru_jail_socket *entry = &adapter->sockets[index];
        if (entry->name[0] != '\0' && !is_configured(core, entry->name)) {
            fprintf(stderr, "Hikaru: jail %s has no socket any more\n", entry->name);
            close_socket(entry);
        }
    }
    for (int index = 0; index < core->jail_count; ++index) {
        const char *name = core->jails[index].name;
        if (hikaru_jails_path(adapter, name) != NULL) {
            continue;
        }
        if (!own_the_place(adapter)) {
            return;
        }
        /* There is one: every other entry is for another configured jail. */
        int unused = 0;
        while (adapter->sockets[unused].name[0] != '\0') {
            unused += 1;
        }
        struct hikaru_jail_socket *entry = &adapter->sockets[unused];
        snprintf(entry->name, sizeof(entry->name), "%s", name);
        const char *problem = open_socket(entry);
        if (problem != NULL) {
            fprintf(stderr, "Hikaru: no socket for jail %s: %s\n", name, problem);
            close_socket(entry);
        } else {
            fprintf(stderr, "Hikaru: jail %s has the socket %s\n", name, entry->path);
        }
    }
}

const char *hikaru_jails_path(const struct hikaru_jail_adapter *adapter, const char *name) {
    for (int index = 0; adapter != NULL && index < HIKARU_MAX_JAILS; ++index) {
        const struct hikaru_jail_socket *entry = &adapter->sockets[index];
        if (entry->source != NULL && strcmp(entry->name, name) == 0) {
            return entry->path;
        }
    }
    return NULL;
}

void hikaru_jails_finish(struct hikaru_jail_adapter *adapter) {
    for (int index = 0; index < HIKARU_MAX_JAILS; ++index) {
        close_socket(&adapter->sockets[index]);
    }
    if (adapter->lock_fd >= 0) {
        close(adapter->lock_fd);
        adapter->lock_fd = -1;
    }
}
