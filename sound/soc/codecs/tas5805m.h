/*
 * Register settings for TAS5805M Audio Amplifier as mono and stereo
 *
 * Copyright (C) 2019 - 2023 Amazon Lab126 Inc - http://www.lab126.com/
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 */

#include <linux/regmap.h>

static const struct reg_sequence tas5805m_init_stereo[] = {
	{ 0x00, 0x00 },
	{ 0x7f, 0x00 },
	{ 0x03, 0x03 },
	{ 0x78, 0x80 },
	{ 0x33, 0x03 },
};

enum tas_fault_status_bit_info
{
	TAS_FAULT_STATUS_OTW_BIT = 0,	// Over Temperature Warning
	TAS_FAULT_STATUS_OTE_BIT = 1,	// Over Temperature Error
	TAS_FAULT_STATUS_OC_BIT = 2,	// Over Current
	TAS_FAULT_STATUS_GF_BIT = 3,	// Global Fault
};

u64 tas5805m_get_irq_state(struct snd_soc_component *component);

int tas5805m_reset_platform(struct snd_soc_component *component, int enable);
