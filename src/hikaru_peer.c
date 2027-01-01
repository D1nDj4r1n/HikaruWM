/* The kernel's view of who connected. It does not trust the peer, and neither
 * does this file: nothing here comes from what the peer sent. */
#define _GNU_SOURCE
#include "hikaru_peer.h"

#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>

#if defined(__FreeBSD__)
#include <sys/param.h>
#include <sys/jail.h>
#include <sys/sysctl.h>
#include <sys/ucred.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <sys/user.h>

bool hikaru_peer_credentials(int fd, uid_t *uid, pid_t *pid) {
    struct xucred credentials;
    socklen_t size = sizeof(credentials);
    if (getsockopt(fd, SOL_LOCAL, LOCAL_PEERCRED, &credentials, &size) != 0 ||
        credentials.cr_version != XUCRED_VERSION) {
        return false;
    }
    *uid = credentials.cr_uid;
    *pid = credentials.cr_pid;
    return true;
}

static void name_of_jail(int id, char name[HIKARU_NAME_LEN]) {
    char full[MAXHOSTNAMELEN] = "";
    struct iovec parameters[] = {
        { .iov_base = __DECONST(char *, "jid"), .iov_len = sizeof("jid") },
        { .iov_base = &id, .iov_len = sizeof(id) },
        { .iov_base = __DECONST(char *, "name"), .iov_len = sizeof("name") },
        { .iov_base = full, .iov_len = sizeof(full) }
    };
    if (jail_get(parameters, sizeof(parameters) / sizeof(parameters[0]), 0) == id) {
        snprintf(name, HIKARU_NAME_LEN, "%.*s", HIKARU_NAME_LEN - 1, full);
    }
}

enum hikaru_peer_place hikaru_peer_place(pid_t pid, char jail[HIKARU_NAME_LEN]) {
    jail[0] = '\0';
    int query[] = { CTL_KERN, KERN_PROC, KERN_PROC_PID, (int)pid };
    struct kinfo_proc process;
    size_t size = sizeof(process);
    /* With security.bsd.see_jail_proc=0, which the installer offers, this
     * fails for every process in a jail. */
    if (pid <= 0 || sysctl(query, sizeof(query) / sizeof(query[0]), &process, &size, NULL, 0) != 0 ||
        size != sizeof(process) || process.ki_pid != pid) {
        return HIKARU_PEER_HIDDEN;
    }
    /* 0 for a process in the same jail as Hikaru, or in none like it. */
    if (process.ki_jid == 0) {
        return HIKARU_PEER_HERE;
    }
    name_of_jail(process.ki_jid, jail);
    return HIKARU_PEER_JAILED;
}

#else

bool hikaru_peer_credentials(int fd, uid_t *uid, pid_t *pid) {
#if defined(__linux__)
    struct ucred credentials;
    socklen_t size = sizeof(credentials);
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &credentials, &size) != 0 || size < sizeof(credentials)) {
        return false;
    }
    *uid = credentials.uid;
    *pid = credentials.pid;
    return true;
#else
    gid_t gid;
    *pid = 0;
    return getpeereid(fd, uid, &gid) == 0;
#endif
}

enum hikaru_peer_place hikaru_peer_place(pid_t pid, char jail[HIKARU_NAME_LEN]) {
    jail[0] = '\0';
#if defined(__linux__)
    /* 0: in a pid namespace that is neither ours nor below it. */
    return pid > 0 ? HIKARU_PEER_HERE : HIKARU_PEER_HIDDEN;
#else
    (void)pid;
    return HIKARU_PEER_HERE;
#endif
}

#endif
