// SPDX-License-Identifier: GPL-2.0

/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/module.h>       /* needed by all modules */
#include <linux/init.h>         /* needed by module macros */
#include <linux/fs.h>           /* needed by file_operations* */
#include <linux/miscdevice.h>   /* needed by miscdevice* */
#include <linux/sysfs.h>
#include <linux/device.h>       /* needed by device_* */
#include <linux/vmalloc.h>      /* needed by kmalloc */
#include <linux/uaccess.h>      /* needed by copy_to_user */
#include <linux/slab.h>         /* needed by kmalloc */
#include <linux/poll.h>         /* needed by poll */
#include <linux/mutex.h>
#include <linux/sched.h>
#include <linux/interrupt.h>
#include <linux/suspend.h>
#include <linux/timer.h>
#include <linux/notifier.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_device.h>
#include <linux/of_irq.h>
#include <linux/of_fdt.h>
#include <linux/platform_device.h>
#include <linux/ioport.h>
#include <linux/io.h>

#if IS_ENABLED(CONFIG_MTK_HIFIXDSP_SUPPORT)
#include <adsp_ipi.h>
#include <adsp_ipi_queue.h>
#endif

#include "audio_log.h"
#include "audio_assert.h"

#include "audio_task_manager.h"
#include "audio_ipi_platform.h"

#define AUDIO_IPI_DRV_NAME "hifidsp-audio-ipi"
/*
 * =============================================================================
 *                     log
 * =============================================================================
 */

#ifdef pr_fmt
#undef pr_fmt
#endif
#define pr_fmt(fmt) "[IPI][DRV] %s(), " fmt "\n", __func__

/*
 * =============================================================================
 *                     MACRO
 * =============================================================================
 */

/*
 * =============================================================================
 *                     implementation
 * =============================================================================
 */

#if IS_ENABLED(CONFIG_OF)
static const struct of_device_id audio_ipi_of_ids[] = {
	{ .compatible = "mediatek,"AUDIO_IPI_DRV_NAME },
	{ /* sentinel */ }
};
#endif

static int  audio_ipi_probe(struct platform_device *pdev)
{
	int ret = 0;

	audio_task_manager_init();
	ret = audio_messenger_ipi_init();
	if (ret)
		return -EPROBE_DEFER;

	return ret;
}

static int audio_ipi_remove(struct platform_device *pdev)
{
	audio_task_manager_deinit();

	return 0;
}

static struct platform_driver audio_ipi_drv = {
	.probe		= audio_ipi_probe,
	.remove		= audio_ipi_remove,
	.driver = {
		.name		= AUDIO_IPI_DRV_NAME,
		.owner		= THIS_MODULE,
#if IS_ENABLED(CONFIG_OF)
		.of_match_table	= audio_ipi_of_ids,
#endif
	},
};

static int __init audio_ipi_driver_init(void)
{
	int ret = 0;

	ret = platform_driver_register(&audio_ipi_drv);
	if (ret) {
		pr_notice("register audio_ipi_drv fail: %d\n", ret);
		return ret;
	}

	return ret;
}

static void __exit audio_ipi_driver_exit(void)
{

	platform_driver_unregister(&audio_ipi_drv);
}

module_init(audio_ipi_driver_init);
module_exit(audio_ipi_driver_exit);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("hifixdsp_audio_ipi platform driver");

