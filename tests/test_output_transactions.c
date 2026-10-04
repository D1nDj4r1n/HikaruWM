/* Real headless outputs and the production manager callbacks. Only backend
 * rejection and protocol reply observation are injected; successful tests,
 * commits and rollbacks use wlroots. No physical multi-head atomicity is claimed. */
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <wlr/backend/headless.h>
#include <wlr/render/allocator.h>
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_management_v1.h>

static bool backend_test(struct wlr_output *output, const struct wlr_output_state *state);
static bool backend_commit(struct wlr_output *output, const struct wlr_output_state *state);
static void reply_success(struct wlr_output_configuration_v1 *config);
static void reply_failure(struct wlr_output_configuration_v1 *config);

#define wlr_output_test_state backend_test
#define wlr_output_commit_state backend_commit
#define wlr_output_configuration_v1_send_succeeded reply_success
#define wlr_output_configuration_v1_send_failed reply_failure
#include "../src/hikaru_output.c"
#undef wlr_output_test_state
#undef wlr_output_commit_state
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
