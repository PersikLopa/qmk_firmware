// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef BOARD_H
#define BOARD_H

#define BOARD_CMK87_SA
#define BOARD_NAME "FL.Esports CMK87-SA"

/* QMK's generic ChibiOS pin names use GPIOx; NuMicro CMSIS uses Px. */
#define GPIOA PA
#define GPIOB PB
#define GPIOC PC
#define GPIOD PD
#define GPIOE PE
#define GPIOF PF

#if !defined(_FROM_ASM_)
#ifdef __cplusplus
extern "C" {
#endif
void boardInit(void);
#ifdef __cplusplus
}
#endif
#endif

#endif /* BOARD_H */
