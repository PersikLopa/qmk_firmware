// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <stdbool.h>

/* Board-only GPIO assignments. */
#define CMK87_SA_OS_MODE_PIN A8
#define CMK87_SA_MATRIX_LOCK_PIN F14

enum {
    CMK87_SA_BOARD_INDICATOR_CAPS_LOCK,
    CMK87_SA_BOARD_INDICATOR_SCROLL_LOCK,
    CMK87_SA_BOARD_INDICATOR_WIN_LOCK,
    CMK87_SA_BOARD_INDICATOR_INPUT_LOCK,
    CMK87_SA_BOARD_INDICATOR_COUNT,
};

void cmk87_sa_board_switches_init(void);
bool cmk87_sa_board_host_mode_switch_is_macos(void);
bool cmk87_sa_board_matrix_lock_switch_active(void);
