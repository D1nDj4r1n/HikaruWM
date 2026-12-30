/* Who is at the other end of a Unix socket, by the kernel's word. */
#ifndef HIKARU_PEER_H
#define HIKARU_PEER_H

#include "hikaru_core.h"

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

/* The user and process that connected. pid is 0 where the system cannot name
 * the process. False when it does not say who that was. */
bool hikaru_peer_credentials(int fd, uid_t *uid, pid_t *pid);

/* Whether that process runs where Hikaru runs. In a jail, jail gets the name
 * the host knows it by, or an empty string when the kernel keeps it to
 * itself. Only FreeBSD has jails; elsewhere a process that can be named is
 * taken for one from here, containers included. Ask when it connects: later
 * the process may be gone, and its pid another's. */
enum hikaru_peer_place hikaru_peer_place(pid_t pid, char jail[HIKARU_NAME_LEN]);

#endif
