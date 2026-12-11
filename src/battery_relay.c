/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/kernel.h>

#include "battery_link.h"

/* Run GATT transactions serially off the ZMK event and Bluetooth RX threads.
 * Callbacks only publish the result and wake this worker. */
K_SEM_DEFINE(relay_requested, 0, 1);
K_SEM_DEFINE(gatt_done, 0, 1);
static uint16_t discovered_handle;
static uint8_t read_level, write_error;

static uint8_t display_found(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                             struct bt_gatt_discover_params *params) {
    ARG_UNUSED(conn);
    ARG_UNUSED(params);
    if (attr) {
        const struct bt_gatt_chrc *characteristic = attr->user_data;
        discovered_handle = characteristic->value_handle;
    }
    k_sem_give(&gatt_done);
    return BT_GATT_ITER_STOP;
}

static int find_display(struct bt_conn *conn, uint16_t *handle) {
    struct bt_gatt_discover_params params = {
        .uuid = BT_UUID_DECLARE_128(ELORA_BATTERY_VALUE_UUID),
        .func = display_found,
        .start_handle = 1,
        .end_handle = UINT16_MAX,
        .type = BT_GATT_DISCOVER_CHARACTERISTIC,
    };
    discovered_handle = 0;
    int err = bt_gatt_discover(conn, &params);
    if (!err) {
        k_sem_take(&gatt_done, K_FOREVER);
        *handle = discovered_handle;
    }
    return err;
}

static uint8_t peer_battery_read(struct bt_conn *conn, uint8_t err,
                                 struct bt_gatt_read_params *params, const void *data,
                                 uint16_t len) {
    ARG_UNUSED(conn);
    ARG_UNUSED(params);
    if (!err && data && len == sizeof(uint8_t) && *(const uint8_t *)data <= 100) {
        read_level = *(const uint8_t *)data;
    }
    k_sem_give(&gatt_done);
    return BT_GATT_ITER_STOP;
}

static uint8_t read_peer_battery(struct bt_conn *conn) {
    struct bt_gatt_read_params params = {
        .func = peer_battery_read,
        .handle_count = 0, /* Read the stock Battery Level characteristic by UUID. */
        .by_uuid = {.uuid = BT_UUID_BAS_BATTERY_LEVEL, .start_handle = 1, .end_handle = UINT16_MAX},
    };
    read_level = ELORA_BATTERY_UNKNOWN;
    if (!bt_gatt_read(conn, &params)) {
        k_sem_take(&gatt_done, K_FOREVER);
    }
    return read_level;
}

static void update_done(struct bt_conn *conn, uint8_t err, struct bt_gatt_write_params *params) {
    ARG_UNUSED(conn);
    ARG_UNUSED(params);
    write_error = err;
    k_sem_give(&gatt_done);
}

static bool write_battery(struct bt_conn *conn, uint16_t handle, uint8_t level) {
    struct bt_gatt_write_params params = {
        .func = update_done, .handle = handle, .data = &level, .length = sizeof(level),
    };
    if (bt_gatt_write(conn, &params)) {
        return false;
    }
    k_sem_take(&gatt_done, K_FOREVER);
    return write_error == 0;
}

struct split_links {
    struct bt_conn *peers[2];
    size_t count;
};

static bool split_role(struct bt_conn *conn, struct bt_conn_info *info) {
    return !bt_conn_get_info(conn, info) && info->role == BT_CONN_ROLE_CENTRAL;
}

static void collect_split_link(struct bt_conn *conn, void *user_data) {
    struct split_links *links = user_data;
    struct bt_conn_info info;
    if (links->count < ARRAY_SIZE(links->peers) && split_role(conn, &info) &&
        info.state == BT_CONN_STATE_CONNECTED) {
        links->peers[links->count++] = bt_conn_ref(conn);
    }
}

/* Cache the display's handle only for this connection, never by pairing slot.
 * The sole other split link is the right half. The display characteristic is
 * not exposed by the right half or the USB/BLE computer host. */
static struct bt_conn *display_conn;
static uint16_t display_handle;
static int last_sent = -1;

static bool sync_battery(const struct split_links *links, bool last_attempt) {
    bool display_present = false;
    for (size_t i = 0; i < links->count; i++) {
        display_present |= links->peers[i] == display_conn;
    }
    if (!display_present && display_conn) {
        bt_conn_unref(display_conn);
        display_conn = NULL;
        last_sent = -1;
    }
    if (!display_conn) {
        for (size_t i = 0; i < links->count; i++) {
            uint16_t handle = 0;
            if (find_display(links->peers[i], &handle)) {
                return false;
            }
            if (handle) {
                display_conn = bt_conn_ref(links->peers[i]);
                display_handle = handle;
                break;
            }
        }
    }
    if (!display_conn) {
        return true;
    }

    uint8_t level = ELORA_BATTERY_UNKNOWN;
    if (links->count == 2) {
        struct bt_conn *right = links->peers[links->peers[0] == display_conn ? 1 : 0];
        level = read_peer_battery(right);
        if (level == ELORA_BATTERY_UNKNOWN && !last_attempt) {
            return false;
        }
    }
    if (level != last_sent) {
        if (!write_battery(display_conn, display_handle, level)) {
            return false;
        }
        last_sent = level;
    }
    return true;
}

static void relay_thread(void *unused1, void *unused2, void *unused3) {
    ARG_UNUSED(unused1);
    ARG_UNUSED(unused2);
    ARG_UNUSED(unused3);
    bool read_peer_periodically = false;
    for (;;) {
        /* The right half already samples its cell independently, every ten
         * minutes. Read its cached BAS value only while both links are up;
         * polling never forces an e-paper refresh or another ADC sample. */
        if (!k_sem_take(&relay_requested,
                        read_peer_periodically ? K_MINUTES(1) : K_FOREVER)) {
            /* Coalesce connection/security events and let discovery settle. */
            k_sleep(K_SECONDS(1));
        }
        for (unsigned attempt = 0; attempt < 3; attempt++) {
            struct split_links links = {0};
            bt_conn_foreach(BT_CONN_TYPE_LE, collect_split_link, &links);
            bool done = sync_battery(&links, attempt == 2);
            read_peer_periodically = links.count == 2 && (display_conn || !done);
            for (size_t i = 0; i < links.count; i++) {
                bt_conn_unref(links.peers[i]);
            }
            if (done || attempt == 2) {
                break;
            }
            k_sleep(K_SECONDS(1));
        }
    }
}

K_THREAD_DEFINE(elora_battery_relay, 1536, relay_thread, NULL, NULL, NULL,
                K_LOWEST_APPLICATION_THREAD_PRIO, 0, 0);

static void relay_connection_changed(struct bt_conn *conn, uint8_t reason) {
    ARG_UNUSED(reason);
    struct bt_conn_info info;
    if (split_role(conn, &info)) {
        k_sem_give(&relay_requested);
    }
}

static void relay_security_changed(struct bt_conn *conn, bt_security_t level,
                                   enum bt_security_err err) {
    if (!err && level >= BT_SECURITY_L2) {
        relay_connection_changed(conn, 0);
    }
}

BT_CONN_CB_DEFINE(elora_relay_connections) = {
    .connected = relay_connection_changed,
    .disconnected = relay_connection_changed,
    .security_changed = relay_security_changed,
};
