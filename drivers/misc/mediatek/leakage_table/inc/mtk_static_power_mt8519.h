/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#ifndef __MTK_STATIC_POWER_MTK8519_H__
#define __MTK_STATIC_POWER_MTK8519_H__

#include <linux/types.h>

#define PRECISE_NODE

/* mv, "Leakage domain" */
#define V_OF_FUSE_CPU 1120 /* BCPU/LCPU/MCPU */
#define V_OF_FUSE_VSRAM_PROC 1120 /* VSRAM_LCPU */
#define V_OF_FUSE_CORE 800
#define V_OF_FUSE_VSRAM_CORE 850


/* "ATE Test condition" */
#define T_OF_FUSE 30

/* devinfo offset for each bank */
/* "Efuse_address" */
#define DEVINFO_IDX_LL 56

#define DEVINFO_OFF_LL 0
#define DEVINFO_OFF_SRAM_LL 8
#define DEVINFO_OFF_CORE 16
#define DEVINFO_OFF_SRAM_CORE 24

/* default leakage value for each bank */
#define DEF_CPULL_LEAKAGE 0
#define DEF_LEAKAGE 0

enum {
	MTK_LL_LEAKAGE,
	MTK_VSRAM_PROC_LEAKAGE,
	MTK_CORE_LEAKAGE,
	MTK_VSRAM_CORE_LEAKAGE,
	MTK_LEAKAGE_MAX
};

/* used to calculate total leakage that search from raw table */
#define DEFAULT_LL_CORE_INSTANCE 4
#define DEFAULT_INSTANCE 1

struct spower_leakage_info {
	const char *name;
	unsigned int devinfo_idx;
	unsigned int devinfo_offset;
	unsigned int value;
	unsigned int v_of_fuse;
	int t_of_fuse;
};

struct spower_leakage_info spower_lkg_info[MTK_LEAKAGE_MAX] = {
	[MTK_LL_LEAKAGE] = {
		.name = __stringify(MTK_LL_LEAKAGE),
		.devinfo_idx = DEVINFO_IDX_LL,
		.devinfo_offset = DEVINFO_OFF_LL,
		.value = DEF_CPULL_LEAKAGE,
		.v_of_fuse = V_OF_FUSE_CPU,
		.t_of_fuse = T_OF_FUSE,
	},
	[MTK_VSRAM_PROC_LEAKAGE] = {
		.name = __stringify(MTK_VSRAM_PROC_LEAKAGE),
		.devinfo_idx = DEVINFO_IDX_LL,
		.devinfo_offset = DEVINFO_OFF_SRAM_LL,
		.value = DEF_LEAKAGE,
		.v_of_fuse = V_OF_FUSE_VSRAM_PROC,
		.t_of_fuse = T_OF_FUSE,
	},
	[MTK_CORE_LEAKAGE] = {
		.name = __stringify(MTK_CORE_LEAKAGE),
		.devinfo_idx = DEVINFO_IDX_LL,
		.devinfo_offset = DEVINFO_OFF_CORE,
		.value = DEF_LEAKAGE,
		.v_of_fuse = V_OF_FUSE_CORE,
		.t_of_fuse = T_OF_FUSE,
	},
	[MTK_VSRAM_CORE_LEAKAGE] = {
		.name = __stringify(MTK_VSRAM_CORE_LEAKAGE),
		.devinfo_idx = DEVINFO_IDX_LL,
		.devinfo_offset = DEVINFO_OFF_SRAM_CORE,
		.value = DEF_LEAKAGE,
		.v_of_fuse = V_OF_FUSE_VSRAM_CORE,
		.t_of_fuse = T_OF_FUSE,
	},
};

extern u32 get_devinfo_with_index(u32 index);

#endif
