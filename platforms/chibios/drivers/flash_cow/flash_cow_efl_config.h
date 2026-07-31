// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#if !defined(EEPROM_FLASH_COW_EFL_OFFSET) || !defined(EEPROM_FLASH_COW_EFL_SIZE) || !defined(EEPROM_FLASH_COW_EFL_PAGE_SIZE)
#    error "EFL Flash CoW backing geometry is not configured"
#endif

#define EEPROM_FLASH_COW_BACKING_SIZE EEPROM_FLASH_COW_EFL_SIZE
#define EEPROM_FLASH_COW_BACKING_PAGE_SIZE EEPROM_FLASH_COW_EFL_PAGE_SIZE

#ifndef EEPROM_FLASH_COW_BACKING_WRITE_SIZE
#    define EEPROM_FLASH_COW_BACKING_WRITE_SIZE 4U
#endif
