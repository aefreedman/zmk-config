/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

/* A single byte: 0..100 percent, or 255 when there is no current peer reading. */
#define ELORA_BATTERY_UNKNOWN 255
#define ELORA_BATTERY_SERVICE_UUID BT_UUID_128_ENCODE(0x0ca90ac9, 0x4cc5, 0x46de, 0xa41d, 0xb7de592fb251)
#define ELORA_BATTERY_VALUE_UUID BT_UUID_128_ENCODE(0x0ca90ac9, 0x4cc5, 0x46de, 0xa41d, 0xb7de592fb252)
