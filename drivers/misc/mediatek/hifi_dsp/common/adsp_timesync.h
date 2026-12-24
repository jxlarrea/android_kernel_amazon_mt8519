/* SPDX-License-Identifier: GPL-2.0 */

/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef _ADSP_TIMESYNC_H_
#define _ADSP_TIMESYNC_H_

#if IS_ENABLED(CONFIG_ARM64)
#define IOMEM(a)       ((void __force __iomem *)((a)))
#endif

#define adsp_reg_sync_writel(v, a) \
	do { \
		__raw_writel((v), IOMEM(a)); \
		dsb(sy); \
	} while (0)

#define TIMESYNC_TAG           "[ADSP_TS]"

#define TIMESYNC_MAX_VER       (0xFF)

#define TIMESYNC_FLAG_SYNC     (1 << 0)
#define TIMESYNC_FLAG_ASYNC    (1 << 1)
#define TIMESYNC_FLAG_FREEZE   (1 << 2)
#define TIMESYNC_FLAG_UNFREEZE (1 << 3)

/* sched_clock wrap time is 4398 seconds for arm arch timer
 * applying a period less than it for tinysys timesync
 */
#define TIMESYNC_WRAP_TIME     (3600 * MSEC_PER_SEC)

void adsp_timesync_suspend(u8 fz);
void adsp_timesync_resume(void);
int adsp_timesync_init(void);
void adsp_timesync_stop(void);

#endif // _ADSP_TIMESYNC_H_

