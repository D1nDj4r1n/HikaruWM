#ifndef HIKARU_LOGIND_H
#define HIKARU_LOGIND_H

#include "hikaru_core.h"

#include <stdbool.h>

struct wl_display;

struct hikaru_logind {
    struct wl_display *display;
    struct wl_event_source *bus_source;
    void *bus;
    void *prepare_slot;
    char *session_path;
    int inhibit_fd;
    bool hint_locked;
    bool available;
    void (*request_lock)(void *userdata);
    void *userdata;
};

bool hikaru_logind_init(struct hikaru_logind *logind, struct wl_display *display,
    void (*request_lock)(void *userdata), void *userdata);
void hikaru_logind_sync(struct hikaru_logind *logind, enum hikaru_lock_phase phase);
void hikaru_logind_finish(struct hikaru_logind *logind);

#endif
