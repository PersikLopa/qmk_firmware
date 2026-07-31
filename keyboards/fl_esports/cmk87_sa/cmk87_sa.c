// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#include "cmk87_sa_board_hw.h"
#include "cmk87_sa_debounce.h"
#include "quantum.h"
#include "platforms/chibios/drivers/witmod_m252_scan_rgb.h"
#include "timer.h"
#include "usb_device_state.h"

#if defined(VIA_ENABLE)
#    include "via.h"
#endif

#define CMK87_SA_EECONFIG_VERSION 0xC2000000U
#define CMK87_SA_EECONFIG_VERSION_MASK 0xFF000000U
#define CMK87_SA_EECONFIG_LEGACY_INDICATOR_VERSION 0x434D0100U
#define CMK87_SA_EECONFIG_LEGACY_INDICATOR_MASK 0xFFFFFF00U

typedef struct {
    bool     active;
    bool     candidate;
    uint8_t  candidate_count;
    uint32_t poll_timer;
} debounced_switch_t;

static inline void debounced_switch_init(debounced_switch_t *debounced, bool active) {
    debounced->active          = active;
    debounced->candidate       = active;
    debounced->candidate_count = 0;
    debounced->poll_timer      = timer_read32();
}

static inline bool debounced_switch_poll(debounced_switch_t *debounced, bool sampled_active, uint32_t poll_ms, uint8_t debounce_samples) {
    if (timer_elapsed32(debounced->poll_timer) < poll_ms) {
        return false;
    }
    debounced->poll_timer = timer_read32();

    if (sampled_active == debounced->active) {
        debounced->candidate_count = 0;
        return false;
    }

    if (sampled_active != debounced->candidate) {
        debounced->candidate       = sampled_active;
        debounced->candidate_count = 1;
    } else {
        ++debounced->candidate_count;
    }

    if (debounced->candidate_count >= debounce_samples) {
        debounced->candidate_count = 0;
        debounced->active          = sampled_active;
        return true;
    }

    return false;
}

static debounced_switch_t cmk87_sa_host_mode_switch;
static debounced_switch_t cmk87_sa_matrix_lock_switch;
static bool               cmk87_sa_indicator_state[CMK87_SA_BOARD_INDICATOR_COUNT];
static uint8_t            cmk87_sa_indicator_brightness = CMK87_SA_INDICATOR_BRIGHTNESS;
static bool               cmk87_sa_config_dirty;

/* [31:24] version, [23:16] debounce ms, [15:8] algorithm, [7:0] indicator brightness */
static inline uint32_t cmk87_sa_config_eeprom_value(void) {
    return CMK87_SA_EECONFIG_VERSION | ((uint32_t)cmk87_sa_debounce_get_time() << 16U) | ((uint32_t)cmk87_sa_debounce_get_algorithm() << 8U) | cmk87_sa_indicator_brightness;
}

void eeconfig_init_kb(void) {
    cmk87_sa_indicator_brightness = CMK87_SA_INDICATOR_BRIGHTNESS;
    cmk87_sa_debounce_configure(CMK87_SA_DEBOUNCE_ALGORITHM_DEFAULT, DEBOUNCE);
    cmk87_sa_config_dirty = false;
    eeconfig_update_kb(cmk87_sa_config_eeprom_value());
    eeconfig_init_user();
}

static inline void cmk87_sa_load_config(void) {
    const uint32_t value = eeconfig_read_kb();
    uint8_t        algorithm;
    uint8_t        debounce_ms;
    bool           rewrite = false;

    if ((value & CMK87_SA_EECONFIG_VERSION_MASK) == CMK87_SA_EECONFIG_VERSION) {
        cmk87_sa_indicator_brightness = (uint8_t)value;
        algorithm                     = (uint8_t)(value >> 8U);
        debounce_ms                   = (uint8_t)(value >> 16U);

        if (algorithm >= CMK87_SA_DEBOUNCE_ALGORITHM_COUNT) {
            algorithm = CMK87_SA_DEBOUNCE_ALGORITHM_DEFAULT;
            rewrite   = true;
        }
        if (debounce_ms > CMK87_SA_DEBOUNCE_TIME_MAX) {
            debounce_ms = CMK87_SA_DEBOUNCE_TIME_MAX;
            rewrite     = true;
        }
    } else if ((value & CMK87_SA_EECONFIG_LEGACY_INDICATOR_MASK) == CMK87_SA_EECONFIG_LEGACY_INDICATOR_VERSION) {
        cmk87_sa_indicator_brightness = (uint8_t)value;
        algorithm                     = CMK87_SA_DEBOUNCE_ALGORITHM_DEFAULT;
        debounce_ms                   = DEBOUNCE;
        rewrite                       = true;
    } else {
        cmk87_sa_indicator_brightness = CMK87_SA_INDICATOR_BRIGHTNESS;
        algorithm                     = CMK87_SA_DEBOUNCE_ALGORITHM_DEFAULT;
        debounce_ms                   = DEBOUNCE;
        rewrite                       = true;
    }

    cmk87_sa_debounce_configure(algorithm, debounce_ms);
    if (rewrite) {
        eeconfig_update_kb(cmk87_sa_config_eeprom_value());
    }
    cmk87_sa_config_dirty = false;
}

static inline void cmk87_sa_save_config(void) {
    if (!cmk87_sa_config_dirty) {
        return;
    }

    eeconfig_update_kb(cmk87_sa_config_eeprom_value());
    cmk87_sa_config_dirty = false;
}

static inline void cmk87_sa_clear_keyboard_state(void) {
    clear_keyboard();
    layer_clear();
}

static inline void cmk87_sa_apply_indicators(void) {
    const uint8_t level = hsv_to_rgb((hsv_t){.v = cmk87_sa_indicator_brightness}).r;
    uint8_t       levels[CMK87_SA_BOARD_INDICATOR_COUNT];

    for (uint8_t i = 0; i < ARRAY_SIZE(cmk87_sa_indicator_state); ++i) {
        levels[i] = cmk87_sa_indicator_state[i] ? level : 0U;
    }

    witmod_m252_scan_rgb_set_indicators(levels);
}

static inline void cmk87_sa_set_indicator_brightness(uint8_t brightness) {
    if (cmk87_sa_indicator_brightness == brightness) {
        return;
    }

    cmk87_sa_indicator_brightness = brightness;
    cmk87_sa_config_dirty         = true;
    cmk87_sa_apply_indicators();
}

static inline bool cmk87_sa_set_debounce_algorithm(uint8_t algorithm) {
    if (algorithm >= CMK87_SA_DEBOUNCE_ALGORITHM_COUNT) {
        return false;
    }

    if (cmk87_sa_debounce_get_algorithm() != algorithm) {
        cmk87_sa_debounce_configure(algorithm, cmk87_sa_debounce_get_time());
        cmk87_sa_config_dirty = true;
    }
    return true;
}

static inline void cmk87_sa_set_debounce_time(uint8_t debounce_ms) {
    if (debounce_ms > CMK87_SA_DEBOUNCE_TIME_MAX) {
        debounce_ms = CMK87_SA_DEBOUNCE_TIME_MAX;
    }

    if (cmk87_sa_debounce_get_time() == debounce_ms) {
        return;
    }

    cmk87_sa_debounce_configure(cmk87_sa_debounce_get_algorithm(), debounce_ms);
    cmk87_sa_config_dirty = true;
}

static inline void cmk87_sa_update_win_lock_indicator(void) {
    if (cmk87_sa_indicator_state[CMK87_SA_BOARD_INDICATOR_WIN_LOCK] == keymap_config.no_gui) {
        return;
    }

    cmk87_sa_indicator_state[CMK87_SA_BOARD_INDICATOR_WIN_LOCK] = keymap_config.no_gui;
    cmk87_sa_apply_indicators();
}

static void cmk87_sa_set_alt_gui_swap(bool enabled, bool release_keys) {
    if (keymap_config.swap_lalt_lgui == enabled && keymap_config.swap_ralt_rgui == enabled) {
        return;
    }

    if (release_keys) {
        cmk87_sa_clear_keyboard_state();
    }

    keymap_config.swap_lalt_lgui = enabled;
    keymap_config.swap_ralt_rgui = enabled;
}

static inline void cmk87_sa_set_matrix_input_lock(bool enabled) {
    if (cmk87_sa_indicator_state[CMK87_SA_BOARD_INDICATOR_INPUT_LOCK] == enabled) {
        return;
    }

    cmk87_sa_indicator_state[CMK87_SA_BOARD_INDICATOR_INPUT_LOCK] = enabled;
    if (enabled) {
        cmk87_sa_clear_keyboard_state();
    }
    cmk87_sa_apply_indicators();
}

void keyboard_post_init_kb(void) {
    cmk87_sa_load_config();
    cmk87_sa_board_switches_init();

    const bool startup_is_macos = cmk87_sa_board_host_mode_switch_is_macos();
    debounced_switch_init(&cmk87_sa_host_mode_switch, startup_is_macos);
    cmk87_sa_set_alt_gui_swap(startup_is_macos, false);

    const bool matrix_lock_active = cmk87_sa_board_matrix_lock_switch_active();
    debounced_switch_init(&cmk87_sa_matrix_lock_switch, matrix_lock_active);
    cmk87_sa_set_matrix_input_lock(matrix_lock_active);
    cmk87_sa_update_win_lock_indicator();

    keyboard_post_init_user();
}

void notify_usb_device_state_change_kb(struct usb_device_state usb_device_state) {
    witmod_m252_scan_rgb_set_usb_configured(usb_device_state.configure_state == USB_DEVICE_STATE_CONFIGURED);
    notify_usb_device_state_change_user(usb_device_state);
}

void housekeeping_task_kb(void) {
    if (debounced_switch_poll(&cmk87_sa_host_mode_switch, cmk87_sa_board_host_mode_switch_is_macos(), CMK87_SA_SWITCH_POLL_MS, CMK87_SA_SWITCH_DEBOUNCE_SAMPLES)) {
        cmk87_sa_set_alt_gui_swap(cmk87_sa_host_mode_switch.active, true);
    }

    if (debounced_switch_poll(&cmk87_sa_matrix_lock_switch, cmk87_sa_board_matrix_lock_switch_active(), CMK87_SA_SWITCH_POLL_MS, CMK87_SA_SWITCH_DEBOUNCE_SAMPLES)) {
        cmk87_sa_set_matrix_input_lock(cmk87_sa_matrix_lock_switch.active);
    }

    cmk87_sa_update_win_lock_indicator();
}

bool led_update_kb(led_t led_state) {
    cmk87_sa_indicator_state[CMK87_SA_BOARD_INDICATOR_CAPS_LOCK]   = led_state.caps_lock;
    cmk87_sa_indicator_state[CMK87_SA_BOARD_INDICATOR_SCROLL_LOCK] = led_state.scroll_lock;
    cmk87_sa_apply_indicators();
    return led_update_user(led_state);
}

bool process_record_kb(uint16_t keycode, keyrecord_t *record) {
    if (cmk87_sa_indicator_state[CMK87_SA_BOARD_INDICATOR_INPUT_LOCK]) {
        return false;
    }

    return process_record_user(keycode, record);
}

#if defined(VIA_ENABLE)

enum {
    CMK87_SA_VIA_VALUE_INDICATOR_BRIGHTNESS = 1U,
    CMK87_SA_VIA_VALUE_DEBOUNCE_ALGORITHM,
    CMK87_SA_VIA_VALUE_DEBOUNCE_TIME,
};

void via_custom_value_command_kb(uint8_t *data, uint8_t length) {
    if (length == 0U) {
        return;
    }

    if (length < 2U || data[1] != id_custom_channel) {
        data[0] = id_unhandled;
        return;
    }

    switch (data[0]) {
        case id_custom_get_value:
            if (length >= 4U) {
                switch (data[2]) {
                    case CMK87_SA_VIA_VALUE_INDICATOR_BRIGHTNESS:
                        data[3] = cmk87_sa_indicator_brightness;
                        return;
                    case CMK87_SA_VIA_VALUE_DEBOUNCE_ALGORITHM:
                        data[3] = cmk87_sa_debounce_get_algorithm();
                        return;
                    case CMK87_SA_VIA_VALUE_DEBOUNCE_TIME:
                        data[3] = cmk87_sa_debounce_get_time();
                        return;
                }
            }
            break;
        case id_custom_set_value:
            if (length >= 4U) {
                switch (data[2]) {
                    case CMK87_SA_VIA_VALUE_INDICATOR_BRIGHTNESS:
                        cmk87_sa_set_indicator_brightness(data[3]);
                        return;
                    case CMK87_SA_VIA_VALUE_DEBOUNCE_ALGORITHM:
                        if (cmk87_sa_set_debounce_algorithm(data[3])) {
                            return;
                        }
                        break;
                    case CMK87_SA_VIA_VALUE_DEBOUNCE_TIME:
                        cmk87_sa_set_debounce_time(data[3]);
                        return;
                }
            }
            break;
        case id_custom_save:
            cmk87_sa_save_config();
            return;
    }

    data[0] = id_unhandled;
}

#endif
