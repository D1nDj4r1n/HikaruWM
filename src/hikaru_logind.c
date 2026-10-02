/* login1 sleep delay and LockedHint. Hint is published only after Core is
 * LOCKED. This file does not decide lock policy.
 * See docs/ARC/INTERN-READING.md section 3 step 13.
 */
#include "hikaru_logind.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wayland-server-core.h>

#ifdef HIKARU_HAS_LIBSYSTEMD
#include <systemd/sd-bus.h>
#include <systemd/sd-login.h>
#endif

static void close_inhibit(struct hikaru_logind *logind) {
    if (logind->inhibit_fd >= 0) {
        close(logind->inhibit_fd);
        logind->inhibit_fd = -1;
    }
}

#ifdef HIKARU_HAS_LIBSYSTEMD
static sd_bus *logind_bus(struct hikaru_logind *logind) {
    return logind->bus;
}

static int handle_bus(int fd, uint32_t mask, void *data) {
    struct hikaru_logind *logind = data;
    int processed;
    (void)fd;
    if ((mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) != 0) {
        fprintf(stderr, "Hikaru: logind bus closed; lock-hint and delay inhibit are unavailable\n");
        close_inhibit(logind);
        logind->available = false;
        return 0;
    }
    do {
        processed = sd_bus_process(logind_bus(logind), NULL);
    } while (processed > 0);
    if (processed < 0) {
        fprintf(stderr, "Hikaru: logind bus process failed: %s\n", strerror(-processed));
    }
    return 0;
}

static void take_inhibit(struct hikaru_logind *logind) {
    sd_bus_error error = SD_BUS_ERROR_NULL;
    sd_bus_message *reply = NULL;
    int raw = -1;
    int result;
    if (logind->inhibit_fd >= 0 || !logind->available) {
        return;
    }
    result = sd_bus_call_method(logind_bus(logind),
        "org.freedesktop.login1", "/org/freedesktop/login1",
        "org.freedesktop.login1.Manager", "Inhibit",
        &error, &reply, "ssss",
        "sleep", "Hikaru", "Secure lock before suspend", "delay");
    if (result < 0) {
        fprintf(stderr, "Hikaru: logind delay inhibit unavailable: %s\n",
            error.message != NULL ? error.message : strerror(-result));
        sd_bus_error_free(&error);
        return;
    }
    if (sd_bus_message_read(reply, "h", &raw) >= 0 && raw >= 0) {
        logind->inhibit_fd = fcntl(raw, F_DUPFD_CLOEXEC, 3);
        if (logind->inhibit_fd < 0) {
            fprintf(stderr, "Hikaru: could not keep logind inhibit fd: %s\n", strerror(errno));
        }
    }
    sd_bus_message_unref(reply);
    sd_bus_error_free(&error);
}

static bool ensure_session_path(struct hikaru_logind *logind) {
    sd_bus_error error = SD_BUS_ERROR_NULL;
    sd_bus_message *reply = NULL;
    char *session = NULL;
    const char *path = NULL;
    int result;
    if (logind->session_path != NULL) {
        return true;
    }
    if (sd_pid_get_session(getpid(), &session) < 0) {
        return false;
    }
    result = sd_bus_call_method(logind_bus(logind),
        "org.freedesktop.login1", "/org/freedesktop/login1",
        "org.freedesktop.login1.Manager", "GetSession",
        &error, &reply, "s", session);
    free(session);
    if (result < 0) {
        sd_bus_error_free(&error);
        return false;
    }
    if (sd_bus_message_read(reply, "o", &path) < 0 || path == NULL) {
        sd_bus_message_unref(reply);
        sd_bus_error_free(&error);
        return false;
    }
    logind->session_path = strdup(path);
    sd_bus_message_unref(reply);
    sd_bus_error_free(&error);
    return logind->session_path != NULL;
}

static void set_locked_hint(struct hikaru_logind *logind, bool locked) {
    sd_bus_error error = SD_BUS_ERROR_NULL;
    int result;
    if (!logind->available || logind->hint_locked == locked) {
        return;
    }
    if (!ensure_session_path(logind)) {
        return;
    }
    result = sd_bus_call_method(logind_bus(logind),
        "org.freedesktop.login1", logind->session_path,
        "org.freedesktop.login1.Session", "SetLockedHint",
        &error, NULL, "b", locked ? 1 : 0);
    if (result < 0) {
        fprintf(stderr, "Hikaru: SetLockedHint failed: %s\n",
            error.message != NULL ? error.message : strerror(-result));
        sd_bus_error_free(&error);
        return;
    }
    logind->hint_locked = locked;
    sd_bus_error_free(&error);
}

static int handle_prepare_for_sleep(sd_bus_message *message, void *userdata, sd_bus_error *error) {
    struct hikaru_logind *logind = userdata;
    int entering = 0;
    (void)error;
    if (sd_bus_message_read(message, "b", &entering) < 0) {
        return 0;
    }
    if (!entering) {
        fprintf(stderr, "Hikaru: logind resume; session lock is unchanged\n");
        return 0;
    }
    if (logind->request_lock == NULL) {
        return 0;
    }
    fprintf(stderr, "Hikaru: logind prepare-for-sleep; requesting lock\n");
    logind->request_lock(logind->userdata);
    return 0;
}

bool hikaru_logind_init(struct hikaru_logind *logind, struct wl_display *display,
        void (*request_lock)(void *userdata), void *userdata) {
    sd_bus *bus = NULL;
    int result;
    int fd;
    *logind = (struct hikaru_logind){
        .display = display,
        .inhibit_fd = -1,
        .request_lock = request_lock,
        .userdata = userdata
    };
    result = sd_bus_open_system(&bus);
    if (result < 0) {
        fprintf(stderr, "Hikaru: system bus unavailable; lock-hint and delay inhibit are off\n");
        return true;
    }
    logind->bus = bus;
    fd = sd_bus_get_fd(bus);
    if (fd < 0) {
        fprintf(stderr, "Hikaru: logind bus has no fd; lock-hint is off\n");
        sd_bus_unref(bus);
        logind->bus = NULL;
        return true;
    }
    logind->bus_source = wl_event_loop_add_fd(wl_display_get_event_loop(display), fd,
        WL_EVENT_READABLE | WL_EVENT_HANGUP | WL_EVENT_ERROR, handle_bus, logind);
    if (logind->bus_source == NULL) {
        fprintf(stderr, "Hikaru: could not watch logind bus; lock-hint is off\n");
        sd_bus_unref(bus);
        logind->bus = NULL;
        return true;
    }
    result = sd_bus_match_signal(bus, (sd_bus_slot **)&logind->prepare_slot,
        "org.freedesktop.login1", "/org/freedesktop/login1",
        "org.freedesktop.login1.Manager", "PrepareForSleep",
        handle_prepare_for_sleep, logind);
    if (result < 0) {
        fprintf(stderr, "Hikaru: PrepareForSleep match failed: %s\n", strerror(-result));
    }
    logind->available = true;
    return true;
}

void hikaru_logind_sync(struct hikaru_logind *logind, enum hikaru_lock_phase phase) {
    if (logind == NULL || !logind->available) {
        return;
    }
    if (phase == HIKARU_LOCK_LOCKED) {
        set_locked_hint(logind, true);
        close_inhibit(logind);
        return;
    }
    if (phase == HIKARU_LOCK_NORMAL) {
        set_locked_hint(logind, false);
        take_inhibit(logind);
    }
}

void hikaru_logind_finish(struct hikaru_logind *logind) {
    if (logind == NULL) {
        return;
    }
    close_inhibit(logind);
    if (logind->hint_locked) {
        set_locked_hint(logind, false);
    }
    if (logind->prepare_slot != NULL) {
        sd_bus_slot_unref(logind->prepare_slot);
        logind->prepare_slot = NULL;
    }
    if (logind->bus_source != NULL) {
        wl_event_source_remove(logind->bus_source);
        logind->bus_source = NULL;
    }
    if (logind->bus != NULL) {
        sd_bus_unref(logind_bus(logind));
        logind->bus = NULL;
    }
    free(logind->session_path);
    logind->session_path = NULL;
    logind->available = false;
}

#else

bool hikaru_logind_init(struct hikaru_logind *logind, struct wl_display *display,
        void (*request_lock)(void *userdata), void *userdata) {
    *logind = (struct hikaru_logind){
        .display = display,
        .inhibit_fd = -1,
        .request_lock = request_lock,
        .userdata = userdata
    };
#if defined(__FreeBSD__)
    fprintf(stderr, "Hikaru: no logind on FreeBSD; seatd owns the device seat. Sleep lock and LockedHint are off\n");
#else
    fprintf(stderr, "Hikaru: built without libsystemd; lock-hint and delay inhibit are off\n");
#endif
    return true;
}

void hikaru_logind_sync(struct hikaru_logind *logind, enum hikaru_lock_phase phase) {
    (void)logind;
    (void)phase;
}

void hikaru_logind_finish(struct hikaru_logind *logind) {
    if (logind != NULL) {
        logind->inhibit_fd = -1;
        logind->available = false;
    }
}

#endif
