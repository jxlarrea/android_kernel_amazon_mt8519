// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2022 Amazon.com Inc.
 */

#ifndef __TINYSYS_IPC_H
#define __TINYSYS_IPC_H

#define TINYSYS_IPC_SLOT_SIZE (4096)
#define TINYSYS_IPC_MAGIC (0xDEADBEEF)
#define TINYSYS_IPC_MAX_PAYLOAD_SIZE (TINYSYS_IPC_SLOT_SIZE - \
				      sizeof(struct tinysys_ipc_buf_header))
#define TINYSYS_IPC_READ_FIFO_SIZE	16
#define TINYSYS_IPC_READ_FIFO_ENTRY_SIZE (TINYSYS_IPC_MAX_PAYLOAD_SIZE + \
					  sizeof(struct tinysys_ipc_fifo_header))

#define TINYSYS_IPC_CTRL_MSG_TYPE_ACK	0
#define TINYSYS_IPC_CTRL_MSG_TYPE_DATA	1

#define TINYSYS_IPC_FIFO_HEADER_SIGNATURE (0x4F464946)

#define IPI_SEND_WAIT_TIMEOUT_MSECS	(500)
#define IPI_WAIT_FOR_ACK_TIMEOUT_MSECS	(5000)

enum tinysys_ipc_clients {
	IPC_CONSUMER_LED_CONTROLLER = 0,
	IPC_CONSUMER_PSEUDO_I2C_DRIVER,
	IPC_CONSUMER_MPC,
	IPC_CONSUMER_MAX,
};

enum consumer_ops_type {
	CONSUMER_OPS_TYPE_RW_FOPS = 0,
	CONSUMER_OPS_TYPE_EXPORTED_API_READ,
	CONSUMER_OPS_TYPE_MAX
};

struct tinysys_ipc_client_desc {
	u32 consumer_id;
	bool rw_fops_support;
	bool exported_api_read_support;
};

struct tinysys_ipc_buf_header {
	__le32 magic;
	__le16 checksum;
	u8 seqnum;
	u8 type;
	u8 flags;
	u8 reserved[2];
	__le16 payload_len;
	u8 payload[0];
} __packed;

struct tinysys_ipc_fifo_header {
	u32 signature;
	u32 payload_size;
} __packed;

#ifdef CONFIG_DEBUG_FS
struct tinysys_ipc_debugfs {
	u32 packet_type_errors;
	u32 tx_complete_timeouts;
	u32 tx_buffer_wait_timeouts;
	u32 kmalloc_errors;
	u32 payload_length_errors;
	u32 unexpected_seqnum_errors;
	u32 spurious_wakeup_errors;
	u32 rx_data_wait_complete_timeouts;
	u32 interrupted_by_a_signal;
	u32 kfifo_space_errors;
	u32 kfifo_hdr_read_errors;
	u32 kfifo_read_buffer_size_errors;
	u32 kfifo_read_failed;
	u32 kfifo_length_error;
	u32 kfifo_to_user_errors;
	u32 kfifo_hdr_sig_errors;
	u32 invalid_rw_offset_errors;
	u32 copy_from_user_errors;
	u32 invalid_ops_type_errors;
};
#endif //CONFIG_DEBUG_FS

int tinysys_ipc_queue_buf(struct platform_device *pdev, u8 dest,
			  const char *buffer, size_t len);
int tinysys_ipc_read_by_consumer(struct platform_device *pdev, u8 dest,
				 char *buffer, size_t buffer_size);
bool get_tinysys_ipc_status(struct platform_device *pdev);

int tinysys_reset_consumer_kfifo(struct platform_device *pdev, u8 dest);

#endif //__TINYSYS_IPC_H
