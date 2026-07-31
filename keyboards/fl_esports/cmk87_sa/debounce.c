// Copyright 2017 Alex Ong <the.onga@gmail.com>
// Copyright 2020 Andrei Purdea <andrei@purdea.ro>
// Copyright 2021 Simon Arlott
// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Runtime-selectable debounce for the CMK87-SA. The selected algorithm and
// debounce interval can be changed by the keyboard's VIA custom channel.

#include "cmk87_sa_debounce.h"
#include "debounce.h"
#include "timer.h"
#include "util.h"
#include <string.h>

#ifndef DEBOUNCE
#    define DEBOUNCE 5
#endif

#if DEBOUNCE > CMK87_SA_DEBOUNCE_TIME_MAX
#    define CMK87_SA_DEBOUNCE_TIME_DEFAULT CMK87_SA_DEBOUNCE_TIME_MAX
#else
#    define CMK87_SA_DEBOUNCE_TIME_DEFAULT DEBOUNCE
#endif

#define DEBOUNCE_ELAPSED 0

typedef uint8_t debounce_counter_t;

static debounce_counter_t debounce_counters[MATRIX_ROWS_PER_HAND * MATRIX_COLS];
static bool               counters_need_update;
static bool               settings_need_update;
static bool               cooked_changed;
static uint8_t            global_counter;
static uint8_t            debounce_algorithm = CMK87_SA_DEBOUNCE_ALGORITHM_DEFAULT;
static uint8_t            debounce_time      = CMK87_SA_DEBOUNCE_TIME_DEFAULT;

static inline void publish_raw_matrix(matrix_row_t raw[], matrix_row_t cooked[]);
static inline void update_debounce_counters(matrix_row_t raw[], matrix_row_t cooked[], uint8_t elapsed_time, bool raw_changed);
static inline void process_matrix_changes(matrix_row_t raw[], matrix_row_t cooked[], bool raw_changed);

void debounce_init(void) {
    memset(debounce_counters, 0, sizeof(debounce_counters));
    counters_need_update = false;
    settings_need_update = false;
    global_counter       = DEBOUNCE_ELAPSED;
}

bool cmk87_sa_debounce_configure(uint8_t algorithm, uint8_t debounce_ms) {
    if (algorithm >= CMK87_SA_DEBOUNCE_ALGORITHM_COUNT) {
        return false;
    }

    if (debounce_ms > CMK87_SA_DEBOUNCE_TIME_MAX) {
        debounce_ms = CMK87_SA_DEBOUNCE_TIME_MAX;
    }

    if (debounce_algorithm == algorithm && debounce_time == debounce_ms) {
        return true;
    }

    debounce_algorithm = algorithm;
    debounce_time      = debounce_ms;

    memset(debounce_counters, 0, sizeof(debounce_counters));
    counters_need_update = false;
    settings_need_update = true;
    global_counter       = DEBOUNCE_ELAPSED;
    return true;
}

uint8_t cmk87_sa_debounce_get_algorithm(void) {
    return debounce_algorithm;
}

uint8_t cmk87_sa_debounce_get_time(void) {
    return debounce_time;
}

bool debounce(matrix_row_t raw[], matrix_row_t cooked[], bool changed) {
    static fast_timer_t last_time;
    bool                updated_last = false;
    bool                settings_changed;

    cooked_changed       = false;
    settings_changed     = settings_need_update;
    settings_need_update = false;

    if (counters_need_update) {
        fast_timer_t now          = timer_read_fast();
        fast_timer_t elapsed_time = TIMER_DIFF_FAST(now, last_time);

        last_time    = now;
        updated_last = true;

        if (elapsed_time > 0) {
            update_debounce_counters(raw, cooked, MIN(elapsed_time, UINT8_MAX), changed);
        }
    }

    if (changed || settings_changed) {
        if (!updated_last) {
            last_time = timer_read_fast();
        }

        process_matrix_changes(raw, cooked, changed);
    }

    return cooked_changed;
}

static inline void publish_raw_matrix(matrix_row_t raw[], matrix_row_t cooked[]) {
    for (uint8_t row = 0; row < MATRIX_ROWS_PER_HAND; ++row) {
        cooked_changed |= cooked[row] != raw[row];
        cooked[row] = raw[row];
    }
}

static inline void update_debounce_counters(matrix_row_t raw[], matrix_row_t cooked[], uint8_t elapsed_time, bool raw_changed) {
    counters_need_update = false;

    if (debounce_algorithm == CMK87_SA_DEBOUNCE_SYM_DEFER_G) {
        if (global_counter <= elapsed_time) {
            global_counter = DEBOUNCE_ELAPSED;
            if (!raw_changed) {
                publish_raw_matrix(raw, cooked);
            }
        } else {
            global_counter -= elapsed_time;
            counters_need_update = true;
        }
        return;
    }

    for (uint8_t row = 0; row < MATRIX_ROWS_PER_HAND; ++row) {
        uint16_t row_offset = row * MATRIX_COLS;

        for (uint8_t col = 0; col < MATRIX_COLS; ++col) {
            uint16_t index = row_offset + col;

            if (debounce_counters[index] == DEBOUNCE_ELAPSED) {
                continue;
            }

            matrix_row_t col_mask = MATRIX_ROW_SHIFTER << col;

            if (debounce_counters[index] <= elapsed_time) {
                debounce_counters[index] = DEBOUNCE_ELAPSED;

                matrix_row_t cooked_next = (cooked[row] & ~col_mask) | (raw[row] & col_mask);
                if (cooked_next != cooked[row]) {
                    cooked[row]    = cooked_next;
                    cooked_changed = true;
                }
            } else {
                debounce_counters[index] -= elapsed_time;
                counters_need_update = true;
            }
        }
    }
}

static inline void process_matrix_changes(matrix_row_t raw[], matrix_row_t cooked[], bool raw_changed) {
    if (debounce_time == 0U) {
        memset(debounce_counters, 0, sizeof(debounce_counters));
        counters_need_update = false;
        global_counter       = DEBOUNCE_ELAPSED;
        publish_raw_matrix(raw, cooked);
        return;
    }

    if (debounce_algorithm == CMK87_SA_DEBOUNCE_SYM_DEFER_G) {
        if (raw_changed || memcmp(raw, cooked, MATRIX_ROWS_PER_HAND * sizeof(matrix_row_t)) != 0) {
            global_counter       = debounce_time;
            counters_need_update = true;
        } else {
            global_counter = DEBOUNCE_ELAPSED;
        }
        return;
    }

    for (uint8_t row = 0; row < MATRIX_ROWS_PER_HAND; ++row) {
        uint16_t row_offset = row * MATRIX_COLS;

        for (uint8_t col = 0; col < MATRIX_COLS; ++col) {
            uint16_t     index    = row_offset + col;
            matrix_row_t col_mask = MATRIX_ROW_SHIFTER << col;
            bool         pressed  = raw[row] & col_mask;
            bool         delta    = (raw[row] ^ cooked[row]) & col_mask;

            if (!delta) {
                debounce_counters[index] = DEBOUNCE_ELAPSED;
                continue;
            }

            if (!pressed && debounce_algorithm == CMK87_SA_DEBOUNCE_DEFER_PRESS_EAGER_RELEASE_PK) {
                debounce_counters[index] = DEBOUNCE_ELAPSED;
                cooked[row] &= ~col_mask;
                cooked_changed = true;
            } else if (debounce_counters[index] == DEBOUNCE_ELAPSED) {
                debounce_counters[index] = debounce_time;
                counters_need_update     = true;
            }
        }
    }
}
