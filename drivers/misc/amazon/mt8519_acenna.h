/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __MT8519_ACENNA_H__
#define __MT8519_ACENNA_H__

#include <linux/mfd/syscon.h>
#include <linux/regmap.h>

enum {
	MT8519_CLK_TOP_NNA_SEL,
	MT8519_CLK_APMIXED_NNAPLL,
	MT8519_CLK_TOP_NNAPLL,
	MT8519_CLK_TOP_NNAPLL_D2,
	MT8519_CLK_TOP_NNAPLL_D4,
	MT8519_CLK_TOP_NNAPLL_D8,
	MT8519_CLK_26M,
	CLK_NUM
};

static const char* nna_clks[CLK_NUM] = {
	[MT8519_CLK_TOP_NNA_SEL] = "nna_sel",
	[MT8519_CLK_APMIXED_NNAPLL] = "apmixed_nnapll",
	[MT8519_CLK_TOP_NNAPLL] = "nnapll",
	[MT8519_CLK_TOP_NNAPLL_D2] = "nnapll_d2",
	[MT8519_CLK_TOP_NNAPLL_D4] = "nnapll_d4",
	[MT8519_CLK_TOP_NNAPLL_D8] = "nnapll_d8",
	[MT8519_CLK_26M] = "clk26m",
};

int acenna_clk_init(struct device* dev, struct clk** clocks)
{
	size_t i;
	for (i = 0; i < ARRAY_SIZE(nna_clks); i++)
	{
		clocks[i] = devm_clk_get(dev, nna_clks[i]);
		if (IS_ERR(clocks[i]))
		{
			dev_err(dev, "%s devm_clk_get %s fail\n", __func__, nna_clks[i]);
			return PTR_ERR(clocks[i]);
		}
		pr_info("%s devm_clk_get %s success\n", __func__, nna_clks[i]);
	}
	return 0;
}

int acenna_clk_set_rate(struct clk** clocks, u64* clk_freq)
{
	int retval = 0;

	if (clocks == NULL || clk_freq == NULL) {
		return -EINVAL;
	}
	if (*clk_freq > 450000000) { // > 450MHz Use 800MHz clk
		retval = clk_set_parent(clocks[MT8519_CLK_TOP_NNA_SEL],
					clocks[MT8519_CLK_TOP_NNAPLL]);
	} else if (*clk_freq > 300000000) { // > 300MHz Use 400MHz clk
		retval = clk_set_parent(clocks[MT8519_CLK_TOP_NNA_SEL],
					clocks[MT8519_CLK_TOP_NNAPLL_D2]);
	} else if (*clk_freq > 150000000) { // > 150MHz Use 200MHz clk
		retval = clk_set_parent(clocks[MT8519_CLK_TOP_NNA_SEL],
					clocks[MT8519_CLK_TOP_NNAPLL_D4]);
	} else if (*clk_freq > 52000000) { // > 26MHz Use 100MHz clk
		retval = clk_set_parent(clocks[MT8519_CLK_TOP_NNA_SEL],
					clocks[MT8519_CLK_TOP_NNAPLL_D8]);
	} else { // Use 26MHz clk
		retval = clk_set_parent(clocks[MT8519_CLK_TOP_NNA_SEL], clocks[MT8519_CLK_26M]);
	}

	*clk_freq = clk_get_rate(clocks[MT8519_CLK_TOP_NNA_SEL]);
	pr_info("%s rate=%ldHz\n", __func__, (long)*clk_freq);
	return retval;
}

int acenna_clk_get_rate(struct clk** clocks, u64* clk_freq)
{
	if (clocks == NULL || clk_freq == NULL)
		return -EINVAL;

	*clk_freq = clk_get_rate(clocks[MT8519_CLK_TOP_NNA_SEL]);
	pr_info("%s rate=%ldHz\n", __func__, (long)*clk_freq);
	return 0;
}

int acenna_clk_prepare_enable(struct clk** clocks)
{
	pr_info("%s++\n", __func__);
	return clk_prepare_enable(clocks[MT8519_CLK_TOP_NNA_SEL]);
}

void acenna_clk_disable_unprepare(struct clk** clocks)
{
	pr_info("%s--\n", __func__);
	clk_disable_unprepare(clocks[MT8519_CLK_TOP_NNA_SEL]);
}

int acenna_plat_misc_init(void)
{
	struct regmap *nna_top_regmap;
	int retval;

	nna_top_regmap = syscon_regmap_lookup_by_compatible("mediatek,mt8519-nna");
	if (IS_ERR(nna_top_regmap))
		return -ENODEV;

	/* enable high performance */
	retval = regmap_write(nna_top_regmap, 0x710, 0);
	if (retval < 0) {
		pr_info("%s: regmap write failed %d\n", __func__, retval);
		return -1;
	}
	pr_info("%s: mt8519 enable high performance.\n", __func__);

	return 0;
}

int nna_irq_wrapper_cleanup(void)
{
	return 0;
}

int nna_irq_wrapper_init(void)
{
	return 0;
}

int nna_irq_wrapper_request(unsigned int irq, irq_handler_t handler, unsigned long flags, const char* name, void* dev_id, unsigned int nna_num)
{
	(void)nna_num;

	return request_irq(irq, handler, flags, name, dev_id);
}

void clear_imem(void * __iomem reg_base)
{
	uint32_t val = 0;

	// Enter download mode
	val = ioread32(reg_base + 0x18);
	val |= 0x1;
	pr_info("Writing config reg = %#X\n", val);
	iowrite32(val, reg_base + 0x18);

	// clear imem
	iowrite32(0, reg_base + 0x44);
	iowrite32(0, reg_base + 0x44);

	// Exit download mode
	val &= ~0x1;
	iowrite32(val, reg_base + 0x18);
	iowrite32(0, reg_base + 0x44);
}

#endif /* __MT8519_ACENNA_H__ */
