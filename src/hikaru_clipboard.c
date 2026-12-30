/* The clipboards of this system and of each jail (ADR 0032), and the text that
 * the user carries from one to another. Core knows whose copy is pasted where;
 * the copies themselves are here.
 *
 * wlroots has one clipboard and one primary selection, those of the seat, and
 * offers them to the client that has the keyboard. So the seat has the ones of
 * the place where the keyboard is, and gets others when the keyboard goes to
 * another place. In between it has none: neither side may see what the other
 * is offered. hikaru_shell_enter_keyboard does all of that, and nothing else
 * gives the keyboard to a surface. */
#include "hikaru_shell.h"
#include "hikaru_text.h"
#include "hikaru_xwayland.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <wayland-server-core.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_primary_selection.h>
#include <wlr/types/wlr_seat.h>

/* A program that is asked for its text and does not answer. */
#define ANSWER_MS 3000

/* What wlroots calls a source: something that a program offers. The two
 * selections have a type each, alike in all that matters here. One is set. */
struct source {
    struct wlr_data_source *copied;
    struct wlr_primary_selection_source *marked;
};

static bool source_exists(struct source source) {
    return source.copied != NULL || source.marked != NULL;
}

static struct wl_array *source_types(struct source source) {
    return source.copied != NULL ? &source.copied->mime_types : &source.marked->mime_types;
}

static struct wl_signal *source_destroy_signal(struct source source) {
    return source.copied != NULL ? &source.copied->events.destroy : &source.marked->events.destroy;
}

static void source_send(struct source source, const char *type, int fd) {
    if (source.copied != NULL) {
        wlr_data_source_send(source.copied, type, fd);
    } else {
        wlr_primary_selection_source_send(source.marked, type, fd);
    }
}

/* Tells its program that it is no longer offered. */
static void source_end(struct source source) {
    wlr_data_source_destroy(source.copied);
    wlr_primary_selection_source_destroy(source.marked);
}

/* What is pasted in one place. It has a source or a text, or it waits for the
 * text. */
struct copy {
    struct hikaru_clipboards *all;
    enum hikaru_selection selection;
    /* Empty: this system. */
    char jail[HIKARU_NAME_LEN];
    /* When it was copied, by the seat's count. An older copy is refused. */
    uint32_t serial;
    struct source source;
    struct wl_listener source_destroy;
    /* The source is of an X11 program, and only good on the seat. */
    bool x11;
    struct hikaru_text *text;
    struct hikaru_text_receiver *receiver;
    struct wl_list link;
};

/* The seat ends what it has when it gets something else. So it does not get a
 * program's source but one of these, which passes everything on. */
struct stand_in {
    union {
        struct wlr_data_source copied;
        struct wlr_primary_selection_source marked;
    } base;
    struct copy *copy;
};

struct hikaru_clipboards {
    struct hikaru_shell_adapter *shell;
    /* One for each place and selection where there is something. */
    struct wl_list copies;
    /* Whose copies the seat has: a jail's, or, empty, those of this system. */
    char jail[HIKARU_NAME_LEN];
    struct stand_in *stand_ins[HIKARU_SELECTION_COUNT];
    bool setting_seat;
    struct hikaru_text_senders senders;
    /* The text of Core's carry with this number, or the program that is asked
     * for it. */
    struct hikaru_text *carried;
    struct hikaru_text_receiver *taking;
    unsigned carry_number;
    struct wl_listener copy_request;
    struct wl_listener mark_request;
    struct wl_listener marked;
};

/* The names of plain text, the best first. */
static const char *const text_types[] = { "text/plain;charset=utf-8", "UTF8_STRING", "text/plain" };
#define TEXT_TYPE_COUNT (sizeof(text_types) / sizeof(text_types[0]))

static const char *source_text_type(struct source source) {
    for (size_t index = 0; index < TEXT_TYPE_COUNT; ++index) {
        char **type;
        wl_array_for_each(type, source_types(source)) {
            if (strcasecmp(*type, text_types[index]) == 0) {
                return *type;
            }
        }
    }
    return NULL;
}

static const char *place_of(struct hikaru_shell_adapter *shell, const struct wlr_surface *surface) {
    const char *jail = hikaru_shell_client_jail(shell, wl_resource_get_client(surface->resource));
    return jail != NULL ? jail : "";
}

/* ---- what the seat has ---- */

static void copy_send(struct copy *copy, const char *type, int fd) {
    if (copy->text != NULL) {
        hikaru_text_send(&copy->all->senders, copy->text, fd);
    } else {
        source_send(copy->source, type, fd);
    }
}

static void stand_in_free(struct stand_in *stand_in) {
    if (stand_in->copy->all->stand_ins[stand_in->copy->selection] == stand_in) {
        stand_in->copy->all->stand_ins[stand_in->copy->selection] = NULL;
    }
    free(stand_in);
}

static void stand_in_copied_send(struct wlr_data_source *source, const char *type, int32_t fd) {
    struct stand_in *stand_in = wl_container_of(source, stand_in, base.copied);
    copy_send(stand_in->copy, type, fd);
}

static void stand_in_copied_destroy(struct wlr_data_source *source) {
    struct stand_in *stand_in = wl_container_of(source, stand_in, base.copied);
    stand_in_free(stand_in);
}

static const struct wlr_data_source_impl stand_in_copied = {
    .send = stand_in_copied_send, .destroy = stand_in_copied_destroy
};

static void stand_in_marked_send(struct wlr_primary_selection_source *source, const char *type, int fd) {
    struct stand_in *stand_in = wl_container_of(source, stand_in, base.marked);
    copy_send(stand_in->copy, type, fd);
}

static void stand_in_marked_destroy(struct wlr_primary_selection_source *source) {
    struct stand_in *stand_in = wl_container_of(source, stand_in, base.marked);
    stand_in_free(stand_in);
}

static const struct wlr_primary_selection_source_impl stand_in_marked = {
    .send = stand_in_marked_send, .destroy = stand_in_marked_destroy
};

static struct source stand_in_source(struct stand_in *stand_in) {
    return stand_in->copy->selection == HIKARU_SELECTION_CLIPBOARD ?
        (struct source){ .copied = &stand_in->base.copied } : (struct source){ .marked = &stand_in->base.marked };
}

static bool add_type(struct wl_array *types, const char *type) {
    char *name = strdup(type);
    char **entry = name != NULL ? wl_array_add(types, sizeof(*entry)) : NULL;
    if (entry == NULL) {
        free(name);
        return false;
    }
    *entry = name;
    return true;
}

/* NULL without memory: then nothing is offered. */
static struct stand_in *stand_in_new(struct copy *copy) {
    struct stand_in *stand_in = calloc(1, sizeof(*stand_in));
    if (stand_in == NULL) {
        return NULL;
    }
    stand_in->copy = copy;
    if (copy->selection == HIKARU_SELECTION_CLIPBOARD) {
        wlr_data_source_init(&stand_in->base.copied, &stand_in_copied);
    } else {
        wlr_primary_selection_source_init(&stand_in->base.marked, &stand_in_marked);
    }
    struct wl_array *types = source_types(stand_in_source(stand_in));
    bool complete = true;
    if (copy->text != NULL) {
        for (size_t index = 0; index < TEXT_TYPE_COUNT; ++index) {
            complete = complete && add_type(types, text_types[index]);
        }
    } else {
        char **type;
        wl_array_for_each(type, source_types(copy->source)) {
            complete = complete && add_type(types, *type);
        }
    }
    if (!complete) {
        source_end(stand_in_source(stand_in));
        return NULL;
    }
    copy->all->stand_ins[copy->selection] = stand_in;
    return stand_in;
}

static void set_seat(struct hikaru_clipboards *all, enum hikaru_selection selection, struct source source,
        uint32_t serial) {
    all->setting_seat = true;
    if (selection == HIKARU_SELECTION_CLIPBOARD) {
        wlr_seat_set_selection(all->shell->seat, source.copied, serial);
    } else {
        wlr_seat_set_primary_selection(all->shell->seat, source.marked, serial);
    }
    all->setting_seat = false;
}

static struct copy *find_copy(struct hikaru_clipboards *all, enum hikaru_selection selection, const char *jail) {
    struct copy *copy;
    wl_list_for_each(copy, &all->copies, link) {
        if (copy->selection == selection && strcmp(copy->jail, jail) == 0) {
            return copy;
        }
    }
    return NULL;
}

/* Offers what is pasted where the keyboard is, or nothing. */
static void offer(struct hikaru_clipboards *all, enum hikaru_selection selection) {
    struct copy *copy = find_copy(all, selection, all->jail);
    struct source source = {0};
    if (copy != NULL && copy->x11) {
        source = copy->source;
    } else if (copy != NULL && (copy->text != NULL || source_exists(copy->source))) {
        struct stand_in *stand_in = stand_in_new(copy);
        source = stand_in != NULL ? stand_in_source(stand_in) : source;
    }
    set_seat(all, selection, source, copy != NULL ? copy->serial : 0);
}

/* ---- the copies ---- */

/* Not on the seat any more. */
static void copy_free(struct copy *copy) {
    wl_list_remove(&copy->link);
    hikaru_text_receive_cancel(copy->receiver);
    hikaru_text_let_go(copy->text);
    if (source_exists(copy->source)) {
        wl_list_remove(&copy->source_destroy.link);
        source_end(copy->source);
    }
    free(copy);
}

/* From now on this one is pasted there, or nothing. */
static void put_copy(struct hikaru_clipboards *all, enum hikaru_selection selection, const char *jail,
        struct copy *copy) {
    struct copy *old = find_copy(all, selection, jail);
    if (old != NULL) {
        wl_list_remove(&old->link);
        wl_list_init(&old->link);
    }
    if (copy != NULL) {
        wl_list_insert(&all->copies, &copy->link);
    }
    if (strcmp(all->jail, jail) == 0) {
        offer(all, selection);
    }
    if (old != NULL) {
        copy_free(old);
    }
}

static void handle_source_destroy(struct wl_listener *listener, void *data) {
    struct copy *copy = wl_container_of(listener, copy, source_destroy);
    (void)data;
    wl_list_remove(&copy->source_destroy.link);
    copy->source = (struct source){0};
    if (wl_list_empty(&copy->link)) {
        /* put_copy has just taken it off the seat. */
        return;
    }
    hikaru_state_clear_selection(copy->all->shell->core, copy->selection, copy->jail);
    if (copy->x11) {
        /* The seat ended it, and is not to be changed from in there. */
        copy_free(copy);
    } else {
        put_copy(copy->all, copy->selection, copy->jail, NULL);
    }
}

static struct copy *copy_new(struct hikaru_clipboards *all, enum hikaru_selection selection, const char *jail,
        uint32_t serial) {
    struct copy *copy = calloc(1, sizeof(*copy));
    if (copy != NULL) {
        copy->all = all;
        copy->selection = selection;
        copy->serial = serial;
        snprintf(copy->jail, sizeof(copy->jail), "%s", jail);
        wl_list_init(&copy->link);
    }
    return copy;
}

/* Core has agreed that this program's source is pasted there. */
static void put_source(struct hikaru_clipboards *all, enum hikaru_selection selection, const char *jail,
        struct source source, bool x11, uint32_t serial) {
    struct copy *copy = source_exists(source) ? copy_new(all, selection, jail, serial) : NULL;
    if (copy != NULL) {
        copy->source = source;
        copy->x11 = x11;
        copy->source_destroy.notify = handle_source_destroy;
        wl_signal_add(source_destroy_signal(source), &copy->source_destroy);
    } else {
        hikaru_state_clear_selection(all->shell->core, selection, jail);
    }
    put_copy(all, selection, jail, copy);
}

/* ---- the keyboard goes to another place ---- */

static void log_lost(const struct copy *copy, const char *problem) {
    if (copy->selection == HIKARU_SELECTION_CLIPBOARD) {
        fprintf(stderr, "Hikaru: lost what an X11 program copied: %s\n", problem);
    }
}

static void handle_text_kept(void *data, struct hikaru_text *text, const char *problem) {
    struct copy *copy = data;
    copy->receiver = NULL;
    copy->text = text;
    if (text != NULL && hikaru_state_keep_selection(copy->all->shell->core, copy->selection, copy->jail)) {
        if (strcmp(copy->all->jail, copy->jail) == 0) {
            offer(copy->all, copy->selection);
        }
        return;
    }
    log_lost(copy, problem != NULL ? problem : "nobody is left to paste it");
    hikaru_state_clear_selection(copy->all->shell->core, copy->selection, copy->jail);
    put_copy(copy->all, copy->selection, copy->jail, NULL);
}

/* The source of an X11 program ends when it leaves the seat, and wlroots makes
 * no other. Its text can be had, now, and Hikaru keeps it instead. */
static void keep_x11_text(struct copy *copy) {
    const char *type = source_text_type(copy->source);
    int fd;
    if (type != NULL) {
        copy->receiver = hikaru_text_receive(copy->all->senders.loop, ANSWER_MS, &fd, handle_text_kept, copy);
    }
    if (copy->receiver == NULL) {
        log_lost(copy, type == NULL ? "it is not text" : "out of resources");
        return;
    }
    source_send(copy->source, type, fd);
    wl_list_remove(&copy->source_destroy.link);
    copy->source = (struct source){0};
    copy->x11 = false;
}

/* Every offer that a program has is void from here on. */
static void clear_seat(struct hikaru_clipboards *all) {
    for (int selection = 0; selection < HIKARU_SELECTION_COUNT; ++selection) {
        struct copy *copy = find_copy(all, selection, all->jail);
        if (copy != NULL && copy->x11) {
            keep_x11_text(copy);
        }
        set_seat(all, selection, (struct source){0}, 0);
    }
}

/* A program may add types to what it offers already. */
static void offer_new_types(struct hikaru_clipboards *all) {
    for (int selection = 0; selection < HIKARU_SELECTION_COUNT; ++selection) {
        struct stand_in *stand_in = all->stand_ins[selection];
        if (stand_in != NULL && source_exists(stand_in->copy->source) &&
            source_types(stand_in->copy->source)->size != source_types(stand_in_source(stand_in))->size) {
            offer(all, selection);
        }
    }
}

void hikaru_shell_enter_keyboard(struct hikaru_shell_adapter *adapter, struct wlr_surface *surface) {
    struct hikaru_clipboards *all = adapter->clipboards;
    const struct hikaru_input_state *input = &adapter->core->input;
    struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(adapter->seat);
    const struct wlr_keyboard_modifiers none = {0};
    const bool moves = strcmp(all->jail, place_of(adapter, surface)) != 0;
    if (moves) {
        clear_seat(all);
    } else {
        offer_new_types(all);
    }
    wlr_seat_keyboard_notify_enter(adapter->seat, surface, input->pressed_keys, input->pressed_key_count,
        keyboard != NULL ? &keyboard->modifiers : &none);
    if (moves) {
        /* An open menu may have kept the keyboard where it was. The surface
         * counts and not the client: one that has no seat yet is none for
         * wlroots, which offers it all of this when it asks for the seat. */
        const struct wlr_surface *focused = adapter->seat->keyboard_state.focused_surface;
        if (focused != NULL) {
            snprintf(all->jail, sizeof(all->jail), "%s", place_of(adapter, focused));
        }
        offer(all, HIKARU_SELECTION_CLIPBOARD);
        offer(all, HIKARU_SELECTION_PRIMARY);
    }
}

/* ---- programs that copy ---- */

static bool serial_issued(struct wlr_seat *seat, const struct wl_client *client, uint32_t serial) {
    struct wlr_seat_client *seat_client;
    wl_list_for_each(seat_client, &seat->clients, link) {
        if ((client == NULL || seat_client->client == client) &&
            wlr_seat_client_validate_event_serial(seat_client, serial)) {
            return true;
        }
    }
    return false;
}

/* Whose request it is. The event does not say, but its serial does. */
static bool find_client(struct hikaru_shell_adapter *shell, uint32_t serial, int *client_id, bool *native) {
    struct wlr_seat_client *focused = shell->seat->keyboard_state.focused_client;
    if (focused != NULL && wlr_seat_client_validate_event_serial(focused, serial)) {
        *client_id = hikaru_shell_client_id(shell, focused->client);
        *native = true;
        return *client_id >= 0;
    }
    /* wlroots 0.20 XWM calls wlr_seat_request_set_selection with a NULL seat
     * client and wl_display_next_serial(), or with a serial issued to the
     * XWayland wl_client while a native window is focused. Unfocused native
     * clients still fail: their serial was issued, but not to XWayland. */
    struct wl_client *xclient = hikaru_xwayland_wl_client(shell->xwayland);
    if (xclient != NULL && (serial_issued(shell->seat, xclient, serial) || !serial_issued(shell->seat, NULL, serial))) {
        *client_id = hikaru_shell_client_id(shell, xclient);
        *native = false;
        return *client_id >= 0;
    }
    return false;
}

static void handle_request(struct hikaru_clipboards *all, enum hikaru_selection selection, struct source source,
        uint32_t serial) {
    struct hikaru_shell_adapter *shell = all->shell;
    int client_id;
    bool native;
    if (!find_client(shell, serial, &client_id, &native)) {
        return;
    }
    const char *jail = hikaru_state_client_jail(shell->core, client_id);
    jail = jail != NULL ? jail : "";
    const struct copy *old = find_copy(all, selection, jail);
    if (old != NULL && source_exists(source) && old->source.copied == source.copied &&
        old->source.marked == source.marked) {
        return;
    }
    const bool taken = source_exists(source);
    struct hikaru_change_set changes;
    if (native) {
        if (hikaru_state_request_selection(shell->core, selection, client_id, taken, &changes)) {
            put_source(all, selection, jail, source, false, serial);
        }
    } else if ((!taken || all->jail[0] == '\0') &&
            hikaru_state_bridge_selection(shell->core, selection, client_id, taken, &changes)) {
        put_source(all, selection, jail, source, true, serial);
    } else {
        /* A source of an X11 program is good on the seat and nowhere else. */
        source_end(source);
    }
}

static void handle_copy_request(struct wl_listener *listener, void *data) {
    struct hikaru_clipboards *all = wl_container_of(listener, all, copy_request);
    const struct wlr_seat_request_set_selection_event *event = data;
    handle_request(all, HIKARU_SELECTION_CLIPBOARD, (struct source){ .copied = event->source }, event->serial);
}

static void handle_mark_request(struct wl_listener *listener, void *data) {
    struct hikaru_clipboards *all = wl_container_of(listener, all, mark_request);
    const struct wlr_seat_request_set_primary_selection_event *event = data;
    handle_request(all, HIKARU_SELECTION_PRIMARY, (struct source){ .marked = event->source }, event->serial);
}

/* wlroots 0.20 XWM does not ask for the primary selection of an X11 program:
 * it is on the seat already, in place of what was there. */
static void handle_marked(struct wl_listener *listener, void *data) {
    struct hikaru_clipboards *all = wl_container_of(listener, all, marked);
    struct hikaru_shell_adapter *shell = all->shell;
    const struct source source = { .marked = shell->seat->primary_selection_source };
    (void)data;
    if (all->setting_seat || !source_exists(source)) {
        return;
    }
    struct hikaru_change_set changes;
    const int client_id = hikaru_shell_client_id(shell, hikaru_xwayland_wl_client(shell->xwayland));
    if (all->jail[0] == '\0' &&
        hikaru_state_bridge_selection(shell->core, HIKARU_SELECTION_PRIMARY, client_id, true, &changes)) {
        put_source(all, HIKARU_SELECTION_PRIMARY, "", source, true, shell->seat->primary_selection_serial);
    } else {
        offer(all, HIKARU_SELECTION_PRIMARY);
    }
}

/* ---- the text that the user carries ---- */

static void handle_text_taken(void *data, struct hikaru_text *text, const char *problem) {
    struct hikaru_clipboards *all = data;
    hikaru_state *core = all->shell->core;
    struct hikaru_change_set changes = {0};
    const char *from = core->carry.from;
    fprintf(stderr, "Hikaru: took %s from the clipboard of %s%s%s%s\n", text != NULL ? "a text" : "nothing",
        from[0] != '\0' ? "jail " : "this system", from, text != NULL ? "" : ": ", text != NULL ? "" : problem);
    all->taking = NULL;
    all->carried = text;
    hikaru_state_carry_taken(core, text != NULL ? hikaru_text_length(text) : 0, &changes);
    hikaru_shell_reconcile(all->shell, &changes);
}

/* Asks for the text now. What the program copies later is not carried. */
static void start_taking(struct hikaru_clipboards *all) {
    hikaru_state *core = all->shell->core;
    struct copy *copy = find_copy(all, HIKARU_SELECTION_CLIPBOARD, core->carry.from);
    const char *type = NULL;
    int fd;
    if (copy != NULL && copy->text != NULL) {
        type = text_types[0];
    } else if (copy != NULL && source_exists(copy->source)) {
        type = source_text_type(copy->source);
    }
    if (type != NULL) {
        all->taking = hikaru_text_receive(all->senders.loop, ANSWER_MS, &fd, handle_text_taken, all);
    }
    if (all->taking != NULL) {
        copy_send(copy, type, fd);
    } else {
        struct hikaru_change_set changes;
        fprintf(stderr, "Hikaru: took nothing: what is copied there is not text\n");
        hikaru_state_carry_taken(core, 0, &changes);
    }
}

static void forget_carried(struct hikaru_clipboards *all) {
    hikaru_text_receive_cancel(all->taking);
    all->taking = NULL;
    hikaru_text_let_go(all->carried);
    all->carried = NULL;
}

/* Does with the text what Core says about it. */
static void follow_carry(struct hikaru_clipboards *all) {
    const struct hikaru_carry *carry = &all->shell->core->carry;
    if (carry->phase == HIKARU_CARRY_GIVEN && all->carried != NULL) {
        struct copy *copy = copy_new(all, HIKARU_SELECTION_CLIPBOARD, carry->to,
            wl_display_get_serial(all->shell->display));
        if (copy != NULL) {
            copy->text = hikaru_text_hold(all->carried);
        } else {
            hikaru_state_clear_selection(all->shell->core, HIKARU_SELECTION_CLIPBOARD, carry->to);
        }
        put_copy(all, HIKARU_SELECTION_CLIPBOARD, carry->to, copy);
        fprintf(stderr, "Hikaru: gave it to %s%s\n", carry->to[0] != '\0' ? "jail " : "this system", carry->to);
        forget_carried(all);
    }
    if (carry->phase == HIKARU_CARRY_NONE || carry->number != all->carry_number) {
        forget_carried(all);
    }
    if (carry->phase == HIKARU_CARRY_TAKING && carry->number != all->carry_number) {
        start_taking(all);
    }
    all->carry_number = carry->number;
}

/* ---- the adapter ---- */

void hikaru_clipboards_reconcile(struct hikaru_shell_adapter *adapter) {
    struct hikaru_clipboards *all = adapter->clipboards;
    struct copy *copy, *next;
    wl_list_for_each_safe(copy, next, &all->copies, link) {
        if (hikaru_state_selection_owner(adapter->core, copy->selection, copy->jail) == HIKARU_SELECTION_NONE) {
            put_copy(all, copy->selection, copy->jail, NULL);
        }
    }
    follow_carry(all);
}

bool hikaru_clipboards_init(struct hikaru_shell_adapter *adapter) {
    struct hikaru_clipboards *all = calloc(1, sizeof(*all));
    if (all == NULL) {
        return false;
    }
    all->shell = adapter;
    wl_list_init(&all->copies);
    hikaru_text_senders_init(&all->senders, wl_display_get_event_loop(adapter->display));
    all->copy_request.notify = handle_copy_request;
    all->mark_request.notify = handle_mark_request;
    all->marked.notify = handle_marked;
    wl_signal_add(&adapter->seat->events.request_set_selection, &all->copy_request);
    wl_signal_add(&adapter->seat->events.request_set_primary_selection, &all->mark_request);
    wl_signal_add(&adapter->seat->events.set_primary_selection, &all->marked);
    adapter->clipboards = all;
    return true;
}

void hikaru_clipboards_finish(struct hikaru_shell_adapter *adapter) {
    struct hikaru_clipboards *all = adapter->clipboards;
    if (all == NULL) {
        return;
    }
    struct copy *copy, *next;
    wl_list_for_each_safe(copy, next, &all->copies, link) {
        put_copy(all, copy->selection, copy->jail, NULL);
    }
    wl_list_remove(&all->copy_request.link);
    wl_list_remove(&all->mark_request.link);
    wl_list_remove(&all->marked.link);
    forget_carried(all);
    hikaru_text_senders_finish(&all->senders);
    free(all);
    adapter->clipboards = NULL;
}
