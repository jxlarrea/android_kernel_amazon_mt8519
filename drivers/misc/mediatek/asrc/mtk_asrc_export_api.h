/* SPDX-License-Identifier: GPL-2.0 */
/*
 * mtk_asrc_export_api.h  -- export asrc apis for other drivers.
 *
 * Copyright (c) 2021 MediaTek Inc.
 *
 */


#ifndef MTK_ASRC_EXPORT_H_
#define MTK_ASRC_EXPORT_H_

#include "mtk_asrc_common.h"

int mtk_asrc_cali_open(enum afe_mem_asrc_id id);
int mtk_asrc_cali_release(enum afe_mem_asrc_id id);
int mtk_asrc_cali_start(enum afe_mem_asrc_id id,
	enum afe_mem_asrc_tracking_mode tracking_mode,
	enum afe_mem_asrc_tracking_source tracking_src,
	u32 cali_cycle,
	u32 input_freq,
	u32 output_freq);
u64 mtk_asrc_cali_get_result(enum afe_mem_asrc_id id);
int mtk_asrc_cali_stop(enum afe_mem_asrc_id id);
#endif
