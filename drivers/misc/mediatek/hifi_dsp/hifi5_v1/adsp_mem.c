// SPDX-License-Identifier: GPL-2.0

/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include "adsp_helper.h"
#include "mtk_hifixdsp_common.h"

struct adsp_reserve_mblock {
	enum ADSP_RESERVE_MEM_ID num;
	unsigned long start_phys;
	unsigned long start_virt;
	unsigned long size;
};

static struct adsp_reserve_mblock adsp_reserve_mblock[] = {
	{
		.num = ADSP_A_AUDIO_MEM_ID,
		.start_phys = 0x0,
		.start_virt = 0x0,
		.size = SIZE_SHARED_DRAM_FOR_AUDIO,
	},
	{
		.num = ADSP_LOGGER_BUF_MEM_ID,
		.start_phys = 0x0,
		.start_virt = 0x0,
		.size = SIZE_SHARED_DRAM_FOR_LOGGER,
	},
	{
		.num = ADSP_MET_MEM_ID,
		.start_phys = 0x0,
		.start_virt = 0x0,
		.size = SIZE_SHARED_DRAM_FOR_MET,
	},
};

void init_adsp_sysram_reserve_mblock(phys_addr_t pbase,
				void __iomem *vbase)
{
	enum ADSP_RESERVE_MEM_ID id;
	unsigned long phys_base;
	unsigned long virt_base;
	unsigned long accumlate_memory_size = 0;

	/* assign to each memroy block */
	phys_base = (unsigned long)pbase;
	virt_base = (unsigned long)vbase;
	for (id = 0; id < ADSP_NUMS_SYSRAM_ID; id++) {
		adsp_reserve_mblock[id].start_phys = phys_base +
					accumlate_memory_size;
		adsp_reserve_mblock[id].start_virt = virt_base +
					accumlate_memory_size;
		accumlate_memory_size += adsp_reserve_mblock[id].size;
	}

	WARN_ON(accumlate_memory_size > TOTAL_SIZE_SHARED_DRAM_FROM_TAIL);
#ifdef ADSP_DEBUG
	for (id = 0; id < ADSP_NUMS_SYSRAM_ID; id++) {
		pr_debug("[ADSP][id:%d] phys:0x%lx, virt:0x%lx, size:0x%lx\n",
			id, adsp_get_reserve_sysram_phys(id),
			adsp_get_reserve_sysram_virt(id),
			adsp_get_reserve_sysram_size(id));
	}
#endif
}

unsigned long adsp_get_reserve_sysram_phys(enum ADSP_RESERVE_MEM_ID id)
{
	if (id >= ADSP_NUMS_SYSRAM_ID) {
		pr_info("[ADSP] no reserve memory for %d", id);
		return 0;
	} else
		return adsp_reserve_mblock[id].start_phys;
}
EXPORT_SYMBOL_GPL(adsp_get_reserve_sysram_phys);

unsigned long adsp_get_reserve_sysram_virt(enum ADSP_RESERVE_MEM_ID id)
{
	if (id >= ADSP_NUMS_SYSRAM_ID) {
		pr_info("[ADSP] no reserve memory for %d", id);
		return 0;
	} else
		return adsp_reserve_mblock[id].start_virt;
}
EXPORT_SYMBOL_GPL(adsp_get_reserve_sysram_virt);

unsigned long adsp_get_reserve_sysram_size(enum ADSP_RESERVE_MEM_ID id)
{
	if (id >= ADSP_NUMS_SYSRAM_ID) {
		pr_info("[ADSP] no reserve memory for %d", id);
		return 0;
	} else
		return adsp_reserve_mblock[id].size;
}
EXPORT_SYMBOL_GPL(adsp_get_reserve_sysram_size);

unsigned long adsp_get_shared_dtcm_virt_for_logger(void)
{
	struct adsp_chip_info *adsp;

	adsp = get_adsp_chip_data();
	if (!adsp)
		return 0;
	else
		return (unsigned long)adsp->shared_dtcm;
}

unsigned long adsp_get_shared_dtcm_virt_for_ipc(void)
{
	void __iomem *vbase;
	u32 total_shared_size;
	u32 ipc_offset_from_tail;
	struct adsp_chip_info *adsp;

	adsp = get_adsp_chip_data();
	if (!adsp)
		return 0;

	total_shared_size = TOTAL_SIZE_SHARED_DTCM_FROM_TAIL;
	ipc_offset_from_tail = SIZE_SHARED_DTCM_FOR_IPC + ADSP_TINY_DEBUG_SIZE;
	vbase = adsp->shared_dtcm + total_shared_size - ipc_offset_from_tail;

	return (unsigned long)vbase;
}

unsigned long adsp_get_shared_timesync_virt(void)
{
	void __iomem *vbase;
	u32 total_shared_size;
	struct adsp_chip_info *adsp;

	adsp = get_adsp_chip_data();
	if (!adsp)
		return 0;

	total_shared_size = TOTAL_SIZE_SHARED_DTCM_FROM_TAIL;
	vbase = adsp->shared_dtcm + total_shared_size - ADSP_TINY_DEBUG_SIZE - 0x20;

	return (unsigned long)vbase;
}

void __iomem *adsp_get_shared_sysram_phys2virt(phys_addr_t addr)
{
	phys_addr_t shared_base;
	void __iomem *vbase;
	struct adsp_chip_info *adsp;
	u32 offset;
	u32 shared_size;

	adsp = get_adsp_chip_data();
	if (!adsp)
		return NULL;

	shared_size = TOTAL_SIZE_SHARED_DRAM_FROM_TAIL;
	shared_base = adsp->pa_dram + adsp->dramsize - shared_size;

	if ((addr > (adsp->pa_dram + adsp->dramsize))
			|| (addr < adsp->pa_dram)) {
		pr_info("[ADSP] input Paddr: %pa is out of range!",
			&addr);
		return NULL;
	}

	if (addr < shared_base) {
		pr_info("[ADSP] input Paddr: %pa is not access for cpu!",
			&addr);
		return NULL;
	}

	offset = addr - shared_base;
	vbase = adsp->shared_dram + offset;

	return vbase;
}

phys_addr_t adsp_get_shared_sysram_virt2phys(void __iomem *addr)
{
	unsigned long phys_base;
	unsigned long virt_base;
	unsigned long virt_addr;
	struct adsp_chip_info *adsp;
	u32 offset;
	u32 shared_size;

	adsp = get_adsp_chip_data();
	if (!adsp)
		return 0;

	virt_addr = (unsigned long)addr;
	virt_base = (unsigned long)adsp->shared_dram;
	shared_size = TOTAL_SIZE_SHARED_DRAM_FROM_TAIL;
	if ((virt_addr > (virt_base + shared_size))
			|| (virt_addr < virt_base)) {
		pr_info("[ADSP] input Vaddr: 0x%p is out of range!",
			addr);
		return 0;
	}

	offset = virt_addr - virt_base;
	phys_base = adsp->pa_dram + adsp->dramsize - shared_size;

	return (phys_base + offset);
}
EXPORT_SYMBOL_GPL(adsp_get_shared_sysram_virt2phys);

static int is_cpu_dtcm_phys_addr(phys_addr_t addr)
{
	struct adsp_chip_info *adsp;

	adsp = get_adsp_chip_data();

	if ((addr < (adsp->pa_dtcm + adsp->dtcmsize))
			&& (addr >= adsp->pa_dtcm))
		return 1;

	return 0;
}

static int is_dsp_dtcm_phys_addr(phys_addr_t addr)
{
	struct adsp_chip_info *adsp;

	adsp = get_adsp_chip_data();

	if ((addr < (DTCM_PHYS_BASE_FROM_DSP_VIEW + adsp->dtcmsize))
			&& (addr >= DTCM_PHYS_BASE_FROM_DSP_VIEW))
		return 1;

	return 0;
}

static int is_cpu_sysram_phys_addr(phys_addr_t addr)
{
	struct adsp_chip_info *adsp;

	adsp = get_adsp_chip_data();

	if ((addr < (adsp->pa_dram + adsp->dramsize))
			&& (addr >= adsp->pa_dram))
		return 1;

	return 0;
}

static int is_dsp_sysram_phys_addr(phys_addr_t addr)
{
	struct adsp_chip_info *adsp;

	adsp = get_adsp_chip_data();

#if IS_ENABLED(CONFIG_REMAP_ON_DSP_BUS)
	if ((addr < (adsp->dsp_pa_dram + adsp->dramsize))
			&& (addr >= adsp->dsp_pa_dram))
		return 1;

#else
	if ((addr < (DRAM_PHYS_BASE_FROM_DSP_VIEW + adsp->dramsize))
			&& (addr >= DRAM_PHYS_BASE_FROM_DSP_VIEW))
		return 1;
#endif

	return 0;
}

#if IS_ENABLED(CONFIG_REMAP_ON_DSP_BUS)
static int is_afesram_phys_addr(phys_addr_t addr)
{
	struct adsp_chip_info *adsp;

	adsp = get_adsp_chip_data();

	if ((addr < (adsp->pa_afesram + adsp->afesramsize))
			&& (addr >= adsp->pa_afesram))
		return 1;

	return 0;
}
#endif

phys_addr_t adsp_hal_phys_addr_cpu2dsp(phys_addr_t addr)
{
	phys_addr_t paddr = addr;
	phys_addr_t base;
	struct adsp_chip_info *adsp;
	u32 offset;

	adsp = get_adsp_chip_data();
	if (!adsp)
		return 0;

	/*
	 * Need to check 'paddr' range for different sections.
	 */
	if (is_cpu_dtcm_phys_addr(addr)) {
		base = DTCM_PHYS_BASE_FROM_DSP_VIEW;
		offset = addr - adsp->pa_dtcm;
		paddr = base + offset;
	} else if (is_cpu_sysram_phys_addr(addr)) {
#if IS_ENABLED(CONFIG_REMAP_ON_DSP_BUS)
		base = adsp->pa_dspdram;
		offset = addr - adsp->pa_cpudram;
		paddr = base + offset;
#else
		base = DRAM_PHYS_BASE_FROM_DSP_VIEW;
		offset = addr - adsp->pa_dram;
		paddr = base + offset;
#endif
	} else {
		pr_info("[ADSP] CPU PhyAddr: %pa is out of range!",
			&addr);
		return 0;
	}

	return paddr;
}
EXPORT_SYMBOL_GPL(adsp_hal_phys_addr_cpu2dsp);

phys_addr_t adsp_hal_phys_addr_dsp2cpu(phys_addr_t addr)
{
	phys_addr_t paddr = addr;
	phys_addr_t base;
	struct adsp_chip_info *adsp;
	u32 offset;

	adsp = get_adsp_chip_data();
	if (!adsp)
		return 0;

	/*
	 * Need to check 'paddr' range for different sections.
	 */
	if (is_dsp_dtcm_phys_addr(addr)) {
		base = adsp->pa_dtcm;
		offset = addr - DTCM_PHYS_BASE_FROM_DSP_VIEW;
		paddr = base + offset;
	} else if (is_dsp_sysram_phys_addr(addr)) {
#if IS_ENABLED(CONFIG_REMAP_ON_DSP_BUS)
		base = adsp->pa_cpudram;
		offset = addr - adsp->pa_dspdram;
		paddr = base + offset;
#else
		base = adsp->pa_dram;
		offset = addr - DRAM_PHYS_BASE_FROM_DSP_VIEW;
		paddr = base + offset;
#endif
	} else {
		pr_info("[ADSP] DSP PhyAddr: %pa is out of range!",
			&addr);
		return 0;
	}

	return paddr;
}
EXPORT_SYMBOL_GPL(adsp_hal_phys_addr_dsp2cpu);

/* Only for AFE driver use */
phys_addr_t afe_hal_phys_addr_cpu2dsp(phys_addr_t addr)
{
	phys_addr_t paddr = addr;
#if IS_ENABLED(CONFIG_REMAP_ON_DSP_BUS)
	phys_addr_t base;
	struct adsp_chip_info *adsp;
	u32 offset;

	adsp = get_adsp_chip_data();
	if (!adsp)
		return 0;

	if (is_afesram_phys_addr(addr)) {
		/* do nothing */
	} else if (is_cpu_dtcm_phys_addr(addr)) {
		base = DTCM_PHYS_BASE_FROM_DSP_VIEW;
		offset = addr - adsp->pa_dtcm;
		paddr = base + offset;
	} else if ((addr >= adsp->pa_cpudram) && (is_cpu_sysram_phys_addr(addr) == 0)) {
		base = adsp->pa_dspdram;
		offset = addr - adsp->pa_cpudram;
		paddr = base + offset;
	} else {
		pr_info("[ADSP] CPU PhyAddr: %pa is out of range!", &addr);
		return 0;
	}
#endif
	return paddr;
}
EXPORT_SYMBOL_GPL(afe_hal_phys_addr_cpu2dsp);

/* Only for AFE driver use */
phys_addr_t afe_hal_phys_addr_dsp2cpu(phys_addr_t addr)
{
	phys_addr_t paddr = addr;
#if IS_ENABLED(CONFIG_REMAP_ON_DSP_BUS)
	phys_addr_t base;
	struct adsp_chip_info *adsp;
	u32 offset;

	adsp = get_adsp_chip_data();
	if (!adsp)
		return 0;

	if (is_afesram_phys_addr(addr)) {
		/* do nothing */
	} else if (is_dsp_dtcm_phys_addr(addr)) {
		base = adsp->pa_dtcm;
		offset = addr - DTCM_PHYS_BASE_FROM_DSP_VIEW;
		paddr = base + offset;
	} else if ((addr >= adsp->pa_dspdram) && (is_dsp_sysram_phys_addr(addr) == 0)) {
		base = adsp->pa_cpudram;
		offset = addr - adsp->pa_dspdram;
		paddr = base + offset;
	} else {
		pr_info("[ADSP] DSP PhyAddr: %pa is out of range!", &addr);
		return 0;
	}
#endif
	return paddr;
}
EXPORT_SYMBOL_GPL(afe_hal_phys_addr_dsp2cpu);


