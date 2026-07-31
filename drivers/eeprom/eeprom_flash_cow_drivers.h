// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#if defined(FLASH_COW_EMBEDDED_FLASH)
#    include "flash_cow/flash_cow_efl_config.h"
#elif !defined(FLASH_COW_CUSTOM)
#    error "No Flash CoW backing driver selected"
#endif
