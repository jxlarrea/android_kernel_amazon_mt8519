/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef _SCP_IPI_PIN_H_
#define _SCP_IPI_PIN_H_

#include <linux/soc/mediatek/mtk_tinysys_ipi.h>

/* scp Core ID definition */
enum scp_core_id {
	SCP_A_ID	= 0,
	SCP_CORE_TOTAL	= 1,
};

/* this is only for ipi to distinguish core0 and core1 */
enum {
	SCP_CORE0_ID = 0,
	SCP_CORE1_ID = 1,
};

enum {
/* core0 */
	/* the following will use mbox4 */
	IPI_IN_SCP_READY_0		= 0,
	IPI_OUT_TEST_0			= 1,
	IPI_IN_TINYSYS_IPC		= 2,
	IPI_OUT_TINYSYS_IPC			= 3,
/* legacy */
	IPI_IN_SCP_ERROR_INFO_0		= 4,
	IPI_OUT_SCP_MPOOL_0		= 5,
	IPI_IN_SCP_MPOOL_0		= 6,
	IPI_OUT_LOGGER_ENABLE_1		= 7,
	IPI_OUT_LOGGER_WAKEUP_1		= 8,
	IPI_OUT_LOGGER_INIT_1		= 9,
	IPI_OUT_SCP_LOG_FILTER_1	= 10,
	IPI_IN_SCP_ERROR_INFO_1		= 11,
	IPI_IN_LOGGER_WAKEUP_1		= 12,
	IPI_IN_LOGGER_INIT_1		= 13,
	IPI_OUT_SCPCTL_1		= 14,
	IPI_OUT_SCP_MPOOL_1		= 15,
	SCP_IPI_COUNT
};

extern struct mtk_mbox_device scp_mboxdev;
extern struct mtk_ipi_device scp_ipidev;

extern char *core_ids[SCP_CORE_TOTAL];
extern unsigned int is_scp_ready(enum scp_core_id scp_id);

#endif
