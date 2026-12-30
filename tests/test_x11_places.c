/* X11 programs are part of this system, and copy and paste with the native
 * ones (ADR 0003). A jail has a clipboard of its own (ADR 0032), and the seat
 * only room for one: what was copied in X11 has to be there again after a
 * visit to a window of the jail. */
#include <assert.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wlr/types/wlr_seat.h>

#include "hikaru_evdev.h"
#include "scene_client.h"
#include "scene_session.h"

#define GREEN 0x20cc20u
#define CONFIG "border 2\nfocus-follows-mouse off\njail browser #5f87af\n"

extern char **environ;

struct program {
    struct client *client;
    int view;
};

static struct program start(struct session *session, const char *path) {
    struct program program = { .client = client_connect(path, session_pump, session) };
    assert(program.client != NULL);
    window_open(program.client, "org.example.test", GREEN);
    program.view = session->core.views[session->core.view_count - 1].id;
    return program;
}

static void focus(struct session *session, int view) {
    session_act(session, HIKARU_ACTION_FOCUS_VIEW, view);
    for (int turn = 0; turn < 5; ++turn) {
        clients_turn();
    }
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

#define EXPECT_PASTE(program, pick, expected) expect(client_paste((program).client, pick), expected, __LINE__)
#define EXPECT_X11_PASTE(selection, expected) expect(x11_paste(selection), expected, __LINE__)

/* An X11 program, which the session has to serve while it runs. Without input
 * or output (-1) it has none. */
static pid_t run(const char *const argv[], int input, int output) {
    posix_spawn_file_actions_t files;
    assert(posix_spawn_file_actions_init(&files) == 0);
    assert((input >= 0 ? posix_spawn_file_actions_adddup2(&files, input, 0) :
        posix_spawn_file_actions_addopen(&files, 0, "/dev/null", O_RDONLY, 0)) == 0);
    assert((output >= 0 ? posix_spawn_file_actions_adddup2(&files, output, 1) :
        posix_spawn_file_actions_addopen(&files, 1, "/dev/null", O_WRONLY, 0)) == 0);
    assert(posix_spawn_file_actions_addopen(&files, 2, "/dev/null", O_WRONLY, 0) == 0);
    pid_t child;
    assert(posix_spawnp(&child, argv[0], &files, NULL, (char *const *)argv, environ) == 0);
    posix_spawn_file_actions_destroy(&files);
    return child;
}

/* Neither end is for the program, which gets a copy of the one it needs. */
static void open_pipe(int ends[2]) {
    assert(pipe(ends) == 0 && fcntl(ends[0], F_SETFD, FD_CLOEXEC) == 0 && fcntl(ends[1], F_SETFD, FD_CLOEXEC) == 0);
}

static bool succeeded(pid_t child) {
    const time_t deadline = time(NULL) + 15;
    int status;
    while (waitpid(child, &status, WNOHANG) == 0) {
        assert(time(NULL) < deadline);
        clients_turn();
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static void x11_copy(const char *selection, const char *type, const char *text) {
    const char *const argv[] = { "xclip", "-selection", selection, "-t", type, "-i", NULL };
    int input[2];
    open_pipe(input);
    assert(write(input[1], text, strlen(text)) == (ssize_t)strlen(text));
    close(input[1]);
    const pid_t child = run(argv, input[0], -1);
    close(input[0]);
    assert(succeeded(child));
}

/* NULL when it was offered none. */
static char *x11_paste(const char *selection) {
    const char *const argv[] = { "xclip", "-selection", selection, "-t", "UTF8_STRING", "-o", NULL };
    int output[2];
    open_pipe(output);
    const pid_t child = run(argv, -1, output[1]);
    close(output[1]);
    const bool pasted = succeeded(child);
    char *text = calloc(1, 4096);
    assert(text != NULL && read(output[0], text, 4095) >= 0);
    close(output[0]);
    if (!pasted) {
        free(text);
        return NULL;
    }
    return text;
}

/* The X server and wlroots tell each other about a copy in their own time. */
static void wait_for_owner(const struct session *session, enum hikaru_selection selection, int owner) {
    const time_t deadline = time(NULL) + 15;
    while (hikaru_state_selection_owner(&session->core, selection, NULL) != owner) {
        if (time(NULL) >= deadline) {
            fprintf(stderr, "selection %d is of %d and not of %d\n", selection,
                hikaru_state_selection_owner(&session->core, selection, NULL), owner);
            abort();
        }
        clients_turn();
    }
}

static void wait_for_carry(const struct session *session, enum hikaru_carry_phase phase) {
    const time_t deadline = time(NULL) + 10;
    while (session->core.carry.phase != phase) {
        assert(time(NULL) < deadline);
        clients_turn();
    }
}

/* The first window to appear after this one. X11 programs also have some that
 * never do. */
static int wait_for_view(const struct session *session, int last) {
    const time_t deadline = time(NULL) + 15;
    for (;;) {
        for (int index = 0; index < session->core.view_count; ++index) {
            const struct hikaru_view *view = &session->core.views[index];
            if (view->id > last && view->mapped) {
                return view->id;
            }
        }
        assert(time(NULL) < deadline);
        clients_turn();
    }
}

int main(void) {
    static struct session session;
    alarm(55);
    session_start(&session, CONFIG, 800, 600);
    session_start_x11(&session);
    struct program editor = start(&session, session.socket);
    struct program browser = start(&session, hikaru_jails_path(&session.jails, "browser"));
    const pid_t eyes = run((const char *const[]){ "xeyes", NULL }, -1, -1);
    const int x11_view = wait_for_view(&session, browser.view);
    const int x11 = hikaru_shell_client_id(&session.shell, hikaru_xwayland_wl_client(&session.x11));
    assert(x11 >= 0 && hikaru_state_client_jail(&session.core, x11) == NULL);

    /* From X11 to this system and not to the jail, also after a visit there. */
    focus(&session, x11_view);
    x11_copy("clipboard", "UTF8_STRING", "za\xc5\xbc\xc3\xb3\xc5\x82\xc4\x87 in x11");
    x11_copy("primary", "UTF8_STRING", "marked in x11");
    wait_for_owner(&session, HIKARU_SELECTION_CLIPBOARD, x11);
    wait_for_owner(&session, HIKARU_SELECTION_PRIMARY, x11);
    for (int visit = 0; visit < 3; ++visit) {
        focus(&session, editor.view);
        EXPECT_PASTE(editor, COPIED, "za\xc5\xbc\xc3\xb3\xc5\x82\xc4\x87 in x11");
        EXPECT_PASTE(editor, MARKED, "marked in x11");
        focus(&session, browser.view);
        EXPECT_PASTE(browser, COPIED, NULL);
        EXPECT_PASTE(browser, MARKED, NULL);
        wait_for_owner(&session, HIKARU_SELECTION_CLIPBOARD, HIKARU_SELECTION_KEPT);
        wait_for_owner(&session, HIKARU_SELECTION_PRIMARY, HIKARU_SELECTION_KEPT);
    }
    assert(client_ever_offered(browser.client)[0] == '\0');
    /* X11 programs get it back from Hikaru. */
    focus(&session, x11_view);
    EXPECT_X11_PASTE("clipboard", "za\xc5\xbc\xc3\xb3\xc5\x82\xc4\x87 in x11");
    EXPECT_X11_PASTE("primary", "marked in x11");

    /* The text may still be on its way when the visit is over. */
    x11_copy("clipboard", "UTF8_STRING", "za\xc5\xbc\xc3\xb3\xc5\x82\xc4\x87 in x11");
    wait_for_owner(&session, HIKARU_SELECTION_CLIPBOARD, x11);
    session_act(&session, HIKARU_ACTION_FOCUS_VIEW, browser.view);
    session_act(&session, HIKARU_ACTION_FOCUS_VIEW, editor.view);
    assert(hikaru_state_selection_owner(&session.core, HIKARU_SELECTION_CLIPBOARD, NULL) == x11);
    assert(client_sync(editor.client));
    wait_for_owner(&session, HIKARU_SELECTION_CLIPBOARD, HIKARU_SELECTION_KEPT);
    assert(client_sync(editor.client));
    EXPECT_PASTE(editor, COPIED, "za\xc5\xbc\xc3\xb3\xc5\x82\xc4\x87 in x11");

    /* What is copied in the jail is nothing to them, whoever has the focus. */
    focus(&session, browser.view);
    client_copy(browser.client, COPIED, "browser");
    client_copy(browser.client, MARKED, "browser");
    EXPECT_X11_PASTE("clipboard", NULL);
    EXPECT_X11_PASTE("primary", NULL);
    focus(&session, x11_view);
    EXPECT_X11_PASTE("clipboard", "za\xc5\xbc\xc3\xb3\xc5\x82\xc4\x87 in x11");
    EXPECT_X11_PASTE("primary", "marked in x11");
    focus(&session, browser.view);
    EXPECT_PASTE(browser, COPIED, "browser");
    EXPECT_PASTE(browser, MARKED, "browser");

    /* Each side of this system replaces the copy of the other. */
    focus(&session, x11_view);
    x11_copy("clipboard", "UTF8_STRING", "again");
    wait_for_owner(&session, HIKARU_SELECTION_CLIPBOARD, x11);
    focus(&session, editor.view);
    EXPECT_PASTE(editor, COPIED, "again");
    client_copy(editor.client, COPIED, "from the editor");
    focus(&session, x11_view);
    EXPECT_X11_PASTE("clipboard", "from the editor");
    focus(&session, browser.view);
    focus(&session, x11_view);
    EXPECT_X11_PASTE("clipboard", "from the editor");

    /* Two keys carry a text between X11 and the jail, both ways. */
    session_type_super_ctrl(&session, KEY_C);
    wait_for_carry(&session, HIKARU_CARRY_TAKEN);
    focus(&session, browser.view);
    session_type_super_ctrl(&session, KEY_V);
    assert(client_sync(browser.client));
    EXPECT_PASTE(browser, COPIED, "from the editor");
    client_copy(browser.client, COPIED, "browser");
    session_type_super_ctrl(&session, KEY_C);
    wait_for_carry(&session, HIKARU_CARRY_TAKEN);
    focus(&session, x11_view);
    session_type_super_ctrl(&session, KEY_V);
    EXPECT_X11_PASTE("clipboard", "browser");

    /* A picture is only good as long as no jail gets the keyboard. */
    x11_copy("clipboard", "image/png", "not really");
    wait_for_owner(&session, HIKARU_SELECTION_CLIPBOARD, x11);
    focus(&session, editor.view);
    assert(strcmp(client_offered(editor.client, COPIED), "image/png\n") == 0);
    expect(client_paste_as(editor.client, COPIED, "image/png", NULL), "not really", __LINE__);
    focus(&session, browser.view);
    assert(hikaru_state_selection_owner(&session.core, HIKARU_SELECTION_CLIPBOARD, NULL) == HIKARU_SELECTION_NONE);
    focus(&session, editor.view);
    EXPECT_PASTE(editor, COPIED, NULL);

    /* Should X11 ever set something while the jail has the keyboard, it does
     * not get there. */
    focus(&session, x11_view);
    hikaru_shell_enter_keyboard(&session.shell, hikaru_shell_view_surface(&session.shell, browser.view));
    x11_copy("clipboard", "text/astray", "astray");
    x11_copy("primary", "text/astray", "astray");
    for (int turn = 0; turn < 100; ++turn) {
        clients_turn();
    }
    EXPECT_PASTE(browser, COPIED, "browser");
    EXPECT_PASTE(browser, MARKED, "browser");
    assert(strstr(client_ever_offered(browser.client), "text/astray") == NULL && hikaru_state_is_valid(&session.core));
    assert(hikaru_state_selection_owner(&session.core, HIKARU_SELECTION_CLIPBOARD, NULL) == HIKARU_SELECTION_NONE);

    /* The X server may go at any time. */
    focus(&session, browser.view);
    focus(&session, x11_view);
    x11_copy("clipboard", "UTF8_STRING", "last");
    x11_copy("primary", "UTF8_STRING", "last");
    wait_for_owner(&session, HIKARU_SELECTION_CLIPBOARD, x11);
    wait_for_owner(&session, HIKARU_SELECTION_PRIMARY, x11);
    hikaru_xwayland_finish(&session.x11);
    focus(&session, editor.view);
    EXPECT_PASTE(editor, COPIED, NULL);
    EXPECT_PASTE(editor, MARKED, NULL);
    focus(&session, browser.view);
    EXPECT_PASTE(browser, COPIED, "browser");
    assert(hikaru_state_is_valid(&session.core));

    int status;
    kill(eyes, SIGTERM);
    assert(waitpid(eyes, &status, 0) == eyes);
    client_disconnect(editor.client);
    client_disconnect(browser.client);
    session_finish(&session);
    puts("X11 programs shared the clipboard of this system, and nobody that of the jail.");
    return 0;
}
