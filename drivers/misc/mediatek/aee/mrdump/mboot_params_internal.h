/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (C) 2015 MediaTek Inc.
 */

#ifndef __MBOOT_PARAMS_INTERNAL_H__
#define __MBOOT_PARAMS_INTERNAL_H__
#define MBOOT_PARAMS_EXP_TYPE_MAGIC 0xaeedead0
#define MBOOT_PARAMS_EXP_TYPE_DEC(exp_type) \
	((exp_type ^ MBOOT_PARAMS_EXP_TYPE_MAGIC) < 16 ? \
	 exp_type ^ MBOOT_PARAMS_EXP_TYPE_MAGIC : exp_type)

#define MBOOT_PARAMS_MEM_ADDR	0x44400000
#define MBOOT_PARAMS_MEM_SIZE	0x10000
#define MBOOT_PARAMS_MINIDUMP_ADDR	0x444f0000
#define	MBOOT_PARAMS_MINIDUMP_SIZE	0x10000

extern u32 scp_dump_pc(void);
extern u32 scp_dump_lr(void);
#endif
