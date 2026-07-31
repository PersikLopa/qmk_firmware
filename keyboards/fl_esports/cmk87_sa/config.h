// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

/* Keep every unselected shared matrix/RGB column actively high. */
#define MATRIX_UNSELECT_DRIVE_HIGH

/* M252 GPIO reads need an explicit delay because QMK has no NUMICRO default. */
#define GPIO_INPUT_PIN_DELAY (M251_HCLK / 1000000L / 4L)

/* Multiplexed scan/RGB driver configuration. */
#define WITMOD_M252_SCAN_RGB_INDICATOR_COUNT 4U

/* The populated matrix uses PC0..PC4 and PD3; keep the unpopulated PC5 free. */
#define WITMOD_M252_SCAN_RGB_PRECHARGE_PC_PINS 0, 1, 2, 3, 4

/* VIA uses sixteen dynamic layers and sixty-four macro slots. */
#define DYNAMIC_KEYMAP_MACRO_COUNT 64U
#define DEFAULT_LAYER_STATE_IS_VALUE_NOT_BITMASK

/* Full-speed keyboard interrupt polling interval. */
#define USB_POLLING_INTERVAL_MS 1

/* M252 exposes a 96-bit UID, serialized as 24 hexadecimal USB string characters. */
#define SERIAL_NUMBER_LENGTH 24U

/* M252 logical endpoints natively pair one OUT and one IN hardware slot. */
#define USB_ENDPOINTS_ARE_REORDERABLE

/* name, API suffix, endpoint size, report descriptor size */
#define CUSTOM_HID_INTERFACES(X) X(WITMOD, witmod, 64U, 32U)

/* NKRO is available and enabled by default. */
#define NKRO_DEFAULT_ON true

/* Default: defer key-down transitions until stable; report key-up immediately. */
#define DEBOUNCE 5

/* Keyboard-specific controls. */
#define CMK87_SA_INDICATOR_BRIGHTNESS 0xFFU
#define CMK87_SA_SWITCH_POLL_MS 10U
#define CMK87_SA_SWITCH_DEBOUNCE_SAMPLES 4U

/* Keyboard-specific VIA values. */
#define VIA_FIRMWARE_VERSION 0x00000001U

/* Firmware identity reported through the Witmod-compatible interface. */
#define CMK87_SA_MANUFACTURER_CODE "FL"
#define CMK87_SA_MODEL_NAME "K217RGB"
#define CMK87_SA_FIRMWARE_VERSION "v0.0.0.1"

#if defined(VIA_ENABLE)
#    define CMK87_SA_FIRMWARE_VERSION_STRING "QMK/VIA " CMK87_SA_FIRMWARE_VERSION
#else
#    define CMK87_SA_FIRMWARE_VERSION_STRING "QMK " CMK87_SA_FIRMWARE_VERSION
#endif

/*
 * Flash CoW EEPROM storage occupies 48 APROM pages before the final APROM page
 * containing the Witmod LDROM contract. Each 512-byte page has a 16-byte commit
 * header, so twenty-four logical pages provide 11904 bytes without a full
 * EEPROM mirror in SRAM.
 */
#define EEPROM_FLASH_COW_EFL_OFFSET 0x9E00U
#define EEPROM_FLASH_COW_EFL_SIZE 0x6000U
#define EEPROM_FLASH_COW_EFL_PAGE_SIZE 0x200U
#define EEPROM_FLASH_COW_LOGICAL_PAGE_COUNT 24U

/* Coalesce repeated RGB/VIA changes before starting an APROM page write. */
#define EEPROM_FLASH_COW_FLUSH_MS 500U

/* This board uses its multiplexed RGB Matrix driver, never RGB Lighting. */
#if defined(RGBLIGHT_ENABLE)
#    error "CMK87-SA does not support the RGB Lighting driver"
#endif
