// SPDX-License-Identifier: GPL-2.0
/*
 * Mediatek 8519 adsp utility
 *
 * Copyright (c) 2021 MediaTek Inc.
 * Author: Jia Zeng <jia.zeng@mediatek.com>
 *
 */
#include <linux/errno.h>
#include <linux/string.h>
#include <linux/kernel.h>
#include "mt8519-adsp-utils.h"


int mt8519_adsp_get_scene_by_dai_id(int id)
{
	switch (id) {
	case MT8519_ADSP_FE_VA:
	case MT8519_ADSP_FE_HOSTLESS_VA:
	case MT8519_ADSP_BE_TDM_IN:
	case MT8519_ADSP_BE_UL9:
	case MT8519_ADSP_BE_UL2:
		return TASK_SCENE_VA;
	case MT8519_ADSP_FE_PCM_PLAYBACK:
	case MT8519_ADSP_FE_HOSTLESS_PLAYBACK:
	case MT8519_ADSP_BE_DL2:
		return TASK_SCENE_PCM_PLAYBACK;
	default:
		break;
	}

	return -1;
}

int mt8519_adsp_send_ipi_cmd(struct ipi_msg_t *p_msg,
			     uint8_t task_scene,
			     uint8_t target,
			     uint8_t data_type,
			     uint8_t ack_type,
			     uint16_t msg_id,
			     uint32_t param1,
			     uint32_t param2,
			     char *payload)
{
	struct ipi_msg_t ipi_msg;
	struct ipi_msg_t *msg;
	int ret = 0;

	memset((void *)&ipi_msg, 0, sizeof(struct ipi_msg_t));

	if (p_msg)
		msg = p_msg;
	else
		msg = &ipi_msg;

	ret = audio_send_ipi_msg(msg, task_scene, target, data_type,
				 ack_type, msg_id, param1, param2,
				 (char *)payload);
	if (ret != 0)
		pr_info("%s audio_send_ipi_msg (%d-%d-%d-%d) fail %d\n",
			__func__, task_scene, data_type,
			ack_type, msg_id, ret);

	return ret;
}

int mt8519_adsp_dai_id_pack(int dai_id)
{
	int id = -EINVAL;

	switch (dai_id) {
	case MT8519_ADSP_FE_HOSTLESS_VA:
		id = DAI_PACK_ID(MT8519_ADSP_FE_VA,
			DAI_VA_RECORD_TYPE, DAI_HOSTLESS);
		break;
	case MT8519_ADSP_FE_VA:
		id = DAI_PACK_ID(MT8519_ADSP_FE_VA,
			DAI_VA_RECORD_TYPE, DAI_NON_HOSTLESS);
		break;
	case MT8519_ADSP_FE_PCM_PLAYBACK:
	case MT8519_ADSP_FE_HOSTLESS_PLAYBACK:
		id = DAI_PACK_ID(dai_id, DAI_PLAYBACK_TYPE, DAI_NON_HOSTLESS);
		break;
	case MT8519_ADSP_BE_TDM_IN:
	case MT8519_ADSP_BE_UL9:
	case MT8519_ADSP_BE_UL2:
		id = DAI_PACK_ID(dai_id - MT8519_ADSP_BE_START,
			DAI_VA_RECORD_TYPE, DAI_NON_HOSTLESS);
		break;
	case MT8519_ADSP_BE_DL2:
		id = DAI_PACK_ID(dai_id - MT8519_ADSP_BE_START,
			DAI_PLAYBACK_TYPE, DAI_NON_HOSTLESS);
		break;
	default:
		break;
	}
	return id;
}

bool mt8519_adsp_need_ul_dma_copy(int id)
{
	switch (id) {
	case MT8519_ADSP_FE_VA:
		return true;
	default:
		break;
	}

	return false;
}

bool mt8519_adsp_need_dl_dma_copy(int id)
{
	switch (id) {
	case MT8519_ADSP_FE_PCM_PLAYBACK:
		return true;
	default:
		break;
	}

	return false;
}
