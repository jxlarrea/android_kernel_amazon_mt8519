// SPDX-License-Identifier: GPL-2.0

/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/fs.h>
#include <linux/firmware.h>
#include <linux/device.h>
#include <linux/slab.h>
#include <linux/err.h>
#include <linux/errno.h>
#include <linux/delay.h>
#include <linux/string.h>
#include <linux/io.h>
#include <linux/interrupt.h>
#include "mtk_hifixdsp_common.h"
#include "adsp_helper.h"
#include "adsp_timesync.h"

#ifdef CONFIG_AMAZON_DSP_FRAMEWORK
#include "adf/adf_status.h"
#include "adf/adf_common.h"
#endif /* CONFIG_AMAZON_DSP_FRAMEWORK */

#define LEN_BIN_MAGIC            (8)
#define LEN_BIN_TOTAL_SZ         (4)
#define LEN_IMG_BIN_INF_TB_SZ    (4)
#define LEN_TB_INF               (8) /* Field0 in IMG_BIN_INF_TB */
#define LEN_TB_LD_ADR            (4) /* Field1 in IMG_BIN_INF_TB */
#define LEN_BOOT_ADR_NO          (4) /* Field2 in IMG_BIN_INF_TB */
/* #define ... */
#define LEN_IMG_BINS_SZ          (4)

#define HIFIXDSP_BIN_MAGIC   ((unsigned long long)(0x4D495053444B544D))
#define HIFIXDSP_IMAGE_NAME  "hifi5dsp_load.bin"
#define BIT_DSP_BOOT_FROM_DRAM  BIT(0)

#ifdef CONFIG_AMAZON_DSP_FRAMEWORK
#define DSP_BOOT_ADDR            0x4e100000 /* the sram start address in DSP view */
#define DSP_LOG_DUMP_PERIOD      (200) /* dump dsp log to kernel log every 200ms */

static const char *dsp_image_name_array[] = {HIFIXDSP_IMAGE_NAME, DSP_FW_NAME};
#else
static const char *dsp_image_name_array[] = {HIFIXDSP_IMAGE_NAME};
#endif
static const char *dsp_image_name = NULL;

static callback_fn user_callback_fn;
static void *callback_arg;


/*
 * HIFIxDSP has boot done or not.
 * 1 : ADSP has boot ok
 * 0 : not boot yet
 */
int hifixdsp_run_status(void)
{
	struct adsp_chip_info *adsp;

	adsp = get_adsp_chip_data();
	if (adsp)
		return adsp->adsp_bootup_done;

	return 0;
}
/* MET needs to get DSP boot status */
EXPORT_SYMBOL_GPL(hifixdsp_run_status);

static void set_hifixdsp_run_status(int done)
{
	struct adsp_chip_info *adsp;

	adsp = get_adsp_chip_data();
	if (!adsp)
		return;
	adsp->adsp_bootup_done = done;

	pr_notice("[ADSP] HIFIxDSP %s to run now.\n",
		done ? "start" : "stop");
}

static
int check_image_header_info(u8 *data, int size)
{
	int ret = 0;
	unsigned long long magic;

	/* check miminal header size : 0x800 */
	if (size < 0x800) {
		ret = -1;
		return ret;
	}

	magic = *(unsigned long long *)data;
	if (magic != HIFIXDSP_BIN_MAGIC) {
		ret = -2;
		pr_info("HIFIXDSP_BIN_MAGIC error : 0x%llX\n", magic);
	}

	return ret;
}

static
int load_image_hifixdsp(u32 load_addr, void *data, int len)
{
	int err = 0;
	size_t size;
	void __iomem *load_vaddr;

	/*
	 * Need to (must be)
	 * remap DSP.bin load-physical-addr for kernel IO address,
	 * ITCM section/DTCM section/DRAM section
	 */
	size = roundup(len, 1024);
	load_vaddr = ioremap(load_addr, size);
	if (!load_vaddr) {
		err = -ENOMEM;
		goto TAIL;
	}
	memcpy_toio(load_vaddr, data, len);
	iounmap(load_vaddr);
TAIL:
	return err;
}

/*
 * This function(security parse) will be replaced by TEE API later.
 */
static u32 firmware_adsp_load(void *src, size_t size,
			phys_addr_t dram_base)
{
	int err;
	int loop;
	u8 *fw_data;
	u8 *data;
	int signature;
	u32 bin_total_sz;
	u32 img_bin_inf_tb_sz;
	u32 total_hdr_len;
	u64 img_bin_tb_inf;
	int boot_adr_num;
	u32 dsp_boot_adr;
	int img_bin_inf_num;
	u32 section_off;
	u32 section_len;
	u32 section_ldr;
	u32 cpu_view_dram_base_paddr;
	u32 offset;
	u32 fix_offset;

	fw_data = src;
	cpu_view_dram_base_paddr = (u32)dram_base;

	err = check_image_header_info(fw_data, (int)size);
	if (err) {
		pr_info("firmware %s may be corrupted!\n", dsp_image_name);
		goto ERROR;
	}

	/*
	 * 1), check image signature or not,
	 * 2), parse image format for important fields;
	 * 3), 28bytes =
	 * |BIN_MAGIC|BIN_TOTAL_SZ|IMG_BIN_INF_TB_SZ|TB_INF|TB_LD_ADR|
	 */
	offset = LEN_BIN_MAGIC;
	bin_total_sz = *(u32 *)(fw_data + offset);
	offset += LEN_BIN_TOTAL_SZ;
	img_bin_inf_tb_sz = *(u32 *)(fw_data + offset);
	offset += LEN_IMG_BIN_INF_TB_SZ;
	img_bin_tb_inf = *(u64 *)(fw_data + offset);
	/*
	 * sizeof (TB_INF) = 8bytes.
	 * TB_INF[7]: authentication type for IMG_BIN_INF_TB
	 * TB_INF[6]: authentication type for IMG_BIN
	 * TB_INF[5]: encryption type for IMG_BIN
	 * TB_INF[4:2]: reserved
	 * TB_INF[1]:
	 * bit0: indicate if enabling authentication (1) or not (0)
	 *	for IMG_BIN_INF_TB
	 * TB_INF[0]: version of IMG_BIN_INF_TB
	 */
	signature = (img_bin_tb_inf) ? 1 : 0;
	if (signature) {
		pr_info("TB_INF = 0x%llx, decryption is not supported!\n",
				img_bin_tb_inf);
		goto ERROR;
	}

	/*
	 * #0x00000814 = total_hdr_len
	 *	= 8(BIN_MAGIC) + 4(BIN_TOTAL_SZ) + 4(IMG_BIN_INF_TB_SZ)
	 *	+ 0x800(IMG_BIN_INF_TB) + 4(IMG_BINS_SZ)
	 */
	total_hdr_len = offset + img_bin_inf_tb_sz + LEN_IMG_BINS_SZ;

	/* BOOT_ADR_NO(M) */
	offset += (LEN_TB_INF + LEN_TB_LD_ADR);
	boot_adr_num = *(u32 *)(fw_data + offset);
	/* DSP_1_ADR for DSP bootup entry */
	offset += LEN_BOOT_ADR_NO;
	dsp_boot_adr = *(u32 *)(fw_data + offset);
	/* IMG_BIN_INF_NO(N) */
	img_bin_inf_num = *(u32 *)(fw_data + offset + 4 * boot_adr_num);

	/* IMG_BIN_INF_X (20bytes, loop read info) */
	for (loop = 0; loop < img_bin_inf_num; loop++) {
		fix_offset = offset + (4 * boot_adr_num) + 8 + (20 * loop);
		/* IMG_BIN_OFST */
		section_off = *(u32 *)(fw_data + fix_offset + 4);
		/* IMG_SZ */
		section_len = *(u32 *)(fw_data + fix_offset + 12);
		/* LD_ADR */
		section_ldr = *(u32 *)(fw_data + fix_offset + 16);

		pr_info(
			"section%d: load_addr = 0x%08X, offset = 0x%08X, len = %u\n",
			(loop + 1), section_ldr, section_off, section_len);

		if (!section_len) {
			pr_info("section_len is 0, continue\n");
			continue;
		}
		/*
		 * The shared DRAM physical base(reserved) for CPU view
		 * may be different from DSP memory view.
		 * LD_ADR: bit0 indicates if the image is the DRAM section,
		 * here only to check DRAM load_addr.
		 */
		if (section_ldr & BIT_DSP_BOOT_FROM_DRAM)
			section_ldr = cpu_view_dram_base_paddr;

		/* IMG_BIN_OFST: start from beginning of IMG_BINS */
		data = fw_data + total_hdr_len + section_off;
		err = load_image_hifixdsp(section_ldr, data, section_len);
		if (err) {
			pr_info("%s(%d): fail to write (%d bytes) to section%d!\n",
				__func__, err, section_len, loop);
			goto ERROR;
		}
	}

	return dsp_boot_adr;
ERROR:
	return 0; /* invalid physical base */
}

#ifdef CONFIG_AMAZON_DSP_FRAMEWORK
bool hifixdsp_fw_bin_cpy(void *dest, void *src, size_t len)
{
	void __iomem *load_vaddr;

	load_vaddr = ioremap((phys_addr_t)dest, roundup(len, 1024));
	if (load_vaddr) {
		memcpy_toio(load_vaddr, src, len);
		iounmap(load_vaddr);
	}
	return true;
}
#endif /* CONFIG_AMAZON_DSP_FRAMEWORK */

/*
 * 1. Request firmware from fs bin.
 * 2. Check and parse image header info.
 * 3. Write binary to HIFIxDSP ITCM/SRAM each image.
 */
static void async_load_hifixdsp_and_run(
			const struct firmware *fw,
			void *context)
{
	int err = 0;
	u32 adsp_bootup_addr;
	struct adsp_chip_info *adsp;

	adsp = get_adsp_chip_data();
	if (!adsp) {
		err = -EINVAL;
		goto TAIL;
	}

	if (!fw) {
		err = -ENOENT;
		pr_info("[ADSP] error: fw == NULL!\n");
		pr_info("request_firmware_nowait (%s) not available.\n",
				dsp_image_name);
		return ;
	}

	pr_info("firmware %s load success, size = %d\n",
		dsp_image_name, (int)fw->size);

	err = adsp_clock_power_on(adsp->data->dev);
	if (err) {
		pr_info("[ADSP] adsp_clock_power_on fail!\n");
		goto TAIL;
	}

	hifixdsp_shutdown();

#ifdef CONFIG_AMAZON_DSP_FRAMEWORK
	if (adfLoad_checkMagic(fw->data)) {
		pr_info("%s detect ADF FW header, parse and load it\n", __func__);
		if (adfLoad_init((void *)fw->data, NULL, fw->size,
			hifixdsp_fw_bin_cpy, 0) == 0) {
			pr_info("%s ADF FW load okay, %x, %x\n", __func__, (u32)adsp->pa_dram, (u32)fw->size);
			adsp_bootup_addr = DSP_BOOT_ADDR;

			/* init the log dumping thread */
			adfDebug_initLogDumpThread(DSP_LOG_DUMP_PERIOD);
		} else {
			pr_err("%s ADF FW load failed!!! %x, %x\n", __func__, (u32)adsp->pa_dram, (u32)fw->size);
			err = -EIO;
		}
	} else {
		pr_info("%s detect raw FW, load it to ddr directly\n", __func__);
		adsp_bootup_addr = firmware_adsp_load(
			(void *)fw->data,
			fw->size, adsp->pa_dram);
	}
#else
	adsp_bootup_addr = firmware_adsp_load(
		(void *)fw->data,
		fw->size, adsp->pa_dram);
#endif /* CONFIG_AMAZON_DSP_FRAMEWORK */

	if (!adsp_bootup_addr) {
		err = -EINVAL;
		pr_info("adsp_bootup_addr is invalid!\n");
		goto TAIL;
	}
	adsp->adsp_bootup_addr = adsp_bootup_addr;

TAIL:
	release_firmware(fw);
	if (err) {
		pr_info("[ADSP] firmware_adsp_load Error!\n");

		return;
	}

	err = adsp_timesync_init();
	if (err)
		pr_info("adsp_timesync_init fail ret(%d)\n", err);

	msleep(20);
	err = adsp_add_setting_before_bootup();
	if (err != 0) {
		pr_info("%s : adsp_add_setting_before_bootup fail (%d)\n",
				__func__, err);
		return;
	}
	hifixdsp_boot_sequence(adsp_bootup_addr);

	set_hifixdsp_run_status(1);

#ifdef CONFIG_AMAZON_DSP_FRAMEWORK
	adfDebug_blockDbg(0, 0);
	pr_info("%s : DSP run unblock adf debug\n", __func__);
#endif

	err = request_irq(g_dsp_wdt_irq_id, mtk_dsp_wdt_isr, IRQF_TRIGGER_NONE,
		"mtk-dsp_wdt", NULL);
	if (err != 0) {
		pr_info("%s : failed to request irq (%d)\n",
			__func__, err);
		return;
	}

	/* callback function for user */
	if (user_callback_fn)
		user_callback_fn(callback_arg);
}

/*
 * HIFIxDSP start to run and load bin.
 * Assume called by audio system only.
 */
int async_load_hifixdsp_bin_and_run(
			callback_fn callback, void *param, int index)
{
	int ret = 0;
	struct adsp_chip_info *adsp;

	if (hifixdsp_run_status()) {
		pr_info("[ADSP] error: bootup two times!\n");
		return ret;
	}

	user_callback_fn = callback;
	callback_arg = param;

	/* Open HIFIxDSP power and clock */
	adsp = get_adsp_chip_data();
	if (!adsp) {
		pr_info("[ADSP] get_chip_data fail\n");
		goto TAIL;
	}

	/* if the index is invalid, then load the default FW */
	if (index > 0 &&
		index <= sizeof(dsp_image_name_array) / sizeof(dsp_image_name_array[0]))
		dsp_image_name = dsp_image_name_array[index - 1];
	else
		dsp_image_name = dsp_image_name_array[0];

	/* Async load firmware and run HIFIxDSP */
	ret = request_firmware_nowait(THIS_MODULE, true,
			dsp_image_name, adsp->data->dev,
			GFP_KERNEL, NULL,
			async_load_hifixdsp_and_run
			);
TAIL:
	return ret;
}
EXPORT_SYMBOL_GPL(async_load_hifixdsp_bin_and_run);

/*
 * HIFIxDSP shutdown and not run.
 * Assume called by audio system only.
 */
int hifixdsp_stop_run(void)
{
	int ret = 0;
	struct adsp_chip_info *adsp;

	if (!hifixdsp_run_status()) {
		pr_notice("[ADSP] not boot to run yet!\n");
		return ret;
	}

	ret = adsp_shutdown_notify_check();
	if (ret) {
		pr_info("[ADSP] adsp_shutdown_notify_check fail!\n");
		goto TAIL;
	}

#ifdef CONFIG_AMAZON_DSP_FRAMEWORK
	adfDebug_blockDbg(0, 1);
	pr_info("%s : DSP shutdown block adf debug\n", __func__);
#endif

	adsp_wdt_stop();
	hifixdsp_shutdown();
	adsp_timesync_stop();
	adsp_remove_setting_after_shutdown();

	adsp = get_adsp_chip_data();
	if (!adsp)
		goto TAIL;

	ret = adsp_clock_power_off(adsp->data->dev);
	if (ret) {
		pr_info("[ADSP] adsp_clock_power_off fail!\n");
		goto TAIL;
	}

	free_irq(g_dsp_wdt_irq_id, NULL);
	set_hifixdsp_run_status(0);

TAIL:
	return ret;
}
EXPORT_SYMBOL_GPL(hifixdsp_stop_run);
