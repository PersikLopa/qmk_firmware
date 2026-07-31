// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"
#include "M251/stddriver/sys.h"

#if (HAL_USE_GPT != TRUE)
#    error "witmod_m252_scan_rgb requires HAL_USE_GPT"
#elif !defined(M251_GPT_USE_TMR1) || (M251_GPT_USE_TMR1 != TRUE)
#    error "witmod_m252_scan_rgb requires GPTD2 on TIMER1"
#endif

/*
 * Witmod multiplexed matrix-scan and RGB PWM engine for Nuvoton M252.
 *
 * Implements the Witmod shared matrix/RGB topology and scan timing. Board
 * profiles select the populated matrix rows, RGB outputs, columns, precharge
 * quirks, and indicator cells.
 */

/* Compile-time tuning; keyboards may override these in config.h. */
/* Number of entries in config.indicator_cells when it is not NULL. */
#if !defined(WITMOD_M252_SCAN_RGB_INDICATOR_COUNT)
#    define WITMOD_M252_SCAN_RGB_INDICATOR_COUNT 0U
#endif

/* PWM period register value for all RGB channels. */
#if !defined(WITMOD_M252_SCAN_RGB_PWM_PERIOD)
#    define WITMOD_M252_SCAN_RGB_PWM_PERIOD 0xFFU
#endif

/* PWM prescaler register value for all RGB channels. */
#if !defined(WITMOD_M252_SCAN_RGB_PWM_PRESCALER)
#    define WITMOD_M252_SCAN_RGB_PWM_PRESCALER 5U
#endif

/*
 * Logical GPT tick frequency in Hz. The M251 GPT LLD converts this value to
 * a TIMER1 compare value using PCLK0; for the default short interval TIMER1
 * itself runs at PCLK0. The 1 MHz default makes each tick one microsecond.
 */
#if !defined(WITMOD_M252_SCAN_RGB_SCAN_TIMER_FREQUENCY)
#    define WITMOD_M252_SCAN_RGB_SCAN_TIMER_FREQUENCY 1000000U
#endif

/*
 * Column scan period in GPT ticks. The 192-tick default is 192 us at 1 MHz.
 * This is exactly three PWM periods before accounting for GPIO and PWM setup in the
 * scan interrupt.
 */
#if !defined(WITMOD_M252_SCAN_RGB_SCAN_TIMER_INTERVAL)
#    define WITMOD_M252_SCAN_RGB_SCAN_TIMER_INTERVAL 192U
#endif

/*
 * Precharge GPIO settling delay as a board-specific busy-loop count. One unit
 * executes four volatile NOP-loop iterations; it is not a time unit.
 */
#if !defined(WITMOD_M252_SCAN_RGB_PRECHARGE_SETTLE_LOOPS)
#    define WITMOD_M252_SCAN_RGB_PRECHARGE_SETTLE_LOOPS 10U
#endif

/*
 * Packed PC/PD profile used by the fast common precharge path. Keyboards may
 * override these constants in config.h without adding a table walk to every
 * scan interrupt. Use config.precharge_quirks only for a different port shape.
 */

/* GPIOC pin numbers used to derive the fast precharge MODE and DOUT masks. */
#if !defined(WITMOD_M252_SCAN_RGB_PRECHARGE_PC_PINS)
#    define WITMOD_M252_SCAN_RGB_PRECHARGE_PC_PINS 0, 1, 2, 3, 4, 5
#endif

#if !defined(WITMOD_M252_SCAN_RGB_PRECHARGE_PC_MODE_CLEAR_MASK)
#    define WITMOD_M252_SCAN_RGB_PRECHARGE_PC_MODE_CLEAR_MASK PAL_M251_MODE_FIELD_MASK(WITMOD_M252_SCAN_RGB_PRECHARGE_PC_PINS)
#endif

#if !defined(WITMOD_M252_SCAN_RGB_PRECHARGE_PC_MODE_SET_BITS)
#    define WITMOD_M252_SCAN_RGB_PRECHARGE_PC_MODE_SET_BITS PAL_M251_MODE_FIELD_OUTPUT(WITMOD_M252_SCAN_RGB_PRECHARGE_PC_PINS)
#endif

#if !defined(WITMOD_M252_SCAN_RGB_PRECHARGE_PC_DOUT_SET_MASK)
#    define WITMOD_M252_SCAN_RGB_PRECHARGE_PC_DOUT_SET_MASK PAL_M251_PIN_MASK(WITMOD_M252_SCAN_RGB_PRECHARGE_PC_PINS)
#endif

#if !defined(WITMOD_M252_SCAN_RGB_PRECHARGE_PD_MODE_CLEAR_MASK)
#    define WITMOD_M252_SCAN_RGB_PRECHARGE_PD_MODE_CLEAR_MASK PAL_M251_MODE_FIELD_MASK(3)
#endif

/* Witmod profile: PD0/PD1 mode bits are 11, while PD3 is a GPIO output. */
#if !defined(WITMOD_M252_SCAN_RGB_PRECHARGE_PD_MODE_SET_BITS)
#    define WITMOD_M252_SCAN_RGB_PRECHARGE_PD_MODE_SET_BITS (PAL_M251_MODE_FIELD_QUASI(0, 1) | PAL_M251_MODE_FIELD_OUTPUT(3))
#endif

#if !defined(WITMOD_M252_SCAN_RGB_PRECHARGE_PD_DOUT_SET_MASK)
#    define WITMOD_M252_SCAN_RGB_PRECHARGE_PD_DOUT_SET_MASK PAL_M251_PIN_MASK(3)
#endif

/* Column-drive GPIO settling delay in driver busy-loop iterations. */
#if !defined(WITMOD_M252_SCAN_RGB_SAMPLE_DELAY)
#    define WITMOD_M252_SCAN_RGB_SAMPLE_DELAY 20U
#endif

/* RGB component order used by buffers, outputs, and indicator cells. */
typedef enum {
    WITMOD_M252_SCAN_RGB_RED,
    WITMOD_M252_SCAN_RGB_GREEN,
    WITMOD_M252_SCAN_RGB_BLUE,
    WITMOD_M252_SCAN_RGB_COMPONENT_COUNT,
} witmod_m252_scan_rgb_component_t;

/* PWM peripheral order encoded by WITMOD_M252_SCAN_RGB_PWM(). */
typedef enum {
    WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM0,
    WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM1,
    WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM0,
    WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM1,
    WITMOD_M252_SCAN_RGB_PWM_UNIT_COUNT,
} witmod_m252_scan_rgb_pwm_unit_t;

/* An indicator overlays one RGB output while its scan column is active. */
typedef struct {
    uint8_t column;
    uint8_t output;
} witmod_m252_scan_rgb_indicator_cell_t;

/* Temporary GPIO mode applied before sampling matrix rows. */
typedef struct {
    GPIO_T  *port;
    uint32_t mode_clear_mask;
    uint32_t mode_set_bits;
    uint32_t dout_set_mask;
} witmod_m252_scan_rgb_precharge_quirk_t;

/* MFP and PWM route for one row/component output. */
typedef struct {
    uint8_t mfp_reg_offset;
    uint8_t mfp_field_pos;
    uint8_t mfp_function;
    uint8_t pwm;
} witmod_m252_scan_rgb_output_t;

/* Initializer helpers for board topology tables. */
#define WITMOD_M252_SCAN_RGB_PRECHARGE_QUIRK(port_, mode_clear_mask_, mode_set_bits_, dout_set_mask_) \
    {                                                                                                  \
        .port            = (port_),                                                                    \
        .mode_clear_mask = (mode_clear_mask_),                                                         \
        .mode_set_bits   = (mode_set_bits_),                                                           \
        .dout_set_mask   = (dout_set_mask_),                                                           \
    }

#define WITMOD_M252_SCAN_RGB_INDICATOR_CELL(row, col, component)         \
    {                                                                     \
        .column = (col),                                                  \
        .output = WITMOD_M252_SCAN_RGB_OUTPUT_INDEX((row), (component)), \
    }

#define WITMOD_M252_SCAN_RGB_PWM(unit_, channel_) (((unit_) << 3U) | (channel_))

#define WITMOD_M252_SCAN_RGB_OUTPUT_INDEX(row, component) ((row) * WITMOD_M252_SCAN_RGB_COMPONENT_COUNT + (component))

/*
 * Board topology. NULL override pointers select the common M252 profile where
 * available. NULL indicator_cells disables board indicators; otherwise it
 * contains WITMOD_M252_SCAN_RGB_INDICATOR_COUNT entries.
 */
typedef struct {
    // Optional GPIOA..GPIOF release masks. NULL selects the common 17-column
    // scan-bus profile.
    const uint16_t *column_release_masks;

    // Optional board-specific row precharge table. NULL selects the fast
    // compile-time PC/PD profile above, whose defaults cover PC0..PC5/PD3.
    const witmod_m252_scan_rgb_precharge_quirk_t *precharge_quirks;

    // Optional indicator entries identify scan columns and PWM outputs.
    // NULL disables indicators.
    const witmod_m252_scan_rgb_indicator_cell_t *indicator_cells;

    // Used only when precharge_quirks is not NULL.
    uint8_t precharge_quirk_count;
} witmod_m252_scan_rgb_config_t;

/* Exactly one board definition must be linked with the driver. */
extern const witmod_m252_scan_rgb_config_t witmod_m252_scan_rgb_config;

/*
 * Quiesces inherited scan/PWM state and returns all 24 common RGB routes to GPIO
 * inputs. Board startup must call this before matrix/RGB init: runtime init
 * does not touch inactive routes and relies on this early quiesce step.
 */
void witmod_m252_scan_rgb_safe_off(void);

/* Stops the running scan/PWM engine before reset or bootloader entry. */
void witmod_m252_scan_rgb_shutdown(void);

/* Atomically sets each indicator level; a board without cells ignores the call. */
void witmod_m252_scan_rgb_set_indicators(const uint8_t levels[]);

/* Enables RGB only while USB is configured; matrix scanning remains active. */
void witmod_m252_scan_rgb_set_usb_configured(bool configured);
