// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "hal.h"
#include "eeprom_flash_cow.h"
#include "eeprom_flash_cow_internal.h"

/*
 * The linker places this erased image section at the board-reserved program
 * Flash range. It prevents objcopy from filling the range with zeroes in a
 * complete image.
 */
__attribute__((used, section(".eeprom_reserve"))) const uint8_t eeprom_flash_cow_efl_reserve[EEPROM_FLASH_COW_BACKING_SIZE] = {
    [0 ... EEPROM_FLASH_COW_BACKING_SIZE - 1U] = 0xFF,
};

static BaseFlash *eeprom_flash_cow_efl_flash;

static inline flash_sector_t eeprom_flash_cow_efl_first_sector(void) {
    return EEPROM_FLASH_COW_EFL_OFFSET / EEPROM_FLASH_COW_BACKING_PAGE_SIZE;
}

static inline flash_offset_t eeprom_flash_cow_efl_offset(uint32_t offset) {
    return EEPROM_FLASH_COW_EFL_OFFSET + offset;
}

static bool eeprom_flash_cow_efl_range_is_valid(uint32_t offset, size_t length) {
    return offset <= EEPROM_FLASH_COW_BACKING_SIZE && length <= EEPROM_FLASH_COW_BACKING_SIZE - offset;
}

bool eeprom_flash_cow_backing_init(void) {
    eeprom_flash_cow_efl_flash = (BaseFlash *)&EFLD1;

    if (eflStart(&EFLD1, NULL) != HAL_RET_SUCCESS) {
        return false;
    }

    const flash_descriptor_t *descriptor          = flashGetDescriptor(eeprom_flash_cow_efl_flash);
    const flash_sector_t      first_sector        = eeprom_flash_cow_efl_first_sector();
    const flash_sector_t      physical_page_count = EEPROM_FLASH_COW_BACKING_SIZE / EEPROM_FLASH_COW_BACKING_PAGE_SIZE;

    return (descriptor->attributes & FLASH_ATTR_ERASED_IS_ONE) != 0U && descriptor->sectors_size == EEPROM_FLASH_COW_BACKING_PAGE_SIZE && descriptor->size >= EEPROM_FLASH_COW_EFL_OFFSET + EEPROM_FLASH_COW_BACKING_SIZE && descriptor->sectors_count >= first_sector + physical_page_count && flashGetSectorOffset(eeprom_flash_cow_efl_flash, first_sector) == EEPROM_FLASH_COW_EFL_OFFSET;
}

bool eeprom_flash_cow_backing_read(uint32_t offset, void *buffer, size_t length) {
    if (!eeprom_flash_cow_efl_range_is_valid(offset, length)) {
        return false;
    }

    memcpy(buffer, flashGetOffsetAddress(eeprom_flash_cow_efl_flash, eeprom_flash_cow_efl_offset(offset)), length);
    return true;
}

bool eeprom_flash_cow_backing_program(uint32_t offset, const void *buffer, size_t length) {
    if (!eeprom_flash_cow_efl_range_is_valid(offset, length)) {
        return false;
    }

    return flashProgram(eeprom_flash_cow_efl_flash, eeprom_flash_cow_efl_offset(offset), length, buffer) == FLASH_NO_ERROR;
}

bool eeprom_flash_cow_backing_page_is_erased(uint8_t physical_page) {
    return flashVerifyErase(eeprom_flash_cow_efl_flash, eeprom_flash_cow_efl_first_sector() + physical_page) == FLASH_NO_ERROR;
}

eeprom_flash_cow_backing_status_t eeprom_flash_cow_backing_start_erase(uint8_t physical_page) {
    const flash_error_t error = flashStartEraseSector(eeprom_flash_cow_efl_flash, eeprom_flash_cow_efl_first_sector() + physical_page);

    if (error == FLASH_BUSY_ERASING) {
        return EEPROM_FLASH_COW_BACKING_BUSY;
    }
    return error == FLASH_NO_ERROR ? EEPROM_FLASH_COW_BACKING_READY : EEPROM_FLASH_COW_BACKING_ERROR;
}

eeprom_flash_cow_backing_status_t eeprom_flash_cow_backing_query_erase(void) {
    uint32_t            msec;
    const flash_error_t error = flashQueryErase(eeprom_flash_cow_efl_flash, &msec);

    if (error == FLASH_BUSY_ERASING) {
        return EEPROM_FLASH_COW_BACKING_BUSY;
    }
    return error == FLASH_NO_ERROR ? EEPROM_FLASH_COW_BACKING_READY : EEPROM_FLASH_COW_BACKING_ERROR;
}

bool eeprom_flash_cow_backing_wait_erase(void) {
    return flashWaitErase(eeprom_flash_cow_efl_flash) == FLASH_NO_ERROR;
}

void eeprom_flash_cow_backing_fatal(const char *reason) {
    chSysHalt(reason);
    while (true) {
    }
}
