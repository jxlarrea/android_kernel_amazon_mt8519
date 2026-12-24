// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2020 MediaTek Inc.

#include <audio_ipi_platform_common.h>
#include <audio_ipi_platform.h>
#include <linux/printk.h>
#include <linux/bug.h>
#include <audio_task.h>
#if IS_ENABLED(CONFIG_MTK_HIFIXDSP_SUPPORT)
#include <adsp_ipi.h>
#include <adsp_ipi_platform.h>
#endif

/*
 * =============================================================================
 *                     log
 * =============================================================================
 */

#ifdef pr_fmt
#undef pr_fmt
#endif
#define pr_fmt(fmt) "[IPI][COM] %s(), " fmt "\n", __func__


/*
 * =============================================================================
 *                     adsp
 * =============================================================================
 */

uint32_t adsp_cid_to_ipi_dsp_id(const uint32_t core_id) /* enum adsp_core_id */
{
	uint32_t dsp_id = AUDIO_OPENDSP_ID_INVALID;

#if !IS_ENABLED(CONFIG_MTK_HIFIXDSP_SUPPORT)
	pr_notice("adsp not enabled!! core_id %u", core_id);
	return dsp_id;
#else
	dsp_id = core_id + AUDIO_OPENDSP_USE_HIFIX_A;
	if (dsp_id > AUDIO_OPENDSP_USE_HIFIX_A) {
		pr_notice("invalid core_id %u", core_id);
		return AUDIO_OPENDSP_ID_INVALID;
	}

	return dsp_id;
#endif
}

uint32_t ipi_dsp_id_to_adsp_cid(const uint32_t dsp_id)
{
	uint32_t core_id = 0xFFFFFFFF;

#if !IS_ENABLED(CONFIG_MTK_HIFIXDSP_SUPPORT)
	pr_notice("adsp not enabled!! dsp_id %u", dsp_id);
	return core_id;
#else
	if (dsp_id != AUDIO_OPENDSP_USE_HIFIX_A) {
		pr_notice("invalid dsp_id %u", dsp_id);
		return 0xFFFFFFFF;
	}
	core_id = dsp_id - AUDIO_OPENDSP_USE_HIFIX_A;
	if (core_id > ADSP_CORE_TOTAL) {
		pr_notice("invalid cid %u", core_id);
		return 0xFFFFFFFF;
	}

	return core_id;
#endif
}

bool is_audio_use_adsp(const uint32_t dsp_id)
{
#if !IS_ENABLED(CONFIG_MTK_HIFIXDSP_SUPPORT)
	return false;
#else
	if (dsp_id >= NUM_OPENDSP_TYPE)
		return false;

#if IS_ENABLED(CONFIG_MTK_HIFIXDSP_SUPPORT)
	if (ipi_dsp_id_to_adsp_cid(dsp_id) > ADSP_CORE_TOTAL)
		return false;
#endif
	return true;
#endif
}

/*
 * =============================================================================
 *                     scp
 * =============================================================================
 */

uint32_t scp_cid_to_ipi_dsp_id(const uint32_t core_id) /* enum scp_core_id */
{
	uint32_t dsp_id = AUDIO_OPENDSP_ID_INVALID;

	pr_notice("scp not enabled!! core_id %u", core_id);
	return dsp_id;
}

uint32_t ipi_dsp_id_to_scp_cid(const uint32_t dsp_id)
{
	uint32_t core_id = 0xFFFFFFFF;

	pr_notice("scp not enabled!! dsp_id %u", dsp_id);
	return core_id;
}


bool is_audio_use_scp(const uint32_t dsp_id)
{
	return false;
}

/*
 * =============================================================================
 *                     common
 * =============================================================================
 */

bool is_audio_dsp_support(const uint32_t dsp_id)
{
	bool ret = false;

	switch (dsp_id) {
	case AUDIO_OPENDSP_USE_CM4_A:
	case AUDIO_OPENDSP_USE_CM4_B:
		break;
	case AUDIO_OPENDSP_USE_HIFI3_A:
	case AUDIO_OPENDSP_USE_HIFI3_B:
		break;
	case AUDIO_OPENDSP_USE_HIFIX_A:
#if IS_ENABLED(CONFIG_MTK_HIFIXDSP_SUPPORT)
		ret = is_audio_use_adsp(dsp_id);
		break;
#endif
	default:
		pr_info("dsp_id %u not support!!", dsp_id);
	}

	return ret;
}

bool is_audio_dsp_ready(const uint32_t dsp_id)
{
	bool ret = false;

	if (dsp_id >= NUM_OPENDSP_TYPE)
		return false;

	if (is_audio_use_adsp(dsp_id)) {
#if IS_ENABLED(CONFIG_MTK_HIFIXDSP_SUPPORT)
		ret = (is_adsp_ready(ipi_dsp_id_to_adsp_cid(dsp_id)) == 1);
#endif
	} else if (is_audio_use_scp(dsp_id)) {
	} else
		pr_notice("dsp_id %u not support!!", dsp_id);

	return ret;
}

bool is_audio_task_dsp_ready(const uint8_t task)
{
	return is_audio_dsp_ready(audio_get_dsp_id(task));
}
EXPORT_SYMBOL_GPL(is_audio_task_dsp_ready);

uint32_t audio_get_audio_ipi_id_by_dsp(const uint32_t dsp_id)
{
	uint32_t audio_ipi_id = 0xFFFFFFFF;

	if (dsp_id >= NUM_OPENDSP_TYPE)
		return 0xFFFFFFFF;

	if (is_audio_use_adsp(dsp_id)) {
#if IS_ENABLED(CONFIG_MTK_HIFIXDSP_SUPPORT)
		audio_ipi_id = ADSP_IPI_AUDIO;
#endif
	} else if (is_audio_use_scp(dsp_id)) {
	} else
		pr_notice("dsp_id %u not support!!", dsp_id);

	return audio_ipi_id;
}

uint32_t audio_get_audio_ipi_id(const uint8_t task)
{
	return audio_get_audio_ipi_id_by_dsp(audio_get_dsp_id(task));
}

uint8_t get_audio_controller_task(const uint32_t dsp_id)
{
	uint8_t task = TASK_SCENE_INVALID;

	switch (dsp_id) {
#if IS_ENABLED(CONFIG_MTK_HIFIXDSP_SUPPORT)
	case AUDIO_OPENDSP_USE_HIFIX_A:
		task = TASK_SCENE_AUDIO_CONTROLLER;
		break;
#endif
	default:
		break;
	}

	return task;
}

int get_reserve_mem_size(const uint32_t dsp_id,
			 uint32_t *mem_id, uint32_t *size)
{
	int ret = -1;

	if (!mem_id || !size)
		return -EINVAL;
	*mem_id = 0xFFFFFFFF;
	*size = 0;

	if (!is_audio_dsp_support(dsp_id))
		return -1;

	switch (dsp_id) {
	case AUDIO_OPENDSP_USE_CM4_A:
		break;
	case AUDIO_OPENDSP_USE_HIFI3_A:
		break;
	case AUDIO_OPENDSP_USE_HIFI3_B:
		break;
	case AUDIO_OPENDSP_USE_HIFIX_A:
	break;
	default:
		pr_notice("dsp_id %u not support!!", dsp_id);
	}

	return ret;
}

void *get_reserve_mem_virt(const uint32_t dsp_id, const uint32_t mem_id)
{
	void *addr_mem_virt = NULL;

	if (!is_audio_dsp_support(dsp_id))
		return NULL;

	switch (dsp_id) {
	case AUDIO_OPENDSP_USE_CM4_A:
		break;
	case AUDIO_OPENDSP_USE_HIFI3_A:
	case AUDIO_OPENDSP_USE_HIFI3_B:
		break;
	case AUDIO_OPENDSP_USE_HIFIX_A:
	break;
	default:
		pr_notice("dsp_id %u not support!!", dsp_id);
	}

	return addr_mem_virt;
}

phys_addr_t get_reserve_mem_phys(const uint32_t dsp_id, const uint32_t mem_id)
{
	phys_addr_t addr_mem_phys = 0;

	if (!is_audio_dsp_support(dsp_id))
		return 0;

	switch (dsp_id) {
	case AUDIO_OPENDSP_USE_CM4_A:
		break;
	case AUDIO_OPENDSP_USE_HIFI3_A:
	case AUDIO_OPENDSP_USE_HIFI3_B:
		break;
	case AUDIO_OPENDSP_USE_HIFIX_A:
	break;
	default:
		pr_notice("dsp_id %u not support!!", dsp_id);
	}

	return addr_mem_phys;
}

uint8_t get_cache_aligned_order(const uint32_t dsp_id)
{
	uint8_t order = 0;

	switch (dsp_id) {
	case AUDIO_OPENDSP_USE_CM4_A:
	case AUDIO_OPENDSP_USE_CM4_B:
		order = 5;
		break;
	case AUDIO_OPENDSP_USE_HIFI3_A:
	case AUDIO_OPENDSP_USE_HIFI3_B:
		order = 7;
		break;
	case AUDIO_OPENDSP_USE_HIFIX_A:
		break;
	default:
		pr_notice("dsp_id %u not support!!", dsp_id);
	}
	return order;
}

uint8_t get_cache_aligned_mask(const uint32_t dsp_id)
{
	uint8_t order = get_cache_aligned_order(dsp_id);

	return (1 << order) - 1;
}

