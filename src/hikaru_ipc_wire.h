#ifndef HIKARU_IPC_WIRE_H
#define HIKARU_IPC_WIRE_H

/* Includes room for a terminating NUL. One complete bounded snapshot per
 * request; worst-case percent-encoded titles and all 1024 surfaces fit. */
#define HIKARU_IPC_REPLY_CAPACITY (512 * 1024)
#define HIKARU_CTL_TIMEOUT_MS 3000

#endif
