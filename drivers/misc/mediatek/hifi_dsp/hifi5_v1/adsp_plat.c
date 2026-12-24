// SPDX-License-Identifier: GPL-2.0

/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/delay.h>
#include <linux/device.h>       /* needed by device_* */
#include <linux/platform_device.h>
#include <linux/uaccess.h>      /* needed by copy_to_user */
#include <linux/mutex.h>
#include <linux/timer.h>
#include <linux/notifier.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/of_fdt.h>
#include "adsp_helper.h"
#include "adsp_reg.h"
#include "mtk_hifixdsp_common.h"
#include "adsp_clk.h"
#include "adsp_ipi.h"

/*
 * HIFIxDSP registers and bits
 */
#define REG_P_DEBUG_BUS0        (DSP_PDEBUGBUS0)
	#define PDEBUG_ENABLE        0

int platform_parse_resource(struct platform_device *pdev, void *data)
{
	int ret = 0;
	struct resource *res;
	struct resource resource;
	struct device_node *mem_region;
	struct device *dev = &pdev->dev;
	struct adsp_chip_info *adsp = data;

	res = &resource;

	/* Parse dram reserved */
	mem_region = of_parse_phandle(dev->of_node, "memory-region", 0);
	if (!mem_region) {
		dev_info(dev, "no 'memory-region' phandle\n");
		return -ENODEV;
	}
	ret = of_address_to_resource(mem_region, 0, res);
	if (ret) {
		dev_info(dev, "of_address_to_resource failed\n");
		return ret;
	}
	adsp->pa_dram = (phys_addr_t)res->start;
	adsp->dramsize = (u32)resource_size(res);
	if (((u32)adsp->pa_dram) & 0x1000) {
		dev_info(dev, "adsp memory(0x%x) is not 4K-aligned\n",
			(u32)adsp->pa_dram);
		return -EINVAL;
	}
	if (adsp->dramsize < TOTAL_SIZE_SHARED_DRAM_FROM_TAIL) {
		dev_info(dev, "adsp memroy(0x%x) is not enough for share\n",
			(u32)adsp->dramsize);
		return -EINVAL;
	}
	pr_info("[ADSP] dram pbase=%pa, dramsize=0x%x\n",
			&adsp->pa_dram, adsp->dramsize);

	/* Parse CFG base */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res) {
		dev_info(dev, "no ADSP-CFG register resource\n");
		return -ENXIO;
	}
	adsp->pa_cfgreg = (phys_addr_t)res->start;
	/* remap for DSP register accessing */
	adsp->va_cfgreg = devm_ioremap_resource(dev, res);
	if (IS_ERR(adsp->va_cfgreg))
		return PTR_ERR(adsp->va_cfgreg);
	pr_info("[ADSP] cfgreg-pbase=%pa\n", &adsp->pa_cfgreg);

	/* Parse SRAM */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 1);
	if (!res) {
		dev_info(dev, "no SRAM resource\n");
		return -ENXIO;
	}
	adsp->pa_dtcm = (phys_addr_t)res->start;
	adsp->dtcmsize = (u32)resource_size(res);
	if (adsp->dtcmsize < TOTAL_SIZE_SHARED_DTCM_FROM_TAIL) {
		dev_info(dev, "adsp DTCM(0x%x) is not enough for share\n",
			(u32)adsp->dtcmsize);
		return -EINVAL;
	}
	pr_info("[ADSP] dtcm pbase=%pa,0x%x\n", &adsp->pa_dtcm, adsp->dtcmsize);

	/* Parse MBOX base */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 2);
	if (!res) {
		dev_info(dev, "no MBOX resource\n");
		return -ENXIO;
	}
	adsp->pa_mboxreg = (phys_addr_t)res->start;
	adsp->va_mboxreg = devm_ioremap_resource(dev, res);
	if (IS_ERR(adsp->va_mboxreg))
		return PTR_ERR(adsp->va_mboxreg);
	pr_info("[ADSP] mboxreg pbase=%pa,0x%p\n",
			&adsp->pa_mboxreg, adsp->va_mboxreg);

	/* Parse SECURE base */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 3);
	if (!res) {
		dev_info(dev, "no SECURE resource\n");
		return -ENXIO;
	}
	adsp->pa_securereg = (phys_addr_t)res->start;
	adsp->va_securereg = devm_ioremap_resource(dev, res);
	if (IS_ERR(adsp->va_securereg))
		return PTR_ERR(adsp->va_securereg);
	pr_info("[ADSP] securereg pbase=%pa,0x%p\n",
			&adsp->pa_securereg, adsp->va_securereg);

#if IS_ENABLED(CONFIG_REMAP_ON_DSP_BUS)
	/* Parse AFE SRAM */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 4);
	if (!res) {
		dev_info(dev, "no AFESRAM resource\n");
		return -ENXIO;
	}
	adsp->pa_afesram = (phys_addr_t)res->start;
	adsp->afesramsize = (u32)resource_size(res);
	pr_info("[ADSP] afe sram pbase=%pa,0x%x\n", &adsp->pa_afesram, adsp->afesramsize);

	/* Parse cpu dram base */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 5);
	if (!res) {
		dev_info(dev, "no cpu dram base resource\n");
		return -ENXIO;
	}
	adsp->pa_cpudram = (phys_addr_t)res->start;
	pr_info("[ADSP] cpu dram remap pbase=%pa\n", &adsp->pa_cpudram);

	/* Parse dsp dram base */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 6);
	if (!res) {
		dev_info(dev, "no dsp dram base resource\n");
		return -ENXIO;
	}
	adsp->pa_dspdram = (phys_addr_t)res->start;
	pr_info("[ADSP] dsp dram remap pbase=%pa\n", &adsp->pa_dspdram);
#endif
	return ret;
}

int adsp_shared_base_ioremap(struct platform_device *pdev, struct adsp_chip_info *adsp)
{
	int ret = 0;
	phys_addr_t phy_base;
	u32 shared_size;
	struct device *dev = &pdev->dev;

	/* remap shared-dtcm base */
	shared_size = TOTAL_SIZE_SHARED_DTCM_FROM_TAIL;
	phy_base = adsp->pa_dtcm + adsp->dtcmsize - shared_size;
	adsp->shared_dtcm = devm_ioremap_nocache(dev, phy_base, shared_size);
	if (!adsp->shared_dtcm) {
		dev_info(dev, "ioremap failed at line %d\n", __LINE__);
		ret = -ENOMEM;
		goto tail;
	}
	pr_info("[ADSP] shared-dtcm vbase=0x%p, size=0x%x\n",
		adsp->shared_dtcm, shared_size);

	/* remap shared-dram base to be non-cachable */
	shared_size = TOTAL_SIZE_SHARED_DRAM_FROM_TAIL;
	phy_base = adsp->pa_dram + adsp->dramsize - shared_size;
	adsp->shared_dram = devm_ioremap_nocache(dev, phy_base, shared_size);
	if (!adsp->shared_dram) {
		dev_info(dev, "ioremap failed at line %d\n", __LINE__);
		ret = -ENOMEM;
		goto tail;
	}
	pr_info("[ADSP] shared-dram vbase=0x%p, size=0x%x\n",
		adsp->shared_dram, shared_size);

	/* split shared-dram mblock for details used */
	init_adsp_sysram_reserve_mblock(phy_base, adsp->shared_dram);
tail:
	return ret;
}

void adsp_shared_base_iounmap(struct platform_device *pdev, struct adsp_chip_info *adsp)
{
	struct device *dev = &pdev->dev;

	devm_iounmap(dev, adsp->shared_dram);
	devm_iounmap(dev, adsp->shared_dtcm);
}

int adsp_clock_power_on(struct device *dev)
{
	int ret = 0;

	/* Enable ADSP always on */
	ret = device_init_wakeup(dev, true);
	if (ret) {
		pr_info("[ADSP] device_init_wakeup fail..\n");
		goto TAIL;
	}
	/* Open ADSP power */
	ret = adsp_power_enable(dev);
	if (ret) {
		pr_info("[ADSP] adsp_power_enable fail..\n");
		goto TAIL;
	}

	/* Open ADSP clock */
	ret = adsp_default_clk_init(dev, 1);
	if (ret) {
		pr_info("[ADSP] adsp_default_clk_init fail..\n");
		goto TAIL;
	}

TAIL:
	return ret;
}

int adsp_clock_power_off(struct device *dev)
{
	int ret = 0;

	/* Disable ADSP always on */
	ret = device_init_wakeup(dev, false);
	if (ret)
		goto TAIL;

	/* Close ADSP clock */
	ret = adsp_default_clk_init(dev, 0);
	if (ret)
		goto TAIL;

	/* Close ADSP power-domains */
	ret = adsp_power_disable(dev);

TAIL:
	return ret;
}

void hifixdsp_boot_sequence(u32 boot_addr)
{
	u32 val;

	/* set RUNSTALL (bit31) to 1) */
	val = readl(ADSP_HIFI_IO_CONFIG);
	val |= (1 << RUNSTALL);
	writel(val, ADSP_HIFI_IO_CONFIG);

	/* set ADSP_ALTVECSEL bit[1:0] to 1 */
	val = readl(ADSP_ALTVECSEL);
	val |= 0x3;
	writel(val, ADSP_ALTVECSEL);

	/* ADSP bootup base */
	writel(boot_addr, ADSP_HIFI5_ALTVEC_C0);
	val = readl(ADSP_HIFI5_ALTVEC_C0);
	pr_info("[ADSP] HIFIxDSP boot from base : 0x%08X\n", val);

	/* (set SW_RSTN_C0 (bit4) & SW_DBG_RSTN_C0 (bit0) to 1) */
	val = readl(ADSP_CFGREG_SW_RSTN);
	val |= (1 << SW_RSTN_C0) | (1 << SW_DBG_RSTN_C0);
	writel(val, ADSP_CFGREG_SW_RSTN);

	udelay(1);

	/* (set SW_RSTN_C0 (bit4) & SW_DBG_RSTN_C0 (bit0) to 0) */
	val = readl(ADSP_CFGREG_SW_RSTN);
	val &= 0xffffffee;
	writel(val, ADSP_CFGREG_SW_RSTN);

	/* set RUNSTALL (bit31) to 0) */
	val = readl(ADSP_HIFI_IO_CONFIG);
	val &= 0x7fffffff;
	writel(val, ADSP_HIFI_IO_CONFIG);
}

int adsp_add_setting_before_bootup(void)
{
	int ret = 0;
	u32 val;

	/* set up DSP JTAG */
	writel(0x272, ADSP_HIFI5_PRID);
	val = readl(ADSP_HIFI_IO_CONFIG);
	val |= (1 << TRACEMEMREADY);
	writel(val, ADSP_HIFI_IO_CONFIG);

	/* add mailbox init */
	ipi_mailbox_init();

	return ret;
}

void hifixdsp_shutdown(void)
{
	u32 val;

	/* set RUNSTALL (bit31) to 1) */
	val = readl(ADSP_HIFI_IO_CONFIG);
	val |= (1 << RUNSTALL);
	writel(val, ADSP_HIFI_IO_CONFIG);

	/* (set SW_RSTN_C0 (bit4) & SW_DBG_RSTN_C0 (bit0) to 1) */
	val = readl(ADSP_CFGREG_SW_RSTN);
	val |= (1 << SW_RSTN_C0) | (1 << SW_DBG_RSTN_C0);
	writel(val, ADSP_CFGREG_SW_RSTN);
}

int adsp_remove_setting_after_shutdown(void)
{
	int ret = 0;

	writel(0x0, ADSP_IRQ_MASK);
	writel(readl(ADSP_DVFSRC_REQ) & 0xffffff00, ADSP_DVFSRC_REQ);  // [7:0] = 0
	writel(readl(ADSP_DDREN_REQ_0) & 0xffffffe0, ADSP_DDREN_REQ_0); // [4:0] = 0

	/* add mailbox uninit */
	ipi_mailbox_uninit();

	return ret;
}

int adsp_shutdown_notify_check(void)
{
	int ret = 0;

	return ret;
}

void __iomem *get_adsp_reg_base(void)
{
	struct adsp_chip_info *adsp;

	adsp = get_adsp_chip_data();
	if (!adsp)
		return NULL;

	/*
	 * adsp->va_cfgreg : DSP-CFG virtual base,
	 * which must be ioremapped before first-use.
	 */
	return adsp->va_cfgreg;
}

void __iomem *get_mbox_reg_base(void)
{
	struct adsp_chip_info *adsp;

	adsp = get_adsp_chip_data();
	if (!adsp) {
		pr_info("ADSP_IPI: ASSERT FAILED %s, %d\n", __FILE__, __LINE__);
		WARN_ON(1);
	}

	/*
	 * adsp->va_mboxreg : DSP-MBOX virtual base,
	 * which must be ioremapped before first-use.
	 */
	return adsp->va_mboxreg;
}

void __iomem *get_secure_reg_base(void)
{
	struct adsp_chip_info *adsp;

	adsp = get_adsp_chip_data();
	if (!adsp)
		return NULL;

	/*
	 * adsp->va_securereg : DSP-SECURE virtual base,
	 * which must be ioremapped before first-use.
	 */
	return adsp->va_securereg;
}
