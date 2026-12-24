// SPDX-License-Identifier: GPL-2.0

/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/delay.h>
#include <linux/freezer.h>
#include <linux/kthread.h>
#include <linux/io.h>
#include <linux/miscdevice.h>
#include <linux/sysfs.h>
#include "adsp_reg.h"
#include "adsp_helper.h"
#include "adsp_ipi.h"
#include "mtk_hifixdsp_common.h"
#include "adsp_timesync.h"

#ifdef CONFIG_AMAZON_DSP_FRAMEWORK
#include "adf/adf_status.h"
#include "adf/adf_common.h"
#endif /* CONFIG_AMAZON_DSP_FRAMEWORK */

#define TASK_NAME_DSPLOG "kthread_dsplog"
static struct task_struct *dsplog_thread;

static ssize_t adsp_reg_status_show(struct device *kobj,
		struct device_attribute *attr, char *buf)
{
	int len = 0;
	struct adsp_chip_info *adsp = get_adsp_chip_data();

	if (adsp && adsp->adsp_bootup_done) {
		len += scnprintf(buf + len, PAGE_SIZE - len,
				"[ADSP] DSP_PDEBUGPC: 0x%08x\n",
				readl(DSP_PDEBUGPC));
		len += scnprintf(buf + len, PAGE_SIZE - len,
				 "[ADSP] DSP_RESERVED_1: 0x%08x\n",
				 readl(DSP_RESERVED_1));
		len += scnprintf(buf + len, PAGE_SIZE - len,
				 "[ADSP] DSP_RESET_SW: 0x%08x\n",
				 readl(DSP_RESET_SW));

		return len;
	} else
		return scnprintf(buf, PAGE_SIZE, "ADSP A is not ready!\n");
}

DEVICE_ATTR_RO(adsp_reg_status);

static ssize_t adsp_tiny_dbg_show(struct device *kobj,
		struct device_attribute *attr, char *buf)
{
	int len = 0;
	int i = 0;
	unsigned long base = adsp_get_shared_dtcm_virt_for_ipc();
	unsigned int *tiny_base;
	struct adsp_chip_info *adsp = get_adsp_chip_data();

	if (adsp && adsp->adsp_bootup_done) {
		tiny_base = (void *)(base + SIZE_SHARED_DTCM_FOR_IPC);
		len += scnprintf(buf + len, PAGE_SIZE - len,
				"[ADSP] TINY_DBG_buffer(256Bytes):\n");
		for (i = 0; i < ADSP_TINY_DEBUG_SIZE / sizeof(u32); i++) {
			len += scnprintf(buf + len, PAGE_SIZE - len,
				 "0x%08x ",
				 readl(tiny_base + i));
			if (i != 0 && (i + 1) % 8 == 0)
				len += scnprintf(buf + len, PAGE_SIZE - len,
					"\n");
		}
		return len;
	} else
		return scnprintf(buf, PAGE_SIZE, "ADSP A is not ready!\n");
}

DEVICE_ATTR_RO(adsp_tiny_dbg);

/*
 * Only print the latest log,
 * and the MAX size for showing logger is one PAGE_SIZE.
 */
static ssize_t adsp_logger_show(struct device *kobj,
		struct device_attribute *attr, char *buf)
{
	int len = 0;
	struct adsp_chip_info *adsp = get_adsp_chip_data();
	void __iomem *vbase;
	struct hifi4dsp_log_ctrl log_ctrl;
	u32 i, log_len;
	char *log_str;

	if (!(adsp && adsp->adsp_bootup_done)) {
		len = scnprintf(buf + len, PAGE_SIZE,
				"ADSP A is not ready!\n");
		goto TAIL;
	}

	if (readl(ADSP_LOGGER_REG) & BIT_LOGGER_TO_DRAM)
		vbase = (void *)adsp_get_reserve_sysram_virt(ADSP_LOGGER_BUF_MEM_ID);
	else
		vbase = (void *)adsp_get_shared_dtcm_virt_for_logger();

	log_ctrl = *(struct hifi4dsp_log_ctrl *)vbase;

	if (log_ctrl.magic != DSP_LOG_BUF_MAGIC) {
		len = scnprintf(buf + len, PAGE_SIZE,
				"ADSP log buf is invalid!\n");
		goto TAIL;
	}

	log_str = (char *)vbase + sizeof(struct hifi4dsp_log_ctrl);

	log_len = log_ctrl.full ? log_ctrl.size : log_ctrl.offset;
	if (log_len > PAGE_SIZE - 256) { /*256Bytes ~= head+tail*/
		i = PAGE_SIZE - 256;
		log_str = log_str + (log_len - i);
		log_len = i;
	}

	len += scnprintf(buf + len, PAGE_SIZE - len,
			"==========================\n");
	len += scnprintf(buf + len, PAGE_SIZE - len,
			"=== dump dsp log start ===\n");
	len += scnprintf(buf + len, PAGE_SIZE - len,
			"==========================\n");

	for (i = 0; i < log_len; i++)
		len += scnprintf(buf + len, PAGE_SIZE - len,
			 "%c", *(log_str + i));

	len += scnprintf(buf + len, PAGE_SIZE - len,
			"\n==========================\n");
	len += scnprintf(buf + len, PAGE_SIZE - len,
			"=== dump dsp log end  ====\n");
	len += scnprintf(buf + len, PAGE_SIZE - len,
			"==========================\n");
TAIL:
	return len;
}

DEVICE_ATTR_RO(adsp_logger);

enum cli_to_dsp {
	QUERY_HEAP = 1,
	TASK_STATS = 2,
	SRAM_DIAG = 3,
	DHRYSTONE = 4,
	FFT = 5,
};

static ssize_t adsp_cli_show(struct device *kobj,
		struct device_attribute *attr, char *buf)
{
	int len = 0;

	len += scnprintf(buf + len,
		PAGE_SIZE - len, " 1 : query-heap\n 2 : task-stats\n");
	len += scnprintf(buf + len,
		PAGE_SIZE - len, " 3 : sram_diag\n 4 : runDhrystone 100000\n");
	len += scnprintf(buf + len,
		PAGE_SIZE - len, " 5 : runFFT 0\n");

	return len;
}

static ssize_t adsp_cli_store(struct device *kobj,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int ret = 0;
	int val = 0;
	struct adsp_chip_info *adsp = get_adsp_chip_data();

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;

	if (adsp && adsp->adsp_bootup_done) {
		switch (val) {
		case QUERY_HEAP:
			ret = adsp_ipi_send(ADSP_IPI_CLI,
					    "query-heap",
					    strlen("query-heap") + 1,
					    0,
					    0);
			break;
		case TASK_STATS:
			ret = adsp_ipi_send(ADSP_IPI_CLI,
					    "task-stats",
					    strlen("task-stats") + 1,
					    0,
					    0);
			break;
		case SRAM_DIAG:
			ret = adsp_ipi_send(ADSP_IPI_CLI,
					    "sram_diag",
					    strlen("sram_diag") + 1,
					    0,
					    0);
			break;
		case DHRYSTONE:
			ret = adsp_ipi_send(ADSP_IPI_CLI,
					    "runDhrystone 100000",
					    strlen("runDhrystone 100000") + 1,
					    0,
					    0);
			break;
		case FFT:
			ret = adsp_ipi_send(ADSP_IPI_CLI,
					    "runFFT 0",
					    strlen("runFFT 0") + 1,
					    0,
					    0);
			break;
		default:
			pr_info("no this cli cmd %d\n", val);
			break;
		}
	} else
		pr_info("ADSP A is not ready!\n");
	if (ret) {
		pr_info("send cli cmd ipi failed\n");
		return -EINVAL;
	}
	return count;
}

DEVICE_ATTR_RW(adsp_cli);

static ssize_t adsp_poweron_show(struct device *kobj,
		struct device_attribute *attr, char *buf)
{
	async_load_hifixdsp_bin_and_run(NULL, NULL, 0);
	return 0;
}

DEVICE_ATTR_RO(adsp_poweron);

static ssize_t adsp_shutdown_show(struct device *kobj,
		struct device_attribute *attr, char *buf)
{
	hifixdsp_stop_run();
	return 0;
}

DEVICE_ATTR_RO(adsp_shutdown);

/*
 * Create a kthread to print ADSP uart log periodically.
 * Because the DSP UART is not wired defaultly, the DSP log is printed
 * on AP side just to debug the DSP issues.
 * Of course, you can also turn off this function.
 */
static void print_dsp_ring_buf_log(void *base)
{
#define BUF_SIZE (1024)
#define PRINT_TMP_BUF_LOG_ONCE() \
do {\
	tmp_log_size = i - tmp_log_start + 1;\
	if (tmp_log_size >= BUF_SIZE)\
		tmp_log_size = BUF_SIZE - 1;\
	strncpy(tmp_buf, log_str + tmp_log_start, tmp_log_size);\
	tmp_buf[tmp_log_size] = '\0';\
	pr_info("%s", tmp_buf);\
	tmp_log_start = i + 1;\
} while (0)

	char tmp_buf[BUF_SIZE];
	char *log_str;
	u32 i, tmp_log_start, tmp_log_size;
	struct hifi4dsp_log_ctrl *log_ctrl;
	u32 last_print, offset;

	log_ctrl = (struct hifi4dsp_log_ctrl *)base;
	log_str = (char *)base + sizeof(struct hifi4dsp_log_ctrl);
	offset = log_ctrl->offset;
	last_print = log_ctrl->last_print_to;

	if (log_ctrl->magic != DSP_LOG_BUF_MAGIC) {
		pr_notice("ADSP log buf is invalid!\n");
		return;
	}

	if ((last_print == (log_ctrl->start + offset))
			&& (offset != 0)) {
		return;
	} else if (last_print < (log_ctrl->start + offset)) {
		for (i = tmp_log_start = last_print - log_ctrl->start;
			i < offset; i++) {
			if (log_str[i] == '\n' || i == offset - 1)
				PRINT_TMP_BUF_LOG_ONCE();
		}
	} else {
		for (i = tmp_log_start = last_print - log_ctrl->start;
			i < log_ctrl->size; i++)
			if (log_str[i] == '\n' || i == log_ctrl->size - 1)
				PRINT_TMP_BUF_LOG_ONCE();
		for (i = tmp_log_start = 0; i < offset; i++)
			if (log_str[i] == '\n' || i == offset - 1)
				PRINT_TMP_BUF_LOG_ONCE();
	}
	log_ctrl->last_print_to = log_ctrl->start + offset;
#undef BUF_SIZE
}

static int print_dsp_log_periodly(void *arg)
{
	void __iomem *vbase;

	if (readl(ADSP_LOGGER_REG) & BIT_LOGGER_TO_DRAM)
		vbase = (void *)adsp_get_reserve_sysram_virt(ADSP_LOGGER_BUF_MEM_ID);
	else
		vbase = (void *)adsp_get_shared_dtcm_virt_for_logger();

	set_freezable();

	while (!kthread_should_stop()) {
		msleep(20000);
		print_dsp_ring_buf_log(vbase);
	}

	return 0;
}

static ssize_t adsp_enable_dsplog_show(struct device *kobj,
		struct device_attribute *attr, char *buf)
{
	int err = 0;
	int len = 0;
	struct adsp_chip_info *adsp = get_adsp_chip_data();

	if (!(adsp && adsp->adsp_bootup_done)) {
		len = scnprintf(buf + len, PAGE_SIZE,
				"ADSP A is not ready!\n");
		err = -1;
		goto TAIL;
	}

	if (dsplog_thread) {
		len = scnprintf(buf + len, PAGE_SIZE,
				"Task [%s] is running now!\n",
				TASK_NAME_DSPLOG);
		err = -1;
		goto TAIL;
	}

	dsplog_thread = kthread_run(print_dsp_log_periodly,
			NULL, TASK_NAME_DSPLOG);
	if (IS_ERR(dsplog_thread)) {
		err = PTR_ERR(dsplog_thread);
		len = scnprintf(buf + len, PAGE_SIZE,
				"Couldn't create task [%s], err = %d.\n",
				TASK_NAME_DSPLOG,
				err);
		dsplog_thread = NULL;
		goto TAIL;
	} else
		len = scnprintf(buf + len, PAGE_SIZE,
				"Run task [%s] to print ADSP uart log.\n",
				TASK_NAME_DSPLOG);
TAIL:
	return len;
}

DEVICE_ATTR_RO(adsp_enable_dsplog);

static ssize_t adsp_disable_dsplog_show(struct device *kobj,
		struct device_attribute *attr, char *buf)
{
	int len = 0;

	if (!dsplog_thread) {
		len = scnprintf(buf + len, PAGE_SIZE,
				"Task [%s] should not be running!\n",
				TASK_NAME_DSPLOG);
		goto TAIL;
	}

	kthread_stop(dsplog_thread);
	dsplog_thread = NULL;
	len = scnprintf(buf, PAGE_SIZE,
			"Stop to run task [%s], done...\n",
			TASK_NAME_DSPLOG);
TAIL:
	return len;
}

DEVICE_ATTR_RO(adsp_disable_dsplog);

#ifdef CONFIG_AMAZON_DSP_FRAMEWORK
static int adfDbgReadFunc(uintptr_t src, uintptr_t dest, int size)
{
	void __iomem *dbg_vaddr;
	dbg_vaddr = ioremap_nocache((phys_addr_t)src, roundup(size, 1024));
	if (dbg_vaddr && (size > 0)) {
		memcpy_fromio((void *)dest, dbg_vaddr, size);
		iounmap(dbg_vaddr);
		return size;
	} else
		return 0;
}

static int adfDbgWriteFunc(uintptr_t dest, uintptr_t src, int size)
{
	void __iomem *dbg_vaddr;
	dbg_vaddr = ioremap_nocache((phys_addr_t)dest, roundup(size, 1024));
	if (dbg_vaddr && (size > 0)) {
		memcpy_toio(dbg_vaddr, (void *)src, size);
		iounmap(dbg_vaddr);
		return 0;
	} else
		return -1;
}
#endif /* CONFIG_AMAZON_DSP_FRAMEWORK */

 /*
  * create /sys files
  * @return:	 0: success, otherwise: fail
  */
int adsp_create_sys_files(struct miscdevice *dev)
{
	int ret = 0;

	if (!dev)
		return -EINVAL;

	/* adsp misc device register */
	dev->minor = MISC_DYNAMIC_MINOR;
	dev->name = "hifi_dsp";
	ret = misc_register(dev);
	if (ret) {
		pr_info("adsp misc_register() failed\n");
		goto TAIL;
	}

	ret = device_create_file(dev->this_device,
			&dev_attr_adsp_reg_status);
	if (ret)
		goto TAIL;
	ret = device_create_file(dev->this_device,
			&dev_attr_adsp_tiny_dbg);
	if (ret)
		goto TAIL;
	ret = device_create_file(dev->this_device,
			&dev_attr_adsp_logger);
	if (ret)
		goto TAIL;
	ret = device_create_file(dev->this_device,
			&dev_attr_adsp_poweron);
	if (ret)
		goto TAIL;
	ret = device_create_file(dev->this_device,
			&dev_attr_adsp_shutdown);
	if (ret)
		goto TAIL;
	ret = device_create_file(dev->this_device,
			&dev_attr_adsp_cli);
	if (ret)
		goto TAIL;
	ret = device_create_file(dev->this_device,
			&dev_attr_adsp_enable_dsplog);
	if (ret)
		goto TAIL;
	ret = device_create_file(dev->this_device,
			&dev_attr_adsp_disable_dsplog);
	if (ret)
		goto TAIL;
#ifdef CONFIG_AMAZON_DSP_FRAMEWORK
	/* add adf debug fs files */
	ret = adfDebug_initFs(adfDbgReadFunc, adfDbgWriteFunc);
	if (ret < 0)
		printk("failed to add adf debugfs files\n");
#endif /* CONFIG_AMAZON_DSP_FRAMEWORK */

TAIL:
	return ret;
}

void adsp_destroy_sys_files(struct miscdevice *dev)
{
	misc_deregister(dev);

	device_remove_file(dev->this_device, &dev_attr_adsp_disable_dsplog);
	device_remove_file(dev->this_device, &dev_attr_adsp_enable_dsplog);
	device_remove_file(dev->this_device, &dev_attr_adsp_cli);
	device_remove_file(dev->this_device, &dev_attr_adsp_shutdown);
	device_remove_file(dev->this_device, &dev_attr_adsp_poweron);
	device_remove_file(dev->this_device, &dev_attr_adsp_logger);
	device_remove_file(dev->this_device, &dev_attr_adsp_tiny_dbg);
	device_remove_file(dev->this_device, &dev_attr_adsp_reg_status);
}

