/* Windows from jails (ADR 0031): the socket that each jail gets, what its
 * clients see there, and that nothing they draw is without a frame. The
 * clients here run where Hikaru runs; a real jail is in the FreeBSD session
 * test (.github/ci/freebsd-seat.sh). */
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wlr/backend/headless.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>

#include "scene_client.h"
#include "scene_session.h"

#define GREEN 0x20cc20u
#define GREY 0x808080u
#define YELLOW 0xcccc20u
#define BLUE 0x5f87afu
#define BROWN 0xaf875fu
#define PAPER 0xf1eee8u
#define SMOKE 0x2c2c30u
#define RED 0xe0283cu

#define CONFIG "border 2\ngap-inner 0\ngap-outer 0\nanimation-ms 0\nfocus-follows-mouse off\n"
#define JAILS "jail browser #5f87af\njail bank #af875f\n"

#define WIDTH 800
#define HEIGHT 600

static struct client *connect_to(struct session *session, const char *jail) {
    const char *path = jail != NULL ? hikaru_jails_path(&session->jails, jail) : session->socket;
    struct client *client = path != NULL ? client_connect(path, session_pump, session) : NULL;
    assert(client != NULL);
    return client;
}

/* Every pixel of a ring of this width along the inside of the box. */
static bool ring_is(const struct picture *picture, struct hikaru_box box, int width, uint32_t color) {
    for (int y = box.y; y < box.y + box.height; ++y) {
        for (int x = box.x; x < box.x + box.width; ++x) {
            const bool inside = x >= box.x + width && x < box.x + box.width - width &&
                y >= box.y + width && y < box.y + box.height - width;
            if (!inside && picture_at(picture, x, y) != color) {
                fprintf(stderr, "ring %d,%d %dx%d: %06x at %d,%d instead of %06x\n", box.x, box.y, box.width,
                    box.height, picture_at(picture, x, y), x, y, color);
                return false;
            }
        }
    }
    return true;
}

static struct hikaru_box shrink(struct hikaru_box box, int width) {
    return (struct hikaru_box){
        .x = box.x + width, .y = box.y + width, .width = box.width - width * 2, .height = box.height - width * 2
    };
}

static bool contains(const struct picture *picture, uint32_t color) {
    for (int index = 0; index < picture->width * picture->height; ++index) {
        if (picture->pixels[index] == color) {
            return true;
        }
    }
    return false;
}

static struct hikaru_view_presentation shown(const struct session *session, int view) {
    struct hikaru_view_presentation presentation;
    assert(hikaru_state_view_presentation(&session->core, view, &presentation) && presentation.visible);
    return presentation;
}

static int newest_view(const struct session *session) {
    return session->core.views[session->core.view_count - 1].id;
}

/* Border, frame, and content of a view, from the outside in. */
static void expect_window(const struct session *session, struct client *watcher, int view, uint32_t border,
        uint32_t frame, uint32_t content) {
    const struct hikaru_box box = shown(session, view).geometry;
    struct picture picture = client_capture(watcher);
    assert(ring_is(&picture, box, 2, border));
    if (frame != 0) {
        assert(ring_is(&picture, shrink(box, 2), HIKARU_JAIL_FRAME_PX, frame));
    }
    assert(ring_is(&picture, shrink(box, frame != 0 ? 2 + HIKARU_JAIL_FRAME_PX : 2), 1, content));
    picture_free(&picture);
}

/* What a jail does not get: ways out of its windows, and out of its place. */
static void test_globals(struct session *session) {
    struct client *host = connect_to(session, NULL), *jailed = connect_to(session, "browser");
    static const char *const hidden[] = {
        "zwlr_layer_shell_v1", "ext_session_lock_manager_v1", "zwlr_screencopy_manager_v1",
        "zwp_input_method_manager_v2", "wp_security_context_manager_v1", "zwlr_output_manager_v1",
        "zwlr_output_power_manager_v1", "zwlr_gamma_control_manager_v1",
        "zwp_keyboard_shortcuts_inhibit_manager_v1", "ext_idle_notifier_v1"
    };
    static const char *const needed[] = {
        "wl_compositor", "wl_subcompositor", "wl_shm", "wl_seat", "wl_output", "xdg_wm_base",
        "wl_data_device_manager", "zwp_primary_selection_device_manager_v1", "zxdg_decoration_manager_v1",
        "org_kde_kwin_server_decoration_manager", "wp_viewporter", "wp_fractional_scale_manager_v1",
        "wp_cursor_shape_manager_v1", "zwp_text_input_manager_v3", "zxdg_output_manager_v1",
        "xdg_activation_v1", "zwp_idle_inhibit_manager_v1", "zwp_tablet_manager_v2",
        "zwp_pointer_constraints_v1", "zwp_relative_pointer_manager_v1", "zwp_pointer_gestures_v1",
        "wp_content_type_manager_v1", "wp_single_pixel_buffer_manager_v1", "wp_color_manager_v1"
    };
    for (size_t index = 0; index < sizeof(hidden) / sizeof(hidden[0]); ++index) {
        assert(client_sees(host, hidden[index]) && !client_sees(jailed, hidden[index]));
    }
    for (size_t index = 0; index < sizeof(needed) / sizeof(needed[0]); ++index) {
        assert(client_sees(host, needed[index]) && client_sees(jailed, needed[index]));
    }
    /* A global that is new here is hidden from jails until somebody has
     * thought about it, and then belongs into one of the lists above. */
    for (int index = 0; index < client_global_count(host); ++index) {
        const char *name = client_global(host, index);
        bool known = false;
        for (size_t other = 0; other < sizeof(hidden) / sizeof(hidden[0]); ++other) {
            known = known || strcmp(name, hidden[other]) == 0;
        }
        for (size_t other = 0; other < sizeof(needed) / sizeof(needed[0]); ++other) {
            known = known || strcmp(name, needed[other]) == 0;
        }
        if (!known) {
            fprintf(stderr, "%s: %s to jails\n", name, client_sees(jailed, name) ? "shown" : "hidden");
        }
        assert(known || !client_sees(jailed, name));
    }
    /* Knowing the number does not help. */
    client_bind_screencopy(jailed, client_global_number(host, "zwlr_screencopy_manager_v1"));
    assert(!client_sync(jailed) && !client_alive(jailed));
    client_disconnect(jailed);
    client_disconnect(host);
}

static void test_window_frames(struct session *session) {
    struct client *host = connect_to(session, NULL), *jailed = connect_to(session, "browser");
    struct window *window = window_open(jailed, "jailed", GREY);
    const int view = newest_view(session);
    int width, height;
    window_given_size(window, &width, &height);
    assert(width == WIDTH - 12 && height == HEIGHT - 12);
    expect_window(session, host, view, PAPER, BLUE, GREY);

    /* Whatever it draws, it draws inside. */
    window_draw(window, WIDTH + 300, HEIGHT + 300);
    expect_window(session, host, view, PAPER, BLUE, GREY);
    window_geometry(window, 40, 30, 100, 100);
    expect_window(session, host, view, PAPER, BLUE, GREY);
    window_geometry(window, 0, 0, WIDTH + 300, HEIGHT + 300);
    window_attach(window, -50, -50, WIDTH + 400, HEIGHT + 400, YELLOW);
    expect_window(session, host, view, PAPER, BLUE, YELLOW);
    window_close(window);

    /* Nor in any arrangement. */
    window = window_open(jailed, "jailed", GREY);
    struct window *other = window_open(host, "host", GREEN);
    const int jail_view = session->core.views[0].id, host_view = newest_view(session);
    expect_window(session, host, jail_view, PAPER, BLUE, GREY);
    expect_window(session, host, host_view, RED, 0, GREEN);
    window_fullscreen(window, true);
    assert(shown(session, jail_view).geometry.width == WIDTH && shown(session, jail_view).geometry.height == HEIGHT);
    expect_window(session, host, jail_view, PAPER, BLUE, GREY);
    window_fullscreen(window, false);
    window_maximize(window, true);
    expect_window(session, host, jail_view, PAPER, BLUE, GREY);
    window_maximize(window, false);
    struct hikaru_change_set changes;
    assert(hikaru_state_view_float(&session->core, jail_view, 100, 80, 300, 200, &changes));
    hikaru_shell_reconcile(&session->shell, &changes);
    assert(client_sync(jailed) && client_sync(jailed));
    expect_window(session, host, jail_view, PAPER, BLUE, GREY);
    window_draw(window, 500, 400);
    expect_window(session, host, jail_view, PAPER, BLUE, GREY);
    window_close(other);

    /* Another jail, another color, and red for one without a line. */
    struct client *bank = connect_to(session, "bank");
    struct window *account = window_open(bank, "bank", GREEN);
    const int bank_view = newest_view(session);
    session_act(session, HIKARU_ACTION_FOCUS_VIEW, bank_view);
    session_act(session, HIKARU_ACTION_FULLSCREEN, 0);
    assert(client_sync(bank) && client_sync(bank));
    expect_window(session, host, bank_view, PAPER, BROWN, GREEN);
    session_reload(session, CONFIG "jail browser #5f87af\njail bank #102030\n");
    expect_window(session, host, bank_view, PAPER, 0x102030, GREEN);
    session_reload(session, CONFIG "jail browser #5f87af\n");
    expect_window(session, host, bank_view, PAPER, RED, GREEN);
    assert(hikaru_jails_path(&session->jails, "bank") == NULL && client_alive(bank));
    session_reload(session, CONFIG JAILS);
    expect_window(session, host, bank_view, PAPER, BROWN, GREEN);

    /* Without a border the frame is all there is. */
    session_reload(session, "border 0\n" JAILS);
    assert(client_sync(bank) && client_sync(bank));
    struct picture picture = client_capture(host);
    assert(ring_is(&picture, (struct hikaru_box){ .width = WIDTH, .height = HEIGHT }, HIKARU_JAIL_FRAME_PX, BROWN));
    picture_free(&picture);
    session_reload(session, CONFIG JAILS);
    window_close(account);
    window_close(window);
    client_disconnect(bank);
    client_disconnect(jailed);
    client_disconnect(host);
}

/* The frame around what is to be seen of a menu; the menu is inside. */
static void expect_menu_on(struct client *watcher, int output, int x, int y, int width, int height, uint32_t frame,
        uint32_t content) {
    const struct hikaru_box box = {
        .x = x - HIKARU_JAIL_FRAME_PX, .y = y - HIKARU_JAIL_FRAME_PX,
        .width = width + HIKARU_JAIL_FRAME_PX * 2, .height = height + HIKARU_JAIL_FRAME_PX * 2
    };
    struct picture picture = client_capture_output(watcher, output);
    assert(ring_is(&picture, box, HIKARU_JAIL_FRAME_PX, frame));
    assert(ring_is(&picture, shrink(box, HIKARU_JAIL_FRAME_PX), 1, content));
    picture_free(&picture);
}

static void expect_menu(struct client *watcher, int x, int y, int width, int height, uint32_t frame, uint32_t content) {
    expect_menu_on(watcher, 0, x, y, width, height, frame, content);
}

static void test_menu_frames(struct session *session) {
    struct client *host = connect_to(session, NULL), *jailed = connect_to(session, "browser");
    struct window *window = window_open(jailed, "jailed", GREY);
    const int view = newest_view(session);
    /* The content of the window begins at 6,6. */
    struct window *menu = window_popup(window, 50, 60, 100, 80, YELLOW, false);
    expect_menu(host, 56, 66, 100, 80, BLUE, YELLOW);
    struct window *inner = window_popup(menu, 90, 10, 60, 40, GREEN, false);
    expect_menu(host, 146, 76, 60, 40, BLUE, GREEN);
    window_close(inner);
    /* Larger than it said, and than the part it calls its own. */
    window_draw(menu, 300, 200);
    expect_menu(host, 56, 66, 300, 200, BLUE, YELLOW);
    window_geometry(menu, 20, 20, 30, 40);
    expect_menu(host, 56, 66, 30, 40, BLUE, YELLOW);
    window_close(menu);

    /* Over the edge: cut so that the frame is whole, or moved there. */
    menu = window_popup(window, 700, 500, 100, 80, YELLOW, false);
    expect_menu(host, 706, 506, WIDTH - 4 - 706, 80, BLUE, YELLOW);
    window_close(menu);
    menu = window_sliding_popup(window, 700, 540, 100, 80, YELLOW);
    expect_menu(host, WIDTH - 104, HEIGHT - 84, 100, 80, BLUE, YELLOW);
    window_close(menu);
    /* As large as the screen, to look like somebody else's. */
    menu = window_popup(window, -500, -500, 2000, 2000, GREEN, false);
    expect_menu(host, 4, 4, WIDTH - 8, HEIGHT - 8, BLUE, GREEN);
    window_close(menu);
    /* Off the output, where another one may be: nothing there. */
    menu = window_popup(window, 2000, 50, 100, 80, YELLOW, false);
    struct picture picture = client_capture(host);
    assert(!contains(&picture, YELLOW));
    picture_free(&picture);
    struct wlr_scene_node *scene = &session->outputs.scene->tree.node;
    assert(wlr_scene_node_at(scene, 60, 70, NULL, NULL) != NULL);
    for (int offset = 0; offset < 2100; offset += 20) {
        assert(wlr_scene_node_at(scene, WIDTH + offset, 100, NULL, NULL) == NULL);
    }
    window_close(menu);

    /* The window moves, and the menu with it. */
    struct hikaru_change_set changes;
    assert(hikaru_state_view_float(&session->core, view, 100, 80, 400, 300, &changes));
    hikaru_shell_reconcile(&session->shell, &changes);
    assert(client_sync(jailed) && client_sync(jailed));
    menu = window_popup(window, 350, 50, 100, 80, YELLOW, false);
    expect_menu(host, 456, 136, 100, 80, BLUE, YELLOW);
    assert(hikaru_state_view_float(&session->core, view, 395, 80, 400, 300, &changes));
    hikaru_shell_reconcile(&session->shell, &changes);
    assert(client_sync(jailed));
    expect_menu(host, 751, 136, WIDTH - 4 - 751, 80, BLUE, YELLOW);
    session_reload(session, CONFIG "jail browser #102030\n");
    expect_menu(host, 751, 136, WIDTH - 4 - 751, 80, 0x102030, YELLOW);
    session_reload(session, CONFIG JAILS);
    window_close(menu);
    window_close(window);

    /* Menus of this system have none. */
    window = window_open(host, "host", GREY);
    menu = window_popup(window, 50, 60, 100, 80, YELLOW, false);
    picture = client_capture(host);
    assert(ring_is(&picture, (struct hikaru_box){ .x = 52, .y = 62, .width = 100, .height = 80 }, 1, YELLOW));
    assert(!contains(&picture, BLUE));
    picture_free(&picture);
    window_close(menu);
    window_close(window);
    client_disconnect(jailed);
    client_disconnect(host);
}

/* The same on a second monitor, which is somewhere else in the layout, and
 * nothing of it on the first. */
static void test_second_output(struct session *session) {
    struct client *host = connect_to(session, NULL), *jailed = connect_to(session, "browser");
    assert(wlr_headless_add_output(session->backend, WIDTH, HEIGHT) != NULL);
    assert(client_sync(host) && client_sync(jailed) && session->core.output_count == 2);
    struct hikaru_box second;
    assert(hikaru_state_output_geometry(&session->core, session->core.outputs[1].id, &second) && second.x == WIDTH);
    session_act(session, HIKARU_ACTION_FOCUS_OUTPUT, session->core.outputs[1].id);
    struct window *window = window_open(jailed, "jailed", GREY);
    assert(shown(session, newest_view(session)).geometry.x == WIDTH);
    struct window *menu = window_popup(window, 700, 50, 100, 80, YELLOW, false);
    expect_menu_on(host, 1, 706, 56, WIDTH - 4 - 706, 80, BLUE, YELLOW);
    window_close(menu);
    menu = window_popup(window, -100, 50, 200, 80, YELLOW, false);
    expect_menu_on(host, 1, 4, 56, 102, 80, BLUE, YELLOW);
    struct picture picture = client_capture(host);
    assert(!contains(&picture, YELLOW) && !contains(&picture, BLUE));
    picture_free(&picture);
    window_close(menu);
    window_close(window);
    client_disconnect(jailed);
    client_disconnect(host);
}

static const struct wlr_output_cursor *cursor_in_sight(const struct session *session) {
    const struct hikaru_output_binding *binding = wl_container_of(session->outputs.outputs.next, binding, link);
    const struct wlr_output_cursor *cursor;
    wl_list_for_each(cursor, &binding->output->cursors, link) {
        if (cursor->visible) {
            return cursor;
        }
    }
    return NULL;
}

static bool cursor_is(const struct session *session, uint32_t size) {
    const struct wlr_output_cursor *cursor = cursor_in_sight(session);
    return cursor != NULL && cursor->width == size && cursor->height == size;
}

/* A cursor and the picture of a drag are over everything and have no frame. */
static void test_cursor_and_drag(struct session *session) {
    struct client *host = connect_to(session, NULL), *jailed = connect_to(session, "browser");
    struct window *window = window_open(host, "host", GREEN);
    session_point(session, 400, 300);
    assert(client_sync(host));
    client_cursor(host, 200, 200, 0, 0);
    assert(cursor_is(session, 200) && session->input.jail_cursor == NULL);
    window_close(window);

    window = window_open(jailed, "jailed", GREY);
    session_point(session, 401, 300);
    assert(client_sync(jailed));
    client_cursor(jailed, 30, 30, 10, 10);
    assert(cursor_is(session, 30) && session->input.jail_cursor != NULL);
    client_cursor_change(jailed, HIKARU_JAIL_CURSOR_MAX, HIKARU_JAIL_CURSOR_MAX, 0, 0);
    assert(cursor_is(session, HIKARU_JAIL_CURSOR_MAX));
    static const int refused[][4] = {
        { 200, 30, 0, 0 }, { 30, 200, 0, 0 }, { 30, 30, -20, 0 }, { 30, 30, 0, -1 }, { 30, 30, 500, 0 }, { 30, 30, 0, 500 }
    };
    for (size_t index = 0; index < sizeof(refused) / sizeof(refused[0]); ++index) {
        client_cursor(jailed, 30, 30, 10, 10);
        assert(cursor_is(session, 30));
        client_cursor(jailed, refused[index][0], refused[index][1], refused[index][2], refused[index][3]);
        assert(session->input.jail_cursor == NULL && !cursor_is(session, 30) && cursor_in_sight(session) != NULL);
        assert(cursor_in_sight(session)->width < 100 && cursor_in_sight(session)->height < 100);
        /* It is told no and changes it afterwards. */
        client_cursor_change(jailed, 200, 200, 0, 0);
        assert(cursor_in_sight(session)->width < 100);
    }
    /* Set as one thing, changed into another. */
    static const int changed[][4] = { { 200, 200, 0, 0 }, { 30, 30, 11, 0 }, { 30, 30, 0, -200 } };
    for (size_t index = 0; index < sizeof(changed) / sizeof(changed[0]); ++index) {
        client_cursor(jailed, 30, 30, 10, 10);
        assert(cursor_is(session, 30));
        client_cursor_change(jailed, changed[index][0], changed[index][1], changed[index][2], changed[index][3]);
        assert(session->input.jail_cursor == NULL && !cursor_is(session, 30));
        assert(cursor_in_sight(session)->width < 100);
    }

    session_press(session, true);
    assert(client_sync(jailed));
    client_drag(jailed, window, true, 300, 300, YELLOW);
    assert(session->seat->drag != NULL && session->shell.drag_icon == NULL);
    struct picture picture = client_capture(host);
    assert(!contains(&picture, YELLOW));
    picture_free(&picture);
    session_press(session, false);
    assert(client_sync(jailed) && session->seat->drag == NULL);
    window_close(window);
    client_disconnect(jailed);
    client_disconnect(host);
}

static void click(struct session *session, struct client *client, int view) {
    const struct hikaru_box box = shown(session, view).geometry;
    session_point(session, box.x + box.width / 2, box.y + box.height / 2);
    session_press(session, true);
    session_press(session, false);
    assert(client_sync(client) && client_has_keyboard(client));
}

/* What the user types is for the window they chose. */
static void test_focus(struct session *session) {
    struct client *host = connect_to(session, NULL), *jailed = connect_to(session, "browser");
    struct window *mine = window_open(host, "host", GREEN);
    const int host_view = newest_view(session);
    struct window *theirs = window_open(jailed, "jailed", GREY);
    const int jail_view = newest_view(session);
    assert(client_sync(host) && client_has_keyboard(host) && !client_has_keyboard(jailed));
    /* Both have been used, so both have what a request needs. */
    click(session, jailed, jail_view);
    click(session, host, host_view);
    int width, height, now_width, now_height;
    window_given_size(theirs, &width, &height);
    struct hikaru_view *view = &session->core.views[hikaru_state_view_index_from_id(&session->core, jail_view)];
    for (int way = 0; way < 3; ++way) {
        view->urgent = false;
        if (way == 0) {
            window_activate(theirs);
        } else if (way == 1) {
            window_fullscreen(theirs, true);
        } else {
            window_maximize(theirs, true);
        }
        window_given_size(theirs, &now_width, &now_height);
        assert(client_sync(host) && client_has_keyboard(host) && !client_has_keyboard(jailed));
        assert(view->urgent && view->arrangement == HIKARU_ARRANGE_TILED && now_width == width && now_height == height);
    }
    /* A window that opens so. */
    struct window *early = window_open(jailed, "early", GREY);
    window_fullscreen(early, true);
    assert(client_sync(host) && client_has_keyboard(host));
    window_close(early);
    assert(client_sync(jailed) && client_sync(jailed));
    /* With the focus it may, and it may go back without. */
    click(session, jailed, jail_view);
    window_fullscreen(theirs, true);
    assert(view->arrangement == HIKARU_ARRANGE_FULLSCREEN && client_has_keyboard(jailed));
    session_act(session, HIKARU_ACTION_FOCUS_VIEW, host_view);
    window_fullscreen(theirs, false);
    assert(view->arrangement == HIKARU_ARRANGE_TILED && client_sync(host) && client_has_keyboard(host));
    /* Between windows of this system nothing has changed. */
    window_activate(mine);
    assert(client_has_keyboard(host));
    window_close(theirs);
    window_close(mine);
    client_disconnect(jailed);
    client_disconnect(host);
}

static mode_t mode_of(const char *path) {
    struct stat metadata;
    assert(lstat(path, &metadata) == 0);
    return metadata.st_mode & 0777;
}

static void test_sockets(struct session *session) {
    char all[4096], directory[4096], path[4200], elsewhere[4096], text[16] = "";
    assert(hikaru_jail_directory(NULL, all, sizeof(all)) && hikaru_jail_directory("bank", directory, sizeof(directory)));
    assert(strncmp(directory, session->directory, strlen(session->directory)) == 0);
    assert(snprintf(path, sizeof(path), "%s/wayland-0", directory) > 0);
    assert(strcmp(hikaru_jails_path(&session->jails, "bank"), path) == 0);
    assert(hikaru_jails_path(&session->jails, "nobody") == NULL && hikaru_jails_path(NULL, "bank") == NULL);
    /* Anybody in the jail may connect, and nobody else gets there. */
    assert(mode_of(all) == 0700 && mode_of(directory) == 0755 && mode_of(path) == 0777);
    const mode_t mask = umask(022);
    assert(mask == umask(mask));

    /* A line that goes takes the socket along, not the clients. */
    struct client *client = connect_to(session, "bank");
    session_reload(session, CONFIG "jail browser #5f87af\n");
    assert(access(path, F_OK) != 0 && errno == ENOENT && client_sync(client));
    assert(hikaru_jails_path(&session->jails, "browser") != NULL);

    /* The jail could write to the directory and left something behind. */
    assert(snprintf(elsewhere, sizeof(elsewhere), "%s/mine", session->directory) > 0);
    FILE *file = fopen(elsewhere, "w");
    assert(file != NULL && fputs("keep", file) >= 0 && fclose(file) == 0 && chmod(elsewhere, 0600) == 0);
    assert(symlink(elsewhere, path) == 0);
    session_reload(session, CONFIG JAILS);
    assert(hikaru_jails_path(&session->jails, "bank") != NULL && mode_of(elsewhere) == 0600);
    file = fopen(elsewhere, "r");
    assert(file != NULL && fgets(text, sizeof(text), file) != NULL && strcmp(text, "keep") == 0 && fclose(file) == 0);
    client_disconnect(client);
    client = connect_to(session, "bank");
    client_disconnect(client);

    /* Others can write to it, it is a link, or something else is there. */
    session_reload(session, CONFIG);
    assert(chmod(directory, 0775) == 0);
    session_reload(session, CONFIG JAILS);
    assert(hikaru_jails_path(&session->jails, "bank") == NULL && hikaru_jails_path(&session->jails, "browser") != NULL);
    assert(rmdir(directory) == 0 && symlink(session->directory, directory) == 0);
    session_reload(session, CONFIG JAILS);
    assert(hikaru_jails_path(&session->jails, "bank") == NULL);
    assert(unlink(directory) == 0 && mkdir(directory, 0755) == 0 && mkdir(path, 0755) == 0);
    session_reload(session, CONFIG JAILS);
    assert(hikaru_jails_path(&session->jails, "bank") == NULL && mode_of(path) == 0755);
    assert(rmdir(path) == 0);
    session_reload(session, CONFIG JAILS);
    assert(hikaru_jails_path(&session->jails, "bank") != NULL);

    /* The place itself has to be closed to others. */
    session_reload(session, CONFIG);
    hikaru_jails_finish(&session->jails);
    assert(chmod(all, 0755) == 0);
    session_reload(session, CONFIG JAILS);
    assert(hikaru_jails_path(&session->jails, "bank") == NULL && hikaru_jails_path(&session->jails, "browser") == NULL);
    assert(chmod(all, 0700) == 0);
    session_reload(session, CONFIG JAILS);
    assert(hikaru_jails_path(&session->jails, "bank") != NULL && unlink(elsewhere) == 0);
}

/* Jails do not fill the tables, which this system needs, too. */
static void test_connections(struct session *session) {
    struct client *clients[HIKARU_MAX_CLIENTS / 2 + 1];
    const int most = HIKARU_MAX_CLIENTS / 2;
    for (int index = 0; index <= most; ++index) {
        clients[index] = connect_to(session, index % 2 == 0 ? "browser" : "bank");
        assert(client_alive(clients[index]) == (index < most));
    }
    struct client *host = connect_to(session, NULL);
    struct window *window = window_open(host, "host", GREEN);
    window_close(window);
    client_disconnect(host);
    for (int index = 0; index <= most; ++index) {
        client_disconnect(clients[index]);
    }
}

int main(void) {
    static struct session session;
    alarm(55);
    session_start(&session, CONFIG JAILS, WIDTH, HEIGHT);
    test_globals(&session);
    test_window_frames(&session);
    test_menu_frames(&session);
    test_cursor_and_drag(&session);
    test_focus(&session);
    test_sockets(&session);
    test_connections(&session);
    test_second_output(&session);
    session_finish(&session);
    puts("Every window and menu from a jail had its frame.");
    return 0;
}
