#include "hikaru_logind.h"

#include <assert.h>
#include <wayland-server-core.h>

static int lock_requests;

static void request_lock(void *userdata) {
    (void)userdata;
    lock_requests += 1;
}

int main(void) {
    struct wl_display *display = wl_display_create();
    struct hikaru_logind logind;
    assert(display != NULL);
    lock_requests = 0;
    assert(hikaru_logind_init(&logind, display, request_lock, NULL));
    assert(logind.inhibit_fd == -1 || logind.inhibit_fd >= 0);
    hikaru_logind_sync(&logind, HIKARU_LOCK_NORMAL);
    hikaru_logind_sync(&logind, HIKARU_LOCK_LOCKING);
    hikaru_logind_sync(&logind, HIKARU_LOCK_LOCKED);
    hikaru_logind_sync(&logind, HIKARU_LOCK_NORMAL);
    hikaru_logind_finish(&logind);
    assert(logind.inhibit_fd == -1);
    assert(lock_requests == 0);
    wl_display_destroy(display);
    return 0;
}
