/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Mediatek memasrc
 *
 * Copyright (c) 2021 MediaTek Inc.
 *
 */


#ifndef MT8519_ASRC_CLK_H
#define MT8519_ASRC_CLK_H

enum audio_system_clock_type_8519 {
	MT8519_CLK_FASM_L,
	MT8519_CLK_APLL1,
	MT8519_CLK_APLL2,
	MT8519_CLK_NUM
};

int asrc_init_clock(struct device *dev);
int asrc_turn_on_asrc_clock(void);
void asrc_turn_off_asrc_clock(void);
unsigned long asrc_get_clock_rate(enum audio_system_clock_type_8519 clk_type);
#endif
