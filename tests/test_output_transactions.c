/* Real headless outputs and the production manager callbacks. Only backend
 * rejection and protocol reply observation are injected; successful tests,
 * commits and rollbacks use wlroots. No physical multi-head atomicity is claimed. */
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <wlr/backend/headless.h>
#include <wlr/interfaces/wlr_output.h>
#include <wlr/render/allocator.h>
#include <wlr/render/color.h>
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_management_v1.h>
#include <wlr/types/wlr_scene.h>

static bool frame_commit(struct wlr_scene_output *output, const struct wlr_scene_output_state_options *options);
static struct wlr_color_transform *record_table(size_t entries, const uint16_t *red, const uint16_t *green,
    const uint16_t *blue);
static bool backend_test(struct wlr_output *output, const struct wlr_output_state *state);
static bool backend_commit(struct wlr_output *output, const struct wlr_output_state *state);
static void reply_success(struct wlr_output_configuration_v1 *config);
static void reply_failure(struct wlr_output_configuration_v1 *config);

#define wlr_output_test_state backend_test
#define wlr_output_commit_state backend_commit
#define wlr_scene_output_commit frame_commit
#define wlr_color_transform_init_lut_3x1d record_table
#define wlr_output_configuration_v1_send_succeeded reply_success
#define wlr_output_configuration_v1_send_failed reply_failure
#include "../src/hikaru_output.c"
#undef wlr_output_test_state
#undef wlr_output_commit_state
#undef wlr_scene_output_commit
#undef wlr_color_transform_init_lut_3x1d
#undef wlr_output_configuration_v1_send_succeeded
#undef wlr_output_configuration_v1_send_failed

static struct {
    hikaru_state *live;
    const hikaru_state *before;
    struct wlr_output *reject_test;
    struct wlr_output *reject_commit;
    struct wlr_output *reject_restore;
    struct wlr_output *committed[HIKARU_MAX_OUTPUTS * 2];
    unsigned tests, commits, replies;
    bool enabled, rejected, success;
} trace;

struct layout_probe {
    struct wl_listener changed;
    unsigned notifications;
};

static struct {
    int refuse;
    int refused;
    int accepted;
} frames;

static bool frame_commit(struct wlr_scene_output *output, const struct wlr_scene_output_state_options *options) {
    if (frames.refuse > 0) {
        frames.refuse -= 1;
        frames.refused += 1;
        return false;
    }
    frames.accepted += 1;
    return wlr_scene_output_commit(output, options);
}

static int64_t milliseconds(void) {
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

/* A refused frame is tried again, later each time, and drawn in the end. The
 * session goes on: it does not end with its programs' work for one frame. */
static void test_refused_frames(struct hikaru_output_adapter *adapter, struct wl_display *display,
        struct wlr_output *output) {
    struct wl_event_loop *loop = wl_display_get_event_loop(display);
    struct hikaru_output_binding *binding = hikaru_output_binding_from_wlr(adapter, output);
    assert(binding != NULL);
    for (int pass = 0; pass < 10; ++pass) assert(wl_event_loop_dispatch(loop, 10) >= 0);
    frames.refuse = 3;
    frames.refused = frames.accepted = 0;
    const uint64_t shown = binding->submitted_frames;
    const int64_t start = milliseconds();
    wlr_output_schedule_frame(output);
    while (binding->submitted_frames == shown) {
        assert(milliseconds() - start < 5000);
        assert(wl_event_loop_dispatch(loop, 10) >= 0);
        assert(!adapter->failed);
    }
    /* 50, 100, and 200 ms apart: no busy loop. */
    const int64_t taken = milliseconds() - start;
    assert(taken >= 340 && frames.refused == 3 && binding->refused_frames == 0);
    /* Nothing is left running once it is shown. */
    const int accepted = frames.accepted;
    const int64_t idle = milliseconds();
    while (milliseconds() - idle < 300) assert(wl_event_loop_dispatch(loop, 10) >= 0);
    assert(frames.accepted == accepted);

    /* An output that goes away while its frames are refused takes its timer
     * with it (checked by the sanitizers). */
    struct wlr_output *third = wlr_headless_add_output(output->backend, 320, 200);
    assert(third != NULL);
    frames.refuse = 1000;
    wlr_output_schedule_frame(third);
    for (int pass = 0; pass < 6; ++pass) assert(wl_event_loop_dispatch(loop, 10) >= 0);
    wlr_output_destroy(third);
    frames.refuse = 0;
    for (int pass = 0; pass < 12; ++pass) assert(wl_event_loop_dispatch(loop, 10) >= 0);
    assert(!adapter->failed);
}

/* A display with a table of colors, as a real one has and a headless one not. */
static struct {
    const struct wlr_output_impl *plain;
    struct wlr_output_impl impl;
    bool refuses;
    /* The frames that brought a table, or took it away. */
    int given, removed;
    /* What the last one does to the brightest value. */
    size_t entries;
    uint16_t red, green, blue;
} display_table;

static struct wlr_color_transform *record_table(size_t entries, const uint16_t *red, const uint16_t *green,
        const uint16_t *blue) {
    display_table.entries = entries;
    display_table.red = red[entries - 1];
    display_table.green = green[entries - 1];
    display_table.blue = blue[entries - 1];
    assert(red[0] == 0 && green[0] == 0 && blue[0] == 0);
    return wlr_color_transform_init_lut_3x1d(entries, red, green, blue);
}

static size_t table_size(struct wlr_output *output) {
    (void)output;
    return 1024;
}

/* The headless output does the rest, and checks that it is one. */
static bool do_plain(struct wlr_output *output, const struct wlr_output_state *state,
        bool (*request)(struct wlr_output *output, const struct wlr_output_state *state)) {
    struct wlr_output_state plain = *state;
    plain.committed &= ~(uint32_t)WLR_OUTPUT_STATE_COLOR_TRANSFORM;
    output->impl = display_table.plain;
    const bool done = request(output, &plain);
    output->impl = &display_table.impl;
    return done;
}

static bool table_test(struct wlr_output *output, const struct wlr_output_state *state) {
    return !((state->committed & WLR_OUTPUT_STATE_COLOR_TRANSFORM) != 0 && display_table.refuses) &&
        do_plain(output, state, display_table.plain->test);
}

static bool table_commit(struct wlr_output *output, const struct wlr_output_state *state) {
    assert((state->committed & WLR_OUTPUT_STATE_COLOR_TRANSFORM) == 0 || !display_table.refuses);
    if (!do_plain(output, state, display_table.plain->commit)) {
        return false;
    }
    if ((state->committed & WLR_OUTPUT_STATE_COLOR_TRANSFORM) != 0) {
        *(state->color_transform != NULL ? &display_table.given : &display_table.removed) += 1;
    }
    return true;
}

static void turns(struct wl_display *display, int count) {
    for (int turn = 0; turn < count; ++turn) {
        assert(wl_event_loop_dispatch(wl_display_get_event_loop(display), 5) >= 0);
    }
}

/* gamma-temperature and night-light reach the display: once, without a change
 * on the screen, again after it was off, and not when it cannot. */
static void test_temperature(struct hikaru_output_adapter *adapter, struct wl_display *display,
        struct wlr_output *output) {
    struct hikaru_output_binding *binding = hikaru_output_binding_from_wlr(adapter, output);
    display_table.plain = output->impl;
    display_table.impl = *output->impl;
    display_table.impl.get_gamma_size = table_size;
    display_table.impl.test = table_test;
    display_table.impl.commit = table_commit;
    output->impl = &display_table.impl;
    schedule_output_frames(adapter);
    turns(display, 10);
    assert(display_table.given == 0 && binding->temperature == HIKARU_NEUTRAL_TEMPERATURE);
    adapter->core->gamma_temperature = 3000;
    schedule_output_frames(adapter);
    turns(display, 10);
    assert(display_table.given == 1 && display_table.entries == 1024);
    assert(display_table.red == UINT16_MAX && display_table.green < 50000 &&
        display_table.blue < display_table.green && display_table.blue > 0);
    /* Every frame after it has the table already. */
    const uint64_t shown = binding->submitted_frames;
    output->needs_frame = true;
    wlr_output_schedule_frame(output);
    turns(display, 10);
    assert(binding->submitted_frames > shown && display_table.given == 1 && display_table.removed == 0);
    /* Off and on: it may have another table then. */
    assert(hikaru_output_set_power(adapter, binding->output_id, false));
    turns(display, 5);
    assert(hikaru_output_set_power(adapter, binding->output_id, true));
    turns(display, 10);
    assert(display_table.given == 2);
    adapter->core->gamma_temperature = 0;
    schedule_output_frames(adapter);
    turns(display, 10);
    assert(display_table.given == 2 && display_table.removed == 1);
    /* A program that has the table keeps it, and what the configuration says
     * comes back after it. */
    adapter->core->gamma_temperature = 3000;
    schedule_output_frames(adapter);
    turns(display, 10);
    assert(display_table.given == 3);
    adapter->gamma = wlr_gamma_control_manager_v1_create(display);
    assert(adapter->gamma != NULL);
    wlr_scene_set_gamma_control_manager_v1(adapter->scene, adapter->gamma);
    uint16_t steps[6] = { 0, UINT16_MAX, 0, UINT16_MAX, 0, UINT16_MAX / 2 };
    struct wlr_gamma_control_v1 program = { .output = output, .manager = adapter->gamma, .table = steps, .ramp_size = 2 };
    wl_list_insert(&adapter->gamma->controls, &program.link);
    struct wlr_gamma_control_manager_v1_set_gamma_event event = { .output = output, .control = &program };
    wl_signal_emit_mutable(&adapter->gamma->events.set_gamma, &event);
    turns(display, 10);
    assert(display_table.given == 4);
    schedule_output_frames(adapter);
    turns(display, 10);
    assert(display_table.given == 4);
    wl_list_remove(&program.link);
    event.control = NULL;
    wl_signal_emit_mutable(&adapter->gamma->events.set_gamma, &event);
    turns(display, 10);
    assert(display_table.given == 5 && display_table.entries == 1024 && display_table.removed == 1);
    adapter->core->gamma_temperature = 0;
    schedule_output_frames(adapter);
    turns(display, 10);
    assert(display_table.given == 5 && display_table.removed == 2);
    /* A display that does not take it still shows its frames, and is asked once. */
    display_table.refuses = true;
    adapter->core->gamma_temperature = 3000;
    const uint64_t before = binding->submitted_frames;
    schedule_output_frames(adapter);
    turns(display, 10);
    assert(binding->submitted_frames == before + 1 && display_table.given == 5 && !adapter->failed);
    display_table.refuses = false;
    adapter->core->gamma_temperature = 0;
    schedule_output_frames(adapter);
    turns(display, 10);
    output->impl = display_table.plain;
    turns(display, 10);
}

static void observe_layout(struct wl_listener *listener, void *data) {
    struct layout_probe *probe = wl_container_of(listener, probe, changed);
    (void)data;
    probe->notifications += 1;
}

static bool backend_test(struct wlr_output *output, const struct wlr_output_state *state) {
    if (trace.enabled) {
        assert(memcmp(trace.live, trace.before, sizeof(*trace.live)) == 0);
        assert(trace.commits == 0);
        trace.tests += 1;
        if (output == trace.reject_test) return false;
    }
    return wlr_output_test_state(output, state);
}

static bool backend_commit(struct wlr_output *output, const struct wlr_output_state *state) {
    if (trace.enabled) {
        assert(memcmp(trace.live, trace.before, sizeof(*trace.live)) == 0);
        assert(trace.tests == 2);
        assert(trace.commits < HIKARU_MAX_OUTPUTS * 2);
        trace.committed[trace.commits++] = output;
        if (output == trace.reject_commit && !trace.rejected) {
            trace.rejected = true;
            return false;
        }
        if (trace.rejected && output == trace.reject_restore) return false;
    }
    return wlr_output_commit_state(output, state);
}

static void reply_success(struct wlr_output_configuration_v1 *config) {
    assert(config != NULL && trace.enabled);
    trace.replies += 1;
    trace.success = true;
    wlr_output_configuration_v1_send_succeeded(config);
}

static void reply_failure(struct wlr_output_configuration_v1 *config) {
    assert(config != NULL && trace.enabled);
    trace.replies += 1;
    trace.success = false;
    wlr_output_configuration_v1_send_failed(config);
}

static struct wlr_output_configuration_v1 *request(struct wlr_output *first,
        struct wlr_output *second) {
    struct wlr_output_configuration_v1 *config = wlr_output_configuration_v1_create();
    assert(config != NULL);
    struct wlr_output_configuration_head_v1 *left = wlr_output_configuration_head_v1_create(config, first);
    struct wlr_output_configuration_head_v1 *right = wlr_output_configuration_head_v1_create(config, second);
    assert(left != NULL && right != NULL);
    /* wlroots inserts at the list head; keep a deliberate first/second order. */
    wl_list_remove(&right->link);
    wl_list_insert(config->heads.prev, &right->link);
    left->state.enabled = true;
    left->state.custom_mode.width = 900;
    left->state.custom_mode.height = 650;
    left->state.custom_mode.refresh = 60000;
    left->state.scale = 1.25f;
    left->state.transform = WL_OUTPUT_TRANSFORM_90;
    left->state.x = -50;
    left->state.y = 20;
    right->state.enabled = true;
    right->state.custom_mode.width = 1100;
    right->state.custom_mode.height = 800;
    right->state.custom_mode.refresh = 75000;
    right->state.x = 800;
    return config;
}

static void begin_trace(hikaru_state *core, const hikaru_state *snapshot) {
    memset(&trace, 0, sizeof(trace));
    trace.enabled = true;
    trace.live = core;
    trace.before = snapshot;
}

static void submit(struct hikaru_output_adapter *adapter,
        struct wlr_output_configuration_v1 *config, bool apply, bool expected) {
    wl_signal_emit_mutable(apply ? &adapter->output_manager->events.apply :
        &adapter->output_manager->events.test, config);
    assert(trace.replies == 1 && trace.success == expected);
    trace.enabled = false;
}

int main(void) {
    alarm(10);
    hikaru_state core;
    hikaru_state_init(&core);
    struct wl_display *display = wl_display_create();
    assert(display != NULL);
    struct wlr_backend *backend = wlr_headless_backend_create(wl_display_get_event_loop(display));
    struct wlr_renderer *renderer = wlr_pixman_renderer_create();
    assert(backend != NULL && renderer != NULL);
    struct wlr_allocator *allocator = wlr_allocator_autocreate(backend, renderer);
    assert(allocator != NULL);
    struct hikaru_output_adapter adapter;
    assert(hikaru_output_adapter_init(&adapter, &core, display, backend, allocator, renderer));
    assert(wlr_backend_start(backend));
    struct wlr_output *first = wlr_headless_add_output(backend, 800, 600);
    struct wlr_output *second = wlr_headless_add_output(backend, 1024, 768);
    assert(first != NULL && second != NULL && core.output_count == 2);
    test_refused_frames(&adapter, display, first);
    test_temperature(&adapter, display, first);
    /* Profile lookup and staging must use the real configuration library. */
    struct hikaru_config profiles = {0};
    profiles.output_profile_count = 1;
    struct hikaru_output_profile *profile = &profiles.output_profiles[0];
    snprintf(profile->name, sizeof(profile->name), "%s", first->name);
    profile->has_mode = true;
    profile->width = 900;
    profile->height = 600;
    profile->refresh_mhz = 60000;
    profile->enabled = -1;
    adapter.config = &profiles;
    hikaru_output_apply_profiles(&adapter);
    assert(!adapter.failed && first->width == 900 && core.outputs[0].width == 900);
    assert(second->width == 1024 && core.outputs[1].width == 1024);
    profile->width = 800;
    hikaru_output_apply_profiles(&adapter);
    assert(!adapter.failed && first->width == 800 && core.outputs[0].width == 800);
    assert(hikaru_state_is_valid(&core));
    adapter.config = NULL;
    struct layout_probe probe = {.changed.notify = observe_layout};
    wl_signal_add(&adapter.changed, &probe.changed);
    hikaru_state snapshot = core;
    struct wlr_output_configuration_v1 *config;

    /* A valid numeric request must still reach both backend tests. */
    for (int apply = 0; apply <= 1; ++apply) {
        begin_trace(&core, &snapshot);
        trace.reject_test = second;
        submit(&adapter, request(first, second), apply, false);
        assert(trace.tests == 2 && trace.commits == 0);
        assert(memcmp(&core, &snapshot, sizeof(core)) == 0 && probe.notifications == 0);
        assert(first->width == 800 && second->width == 1024);
    }
    const uint32_t first_seq = first->commit_seq, second_seq = second->commit_seq;
    begin_trace(&core, &snapshot);
    submit(&adapter, request(first, second), false, true);
    assert(trace.tests == 2 && trace.commits == 0 && probe.notifications == 0);
    assert(first->commit_seq == first_seq && second->commit_seq == second_seq);
    assert(memcmp(&core, &snapshot, sizeof(core)) == 0);

    /* Numeric failure on the last head cannot change even the first head. */
    config = request(first, second);
    struct wlr_output_configuration_head_v1 *head = wl_container_of(config->heads.prev, head, link);
    head->state.scale = 0;
    begin_trace(&core, &snapshot);
    submit(&adapter, config, true, false);
    assert(trace.tests == 0 && trace.commits == 0 && probe.notifications == 0);
    assert(memcmp(&core, &snapshot, sizeof(core)) == 0);

    /* An unsupported adaptive-sync enable is rejected before a backend test. */
    config = request(first, second);
    head = wl_container_of(config->heads.prev, head, link);
    head->state.adaptive_sync_enabled = true;
    begin_trace(&core, &snapshot);
    submit(&adapter, config, true, false);
    assert(trace.tests == 0 && trace.commits == 0);

    /* A runtime commit failure happens after successful tests. Reverse the
     * earlier commit while the live Core remains untouched. */
    begin_trace(&core, &snapshot);
    trace.reject_commit = second;
    submit(&adapter, request(first, second), true, false);
    assert(trace.tests == 2 && trace.commits == 3);
    assert(trace.committed[0] == first && trace.committed[1] == second && trace.committed[2] == first);
    assert(first->width == 800 && first->height == 600 && first->scale == 1.0f);
    assert(first->transform == WL_OUTPUT_TRANSFORM_NORMAL && first->enabled);
    assert(second->width == 1024 && memcmp(&core, &snapshot, sizeof(core)) == 0);
    struct wlr_box box;
    wlr_output_layout_get_box(adapter.layout, second, &box);
    assert(box.x == 800 && probe.notifications == 1 && !adapter.failed);

    /* All commits succeed: one Core publication and one layout notification. */
    probe.notifications = 0;
    begin_trace(&core, &snapshot);
    submit(&adapter, request(first, second), true, true);
    assert(trace.tests == 2 && trace.commits == 2 && probe.notifications == 1);
    assert(core.outputs[0].width == 900 && first->width == 900 && first->scale == 1.25f);
    assert(core.outputs[1].width == 1100 && second->width == 1100 && second->refresh == 75000);
    wlr_output_layout_get_box(adapter.layout, first, &box);
    assert(box.x == -50 && box.y == 20 && hikaru_state_is_valid(&core));

    /* Position-only changes are staged too and must survive a later failure. */
    snapshot = core;
    config = request(first, second);
    head = wl_container_of(config->heads.next, head, link);
    head->state.x = 20;
    head = wl_container_of(config->heads.prev, head, link);
    head->state.custom_mode.width = 1200;
    begin_trace(&core, &snapshot);
    trace.reject_commit = second;
    submit(&adapter, config, true, false);
    assert(trace.commits == 1 && memcmp(&core, &snapshot, sizeof(core)) == 0);
    wlr_output_layout_get_box(adapter.layout, first, &box);
    assert(box.x == -50);

    /* Re-enabling a disabled output may partially succeed; rollback must
     * disable it again. wlroots retains its dormant mode cache until enable. */
    struct hikaru_output_config disabled = {
        .width = 900, .height = 650, .refresh_mhz = 60000,
        .scale = 1.25f, .transform = HIKARU_TRANSFORM_90, .enabled = false,
        .x = -50, .y = 20, .custom_position = true
    };
    struct hikaru_change_set changes;
    assert(hikaru_state_prepare_output(&core, core.outputs[0].id, &disabled, &changes));
    assert(hikaru_output_reconcile(&adapter, &changes) && !first->enabled);
    snapshot = core;
    config = request(first, second);
    head = wl_container_of(config->heads.next, head, link);
    head->state.custom_mode.width = 1200;
    head = wl_container_of(config->heads.prev, head, link);
    head->state.custom_mode.width = 1300;
    begin_trace(&core, &snapshot);
    trace.reject_commit = second;
    submit(&adapter, config, true, false);
    assert(trace.commits == 3 && !first->enabled && first->global == NULL);
    assert(memcmp(&core, &snapshot, sizeof(core)) == 0 && !adapter.failed);
    disabled.enabled = true;
    assert(hikaru_state_prepare_output(&core, core.outputs[0].id, &disabled, &changes));
    assert(hikaru_output_reconcile(&adapter, &changes));
    assert(first->enabled && first->width == 900 && first->global != NULL);

    /* A failed rollback is terminal, not a falsely restored running session. */
    snapshot = core;
    config = request(first, second);
    head = wl_container_of(config->heads.next, head, link);
    head->state.custom_mode.width = 1200;
    head = wl_container_of(config->heads.prev, head, link);
    head->state.custom_mode.width = 1300;
    begin_trace(&core, &snapshot);
    trace.reject_commit = second;
    trace.reject_restore = first;
    submit(&adapter, config, true, false);
    assert(trace.commits == 3 && adapter.failed && first->width == 1200);
    assert(memcmp(&core, &snapshot, sizeof(core)) == 0);
    begin_trace(&core, &snapshot);
    submit(&adapter, request(first, second), true, false);
    assert(trace.tests == 0 && trace.commits == 0);

    wl_list_remove(&probe.changed.link);
    hikaru_output_adapter_finish(&adapter);
    wlr_backend_destroy(backend);
    wlr_allocator_destroy(allocator);
    wlr_renderer_destroy(renderer);
    wl_display_destroy(display);
    hikaru_output_adapter_destroy_scene(&adapter);
    return 0;
}
