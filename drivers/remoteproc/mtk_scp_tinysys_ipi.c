// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2021 MediaTek Inc.

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/soc/mediatek/mtk-mbox.h>
#include <linux/remoteproc/mtk_scp.h>
#include <linux/remoteproc/mtk_scp_ipi_table.h>
#include "mtk_common.h"

/* scp ipi message buffer */
uint32_t msg_scp_ready0, msg_scp_ready1;

/*
 * mbox information
 *
 * mbdev  :mbox device
 * irq_num:identity of mbox irq
 * id     :mbox id
 * slot   :how many slots that mbox used, up to 1GB
 * opt    :option for mbox or share memory, 0:mbox, 1:share memory
 * enable :mbox status, 0:disable, 1: enable
 * is64d  :mbox is64d status, 0:32d, 1: 64d
 * base   :mbox base address
 * set_irq_reg  : mbox set irq register
 * clr_irq_reg  : mbox clear irq register
 * init_base_reg: mbox initialize register
 * send_status_reg: send status register
 * recv_status_reg: revc status register
 * mbox lock    : lock of mbox
 * record: mbox revord
 */
struct mtk_mbox_info scp_mbox_info[SCP_MBOX_TOTAL] = {
	{0, 0, 0, 64, 1, 1, 0, 0, 0, 0, 0, 0, 0, { { { { { 0 } } } } }, {0, 0, 0} },
	{0, 0, 1, 64, 1, 1, 0, 0, 0, 0, 0, 0, 0, { { { { { 0 } } } } }, {0, 0, 0} },
	{0, 0, 2, 64, 1, 1, 0, 0, 0, 0, 0, 0, 0, { { { { { 0 } } } } }, {0, 0, 0} },
	{0, 0, 3, 64, 1, 1, 0, 0, 0, 0, 0, 0, 0, { { { { { 0 } } } } }, {0, 0, 0} },
	{0, 0, 4, 64, 1, 1, 0, 0, 0, 0, 0, 0, 0, { { { { { 0 } } } } }, {0, 0, 0} },
};

/*
 * mbox pin structure, this is for receive defination,
 * ipi=endpoint=pin
 * mbox     : (mbox number)mbox number of the pin, up to 16(plt)
 * offset   : (slot)msg offset in share memory, up to 1024*4 KB(plt)
 * recv_opt : (opt)recv option,  0:receive ,1: response(plt)
 * lock     : (lock)polling lock 0:unuse,1:used
 * buf_full_opt : (opt)buffer option 0:drop, 1:assert, 2:overwrite(plt)
 * cb_ctx_opt : (opt)callback option 0:isr context, 1:process context(plt)
 * msg_size   : (slot)msg used slots in the mbox, 4 bytes alignment(plt)
 * pin_index  : (bit offset)pin index in the mbox(plt)
 * chan_id : (u32) ipc channel id(plt)
 * notify     : (completion)notify process
 * mbox_pin_cb: (cb)cb function
 * pin_buf : (void*)buffer point
 * prdata  : (void*)private data
 * pin_lock: (spinlock_t)lock of the pin
 */
struct mtk_mbox_pin_recv scp_mbox_pin_recv[] = {
	{4, 0, 0, 0, 1, 0, PIN_IN_SIZE_SCP_ERROR_INFO_0, 0,
	 IPI_IN_SCP_ERROR_INFO_0, { 0 }, 0, 0, 0, { { { { { 0 } } } } },
	{0, 0, 0, 0, 0, 0} },
	{4, 0, 0, 0, 1, 0, PIN_IN_SIZE_SCP_READY_0, 0,
	 IPI_IN_SCP_READY_0, { 0 }, 0, 0, 0, { { { { { 0 } } } } },
	{0, 0, 0, 0, 0, 0} },
	{4, 0, 0, 0, 1, 0, PIN_IN_SIZE_SCP_MPOOL, 0,
	 IPI_IN_SCP_MPOOL_0, { 0 }, 0, 0, 0, { { { { { 0 } } } } },
	{0, 0, 0, 0, 0, 0} },
	{4, 0, 0, 0, 1, 0, PIN_IN_SIZE_LOGGER_WAKEUP_1, 0,
	 IPI_IN_LOGGER_WAKEUP_1, { 0 }, 0, 0, 0, { { { { { 0 } } } } },
	{0, 0, 0, 0, 0, 0} },
	{4, 0, 0, 0, 1, 0, PIN_IN_SIZE_LOGGER_INIT_1, 0,
	 IPI_IN_LOGGER_INIT_1, { 0 }, 0, 0, 0, { { { { { 0 } } } } },
	{0, 0, 0, 0, 0, 0} },
	{4, 0, 0, 0, 1, 0, PIN_IN_SIZE_TINYSYS_IPC, 0,
	 IPI_IN_TINYSYS_IPC, { 0 }, 0, 0, 0, { { { { { 0 } } } } },
	{0, 0, 0, 0, 0, 0} },
};

/*
 * mbox pin structure, this is for send defination,
 * ipi=endpoint=pin
 * mbox     : (mbox number)mbox number of the pin, up to 16(plt)
 * offset   : (slot)msg offset in share memory, up to 1024*4 KB(plt)
 * send_opt : (opt)send opt, 0:send ,1: send for response(plt)
 * lock     : (lock)polling lock 0:unuse,1:used
 * msg_size : (slot)message size in words, 4 bytes alignment(plt)
 * pin_index  : (bit offset)pin index in the mbox(plt)
 * chan_id    : (u32) ipc channel id(plt)
 * mutex      : (mutex)mutex for remote response
 * completion : (completion)completion for remote response
 * pin_lock   : (spinlock_t)lock of the pin
 */
struct mtk_mbox_pin_send scp_mbox_pin_send[] = {
	{4, 0, 0, 0, PIN_OUT_SIZE_TEST_0, 0,
	 IPI_OUT_TEST_0, { { 0 } }, { 0 }, { { { { { 0 } } } } } },
	{4, 0, 0, 0, PIN_OUT_SIZE_SCP_MPOOL, 0,
	 IPI_OUT_SCP_MPOOL_0, { { 0 } }, { 0 }, { { { { { 0 } } } } } },
	{4, 0, 0, 0, PIN_OUT_SIZE_LOGGER_ENABLE_1, 0,
	 IPI_OUT_LOGGER_ENABLE_1, { { 0 } }, { 0 }, { { { { { 0 } } } } } },
	{4, 0, 0, 0, PIN_OUT_SIZE_LOGGER_WAKEUP_1, 0,
	 IPI_OUT_LOGGER_WAKEUP_1, { { 0 } }, { 0 }, { { { { { 0 } } } } } },
	{4, 0, 0, 0, PIN_OUT_SIZE_LOGGER_INIT_1, 0,
	 IPI_OUT_LOGGER_INIT_1, { { 0 } }, { 0 }, { { { { { 0 } } } } } },
	{4, 0, 0, 0, PIN_OUT_SIZE_SCP_LOG_FILTER_1, 0,
	 IPI_OUT_SCP_LOG_FILTER_1, { { 0 } }, { 0 }, { { { { { 0 } } } } } },
	{4, 0, 0, 0, PIN_OUT_SIZE_TINYSYS_IPC, 0,
	 IPI_OUT_TINYSYS_IPC, { { 0 } }, { 0 }, { { { { { 0 } } } } } },
};

#define SCP_TOTAL_RECV_PIN	(sizeof(scp_mbox_pin_recv) \
				 / sizeof(struct mtk_mbox_pin_recv))
#define SCP_TOTAL_SEND_PIN	(sizeof(scp_mbox_pin_send) \
				 / sizeof(struct mtk_mbox_pin_send))

struct mtk_mbox_device scp_mboxdev = {
	.name = "scp_mboxdev",
	.pin_recv_table = &scp_mbox_pin_recv[0],
	.pin_send_table = &scp_mbox_pin_send[0],
	.info_table = &scp_mbox_info[0],
	.count = SCP_MBOX_TOTAL,
	.recv_count = SCP_TOTAL_RECV_PIN,
	.send_count = SCP_TOTAL_SEND_PIN,
};

struct mtk_ipi_device scp_ipidev = {
	.name = "scp_ipidev",
	.id = IPI_DEV_SCP,
	.mbdev = &scp_mboxdev,
	.prdata = 0,
};

/*
 * handle notification from scp
 * mark scp is ready for running tasks
 * It is important to call scp_ram_dump_init() in this IPI handler. This
 * timing is necessary to ensure that the region_info has been initialized.
 * @param id:   ipi id
 * @param prdata: ipi handler parameter
 * @param data: ipi data
 * @param len:  length of ipi data
 */
static int scp_A_ready_ipi_handler(unsigned int id, void *prdata, void *data,
				unsigned int len)
{
	unsigned int scp_image_size = *(unsigned int *)data;
	struct mtk_scp *scp = (struct mtk_scp *)prdata;
	uint32_t value = 0x5A5A;
	int ret;

	dev_info(scp->dev, "[%s] SCP id: %d\n", __func__, id);

	/*verify scp image size*/
	if (scp_image_size != scp->sram_size) {
		dev_err(scp->dev, "[SCP]image size ERROR! AP=0x%x,SCP=0x%x\n",
					scp->sram_size, scp_image_size);
		WARN_ON(1);
	}

	switch (id) {
	case IPI_IN_SCP_READY_0:
		ret = mtk_ipi_send(&scp_ipidev, IPI_OUT_TEST_0, 1, &value,
				PIN_OUT_SIZE_TEST_0, 0);
		dev_info(scp->dev, "IPI test send0, size: %d\n", ret);
		break;
	default:
		dev_info(scp->dev, "[%s]unknown id %u\n", __func__, id);
		break;
	}

	return 0;
}

static void mbox_setup_pin_table(unsigned int mbox)
{
	int i, last_ofs = 0, last_idx = 0, last_slot = 0, last_sz = 0;

	for (i = 0; i < SCP_TOTAL_SEND_PIN; i++) {
		if (mbox == scp_mbox_pin_send[i].mbox) {
			scp_mbox_pin_send[i].offset = last_ofs + last_slot;
			scp_mbox_pin_send[i].pin_index = last_idx + last_sz;
			last_idx = scp_mbox_pin_send[i].pin_index;
			if (scp_mbox_info[mbox].is64d == 1) {
				last_sz = DIV_ROUND_UP(
					   scp_mbox_pin_send[i].msg_size, 2);
				last_ofs = last_sz * 2;
				last_slot = last_idx * 2;
			} else {
				last_sz = scp_mbox_pin_send[i].msg_size;
				last_ofs = last_sz;
				last_slot = last_idx;
			}
		} else if (mbox < scp_mbox_pin_send[i].mbox)
			break; /* no need to search the rest ipi */
	}

	for (i = 0; i < SCP_TOTAL_RECV_PIN; i++) {
		if (mbox == scp_mbox_pin_recv[i].mbox) {
			scp_mbox_pin_recv[i].offset = last_ofs + last_slot;
			scp_mbox_pin_recv[i].pin_index = last_idx + last_sz;
			last_idx = scp_mbox_pin_recv[i].pin_index;
			if (scp_mbox_info[mbox].is64d == 1) {
				last_sz = DIV_ROUND_UP(
					   scp_mbox_pin_recv[i].msg_size, 2);
				last_ofs = last_sz * 2;
				last_slot = last_idx * 2;
			} else {
				last_sz = scp_mbox_pin_recv[i].msg_size;
				last_ofs = last_sz;
				last_slot = last_idx;
			}
		} else if (mbox < scp_mbox_pin_recv[i].mbox)
			break; /* no need to search the rest ipi */
	}


	if (last_idx > 32 ||
	   (last_ofs + last_slot) > (scp_mbox_info[mbox].is64d + 1) * 32) {
		pr_err("mbox%d ofs(%d)/slot(%d) exceed the maximum\n",
			mbox, last_idx, last_ofs + last_slot);
		WARN_ON(1);
	}
}

int mtk_scp_tinysys_ipi_init(struct platform_device *pdev, struct mtk_scp *scp)
{
	struct device *dev = &pdev->dev;
	int i, ret;

	dev_info(dev, "[SCP] mbox probe\n");
	for (i = 0; i < SCP_MBOX_TOTAL; i++) {
		scp_mbox_info[i].mbdev = &scp_mboxdev;
		mtk_mbox_probe(pdev, scp_mbox_info[i].mbdev, i);
		mbox_setup_pin_table(i);
	}

	ret = mtk_ipi_device_register(&scp_ipidev, pdev, &scp_mboxdev,
					SCP_IPI_COUNT);
	if (ret)
		dev_err(dev, "[SCP] ipi_dev_register fail, ret %d\n", ret);

	mtk_ipi_register(&scp_ipidev, IPI_IN_SCP_READY_0,
		(void *)scp_A_ready_ipi_handler,
		(void *)scp, &msg_scp_ready0);

	return ret;
}
EXPORT_SYMBOL_GPL(mtk_scp_tinysys_ipi_init);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("MediaTek scp TinySys IPI interface");

