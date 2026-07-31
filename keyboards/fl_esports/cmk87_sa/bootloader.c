// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#include <string.h>

#include "eeprom_driver.h"
#include "platforms/chibios/drivers/witmod_m252_scan_rgb.h"
#include "usb_descriptor.h"
#include "usb_main.h"

__attribute__((used, section(".firmware_build"))) const char cmk87_sa_firmware_build[28] = __DATE__ "," __TIME__;

__attribute__((used, section(".firmware_product"))) const char cmk87_sa_firmware_product[50] = "M252,01,KB," CMK87_SA_MANUFACTURER_CODE "," CMK87_SA_MODEL_NAME "," CMK87_SA_FIRMWARE_VERSION_STRING;

/* Contract consumed by the resident Witmod LDROM bootloader. */
__attribute__((used, section(".ldrom_contract_marker"))) const uint32_t cmk87_sa_aprom_valid_marker = 0x12345678U;

__attribute__((used, section(".ldrom_probe_params"))) const uint32_t cmk87_sa_ldrom_probe_params = 0x00508011U;

/* Force objcopy to emit the complete 64 KiB APROM update image. */
__attribute__((used, section(".aprom_image_end"))) const uint32_t cmk87_sa_aprom_image_end = 0xFFFFFFFFU;

/*
 * Clearing this word makes APROM invalid for the resident LDROM without
 * disturbing the boot-probe parameters at 0xFFE0.
 */
static bool cmk87_sa_clear_aprom_valid_marker(void) {
    const uint32_t invalid_marker = 0U;

    return flashProgram((BaseFlash *)&EFLD1,
                        (flash_offset_t)(uintptr_t)&cmk87_sa_aprom_valid_marker,
                        sizeof(invalid_marker),
                        (const uint8_t *)&invalid_marker) == FLASH_NO_ERROR;
}

__attribute__((noreturn)) void mcu_reset(void) {
    eeprom_driver_flush();
    m251_lld_chip_reset();
}

static __attribute__((noreturn)) void cmk87_sa_enter_ldrom_update_mode(void) {
    eeprom_driver_flush();
    witmod_m252_scan_rgb_shutdown();
    __disable_irq();
    if (!cmk87_sa_clear_aprom_valid_marker()) {
        m251_lld_chip_reset();
    }
    m251_lld_chip_reset();
}

/* Exact Witmod application Raw HID report descriptor from APROM 0x76CD. */
const uint8_t custom_hid_witmod_report_descriptor[32] = {
    HID_RI_USAGE_PAGE(16, 0xFF1B),
    HID_RI_USAGE(8, 0x91),
    HID_RI_COLLECTION(8, 0x01),
        HID_RI_REPORT_ID(8, 0x01),
        HID_RI_USAGE_MINIMUM(8, 0x00),
        HID_RI_USAGE_MAXIMUM(16, 0x00FF),
        HID_RI_LOGICAL_MINIMUM(8, 0x00),
        HID_RI_LOGICAL_MAXIMUM(16, 0x00FF),
        HID_RI_REPORT_SIZE(8, 0x08),
        HID_RI_REPORT_COUNT(8, 0x3F),
        HID_RI_INPUT(8, HID_IOF_DATA | HID_IOF_VARIABLE | HID_IOF_ABSOLUTE),
        HID_RI_USAGE_MINIMUM(8, 0x00),
        HID_RI_USAGE_MAXIMUM(8, 0xFF),
        HID_RI_OUTPUT(8, HID_IOF_DATA | HID_IOF_VARIABLE | HID_IOF_ABSOLUTE),
    HID_RI_END_COLLECTION(0),
};

enum {
    CMK87_SA_WITMOD_CMD_PASSTHROUGH           = 0x01,
    CMK87_SA_WITMOD_CMD_BOOTLOADER            = 0x0B,
    CMK87_SA_WITMOD_CMD_FIRMWARE_INFO         = 0x0D,
    CMK87_SA_WITMOD_CMD_WRITE_KEYMAP_METADATA = 0x15,
};

typedef struct {
    uint8_t report_id;
    uint8_t command;
    uint8_t parameter;
    uint8_t reserved;
    uint8_t part;
    uint8_t payload_size;
} cmk87_sa_witmod_response_header_t;

typedef struct {
    cmk87_sa_witmod_response_header_t header;
    char                              product[50];
    uint8_t                           padding[8];
} cmk87_sa_firmware_product_response_t;

typedef struct {
    cmk87_sa_witmod_response_header_t header;
    char                              build[28];
    uint8_t                           padding[30];
} cmk87_sa_firmware_build_response_t;

_Static_assert(sizeof(cmk87_sa_firmware_product_response_t) == 64U, "invalid Witmod firmware product response size");
_Static_assert(sizeof(cmk87_sa_firmware_build_response_t) == 64U, "invalid Witmod firmware build response size");

static void cmk87_sa_send_witmod_passthrough_ack(void) {
    uint8_t response[64] = {
        [0] = 0x01,
        [1] = CMK87_SA_WITMOD_CMD_PASSTHROUGH,
        [5] = 0x01,
        [7] = 0x02,
        [8] = 0x01,
    };

    custom_hid_witmod_send(response, sizeof(response));
}

static void cmk87_sa_send_witmod_firmware_info(void) {
    cmk87_sa_firmware_product_response_t product_response = {
        .header = {
            .report_id    = 0x01,
            .command      = CMK87_SA_WITMOD_CMD_FIRMWARE_INFO,
            .payload_size = 0x32,
        },
    };

    cmk87_sa_firmware_build_response_t build_response = {
        .header = {
            .report_id    = 0x01,
            .command      = CMK87_SA_WITMOD_CMD_FIRMWARE_INFO,
            .part         = 0x01,
            .payload_size = 0x32,
        },
    };

    memcpy(product_response.product, cmk87_sa_firmware_product, sizeof(product_response.product));
    memcpy(build_response.build, cmk87_sa_firmware_build, sizeof(build_response.build));

    custom_hid_witmod_send((uint8_t *)&product_response, sizeof(product_response));
    custom_hid_witmod_send((uint8_t *)&build_response, sizeof(build_response));
}

static void cmk87_sa_send_witmod_keymap_metadata_ack(void) {
    uint8_t response[64] = {
        [0] = 0x01,
        [1] = CMK87_SA_WITMOD_CMD_WRITE_KEYMAP_METADATA,
        [5] = 0x20,
    };

    custom_hid_witmod_send(response, sizeof(response));
}

static void cmk87_sa_process_witmod_command(const uint8_t *data, uint8_t length) {
    if (length != 64U || data[0] != 0x01) {
        return;
    }

    switch (data[1]) {
        case CMK87_SA_WITMOD_CMD_PASSTHROUGH:
            cmk87_sa_send_witmod_passthrough_ack();
            return;
        case CMK87_SA_WITMOD_CMD_BOOTLOADER:
            cmk87_sa_enter_ldrom_update_mode();
        case CMK87_SA_WITMOD_CMD_FIRMWARE_INFO:
            cmk87_sa_send_witmod_firmware_info();
            return;
        case CMK87_SA_WITMOD_CMD_WRITE_KEYMAP_METADATA:
            cmk87_sa_send_witmod_keymap_metadata_ack();
            return;
        default:
            return;
    }
}

void custom_hid_witmod_receive(uint8_t *data, uint8_t length) {
    cmk87_sa_process_witmod_command(data, length);
}
