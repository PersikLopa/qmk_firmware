// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

/*
 * Copy-on-write Flash EEPROM frontend.
 *
 * The selected backing driver supplies EEPROM_FLASH_COW_BACKING_SIZE,
 * EEPROM_FLASH_COW_BACKING_PAGE_SIZE, and
 * EEPROM_FLASH_COW_BACKING_WRITE_SIZE. The board configuration supplies
 * EEPROM_FLASH_COW_LOGICAL_PAGE_COUNT and EEPROM_FLASH_COW_FLUSH_MS.
 */

#include "eeprom_flash_cow_drivers.h"

#if !defined(EEPROM_FLASH_COW_BACKING_SIZE) || !defined(EEPROM_FLASH_COW_BACKING_PAGE_SIZE) || !defined(EEPROM_FLASH_COW_BACKING_WRITE_SIZE) || !defined(EEPROM_FLASH_COW_LOGICAL_PAGE_COUNT) || !defined(EEPROM_FLASH_COW_FLUSH_MS)
#    error "Flash CoW EEPROM geometry is not configured"
#endif

#define EEPROM_FLASH_COW_PAGE_HEADER_SIZE 16U

#ifndef EEPROM_SIZE
#    define EEPROM_SIZE (EEPROM_FLASH_COW_LOGICAL_PAGE_COUNT * (EEPROM_FLASH_COW_BACKING_PAGE_SIZE - EEPROM_FLASH_COW_PAGE_HEADER_SIZE))
#endif
