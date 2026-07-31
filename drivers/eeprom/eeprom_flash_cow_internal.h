// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    EEPROM_FLASH_COW_BACKING_ERROR,
    EEPROM_FLASH_COW_BACKING_READY,
    EEPROM_FLASH_COW_BACKING_BUSY,
} eeprom_flash_cow_backing_status_t;

bool eeprom_flash_cow_backing_init(void);
bool eeprom_flash_cow_backing_read(uint32_t offset, void *buffer, size_t length);
bool eeprom_flash_cow_backing_program(uint32_t offset, const void *buffer, size_t length);
bool eeprom_flash_cow_backing_page_is_erased(uint8_t physical_page);

eeprom_flash_cow_backing_status_t eeprom_flash_cow_backing_start_erase(uint8_t physical_page);
eeprom_flash_cow_backing_status_t eeprom_flash_cow_backing_query_erase(void);
bool                              eeprom_flash_cow_backing_wait_erase(void);

__attribute__((noreturn)) void eeprom_flash_cow_backing_fatal(const char *reason);
