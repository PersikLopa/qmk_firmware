// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#include "kd87a_board_hw.h"
#include "quantum.h"
#include "platforms/chibios/drivers/witmod_m252_scan_rgb.h"

#if RGB_MATRIX_LED_COUNT != 87
#    error "KD87A must expose exactly the 87 installed ANSI TKL RGB LEDs"
#endif

#if MATRIX_ROWS != 6 || MATRIX_COLS != 17
#    error "KD87A physical matrix must remain 6x17"
#endif

static const witmod_m252_scan_rgb_indicator_cell_t kd87a_indicator_cells[] = {
    [KD87A_BOARD_INDICATOR_CAPS_LOCK]   = WITMOD_M252_SCAN_RGB_INDICATOR_CELL(4, 14, WITMOD_M252_SCAN_RGB_GREEN),
    [KD87A_BOARD_INDICATOR_SCROLL_LOCK] = WITMOD_M252_SCAN_RGB_INDICATOR_CELL(4, 15, WITMOD_M252_SCAN_RGB_BLUE),
    [KD87A_BOARD_INDICATOR_WIN_LOCK]    = WITMOD_M252_SCAN_RGB_INDICATOR_CELL(4, 15, WITMOD_M252_SCAN_RGB_GREEN),
};

const witmod_m252_scan_rgb_config_t witmod_m252_scan_rgb_config = {
    .indicator_cells = kd87a_indicator_cells,
};

_Static_assert(ARRAY_SIZE(kd87a_indicator_cells) == WITMOD_M252_SCAN_RGB_INDICATOR_COUNT, "indicator cell map must match indicator state");
_Static_assert(KD87A_BOARD_INDICATOR_COUNT == WITMOD_M252_SCAN_RGB_INDICATOR_COUNT, "board indicators must match driver configuration");
