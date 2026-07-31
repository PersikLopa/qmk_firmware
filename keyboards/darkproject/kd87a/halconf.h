// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

/* These literal definitions are also consumed by ChibiOS smart-build. */
#define HAL_USE_PAL TRUE
#define HAL_USE_USB TRUE
#define HAL_USE_PWM FALSE
#define HAL_USE_GPT TRUE
#define HAL_USE_WDG FALSE

#ifndef HAL_USE_EFL
#    define HAL_USE_EFL TRUE
#endif

#include_next <halconf.h>
