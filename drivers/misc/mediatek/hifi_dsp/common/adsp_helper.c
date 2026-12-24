// SPDX-License-Identifier: GPL-2.0

/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/miscdevice.h>
#include <linux/platform_device.h>
#include <linux/device.h>
#include <linux/suspend.h>
#include <linux/notifier.h>
#include <linux/reboot.h>
#include <linux/delay.h>
#include <linux/kconfig.h>
#include "mtk_hifixdsp_common.h"
#include "adsp_helper.h"
#include "adsp_clk.h"
#include "adsp_ipi.h"
#include "adsp_timesync.h"

#define IPI_WAKEUP_TIME 500
static struct adsp_chip_info *adsp_info;
static struct notifier_block reboot_notifier_to_adsp;

struct wakeup_source *ipi_wakeup_lock;

void adsp_set_wakelock(bool lock)
{
	/* add adsp ipi wake up souce */
	if (hifixdsp_run_status() == 1) {
		if (lock)
			__pm_wakeup_event(ipi_wakeup_lock, IPI_WAKEUP_TIME);
		else
			__pm_relax(ipi_wakeup_lock);
	}
}

static int notifier_of_adsp(struct notifier_block *this,
				unsigned long mode,
				void *cmd)
{
	hifixdsp_stop_run();

	return NOTIFY_DONE;
}

unsigned int is_from_suspend;

void *get_adsp_chip_data(void)
{
	return (void *)adsp_info;
}

/*  Init the basic DSP DRAM address */
static int adsp_memory_remap_init(void)
{
	int err = 0;
	void __iomem *vaddr_emi_map, *vaddr_sram_con, *vaddr_map_offset, *vaddr_sram_way;
	struct adsp_chip_info *adsp;
	int offset;
	u32 val;

	adsp = get_adsp_chip_data();
	if (!adsp)
		err = -EBUSY;

	vaddr_sram_con = ioremap(ADSP_SRAM_POOL_CON_ADDR, 4);
	vaddr_emi_map = ioremap(DSP_EMI_MAP_ADDR, 4);
	vaddr_map_offset = ioremap(DSP_BUS_REMAP_OFFSET, 4);

	if (!vaddr_sram_con || !vaddr_emi_map) {
		err = -ENOMEM;
		goto TAIL;
	}

	writel(ADSP_SRAM_POOL_CON_ADDR_VALUE, vaddr_sram_con);

	/* Set SRAM way three enable */
	vaddr_sram_way = ioremap(AUDIO_BUS_CFG_BUS_MISC5_ADDR, 4);
	if (!vaddr_sram_way) {
		err = -ENOMEM;
		goto TAIL;
	}

	val = readl(vaddr_sram_way);
	val &= ~ADSP_SRAM_WAY_3_EN;
	writel(val, vaddr_sram_way);

#if IS_ENABLED(CONFIG_REMAP_ON_DSP_BUS)
	if (adsp->pa_dspdram > adsp->pa_cpudram) {
		if (adsp->pa_dspdram - adsp->pa_cpudram <= 0x10000000) {
			writel(1, vaddr_map_offset);
			offset = adsp->pa_cpudram + 0x10000000 - adsp->pa_dspdram;
		} else {
			pr_info("[%s] Error: Not a valid remap", __func__);
			err = -ENOMEM;
			goto TAIL;
		}
	} else {
		writel(0, vaddr_map_offset);
		offset = adsp->pa_cpudram - adsp->pa_dspdram;
	}

	adsp->dsp_pa_dram = adsp->pa_dram - adsp->pa_cpudram + adsp->pa_dspdram;
	pr_info("[%s] DSP DRAM Vector start address: 0x%x", __func__, adsp->dsp_pa_dram);
#else
	offset = adsp->pa_dram - DRAM_PHYS_BASE_FROM_DSP_VIEW;
#endif

	offset >>= 12;
	WARN_ON(offset < 0);
	writel(offset, vaddr_emi_map);

	iounmap(vaddr_sram_con);
	iounmap(vaddr_emi_map);
	iounmap(vaddr_map_offset);
	iounmap(vaddr_sram_way);
TAIL:
	pr_info("%s (ret=%d)", __func__, err);
	return err;
}

static int adsp_device_probe(struct platform_device *pdev)
{
	int ret = 0;
	void *data;
	struct adsp_private_data *pri_data;
	struct device *dev = &pdev->dev;

	data = devm_kzalloc(dev, sizeof(struct adsp_chip_info),
				GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	pri_data = devm_kzalloc(dev, sizeof(struct adsp_private_data),
				GFP_KERNEL);
	if (!pri_data) {
		devm_kfree(dev, data);
		return -ENOMEM;
	}

	adsp_info = data;
	adsp_info->data = pri_data;
	adsp_info->data->dev = dev;

	ret = platform_parse_resource(pdev, data);
	if (ret) {
		dev_info(dev, "platform_parse_resource failed\n");
		goto tail;
	}

	ret = adsp_memory_remap_init();
	if (ret) {
		dev_info(dev, "adsp_memory_remap_init failed\n");
		goto tail;
	}

	ret = platform_parse_clock(dev);
	if (ret) {
		dev_info(dev, "platform_parse_clock failed\n");
		goto tail;
	}

	/* support adsp-power at 'probe' phase */
	adsp_pm_register_early(dev);

	ret = adsp_shared_base_ioremap(pdev, data);
	if (ret) {
		dev_info(dev, "adsp_shared_base_ioremap failed\n");
		goto tail;
	}

	ret = adsp_ipi_device_init(pdev);
	if (ret) {
		dev_info(dev, "adsp_ipi_device_init failed.\n");
		goto tail;
	}

	ret = adsp_wdt_device_init(pdev);
	if (ret) {
		dev_info(dev, "adsp_wdt_device_init failed.\n");
		goto tail;
	}

	/* device attributes for debugging */
	ret = adsp_create_sys_files(&pri_data->mdev);
	if (unlikely(ret != 0))
		dev_info(dev, "[ADSP] create sys-debug files failed\n");

	ipi_wakeup_lock = wakeup_source_register(NULL, "ipi_wakeup_lock");
	if (!ipi_wakeup_lock)
		dev_info(dev, "init ipi wakeup source failed\n");

	reboot_notifier_to_adsp.notifier_call = notifier_of_adsp;
	ret = register_reboot_notifier(&reboot_notifier_to_adsp);
	if (ret != 0)
		pr_notice("cannot register reboot notifier for adsp(ret=%d)\n", ret);

tail:
	if (ret) {
		devm_kfree(dev, pri_data);
		devm_kfree(dev, data);
		adsp_info = NULL;
	}

	return ret;
}

static int adsp_device_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct adsp_chip_info *adsp;

	if (hifixdsp_run_status() == 1) {
		pr_notice("adsp is still running...\n plz stop it in the first!!\n");
		return -EBUSY;
	}

	adsp = get_adsp_chip_data();
	if (!adsp)
		return -ENODEV;

	unregister_reboot_notifier(&reboot_notifier_to_adsp);
	adsp_destroy_sys_files(&adsp_info->data->mdev);
	adsp_wdt_device_remove(pdev);
	adsp_ipi_device_remove(pdev);
	adsp_shared_base_iounmap(pdev, adsp);
	adsp_pm_unregister_last(dev);

	devm_kfree(dev, adsp_info->data->dev);
	devm_kfree(dev, adsp_info->data);
	adsp_info = NULL;

	return 0;
}

static int __maybe_unused adsp_sleep_suspend(struct device *dev)
{
	if (hifixdsp_run_status() == 1) {
		is_from_suspend = 1;

		adsp_timesync_suspend(1);
	}

	return 0;
}

static int __maybe_unused adsp_sleep_resume(struct device *dev)
{
	if (hifixdsp_run_status() == 1) {
		pr_notice("audio_ipi_pm_resume is resume!\n");

		adsp_timesync_resume();
	}

	return 0;
}

static int __maybe_unused adsp_runtime_suspend(struct device *dev)
{
	/* nothing */
	return 0;
}

static int __maybe_unused adsp_runtime_resume(struct device *dev)
{
	/* nothing */
	return 0;
}

static const struct of_device_id adsp_of_ids[] = {
	{ .compatible = "mediatek,mt8169-audio_dsp", },
	{ .compatible = "mediatek,mt8519-audio_dsp", },
	{}
};

static const struct dev_pm_ops adsp_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(adsp_sleep_suspend, adsp_sleep_resume)
	SET_RUNTIME_PM_OPS(adsp_runtime_suspend, adsp_runtime_resume, NULL)
};

static struct platform_driver mtk_adsp_driver = {
	.probe = adsp_device_probe,
	.remove = adsp_device_remove,
	.driver = {
		.name = "adsp",
		.owner = THIS_MODULE,
#if IS_ENABLED(CONFIG_OF)
		.of_match_table = adsp_of_ids,
#endif
#if IS_ENABLED(CONFIG_PM)
		.pm = &adsp_pm_ops,
#endif
	},
};

static int __init adsp_module_init(void)
{
	pr_debug("%s(+)\n", __func__);

	return platform_driver_register(&mtk_adsp_driver);
}

static void __exit adsp_module_exit(void)
{
	platform_driver_unregister(&mtk_adsp_driver);
	pr_debug("%s(+)\n", __func__);
}

module_init(adsp_module_init);
module_exit(adsp_module_exit);

MODULE_LICENSE("GPL v2");
MODULE_AUTHOR("greta.zhang@mediatek.com");
MODULE_DESCRIPTION("HIFIxDSP platform driver");

