// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#include "platforms/chibios/drivers/witmod_m252_scan_rgb.h"

/* Contract consumed by the resident OEM LDROM bootloader. */
__attribute__((used, section(".ldrom_contract_marker"))) const uint32_t cmk87_sa_aprom_valid_marker = 0x12345678U;

__attribute__((used, section(".ldrom_probe_params"))) const uint32_t cmk87_sa_ldrom_probe_params = 0x00508011U;

/* Force objcopy to emit the complete 64 KiB APROM update image. */
__attribute__((used, section(".aprom_image_end"))) const uint32_t cmk87_sa_aprom_image_end = 0xFFFFFFFFU;

__attribute__((noreturn)) void mcu_reset(void) {
    m251_lld_chip_reset();
}
