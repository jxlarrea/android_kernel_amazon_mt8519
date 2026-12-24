// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2020 MediaTek Inc.

#include <audio_ipi_platform.h>

#include <linux/printk.h>
#include <linux/bug.h>

#include <audio_task.h>



/*
 * =============================================================================
 *                     log
 * =============================================================================
 */

#ifdef pr_fmt
#undef pr_fmt
#endif
#define pr_fmt(fmt) "[IPI][CHIP] %s(), " fmt "\n", __func__


/*
 * =============================================================================
 *                     by chip
 * =============================================================================
 */

uint32_t audio_get_dsp_id(const uint8_t task)
{
	uint32_t dsp_id = AUDIO_OPENDSP_ID_INVALID;

	switch (task) {
	case TASK_SCENE_AUDIO_CONTROLLER:
	case TASK_SCENE_VA:
	case TASK_SCENE_PCM_PLAYBACK:
		dsp_id = AUDIO_OPENDSP_USE_HIFIX_A;
		break;
	default:
		pr_notice("task %d not support!!", task);
		dsp_id = AUDIO_OPENDSP_ID_INVALID;
	}

	return dsp_id;
}
EXPORT_SYMBOL_GPL(audio_get_dsp_id);


