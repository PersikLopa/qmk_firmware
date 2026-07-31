// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    KD87A_DEBOUNCE_SYM_DEFER_G = 0U,
    KD87A_DEBOUNCE_SYM_DEFER_PK,
    KD87A_DEBOUNCE_DEFER_PRESS_EAGER_RELEASE_PK,
    KD87A_DEBOUNCE_ALGORITHM_COUNT,
} kd87a_debounce_algorithm_t;

#define KD87A_DEBOUNCE_ALGORITHM_DEFAULT KD87A_DEBOUNCE_DEFER_PRESS_EAGER_RELEASE_PK
#define KD87A_DEBOUNCE_TIME_MAX 15U

bool    kd87a_debounce_configure(uint8_t algorithm, uint8_t debounce_ms);
uint8_t kd87a_debounce_get_algorithm(void);
uint8_t kd87a_debounce_get_time(void);
