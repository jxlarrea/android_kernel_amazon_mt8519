// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2022 Amazon.com Inc.
 */

#include <linux/i2c.h>
#include <linux/init.h>
#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/device.h>
#include <linux/module.h>
#include <linux/debugfs.h>
#include <linux/of_device.h>
#include <linux/completion.h>
#include <linux/platform_device.h>
#include <linux/soc/mediatek/tinysys_ipc.h>
#include <linux/soc/mediatek/tinysys_pseudo_i2c.h>

#ifdef CONFIG_DEBUG_FS
#define PSEUDO_I2C_DEBUG_STAT_INC(X, N)                                        \
	do {                                                                   \
		(X) += (N);                                                    \
	} while (0)
#else
#define PSEUDO_I2C_DEBUG_STAT_INC(X, N)                                        \
	do {                                                                   \
	} while (0)
#endif

struct tinysys_ipi_i2c_platdata {
	const struct i2c_adapter_quirks *quirks;
};

struct i2c_ipi_msg_t {
	uint16_t magic;
	uint32_t msg_id;
	uint32_t executionStatus;
	uint16_t i2c_ipi_mode;
	uint8_t bus_num;
	uint8_t device_addr;
	uint32_t speed_hz;
	uint16_t write_len;
	uint16_t read_len;
	uint8_t write_buffer[I2C_BUF_SIZE];
	uint8_t read_buffer[I2C_BUF_SIZE];
	void *data;
} __packed;

struct tinysys_ipi_i2c {
	struct i2c_adapter adap;
	struct device *dev;
	unsigned int speed_hz;
	const struct tinysys_ipi_i2c_platdata *pdata;
	struct i2c_ipi_msg_t ipi_msg;
	struct mutex ipi_mutex;
	struct platform_device *tinysys_ipc_pdev;
#ifdef CONFIG_DEBUG_FS
	struct dentry *debugfs_dentry;
	struct pseudo_i2c_debugfs debugfs;
#endif
};

u8 rx_msg[TINYSYS_IPC_MAX_PAYLOAD_SIZE];
static uint32_t msg_counter = 0;

static const struct i2c_adapter_quirks ipi_quirks = {
	.flags = I2C_AQ_COMB_WRITE_THEN_READ,
	.max_num_msgs = 16,
	.max_write_len = I2C_BUF_SIZE,
	.max_read_len = I2C_BUF_SIZE,
	.max_comb_1st_msg_len = I2C_BUF_SIZE,
	.max_comb_2nd_msg_len = I2C_BUF_SIZE,
};

static const struct tinysys_ipi_i2c_platdata ipi_pdata = {
	.quirks = &ipi_quirks,
};

static const struct of_device_id tinysys_ipi_i2c_of_match[] = {
	{ .compatible = "amazon,tinysys-pseudo-i2c", .data = &ipi_pdata },
	{}
};

#ifdef CONFIG_DEBUG_FS
static void pseudo_i2c_zero_debug_stats(struct tinysys_ipi_i2c *i2c)
{
	memset(&i2c->debugfs, 0, sizeof(i2c->debugfs));
}
static int pseudo_i2c_setup_debugfs(struct tinysys_ipi_i2c *i2c)
{
	struct dentry *dir;

	dir = debugfs_create_dir("pseudo_i2c", NULL);
	if (IS_ERR_OR_NULL(dir)) {
		i2c->debugfs_dentry = NULL;
		return -ENOMEM;
	}

	i2c->debugfs_dentry = dir;

	debugfs_create_u32("magic_number_errors", 0444, dir,
			   &i2c->debugfs.magic_number_errors);
	debugfs_create_u32("ipc_send_errors", 0444, dir,
			   &i2c->debugfs.ipc_send_errors);
	debugfs_create_u32("ipc_read_timeout_errors", 0444, dir,
			   &i2c->debugfs.ipc_read_timeout_errors);
	debugfs_create_u32("ipc_read_killed_by_signal", 0444, dir,
			   &i2c->debugfs.ipc_read_killed_by_signal);
	debugfs_create_u32("ipc_read_failed", 0444, dir,
			   &i2c->debugfs.ipc_read_failed);
	debugfs_create_u32("msg_id_invalid_errors", 0444, dir,
			   &i2c->debugfs.msg_id_invalid_errors);
	debugfs_create_u32("failure_in_mcu_response", 0444, dir,
			   &i2c->debugfs.failure_in_mcu_response);

	return 0;
}

static void pseudo_i2c_teardown_debugfs(struct tinysys_ipi_i2c *i2c)
{
	if (!i2c->debugfs_dentry)
		return;
	debugfs_remove_recursive(i2c->debugfs_dentry);
	i2c->debugfs_dentry = NULL;
}
#else
static void pseudo_i2c_zero_debug_stats(struct tinysys_ipi_i2c *i2c)
{
}
static int pseudo_i2c_setup_debugfs(struct tinysys_ipi_i2c *i2c)
{
	return 0;
}

static void pseudo_i2c_teardown_debugfs(struct tinysys_ipi_i2c *i2c)
{
}
#endif

static int check_msg_format(const struct i2c_ipi_msg_t *ipi_msg,
			    unsigned int len)
{
	if (ipi_msg->magic != IPI_MSG_I2C_MAGIC_NUMBER) {
		pr_err("Error; magic: 0x%x, executionStatus: 0x%x, bus_num: 0x%x, write_len: 0x%x, read_len: 0x%x\n",
		       ipi_msg->magic, ipi_msg->executionStatus,
		       ipi_msg->bus_num, ipi_msg->write_len, ipi_msg->read_len);
		return -EINVAL;
	}

	if (sizeof(struct i2c_ipi_msg_t) > len) {
		pr_err("len 0x%x error!!\n", len);
		return -EINVAL;
	}

	return 0;
}

static int ipi_transfer(struct tinysys_ipi_i2c *i2c,
			struct i2c_ipi_msg_t *ipi_msg)
{
	int ret;
	int idx;
	uint32_t ipi_msg_len = sizeof(struct i2c_ipi_msg_t);
	struct i2c_ipi_msg_t *rx_msg_ptr = NULL;
	bool retry = false;

	ret = check_msg_format(ipi_msg, ipi_msg_len);

	if (ret) {
		dev_err(i2c->dev, "%s:%d check_msg_format failed!\n", __func__,
			__LINE__);
		PSEUDO_I2C_DEBUG_STAT_INC(i2c->debugfs.magic_number_errors, 1);
		return -EINVAL;
	}

	/* Update the msg_id/counter */
	ipi_msg->msg_id = msg_counter++;

	/* Send the message to MCU */
	ret = tinysys_ipc_queue_buf(i2c->tinysys_ipc_pdev, 1,
				    (const u8 *)ipi_msg, ipi_msg_len);
	if (ret) {
		dev_err(i2c->dev,
			"%s():%d Error. tinysys_ipc_queue_buf failed! ret = %d\n",
			__func__, __LINE__, ret);
		PSEUDO_I2C_DEBUG_STAT_INC(i2c->debugfs.ipc_send_errors, 1);
		return -EINVAL;
	}

	dev_dbg(i2c->dev, "%s: tinysys_ipc_queue_buf pass! Awaiting Response\n",
		__func__);

	do {
		retry = false;
		/* Read the return status message from MCU */
		ret = tinysys_ipc_read_by_consumer(i2c->tinysys_ipc_pdev, 1,
						   &rx_msg[0], sizeof(rx_msg));
		if (ret == sizeof(struct i2c_ipi_msg_t)) {
			/* Success */
			ret = 0;
			dev_dbg(i2c->dev,
				"%s: tinysys_ipc_read_by_consumer pass!\n",
				__func__);
		} else if (ret == -ETIMEDOUT) {
			/* Error: Completion Timeout */
			dev_err(i2c->dev,
				"%s():%d tinysys_ipc_read_by_consumer Timed Out!\n",
				__func__, __LINE__);
			PSEUDO_I2C_DEBUG_STAT_INC(
				i2c->debugfs.ipc_read_timeout_errors, 1);
			return -ETIMEDOUT;
		} else if (ret == -ERESTARTSYS) {
			/* Error: Killed by Signal */
			dev_err(i2c->dev,
				"%s():%d tinysys_ipc_read_by_consumer thread got killed by Signal!\n",
				__func__, __LINE__);
			PSEUDO_I2C_DEBUG_STAT_INC(
				i2c->debugfs.ipc_read_killed_by_signal, 1);
			return -ERESTARTSYS;
		} else {
			/* Error: Generic Read Failure. See logs. */
			dev_err(i2c->dev,
				"%s():%d tinysys_ipc_read_by_consumer failed to read fifo! ret = %d\n",
				__func__, __LINE__, ret);
			PSEUDO_I2C_DEBUG_STAT_INC(i2c->debugfs.ipc_read_failed,
						  1);
			return ret;
		}

		rx_msg_ptr = (struct i2c_ipi_msg_t *)&rx_msg[0];

		/* Ensure magic number is correct */
		ret = check_msg_format(rx_msg_ptr,
				       sizeof(struct i2c_ipi_msg_t));
		if (ret) {
			dev_err(i2c->dev, "%s:%d check_msg_format failed!\n",
				__func__, __LINE__);
			PSEUDO_I2C_DEBUG_STAT_INC(
				i2c->debugfs.magic_number_errors, 1);
			return -EINVAL;
		}

		/*
		 * Ensure msg_id returned is what you sent across
		 * If mismatch, it's possible rx_fifo has > 1 packet.
		 * Attempt to drain all available packets, until you
		 * get the right one, or, no more packets are available
		 * and your request just times out.
		 */
		if (rx_msg_ptr->msg_id != ipi_msg->msg_id) {
			dev_err(i2c->dev,
				"%s:%d msg_id mismatch. exp: %d, act: %d!\n",
				__func__, __LINE__, ipi_msg->msg_id,
				rx_msg_ptr->msg_id);
			PSEUDO_I2C_DEBUG_STAT_INC(
				i2c->debugfs.msg_id_invalid_errors, 1);
			retry = true;
			continue;
		}

		/* Finally, make sure MCU processed the message successfully */
		if (rx_msg_ptr->executionStatus) {
			dev_err(i2c->dev,
				"%s:%d Transfer Failed With Code: %d!\n",
				__func__, __LINE__,
				rx_msg_ptr->executionStatus);
			PSEUDO_I2C_DEBUG_STAT_INC(
				i2c->debugfs.failure_in_mcu_response, 1);
			return -EINVAL;
		}
	} while (retry);

	if (ipi_msg->i2c_ipi_mode != WRITE_MODE_IPI) {
		dev_dbg(i2c->dev, "%s: Copying over read buffer.\n", __func__);
		for (idx = 0; idx < ipi_msg->read_len; ++idx) {
			ipi_msg->read_buffer[idx] =
				rx_msg_ptr->read_buffer[idx];
		}
	}

	return ret;
}

static int tinysys_ipi_i2c_transfer(struct i2c_adapter *adap,
				    struct i2c_msg msgs[], int num)
{
	int ret;
	int left_num = num;
	struct tinysys_ipi_i2c *i2c = i2c_get_adapdata(adap);
	struct i2c_ipi_msg_t *ipi_msg = &i2c->ipi_msg;
	uint8_t i = 0;

	dev_dbg(i2c->dev, "%s():%d\n", __FUNCTION__, __LINE__);

	mutex_lock(&i2c->ipi_mutex);

	while (left_num) {
		struct i2c_msg *msg = &msgs[num - left_num];

		if (!msg->buf) {
			dev_err(i2c->dev, "data buffer is absent.\n");
			ret = -EINVAL;
			goto err_exit;
		}

		ipi_msg->device_addr = msg[0].addr;

		if (msg->flags & I2C_M_RD) {
			ipi_msg->i2c_ipi_mode = READ_MODE_IPI;
			ipi_msg->read_len = msg[0].len;
		} else {
			ipi_msg->i2c_ipi_mode = WRITE_MODE_IPI;
			ipi_msg->write_len = msg[0].len;
			for (i = 0; i < msg[0].len; i++)
				ipi_msg->write_buffer[i] = msg[0].buf[i];
		}

		if (!(msg[0].flags & I2C_M_RD) && left_num > 1 &&
		    (msg[1].flags & I2C_M_RD) && msg[0].addr == msg[1].addr &&
		    msg[1].buf) {
			/* combined two messages into one transaction */
			ipi_msg->i2c_ipi_mode = WRITE_READ_MODE_IPI;
			ipi_msg->read_len = msg[1].len;

			left_num--;
		}

		ret = ipi_transfer(i2c, ipi_msg);
		if (ret < 0) {
			dev_err(i2c->dev,
				"%s():%d ipi_transfer() failed - %d\n",
				__FUNCTION__, __LINE__, ret);
			goto err_exit;
		}

		if (ipi_msg->i2c_ipi_mode != WRITE_MODE_IPI) {
			if (ipi_msg->i2c_ipi_mode == WRITE_READ_MODE_IPI)
				msg++;
			for (i = 0; i < msg[0].len; i++) {
				msg[0].buf[i] = ipi_msg->read_buffer[i];
				dev_dbg(i2c->dev,
					"ipi_msg->read_buffer[%d]: 0x%x ", i,
					ipi_msg->read_buffer[i]);
			}
		}

		left_num--;
	}
	/* the return value is number of executed messages */
	ret = num;

err_exit:
	mutex_unlock(&i2c->ipi_mutex);
	return ret;
}

static u32 tinysys_ipi_i2c_functionality(struct i2c_adapter *adap)
{
	return I2C_FUNC_I2C | I2C_FUNC_SMBUS_EMUL;
}

static const struct i2c_algorithm tinysys_ipi_i2c_algorithm = {
	.master_xfer = tinysys_ipi_i2c_transfer,
	.functionality = tinysys_ipi_i2c_functionality,
};

static int tinysys_ipi_i2c_probe(struct platform_device *pdev)
{
	struct tinysys_ipi_i2c *i2c;
	struct device_node *tinysys_ipc_device_node;
	int ret;

	i2c = devm_kzalloc(&pdev->dev, sizeof(*i2c), GFP_KERNEL);
	if (!i2c)
		return -ENOMEM;

	i2c->ipi_msg.magic = IPI_MSG_I2C_MAGIC_NUMBER;
	i2c->ipi_msg.bus_num = I2C_BUS;
	i2c->ipi_msg.data = i2c;
	mutex_init(&i2c->ipi_mutex);

	i2c->pdata = of_device_get_match_data(&pdev->dev);
	i2c->adap.algo = &tinysys_ipi_i2c_algorithm;
	i2c->adap.quirks = i2c->pdata->quirks;
	i2c->adap.timeout = msecs_to_jiffies(3000);
	i2c->adap.retries = 3; /* Default retry value. */

	i2c->adap.dev.of_node = pdev->dev.of_node;
	i2c->adap.dev.parent = &pdev->dev;
	i2c->adap.owner = THIS_MODULE;
	strlcpy(i2c->adap.name, I2C_DRV_NAME, sizeof(i2c->adap.name));

	i2c->dev = &pdev->dev;
	i2c->pdata = of_device_get_match_data(&pdev->dev);

	i2c->speed_hz = I2C_DEFAULT_SPEED;

	i2c->ipi_msg.speed_hz = i2c->speed_hz;

	i2c->adap.dev.of_node = pdev->dev.of_node;

	i2c_set_adapdata(&i2c->adap, i2c);

	tinysys_ipc_device_node = of_parse_phandle(
		pdev->dev.of_node, "amazon,tinysys_ipc_pdev", 0);
	if (tinysys_ipc_device_node == NULL) {
		dev_err(&pdev->dev,
			"Error: Unable to parse Tinysys IPC Phandle!\n");
		return -ENODEV;
	}

	i2c->tinysys_ipc_pdev = of_find_device_by_node(tinysys_ipc_device_node);
	if (i2c->tinysys_ipc_pdev == NULL) {
		dev_err(&pdev->dev,
			"Error: Unable to find Tinysys IPC Platform Device!\n");
		return -ENODEV;
	}

	/* Make sure MCU is ready to service commands */
	if (get_tinysys_ipc_status(i2c->tinysys_ipc_pdev) == false) {
		dev_err(&pdev->dev,
			"Error: Tinysys IPC platform driver isn't ready yet.\n");
		return -EPROBE_DEFER;
	}

	ret = i2c_add_adapter(&i2c->adap);
	if (!ret) {
		platform_set_drvdata(pdev, i2c);
		if (pseudo_i2c_setup_debugfs(i2c)) {
			dev_err(&pdev->dev,
				"Failed to create debugfs directory\n");
		} else {
			pseudo_i2c_zero_debug_stats(i2c);
		}
		dev_dbg(i2c->dev, "Pseudo I2C Probe Complete.\n");
		return ret;
	}

	dev_err(i2c->dev, "Pseudo I2C Probe Error.\n");
	return ret;
}

static int tinysys_ipi_i2c_remove(struct platform_device *pdev)
{
	struct tinysys_ipi_i2c *i2c = platform_get_drvdata(pdev);

	i2c_del_adapter(&i2c->adap);

	pseudo_i2c_teardown_debugfs(i2c);

	return 0;
}

static struct platform_driver tinysys_ipi_i2c_driver = {
	.probe = tinysys_ipi_i2c_probe,
	.remove = tinysys_ipi_i2c_remove,
	.driver = {
		.name = I2C_DRV_NAME,
		.of_match_table = of_match_ptr(tinysys_ipi_i2c_of_match),
	},
};

static int __init tinysys_ipi_i2c_init(void)
{
	return platform_driver_register(&tinysys_ipi_i2c_driver);
}

static void __exit tinysys_ipi_i2c_exit(void)
{
	platform_driver_unregister(&tinysys_ipi_i2c_driver);
}
module_init(tinysys_ipi_i2c_init);
module_exit(tinysys_ipi_i2c_exit);

MODULE_DEVICE_TABLE(of, tinysys_ipi_i2c_of_match);
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("Pseudo I2C over Tinysys IPC Driver");
