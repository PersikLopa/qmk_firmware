// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#include "platforms/chibios/drivers/witmod_m252_scan_rgb.h"

#include <stddef.h>
#include <string.h>

#include "quantum.h"
#include "M251/stddriver/clk.h"
#include "M251/stddriver/sys.h"

#if !defined(RGB_MATRIX_ENABLE)
#    error "witmod_m252_scan_rgb requires RGB_MATRIX_ENABLE"
#endif

#if !defined(RGB_MATRIX_CUSTOM)
#    error "witmod_m252_scan_rgb requires RGB_MATRIX_CUSTOM"
#endif

// All PWM/BPWM units expose six output channels.
#define WITMOD_M252_SCAN_RGB_PWM_CHANNEL_MASK 0x3FU
#define WITMOD_M252_SCAN_RGB_PWM_CHANNELS_PER_UNIT 6U
#define WITMOD_M252_SCAN_RGB_PWM_OUTPUT_COUNT (WITMOD_M252_SCAN_RGB_PWM_UNIT_COUNT * WITMOD_M252_SCAN_RGB_PWM_CHANNELS_PER_UNIT)
#define WITMOD_M252_SCAN_RGB_PWM_OUTPUT_ROWS (WITMOD_M252_SCAN_RGB_PWM_OUTPUT_COUNT / WITMOD_M252_SCAN_RGB_COMPONENT_COUNT)
#define WITMOD_M252_SCAN_RGB_MATRIX_OUTPUT_COUNT (MATRIX_ROWS * WITMOD_M252_SCAN_RGB_COMPONENT_COUNT)
#define WITMOD_M252_SCAN_RGB_PWM_ALL_CLOCK_MASK (CLK_APBCLK1_PWM0CKEN_Msk | CLK_APBCLK1_PWM1CKEN_Msk | CLK_APBCLK1_BPWM0CKEN_Msk | CLK_APBCLK1_BPWM1CKEN_Msk)
#define WITMOD_M252_SCAN_RGB_BUFFER_SIZE (RGB_MATRIX_LED_COUNT * WITMOD_M252_SCAN_RGB_COMPONENT_COUNT)
#define WITMOD_M252_SCAN_RGB_MSKEN_CLEAR_MASK(channel) ((uint8_t)~(1U << (channel)))
#define WITMOD_M252_SCAN_RGB_PWM_UNIT_STRIDE (PWM1_BASE - PWM0_BASE)

// Standard PWM uses pair counters 0, 2, and 4 for channels 0..5; BPWM uses a
// single shared counter for all six channels.
#define WITMOD_M252_SCAN_RGB_PWM_COUNTER_ENABLE_MASK 0x15U
#define WITMOD_M252_SCAN_RGB_BPWM_COUNTER_ENABLE_MASK 0x01U

// Immediately load PERIOD/CMPDAT for all six PWM/BPWM channels.
#define WITMOD_M252_SCAN_RGB_PWM_IMMEDIATE_LOAD_MASK 0x003F0000U

// WGCTL0/WGCTL1 program active-high PWM pulses: outputs stay low at period
// boundaries and go high on compare matches.  Keep these as packed register
// values; expanding them into per-channel bit macros makes the init code noisier.
#define WITMOD_M252_SCAN_RGB_WGCTL0_ACTIVE_HIGH 0x0AAA0AAAU
#define WITMOD_M252_SCAN_RGB_WGCTL1_ACTIVE_HIGH 0x00000555U

#if !defined(WITMOD_M252_SCAN_RGB_EXTRA_REQUIRED_OUTPUT_MASK)
#    define WITMOD_M252_SCAN_RGB_EXTRA_REQUIRED_OUTPUT_MASK 0U
#endif

#define WITMOD_M252_SCAN_RGB_REQUIRED_OUTPUT_MASK (((UINT32_C(1) << WITMOD_M252_SCAN_RGB_MATRIX_OUTPUT_COUNT) - 1U) | WITMOD_M252_SCAN_RGB_EXTRA_REQUIRED_OUTPUT_MASK)
#define WITMOD_M252_SCAN_RGB_BPWM0_OUTPUT_BITS (UINT32_C(0x3F) << 18U)

_Static_assert(WITMOD_M252_SCAN_RGB_PWM_UNIT_COUNT == 4U, "witmod_m252_scan_rgb expects four PWM units");
_Static_assert(WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM0 == 0U && WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM1 == 1U && WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM0 == 2U && WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM1 == 3U, "PWM unit indexes must follow peripheral address order");
_Static_assert(WITMOD_M252_SCAN_RGB_PWM_OUTPUT_COUNT < 32U, "witmod_m252_scan_rgb output selection must fit uint32_t");
_Static_assert(MATRIX_COLS <= (sizeof(matrix_row_t) * 8U), "witmod_m252_scan_rgb requires matrix_row_t to hold all matrix columns");
_Static_assert(MATRIX_ROWS <= WITMOD_M252_SCAN_RGB_PWM_OUTPUT_ROWS, "witmod_m252_scan_rgb has more matrix rows than RGB outputs");
_Static_assert(WITMOD_M252_SCAN_RGB_INDICATOR_COUNT <= UINT8_MAX, "witmod_m252_scan_rgb indicator count must fit uint8_t");
_Static_assert(RGB_MATRIX_LED_COUNT <= UINT8_MAX, "witmod_m252_scan_rgb expects QMK RGB Matrix LED indexes to fit uint8_t");
_Static_assert(WITMOD_M252_SCAN_RGB_SCAN_TIMER_FREQUENCY > 0U, "witmod_m252_scan_rgb GPT frequency must be positive");
_Static_assert(WITMOD_M252_SCAN_RGB_SCAN_TIMER_INTERVAL > 0U, "witmod_m252_scan_rgb GPT interval must be positive");
_Static_assert(BPWM0_BASE == (PWM0_BASE + (2U * WITMOD_M252_SCAN_RGB_PWM_UNIT_STRIDE)), "BPWM0 must follow PWM1");
_Static_assert(BPWM1_BASE == (PWM0_BASE + (3U * WITMOD_M252_SCAN_RGB_PWM_UNIT_STRIDE)), "BPWM1 must follow BPWM0");
_Static_assert(offsetof(PWM_T, CMPDAT) == offsetof(BPWM_T, CMPDAT), "PWM and BPWM compare registers must share an offset");
_Static_assert((WITMOD_M252_SCAN_RGB_REQUIRED_OUTPUT_MASK >> WITMOD_M252_SCAN_RGB_PWM_OUTPUT_COUNT) == 0U, "topology output mask exceeds the route table");

typedef struct {
    // The ISR reads rgb_active while QMK renders into rgb_inactive.
    uint8_t *volatile rgb_active;
    uint8_t         *rgb_inactive;
    volatile uint8_t scan_column;
    volatile bool    rgb_output_enabled;
    volatile bool    rgb_output_initialized;
} scan_rgb_state_t;

static const pin_t matrix_row_pins[] = MATRIX_ROW_PINS;
static const pin_t matrix_col_pins[] = MATRIX_COL_PINS;

/*
 * Common M252 PWM/MFP routing for all eight RGB row slots. Runtime init claims
 * only the matrix/indicator entries needed by the board; safe_off() still uses
 * the full table to quiesce inherited firmware state.
 */
#define WITMOD_M252_SCAN_RGB_ROUTE(reg_, field_, function_, unit_, channel_)  \
    {                                                                          \
        .mfp_reg_offset = offsetof(SYS_T, reg_),                               \
        .mfp_field_pos  = field_##_Pos,                                        \
        .mfp_function   = (uint8_t)(field_##_##function_ >> field_##_Pos),     \
        .pwm            = WITMOD_M252_SCAN_RGB_PWM((unit_), (channel_)),      \
    }

static const witmod_m252_scan_rgb_output_t rgb_outputs[] = {
    /* Row 0. */
    WITMOD_M252_SCAN_RGB_ROUTE(GPB_MFPH, SYS_GPB_MFPH_PB8MFP, BPWM1_CH3, WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM1, 3),
    WITMOD_M252_SCAN_RGB_ROUTE(GPB_MFPL, SYS_GPB_MFPL_PB7MFP, BPWM1_CH4, WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM1, 4),
    WITMOD_M252_SCAN_RGB_ROUTE(GPC_MFPL, SYS_GPC_MFPL_PC7MFP, PWM1_CH2, WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM1, 2),
    /* Row 1. */
    WITMOD_M252_SCAN_RGB_ROUTE(GPB_MFPH, SYS_GPB_MFPH_PB9MFP, BPWM1_CH2, WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM1, 2),
    WITMOD_M252_SCAN_RGB_ROUTE(GPB_MFPL, SYS_GPB_MFPL_PB6MFP, BPWM1_CH5, WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM1, 5),
    WITMOD_M252_SCAN_RGB_ROUTE(GPC_MFPL, SYS_GPC_MFPL_PC6MFP, PWM1_CH3, WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM1, 3),
    /* Row 2. */
    WITMOD_M252_SCAN_RGB_ROUTE(GPB_MFPH, SYS_GPB_MFPH_PB10MFP, BPWM1_CH1, WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM1, 1),
    WITMOD_M252_SCAN_RGB_ROUTE(GPB_MFPL, SYS_GPB_MFPL_PB5MFP, PWM0_CH0, WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM0, 0),
    WITMOD_M252_SCAN_RGB_ROUTE(GPA_MFPL, SYS_GPA_MFPL_PA7MFP, PWM1_CH4, WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM1, 4),
    /* Row 3. */
    WITMOD_M252_SCAN_RGB_ROUTE(GPB_MFPH, SYS_GPB_MFPH_PB11MFP, BPWM1_CH0, WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM1, 0),
    WITMOD_M252_SCAN_RGB_ROUTE(GPB_MFPL, SYS_GPB_MFPL_PB4MFP, PWM0_CH1, WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM0, 1),
    WITMOD_M252_SCAN_RGB_ROUTE(GPA_MFPL, SYS_GPA_MFPL_PA6MFP, PWM1_CH5, WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM1, 5),
    /* Row 4. */
    WITMOD_M252_SCAN_RGB_ROUTE(GPB_MFPH, SYS_GPB_MFPH_PB14MFP, PWM1_CH1, WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM1, 1),
    WITMOD_M252_SCAN_RGB_ROUTE(GPB_MFPL, SYS_GPB_MFPL_PB3MFP, PWM0_CH2, WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM0, 2),
    WITMOD_M252_SCAN_RGB_ROUTE(GPA_MFPL, SYS_GPA_MFPL_PA1MFP, PWM0_CH4, WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM0, 4),
    /* Row 5. */
    WITMOD_M252_SCAN_RGB_ROUTE(GPB_MFPH, SYS_GPB_MFPH_PB15MFP, PWM1_CH0, WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM1, 0),
    WITMOD_M252_SCAN_RGB_ROUTE(GPB_MFPL, SYS_GPB_MFPL_PB2MFP, PWM0_CH3, WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM0, 3),
    WITMOD_M252_SCAN_RGB_ROUTE(GPA_MFPL, SYS_GPA_MFPL_PA0MFP, PWM0_CH5, WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM0, 5),
    /* Row 6. */
    WITMOD_M252_SCAN_RGB_ROUTE(GPA_MFPL, SYS_GPA_MFPL_PA5MFP, BPWM0_CH5, WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM0, 5),
    WITMOD_M252_SCAN_RGB_ROUTE(GPA_MFPL, SYS_GPA_MFPL_PA4MFP, BPWM0_CH4, WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM0, 4),
    WITMOD_M252_SCAN_RGB_ROUTE(GPA_MFPL, SYS_GPA_MFPL_PA3MFP, BPWM0_CH3, WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM0, 3),
    /* Row 7. */
    WITMOD_M252_SCAN_RGB_ROUTE(GPA_MFPH, SYS_GPA_MFPH_PA11MFP, BPWM0_CH0, WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM0, 0),
    WITMOD_M252_SCAN_RGB_ROUTE(GPA_MFPH, SYS_GPA_MFPH_PA10MFP, BPWM0_CH1, WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM0, 1),
    WITMOD_M252_SCAN_RGB_ROUTE(GPA_MFPH, SYS_GPA_MFPH_PA9MFP, BPWM0_CH2, WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM0, 2),
};

#undef WITMOD_M252_SCAN_RGB_ROUTE

_Static_assert(ARRAY_SIZE(matrix_row_pins) == MATRIX_ROWS, "row pin table must match MATRIX_ROWS");
_Static_assert(ARRAY_SIZE(matrix_col_pins) == MATRIX_COLS, "column pin table must match MATRIX_COLS");
_Static_assert(ARRAY_SIZE(rgb_outputs) == WITMOD_M252_SCAN_RGB_PWM_OUTPUT_COUNT, "default RGB output map must cover all PWM channels");

static volatile matrix_row_t isr_matrix[MATRIX_ROWS];
static volatile matrix_row_t published_matrix[MATRIX_ROWS];
#if WITMOD_M252_SCAN_RGB_INDICATOR_COUNT > 0U
static volatile uint8_t indicator_levels[WITMOD_M252_SCAN_RGB_INDICATOR_COUNT];
#endif
static uint8_t          rgb_buffer_a[WITMOD_M252_SCAN_RGB_BUFFER_SIZE];
static uint8_t          rgb_buffer_b[WITMOD_M252_SCAN_RGB_BUFFER_SIZE];
static scan_rgb_state_t state = {
    .rgb_active   = rgb_buffer_a,
    .rgb_inactive = rgb_buffer_b,
};

static void scan_timer_callback(GPTDriver *gptp);

static const GPTConfig scan_timer_config = {
    .frequency = WITMOD_M252_SCAN_RGB_SCAN_TIMER_FREQUENCY,
    .callback  = scan_timer_callback,
};

static inline uint8_t *buffer_cell(uint8_t *buffer, uint8_t index, uint8_t component) {
    return &buffer[(index * WITMOD_M252_SCAN_RGB_COMPONENT_COUNT) + component];
}

static inline uint8_t *inactive_cell(uint8_t index, uint8_t component) {
    return buffer_cell(state.rgb_inactive, index, component);
}

static inline bool bpwm0_active(void) {
    return (WITMOD_M252_SCAN_RGB_REQUIRED_OUTPUT_MASK & WITMOD_M252_SCAN_RGB_BPWM0_OUTPUT_BITS) != 0U;
}

/* Runtime routing is computed once during initialization, never in the ISR. */
static bool pwm_required_output_masks(uint8_t masks[]) {
    memset(masks, 0, WITMOD_M252_SCAN_RGB_PWM_UNIT_COUNT);

    for (uint8_t output = 0; output < WITMOD_M252_SCAN_RGB_PWM_OUTPUT_COUNT; ++output) {
        if ((WITMOD_M252_SCAN_RGB_REQUIRED_OUTPUT_MASK & (UINT32_C(1) << output)) == 0U) {
            continue;
        }

        const uint8_t pwm = rgb_outputs[output].pwm;
        uint8_t      *mask = &masks[pwm >> 3U];
        const uint8_t bit  = 1U << (pwm & 7U);

        if ((*mask & bit) != 0U) {
            return false;
        }
        *mask |= bit;
    }

    return true;
}

static inline void pwm_blank(void) {
    PWM0->MSKEN = WITMOD_M252_SCAN_RGB_PWM_CHANNEL_MASK;
    PWM1->MSKEN = WITMOD_M252_SCAN_RGB_PWM_CHANNEL_MASK;
    if (bpwm0_active()) {
        BPWM0->MSKEN = WITMOD_M252_SCAN_RGB_PWM_CHANNEL_MASK;
    }
    BPWM1->MSKEN = WITMOD_M252_SCAN_RGB_PWM_CHANNEL_MASK;
}

static inline void pwm_outputs_enable(const uint8_t masks[]) {
    PWM0->POEN = masks[WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM0];
    PWM1->POEN = masks[WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM1];
    if (bpwm0_active()) {
        BPWM0->POEN = masks[WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM0];
    }
    BPWM1->POEN = masks[WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM1];
}

static inline void pwm_outputs_disable_all(void) {
    PWM0->POEN  = 0;
    PWM1->POEN  = 0;
    BPWM0->POEN = 0;
    BPWM1->POEN = 0;
}

static inline void pwm_counters_enable(void) {
    PWM0->CNTEN = WITMOD_M252_SCAN_RGB_PWM_COUNTER_ENABLE_MASK;
    PWM1->CNTEN = WITMOD_M252_SCAN_RGB_PWM_COUNTER_ENABLE_MASK;
    if (bpwm0_active()) {
        BPWM0->CNTEN = WITMOD_M252_SCAN_RGB_BPWM_COUNTER_ENABLE_MASK;
    }
    BPWM1->CNTEN = WITMOD_M252_SCAN_RGB_BPWM_COUNTER_ENABLE_MASK;
}

static inline void pwm_counters_disable_all(void) {
    PWM0->CNTEN  = 0;
    PWM1->CNTEN  = 0;
    BPWM0->CNTEN = 0;
    BPWM1->CNTEN = 0;
}

// This runs in the Timer1 ISR; count is a board-tuned loop count, not time.
static inline void gpio_settle_delay(uint32_t count) {
    for (volatile uint32_t delay = 0; delay < count * 4U; ++delay) {
        __NOP();
    }
}

/*
 * The output descriptor packs a PWM/BPWM unit and channel. Both peripherals
 * have compatible CMPDAT layouts, checked by the assertions above, so this
 * one address calculation serves every routed RGB output.
 */
static inline volatile uint32_t *pwm_cmpdat(witmod_m252_scan_rgb_pwm_unit_t unit, uint8_t channel) {
    return (volatile uint32_t *)(PWM0_BASE + ((uint32_t)unit * WITMOD_M252_SCAN_RGB_PWM_UNIT_STRIDE) + offsetof(PWM_T, CMPDAT) + ((uint32_t)channel * sizeof(uint32_t)));
}

// GPIOA..GPIOF register blocks are contiguous and use a fixed 0x40-byte stride.
static inline GPIO_T *gpio_port_by_index(uint8_t index) {
    return (GPIO_T *)(GPIOA_BASE + ((uint32_t)index * 0x40U));
}

/*
 * MFP descriptors keep only a register offset and a four-bit field position.
 * Derive the matching GPIO port and pad when safe_off() restores the pin to
 * plain GPIO mode, rather than maintaining a second pin table.
 */
static inline GPIO_T *mfp_gpio_port(uint8_t reg_offset) {
    return gpio_port_by_index((reg_offset - offsetof(SYS_T, GPA_MFPL)) / 8U);
}

static inline uint8_t mfp_gpio_pad(uint8_t reg_offset, uint8_t field_pos) {
    return (uint8_t)((field_pos / 4U) + ((reg_offset & 4U) != 0U ? 8U : 0U));
}

static inline void mfp_apply_field_unlocked(uint8_t reg_offset, uint8_t field_pos, uint8_t function) {
    volatile uint32_t *reg  = (volatile uint32_t *)((uintptr_t)SYS + reg_offset);
    const uint32_t     mask = 0xFUL << field_pos;

    *reg = (*reg & ~mask) | ((uint32_t)function << field_pos);
}

/* MFP registers are already unlocked by the caller. */
static inline void rgb_route_required_outputs_unlocked(uint32_t required) {
    for (uint8_t i = 0; i < WITMOD_M252_SCAN_RGB_PWM_OUTPUT_COUNT; ++i) {
        if ((required & (UINT32_C(1) << i)) == 0U) {
            continue;
        }

        const witmod_m252_scan_rgb_output_t *output = &rgb_outputs[i];
        mfp_apply_field_unlocked(output->mfp_reg_offset, output->mfp_field_pos, output->mfp_function);
    }
}

/*
 * MSKEN uses inverted logic: a set bit forces the low MSK value, while a
 * cleared bit lets PWM through. Start with every output masked and unmask only
 * non-zero values so a stale channel cannot remain active on the next column.
 */
static inline void pwm_load_output(const witmod_m252_scan_rgb_output_t *output, uint8_t value, uint8_t msken[], bool output_enabled) {
    const uint8_t unit    = output->pwm >> 3U;
    const uint8_t channel = output->pwm & 7U;

    *pwm_cmpdat(unit, channel) = value;

    if (output_enabled && value != 0U) {
        msken[unit] &= WITMOD_M252_SCAN_RGB_MSKEN_CLEAR_MASK(channel);
    } else {
        msken[unit] |= 1U << channel;
    }
}

// An indicator shares an RGB output and is overlaid only on its scan column.
static inline void pwm_load_indicators(uint8_t col, uint8_t msken[], bool output_enabled) {
#if WITMOD_M252_SCAN_RGB_INDICATOR_COUNT > 0U
    const witmod_m252_scan_rgb_indicator_cell_t *indicators = witmod_m252_scan_rgb_config.indicator_cells;

    if (indicators == NULL) {
        return;
    }

    for (uint8_t i = 0; i < WITMOD_M252_SCAN_RGB_INDICATOR_COUNT; ++i) {
        const witmod_m252_scan_rgb_indicator_cell_t *indicator = &indicators[i];

        if (indicator->column == col) {
            pwm_load_output(&rgb_outputs[indicator->output], indicator_levels[i], msken, output_enabled);
        }
    }
#else
    (void)col;
    (void)msken;
    (void)output_enabled;
#endif
}

/*
 * Columns are active-low. Drive every column high before reconfiguring rows so
 * no transient column remains selected. The default masks are the common M252
 * scan-bus profile; board topology can provide a different set.
 */
static inline void release_columns(void) {
    const uint16_t *masks = witmod_m252_scan_rgb_config.column_release_masks;

    if (masks == NULL) {
        palSetPort(PA, 0x0004U);
        palSetPort(PB, 0x3003U);
        palSetPort(PC, 0x4000U);
        palSetPort(PD, 0x8007U);
        palSetPort(PF, 0x007FU);
        return;
    }

    for (uint8_t i = 0; i < M251_GPIO_PORT_COUNT; ++i) {
        palSetPort(gpio_port_by_index(i), masks[i]);
    }
}

/*
 * The shared matrix/RGB row bus needs a short precharge before every sample.
 * The fast profile temporarily applies the configured PC/PD GPIO state, drives
 * it high, waits for it to settle, and clears only the temporary mode bits.
 * These packed values are an electrical profile, not generic GPIO setup;
 * boards with a different port shape provide precharge_quirks.
 */
static inline void precharge_rows(void) {
    const witmod_m252_scan_rgb_precharge_quirk_t *quirks = witmod_m252_scan_rgb_config.precharge_quirks;

    if (quirks == NULL) {
        PC->MODE = (PC->MODE & ~WITMOD_M252_SCAN_RGB_PRECHARGE_PC_MODE_CLEAR_MASK) | WITMOD_M252_SCAN_RGB_PRECHARGE_PC_MODE_SET_BITS;
        PD->MODE = (PD->MODE & ~WITMOD_M252_SCAN_RGB_PRECHARGE_PD_MODE_CLEAR_MASK) | WITMOD_M252_SCAN_RGB_PRECHARGE_PD_MODE_SET_BITS;
        PC->DOUT |= WITMOD_M252_SCAN_RGB_PRECHARGE_PC_DOUT_SET_MASK;
        PD->DOUT |= WITMOD_M252_SCAN_RGB_PRECHARGE_PD_DOUT_SET_MASK;

        gpio_settle_delay(WITMOD_M252_SCAN_RGB_PRECHARGE_SETTLE_LOOPS);

        PC->MODE &= ~WITMOD_M252_SCAN_RGB_PRECHARGE_PC_MODE_CLEAR_MASK;
        PD->MODE &= ~WITMOD_M252_SCAN_RGB_PRECHARGE_PD_MODE_CLEAR_MASK;
        return;
    }

    for (uint8_t i = 0; i < witmod_m252_scan_rgb_config.precharge_quirk_count; ++i) {
        const witmod_m252_scan_rgb_precharge_quirk_t *entry = &quirks[i];
        entry->port->MODE                                    = (entry->port->MODE & ~entry->mode_clear_mask) | entry->mode_set_bits;
        entry->port->DOUT |= entry->dout_set_mask;
    }

    gpio_settle_delay(WITMOD_M252_SCAN_RGB_PRECHARGE_SETTLE_LOOPS);

    for (uint8_t i = 0; i < witmod_m252_scan_rgb_config.precharge_quirk_count; ++i) {
        const witmod_m252_scan_rgb_precharge_quirk_t *entry = &quirks[i];
        entry->port->MODE &= ~entry->mode_clear_mask;
    }
}

void witmod_m252_scan_rgb_safe_off(void) {
    // Normalize inherited clocking and make every owned register accessible
    // before quiescing unknown firmware state.
    SystemUnlockReg();
    CLK->PCLKDIV = CLK_PCLKDIV_APB0DIV_DIV2 | CLK_PCLKDIV_APB1DIV_DIV2;
    CLK->APBCLK0 |= CLK_APBCLK0_TMR1CKEN_Msk;
    CLK->APBCLK1 |= WITMOD_M252_SCAN_RGB_PWM_ALL_CLOCK_MASK;
    SystemLockReg();

    nvicDisableVector(M251_TMR1_NUMBER);
    nvicDisableVector(M251_BRAKE0_NUMBER);
    nvicDisableVector(M251_PWM0_P0_NUMBER);
    nvicDisableVector(M251_PWM0_P1_NUMBER);
    nvicDisableVector(M251_PWM0_P2_NUMBER);
    nvicDisableVector(M251_BRAKE1_NUMBER);
    nvicDisableVector(M251_PWM1_P0_NUMBER);
    nvicDisableVector(M251_PWM1_P1_NUMBER);
    nvicDisableVector(M251_PWM1_P2_NUMBER);
    nvicDisableVector(M251_BPWM0_NUMBER);
    nvicDisableVector(M251_BPWM1_NUMBER);

    TIMER1->CTL = 0;
    pwm_outputs_disable_all();
    pwm_counters_disable_all();

    SystemUnlockReg();
    for (uint8_t i = 0; i < WITMOD_M252_SCAN_RGB_PWM_OUTPUT_COUNT; ++i) {
        const witmod_m252_scan_rgb_output_t *output = &rgb_outputs[i];
        palSetPadMode(mfp_gpio_port(output->mfp_reg_offset), mfp_gpio_pad(output->mfp_reg_offset, output->mfp_field_pos), PAL_MODE_INPUT);
    }
    CLK->APBCLK0 &= ~CLK_APBCLK0_TMR1CKEN_Msk;
    CLK->APBCLK1 &= ~WITMOD_M252_SCAN_RGB_PWM_ALL_CLOCK_MASK;
    SystemLockReg();
}

// Load compare values before restarting PWM counters, then unmask only non-zero
// channels. This order keeps the keyscan-synchronized RGB slice stable.
static inline void pwm_load_column(uint8_t col) {
    uint8_t msken[WITMOD_M252_SCAN_RGB_PWM_UNIT_COUNT] = {
        WITMOD_M252_SCAN_RGB_PWM_CHANNEL_MASK,
        WITMOD_M252_SCAN_RGB_PWM_CHANNEL_MASK,
        WITMOD_M252_SCAN_RGB_PWM_CHANNEL_MASK,
        WITMOD_M252_SCAN_RGB_PWM_CHANNEL_MASK,
    };

    const bool output_enabled = state.rgb_output_enabled;
    uint8_t   *active         = state.rgb_active;

    for (uint8_t row = 0; row < MATRIX_ROWS; ++row) {
        const uint8_t  index       = g_led_config.matrix_co[row][col];
        const uint8_t *rgb         = index < RGB_MATRIX_LED_COUNT ? buffer_cell(active, index, 0U) : NULL;
        const uint8_t  output_base = row * WITMOD_M252_SCAN_RGB_COMPONENT_COUNT;

        for (uint8_t component = 0; component < WITMOD_M252_SCAN_RGB_COMPONENT_COUNT; ++component) {
            const uint8_t value = rgb != NULL ? rgb[component] : 0U;

            pwm_load_output(&rgb_outputs[output_base + component], value, msken, output_enabled);
        }
    }

    pwm_load_indicators(col, msken, output_enabled);

    PWM0->CNTCLR |= WITMOD_M252_SCAN_RGB_PWM_COUNTER_ENABLE_MASK;
    PWM1->CNTCLR |= WITMOD_M252_SCAN_RGB_PWM_COUNTER_ENABLE_MASK;
    if (bpwm0_active()) {
        BPWM0->CNTCLR |= WITMOD_M252_SCAN_RGB_BPWM_COUNTER_ENABLE_MASK;
    }
    BPWM1->CNTCLR |= WITMOD_M252_SCAN_RGB_BPWM_COUNTER_ENABLE_MASK;

    if (!output_enabled) {
        return;
    }

    PWM0->MSKEN = msken[WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM0];
    PWM1->MSKEN = msken[WITMOD_M252_SCAN_RGB_PWM_UNIT_PWM1];
    if (bpwm0_active()) {
        BPWM0->MSKEN = msken[WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM0];
    }
    BPWM1->MSKEN = msken[WITMOD_M252_SCAN_RGB_PWM_UNIT_BPWM1];
}

static inline void sample_rows(uint8_t col) {
    const matrix_row_t col_mask = (matrix_row_t)1U << col;

    // Rows are pulled high; a pressed switch on the selected column reads low.
    for (uint8_t row = 0; row < MATRIX_ROWS; ++row) {
        if (gpio_read_pin(matrix_row_pins[row]) == 0) {
            isr_matrix[row] |= col_mask;
        } else {
            isr_matrix[row] &= ~col_mask;
        }
    }
}

static inline void publish_matrix_frame(void) {
    // QMK reads only complete frames, never a mix of successive column scans.
    for (uint8_t row = 0; row < MATRIX_ROWS; ++row) {
        published_matrix[row] = isr_matrix[row];
    }
}

static inline void begin_column(void) {
    pwm_blank();
    release_columns();
    precharge_rows();
}

static inline void drive_column(uint8_t col) {
    gpio_write_pin_low(matrix_col_pins[col]);
    pwm_load_column(col);
    gpio_settle_delay(WITMOD_M252_SCAN_RGB_SAMPLE_DELAY);
}

static inline void advance_column(void) {
    if (++state.scan_column >= MATRIX_COLS) {
        state.scan_column = 0;
        publish_matrix_frame();
    }
}

// GPTD2/TIMER1 scans one matrix column and displays the matching RGB slice per tick.
// Keep the phase order stable: blank PWM outputs, release/precharge the matrix,
// drive one column, load its PWM values, wait for GPIO settling, then sample.
static inline void timer_tick(void) {
    begin_column();

    const uint8_t col = state.scan_column;
    drive_column(col);
    sample_rows(col);

    advance_column();
}

static void scan_timer_callback(GPTDriver *gptp) {
    (void)gptp;

    timer_tick();
}

static inline void matrix_gpio_init(void) {
    // Preload the released level before making columns outputs to avoid a low glitch.
    release_columns();
    for (uint8_t col = 0; col < MATRIX_COLS; ++col) {
        gpio_set_pin_output(matrix_col_pins[col]);
    }
    for (uint8_t row = 0; row < MATRIX_ROWS; ++row) {
        gpio_set_pin_input_high(matrix_row_pins[row]);
    }
}

static inline void pwm_registers_init(void) {
    PWM0->CTL0 |= WITMOD_M252_SCAN_RGB_PWM_IMMEDIATE_LOAD_MASK;
    PWM1->CTL0 |= WITMOD_M252_SCAN_RGB_PWM_IMMEDIATE_LOAD_MASK;
    for (uint8_t pair = 0; pair < 3; ++pair) {
        PWM0->CLKPSC[pair]      = WITMOD_M252_SCAN_RGB_PWM_PRESCALER;
        PWM1->CLKPSC[pair]      = WITMOD_M252_SCAN_RGB_PWM_PRESCALER;
        PWM0->PERIOD[pair * 2U] = WITMOD_M252_SCAN_RGB_PWM_PERIOD;
        PWM1->PERIOD[pair * 2U] = WITMOD_M252_SCAN_RGB_PWM_PERIOD;
    }

    if (bpwm0_active()) {
        BPWM0->CTL0 |= WITMOD_M252_SCAN_RGB_PWM_IMMEDIATE_LOAD_MASK;
        BPWM0->CLKPSC = WITMOD_M252_SCAN_RGB_PWM_PRESCALER;
        BPWM0->PERIOD = WITMOD_M252_SCAN_RGB_PWM_PERIOD;
    }
    BPWM1->CTL0 |= WITMOD_M252_SCAN_RGB_PWM_IMMEDIATE_LOAD_MASK;
    BPWM1->CLKPSC = WITMOD_M252_SCAN_RGB_PWM_PRESCALER;
    BPWM1->PERIOD = WITMOD_M252_SCAN_RGB_PWM_PERIOD;

    for (uint8_t channel = 0; channel < WITMOD_M252_SCAN_RGB_PWM_CHANNELS_PER_UNIT; ++channel) {
        PWM0->CMPDAT[channel] = 0;
        PWM1->CMPDAT[channel] = 0;
        if (bpwm0_active()) {
            BPWM0->CMPDAT[channel] = 0;
        }
        BPWM1->CMPDAT[channel] = 0;
    }

    PWM0->WGCTL0 = WITMOD_M252_SCAN_RGB_WGCTL0_ACTIVE_HIGH;
    PWM1->WGCTL0 = WITMOD_M252_SCAN_RGB_WGCTL0_ACTIVE_HIGH;
    if (bpwm0_active()) {
        BPWM0->WGCTL0 = WITMOD_M252_SCAN_RGB_WGCTL0_ACTIVE_HIGH;
        BPWM0->WGCTL1 = WITMOD_M252_SCAN_RGB_WGCTL1_ACTIVE_HIGH;
        BPWM0->SSCTL  = WITMOD_M252_SCAN_RGB_BPWM_COUNTER_ENABLE_MASK;
        BPWM0->MSK    = 0;
    }
    BPWM1->WGCTL0 = WITMOD_M252_SCAN_RGB_WGCTL0_ACTIVE_HIGH;
    PWM0->WGCTL1  = WITMOD_M252_SCAN_RGB_WGCTL1_ACTIVE_HIGH;
    PWM1->WGCTL1  = WITMOD_M252_SCAN_RGB_WGCTL1_ACTIVE_HIGH;
    BPWM1->WGCTL1 = WITMOD_M252_SCAN_RGB_WGCTL1_ACTIVE_HIGH;

    PWM0->SSCTL  = WITMOD_M252_SCAN_RGB_PWM_COUNTER_ENABLE_MASK;
    PWM1->SSCTL  = WITMOD_M252_SCAN_RGB_PWM_COUNTER_ENABLE_MASK;
    BPWM1->SSCTL = WITMOD_M252_SCAN_RGB_BPWM_COUNTER_ENABLE_MASK;

    PWM0->MSK  = 0;
    PWM1->MSK  = 0;
    BPWM1->MSK = 0;
    pwm_blank();
}

static inline void pwm_init(void) {
    uint8_t pwm_output_masks[WITMOD_M252_SCAN_RGB_PWM_UNIT_COUNT];
    const uint32_t required_outputs = WITMOD_M252_SCAN_RGB_REQUIRED_OUTPUT_MASK;

    const uint32_t pwm_clock_mask = CLK_APBCLK1_PWM0CKEN_Msk | CLK_APBCLK1_PWM1CKEN_Msk | CLK_APBCLK1_BPWM1CKEN_Msk | (bpwm0_active() ? CLK_APBCLK1_BPWM0CKEN_Msk : 0U);
    const uint32_t pwm_reset_mask = SYS_IPRST2_PWM0RST_Msk | SYS_IPRST2_PWM1RST_Msk | SYS_IPRST2_BPWM1RST_Msk | (bpwm0_active() ? SYS_IPRST2_BPWM0RST_Msk : 0U);

    if (!pwm_required_output_masks(pwm_output_masks)) {
        chSysHalt("Duplicate RGB PWM route");
    }
    release_columns();

    SystemUnlockReg();
    CLK->APBCLK1 = (CLK->APBCLK1 & ~WITMOD_M252_SCAN_RGB_PWM_ALL_CLOCK_MASK) | pwm_clock_mask;

    SYS->IPRST2 |= pwm_reset_mask;
    SYS->IPRST2 &= ~pwm_reset_mask;

    CLK->CLKSEL2 = (CLK->CLKSEL2 & ~(CLK_CLKSEL2_PWM0SEL_Msk | CLK_CLKSEL2_PWM1SEL_Msk | CLK_CLKSEL2_BPWM0SEL_Msk | CLK_CLKSEL2_BPWM1SEL_Msk)) | CLK_CLKSEL2_PWM0SEL_PCLK0 | CLK_CLKSEL2_PWM1SEL_PCLK1 | CLK_CLKSEL2_BPWM0SEL_PCLK0 | CLK_CLKSEL2_BPWM1SEL_PCLK1;

    // Route only matrix/indicator outputs; safe_off() has returned the rest to GPIO inputs.
    pwm_registers_init();
    rgb_route_required_outputs_unlocked(required_outputs);
    SystemLockReg();

    pwm_outputs_enable(pwm_output_masks);
    pwm_counters_enable();
    PWM0->SSTRG = 1U;

}

static inline void scan_timer_start(void) {
    (void)gptStart(&GPTD2, &scan_timer_config);
    gptStartContinuous(&GPTD2, WITMOD_M252_SCAN_RGB_SCAN_TIMER_INTERVAL);
}

void witmod_m252_scan_rgb_shutdown(void) {
    if (GPTD2.state != GPT_STOP) {
        gptStopTimer(&GPTD2);
        gptStop(&GPTD2);
    }
    state.rgb_output_initialized = false;
    pwm_blank();
    release_columns();

    witmod_m252_scan_rgb_safe_off();
}

void witmod_m252_scan_rgb_set_indicators(const uint8_t levels[]) {
#if WITMOD_M252_SCAN_RGB_INDICATOR_COUNT > 0U
    if (levels == NULL || witmod_m252_scan_rgb_config.indicator_cells == NULL) {
        return;
    }

    osalSysLock();
    for (uint8_t i = 0; i < WITMOD_M252_SCAN_RGB_INDICATOR_COUNT; ++i) {
        indicator_levels[i] = levels[i];
    }
    osalSysUnlock();
#else
    (void)levels;
#endif
}

void witmod_m252_scan_rgb_set_usb_configured(bool configured) {
    osalSysLock();
    state.rgb_output_enabled = configured;
    if (!configured && state.rgb_output_initialized) {
        pwm_blank();
    }
    osalSysUnlock();
}

static void matrix_driver_init(void) {}

static void matrix_driver_set_color(int index, uint8_t red, uint8_t green, uint8_t blue) {
    if (index < 0 || index >= RGB_MATRIX_LED_COUNT) {
        return;
    }

    *inactive_cell(index, WITMOD_M252_SCAN_RGB_RED)   = red;
    *inactive_cell(index, WITMOD_M252_SCAN_RGB_GREEN) = green;
    *inactive_cell(index, WITMOD_M252_SCAN_RGB_BLUE)  = blue;
}

static void matrix_driver_set_color_all(uint8_t red, uint8_t green, uint8_t blue) {
    for (int index = 0; index < RGB_MATRIX_LED_COUNT; ++index) {
        matrix_driver_set_color(index, red, green, blue);
    }
}

static void matrix_driver_flush(void) {
    uint8_t *inactive = state.rgb_inactive;

    osalSysLock();
    state.rgb_inactive = state.rgb_active;
    state.rgb_active   = inactive;
    osalSysUnlock();

    // Preserve cells not redrawn by the next QMK render pass.
    memcpy(state.rgb_inactive, inactive, WITMOD_M252_SCAN_RGB_BUFFER_SIZE);
}

void matrix_init_custom(void) {
    // A bus-powered keyboard must not apply its RGB load before USB configuration.
    state.rgb_output_enabled = false;
    matrix_gpio_init();
    pwm_init();
    state.rgb_output_initialized = true;

#if defined(BOOTMAGIC_ENABLE)
    /*
     * Bootmagic scans only twice during startup. Prime a complete frame while
     * Timer1 is still disabled so its first scan sees a held boot key and the
     * second can complete QMK's normal debounce interval.
     */
    state.scan_column = 0U;
    for (uint8_t i = 0; i < MATRIX_COLS; ++i) {
        timer_tick();
    }
#endif

    scan_timer_start();
}

bool matrix_scan_custom(matrix_row_t current_matrix[]) {
    bool changed = false;

    osalSysLock();
    for (uint8_t row = 0; row < MATRIX_ROWS; ++row) {
        const matrix_row_t sampled = published_matrix[row];
        changed |= current_matrix[row] != sampled;
        current_matrix[row] = sampled;
    }
    osalSysUnlock();

    return changed;
}

void suspend_power_down_kb(void) {
    // Keep matrix scanning available for wake; only blank the multiplexed RGB.
    witmod_m252_scan_rgb_set_usb_configured(false);
    suspend_power_down_user();
}

void suspend_wakeup_init_kb(void) {
    // The USB configured-state notification re-enables RGB after resume.
    suspend_wakeup_init_user();
}

const rgb_matrix_driver_t rgb_matrix_driver = {
    .init          = matrix_driver_init,
    .set_color     = matrix_driver_set_color,
    .set_color_all = matrix_driver_set_color_all,
    .flush         = matrix_driver_flush,
};
