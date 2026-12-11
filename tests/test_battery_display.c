/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>

#include "battery_display_model.h"
#include "battery_link.h"

int main(void) {
    struct battery_display_model model = {0};
    struct battery_display_update update =
        battery_display_update(&model, 80, ELORA_BATTERY_UNKNOWN, false, true, 0);
    assert(update.status_changed && !update.art_changed && update.level == 80);
    assert(!model.right && model.charging && model.art == ELORA_FOREST);

    update = battery_display_update(&model, 80, 68, true, true, 1000);
    assert(update.status_changed && update.level == 68 && model.right && !model.charging);
    assert(!update.art_changed);

    /* Ties retain the displayed side; a 1% change with the same icon fill
     * does not dirty the display. */
    update = battery_display_update(&model, 68, 69, true, true, 2000);
    assert(update.status_changed && !model.right && model.charging);
    update = battery_display_update(&model, 68, 68, true, true, 3000);
    assert(!update.status_changed && !model.right);
    battery_display_update(&model, 80, 68, true, false, 4000);
    update = battery_display_update(&model, 69, 69, true, true, 5000);
    assert(!update.status_changed && model.right && !model.charging);

    /* Elapsed time, a reconnect or a local charging change alone does not
     * advance the art. */
    int64_t t = ELORA_ART_PERIOD_MS;
    update = battery_display_update(&model, 69, 69, true, false, t);
    assert(!update.status_changed && !update.art_changed);
    update = battery_display_update(&model, 69, 69, false, true, t + 1);
    assert(update.status_changed && update.level == 69 && !model.right && model.charging);
    assert(update.art_changed && model.art == ELORA_MOUNTAIN);
    update = battery_display_update(&model, 69, ELORA_BATTERY_UNKNOWN, true, true, t + 2);
    assert(update.status_changed && !update.art_changed && !model.right);
    update = battery_display_update(&model, 69, 65, true, true, t + 3);
    assert(update.status_changed && !update.art_changed && model.right);

    update = battery_display_update(&model, 68, 60, true, false, 2 * t + 1);
    assert(update.art_changed && model.art == ELORA_CITYSCAPE);
    update = battery_display_update(&model, 68, 0, true, false, 3 * t + 1);
    assert(update.art_changed && model.art == ELORA_FOREST && update.level == 0 && model.right);
    update = battery_display_update(&model, 68, ELORA_BATTERY_UNKNOWN, true, false, 3 * t + 2);
    assert(update.status_changed && !update.art_changed && update.level == 68 && !model.right);
    puts("Battery display: lower side, stable ties, unknown/link fallback, charging and art rotation passed");
    return 0;
}
