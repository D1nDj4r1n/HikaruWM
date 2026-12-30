/* Session process. main() builds Core, then the adapters, then blocks in
 * wl_display_run. Step-by-step reading notes: docs/ARC/INTERN-READING.md.
 */
#include "hikaru_core.h"
#include "hikaru_config.h"
#include "hikaru_output.h"
#include "hikaru_shell.h"
#include "hikaru_input.h"
#include "hikaru_jail.h"
#include "hikaru_lock.h"
#include "hikaru_ipc.h"
#include "hikaru_xwayland.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/backend/session.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_presentation_time.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/util/log.h>
#include <xkbcommon/xkbcommon.h>

enum hikaru_runtime_phase {
    HIKARU_RUNTIME_STARTING,
    HIKARU_RUNTIME_RUNNING,
    HIKARU_RUNTIME_STOPPING,
    HIKARU_RUNTIME_STOPPED
};

struct hikaru_runtime {
    hikaru_state core;
    struct hikaru_config config;
    enum hikaru_runtime_phase phase;
    struct wl_display *display;
    struct wlr_backend *backend;
    /* The seat (seatd, or logind), owned by the backend. NULL when the
     * backend opens no devices. */
    struct wlr_session *session;
    struct wlr_renderer *renderer;
    struct wlr_allocator *allocator;
    struct hikaru_output_adapter outputs;
    bool outputs_initialized;
    struct hikaru_shell_adapter shell;
    bool shell_initialized;
    struct hikaru_processes processes;
    struct hikaru_input_adapter input;
    bool input_initialized;
    struct hikaru_lock_adapter lock;
    bool lock_initialized;
    struct hikaru_xwayland_adapter xwayland;
    bool xwayland_initialized;
    struct hikaru_jail_adapter jails;
    bool jails_initialized;
    struct hikaru_ipc ipc;
    bool ipc_initialized;
    bool autostart_spawned;
    struct wlr_seat *seat;
    struct wl_event_source *interrupt;
    struct wl_event_source *terminate;
    struct wl_listener backend_destroy;
    struct wl_listener renderer_lost;
    int exit_status;
};

static void runtime_switch_vt(void *data, unsigned int vt) {
    struct hikaru_runtime *runtime = data;
    /* A request: the seat manager switches once the devices are given up. */
    if (!wlr_session_change_vt(runtime->session, vt)) {
        fprintf(stderr, "Hikaru: the seat manager refused virtual terminal %u\n", vt);
    }
}

static void runtime_reload_void(void *data);
static bool runtime_reload(void *data) {
    struct hikaru_runtime *runtime = data;
    struct hikaru_config next;
    if (!hikaru_config_load(&next)) {
        fprintf(stderr, "Hikaru: configuration reload rejected: %s\n", next.error);
        return false;
    }
    if (!hikaru_config_can_reload(&runtime->config, &next)) {
        fprintf(stderr, "Hikaru: configuration reload rejected\n");
        return false;
    }
    const bool keymap_changed = strcmp(runtime->config.xkb_layout, next.xkb_layout) != 0 ||
        strcmp(runtime->config.xkb_variant, next.xkb_variant) != 0 ||
        strcmp(runtime->config.xkb_options, next.xkb_options) != 0;
    struct xkb_keymap *keymap = NULL;
    if (keymap_changed) {
        keymap = hikaru_input_build_keymap(&next);
        if (keymap == NULL) {
            fprintf(stderr, "Hikaru: configuration reload rejected: keymap did not build\n");
            return false;
        }
    }
    hikaru_state *saved = malloc(sizeof(*saved));
    if (saved == NULL) {
        if (keymap != NULL) {
            xkb_keymap_unref(keymap);
        }
        fprintf(stderr, "Hikaru: configuration reload rejected: out of memory\n");
        return false;
    }
    *saved = runtime->core;
    if (!hikaru_config_apply_state(&next, &runtime->core)) {
        free(saved);
        if (keymap != NULL) {
            xkb_keymap_unref(keymap);
        }
        fprintf(stderr, "Hikaru: configuration reload would corrupt session state; keeping previous configuration\n");
        return false;
    }
    if (keymap != NULL && !hikaru_input_install_keymap(&runtime->input, keymap)) {
        runtime->core = *saved;
        free(saved);
        fprintf(stderr, "Hikaru: configuration reload rejected: keymap was not installed\n");
        return false;
    }
    free(saved);
    runtime->config = next;
    runtime->input.config = &runtime->config;
    hikaru_input_apply_repeat(&runtime->input);
    hikaru_input_apply_pointer(&runtime->input);
    hikaru_input_apply_cursor(&runtime->input);
    hikaru_lock_arm_idle(&runtime->lock);
    if (runtime->outputs_initialized) {
        /* Profiles use the published config. One rejected head is logged and
         * does not roll back the rest of the reload. */
        hikaru_output_apply_profiles(&runtime->outputs);
        hikaru_output_arm_night_light(&runtime->outputs);
    }
    const struct hikaru_change_set changes = { .flags = HIKARU_CHANGE_VIEWS | HIKARU_CHANGE_FOCUS };
    hikaru_shell_reconcile(&runtime->shell, &changes);
    hikaru_jails_follow(&runtime->jails);
    if (runtime->config.focus_border_obsolete) {
        fprintf(stderr, "Hikaru: focus-border has no effect; every window uses border\n");
    }
    fprintf(stderr, "Hikaru: configuration reloaded\n");
    return true;
}

static void runtime_reload_void(void *data) {
    (void)runtime_reload(data);
}

static void runtime_lock(void *data) {
    struct hikaru_runtime *runtime = data;
    hikaru_lock_request(&runtime->lock, "asked to");
}

static void runtime_terminal(void *data) {
    struct hikaru_runtime *runtime = data;
    hikaru_input_launch_terminal(&runtime->input);
}

static int handle_signal(int signal_number, void *data) {
    struct hikaru_runtime *runtime = data;
    fprintf(stderr, "Hikaru: stopping on signal %d\n", signal_number);
    wl_display_terminate(runtime->display);
    return 0;
}

static void handle_backend_destroy(struct wl_listener *listener, void *data) {
    struct hikaru_runtime *runtime = wl_container_of(listener, runtime, backend_destroy);
    (void)data;
    wl_list_remove(&runtime->backend_destroy.link);
    runtime->backend = NULL;
    if (runtime->phase != HIKARU_RUNTIME_STOPPING) {
        fprintf(stderr, "Hikaru: backend disappeared; terminating session\n");
        runtime->exit_status = EXIT_FAILURE;
        wl_display_terminate(runtime->display);
    }
}

static void handle_renderer_lost(struct wl_listener *listener, void *data) {
    struct hikaru_runtime *runtime = wl_container_of(listener, runtime, renderer_lost);
    (void)data;
    fprintf(stderr, "Hikaru: renderer lost; recovery unavailable, terminating session\n");
    runtime->exit_status = EXIT_FAILURE;
    wl_display_terminate(runtime->display);
}

static void runtime_finish(struct hikaru_runtime *runtime) {
    runtime->phase = HIKARU_RUNTIME_STOPPING;
    if (runtime->display != NULL) {
        wl_display_destroy_clients(runtime->display);
    }
    if (runtime->input_initialized) {
        hikaru_input_finish(&runtime->input);
    }
    if (runtime->xwayland_initialized) {
        hikaru_xwayland_finish(&runtime->xwayland);
    }
    if (runtime->lock_initialized) {
        hikaru_lock_finish(&runtime->lock);
    }
    if (runtime->ipc_initialized) {
        hikaru_ipc_finish(&runtime->ipc);
    }
    if (runtime->jails_initialized) {
        hikaru_jails_finish(&runtime->jails);
    }
    if (runtime->shell_initialized) {
        hikaru_shell_finish(&runtime->shell);
        if (runtime->core.client_count != 0 || runtime->core.surface_count != 0 ||
            runtime->core.view_count != 0 || runtime->core.mark_count != 0 || !hikaru_state_is_valid(&runtime->core)) {
            fprintf(stderr, "Hikaru: managed lifecycle invariant failed during shutdown\n");
            runtime->exit_status = EXIT_FAILURE;
        }
    }
    hikaru_processes_finish(&runtime->processes);
    if (runtime->interrupt != NULL) {
        wl_event_source_remove(runtime->interrupt);
    }
    if (runtime->terminate != NULL) {
        wl_event_source_remove(runtime->terminate);
    }
    if (runtime->seat != NULL) {
        wlr_seat_destroy(runtime->seat);
    }
    if (runtime->outputs_initialized) {
        hikaru_output_adapter_finish(&runtime->outputs);
    }
    if (runtime->backend != NULL) {
        wlr_backend_destroy(runtime->backend);
    }
    if (runtime->allocator != NULL) {
        wlr_allocator_destroy(runtime->allocator);
    }
    if (runtime->renderer != NULL) {
        wl_list_remove(&runtime->renderer_lost.link);
        wlr_renderer_destroy(runtime->renderer);
    }
    if (runtime->display != NULL) {
        wl_display_destroy(runtime->display);
    }
    if (runtime->outputs_initialized) {
        hikaru_output_adapter_destroy_scene(&runtime->outputs);
    }
    runtime->phase = HIKARU_RUNTIME_STOPPED;
}

static bool runtime_directory_is_valid(void) {
    const char *path = getenv("XDG_RUNTIME_DIR");
    struct stat directory;
    return path != NULL && path[0] == '/' && stat(path, &directory) == 0 &&
        S_ISDIR(directory.st_mode) && directory.st_uid == getuid() &&
        (directory.st_mode & 0077) == 0;
}

static void warn_missing(const char *path, const char *role, const char *program) {
    if (program[0] != '\0' && !hikaru_process_available(program)) {
        fprintf(stderr, "%s: warning: %s program '%s' is not installed or not on PATH\n",
            path, role, program);
    }
}

/* The program, and the one a terminal runs after -e (foot -e tmux): a
 * missing tmux closes the terminal the moment it opens. */
static void warn_command(const char *path, const char *role, const struct hikaru_exec *command) {
    if (command->argc < 1) {
        return;
    }
    warn_missing(path, role, command->argv[0]);
    for (int index = 1; index + 1 < command->argc; ++index) {
        if (strcmp(command->argv[index], "-e") == 0) {
            warn_missing(path, role, command->argv[index + 1]);
            break;
        }
    }
}

/* hikaru --check [FILE]: validate the file the session would read, or FILE,
 * the way startup does, without opening a display or any device. Missing
 * programs are warnings: the session still starts and logs a failed launch. */
static bool has_key_for(const struct hikaru_config *config, enum hikaru_action_type type) {
    for (int index = 0; index < config->binding_count; ++index) {
        if (config->bindings[index].action == type) {
            return true;
        }
    }
    return false;
}

static int check_configuration(const char *file) {
    static struct hikaru_config config;
    static hikaru_state core;
    char path[4096];
    if (file != NULL) {
        if (strlen(file) >= sizeof(path)) {
            fprintf(stderr, "hikaru: configuration path is too long\n");
            return EXIT_FAILURE;
        }
        memcpy(path, file, strlen(file) + 1);
    } else if (!hikaru_config_find(path, sizeof(path))) {
        puts("hikaru: no configuration file found; the compiled defaults apply");
        return EXIT_SUCCESS;
    }
    if (!hikaru_config_load_path(&config, path)) {
        fprintf(stderr, "%s: %s\n", path, config.error);
        return EXIT_FAILURE;
    }
    hikaru_state_init(&core);
    if (!hikaru_config_apply_state(&config, &core)) {
        fprintf(stderr, "%s: the values do not fit together\n", path);
        return EXIT_FAILURE;
    }
    struct xkb_keymap *keymap = hikaru_input_build_keymap(&config);
    if (keymap == NULL) {
        fprintf(stderr, "%s: keyboard layout does not build: xkb-layout '%s' xkb-variant '%s' xkb-options '%s'\n",
            path, config.xkb_layout, config.xkb_variant, config.xkb_options);
        return EXIT_FAILURE;
    }
    xkb_keymap_unref(keymap);
    if (config.focus_border_obsolete) {
        fprintf(stderr, "%s: warning: focus-border has no effect any more; every window uses border\n", path);
    }
    warn_command(path, "terminal", &config.terminal_command);
    const char *locker = hikaru_locker_missing(config.locker);
    if (locker != NULL) {
        fprintf(stderr, "%s: warning: locker program '%s' is not installed or not on PATH; the session cannot be locked\n",
            path, locker);
    }
    char autostart[sizeof(config.autostart)];
    memcpy(autostart, config.autostart, sizeof(autostart));
    autostart[strcspn(autostart, " \t")] = '\0';
    warn_missing(path, "autostart", autostart);
    for (int index = 0; index < config.command_count; ++index) {
        char role[64];
        snprintf(role, sizeof(role), "exec %s", config.commands[index].name);
        warn_command(path, role, &config.commands[index]);
    }
    if (config.idle_lock > 0) {
        printf("%s: locks after %d s without input\n", path, config.idle_lock);
    }
    printf(config.capture == HIKARU_CAPTURE_ANY ? "%s: every program may copy the screen" :
        config.capture == HIKARU_CAPTURE_OFF ? "%s: no program may copy the screen" :
        "%s: only these may copy the screen, started by their key:", path);
    for (int index = 0; index < config.command_count; ++index) {
        if (config.commands[index].capture) {
            printf(" %s", config.commands[index].name);
        }
    }
    putchar('\n');
    for (int index = 0; index < config.jail_count; ++index) {
        const struct hikaru_jail *jail = &config.jails[index];
        char directory[4096];
        printf("%s: windows from jail %s have a frame in #%02x%02x%02x; its socket is in %s\n", path, jail->name,
            jail->color.r, jail->color.g, jail->color.b,
            hikaru_jail_directory(jail->name, directory, sizeof(directory)) ? directory : "no directory: HOME is not set");
    }
    if (config.jail_count > 0 && !(has_key_for(&config, HIKARU_ACTION_CLIPBOARD_TAKE) &&
            has_key_for(&config, HIKARU_ACTION_CLIPBOARD_GIVE))) {
        fprintf(stderr, "%s: warning: each jail has a clipboard of its own, and no keys carry text to the others; "
            "bind clipboard-take and clipboard-give\n", path);
    }
    printf("%s: OK\n", path);
    return EXIT_SUCCESS;
}

/* Order is fixed: arguments, private runtime directory, Core, config,
 * Wayland display, backend, renderer, outputs, shell, lock, input, socket,
 * autostart, control socket, then the event loop. goto fail shares one
 * cleanup path. runtime_finish releases only what the flags say exists.
 */
int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        puts("Hikaru " HIKARU_VERSION);
        return EXIT_SUCCESS;
    }
    if ((argc == 2 || argc == 3) && strcmp(argv[1], "--check") == 0) {
        return check_configuration(argc == 3 ? argv[2] : NULL);
    }
    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        puts("Usage: hikaru [--help | --version | --check [FILE]]\n"
             "Wayland compositor. Requires a private XDG_RUNTIME_DIR.\n"
             "--check validates the configuration file and exits.\n"
             "Default terminal is foot. Control the session with hikaructl.\n"
             "SIGINT/SIGTERM stop the session.");
        return EXIT_SUCCESS;
    }
    if (argc != 1) {
        fprintf(stderr, "Hikaru: unknown arguments; use --help\n");
        return EXIT_FAILURE;
    }
    if (!runtime_directory_is_valid()) {
        fprintf(stderr, "Hikaru: XDG_RUNTIME_DIR must be an absolute, private directory owned by this user\n");
        return EXIT_FAILURE;
    }
    /* Inherited DISPLAY would leak hikaru-spawned clients onto a parent X server. */
    unsetenv("DISPLAY");
    /* A program that pastes chooses the pipe the text is written to, and can
     * close it at any moment: that is an error of one write, not the end of
     * the session. What Hikaru starts gets the default back. */
    signal(SIGPIPE, SIG_IGN);

    wlr_log_init(WLR_INFO, NULL);
    struct hikaru_runtime runtime = { .phase = HIKARU_RUNTIME_STARTING };
    hikaru_state_init(&runtime.core);
    if (!hikaru_config_load(&runtime.config)) {
        fprintf(stderr, "Hikaru: invalid configuration: %s\n", runtime.config.error);
        return EXIT_FAILURE;
    }
    if (!hikaru_config_apply_state(&runtime.config, &runtime.core)) {
        fprintf(stderr, "Hikaru: configuration could not be applied to Core\n");
        return EXIT_FAILURE;
    }
    if (runtime.config.focus_border_obsolete) {
        fprintf(stderr, "Hikaru: focus-border has no effect; every window uses border\n");
    }
    const char *failure = "creating Wayland display";
    runtime.display = wl_display_create();
    if (runtime.display == NULL) {
        goto fail;
    }
    struct wl_event_loop *loop = wl_display_get_event_loop(runtime.display);
    failure = "registering shutdown signals";
    runtime.interrupt = wl_event_loop_add_signal(loop, SIGINT, handle_signal, &runtime);
    runtime.terminate = wl_event_loop_add_signal(loop, SIGTERM, handle_signal, &runtime);
    if (runtime.interrupt == NULL || runtime.terminate == NULL) {
        goto fail;
    }
    failure = "initializing child process ownership";
    if (!hikaru_processes_init(&runtime.processes, loop)) goto fail;
    failure = "creating backend";
    runtime.backend = wlr_backend_autocreate(loop, &runtime.session);
    if (runtime.backend == NULL) {
        goto fail;
    }
    runtime.backend_destroy.notify = handle_backend_destroy;
    wl_signal_add(&runtime.backend->events.destroy, &runtime.backend_destroy);

    failure = "creating renderer";
    runtime.renderer = wlr_renderer_autocreate(runtime.backend);
    if (runtime.renderer == NULL) {
        goto fail;
    }
    runtime.renderer_lost.notify = handle_renderer_lost;
    wl_signal_add(&runtime.renderer->events.lost, &runtime.renderer_lost);
    failure = "initializing buffer protocols";
    if (!wlr_renderer_init_wl_display(runtime.renderer, runtime.display)) {
        goto fail;
    }
    failure = "creating buffer allocator";
    runtime.allocator = wlr_allocator_autocreate(runtime.backend, runtime.renderer);
    if (runtime.allocator == NULL) {
        goto fail;
    }
    failure = "initializing output adapter";
    if (!hikaru_output_adapter_init(&runtime.outputs, &runtime.core, runtime.display,
            runtime.backend, runtime.allocator, runtime.renderer)) {
        goto fail;
    }
    runtime.outputs_initialized = true;
    /* new_output can run inside wlr_backend_start. The profile table must
     * already be visible, without changing the adapter init signature. */
    runtime.outputs.config = &runtime.config;
    hikaru_output_follow_session(&runtime.outputs, runtime.session);
    hikaru_output_arm_night_light(&runtime.outputs);
    /* wlroots 0.20.2 advertises wp_presentation version 2. Scene surfaces
     * report feedback themselves; there is no scene presentation setter. */
    struct wlr_presentation *presentation = wlr_presentation_create(runtime.display, runtime.backend, 2);
    if (presentation == NULL) {
        failure = "creating presentation-time";
        goto fail;
    }
    failure = "creating surface globals";
    struct wlr_compositor *compositor = wlr_compositor_create(runtime.display, 6, runtime.renderer);
    if (compositor == NULL ||
        wlr_subcompositor_create(runtime.display) == NULL) {
        goto fail;
    }
    failure = "creating seat";
    runtime.seat = wlr_seat_create(runtime.display, "seat0");
    if (runtime.seat == NULL) {
        goto fail;
    }
    wlr_seat_set_capabilities(runtime.seat, 0);
    failure = "initializing managed shell";
    if (!hikaru_shell_init(&runtime.shell, &runtime.core, runtime.display, compositor, runtime.seat, &runtime.outputs)) {
        goto fail;
    }
    runtime.shell_initialized = true;
    runtime.shell.processes = &runtime.processes;
    failure = "initializing session lock";
    if (!hikaru_lock_init(&runtime.lock, &runtime.shell)) {
        goto fail;
    }
    runtime.lock_initialized = true;
    runtime.lock.locker = runtime.config.locker;
    runtime.shell.lock = &runtime.lock;
    hikaru_lock_note_input(&runtime.lock);
    hikaru_lock_arm_idle(&runtime.lock);
    if (!hikaru_logind_init(&runtime.lock.logind, runtime.display, runtime_lock, &runtime)) {
        goto fail;
    }
    hikaru_logind_sync(&runtime.lock.logind, runtime.core.lock);
    failure = "initializing optional XWayland adapter";
    if (!hikaru_xwayland_init(&runtime.xwayland, &runtime.shell)) {
        goto fail;
    }
    runtime.xwayland_initialized = true;
    failure = "initializing input adapter";
    if (!hikaru_input_init(&runtime.input, &runtime.shell, runtime.backend, &runtime.config, &runtime.processes)) {
        goto fail;
    }
    runtime.input_initialized = true;
    runtime.input.on_reload = runtime_reload_void;
    runtime.input.on_reload_data = &runtime;
    if (runtime.session != NULL) {
        runtime.input.on_switch_vt = runtime_switch_vt;
        runtime.input.on_switch_vt_data = &runtime;
    }
    failure = "creating Wayland socket";
    const char *socket_name = wl_display_add_socket_auto(runtime.display);
    if (socket_name == NULL) {
        goto fail;
    }
    hikaru_jails_init(&runtime.jails, &runtime.shell);
    runtime.jails_initialized = true;
    runtime.shell.jails = &runtime.jails;
    hikaru_jails_follow(&runtime.jails);
    failure = "starting backend";
    if (!wlr_backend_start(runtime.backend) || runtime.backend == NULL || runtime.outputs.failed) {
        goto fail;
    }
    failure = "exporting Wayland socket to child applications";
    if (setenv("WAYLAND_DISPLAY", socket_name, 1) != 0 || unsetenv("WAYLAND_SOCKET") != 0) goto fail;
    setenv("XDG_CURRENT_DESKTOP", "Hikaru", 1);
    setenv("XDG_SESSION_TYPE", "wayland", 1);
#ifndef HIKARU_WALLPAPER_PATH
#define HIKARU_WALLPAPER_PATH ""
#endif
    if (HIKARU_WALLPAPER_PATH[0] != '\0') {
        setenv("HIKARU_INSTALLED_WALLPAPER", HIKARU_WALLPAPER_PATH, 0);
    }
#ifdef HIKARU_SYSCONFDIR
    /* hikaru-autostart looks for the installed stasis and mako samples here. */
    setenv("HIKARU_SYSCONFDIR", HIKARU_SYSCONFDIR, 0);
#endif
    if (!runtime.autostart_spawned && runtime.config.autostart[0] != '\0') {
        if (runtime.config.autostart[0] == '/') {
            hikaru_process_spawn_path(&runtime.processes, runtime.config.autostart);
        } else {
            hikaru_process_spawn(&runtime.processes, runtime.config.autostart);
        }
        runtime.autostart_spawned = true;
    }
    failure = "creating control socket";
    if (!hikaru_ipc_init(&runtime.ipc, &runtime.core, &runtime.outputs, &runtime.shell,
            runtime.display, socket_name)) {
        goto fail;
    }
    runtime.ipc_initialized = true;
    runtime.ipc.reload = runtime_reload;
    runtime.ipc.lock = runtime_lock;
    runtime.ipc.terminal = runtime_terminal;
    runtime.ipc.userdata = &runtime;
    runtime.phase = HIKARU_RUNTIME_RUNNING;
    fprintf(stderr, "Hikaru: runtime ready; locker=%s terminal=%s\n",
        runtime.config.locker, runtime.config.terminal);
    const char *no_locker = hikaru_lock_missing_program(&runtime.lock);
    if (no_locker != NULL) {
        fprintf(stderr, "Hikaru: this session cannot lock: %s is not installed\n", no_locker);
    }
    printf("WAYLAND_DISPLAY=%s\n", socket_name);
    fflush(stdout);
    wl_display_run(runtime.display);
    if (runtime.outputs.failed) {
        runtime.exit_status = EXIT_FAILURE;
    }
    runtime_finish(&runtime);
    return runtime.exit_status;

fail:
    fprintf(stderr, "Hikaru: failed %s\n", failure);
    runtime_finish(&runtime);
    return EXIT_FAILURE;
}
