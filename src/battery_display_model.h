/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define ELORA_ART_PERIOD_MS (5 * 60 * 1000)
enum elora_art { ELORA_FOREST, ELORA_MOUNTAIN, ELORA_CITYSCAPE, ELORA_ART_COUNT };

struct battery_display_model {
    bool initialized, right, charging, linked;
    uint8_t fill;
    enum elora_art art;
    int64_t last_art_ms;
};

struct battery_display_update {
    bool status_changed, art_changed;
    uint8_t level;
};

/* Mirror Splitkb's icon quantization. Never redraw for a visually identical
 * estimate, or advance the artwork from a timer alone. */
static inline struct battery_display_update battery_display_update(
    struct battery_display_model *model, uint8_t left, uint8_t right, bool linked,
    bool left_usb, int64_t now) {
    bool use_right = linked && right <= 100 &&
                     (right < left || (right == left && model->right));
    uint8_t level = use_right ? right : left;
    uint8_t fill = (level + 2) / 4;
    bool charging = left_usb && !use_right;
    bool battery_changed = model->right != use_right || model->fill != fill;
    struct battery_display_update update = {
        .status_changed = !model->initialized || battery_changed || model->linked != linked ||
                          model->charging != charging,
        .level = level,
    };
    if (!model->initialized) {
        model->last_art_ms = now;
    } else if (battery_changed && now - model->last_art_ms >= ELORA_ART_PERIOD_MS) {
        model->art = (model->art + 1) % ELORA_ART_COUNT;
        model->last_art_ms = now;
        update.art_changed = true;
    }
    model->initialized = true;
    model->fill = fill;
    model->right = use_right;
    model->charging = charging;
    model->linked = linked;
    return update;
}
