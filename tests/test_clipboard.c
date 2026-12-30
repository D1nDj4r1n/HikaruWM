/* Clipboards (ADR 0032): this system and each jail have one of their own, a
 * program is never offered what was copied in another place, and two keys carry
 * a text from one place to another. The clients here run where Hikaru runs; a
 * real jail is in the FreeBSD session test (.github/ci/freebsd-seat.sh). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <wlr/types/wlr_seat.h>

#include "hikaru_evdev.h"
#include "hikaru_text.h"
#include "scene_client.h"
#include "scene_session.h"

#define GREEN 0x20cc20u
#define GREY 0x808080u
#define RED 0xe0283cu

#define CONFIG "border 2\ngap-inner 0\ngap-outer 0\nanimation-ms 0\nfocus-follows-mouse off\n" \
    "jail browser #5f87af\njail bank #af875f\n"

struct program {
    struct client *client;
    struct window *window;
    int view;
};

static struct program start(struct session *session, const char *jail) {
    const char *path = jail != NULL ? hikaru_jails_path(&session->jails, jail) : session->socket;
    struct program program = { .client = path != NULL ? client_connect(path, session_pump, session) : NULL };
    assert(program.client != NULL);
    program.window = window_open(program.client, "org.example.test", GREEN);
    program.view = session->core.views[session->core.view_count - 1].id;
    return program;
}

static void stop(struct program *program) {
    client_disconnect(program->client);
    *program = (struct program){ .view = -1 };
}

static void focus(struct session *session, const struct program *program) {
    session_act(session, HIKARU_ACTION_FOCUS_VIEW, program->view);
    assert(client_sync(program->client) && client_has_keyboard(program->client));
}

static void expect(char *text, const char *expected, int line) {
    const bool same = text != NULL && expected != NULL ? strcmp(text, expected) == 0 : text == expected;
    if (!same) {
        fprintf(stderr, "line %d: pasted \"%s\" instead of \"%s\"\n", line, text != NULL ? text : "(nothing)",
            expected != NULL ? expected : "(nothing)");
        abort();
    }
    free(text);
}

#define EXPECT_PASTE(client, pick, expected) expect(client_paste(client, pick), expected, __LINE__)
#define EXPECT_OUTDATED(client, pick, expected) expect(client_paste_outdated(client, pick), expected, __LINE__)

/* Within one place nothing is special. */
static void test_one_place(struct session *session) {
    struct program editor = start(session, NULL), terminal = start(session, NULL);
    for (int pick = COPIED; pick <= MARKED; ++pick) {
        focus(session, &editor);
        EXPECT_PASTE(editor.client, pick, NULL);
        client_copy(editor.client, pick, "one");
        EXPECT_PASTE(editor.client, pick, "one");
        focus(session, &terminal);
        assert(strcmp(client_offered(terminal.client, pick), "text/plain\ntext/plain;charset=utf-8\n") == 0);
        EXPECT_PASTE(terminal.client, pick, "one");
        /* Who copies next takes its place, and the first one is told. */
        assert(client_sync(editor.client) && !client_copy_replaced(editor.client, pick));
        client_copy(terminal.client, pick, "two");
        assert(client_sync(editor.client) && client_copy_replaced(editor.client, pick));
        focus(session, &editor);
        EXPECT_PASTE(editor.client, pick, "two");
        /* A program may offer the same copy as more types, without another
         * word (Ctrl+C was long ago), and copy anew. */
        focus(session, &terminal);
        client_add_type(terminal.client, pick, "text/html");
        focus(session, &editor);
        assert(strstr(client_offered(editor.client, pick), "text/html\n") != NULL);
        expect(client_paste_as(editor.client, pick, "text/html", NULL), "two", __LINE__);
        focus(session, &terminal);
        client_copy(terminal.client, pick, "three");
        focus(session, &editor);
        EXPECT_PASTE(editor.client, pick, "three");
        /* It may take its copy back. */
        client_copy_nothing(editor.client, pick);
        assert(client_sync(terminal.client) && client_copy_replaced(terminal.client, pick));
        EXPECT_PASTE(editor.client, pick, NULL);
        focus(session, &terminal);
        EXPECT_PASTE(terminal.client, pick, NULL);
        /* Or forget it, whoever has the keyboard then. */
        for (int late = 0; late < 2; ++late) {
            focus(session, &editor);
            client_copy(editor.client, pick, "short");
            if (late) focus(session, &terminal);
            client_drop_copy(editor.client, pick);
            assert(session->core.clipboard_count == 0 && client_sync(terminal.client));
            EXPECT_PASTE(late ? terminal.client : editor.client, pick, NULL);
            EXPECT_OUTDATED(late ? terminal.client : editor.client, pick, "");
        }
        /* A copy goes with the program that made it. */
        struct program passing = start(session, NULL);
        focus(session, &passing);
        client_copy(passing.client, pick, "four");
        focus(session, &editor);
        EXPECT_PASTE(editor.client, pick, "four");
        stop(&passing);
        assert(client_sync(editor.client));
        EXPECT_PASTE(editor.client, pick, NULL);
        EXPECT_OUTDATED(editor.client, pick, "");
    }
    stop(&editor);
    stop(&terminal);
}

/* Each place gets back its own copy, and nobody that of another. */
static void test_places(struct session *session) {
    struct program editor = start(session, NULL), browser = start(session, "browser"),
        second = start(session, "browser"), bank = start(session, "bank");
    for (int pick = COPIED; pick <= MARKED; ++pick) {
        focus(session, &editor);
        client_copy_bytes(editor.client, pick, "text/plain;charset=utf-8\ntext/of-here", "here", 4);
        focus(session, &browser);
        EXPECT_PASTE(browser.client, pick, NULL);
        client_copy_bytes(browser.client, pick, "text/plain;charset=utf-8\ntext/of-browser", "browser", 7);
        focus(session, &second);
        EXPECT_PASTE(second.client, pick, "browser");
        focus(session, &bank);
        EXPECT_PASTE(bank.client, pick, NULL);
        client_copy_bytes(bank.client, pick, "text/plain;charset=utf-8\ntext/of-bank", "bank", 4);
        for (int round = 0; round < 2; ++round) {
            focus(session, &editor);
            EXPECT_PASTE(editor.client, pick, "here");
            focus(session, &second);
            EXPECT_PASTE(second.client, pick, "browser");
            focus(session, &bank);
            EXPECT_PASTE(bank.client, pick, "bank");
        }
        /* Copying in one place replaces nothing in another. */
        assert(client_sync(editor.client) && !client_copy_replaced(editor.client, pick));
        assert(client_sync(browser.client) && !client_copy_replaced(browser.client, pick));
        assert(client_sync(bank.client) && !client_copy_replaced(bank.client, pick));
        /* Nor does taking one back, and a program that copied may quit while
         * another place has the keyboard. */
        focus(session, &bank);
        client_copy_nothing(bank.client, pick);
        focus(session, &editor);
        EXPECT_PASTE(editor.client, pick, "here");
        focus(session, &bank);
        EXPECT_PASTE(bank.client, pick, NULL);
    }
    stop(&browser);
    EXPECT_PASTE(bank.client, COPIED, NULL);
    focus(session, &second);
    EXPECT_PASTE(second.client, COPIED, NULL);
    EXPECT_PASTE(second.client, MARKED, NULL);
    focus(session, &editor);
    EXPECT_PASTE(editor.client, COPIED, "here");
    EXPECT_PASTE(editor.client, MARKED, "here");
    /* Not even the names of the types were seen elsewhere. */
    const struct { const struct program *program; const char *own; } all[] = {
        { &editor, "text/of-here\n" }, { &second, "text/of-browser\n" }, { &bank, "text/of-bank\n" }
    };
    for (int one = 0; one < 3; ++one) {
        for (int other = 0; other < 3; ++other) {
            const bool seen = strstr(client_ever_offered(all[one].program->client), all[other].own) != NULL;
            if (seen != (one == other)) {
                fprintf(stderr, "%d was%s offered the copy of %d\n", one, seen ? "" : " not", other);
                abort();
            }
        }
    }
    stop(&editor);
    stop(&second);
    stop(&bank);
}

/* An offer is over with the focus. wlroots answers one of the primary
 * selection with whatever is marked now, also when another place has the
 * keyboard. */
static void test_outdated_offers(struct session *session) {
    struct program editor = start(session, NULL), browser = start(session, "browser");
    for (int pick = COPIED; pick <= MARKED; ++pick) {
        focus(session, &browser);
        client_copy(browser.client, pick, "browser");
        EXPECT_PASTE(browser.client, pick, "browser");
        focus(session, &editor);
        client_copy(editor.client, pick, "here");
        assert(client_sync(browser.client));
        EXPECT_PASTE(browser.client, pick, NULL);
        EXPECT_OUTDATED(browser.client, pick, "");
        focus(session, &browser);
        assert(client_sync(editor.client));
        EXPECT_PASTE(editor.client, pick, NULL);
        EXPECT_OUTDATED(editor.client, pick, "");
    }
    stop(&editor);
    stop(&browser);
}

/* Whatever has the keyboard counts, not only windows: a menu of the desktop
 * (layer-shell) or the program that asks for the password. */
static void test_keyboard_elsewhere(struct session *session) {
    struct program editor = start(session, NULL), browser = start(session, "browser");
    struct client *desktop = client_connect(session->socket, session_pump, session);
    assert(desktop != NULL);
    for (int pick = COPIED; pick <= MARKED; ++pick) {
        focus(session, &editor);
        client_copy(editor.client, pick, "here");
        focus(session, &browser);
        client_copy_bytes(browser.client, pick, "text/plain;charset=utf-8\ntext/of-browser", "browser", 7);
    }
    struct window *menu = window_panel(desktop, PANEL_MENU, 40, GREY);
    assert(client_sync(desktop) && client_has_keyboard(desktop) && client_sync(browser.client));
    EXPECT_PASTE(desktop, COPIED, "here");
    EXPECT_PASTE(desktop, MARKED, "here");
    EXPECT_PASTE(browser.client, COPIED, NULL);
    EXPECT_OUTDATED(browser.client, MARKED, "");
    window_close(menu);
    assert(client_sync(desktop) && client_sync(browser.client) && client_has_keyboard(browser.client));
    EXPECT_PASTE(browser.client, COPIED, "browser");
    EXPECT_PASTE(browser.client, MARKED, "browser");

    client_lock(desktop);
    client_cover(desktop, RED);
    assert(client_sync(desktop) && client_has_keyboard(desktop) && client_sync(browser.client));
    EXPECT_PASTE(browser.client, COPIED, NULL);
    EXPECT_OUTDATED(browser.client, COPIED, "");
    EXPECT_OUTDATED(browser.client, MARKED, "");
    assert(strstr(client_ever_offered(desktop), "text/of-browser") == NULL);
    /* Nobody can copy anything meanwhile, with a key from before. */
    client_copy(browser.client, COPIED, "while locked");
    client_unlock(desktop);
    assert(client_sync(browser.client) && client_has_keyboard(browser.client));
    EXPECT_PASTE(browser.client, COPIED, "browser");
    EXPECT_PASTE(browser.client, MARKED, "browser");

    /* The menu of a window has the keyboard for that window. */
    session_point(session, 400, 300);
    session_press(session, true);
    session_press(session, false);
    struct window *popup = window_popup(browser.window, 20, 20, 100, 80, GREY, true);
    assert(client_sync(browser.client) && client_has_keyboard(browser.client));
    EXPECT_PASTE(browser.client, COPIED, "browser");
    session_act(session, HIKARU_ACTION_FOCUS_VIEW, editor.view);
    assert(client_sync(browser.client) && window_dismissed(popup) && client_sync(editor.client));
    EXPECT_PASTE(editor.client, COPIED, "here");
    EXPECT_PASTE(browser.client, COPIED, NULL);
    window_close(popup);
    /* An open menu keeps the keyboard. What it can paste stays the same then,
     * and what others copied stays unseen. */
    focus(session, &browser);
    session_point(session, 410, 310);
    session_press(session, true);
    session_press(session, false);
    popup = window_popup(browser.window, 20, 20, 100, 80, GREY, true);
    hikaru_shell_enter_keyboard(&session->shell, hikaru_shell_view_surface(&session->shell, editor.view));
    assert(client_sync(browser.client) && client_has_keyboard(browser.client) && client_sync(editor.client));
    EXPECT_PASTE(browser.client, COPIED, "browser");
    EXPECT_PASTE(browser.client, MARKED, "browser");
    EXPECT_PASTE(editor.client, COPIED, NULL);
    window_close(popup);
    client_disconnect(desktop);
    stop(&editor);
    stop(&browser);
}

/* What is dragged is for its own place, too. */
static void test_drags(struct session *session) {
    session_act(session, HIKARU_ACTION_LAYOUT, HIKARU_LAYOUT_SPLIT);
    struct program from[2] = { start(session, NULL), start(session, "browser") };
    struct program same[2] = { start(session, NULL), start(session, "browser") };
    for (int side = 0; side < 2; ++side) {
        struct hikaru_view_presentation shown[2][2];
        for (int place = 0; place < 2; ++place) {
            focus(session, &from[place]);
            assert(hikaru_state_view_presentation(&session->core, from[place].view, &shown[0][place]) &&
                hikaru_state_view_presentation(&session->core, same[place].view, &shown[1][place]) &&
                shown[0][place].visible && shown[1][place].visible);
        }
        const struct hikaru_box start_box = shown[0][side].geometry;
        session_point(session, start_box.x + start_box.width / 2, start_box.y + start_box.height / 2);
        session_press(session, true);
        assert(client_sync(from[side].client));
        client_drag(from[side].client, from[side].window, true, 20, 10, RED);
        assert(session->seat->drag != NULL);
        for (int round = 0; round < 2; ++round) {
            for (int place = 0; place < 2; ++place) {
                for (int which = 0; which < 2; ++which) {
                    const struct hikaru_box box = shown[which][place].geometry;
                    struct client *over = which == 0 ? from[place].client : same[place].client;
                    session_point(session, box.x + box.width / 2 + round, box.y + box.height / 2);
                    assert(client_sync(over));
                    if (client_dragged_over(over) != (place == side)) {
                        fprintf(stderr, "a drag from %d was%s over a window of %d\n", side,
                            client_dragged_over(over) ? "" : " not", place);
                        abort();
                    }
                }
            }
        }
        /* Nor when the program gives up its seat meanwhile, and wlroots does
         * not know any more whose drag it is. */
        client_release_seat(from[side].client);
        session_point(session, shown[1][!side].geometry.x + 40, shown[1][!side].geometry.y + 40);
        assert(session->seat->drag != NULL && client_sync(same[!side].client));
        assert(!client_dragged_over(same[!side].client));
        session_point(session, shown[1][side].geometry.x + 40, shown[1][side].geometry.y + 40);
        assert(client_sync(same[side].client) && client_dragged_over(same[side].client));
        /* The other place takes no drop. The drag just ends. */
        session_point(session, shown[0][!side].geometry.x + 50, shown[0][!side].geometry.y + 50);
        session_press(session, false);
        assert(session->seat->drag == NULL && client_sync(from[side].client) && client_sync(from[!side].client));
        assert(!client_dragged_over(from[!side].client));
        client_end_drag(from[side].client);
        client_take_seat(from[side].client);
        /* And the pointer is anybody's again. */
        session_point(session, shown[0][!side].geometry.x + 60, shown[0][!side].geometry.y + 60);
        assert(client_sync(from[!side].client) && client_has_pointer(from[!side].client));
    }
    for (int place = 0; place < 2; ++place) {
        stop(&from[place]);
        stop(&same[place]);
    }
}

/* A program that has the keyboard may ask for the seat only then, and wlroots
 * takes it from there. It is not to find what others have copied. */
static void test_late_seat(struct session *session) {
    struct program editor = start(session, NULL), browser = start(session, "browser");
    for (int pick = COPIED; pick <= MARKED; ++pick) {
        focus(session, &browser);
        client_copy(browser.client, pick, "browser");
        focus(session, &editor);
        client_copy_bytes(editor.client, pick, "text/plain;charset=utf-8\ntext/of-here", "here", 4);
    }
    const char *paths[] = { hikaru_jails_path(&session->jails, "bank"), hikaru_jails_path(&session->jails, "browser"),
        session->socket };
    const char *own[] = { NULL, "browser", "here" };
    for (int index = 0; index < 3; ++index) {
        focus(session, &editor);
        struct client *late = client_connect_seatless(paths[index], session_pump, session);
        assert(late != NULL);
        window_open(late, "org.example.late", GREY);
        session_act(session, HIKARU_ACTION_FOCUS_VIEW, session->core.views[session->core.view_count - 1].id);
        assert(client_sync(late));
        client_take_seat(late);
        EXPECT_PASTE(late, COPIED, own[index]);
        EXPECT_PASTE(late, MARKED, own[index]);
        assert((strstr(client_ever_offered(late), "text/of-here") != NULL) == (index == 2));
        client_disconnect(late);
    }
    stop(&editor);
    stop(&browser);
}

/* Many places at once, and programs that come and go. */
static void test_many(struct session *session) {
    struct program editor = start(session, NULL);
    focus(session, &editor);
    client_copy(editor.client, COPIED, "here");
    for (int round = 0; round < 3; ++round) {
        struct program browser = start(session, "browser"), bank = start(session, "bank");
        focus(session, &bank);
        client_copy(bank.client, MARKED, "bank");
        client_copy(bank.client, COPIED, "bank");
        focus(session, &browser);
        EXPECT_PASTE(browser.client, COPIED, NULL);
        client_copy(browser.client, COPIED, "browser");
        /* It has the keyboard when it quits, and its place is gone with it. */
        stop(&browser);
        assert(client_sync(bank.client) && client_sync(editor.client));
        stop(&bank);
        assert(session->core.clipboard_count == 1);
        focus(session, &editor);
        EXPECT_PASTE(editor.client, COPIED, "here");
        EXPECT_PASTE(editor.client, MARKED, NULL);
    }
    stop(&editor);
    assert(session->core.clipboard_count == 0 && hikaru_state_is_valid(&session->core));
}

/* ---- a text that the user carries ---- */

/* Super+Ctrl+C where the keyboard is, until the program has answered. */
static enum hikaru_carry_phase take(struct session *session) {
    session_type_super_ctrl(session, KEY_C);
    const time_t deadline = time(NULL) + 10;
    while (session->core.carry.phase == HIKARU_CARRY_TAKING) {
        assert(time(NULL) < deadline);
        clients_turn();
    }
    return session->core.carry.phase;
}

static void give(struct session *session, const struct program *program) {
    focus(session, program);
    session_type_super_ctrl(session, KEY_V);
    assert(client_sync(program->client));
}

static void test_carrying(struct session *session) {
    struct program editor = start(session, NULL), browser = start(session, "browser"), bank = start(session, "bank");
    focus(session, &editor);
    client_copy(editor.client, COPIED, "https://example.org/za\xc5\xbc\xc3\xb3\xc5\x82\xc4\x87");
    const int keys = client_key_events(editor.client);
    assert(take(session) == HIKARU_CARRY_TAKEN && session->core.carry.length == 26);
    /* Nothing got to the program but Ctrl and Super themselves. */
    assert(client_sync(editor.client) && client_key_events(editor.client) == keys + 4);
    focus(session, &browser);
    EXPECT_PASTE(browser.client, COPIED, NULL);
    client_copy(browser.client, COPIED, "browser");
    give(session, &browser);
    assert(client_copy_replaced(browser.client, COPIED));
    assert(strcmp(client_offered(browser.client, COPIED), "text/plain;charset=utf-8\nUTF8_STRING\ntext/plain\n") == 0);
    for (int again = 0; again < 2; ++again) {
        EXPECT_PASTE(browser.client, COPIED, "https://example.org/za\xc5\xbc\xc3\xb3\xc5\x82\xc4\x87");
    }
    EXPECT_PASTE(browser.client, MARKED, NULL);
    /* Only there, and only once. The program that copied it keeps its copy. */
    give(session, &bank);
    EXPECT_PASTE(bank.client, COPIED, NULL);
    focus(session, &editor);
    assert(!client_copy_replaced(editor.client, COPIED) && strstr(client_offered(editor.client, COPIED), "UTF8") == NULL);

    /* From a jail to this system. What it copied by the time of the key counts,
     * without what a terminal would obey. */
    focus(session, &browser);
    client_copy(browser.client, COPIED, "echo \x1b[201~\r\nrm -rf ~\x9b\n");
    assert(take(session) == HIKARU_CARRY_NONE);
    client_copy(browser.client, COPIED, "echo \x1b[201~\r\nrm -rf ~\xc2\x9b\n");
    assert(take(session) == HIKARU_CARRY_TAKEN);
    client_copy(browser.client, COPIED, "something else");
    /* In its own place there is nothing to give. */
    session_type_super_ctrl(session, KEY_V);
    assert(session->core.carry.phase == HIKARU_CARRY_TAKEN && client_sync(browser.client));
    EXPECT_PASTE(browser.client, COPIED, "something else");
    give(session, &editor);
    EXPECT_PASTE(editor.client, COPIED, "echo [201~\nrm -rf ~\n");
    /* And on into another jail: Hikaru has the text itself now. */
    assert(take(session) == HIKARU_CARRY_TAKEN);
    give(session, &bank);
    EXPECT_PASTE(bank.client, COPIED, "echo [201~\nrm -rf ~\n");
    /* What the user copies later takes its place. */
    client_copy(bank.client, COPIED, "bank");
    EXPECT_PASTE(bank.client, COPIED, "bank");
    focus(session, &editor);
    EXPECT_PASTE(editor.client, COPIED, "echo [201~\nrm -rf ~\n");

    /* A program that pastes and closes its end takes nobody down. */
    char *much = malloc(HIKARU_TEXT_LIMIT + 2);
    assert(much != NULL);
    memset(much, 'x', HIKARU_TEXT_LIMIT + 1);
    much[HIKARU_TEXT_LIMIT + 1] = '\0';
    focus(session, &browser);
    client_copy(browser.client, COPIED, much);
    assert(take(session) == HIKARU_CARRY_NONE);
    much[HIKARU_TEXT_LIMIT] = '\0';
    client_copy(browser.client, COPIED, much);
    assert(take(session) == HIKARU_CARRY_TAKEN && session->core.carry.length == HIKARU_TEXT_LIMIT);
    give(session, &editor);
    assert(client_paste_and_leave(editor.client, COPIED));
    EXPECT_PASTE(editor.client, COPIED, much);
    free(much);

    /* Pictures stay where they are, also when there was a text before. */
    focus(session, &editor);
    client_copy(editor.client, COPIED, "text");
    assert(take(session) == HIKARU_CARRY_TAKEN);
    client_copy_bytes(editor.client, COPIED, "image/svg+xml\ntext/html", "<svg/>", 6);
    assert(take(session) == HIKARU_CARRY_NONE);
    give(session, &bank);
    EXPECT_PASTE(bank.client, COPIED, "bank");
    /* The given text goes with the last program of the place. */
    focus(session, &editor);
    client_copy(editor.client, COPIED, "secret");
    assert(take(session) == HIKARU_CARRY_TAKEN);
    give(session, &bank);
    stop(&bank);
    bank = start(session, "bank");
    focus(session, &bank);
    EXPECT_PASTE(bank.client, COPIED, NULL);
    stop(&editor);
    stop(&browser);
    stop(&bank);
}

/* Programs that do not answer, and things that come in between. */
static void test_carrying_goes_wrong(struct session *session) {
    struct program editor = start(session, NULL), browser = start(session, "browser");
    struct client *desktop = client_connect(session->socket, session_pump, session);
    assert(desktop != NULL);
    focus(session, &editor);
    client_copy(editor.client, COPIED, "here");
    focus(session, &browser);
    client_copy(browser.client, COPIED, "browser");
    client_ignore_pastes(browser.client);
    /* Nobody waits for it: another take goes first. */
    session_type_super_ctrl(session, KEY_C);
    assert(session->core.carry.phase == HIKARU_CARRY_TAKING);
    session_type_super_ctrl(session, KEY_V);
    assert(session->core.carry.phase == HIKARU_CARRY_TAKING);
    focus(session, &editor);
    assert(take(session) == HIKARU_CARRY_TAKEN && session->core.carry.from[0] == '\0');
    /* After three seconds there is nothing to carry. */
    focus(session, &browser);
    const time_t before = time(NULL);
    assert(take(session) == HIKARU_CARRY_NONE && time(NULL) - before >= 2);
    give(session, &editor);
    EXPECT_PASTE(editor.client, COPIED, "here");
    /* It quits instead. */
    focus(session, &browser);
    session_type_super_ctrl(session, KEY_C);
    stop(&browser);
    assert(session->core.carry.phase != HIKARU_CARRY_TAKEN);
    browser = start(session, "browser");

    /* A menu of the desktop has the keyboard: Ctrl+V would go there. */
    focus(session, &browser);
    client_copy(browser.client, COPIED, "browser");
    assert(take(session) == HIKARU_CARRY_TAKEN);
    struct window *menu = window_panel(desktop, PANEL_MENU, 40, GREY);
    assert(client_sync(desktop) && client_has_keyboard(desktop));
    session_type_super_ctrl(session, KEY_V);
    assert(client_sync(desktop));
    EXPECT_PASTE(desktop, COPIED, "browser");
    assert(take(session) == HIKARU_CARRY_TAKEN && session->core.carry.from[0] == '\0');
    window_close(menu);
    assert(client_sync(desktop) && client_sync(browser.client));

    /* The lock forgets it, asked for or there already. */
    for (int answered = 0; answered < 2; ++answered) {
        focus(session, &editor);
        client_copy(editor.client, COPIED, "here");
        session_type_super_ctrl(session, KEY_C);
        if (answered) assert(take(session) == HIKARU_CARRY_TAKEN);
        client_lock(desktop);
        client_cover(desktop, RED);
        assert(session->core.carry.phase == HIKARU_CARRY_NONE);
        session_type_super_ctrl(session, KEY_C);
        assert(session->core.carry.phase == HIKARU_CARRY_NONE);
        client_unlock(desktop);
        give(session, &browser);
        EXPECT_PASTE(browser.client, COPIED, "browser");
    }

    /* Nobody has the keyboard. */
    window_close(editor.window);
    window_close(browser.window);
    session_type_super_ctrl(session, KEY_C);
    session_type_super_ctrl(session, KEY_V);
    assert(session->core.carry.phase == HIKARU_CARRY_NONE && hikaru_state_is_valid(&session->core));
    client_disconnect(desktop);
    stop(&editor);
    stop(&browser);
}

int main(void) {
    static struct session session;
    alarm(55);
    session_start(&session, CONFIG, 800, 600);
    test_one_place(&session);
    test_places(&session);
    test_outdated_offers(&session);
    test_keyboard_elsewhere(&session);
    test_drags(&session);
    test_late_seat(&session);
    test_many(&session);
    test_carrying(&session);
    test_carrying_goes_wrong(&session);
    session_finish(&session);
    puts("Every place pasted what was copied there, and nothing else.");
    return 0;
}
