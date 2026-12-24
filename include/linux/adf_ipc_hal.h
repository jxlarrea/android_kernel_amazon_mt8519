/*
 * adf_ipc_hal.h  --  Hifi5 DSP ADF IPC HAL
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

#ifndef __ADF_IPC_HAL_H__
#define __ADF_IPC_HAL_H__

#include <linux/interrupt.h>

typedef enum {
	ACE_AUD_IPC_DEV_HOST = 0,
	/** reserved */
	ACE_AUD_IPC_DEV_DSP0 = 256,
	ACE_AUD_IPC_DEV_DSP1,
} aceAudIPC_devType_t;

typedef struct {
	uint8_t msg[32];
} aceAudIPC_message_t;

typedef struct {
	void __iomem *addr;
	uint32_t size;
} aceAudIPC_buf_t;

typedef void (*aceAudIPC_intCallback_t)(
	aceAudIPC_devType_t src,
	aceAudIPC_message_t *msg,
	int data_size,
	void *data
);

struct adf_ipc_hal_chan {
	aceAudIPC_intCallback_t cb;
	void *cb_data;
};

/*
 * brief Get Shared Memory Between DSP and Host
 * return =0 OK or < 0 error code
 */
int32_t aceAudIPC_sharedMemGet(
	uint32_t align,
	uint32_t size,
	aceAudIPC_buf_t *buf
);

/*
 * brief Send one message from Host to DSP
 * return =0 OK or < 0 error code
 */
int32_t aceAudIPC_sentMessage(
	aceAudIPC_devType_t dst,
	aceAudIPC_message_t *msg
);

/*
 * brief Register Interrupt callback from DSP0/1
 * return =0 OK or < 0 error code
 */
int32_t aceAudIPC_registerIntCallback(
	aceAudIPC_devType_t src,
	aceAudIPC_intCallback_t cb,
	void *data
);

/*
 * brief IPC handler, a callback function
 * return =0 OK or < 0 error code
 */
irqreturn_t adf_ipc_hal_handler(
	aceAudIPC_devType_t src,
	void *p,
	u32 size
);

#endif // __ADF_IPC_HAL_H__
