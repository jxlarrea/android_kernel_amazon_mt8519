// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2022 Amazon.com Inc.
 */

#include <linux/slab.h>
#include <linux/cdev.h>
#include <linux/list.h>
#include <linux/delay.h>
#include <linux/kfifo.h>
#include <linux/timer.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/uaccess.h>
#include <linux/debugfs.h>
#include <linux/kthread.h>
#include <linux/freezer.h>
#include <linux/debugfs.h>
#include <linux/jiffies.h>
#include <linux/of_device.h>
#include <linux/semaphore.h>
#include <linux/completion.h>
#include <linux/of_address.h>
#include <linux/miscdevice.h>
#include <linux/platform_device.h>
#include <uapi/linux/sched/types.h>
#include <linux/soc/mediatek/tinysys_ipc.h>
#include <linux/remoteproc/mtk_scp_ipi_pin.h>
#include <linux/remoteproc/mtk_scp_ipi_table.h>
#include <linux/soc/mediatek/mtk_tinysys_ipi.h>

struct tinysys_ipc_ctrl_msg {
	u8 type;		/* 0: ACK, 1: DATA */
	u8 head;		/* Buffer index to the next available data */
	u8 count;		/* Number of available buffers */
	u8 seqnum;		/* Message size should be at least 4 bytes */
} __packed;

struct tinysys_ipc_ctrl_msg_entry {
	struct tinysys_ipc_ctrl_msg ctrl_msg;
	struct list_head entry;
};

struct tinysys_ipc_buf {
	struct mutex lock;
	/* TX */
	u8 tx_buffers_total;	/* Number of total TX buffers */
	u8 tx_seqnum_next;	/* Next sequence number */
	u8 tx_seqnum_last;	/* Last sent data's sequence number + 1 */
	u8 next;		/* Next buffer index (head + queue_size) */
	u8 head;		/* Head of pending buffers */
	u8 queue_size;		/* Number of pending buffers */
	/* RX */
	u8 rx_buffers_total;	/* Number of total RX buffers */
	u8 rx_seqnum_next;	/* Next sequence number to receive */
	struct tinysys_ipc_ctrl_msg msg_recv;
};

#ifdef CONFIG_DEBUG_FS
#define TINYSYS_IPC_DEBUG_STAT_INC(X, N)                                       \
	do {                                                                   \
		(X) += (N);                                                    \
	} while (0)
#else
#define TINYSYS_IPC_DEBUG_STAT_INC(X, N)                                       \
	do {                                                                   \
	} while (0)
#endif

struct tinysys_ipc_priv {
	phys_addr_t mem_phys_tx, mem_phys_rx;
	void *mem_region_tx, *mem_region_rx;
	size_t mem_size_tx, mem_size_rx;
	struct completion tx_complete;				/* transfer complete */
	struct wait_queue_head tx_buffer_wait;			/* TX buffer available */
	struct completion
		rx_data_wait_complete[IPC_CONSUMER_MAX];	/* RX data available */
	struct kfifo recv_fifo[IPC_CONSUMER_MAX];
	struct tinysys_ipc_buf ipc_buf;
	struct miscdevice tinsys_ipc_misc;
	struct platform_device *pdev;
	struct cdev cdev;
	struct kthread_worker *xmit_kworker, *recv_kworker;
	struct kthread_work xmit_work, recv_work;
	struct list_head msg_recv_pending;			/* List of pending msg_recv */
	spinlock_t msg_recv_pending_lock;
	bool tinysys_ipc_initialized;
	struct timer_list tx_timeout_timer;
	unsigned long *jiffies_list;
#ifdef CONFIG_DEBUG_FS
	struct dentry *debugfs_dentry;
	struct tinysys_ipc_debugfs debugfs;
#endif
};

static struct class *tinysys_ipc_class;
static unsigned int tinysys_ipc_major;

static const struct tinysys_ipc_client_desc consumer_led_controller = {
	.consumer_id			= IPC_CONSUMER_LED_CONTROLLER,
	.rw_fops_support		= true,
	.exported_api_read_support	= false
};

static const struct tinysys_ipc_client_desc consumer_pseudo_i2c = {
	.consumer_id			= IPC_CONSUMER_PSEUDO_I2C_DRIVER,
	.rw_fops_support		= false,
	.exported_api_read_support	= true
};

static const struct tinysys_ipc_client_desc consumer_mpc = {
	.consumer_id			= IPC_CONSUMER_MPC,
	.rw_fops_support		= true,
	.exported_api_read_support	= false
};

static const struct tinysys_ipc_client_desc *ipc_clients[IPC_CONSUMER_MAX] = {
	&consumer_led_controller,
	&consumer_pseudo_i2c,
	&consumer_mpc
};

bool get_tinysys_ipc_status(struct platform_device *pdev)
{
	struct tinysys_ipc_priv *priv = platform_get_drvdata(pdev);
	if (priv == NULL || priv->tinysys_ipc_initialized == false)
		return false;

	return true;
}
EXPORT_SYMBOL(get_tinysys_ipc_status);

#ifdef CONFIG_DEBUG_FS
static void tinysys_ipc_zero_debug_stats(struct tinysys_ipc_priv *priv)
{
	memset(&priv->debugfs, 0, sizeof(priv->debugfs));
}

static int tinysys_ipc_setup_debugfs(struct tinysys_ipc_priv *priv)
{
	struct dentry *dir;

	dir = debugfs_create_dir("tinysys_ipc", NULL);
	if (IS_ERR_OR_NULL(dir)) {
		priv->debugfs_dentry = NULL;
		return -ENOMEM;
	}

	priv->debugfs_dentry = dir;

	debugfs_create_u32("packet_type_errors", 0444, dir,
			   &priv->debugfs.packet_type_errors);
	debugfs_create_u32("tx_complete_timeouts", 0444, dir,
			   &priv->debugfs.tx_complete_timeouts);
	debugfs_create_u32("tx_buffer_wait_timeouts", 0444, dir,
			   &priv->debugfs.tx_buffer_wait_timeouts);
	debugfs_create_u32("kmalloc_errors", 0444, dir,
			   &priv->debugfs.kmalloc_errors);
	debugfs_create_u32("payload_length_errors", 0444, dir,
			   &priv->debugfs.payload_length_errors);
	debugfs_create_u32("unexpected_seqnum_errors", 0444, dir,
			   &priv->debugfs.unexpected_seqnum_errors);
	debugfs_create_u32("spurious_wakeup_errors", 0444, dir,
			   &priv->debugfs.spurious_wakeup_errors);
	debugfs_create_u32("rx_data_wait_complete_timeouts", 0444, dir,
			   &priv->debugfs.rx_data_wait_complete_timeouts);
	debugfs_create_u32("interrupted_by_a_signal", 0444, dir,
			   &priv->debugfs.interrupted_by_a_signal);
	debugfs_create_u32("kfifo_space_errors", 0444, dir,
			   &priv->debugfs.kfifo_space_errors);
	debugfs_create_u32("kfifo_hdr_read_errors", 0444, dir,
			   &priv->debugfs.kfifo_hdr_read_errors);
	debugfs_create_u32("kfifo_read_buffer_size_errors", 0444, dir,
			   &priv->debugfs.kfifo_read_buffer_size_errors);
	debugfs_create_u32("kfifo_read_failed", 0444, dir,
			   &priv->debugfs.kfifo_read_failed);
	debugfs_create_u32("kfifo_length_error", 0444, dir,
			   &priv->debugfs.kfifo_length_error);
	debugfs_create_u32("kfifo_to_user_errors", 0444, dir,
			   &priv->debugfs.kfifo_to_user_errors);
	debugfs_create_u32("invalid_rw_offset_errors", 0444, dir,
			   &priv->debugfs.invalid_rw_offset_errors);
	debugfs_create_u32("copy_from_user_errors", 0444, dir,
			   &priv->debugfs.copy_from_user_errors);
	debugfs_create_u32("kfifo_hdr_sig_errors", 0444, dir,
			   &priv->debugfs.kfifo_hdr_sig_errors);
	debugfs_create_u32("invalid_ops_type_errors", 0444, dir,
			   &priv->debugfs.invalid_ops_type_errors);

	return 0;
}

static void tinysys_ipc_teardown_debugfs(struct tinysys_ipc_priv *priv)
{
	if (!priv->debugfs_dentry)
		return;
	debugfs_remove_recursive(priv->debugfs_dentry);
	priv->debugfs_dentry = NULL;
}
#else
static void tinysys_ipc_zero_debug_stats(struct tinysys_ipc_priv *priv)
{
}

static int tinysys_ipc_setup_debugfs(struct tinysys_ipc_priv *priv)
{
	return 0;
}

static void tinysys_ipc_teardown_debugfs(struct tinysys_ipc_priv *priv)
{
}
#endif

/* Must be called with ipc_buf.lock held */
static inline struct tinysys_ipc_buf_header *
tinysys_ipc_buf_get_head_ptr(struct tinysys_ipc_priv *priv)
{
	return (struct tinysys_ipc_buf_header *)(priv->mem_region_tx +
						 TINYSYS_IPC_SLOT_SIZE *
							 priv->ipc_buf.head);
}

/* Must be called with ipc_buf.lock held */
static inline struct tinysys_ipc_buf_header *
tinysys_ipc_buf_get_ptr_at_slot(struct tinysys_ipc_priv *priv, u8 slot)
{
	return (struct tinysys_ipc_buf_header *)(priv->mem_region_tx +
						 TINYSYS_IPC_SLOT_SIZE * slot);
}

static void tinysys_ipc_tx_timeout_timer_callback(struct timer_list *t)
{
	struct tinysys_ipc_priv *priv = from_timer(priv, t, tx_timeout_timer);
	struct tinysys_ipc_buf_header *curr_head;
	u8 curr_size, curr_head_idx;
	u8 i = 0;
	bool timed_out = false;
	unsigned long jiffies_diff = 0;

	dev_warn(&priv->pdev->dev,
		 "%s():%d fired. Scanning ring buffer for timed-out packets\n",
		 __func__, __LINE__);

	mutex_lock(&priv->ipc_buf.lock);

	curr_size = priv->ipc_buf.queue_size;

	for (i = 0; i < curr_size; ++i) {
		curr_head = tinysys_ipc_buf_get_head_ptr(priv);
		curr_head_idx = priv->ipc_buf.head;
		jiffies_diff = jiffies - priv->jiffies_list[curr_head_idx];

		/*
		 * Check if jiffies_diff > IPI_WAIT_FOR_ACK_TIMEOUT_MSECS
		 * It doesn't matter if the jiffies overflowed, as, we're doing
		 * un-signed arithmetic (uint32_t). The difference would still
		 * be correct.
		 */
		if (jiffies_diff >=
		    msecs_to_jiffies(IPI_WAIT_FOR_ACK_TIMEOUT_MSECS)) {
			priv->ipc_buf.head = (priv->ipc_buf.head + 1) %
					     priv->ipc_buf.tx_buffers_total;
			priv->ipc_buf.queue_size -= 1;

			dev_warn(&priv->pdev->dev,
				 "%s():%d Aborting Head=%d from %u msecs ago\n",
				 __func__, __LINE__, curr_head_idx,
				 jiffies_to_msecs(jiffies_diff));

			timed_out = true;
		} else {
			dev_warn(
				&priv->pdev->dev,
				"%s():%d Current=%lu Packet=%lu Diff (ms)=%u\n",
				__func__, __LINE__, jiffies,
				priv->jiffies_list[curr_head_idx],
				jiffies_to_msecs(jiffies_diff));
			break;
		}
	}

	if (timed_out) {
		wake_up(&priv->tx_buffer_wait);
		complete(&priv->tx_complete);
	}
	mutex_unlock(&priv->ipc_buf.lock);
}

static int tinysys_ipc_irq_handler(unsigned int id, void *pdata, void *data,
				   unsigned int len)
{
	struct platform_device *pdev = pdata;
	struct tinysys_ipc_ctrl_msg_entry *ctrl_msg_entry;
	struct tinysys_ipc_priv *priv = platform_get_drvdata(pdev);

	dev_dbg(&priv->pdev->dev, "%s(): packet received type=%d\n", __func__,
		priv->ipc_buf.msg_recv.type);

	/* Sanity Checks. */
	if (priv->ipc_buf.msg_recv.type != TINYSYS_IPC_CTRL_MSG_TYPE_ACK &&
	    priv->ipc_buf.msg_recv.type != TINYSYS_IPC_CTRL_MSG_TYPE_DATA) {
		dev_err(&priv->pdev->dev,
			"%s():%d: Bad Packet Type Received=%d!\n", __func__,
			__LINE__, priv->ipc_buf.msg_recv.type);
		TINYSYS_IPC_DEBUG_STAT_INC(priv->debugfs.packet_type_errors, 1);
		return -EINVAL;
	}

	ctrl_msg_entry = kmalloc(sizeof(*ctrl_msg_entry), GFP_ATOMIC);
	if (!ctrl_msg_entry) {
		dev_err(&priv->pdev->dev, "%s():%d: kmalloc failed!\n",
			__func__, __LINE__);
		TINYSYS_IPC_DEBUG_STAT_INC(priv->debugfs.kmalloc_errors, 1);
		return -ENOMEM;
	}

	/*
	 * The remote processor can possibly send both data and ack packet
	 * without waiting for each other. Hence, up to two packets can be
	 * queued. Therefore, msg_recv can be polluted by the second packet
	 * sent by the remote processor if the first packet is yet to be
	 * processed. So make a copy of msg_recv and queue into the
	 * msg_recv_pending list.
	 *
	 * Practically, max size of msg_recv_pending will be limited to 2 as
	 * local processor won't send more data until the packet acknowledged
	 * and the remote processor also won't send another packet until the
	 * previous packet acknowledged.
	 */
	memcpy(&ctrl_msg_entry->ctrl_msg, &priv->ipc_buf.msg_recv,
	       sizeof(*ctrl_msg_entry));

	spin_lock(&priv->msg_recv_pending_lock);
	list_add_tail(&ctrl_msg_entry->entry, &priv->msg_recv_pending);
	spin_unlock(&priv->msg_recv_pending_lock);

	kthread_queue_work(priv->recv_kworker, &priv->recv_work);

	return 0;
}

static int tinysys_ipc_mtk_ipi_init(struct platform_device *pdev)
{
	int ret;
	struct tinysys_ipc_priv *priv = platform_get_drvdata(pdev);

	ret = mtk_ipi_register(&scp_ipidev, IPI_IN_TINYSYS_IPC,
			       tinysys_ipc_irq_handler, pdev,
			       &priv->ipc_buf.msg_recv);

	dev_info(&pdev->dev, "mtk_ipi_register() ret=%d tx_buffers_total=%u",
		 ret, priv->ipc_buf.tx_buffers_total);

	return ret;
}

static int tinysys_ipc_send_buf(struct platform_device *pdev)
{
	int ret;
	u8 queue_size;
	struct tinysys_ipc_ctrl_msg msg_send;
	struct tinysys_ipc_priv *priv = platform_get_drvdata(pdev);
	const int mboxes = DIV_ROUND_UP(sizeof(msg_send), MBOX_SLOT_SIZE);
	struct tinysys_ipc_buf_header *header;

	ret = wait_for_completion_timeout(&priv->tx_complete, HZ * 2);
	if (ret == 0) {
		dev_err(&pdev->dev, "%s():%d wait for completion timeout\n",
			__func__, __LINE__);
		TINYSYS_IPC_DEBUG_STAT_INC(priv->debugfs.tx_complete_timeouts,
					   1);
		return -ETIMEDOUT;
	}

	reinit_completion(&priv->tx_complete);

	msg_send.type = TINYSYS_IPC_CTRL_MSG_TYPE_DATA;

	mutex_lock(&priv->ipc_buf.lock);

	/*
	 * Defensive check to prevent sending messages
	 * that might've been aborted.
	 */
	if (priv->ipc_buf.queue_size == 0) {
		/*
		 * You consumed a completion, but sent nothing.
		 * Mark complete so that next xfer can go through.
		 * Otherwise, no-one (timer or incoming ACK) will
		 * complete() for you.
		 */
		complete(&priv->tx_complete);
		mutex_unlock(&priv->ipc_buf.lock);
		dev_err(&pdev->dev, "%s():%d Nothing To Send\n", __func__,
			__LINE__);
		return -ENOMSG;
	}

	header = tinysys_ipc_buf_get_head_ptr(priv);
	msg_send.head = priv->ipc_buf.head;
	msg_send.seqnum = header->seqnum;
	queue_size = msg_send.count = priv->ipc_buf.queue_size;
	priv->ipc_buf.tx_seqnum_last = priv->ipc_buf.tx_seqnum_next;
	mutex_unlock(&priv->ipc_buf.lock);

	dev_dbg(&pdev->dev, "%s():%d Sending Data Msg\n", __func__, __LINE__);

	/*
	 * Attempt to send message to MCU
	 * Note that any further attempts to send a message will
	 * be blocked until either of these occur:
	 * 		1. Message is ACKD by MCU
	 * 		2. Message isn't ACKD by MCU, timer callback aborts it.
	 *
	 * This is enforced by waiting for "priv->tx_complete",
	 * which is completed() only by ACK or timer-callback.
	 */
	ret = mtk_ipi_send(&scp_ipidev, IPI_OUT_TINYSYS_IPC, 0, &msg_send,
			   mboxes, IPI_SEND_WAIT_TIMEOUT_MSECS);

	/* Start the timeout timer */
	mod_timer(&priv->tx_timeout_timer,
		  jiffies + msecs_to_jiffies(IPI_WAIT_FOR_ACK_TIMEOUT_MSECS));

	if (ret)
		dev_err(&pdev->dev,
			"%s:%d head=%hhu queue_size=%hhu failed ret=%d\n",
			__func__, __LINE__, msg_send.head, queue_size, ret);
	else
		dev_dbg(&pdev->dev,
			"%s:%d head=%hhu queue_size=%hhu succeeded ret=%d\n",
			__func__, __LINE__, msg_send.head, queue_size, ret);

	return ret;
}

static void tinysys_ipc_xmit_work(struct kthread_work *work)
{
	int ret;
	int xmitted = 0;
	struct tinysys_ipc_priv *priv;

	priv = container_of(work, struct tinysys_ipc_priv, xmit_work);

	mutex_lock(&priv->ipc_buf.lock);
	while (priv->ipc_buf.tx_seqnum_next != priv->ipc_buf.tx_seqnum_last) {
		xmitted++;
		mutex_unlock(&priv->ipc_buf.lock);

		ret = tinysys_ipc_send_buf(priv->pdev);

		mutex_lock(&priv->ipc_buf.lock);
		if (ret) {
			dev_err(&priv->pdev->dev,
				"%s():%d tinysys_ipc_send_buf() failed, ret=%d\n",
				__func__, __LINE__, ret);
			break;
		}
	}
	mutex_unlock(&priv->ipc_buf.lock);

	dev_dbg(&priv->pdev->dev, "%s() xmitted=%d\n", __func__, xmitted);
}

static int tinysys_ipc_verify_acked_seqnum(
	struct tinysys_ipc_priv *priv, struct tinysys_ipc_ctrl_msg *ack)
{
	/* Both of these must be u8 else our seqnum logic breaks */
	u8 buf_first_seqnum = 0;
	u8 buf_last_seqnum = 0;
	u8 ack_last_seqnum = 0;
	struct tinysys_ipc_buf_header *header, *ack_header;
	int upper_size = 0, lower_size = 0;
	static const int seqnum_max = U8_MAX;
	bool wrapped_around = false;
	int ret = 0;

	header = tinysys_ipc_buf_get_head_ptr(priv);
	ack_header = tinysys_ipc_buf_get_ptr_at_slot(priv, ack->head);

	/* We've verified that head is in range
	 * Just ensure that the first acked seqnum is the same
	 * between the ACK packet and actual ring buffer
	 */
	if (ack_header->seqnum != ack->seqnum) {
		dev_err(&priv->pdev->dev,
			"%s():%d Error. Attempting to ACK (head=%d seqnum=%d) but seqnum at that head index is actually %d.\n",
			__func__, __LINE__, ack->head, ack->seqnum,
			ack_header->seqnum);
		return -EINVAL;
	}

	buf_first_seqnum = header->seqnum;
	buf_last_seqnum = buf_first_seqnum + priv->ipc_buf.queue_size - 1;
	if (buf_first_seqnum > buf_last_seqnum)
		wrapped_around = true;

	ack_last_seqnum = ack->seqnum + ack->count - 1;

	if (!wrapped_around) {
		if (!(ack_last_seqnum >= buf_first_seqnum &&
		      ack_last_seqnum <= buf_last_seqnum))
			ret = -EINVAL;
	} else {
		/*
		 * valid ranges are:
		 * buf_first_seqnum to 255
		 * 0 to lower_size
		 */
		upper_size = seqnum_max - buf_first_seqnum;
		lower_size = priv->ipc_buf.queue_size - upper_size;

		if (!((ack_last_seqnum >= buf_first_seqnum &&
		       ack_last_seqnum <= seqnum_max) ||
		      (ack_last_seqnum < lower_size)))
			ret = -EINVAL;
	}

	if (ret)
		dev_err(&priv->pdev->dev,
			"%s():%d ACK'd seqnum range is invalid. priv->ipc_buf.head=%d ack->head=%d priv->ipc_buf.queue_size=%d wrapped_around=%d upper_size=%d lower_size=%d buf_first_seqnum=%d buf_last_seqnum=%d ack_last_seqnum=%d\n",
			__func__, __LINE__, priv->ipc_buf.head, ack->head,
			priv->ipc_buf.queue_size, wrapped_around, upper_size,
			lower_size, buf_first_seqnum, buf_last_seqnum,
			ack_last_seqnum);

	return ret;
}

static int
tinysys_ipc_verify_acked_head(struct tinysys_ipc_priv *priv,
				       struct tinysys_ipc_ctrl_msg *ack)
{
	int upper_size = 0, lower_size = 0;
	int ret = 0;
	bool wrapped_around = false;

	/* Check if head wraps around */
	if (priv->ipc_buf.head >
	    priv->ipc_buf.tx_buffers_total - priv->ipc_buf.queue_size)
		wrapped_around = true;

	if (!wrapped_around) {
		if (!((ack->head >= priv->ipc_buf.head) &&
		      (ack->head <=
		       (priv->ipc_buf.head + priv->ipc_buf.queue_size - 1) %
			       priv->ipc_buf.tx_buffers_total)))
			ret = -EINVAL;
	} else {
		/*
		 * valid ranges are:
		 * head to priv->ipc_buf.tx_buffers_total - 1
		 * 0 to lower_size
		 */
		upper_size =
			priv->ipc_buf.tx_buffers_total - priv->ipc_buf.head;
		lower_size = priv->ipc_buf.queue_size - upper_size;

		if (!((ack->head >= priv->ipc_buf.head &&
		       ack->head < priv->ipc_buf.tx_buffers_total) ||
		      (ack->head >= 0 && ack->head < lower_size)))
			ret = -EINVAL;
	}

	if (ret)
		dev_err(&priv->pdev->dev,
			"%s():%d ACK'd head index is invalid. priv->ipc_buf.head=%d ack->head=%d priv->ipc_buf.queue_size=%d wrapped_around=%d upper_size=%d lower_size=%d\n",
			__func__, __LINE__, priv->ipc_buf.head, ack->head,
			priv->ipc_buf.queue_size, wrapped_around, upper_size,
			lower_size);

	return ret;
}

static int tinysys_ipc_sanitize_ack_packet(struct tinysys_ipc_priv *priv,
					   struct tinysys_ipc_ctrl_msg *ack)
{
	if (ack->count == 0 || ack->count > priv->ipc_buf.queue_size ||
	    ack->count > priv->ipc_buf.tx_buffers_total) {
		dev_err(&priv->pdev->dev,
			"%s():%d Invalid ACK count, ack->count=%d priv->ipc_buf.queue_size=%d tx_buffers_total=%d\n",
			__func__, __LINE__, ack->count,
			priv->ipc_buf.queue_size,
			priv->ipc_buf.tx_buffers_total);
		return -EINVAL;
	}

	/*
	 * Our intention is to ACK all packets up-to the last acked packet.
	 * But before that, we need to identify whether the acked range of
	 * head/seqnum is in the valid range or not. Unfortunately, both head and
	 * seqnum can wrap around. So we need to modify our logic depending on
	 * this, to ensure we handle all corner cases.
	 */

	/* Check if head is in valid range */
	if (tinysys_ipc_verify_acked_head(priv, ack))
		return -EINVAL;

	/* Check if seqnum is in valid range */
	if (tinysys_ipc_verify_acked_seqnum(priv, ack))
		return -EINVAL;

	return 0;
}

static int tinysys_ipc_recv_ack(struct tinysys_ipc_priv *priv,
				struct tinysys_ipc_ctrl_msg *ctrl_msg)
{
	struct tinysys_ipc_buf_header *header;
	u8 head_seqnum = 0;
	u8 true_ack_count = 0;
	u8 ack_last_seqnum = 0;
	dev_dbg(&priv->pdev->dev,
		"received ack head=%hhu queue_size=%hhu ack count=%hhu\n",
		priv->ipc_buf.head, priv->ipc_buf.queue_size, ctrl_msg->count);

	mutex_lock(&priv->ipc_buf.lock);

	header = tinysys_ipc_buf_get_head_ptr(priv);
	head_seqnum = header->seqnum;
	ack_last_seqnum = ctrl_msg->seqnum + ctrl_msg->count - 1;

	/* Is received ctrl_msg valid? */
	if (tinysys_ipc_sanitize_ack_packet(priv, ctrl_msg)) {
		mutex_unlock(&priv->ipc_buf.lock);
		return -EFAULT;
	}

	/*
	 * We have sanitized the received ACK.
	 * Push head index by acked buffer count (true_ack_count)
	 */
	true_ack_count = ack_last_seqnum - head_seqnum + 1;
	priv->ipc_buf.queue_size -= true_ack_count;
	priv->ipc_buf.head = (priv->ipc_buf.head + true_ack_count) %
			     (priv->ipc_buf.tx_buffers_total);

	wake_up(&priv->tx_buffer_wait);
	mutex_unlock(&priv->ipc_buf.lock);
	del_timer_sync(&priv->tx_timeout_timer);
	complete(&priv->tx_complete);

	return 0;
}

int tinysys_reset_consumer_kfifo(struct platform_device *pdev, u8 dest)
{
	struct tinysys_ipc_priv *priv = platform_get_drvdata(pdev);

	if (dest >= IPC_CONSUMER_MAX) {
		dev_err(&priv->pdev->dev,
			"%s():%d recv invalid consumer type=%d\n", __func__,
			__LINE__, dest);

		return -EINVAL;
	}

	mutex_lock(&priv->ipc_buf.lock);
	kfifo_reset(&priv->recv_fifo[dest]);
	reinit_completion(&priv->rx_data_wait_complete[dest]);
	mutex_unlock(&priv->ipc_buf.lock);

	return 0;
}

static int tinysys_ipc_recv_data(struct tinysys_ipc_priv *priv,
				 struct tinysys_ipc_ctrl_msg *ctrl_msg)
{
	int ret;
	u8 head, count;
	u16 payload_len;
	struct tinysys_ipc_buf_header *buf;
	struct tinysys_ipc_ctrl_msg msg_ack;
	const int mboxes = DIV_ROUND_UP(sizeof(msg_ack), MBOX_SLOT_SIZE);
	int consumer_id = 0;
	u32 consumer_needs_wakeup[IPC_CONSUMER_MAX] = { 0 };
	u32 wake_up_count = 0;
	struct tinysys_ipc_fifo_header fifo_hdr;

	if (ctrl_msg->count == 0) {
		dev_err(&priv->pdev->dev,
			"%s():%d recv invalid data packet. ctrl_msg->count=%d\n",
			__func__, __LINE__, ctrl_msg->count);

		return -EINVAL;
	}

	dev_dbg(&priv->pdev->dev,
		"received data head=%hhu queue_size=%hhu ack count=%hhu\n",
		priv->ipc_buf.head, priv->ipc_buf.queue_size, ctrl_msg->count);

	msg_ack.type = TINYSYS_IPC_CTRL_MSG_TYPE_ACK;
	head = msg_ack.head = ctrl_msg->head;
	count = msg_ack.count = ctrl_msg->count;
	msg_ack.seqnum = ctrl_msg->seqnum;

redo:
	do {
		buf = (struct tinysys_ipc_buf_header *)
			(priv->mem_region_rx + head * TINYSYS_IPC_SLOT_SIZE);

		payload_len = le16_to_cpu(buf->payload_len);

		/*
		 * Get consumer ID. This will be used to wake up the correct
		 * consumer thread.
		 */
		consumer_id = buf->type;
		if (consumer_id >= IPC_CONSUMER_MAX) {
			dev_err(&priv->pdev->dev,
				"%s():%d recv invalid consumer type=%d\n",
				__func__, __LINE__, consumer_id);
			TINYSYS_IPC_DEBUG_STAT_INC(
				priv->debugfs.packet_type_errors, 1);

			return -EINVAL;
		}

		/*
		 * We must ensure payload_len is smaller
		 * than TINYSYS_IPC_MAX_PAYLOAD_SIZE
		 */
		if (payload_len > TINYSYS_IPC_MAX_PAYLOAD_SIZE) {
			dev_err(&priv->pdev->dev,
				"%s():%d recv invalid payload size head=%hhu seqnum=%hhu payload_len=%u\n",
				__func__, __LINE__, head, buf->seqnum,
				payload_len);
			TINYSYS_IPC_DEBUG_STAT_INC(
				priv->debugfs.payload_length_errors, 1);

			return -EINVAL;
		}

		dev_dbg(&priv->pdev->dev,
			"recv data head=%hhu seqnum=%hhu kfifo_len=%d\n", head,
			buf->seqnum, kfifo_len(&priv->recv_fifo[consumer_id]));

		/* Prepare the fifo_hdr */
		fifo_hdr.signature = TINYSYS_IPC_FIFO_HEADER_SIGNATURE;
		fifo_hdr.payload_size = payload_len;

		mutex_lock(&priv->ipc_buf.lock);

		if (priv->ipc_buf.rx_seqnum_next != buf->seqnum) {
			dev_err(&priv->pdev->dev,
				"%s():%d unexpected seqnum=%hhu expected=%hhu\n",
				__func__, __LINE__, buf->seqnum,
				priv->ipc_buf.rx_seqnum_next);
			TINYSYS_IPC_DEBUG_STAT_INC(
				priv->debugfs.unexpected_seqnum_errors, 1);
		}

		priv->ipc_buf.rx_seqnum_next = buf->seqnum + 1;

		/* Is there enough space for header + payload? */
		if ((payload_len + sizeof(fifo_hdr)) >
		    kfifo_avail(&priv->recv_fifo[consumer_id])) {
			/*
			 * No, there isn't. This is an error, return without copying
			 * anything
			 */
			mutex_unlock(&priv->ipc_buf.lock);
			dev_err(&priv->pdev->dev,
				"%s():%d Error: No Space. Attempting to copy %d bytes. FIFO only has %d bytes available\n",
				__func__, __LINE__,
				payload_len + sizeof(fifo_hdr),
				kfifo_avail(&priv->recv_fifo[consumer_id]));
			TINYSYS_IPC_DEBUG_STAT_INC(
				priv->debugfs.kfifo_space_errors, 1);
			return -EINVAL;
		}

		/* Copy exactly as many bytes you need, header has information. */

		/* Copy the header */
		kfifo_in(&priv->recv_fifo[consumer_id], &fifo_hdr,
			 sizeof(fifo_hdr));

		/* Copy payload data */
		kfifo_in(&priv->recv_fifo[consumer_id], &buf->payload,
			 payload_len);
		mutex_unlock(&priv->ipc_buf.lock);

		/* No errors encountered, increment the wake up count */
		++consumer_needs_wakeup[consumer_id];

		if (count > 0)
			count--;
		head++;
	} while (count > 0 && head < priv->ipc_buf.rx_buffers_total);

	if (count > 0) {
		head = 0;
		goto redo;
	}

	dev_dbg(&priv->pdev->dev, "%s():%d Sending ACK Msg\n", __func__,
		__LINE__);

	ret = mtk_ipi_send(&scp_ipidev, IPI_OUT_TINYSYS_IPC, 0, &msg_ack,
			   mboxes, IPI_SEND_WAIT_TIMEOUT_MSECS);

	if (ret) {
		dev_err(&priv->pdev->dev,
			"%s():%d mtk_ipi_send() ack head=%hhu count=%hhu failed ret=%d\n",
			__func__, __LINE__, msg_ack.head, msg_ack.count, ret);
	} else {
		dev_dbg(&priv->pdev->dev,
			"mtk_ipi_send() ack head=%hhu count=%hhu succeeded ret=%d\n",
			msg_ack.head, msg_ack.count, ret);

		/*
		 * Wake up any threads waiting to consume received data,
		 * by calling complete() on rx_data_wait_complete
		 */
		for (consumer_id = 0; consumer_id < IPC_CONSUMER_MAX;
		     ++consumer_id) {
			for (wake_up_count = 0;
			     wake_up_count < consumer_needs_wakeup[consumer_id];
			     ++wake_up_count)
				complete(&priv->rx_data_wait_complete
						  [consumer_id]);
		}
	}

	return ret;
}

static int tinysys_ipc_recv_one(struct tinysys_ipc_priv *priv,
				struct tinysys_ipc_ctrl_msg *ctrl_msg)
{
	dev_dbg(&priv->pdev->dev, "%s() recv type=%d head=%hhu count=%hhu\n",
		__func__, ctrl_msg->type, ctrl_msg->head, ctrl_msg->count);

	if (ctrl_msg->type == TINYSYS_IPC_CTRL_MSG_TYPE_ACK)
		return tinysys_ipc_recv_ack(priv, ctrl_msg);
	else if (ctrl_msg->type == TINYSYS_IPC_CTRL_MSG_TYPE_DATA)
		return tinysys_ipc_recv_data(priv, ctrl_msg);

	return -EINVAL;
}

static void tinysys_ipc_recv_work(struct kthread_work *work)
{
	int ret;
	unsigned long flags;
	struct tinysys_ipc_priv *priv;
	struct tinysys_ipc_ctrl_msg_entry *ctrl_msg_entry;

	priv = container_of(work, struct tinysys_ipc_priv, recv_work);

	spin_lock_irqsave(&priv->msg_recv_pending_lock, flags);
	while (!list_empty(&priv->msg_recv_pending)) {
		ctrl_msg_entry =
		    list_first_entry(&priv->msg_recv_pending,
				     struct tinysys_ipc_ctrl_msg_entry, entry);
		list_del(&ctrl_msg_entry->entry);
		spin_unlock_irqrestore(&priv->msg_recv_pending_lock, flags);

		/* Consume control messages in the order of receiption */
		ret = tinysys_ipc_recv_one(priv, &ctrl_msg_entry->ctrl_msg);
		kfree(ctrl_msg_entry);

		spin_lock_irqsave(&priv->msg_recv_pending_lock, flags);
	}
	spin_unlock_irqrestore(&priv->msg_recv_pending_lock, flags);
}

static int tinysys_ipc_init_kworker(struct platform_device *pdev)
{
	int ret;
	struct tinysys_ipc_priv *priv = platform_get_drvdata(pdev);
	struct sched_param sched_param = { .sched_priority = MAX_RT_PRIO - 1 };

	priv->xmit_kworker = kthread_create_worker(0, "tinysys_ipc_xmit_work");
	if (IS_ERR(priv->xmit_kworker))
		return PTR_ERR(priv->xmit_kworker);

	kthread_init_work(&priv->xmit_work, tinysys_ipc_xmit_work);

	ret = sched_setscheduler(priv->xmit_kworker->task, SCHED_RR,
				 &sched_param);
	if (ret) {
		kthread_destroy_worker(priv->xmit_kworker);
		dev_err(&pdev->dev, "sched_setscheduler failed ret=%d\n", ret);
		return ret;
	}
	priv->recv_kworker = kthread_create_worker(0, "tinysys_ipc_recv_work");
	if (IS_ERR(priv->recv_kworker))
		return PTR_ERR(priv->recv_kworker);

	kthread_init_work(&priv->recv_work, tinysys_ipc_recv_work);

	ret = sched_setscheduler(priv->recv_kworker->task, SCHED_RR,
				 &sched_param);
	if (ret) {
		kthread_destroy_worker(priv->recv_kworker);
		dev_err(&pdev->dev, "sched_setscheduler failed ret=%d\n", ret);
		return ret;
	}

	return 0;
}

int tinysys_ipc_queue_buf(struct platform_device *pdev, u8 dest,
			  const char *buffer, size_t len)
{
	int timeout;
	DEFINE_WAIT(wait);
	struct tinysys_ipc_priv *priv = platform_get_drvdata(pdev);
	struct tinysys_ipc_buf_header *header;

	if (len > TINYSYS_IPC_MAX_PAYLOAD_SIZE) {
		dev_err(&pdev->dev, "%s():%d Invalid Len=%d\n", __func__,
			__LINE__, len);
		TINYSYS_IPC_DEBUG_STAT_INC(priv->debugfs.payload_length_errors,
					   1);
		return -EINVAL;
	}

	mutex_lock(&priv->ipc_buf.lock);

restart:
	if (priv->ipc_buf.queue_size < priv->ipc_buf.tx_buffers_total) {
		priv->ipc_buf.queue_size++;
	} else {
		/* wait for buffer ready */
		prepare_to_wait(&priv->tx_buffer_wait, &wait,
				TASK_INTERRUPTIBLE);
		mutex_unlock(&priv->ipc_buf.lock);

		timeout = schedule_timeout(HZ * 5);

		mutex_lock(&priv->ipc_buf.lock);
		finish_wait(&priv->tx_buffer_wait, &wait);

		if (!timeout) {
			dev_err(&pdev->dev, "%s():%d buffer wait timeout\n",
				__func__, __LINE__);
			mutex_unlock(&priv->ipc_buf.lock);
			TINYSYS_IPC_DEBUG_STAT_INC(
				priv->debugfs.tx_buffer_wait_timeouts, 1);
			return -EBUSY;
		}

		dev_dbg(&pdev->dev, "buffer ready, queue_size=%hhu\n",
			priv->ipc_buf.queue_size);
		goto restart;
	}

	header = (struct tinysys_ipc_buf_header *)
		     (priv->mem_region_tx +
		      TINYSYS_IPC_SLOT_SIZE * priv->ipc_buf.next);
	header->magic = cpu_to_le32(TINYSYS_IPC_MAGIC);
	header->payload_len = cpu_to_le16(len);
	header->seqnum = priv->ipc_buf.tx_seqnum_next++;
	header->type = dest;
	priv->jiffies_list[priv->ipc_buf.next] = jiffies;
	memcpy(&header->payload, buffer, len);

	if (priv->ipc_buf.next < priv->ipc_buf.tx_buffers_total - 1)
		priv->ipc_buf.next++;
	else
		priv->ipc_buf.next = 0;

	dev_dbg(&pdev->dev,
		"head=%hhu next=%hhu queue_size=%hhu tx_buffers_total=%hhu\n",
		priv->ipc_buf.head, priv->ipc_buf.next,
		priv->ipc_buf.queue_size, priv->ipc_buf.tx_buffers_total);

	mutex_unlock(&priv->ipc_buf.lock);

	kthread_queue_work(priv->xmit_kworker, &priv->xmit_work);

	return 0;
}
EXPORT_SYMBOL(tinysys_ipc_queue_buf);

struct tinysys_ipc_cdev_priv {
	u8 minor;
	struct tinysys_ipc_priv *priv;
};

static int tinysys_ipc_open(struct inode *inode, struct file *file)
{
	struct tinysys_ipc_cdev_priv *data;

	data = kmalloc(sizeof(*data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	data->minor = iminor(inode) % IPC_CONSUMER_MAX;
	data->priv = container_of(inode->i_cdev, struct tinysys_ipc_priv, cdev);

	file->private_data = data;

	return 0;
}

static int tinysys_ipc_close(struct inode *inode, struct file *file)
{
	struct tinysys_ipc_cdev_priv *data = file->private_data;

	kfree(data);

	return 0;
}

static int tinysys_check_permissions(struct tinysys_ipc_priv *priv,
				     enum consumer_ops_type ops_type,
				     int consumer_id)
{
	const struct tinysys_ipc_client_desc *client_desc_ptr = NULL;
	const bool *supported_ops_ptr = NULL;

	/* Out of bounds? */
	if (consumer_id >= IPC_CONSUMER_MAX) {
		dev_err(&priv->pdev->dev, "%s(): Invalid Consumer ID %d\n",
			__func__, consumer_id);
		TINYSYS_IPC_DEBUG_STAT_INC(priv->debugfs.packet_type_errors, 1);
		return -EFAULT;
	}

	/* Use the right tinysys_ipc_client_desc */
	client_desc_ptr = ipc_clients[consumer_id];

	/* Defensive check to ensure array ordering is valid */
	if (WARN(client_desc_ptr->consumer_id != consumer_id,
		 "%s(): Invalid ipc_clients array for client id=%d\n", __func__,
		 consumer_id)) {
		TINYSYS_IPC_DEBUG_STAT_INC(priv->debugfs.packet_type_errors, 1);
		return -EFAULT;
	}

	switch (ops_type) {
	case CONSUMER_OPS_TYPE_RW_FOPS:
		supported_ops_ptr = &client_desc_ptr->rw_fops_support;
		break;
	case CONSUMER_OPS_TYPE_EXPORTED_API_READ:
		supported_ops_ptr = &client_desc_ptr->exported_api_read_support;
		break;
	default:
		dev_err(&priv->pdev->dev, "%s(): Invalid ops_type=%d\n",
			__func__, ops_type);
		TINYSYS_IPC_DEBUG_STAT_INC(priv->debugfs.packet_type_errors, 1);
		return -EFAULT;
	};

	if (!(*supported_ops_ptr)) {
		dev_err(&priv->pdev->dev,
			"%s(): Consumer=%d doesn't support Ops=%d\n",
			__func__, consumer_id, ops_type);
		return -EPERM;
	}

	return 0;
}

/**
 * @brief Helper API to consume data from the KFIFO
 *
 * @param pdev        - the platform dev
 *
 * @param ops_type    - CONSUMER_OPS_TYPE_RW_FOPS or
 * CONSUMER_OPS_TYPE_EXPORTED_API_READ
 *
 * @param consumer_id - "IPC_CONSUMER_LED_CONTROLLER" or
 * "IPC_CONSUMER_PSEUDO_I2C_DRIVER"
 *
 * @param buffer      - user or kernel buffer
 *
 * @param buffer_size - incoming buffer size
 *
 * @return int        - non-zero number of bytes (success) or "-ve" errno
 */
static int __consume_data_from_kfifo(struct platform_device *pdev,
			      enum consumer_ops_type ops_type, int consumer_id,
			      char *buffer, size_t buffer_size)
{
	int ret;
	struct tinysys_ipc_priv *priv = platform_get_drvdata(pdev);
	size_t fifo_msg_len = 0;
	struct tinysys_ipc_fifo_header fifo_hdr;
	int copied = 0;

	if (ops_type >= CONSUMER_OPS_TYPE_MAX) {
		dev_err(&priv->pdev->dev,
			"%s(): Error. Invalid invalid ops_type=%d\n", __func__,
			ops_type);
		TINYSYS_IPC_DEBUG_STAT_INC(
			priv->debugfs.invalid_ops_type_errors, 1);
		return -EINVAL;
	}

	/* Is incoming buffer large enough? */
	if (buffer_size < TINYSYS_IPC_MAX_PAYLOAD_SIZE) {
		dev_err(&priv->pdev->dev,
			"%s(): Error. Invalid buffer_size=%d\n", __func__,
			buffer_size);
		TINYSYS_IPC_DEBUG_STAT_INC(priv->debugfs.payload_length_errors,
					   1);
		return -EINVAL;
	}

	/*
	 * Wait for the completion
	 * Use _interruptible variant so stuff like shutdown can kill you
	 */

	ret = wait_for_completion_interruptible(
		&priv->rx_data_wait_complete[consumer_id]);
	if (ret == -ERESTARTSYS) {
		/* Killed by Signal */
		dev_err(&priv->pdev->dev,
			"%s(): Error. wait_for_completion_interruptible Killed By Signal\n",
			__func__);
		TINYSYS_IPC_DEBUG_STAT_INC(
			priv->debugfs.interrupted_by_a_signal, 1);
		return -ERESTARTSYS;
	} else {
		dev_dbg(&priv->pdev->dev, "%s(): read buffer ready\n",
			__func__);
	}

	mutex_lock(&priv->ipc_buf.lock);
	fifo_msg_len = kfifo_len(&priv->recv_fifo[consumer_id]);

	/*
	 * Is there enough data in the KFIFO?
	 * At the very least, we expect the fifo_hdr
	 * plus at least one byte of data.
	 * Otherwise, the kfifo data is invalid
	 */
	if (fifo_msg_len <= sizeof(fifo_hdr)) {
		ret = -EFAULT;
		dev_err(&priv->pdev->dev,
			"%s(): Error. kfifo_len %d is < %d\n\n", __func__,
			fifo_msg_len, sizeof(fifo_hdr));
		TINYSYS_IPC_DEBUG_STAT_INC(priv->debugfs.kfifo_length_error, 1);
		goto release_mutex;
	}

	/* First, read out the header */
	ret = kfifo_out(&priv->recv_fifo[consumer_id], &fifo_hdr,
			sizeof(fifo_hdr));
	if (ret != sizeof(fifo_hdr)) {
		dev_err(&priv->pdev->dev,
			"%s(): Error. kfifo_out failed to read header, read only %d bytes\n",
			__func__, ret);
		ret = -EFAULT;
		TINYSYS_IPC_DEBUG_STAT_INC(priv->debugfs.kfifo_hdr_read_errors,
					   1);
		goto release_mutex;
	}

	/* Confirm header signature */
	if (fifo_hdr.signature != TINYSYS_IPC_FIFO_HEADER_SIGNATURE) {
		dev_err(&priv->pdev->dev,
			"%s(): Error. fifo_hdr.signature invalid, got 0x%x\n",
			__func__, fifo_hdr.signature);
		ret = -EFAULT;
		TINYSYS_IPC_DEBUG_STAT_INC(priv->debugfs.kfifo_hdr_sig_errors,
					   1);
		goto release_mutex;
	}

	/* Confirm header payload size is < buffer_size */
	if (fifo_hdr.payload_size > buffer_size) {
		dev_err(&priv->pdev->dev,
			"%s(): Error. fifo_hdr.payload_size (%d) > buffer_size (%d)\n",
			__func__, fifo_hdr.payload_size, buffer_size);
		ret = -EFAULT;
		TINYSYS_IPC_DEBUG_STAT_INC(
			priv->debugfs.kfifo_read_buffer_size_errors, 1);
		goto release_mutex;
	}

	/*
	 * Finally, read out fifo_hdr.payload_size bytes back to caller.
	 * Note that the caller may be user-space (CONSUMER_OPS_TYPE_RW_FOPS),
	 * or another kernel module (CONSUMER_OPS_TYPE_EXPORTED_API_READ).
	 * Use the appropriate method to consume kfifo data.
	 */
	switch (ops_type) {
	case CONSUMER_OPS_TYPE_RW_FOPS:
		/* Read out fifo_hdr.payload_size bytes back to userspace */
		ret = kfifo_to_user(&priv->recv_fifo[consumer_id], buffer,
				    fifo_hdr.payload_size, &copied);

		if (ret || (copied != fifo_hdr.payload_size)) {
			/* KFIFO To User Failed */
			dev_err(&priv->pdev->dev,
				"%s(): Error. kfifo_to_user failed, ret=%d copied=%d\n",
				__func__, ret, copied);
			ret = -EFAULT;
			TINYSYS_IPC_DEBUG_STAT_INC(
				priv->debugfs.kfifo_to_user_errors, 1);
			goto release_mutex;
		} else {
			ret = fifo_hdr.payload_size;
		}
		break;

	case CONSUMER_OPS_TYPE_EXPORTED_API_READ:
		/* Read out fifo_hdr.payload_size bytes back to caller */
		ret = kfifo_out(&priv->recv_fifo[consumer_id], buffer,
				fifo_hdr.payload_size);

		if (ret != fifo_hdr.payload_size) {
			/*
			 * Didn't read exactly fifo_hdr.payload_size bytes.
			 * This is an error
			 */
			dev_err(&priv->pdev->dev,
				"%s(): Error. kfifo_out failed, read only %d bytes. Expected %d\n",
				__func__, ret, fifo_hdr.payload_size);
			TINYSYS_IPC_DEBUG_STAT_INC(
				priv->debugfs.kfifo_read_failed, 1);
			ret = -EFAULT;
			goto release_mutex;
		} else {
			ret = fifo_hdr.payload_size;
		}
		break;

	default:
		/* Shouldn't come here */
		dev_err(&priv->pdev->dev,
			"%s(): Error. Invalid invalid ops_type=%d\n", __func__,
			ops_type);
		ret = -EINVAL;
		break;
	}

release_mutex:
	mutex_unlock(&priv->ipc_buf.lock);
	dev_dbg(&priv->pdev->dev, "%s(): ret=%d\n", __func__, ret);

	return ret;
}

int tinysys_ipc_read_by_consumer(struct platform_device *pdev, u8 dest,
				 char *buffer, size_t buffer_size)
{
	int ret;
	struct tinysys_ipc_priv *priv = platform_get_drvdata(pdev);

	ret = tinysys_check_permissions(
		priv, CONSUMER_OPS_TYPE_EXPORTED_API_READ, dest);

	if (!ret)
		ret = __consume_data_from_kfifo(
			pdev, CONSUMER_OPS_TYPE_EXPORTED_API_READ, dest, buffer,
			buffer_size);

	return ret;
}
EXPORT_SYMBOL(tinysys_ipc_read_by_consumer);

ssize_t tinysys_ipc_read(struct file *file, char __user *buf, size_t len,
			 loff_t *ppos)
{
	int ret;
	struct tinysys_ipc_priv *priv;
	struct tinysys_ipc_cdev_priv *cdev_priv;
	int consumer_id = 0;

	cdev_priv = file->private_data;
	priv = cdev_priv->priv;
	consumer_id = cdev_priv->minor;

	if (*ppos != 0) {
		dev_err(&priv->pdev->dev,
			"%s(): Error. Invalid Offset (%lld), only 0 supported\n",
			__func__, *ppos);
		TINYSYS_IPC_DEBUG_STAT_INC(
			priv->debugfs.invalid_rw_offset_errors, 1);
		return -EINVAL;
	}

	ret = tinysys_check_permissions(priv, CONSUMER_OPS_TYPE_RW_FOPS,
					consumer_id);

	if (!ret) {
		ret = __consume_data_from_kfifo(priv->pdev,
						CONSUMER_OPS_TYPE_RW_FOPS,
						consumer_id, buf, len);
		/*
		 * A +ve value indicates success.
		 * Set ret = len to indicate to caller that
		 * all available data has been copied.
		 */
		if (ret > 0)
			ret = len;
	}

	return ret;
}

static ssize_t tinysys_ipc_write(struct file *file, const char __user *ubuf,
				 size_t count, loff_t *ppos)
{
	int ret;
	u8 *buf;
	struct platform_device *pdev;
	struct tinysys_ipc_cdev_priv *cdev_priv;
	struct tinysys_ipc_priv *priv;
	int consumer_id = 0;

	cdev_priv = file->private_data;
	priv = cdev_priv->priv;
	pdev = priv->pdev;
	consumer_id = cdev_priv->minor;

	if (*ppos != 0) {
		dev_err(&priv->pdev->dev,
			"%s(): Error. Invalid Offset (%lld), only 0 supported\n",
			__func__, *ppos);
		TINYSYS_IPC_DEBUG_STAT_INC(
			priv->debugfs.invalid_rw_offset_errors, 1);
		return -EINVAL;
	}

	if ((ret = tinysys_check_permissions(priv, CONSUMER_OPS_TYPE_RW_FOPS,
					     consumer_id)))
		return ret;

	buf = kmalloc(count, GFP_KERNEL);
	if (!buf) {
		dev_err(&pdev->dev, "%s():%d failed to kmalloc\n", __func__,
			__LINE__);
		TINYSYS_IPC_DEBUG_STAT_INC(priv->debugfs.kmalloc_errors, 1);
		return -ENOMEM;
	}

	if (copy_from_user(buf, ubuf, count)) {
		kfree(buf);
		dev_err(&pdev->dev, "%s():%d failed to copy_from_user\n",
			__func__, __LINE__);
		TINYSYS_IPC_DEBUG_STAT_INC(priv->debugfs.copy_from_user_errors,
					   1);
		return -EFAULT;
	}

	ret = tinysys_ipc_queue_buf(pdev, consumer_id, buf, count);
	if (!ret)
		ret = count;
	else
		dev_err(&pdev->dev, "%s():%d failed to enqueue a buf ret=%d\n",
			__func__, __LINE__, ret);

	kfree(buf);

	return ret;
}

static const struct file_operations tinysys_ipc_fops = {
	.owner		= THIS_MODULE,
	.open		= tinysys_ipc_open,
	.release	= tinysys_ipc_close,
	.read		= tinysys_ipc_read,
	.write		= tinysys_ipc_write,
};

static int tinysys_ipc_init_misc(struct platform_device *pdev)
{
	struct tinysys_ipc_priv *priv = platform_get_drvdata(pdev);
	struct device *dev;
	int i, j, err;

	cdev_init(&priv->cdev, &tinysys_ipc_fops);
	priv->cdev.owner = THIS_MODULE;

	err = cdev_add(&priv->cdev, MKDEV(tinysys_ipc_major, 0),
		       IPC_CONSUMER_MAX);
	if (err) {
		dev_err(&priv->pdev->dev, "Failed to add cdev ret=%d\n", err);
		return err;
	}

	for (i = 0; i < IPC_CONSUMER_MAX; ++i) {
		dev = device_create(tinysys_ipc_class, &pdev->dev,
				    MKDEV(tinysys_ipc_major, i), NULL,
				    "tinysys_ipc_%d", i);
		if (IS_ERR(dev)) {
			/* Destroy any created devices */
			for (j = 0; j < i; ++j)
				device_destroy(tinysys_ipc_class,
					       MKDEV(tinysys_ipc_major, j));

			err = PTR_ERR(dev);
			dev_err(&priv->pdev->dev,
				"Failed to create device ret=%d\n", err);
			return err;
		}
	}

	dev_info(&pdev->dev, "Registered char devices\n");

	return 0;
}

static int tinysys_ipc_probe(struct platform_device *pdev)
{
	int ret;
	struct resource res_tx, res_rx;
	struct device_node *node_tx, *node_rx;
	struct tinysys_ipc_priv *priv;
	int consumer_id = 0, j;

	priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	node_rx = of_parse_phandle(pdev->dev.of_node, "memory-region-rx", 0);
	if (!node_rx) {
		dev_err(&pdev->dev, "no memory-region-rx specified\n");
		return -EINVAL;
	}

	node_tx = of_parse_phandle(pdev->dev.of_node, "memory-region-tx", 0);
	if (!node_tx) {
		dev_err(&pdev->dev, "no memory-region-tx specified\n");
		return -EINVAL;
	}

	ret = of_address_to_resource(node_rx, 0, &res_rx);
	if (ret)
		goto err;

	ret = of_address_to_resource(node_tx, 0, &res_tx);
	if (ret)
		goto err;

	platform_set_drvdata(pdev, priv);
	priv->pdev = pdev;

	ret = tinysys_ipc_mtk_ipi_init(pdev);
	if (ret) {
		/* Wait for mtk_scp_tinysys_ipi_init() completes */
		ret = -EPROBE_DEFER;
		goto err;
	}

	INIT_LIST_HEAD(&priv->msg_recv_pending);

	priv->mem_phys_rx = res_rx.start;
	priv->mem_size_rx = resource_size(&res_rx);
	priv->mem_region_rx =
		devm_ioremap_nocache(&pdev->dev,
				     priv->mem_phys_rx, priv->mem_size_rx);
	priv->ipc_buf.rx_buffers_total = priv->mem_size_rx /
					 TINYSYS_IPC_SLOT_SIZE;

	priv->mem_phys_tx = res_tx.start;
	priv->mem_size_tx = resource_size(&res_tx);
	priv->mem_region_tx =
		devm_ioremap_nocache(&pdev->dev,
				     priv->mem_phys_tx, priv->mem_size_tx);
	priv->ipc_buf.tx_buffers_total = priv->mem_size_tx /
					 TINYSYS_IPC_SLOT_SIZE;

	/*
	 * If this doesn't hold, all of our seqnum sanitizing logic
	 * will break.
	 */
	if (priv->ipc_buf.tx_buffers_total > U8_MAX) {
		dev_err(&pdev->dev,
			"Error. tx_buffers_total(%d) > U8_MAX(%d)\n",
			priv->ipc_buf.tx_buffers_total, U8_MAX);
		return -EINVAL;
	}

	mutex_init(&priv->ipc_buf.lock);

	spin_lock_init(&priv->msg_recv_pending_lock);

	init_completion(&priv->tx_complete);
	complete(&priv->tx_complete);

	init_waitqueue_head(&priv->tx_buffer_wait);

	/* Initialize completions */
	for (consumer_id = 0; consumer_id < IPC_CONSUMER_MAX; ++consumer_id)
		init_completion(&priv->rx_data_wait_complete[consumer_id]);

	ret = tinysys_ipc_init_kworker(pdev);
	if (ret)
		goto err;

	for (consumer_id = 0; consumer_id < IPC_CONSUMER_MAX; ++consumer_id) {
		ret = kfifo_alloc(&priv->recv_fifo[consumer_id],
				  TINYSYS_IPC_READ_FIFO_ENTRY_SIZE *
					  TINYSYS_IPC_READ_FIFO_SIZE,
				  GFP_KERNEL);
		if (ret) {
			for (j = 0; j < consumer_id; ++j)
				kfifo_free(&priv->recv_fifo[j]);
			goto err_destroy_kworker;
		}
	}

	/* Init array to hold the per-packet jiffies */
	priv->jiffies_list =
		kmalloc(sizeof(unsigned long) * priv->ipc_buf.tx_buffers_total,
			GFP_ATOMIC);
	if (!priv->jiffies_list) {
		dev_err(&pdev->dev, "Failed to kmalloc jiffies_list\n");
		goto err_free_kfifo;
	}

	ret = tinysys_ipc_init_misc(pdev);
	if (ret)
		goto err_free_jiffies_list;

	if (tinysys_ipc_setup_debugfs(priv))
		dev_err(&pdev->dev, "Failed to create debugfs directory\n");
	else
		tinysys_ipc_zero_debug_stats(priv);

	timer_setup(&priv->tx_timeout_timer,
		    tinysys_ipc_tx_timeout_timer_callback, 0);

	dev_info(&pdev->dev,
		 "probed successfully mem_size_tx=%u tx_buffers_total=%hhu mem_size_rx=%u ret=%d\n",
		 priv->mem_size_tx, priv->ipc_buf.tx_buffers_total,
		 priv->mem_size_rx, ret);

	priv->tinysys_ipc_initialized = true;
	return 0;

err_free_jiffies_list:
	kfree(priv->jiffies_list);

err_free_kfifo:
	for (consumer_id = 0; consumer_id < IPC_CONSUMER_MAX; ++consumer_id)
		kfifo_free(&priv->recv_fifo[consumer_id]);

err_destroy_kworker:
	kthread_destroy_worker(priv->xmit_kworker);
	kthread_destroy_worker(priv->recv_kworker);

err:
	dev_warn(&pdev->dev, "probed unsuccessfully ret=%d", ret);

	return ret;
}

static int tinysys_ipc_remove(struct platform_device *pdev)
{
	int minor;
	struct tinysys_ipc_priv *priv = platform_get_drvdata(pdev);
	int consumer_id;

	for (minor = 0; minor < IPC_CONSUMER_MAX; minor++)
		device_destroy(tinysys_ipc_class,
			       MKDEV(tinysys_ipc_major, minor));

	cdev_del(&priv->cdev);

	kthread_cancel_work_sync(&priv->xmit_work);
	kthread_destroy_worker(priv->xmit_kworker);

	kthread_cancel_work_sync(&priv->recv_work);
	kthread_destroy_worker(priv->recv_kworker);

	del_timer_sync(&priv->tx_timeout_timer);

	for (consumer_id = 0; consumer_id < IPC_CONSUMER_MAX; ++consumer_id)
		kfifo_free(&priv->recv_fifo[consumer_id]);

	mutex_destroy(&priv->ipc_buf.lock);

	tinysys_ipc_teardown_debugfs(priv);

	priv->tinysys_ipc_initialized = false;
	return 0;
}

static const struct of_device_id tinysys_ipc_of_match[] = {
	{ .compatible = "amazon,mt8519-tinysys-ipc", .data = NULL },
	{}
};
MODULE_DEVICE_TABLE(of, tinysys_ipc_of_match);

static struct platform_driver tinysys_ipc_driver = {
	.probe = tinysys_ipc_probe,
	.remove = tinysys_ipc_remove,
	.driver = {
		.name = "tinysys_ipc",
		.of_match_table = of_match_ptr(tinysys_ipc_of_match),
	},
};

static int __init tinysys_ipc_init(void)
{
	dev_t dev;
	int ret = 0;

	tinysys_ipc_class = class_create(THIS_MODULE, "tinysys_ipc");
	if (IS_ERR(tinysys_ipc_class)) {
		ret = PTR_ERR(tinysys_ipc_class);
		goto err;
	}

	ret = alloc_chrdev_region(&dev, 0, IPC_CONSUMER_MAX, "tinysys_ipc");
	if (ret)
		goto class_destroy;

	tinysys_ipc_major = MAJOR(dev);

	ret = platform_driver_register(&tinysys_ipc_driver);
	if (ret)
		goto class_destroy;

	return 0;

class_destroy:
	class_destroy(tinysys_ipc_class);

err:
	pr_err("%s failed ret=%d\n", __func__, ret);

	return ret;
}

static void __exit tinysys_ipc_exit(void)
{
	unregister_chrdev_region(MKDEV(tinysys_ipc_major, 0),
				 IPC_CONSUMER_MAX);
	class_destroy(tinysys_ipc_class);
}

module_init(tinysys_ipc_init);
module_exit(tinysys_ipc_exit);

MODULE_LICENSE("GPL v2");
