// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#include "cmk87_sa_board_hw.h"
#include "quantum.h"
#include "platforms/chibios/drivers/witmod_m252_scan_rgb.h"

#if RGB_MATRIX_LED_COUNT != 87
#    error "CMK87-SA must expose exactly the 87 installed ANSI TKL RGB LEDs"
#endif

#if MATRIX_ROWS != 6 || MATRIX_COLS != 17
#    error "CMK87-SA physical matrix must remain 6x17"
#endif

static const witmod_m252_scan_rgb_indicator_cell_t cmk87_sa_indicator_cells[] = {
    [CMK87_SA_BOARD_INDICATOR_CAPS_LOCK]   = WITMOD_M252_SCAN_RGB_INDICATOR_CELL(4, 14, WITMOD_M252_SCAN_RGB_BLUE),
    [CMK87_SA_BOARD_INDICATOR_SCROLL_LOCK] = WITMOD_M252_SCAN_RGB_INDICATOR_CELL(4, 14, WITMOD_M252_SCAN_RGB_GREEN),
    [CMK87_SA_BOARD_INDICATOR_WIN_LOCK]    = WITMOD_M252_SCAN_RGB_INDICATOR_CELL(4, 15, WITMOD_M252_SCAN_RGB_BLUE),
    [CMK87_SA_BOARD_INDICATOR_INPUT_LOCK]  = WITMOD_M252_SCAN_RGB_INDICATOR_CELL(4, 15, WITMOD_M252_SCAN_RGB_GREEN),
};

const witmod_m252_scan_rgb_config_t witmod_m252_scan_rgb_config = {
    .indicator_cells = cmk87_sa_indicator_cells,
};

void cmk87_sa_board_switches_init(void) {
    gpio_set_pin_input_high(CMK87_SA_OS_MODE_PIN);
    gpio_set_pin_input_high(CMK87_SA_MATRIX_LOCK_PIN);
}

bool cmk87_sa_board_host_mode_switch_is_macos(void) {
    return gpio_read_pin(CMK87_SA_OS_MODE_PIN) == 0;
}

bool cmk87_sa_board_matrix_lock_switch_active(void) {
    return gpio_read_pin(CMK87_SA_MATRIX_LOCK_PIN) == 0;
}

_Static_assert(ARRAY_SIZE(cmk87_sa_indicator_cells) == WITMOD_M252_SCAN_RGB_INDICATOR_COUNT, "indicator cell map must match indicator state");
_Static_assert(CMK87_SA_BOARD_INDICATOR_COUNT == WITMOD_M252_SCAN_RGB_INDICATOR_COUNT, "board indicators must match driver configuration");
