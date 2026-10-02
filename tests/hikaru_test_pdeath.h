/* Ask the kernel to kill this process when its parent dies.
 * Linux: prctl(PR_SET_PDEATHSIG). FreeBSD: procctl(PROC_PDEATHSIG_CTL).
 * The tests use it so a crashed parent does not leave client processes behind.
 * The function returns non-zero when the request was accepted.
 */
#ifndef HIKARU_TEST_PDEATH_H
#define HIKARU_TEST_PDEATH_H

#include <signal.h>

#if defined(__linux__)
#include <sys/prctl.h>
static inline int hikaru_test_arm_parent_death(void) {
    return prctl(PR_SET_PDEATHSIG, SIGKILL) == 0;
}
#elif defined(__FreeBSD__)
#include <sys/procctl.h>
static inline int hikaru_test_arm_parent_death(void) {
    int signal_number = SIGKILL;
    return procctl(P_PID, 0, PROC_PDEATHSIG_CTL, &signal_number) == 0;
}
#else
static inline int hikaru_test_arm_parent_death(void) {
    return 0;
}
#endif

#endif
