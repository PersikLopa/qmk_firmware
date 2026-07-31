// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    CMK87_SA_DEBOUNCE_SYM_DEFER_G = 0U,
    CMK87_SA_DEBOUNCE_SYM_DEFER_PK,
    CMK87_SA_DEBOUNCE_DEFER_PRESS_EAGER_RELEASE_PK,
    CMK87_SA_DEBOUNCE_ALGORITHM_COUNT,
} cmk87_sa_debounce_algorithm_t;

#define CMK87_SA_DEBOUNCE_ALGORITHM_DEFAULT CMK87_SA_DEBOUNCE_DEFER_PRESS_EAGER_RELEASE_PK
#define CMK87_SA_DEBOUNCE_TIME_MAX 15U

bool    cmk87_sa_debounce_configure(uint8_t algorithm, uint8_t debounce_ms);
uint8_t cmk87_sa_debounce_get_algorithm(void);
uint8_t cmk87_sa_debounce_get_time(void);
