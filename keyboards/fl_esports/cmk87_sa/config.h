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

/* Full-speed keyboard interrupt polling interval. */
#define USB_POLLING_INTERVAL_MS 1

/* M252 exposes a 96-bit UID, serialized as 24 hexadecimal USB string characters. */
#define SERIAL_NUMBER_LENGTH 24U

/* NKRO is available and enabled by default. */
#define NKRO_DEFAULT_ON true

/* Matrix debounce interval in milliseconds. */
#define DEBOUNCE 5

/* Keyboard-specific controls. */
#define CMK87_SA_INDICATOR_BRIGHTNESS 0xFFU
#define CMK87_SA_SWITCH_POLL_MS 10U
#define CMK87_SA_SWITCH_DEBOUNCE_SAMPLES 4U

/* This board uses its multiplexed RGB Matrix driver, never RGB Lighting. */
#if defined(RGBLIGHT_ENABLE)
#    error "CMK87-SA does not support the RGB Lighting driver"
#endif
