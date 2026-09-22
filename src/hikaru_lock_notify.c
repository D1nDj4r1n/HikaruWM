#include "hikaru_lock.h"

#include <stdlib.h>
#include <wayland-server.h>
#include "hyprland-lock-notify-v1-protocol.h"

struct hikaru_lock_notification {
    struct hikaru_lock_adapter *adapter;
    struct wl_resource *resource;
    struct wl_list link;
    bool sent_locked;
};

static void notification_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    (void)client;
    wl_resource_destroy(resource);
}

static const struct hyprland_lock_notification_v1_interface notification_impl = {
    .destroy = notification_destroy_request
};

static void notification_resource_destroy(struct wl_resource *resource) {
    struct hikaru_lock_notification *notification = wl_resource_get_user_data(resource);
    if (notification == NULL) {
        return;
    }
    wl_list_remove(&notification->link);
    free(notification);
}

void hikaru_lock_notify_sync(struct hikaru_lock_adapter *adapter) {
    struct hikaru_lock_notification *notification;
    bool locked;
    bool normal;
    if (adapter == NULL || adapter->shell == NULL || adapter->shell->core == NULL) {
        return;
    }
    locked = adapter->shell->core->lock == HIKARU_LOCK_LOCKED;
    normal = adapter->shell->core->lock == HIKARU_LOCK_NORMAL;
    wl_list_for_each(notification, &adapter->notifications, link) {
        if (locked && !notification->sent_locked) {
            hyprland_lock_notification_v1_send_locked(notification->resource);
            notification->sent_locked = true;
        } else if (normal && notification->sent_locked) {
            hyprland_lock_notification_v1_send_unlocked(notification->resource);
            notification->sent_locked = false;
        }
    }
}

static void notifier_get_notification(struct wl_client *client, struct wl_resource *resource, uint32_t id) {
    struct hikaru_lock_adapter *adapter = wl_resource_get_user_data(resource);
    struct hikaru_lock_notification *notification = calloc(1, sizeof(*notification));
    struct wl_resource *object;
    if (notification == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    object = wl_resource_create(client, &hyprland_lock_notification_v1_interface,
        wl_resource_get_version(resource), id);
    if (object == NULL) {
        free(notification);
        wl_client_post_no_memory(client);
        return;
    }
    notification->adapter = adapter;
    notification->resource = object;
    wl_list_init(&notification->link);
    wl_resource_set_implementation(object, &notification_impl, notification, notification_resource_destroy);
    wl_list_insert(adapter->notifications.prev, &notification->link);
    hikaru_lock_notify_sync(adapter);
}

static void notifier_destroy(struct wl_client *client, struct wl_resource *resource) {
    (void)client;
    wl_resource_destroy(resource);
}

static const struct hyprland_lock_notifier_v1_interface notifier_impl = {
    .destroy = notifier_destroy,
    .get_lock_notification = notifier_get_notification
};

static void notifier_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    struct hikaru_lock_adapter *adapter = data;
    struct wl_resource *resource = wl_resource_create(client, &hyprland_lock_notifier_v1_interface,
        (int)version, id);
    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(resource, &notifier_impl, adapter, NULL);
}

bool hikaru_lock_notify_init(struct hikaru_lock_adapter *adapter) {
    if (adapter == NULL || adapter->shell == NULL || adapter->shell->display == NULL) {
        return false;
    }
    wl_list_init(&adapter->notifications);
    adapter->notify_global = wl_global_create(adapter->shell->display,
        &hyprland_lock_notifier_v1_interface, 1, adapter, notifier_bind);
    return adapter->notify_global != NULL;
}

void hikaru_lock_notify_finish(struct hikaru_lock_adapter *adapter) {
    struct hikaru_lock_notification *notification, *temporary;
    if (adapter == NULL) {
        return;
    }
    wl_list_for_each_safe(notification, temporary, &adapter->notifications, link) {
        wl_resource_destroy(notification->resource);
    }
    if (adapter->notify_global != NULL) {
        wl_global_destroy(adapter->notify_global);
        adapter->notify_global = NULL;
    }
}
