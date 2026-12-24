/*******************************************************************************
 * DSP HAL device driver board-specific functions
 *
 * Copyright 2020 Amazon.com, Inc. and its affiliates. All Rights Reserved.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; version 2
 * of the License.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/gpl-2.0.html>.
 *
 *******************************************************************************/

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of_device.h>
#include <linux/printk.h>
#include <linux/pm_qos.h>

#include "mach/mtk_hifixdsp_common.h"

#include "amzn_dsp_fw_load.h"

#define MT8512_DSP_FW_LOAD_DEVICE "mt8512_dsp_fw_load"

int max_pll;
struct pm_qos_request pm_mt8512_dsp_fw_load;

static int g_dsp_fw_load_status = DSP_FW_LOAD_UNLOADED;

amzn_dsp_fw_load_t amzn_dsp_fw_load_status(void)
{
	return g_dsp_fw_load_status;
}

EXPORT_SYMBOL(amzn_dsp_fw_load_status);

static int mt8512_adsp_low_power_init(void)
{

	if (max_pll == 400000000)
		pm_qos_update_request(&pm_mt8512_dsp_fw_load, 1); /* VCORE_OPP_1 */
	else if (max_pll == 600000000)
		pm_qos_update_request(&pm_mt8512_dsp_fw_load, 0); /* VCORE_OPP_0 */

	return 0;
}

static int mt8512_adsp_low_power_uninit(void)
{
	pm_qos_update_request(&pm_mt8512_dsp_fw_load, PM_QOS_VCORE_OPP_DEFAULT_VALUE);

	return 0;
}

static void load_hifi4dsp_callback(void *arg)
{
	if (!hifixdsp_run_status()) {
		pr_err("DSP FW load error!\n");
		g_dsp_fw_load_status = DSP_FW_LOAD_ERROR;
		return;
	}

	mt8512_adsp_low_power_init();
	g_dsp_fw_load_status = DSP_FW_LOAD_COMPLETE;

	pr_info("DSP FW Load Complete\n");
}

static ssize_t mt8512_dsp_fw_reload(struct device *dev, struct device_attribute *attr, char *buf)
{
	int err;

	err = hifixdsp_stop_run();
	if (err) {
		pr_err("%s: Stop DSP FW fail: %d\n", __func__, err);
		return err;
	}

	g_dsp_fw_load_status = DSP_FW_LOAD_UNLOADED;

	err = async_load_hifixdsp_bin_and_run(load_hifi4dsp_callback, NULL);
	if (err != 0) {
		pr_err("%s: Load DSP FW fail: %d\n", __func__, err);
		g_dsp_fw_load_status = DSP_FW_LOAD_ERROR;
		return err;
	}

	g_dsp_fw_load_status = DSP_FW_LOAD_IN_PROCESS;

	return 0;
}

static DEVICE_ATTR(reload, S_IRUSR, mt8512_dsp_fw_reload, NULL);

static struct clk *clk_dma;

static int configure_clks(struct platform_device *pdev)
{
	int ret = 0;

	clk_dma = devm_clk_get(&pdev->dev, "dma");
	if (IS_ERR(clk_dma)) {
		dev_err(&pdev->dev, "cannot get infra AP dma clock\n");
	} else {
	/* Leave DMA clks enabled so CCF won't turn it off ever */
		ret = clk_prepare_enable(clk_dma);
		if (ret) {
			dev_err(&pdev->dev, "DMA clock enable failed!\n");
			return ret;
		}
	}

	return ret;
}

static int mt8512_dsp_fw_load_probe(struct platform_device *pdev)
{
	int32_t err;
	struct device_node *dt = pdev->dev.of_node;

	pm_qos_add_request(&pm_mt8512_dsp_fw_load,
	                   PM_QOS_VCORE_OPP, PM_QOS_VCORE_OPP_DEFAULT_VALUE);


	if (of_find_property(dt, "clocks", NULL)) {
		err = configure_clks(pdev);
		if (err)
			return err;
	}

	/* Start async FW load */
	err = async_load_hifixdsp_bin_and_run(load_hifi4dsp_callback, NULL);
	if (err != 0) {
		pr_err("%s: Load DSP FW fail: %d\n", __func__, err);
		g_dsp_fw_load_status = DSP_FW_LOAD_ERROR;
		return err;
	}

	err = device_create_file(&pdev->dev, &dev_attr_reload);
	if (err != 0) {
		pr_err("%s: Failed to create sysfs entry: %d\n", __func__, err);
		return err;
	}

	g_dsp_fw_load_status = DSP_FW_LOAD_IN_PROCESS;

	return 0;
}

static void mt8512_dsp_fw_load_shutdown(struct platform_device *pdev)
{
	int32_t err;

	g_dsp_fw_load_status = DSP_FW_LOAD_UNLOADED;

	device_remove_file(&pdev->dev, &dev_attr_reload);

	err = hifixdsp_stop_run();
	if (err) {
		pr_err("Stop DSP fail: %d\n", err);
		return;
	}

	if (clk_dma)
		clk_disable_unprepare(clk_dma);

	mt8512_adsp_low_power_uninit();

	pm_qos_remove_request(&pm_mt8512_dsp_fw_load);
}

static const struct of_device_id mt8512_dsp_fw_load_of_ids[] = {
	{ .compatible = "amazon,dsp_fw_load", },
	{}
};

static struct platform_driver mt8512_dsp_fw_load_driver = {
	.probe = mt8512_dsp_fw_load_probe,
	.shutdown = mt8512_dsp_fw_load_shutdown,
	.driver = {
		.name = MT8512_DSP_FW_LOAD_DEVICE,
		.owner = THIS_MODULE,
#ifdef CONFIG_OF
		.of_match_table = mt8512_dsp_fw_load_of_ids,
#endif
	},
};

static int mt8512_dsp_fw_load_mod_init(void)
{
	int32_t ret;

	ret = platform_driver_register(&mt8512_dsp_fw_load_driver);
	if (ret) {
		pr_err("Unable to register driver (%d)\n", ret);
		return ret;
	}

	return 0;
}

static void mt8512_dsp_fw_load_mod_exit(void)
{
	platform_driver_unregister(&mt8512_dsp_fw_load_driver);
}

module_init(mt8512_dsp_fw_load_mod_init);
module_exit(mt8512_dsp_fw_load_mod_exit);

MODULE_DESCRIPTION("Amazon MT8512 DSP FW Load driver");
MODULE_LICENSE("GPL");
