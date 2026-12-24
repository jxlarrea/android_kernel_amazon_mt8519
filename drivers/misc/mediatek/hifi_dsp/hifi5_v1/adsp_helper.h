/* SPDX-License-Identifier: GPL-2.0 */

/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __ADSP_HELPER_H__
#define __ADSP_HELPER_H__

#include "adsp_reg.h"
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <linux/miscdevice.h>

#define ADSP_DEBUG
#define DSP_LOG_BUF_MAGIC          (0x67676F6C)

/*
 * Design const definition with specifi platform.
 * SHARED_DTCM
 * HEAD|---logger(3KB)---+---IPC(1KB)---|TAIL
 */
#define SIZE_SHARED_DTCM_FOR_LOGGER   (0x0c00)  /* 3KB */
#define SIZE_SHARED_DTCM_FOR_IPC      (0x0300)
#define ADSP_TINY_DEBUG_SIZE (0x0100)

#define TOTAL_SIZE_SHARED_DTCM_FROM_TAIL  \
		(SIZE_SHARED_DTCM_FOR_LOGGER + SIZE_SHARED_DTCM_FOR_IPC + ADSP_TINY_DEBUG_SIZE)

/* on MTK's original code,
 * 0xC00000 - 12MB: Audio 11MB + Logger 1MB
 * 0x200000 -  2MB: MET
 *
 * On Lab's modified code,
 * 0x300000 -  3MB: Audio 3MB (IPC + DMA + DBG)
 * note that, as we need to limit the DRAM size to 15MB,
 * so there's no MTK's Logger/MET support
 */
#ifdef CONFIG_AMAZON_DSP_FRAMEWORK
#define TOTAL_SIZE_SHARED_DRAM_FROM_TAIL  (0x300000)

#define SIZE_SHARED_DRAM_FOR_AUDIO  0x300000
#define SIZE_SHARED_DRAM_FOR_LOGGER 0
#define SIZE_SHARED_DRAM_FOR_MET    0
#else
#define TOTAL_SIZE_SHARED_DRAM_FROM_TAIL  (0xe00000)

#define SIZE_SHARED_DRAM_FOR_AUDIO  0xb00000
#define SIZE_SHARED_DRAM_FOR_LOGGER 0x100000
#define SIZE_SHARED_DRAM_FOR_MET    0x200000
#endif /* CONFIG_AMAZON_DSP_FRAMEWORK */

#define DTCM_PHYS_BASE_FROM_DSP_VIEW  (0x4e100000) /* HIFI5 DSP view */
#define DRAM_PHYS_BASE_FROM_DSP_VIEW  (0x50000000) /* HIFI5 DSP view */

#define ADSP_SRAM_POOL_CON_ADDR      0x1068f190
    #define ADSP_SRAM_POOL_CON_ADDR_VALUE     0xff0
#define DSP_EMI_MAP_ADDR             0x1068fa00
#define DSP_BUS_REMAP_OFFSET         0x1068f110
#define AUDIO_BUS_CFG_BUS_MISC5_ADDR 0x1068f120
    #define ADSP_SRAM_WAY_3_EN                (1 << 3)

enum ADSP_TCM_MODE {
	TCM_MODE1 = 0x0,
	TCM_MODE2 = 0x1,
	TCM_MODE3 = 0x2,
};

struct hifi4dsp_log_ctrl {
	u32 magic;
	u32 start;
	u32 size;
	u32 offset;
	uint full;
	u32 last_print_to;
};

struct adsp_private_data {
	struct device *dev;
	struct miscdevice mdev;
	/* maybe add other items */
};

/*
 * Global important adsp data structure.
 */
struct adsp_chip_info {
	phys_addr_t pa_dtcm;
	phys_addr_t pa_dram; /* adsp dram physical base cpu view */
	phys_addr_t dsp_pa_dram; /* adsp dram physical base dsp view */
	phys_addr_t pa_cfgreg;
	phys_addr_t pa_mboxreg;
	phys_addr_t pa_securereg;
	phys_addr_t pa_afesram;
	phys_addr_t pa_cpudram;/* dram remap base cpu view */
	phys_addr_t pa_dspdram;/* dram remap base dsp view */
	u32 dtcmsize;
	u32 dramsize;
	u32 afesramsize;
	void __iomem *va_dtcm; /* corresponding to pa_dtcm */
	void __iomem *va_dram; /* corresponding to pa_dram */
	void __iomem *va_cfgreg;
	void __iomem *va_mboxreg;
	void __iomem *va_securereg;
	void __iomem *va_afesram;
	void __iomem *shared_dtcm; /* part of  va_dtcm */
	void __iomem *shared_dram; /* part of  va_dram */
	phys_addr_t adsp_bootup_addr;
	int adsp_bootup_done;
	struct adsp_private_data *data;
};

extern int g_dsp_wdt_irq_id;

/* adsp helper api */
extern int platform_parse_resource(struct platform_device *pdev, void *data);
extern int adsp_shared_base_ioremap(struct platform_device *pdev, struct adsp_chip_info *adsp);
extern void adsp_shared_base_iounmap(struct platform_device *pdev, struct adsp_chip_info *adsp);
extern int adsp_wdt_device_init(struct platform_device *pdev);
extern void adsp_wdt_stop(void);
extern irqreturn_t mtk_dsp_wdt_isr(int irq, void *dev_id);
extern int adsp_wdt_device_remove(struct platform_device *pdev);
extern int register_adsp_wdt_notifier(struct notifier_block *nb);
extern int unregister_adsp_wdt_notifier(struct notifier_block *nb);
extern int adsp_clock_power_on(struct device *dev);
extern int adsp_clock_power_off(struct device *dev);
extern void hifixdsp_boot_sequence(u32 boot_addr);
extern void hifixdsp_shutdown(void);
extern int adsp_add_setting_before_bootup(void);
extern int adsp_remove_setting_after_shutdown(void);
extern int adsp_shutdown_notify_check(void);
extern void init_adsp_sysram_reserve_mblock(phys_addr_t pbase,
				void __iomem *vbase);
extern void *get_adsp_chip_data(void);
extern void __iomem *get_adsp_reg_base(void);
extern void __iomem *get_mbox_reg_base(void);
extern void __iomem *get_secure_reg_base(void);
extern int adsp_create_sys_files(struct miscdevice *dev);
extern void adsp_destroy_sys_files(struct miscdevice *dev);
extern unsigned int is_from_suspend;
extern void adsp_set_wakelock(bool lock);
#endif
