/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <lvgl.h>

#include <zmk/battery.h>
#include <zmk/display.h>
#include <zmk/display/status_screen.h>
#include <zmk/events/battery_state_changed.h>
#include <zmk/events/split_peripheral_status_changed.h>
#include <zmk/events/usb_conn_state_changed.h>
#include <zmk/split/bluetooth/peripheral.h>
#include <zmk/usb.h>

#include "battery_display_model.h"
#include "battery_link.h"
#include "util.h" /* Stock Halcyon battery icon and rotated canvas helpers. */

LV_IMAGE_DECLARE(Forest);
LV_IMAGE_DECLARE(Mountain);
LV_IMAGE_DECLARE(Cityscape);
static const lv_image_dsc_t *const artwork[ELORA_ART_COUNT] = {
    [ELORA_FOREST] = &Forest,
    [ELORA_MOUNTAIN] = &Mountain,
    [ELORA_CITYSCAPE] = &Cityscape,
};

static lv_obj_t *canvas, *image;
static uint8_t canvas_buffer[CANVAS_BUF_SIZE] __aligned(LV_DRAW_BUF_ALIGN);
static struct battery_display_model model;
static atomic_t peer_level = ATOMIC_INIT(ELORA_BATTERY_UNKNOWN);

static void render(void) {
    bool linked = zmk_split_bt_peripheral_is_connected();
    struct battery_display_update update = battery_display_update(
        &model, MIN(100, zmk_battery_state_of_charge()), atomic_get(&peer_level),
        linked, IS_ENABLED(CONFIG_ZMK_USB) && zmk_usb_is_powered(), k_uptime_get());

    if (update.status_changed) {
        /* Same icon, orientation and link indicator as Splitkb's stock widget. */
        lv_canvas_fill_bg(canvas, LVGL_BACKGROUND, LV_OPA_COVER);
        struct status_state status = {.battery = update.level, .charging = model.charging};
        draw_battery(canvas, &status);

        lv_draw_label_dsc_t label;
        init_label_dsc(&label, LVGL_FOREGROUND, &lv_font_montserrat_16, LV_TEXT_ALIGN_LEFT);
        canvas_draw_text(canvas, 37, 0, 20, &label, model.right ? "R" : "L");
        label.align = LV_TEXT_ALIGN_RIGHT;
        canvas_draw_text(canvas, 0, 0, CANVAS_SIZE - 1, &label,
                         linked ? LV_SYMBOL_WIFI : LV_SYMBOL_CLOSE);
        rotate_canvas(canvas);
    }
    if (update.art_changed) {
        lv_image_set_src(image, artwork[model.art]);
    }
}

static void render_work_cb(struct k_work *work) {
    ARG_UNUSED(work);
    render();
}

static K_WORK_DEFINE(render_work, render_work_cb);

static void request_render(void) {
    if (zmk_display_is_initialized()) {
        k_work_submit_to_queue(zmk_display_work_q(), &render_work);
    }
}

static ssize_t receive_level(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                             const void *buf, uint16_t len, uint16_t offset, uint8_t flags) {
    ARG_UNUSED(conn);
    ARG_UNUSED(attr);
    ARG_UNUSED(flags);
    if (offset != 0) {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_OFFSET);
    }
    if (len != sizeof(uint8_t)) {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
    }
    uint8_t level = *(const uint8_t *)buf;
    if (level > 100 && level != ELORA_BATTERY_UNKNOWN) {
        return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
    }
    if (atomic_set(&peer_level, level) != level) {
        request_render();
    }
    return len;
}

/* Only the paired, encrypted split connection may write the status byte. The
 * presence of this characteristic identifies the screen without assuming a
 * BLE connection or pairing order. */
BT_GATT_SERVICE_DEFINE(elora_display_link,
    BT_GATT_PRIMARY_SERVICE(BT_UUID_DECLARE_128(ELORA_BATTERY_SERVICE_UUID)),
    BT_GATT_CHARACTERISTIC(BT_UUID_DECLARE_128(ELORA_BATTERY_VALUE_UUID), BT_GATT_CHRC_WRITE,
                           BT_GATT_PERM_WRITE_ENCRYPT, NULL, receive_level, NULL)
);

static int display_listener(const zmk_event_t *event) {
    const struct zmk_split_peripheral_status_changed *split =
        as_zmk_split_peripheral_status_changed(event);
    if (split && !split->connected) {
        atomic_set(&peer_level, ELORA_BATTERY_UNKNOWN);
    }
    request_render();
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(elora_display, display_listener);
ZMK_SUBSCRIPTION(elora_display, zmk_battery_state_changed);
ZMK_SUBSCRIPTION(elora_display, zmk_split_peripheral_status_changed);
#if IS_ENABLED(CONFIG_ZMK_USB)
ZMK_SUBSCRIPTION(elora_display, zmk_usb_conn_state_changed);
#endif

lv_obj_t *zmk_display_status_screen(void) {
    lv_obj_t *screen = lv_obj_create(NULL);
    lv_obj_t *widget = lv_obj_create(screen);
    lv_obj_set_size(widget, 184, 88);
    lv_obj_align(widget, LV_ALIGN_TOP_LEFT, 0, 0);

    canvas = lv_canvas_create(widget);
    lv_obj_align(canvas, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_canvas_set_buffer(canvas, canvas_buffer, CANVAS_SIZE, CANVAS_SIZE, CANVAS_COLOR_FORMAT);
    image = lv_image_create(widget);
    lv_image_set_src(image, artwork[ELORA_FOREST]);
    lv_obj_align(image, LV_ALIGN_TOP_LEFT, 20, 0);

    render();
    return screen;
}
