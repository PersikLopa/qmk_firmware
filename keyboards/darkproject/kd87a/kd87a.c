// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#include "kd87a_board_hw.h"
#include "kd87a_debounce.h"
#include "quantum.h"
#include "platforms/chibios/drivers/witmod_m252_scan_rgb.h"
#include "usb_device_state.h"

#if defined(VIA_ENABLE)
#    include "via.h"
#endif

#define KD87A_EECONFIG_VERSION 0xC2000000U
#define KD87A_EECONFIG_VERSION_MASK 0xFF000000U
#define KD87A_EECONFIG_LEGACY_INDICATOR_VERSION 0x434D0100U
#define KD87A_EECONFIG_LEGACY_INDICATOR_MASK 0xFFFFFF00U

static bool    kd87a_indicator_state[KD87A_BOARD_INDICATOR_COUNT];
static uint8_t kd87a_indicator_brightness = KD87A_INDICATOR_BRIGHTNESS;
static bool    kd87a_config_dirty;

/* [31:24] version, [23:16] debounce ms, [15:8] algorithm, [7:0] indicator brightness */
static inline uint32_t kd87a_config_eeprom_value(void) {
    return KD87A_EECONFIG_VERSION | ((uint32_t)kd87a_debounce_get_time() << 16U) | ((uint32_t)kd87a_debounce_get_algorithm() << 8U) | kd87a_indicator_brightness;
}

void eeconfig_init_kb(void) {
    kd87a_indicator_brightness = KD87A_INDICATOR_BRIGHTNESS;
    kd87a_debounce_configure(KD87A_DEBOUNCE_ALGORITHM_DEFAULT, DEBOUNCE);
    kd87a_config_dirty = false;
    eeconfig_update_kb(kd87a_config_eeprom_value());
    eeconfig_init_user();
}

static inline void kd87a_load_config(void) {
    const uint32_t value = eeconfig_read_kb();
    uint8_t        algorithm;
    uint8_t        debounce_ms;
    bool           rewrite = false;

    if ((value & KD87A_EECONFIG_VERSION_MASK) == KD87A_EECONFIG_VERSION) {
        kd87a_indicator_brightness = (uint8_t)value;
        algorithm                     = (uint8_t)(value >> 8U);
        debounce_ms                   = (uint8_t)(value >> 16U);

        if (algorithm >= KD87A_DEBOUNCE_ALGORITHM_COUNT) {
            algorithm = KD87A_DEBOUNCE_ALGORITHM_DEFAULT;
            rewrite   = true;
        }
        if (debounce_ms > KD87A_DEBOUNCE_TIME_MAX) {
            debounce_ms = KD87A_DEBOUNCE_TIME_MAX;
            rewrite     = true;
        }
    } else if ((value & KD87A_EECONFIG_LEGACY_INDICATOR_MASK) == KD87A_EECONFIG_LEGACY_INDICATOR_VERSION) {
        kd87a_indicator_brightness = (uint8_t)value;
        algorithm                     = KD87A_DEBOUNCE_ALGORITHM_DEFAULT;
        debounce_ms                   = DEBOUNCE;
        rewrite                       = true;
    } else {
        kd87a_indicator_brightness = KD87A_INDICATOR_BRIGHTNESS;
        algorithm                     = KD87A_DEBOUNCE_ALGORITHM_DEFAULT;
        debounce_ms                   = DEBOUNCE;
        rewrite                       = true;
    }

    kd87a_debounce_configure(algorithm, debounce_ms);
    if (rewrite) {
        eeconfig_update_kb(kd87a_config_eeprom_value());
    }
    kd87a_config_dirty = false;
}

static inline void kd87a_save_config(void) {
    if (!kd87a_config_dirty) {
        return;
    }

    eeconfig_update_kb(kd87a_config_eeprom_value());
    kd87a_config_dirty = false;
}

static inline void kd87a_apply_indicators(void) {
    const uint8_t level = hsv_to_rgb((hsv_t){.v = kd87a_indicator_brightness}).r;
    uint8_t       levels[KD87A_BOARD_INDICATOR_COUNT];

    for (uint8_t i = 0; i < ARRAY_SIZE(kd87a_indicator_state); ++i) {
        levels[i] = kd87a_indicator_state[i] ? level : 0U;
    }

    witmod_m252_scan_rgb_set_indicators(levels);
}

static inline void kd87a_set_indicator_brightness(uint8_t brightness) {
    if (kd87a_indicator_brightness == brightness) {
        return;
    }

    kd87a_indicator_brightness = brightness;
    kd87a_config_dirty         = true;
    kd87a_apply_indicators();
}

static inline bool kd87a_set_debounce_algorithm(uint8_t algorithm) {
    if (algorithm >= KD87A_DEBOUNCE_ALGORITHM_COUNT) {
        return false;
    }

    if (kd87a_debounce_get_algorithm() != algorithm) {
        kd87a_debounce_configure(algorithm, kd87a_debounce_get_time());
        kd87a_config_dirty = true;
    }
    return true;
}

static inline void kd87a_set_debounce_time(uint8_t debounce_ms) {
    if (debounce_ms > KD87A_DEBOUNCE_TIME_MAX) {
        debounce_ms = KD87A_DEBOUNCE_TIME_MAX;
    }

    if (kd87a_debounce_get_time() == debounce_ms) {
        return;
    }

    kd87a_debounce_configure(kd87a_debounce_get_algorithm(), debounce_ms);
    kd87a_config_dirty = true;
}

static inline void kd87a_update_win_lock_indicator(void) {
    if (kd87a_indicator_state[KD87A_BOARD_INDICATOR_WIN_LOCK] == keymap_config.no_gui) {
        return;
    }

    kd87a_indicator_state[KD87A_BOARD_INDICATOR_WIN_LOCK] = keymap_config.no_gui;
    kd87a_apply_indicators();
}

void keyboard_post_init_kb(void) {
    kd87a_load_config();
    kd87a_update_win_lock_indicator();

    keyboard_post_init_user();
}

void notify_usb_device_state_change_kb(struct usb_device_state usb_device_state) {
    witmod_m252_scan_rgb_set_usb_configured(usb_device_state.configure_state == USB_DEVICE_STATE_CONFIGURED);
    notify_usb_device_state_change_user(usb_device_state);
}

void housekeeping_task_kb(void) {
    kd87a_update_win_lock_indicator();
}

bool led_update_kb(led_t led_state) {
    kd87a_indicator_state[KD87A_BOARD_INDICATOR_CAPS_LOCK]   = led_state.caps_lock;
    kd87a_indicator_state[KD87A_BOARD_INDICATOR_SCROLL_LOCK] = led_state.scroll_lock;
    kd87a_apply_indicators();
    return led_update_user(led_state);
}

bool process_record_kb(uint16_t keycode, keyrecord_t *record) {
    return process_record_user(keycode, record);
}

#if defined(VIA_ENABLE)

enum {
    KD87A_VIA_VALUE_INDICATOR_BRIGHTNESS = 1U,
    KD87A_VIA_VALUE_DEBOUNCE_ALGORITHM,
    KD87A_VIA_VALUE_DEBOUNCE_TIME,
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
                    case KD87A_VIA_VALUE_INDICATOR_BRIGHTNESS:
                        data[3] = kd87a_indicator_brightness;
                        return;
                    case KD87A_VIA_VALUE_DEBOUNCE_ALGORITHM:
                        data[3] = kd87a_debounce_get_algorithm();
                        return;
                    case KD87A_VIA_VALUE_DEBOUNCE_TIME:
                        data[3] = kd87a_debounce_get_time();
                        return;
                }
            }
            break;
        case id_custom_set_value:
            if (length >= 4U) {
                switch (data[2]) {
                    case KD87A_VIA_VALUE_INDICATOR_BRIGHTNESS:
                        kd87a_set_indicator_brightness(data[3]);
                        return;
                    case KD87A_VIA_VALUE_DEBOUNCE_ALGORITHM:
                        if (kd87a_set_debounce_algorithm(data[3])) {
                            return;
                        }
                        break;
                    case KD87A_VIA_VALUE_DEBOUNCE_TIME:
                        kd87a_set_debounce_time(data[3]);
                        return;
                }
            }
            break;
        case id_custom_save:
            kd87a_save_config();
            return;
    }

    data[0] = id_unhandled;
}

#endif
