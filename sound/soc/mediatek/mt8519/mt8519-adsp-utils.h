/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Mediatek 8519 adsp utility
 *
 * Copyright (c) 2021 MediaTek Inc.
 * Author: Jia Zeng <jia.zeng@mediatek.com>
 *
 */

#ifndef _MT8519_ADSP_UTILS_H_
#define _MT8519_ADSP_UTILS_H_

#include "audio_task_manager.h"
#include "audio_shared_info.h"

enum {
	MT8519_ADSP_FE_HOSTLESS_VA = 0,
	MT8519_ADSP_FE_VA,
	MT8519_ADSP_FE_PCM_PLAYBACK,
	MT8519_ADSP_FE_HOSTLESS_PLAYBACK,
	MT8519_ADSP_FE_CNT,
	MT8519_ADSP_BE_START = MT8519_ADSP_FE_CNT,
	MT8519_ADSP_BE_TDM_IN = MT8519_ADSP_BE_START,
	MT8519_ADSP_BE_UL9,
	MT8519_ADSP_BE_UL2,
	MT8519_ADSP_BE_DL2,
	MT8519_ADSP_BE_END,
	MT8519_ADSP_BE_CNT = MT8519_ADSP_BE_END - MT8519_ADSP_BE_START,
};

int mt8519_adsp_get_scene_by_dai_id(int id);

int mt8519_adsp_send_ipi_cmd(struct ipi_msg_t *p_msg,
			     uint8_t task_scene,
			     uint8_t target,
			     uint8_t data_type,
			     uint8_t ack_type,
			     uint16_t msg_id,
			     uint32_t param1,
			     uint32_t param2,
			     char *payload);

int mt8519_adsp_dai_id_pack(int dai_id);

bool mt8519_adsp_need_ul_dma_copy(int id);

bool mt8519_adsp_need_dl_dma_copy(int id);
#endif
