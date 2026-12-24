/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef _SCP_IPI_TABLE_H_
#define _SCP_IPI_TABLE_H_

#include "mtk_scp_mbox_layout.h"
#include "mtk_scp_ipi_pin.h"

extern struct mtk_mbox_info scp_mbox_info[SCP_MBOX_TOTAL];

extern struct mtk_mbox_pin_recv scp_mbox_pin_recv[];
extern struct mtk_mbox_pin_send scp_mbox_pin_send[];

extern struct mtk_mbox_device scp_mboxdev;
extern struct mtk_ipi_device scp_ipidev;

#endif
