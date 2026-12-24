// SPDX-License-Identifier: GPL-2.0

/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/pm_domain.h>
#include <linux/pm_runtime.h>
#include <linux/clk.h>
#include "adsp_clk.h"
#include "adsp_helper.h"

struct adsp_clock_attr {
	const char *name;
	struct clk *clock;
};

static struct adsp_clock_attr adsp_clks[ADSP_CLK_NUM] = {
	[CLK_TOP_DSP_SEL] = {"clk_top_dsp_sel", NULL},
	[CLK_TOP_ADSP_BUS_SEL] = {"clk_top_adsp_bus_sel", NULL},
};

/* clock init */
int platform_parse_clock(struct device *dev)
{
	int ret = 0;
	size_t i;

	for (i = 0; i < ARRAY_SIZE(adsp_clks); i++) {
		adsp_clks[i].clock = devm_clk_get(dev, adsp_clks[i].name);
		if (IS_ERR(adsp_clks[i].clock)) {
			ret = PTR_ERR(adsp_clks[i].clock);
			dev_err(dev, "%s devm_clk_get %s fail %d\n", __func__,
				   adsp_clks[i].name, ret);
		}
	}

	return ret;
}

int adsp_enable_clock(struct device *dev)
{
	int ret = 0;
	int i;

	dev_info(dev, "%s()\n", __func__);

	for (i = 0; i < ADSP_CLK_NUM; i++) {
		ret = clk_prepare_enable(adsp_clks[i].clock);
		if (IS_ERR(&ret)) {
			dev_err(dev, "%s(), clk_prepare_enable %s fail, ret %d\n",
				__func__, adsp_clks[i].name, ret);
			return -EINVAL;
		}
	}

	return 0;
}

void adsp_disable_clock(void)
{
	int i;

	for (i = 0; i < ADSP_CLK_NUM; i++)
		clk_disable_unprepare(adsp_clks[i].clock);
}

int adsp_default_clk_init(struct device *dev, int enable)
{
	int ret = 0;

	dev_info(dev, "%s: %s\n", __func__, enable ? "on" : "off");

	if (enable) {
		ret = adsp_enable_clock(dev);
		if (ret) {
			dev_err(dev, "failed to adsp_enable_clock: %d\n", ret);
			goto TAIL;
		}
	} else {
		adsp_disable_clock();
	}

TAIL:
	return ret;
}

void adsp_pm_register_early(struct device *dev)
{
	pm_runtime_enable(dev);
}

void adsp_pm_unregister_last(struct device *dev)
{
	pm_runtime_disable(dev);
}

int adsp_power_enable(struct device *dev)
{
	return pm_runtime_get_sync(dev);
}

int adsp_power_disable(struct device *dev)
{
	return pm_runtime_put_sync(dev);
}

