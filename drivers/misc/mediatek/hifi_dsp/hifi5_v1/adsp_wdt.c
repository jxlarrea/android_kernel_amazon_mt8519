// SPDX-License-Identifier: GPL-2.0

/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <linux/workqueue.h>
#include "adsp_helper.h"
#include "adsp_reg.h"
#include "mtk_hifixdsp_common.h"

#ifdef CONFIG_AMAZON_DSP_FRAMEWORK
#include "adf/adf_status.h"
#include "adf/adf_common.h"
#endif /* CONFIG_AMAZON_DSP_FRAMEWORK */

#define DRV_NAME		"mtk-dsp_wdt"

#define DSP_WDT_EN	(1U << 31)
#define DSP_WDT_KICK	(1U << 0)

struct mtk_dsp_wdt_dev {
	void __iomem *dsp_wdt_base;
	unsigned int dsp_wdt_irq_id;
	struct workqueue_struct *dsp_wdt_queue;
	struct work_struct dsp_wdt_work;
};

static struct mtk_dsp_wdt_dev *mtk_dsp_wdt;
int g_dsp_wdt_irq_id;

BLOCKING_NOTIFIER_HEAD(wdt_notifier_list);

#ifndef CONFIG_AMAZON_DSP_FRAMEWORK
static void dump_adsp_log_buf(void *buf)
{
#define BUF_SIZE (1024)
	char tmp_buf[BUF_SIZE];
	char *log_buf = NULL;
	u32 log_size = 0;
	u32 i, tmp_log_start, tmp_log_size;
	struct hifi4dsp_log_ctrl *log_ctrl;

	log_ctrl = (struct hifi4dsp_log_ctrl *)buf;

	if (log_ctrl->magic != DSP_LOG_BUF_MAGIC) {
		pr_info("ADSP log buf is invalid!\n");
		return;
	}

	if (log_ctrl->full)
		log_size = log_ctrl->size;
	else
		log_size = log_ctrl->offset;

	log_buf = (char *)buf + sizeof(struct hifi4dsp_log_ctrl);

	pr_info("==========================\n");
	pr_info("=== dump dsp log start ===\n");
	pr_info("==========================\n");
	for (i = 0, tmp_log_start = 0; i < log_size; i++) {
		if (log_buf[i] == '\n' || i == log_size - 1) {
			tmp_log_size = i - tmp_log_start + 1;
			if (tmp_log_size >= BUF_SIZE)
				tmp_log_size = BUF_SIZE - 1;
			strncpy(tmp_buf, log_buf + tmp_log_start, tmp_log_size);
			tmp_buf[tmp_log_size] = '\0';
			pr_info("%s", tmp_buf);
			tmp_log_start = i + 1;
		}
	}
	pr_info("==========================\n");
	pr_info("=== dump dsp log end  ====\n");
	pr_info("==========================\n");
#undef BUF_SIZE
}
#endif

static int
dbg_notify_show_adsp_log(struct notifier_block *this,
				 unsigned long code, void *unused)
{
#ifdef CONFIG_AMAZON_DSP_FRAMEWORK
	/* single core, so dsp id is always 0 */
	adfDebug_printLog(0, ADF_LOG_DUMP_ALL);
	/* this API will be called only when WDT is trggered */
	adfDebug_blockDbg(0, 1);
#else
	struct adsp_chip_info *adsp = get_adsp_chip_data();
	void *buf = (void *)adsp_get_reserve_sysram_virt(ADSP_LOGGER_BUF_MEM_ID);

	if (adsp && adsp->adsp_bootup_done)
		dump_adsp_log_buf(buf);
	else
		pr_info("ADSP A is not ready!\n");
#endif
	return NOTIFY_DONE;
}

static struct notifier_block dbg_show_log_notifier = {
	.notifier_call  = dbg_notify_show_adsp_log,
	.priority       = 100,
};

irqreturn_t mtk_dsp_wdt_isr(int irq, void *dev_id)
{
	uint32_t reg;

	/* kick & clear irq */
	reg = readl(ADSP_WDT_CON_C0);
	reg |= DSP_WDT_KICK;
	writel(reg, ADSP_WDT_CON_C0);

	/* disable dsp_wdt */
	writel(0x0, ADSP_WDT_CON_C0);

	queue_work(mtk_dsp_wdt->dsp_wdt_queue, &mtk_dsp_wdt->dsp_wdt_work);

	return IRQ_HANDLED;
}

void dsp_wdt_work_handler(struct work_struct *unused)
{
	pr_notice("[%s] ADSP happens exception!\n", __func__);

	blocking_notifier_call_chain(&wdt_notifier_list, 0, NULL);
}

void adsp_wdt_stop(void)
{
	uint32_t reg;

	reg = readl(ADSP_WDT_CON_C0);
	reg &= ~DSP_WDT_EN;
	writel(reg, ADSP_WDT_CON_C0);
}

int adsp_wdt_device_init(struct platform_device *pdev)
{
	mtk_dsp_wdt = devm_kzalloc(&pdev->dev,
				sizeof(*mtk_dsp_wdt), GFP_KERNEL);
	if (!mtk_dsp_wdt)
		return -ENOMEM;

	mtk_dsp_wdt->dsp_wdt_irq_id = platform_get_irq(pdev, 1);
	if (mtk_dsp_wdt->dsp_wdt_irq_id == -ENXIO) {
		pr_info("dsp wdt get IRQ ID failed\n");
		return -EINVAL;
	}
	g_dsp_wdt_irq_id = mtk_dsp_wdt->dsp_wdt_irq_id;

	mtk_dsp_wdt->dsp_wdt_queue =
		create_singlethread_workqueue("dsp_wdt_kworker");
	INIT_WORK(&mtk_dsp_wdt->dsp_wdt_work, dsp_wdt_work_handler);

	register_adsp_wdt_notifier(&dbg_show_log_notifier);

	return 0;
}

int adsp_wdt_device_remove(struct platform_device *pdev)
{
	destroy_workqueue(mtk_dsp_wdt->dsp_wdt_queue);
	unregister_adsp_wdt_notifier(&dbg_show_log_notifier);
	devm_kfree(&pdev->dev, mtk_dsp_wdt);
	mtk_dsp_wdt = NULL;
	return 0;
}

int register_adsp_wdt_notifier(struct notifier_block *nb)
{
	return blocking_notifier_chain_register(&wdt_notifier_list, nb);
}
EXPORT_SYMBOL_GPL(register_adsp_wdt_notifier);

int unregister_adsp_wdt_notifier(struct notifier_block *nb)
{
	return blocking_notifier_chain_unregister(&wdt_notifier_list, nb);
}
EXPORT_SYMBOL_GPL(unregister_adsp_wdt_notifier);
