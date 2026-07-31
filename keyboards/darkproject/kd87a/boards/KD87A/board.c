// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#include "hal.h"
#include "platforms/chibios/drivers/witmod_m252_scan_rgb.h"

void boardInit(void) {
    witmod_m252_scan_rgb_safe_off();
}

void __early_init(void) {
}
