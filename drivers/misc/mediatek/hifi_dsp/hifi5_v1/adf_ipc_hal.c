/*
 * adf_ipc_hal.c  --  Hifi5 ADF HAL IPC
 *
 * Copyright (C) 2021 Amazon.com, Inc.
 * Author: Boyang Li <boyali@amazon.com>
 *
 * This software is licensed under the terms of the GNU General Publi
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */

#include <linux/export.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/types.h>
#include "linux/adf_ipc_hal.h"
#include "mtk_hifixdsp_common.h"
#include "adsp_ipi.h"
#include "adf/adf_status.h"
#include "adf/adf_common.h"

#define DSP_IPC_OFFSET_ADJ 0x10000000

static struct adf_ipc_hal_chan ipc_hal_chan;

/*
 * brief Get Shared Memory Between DSP and Host
 * return =0 OK or < 0 error code
 */
int32_t aceAudIPC_sharedMemGet(
	uint32_t align,
	uint32_t size,
	aceAudIPC_buf_t *buf
)
{
	adfFwHdr_secInfo_t *ipcInfo = NULL;
	adfDspPriv_t *adfDspPriv = NULL;

	buf->addr = 0x0;
	buf->size = 0x0;

	adfDspPriv = adfLoad_getDspPriv(0);
	if (adfDspPriv) {
		mutex_lock(&adfDspPriv->adfDspLock);
		if (adfDspPriv->dspHeader == NULL)
			pr_err("%s Warning! invalid dspHeader\n", __func__);
		else if (adfDspPriv->dspHeader->magic == ADF_FW_MAGIC) {
			ipcInfo = adfLoad_GetSecInfo(adfDspPriv->dspHeader, "IPC");
			if (ipcInfo) {
				ipcInfo->addr = ipcInfo->addr + 0x10000000;
				pr_info("%s IPC ADDR: %x, IPC LENGTH: %d\n",__func__, ipcInfo->addr, ipcInfo->size);
				buf->addr = adsp_get_shared_sysram_phys2virt(adsp_hal_phys_addr_dsp2cpu(ipcInfo->addr));
				buf->size = ipcInfo->size;
			}
		}
		mutex_unlock(&adfDspPriv->adfDspLock);
	}

	return 0;
}
EXPORT_SYMBOL(aceAudIPC_sharedMemGet);

/*
 * brief Send one message from Host to DSP
 * return =0 OK or < 0 error code
 */
int32_t aceAudIPC_sentMessage(
	aceAudIPC_devType_t dst,
	aceAudIPC_message_t *msg
)
{
	if (msg)
		adsp_ipi_send(ADSP_IPI_ADF_AP2DSP, msg->msg, sizeof(msg->msg), 1, 0);
	return 0;
}
EXPORT_SYMBOL(aceAudIPC_sentMessage);

/*
 * brief Register Interrupt callback from DSP0/1
 * return =0 OK or < 0 error code
 */
int32_t aceAudIPC_registerIntCallback(
	aceAudIPC_devType_t src,
	aceAudIPC_intCallback_t cb,
	void *data
)
{
	ipc_hal_chan.cb = cb;
	ipc_hal_chan.cb_data = data;

	return 0;
}
EXPORT_SYMBOL(aceAudIPC_registerIntCallback);

/*
 * brief IPC handler, a callback function
 * return =0 OK or < 0 error code
 */
irqreturn_t adf_ipc_hal_handler(
	aceAudIPC_devType_t src,
	void *p,
	u32 size
)
{
	if (ipc_hal_chan.cb != NULL)
		ipc_hal_chan.cb(src, p, size, ipc_hal_chan.cb_data);

	return IRQ_HANDLED;
}
EXPORT_SYMBOL(adf_ipc_hal_handler);

