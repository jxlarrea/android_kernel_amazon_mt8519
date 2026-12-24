/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef _SCP_MBOX_LAYOUT_H_
#define _SCP_MBOX_LAYOUT_H_

#define SCP_MBOX_TOTAL 5

/* core0 */
/* definition of slot size for send PINs */
#define PIN_OUT_SIZE_TEST_0		1 /* the following will use mbox 4 */
#define PIN_OUT_SIZE_TINYSYS_IPC		1 /* the following will use mbox 4 */
#define PIN_OUT_SIZE_LOGGER_ENABLE_1	1 /* the following will use mbox 4 */
#define PIN_OUT_SIZE_LOGGER_WAKEUP_1	1 /* the following will use mbox 4 */
#define PIN_OUT_SIZE_LOGGER_INIT_1	1 /* the following will use mbox 4 */
#define PIN_OUT_SIZE_SCP_LOG_FILTER_1	1 /* the following will use mbox 4 */
#define PIN_OUT_SIZE_SCP_MPOOL		1 /* the following will use mbox 4 */
/* ============================================================ */

/* core1 */
/* definition of slot size for send PINs */
#define PIN_IN_SIZE_TINYSYS_IPC		1 /* the following will use mbox 4 */
#define PIN_IN_SIZE_SCP_READY_0		1 /* the following will use mbox 4 */
#define PIN_IN_SIZE_SCP_ERROR_INFO_0	1 /* the following will use mbox 4 */
#define PIN_IN_SIZE_LOGGER_WAKEUP_1	1 /* the following will use mbox 4 */
#define PIN_IN_SIZE_LOGGER_INIT_1	1 /* the following will use mbox 4 */
#define PIN_IN_SIZE_SCP_MPOOL		1 /* the following will use mbox 4 */
/* ============================================================ */

#endif
