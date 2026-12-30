/* Clipboards (ADR 0032): this system and each jail have one of their own, and
 * a program is never offered what was copied in another place. The clients
 * here run where Hikaru runs; a real jail is in the FreeBSD session test
 * (.github/ci/freebsd-seat.sh). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wlr/types/wlr_seat.h>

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
        /* The other place takes no drop. The drag just ends. */
        session_point(session, shown[0][!side].geometry.x + 50, shown[0][!side].geometry.y + 50);
        session_press(session, false);
        assert(session->seat->drag == NULL && client_sync(from[side].client) && client_sync(from[!side].client));
        assert(!client_dragged_over(from[!side].client));
        client_end_drag(from[side].client);
        /* And the pointer is anybody's again. */
        session_point(session, shown[0][!side].geometry.x + 60, shown[0][!side].geometry.y + 60);
        assert(client_sync(from[!side].client) && client_has_pointer(from[!side].client));
    }
    for (int place = 0; place < 2; ++place) {
        stop(&from[place]);
        stop(&same[place]);
    }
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

int main(void) {
    static struct session session;
    alarm(55);
    session_start(&session, CONFIG, 800, 600);
    test_one_place(&session);
    test_places(&session);
    test_outdated_offers(&session);
    test_keyboard_elsewhere(&session);
    test_drags(&session);
    test_many(&session);
    session_finish(&session);
    puts("Every place pasted what was copied there, and nothing else.");
    return 0;
}
