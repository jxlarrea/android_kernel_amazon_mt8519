// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#include <linux/completion.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/spi/spi.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/platform_data/spi-mt65xx.h>

static int mtk_spim_slt_flag;

#define SPIS_DEBUG(fmt, args...) pr_info(fmt, ##args)

static void spi_transfer_malloc(struct spi_transfer *trans)
{
	int i;

	trans->tx_buf = kzalloc(trans->len, GFP_KERNEL);
	trans->rx_buf = kzalloc(trans->len, GFP_KERNEL);

	for (i = 0; i < trans->len; i++)
		*((char *)trans->tx_buf + i) = i + 0x1;
}

static void spi_transfer_free(struct spi_transfer *trans)
{
	kfree(trans->tx_buf);
	kfree(trans->rx_buf);
}

static void debug_packet(char *name, u8 *ptr, int len)
{
	int i;

	SPIS_DEBUG("%s: ", name);
	for (i = 0; i < len; i++)
		SPIS_DEBUG(" %02x", ptr[i]);
	 SPIS_DEBUG("\n");
}

static int spi_loopback_check(struct spi_device *spi,
			      struct spi_transfer *trans)
{
	int i, value, err = 0;

	for (i = 0; i < trans->len; i++) {
		value = *((u8 *)trans->tx_buf + i);
		if (value != *((char *)trans->rx_buf + i))
			err++;
	}

	if (err) {
		SPIS_DEBUG("spi_len:%d, err %d\n", trans->len, err);
		debug_packet("spi_tx_buf", (void *)trans->tx_buf, trans->len);
		debug_packet("spi_rx_buf", trans->rx_buf, trans->len);
		SPIS_DEBUG("spi test fail.");
	} else {
		SPIS_DEBUG("spi_len:%d, err %d\n", trans->len, err);
		SPIS_DEBUG("spi test pass.");
	}

	if (err)
		return -1;
	else
		return 0;
}

static int spi_loopback_transfer(struct spi_device *spi, int len)
{
	struct spi_transfer trans;
	struct spi_message msg;
	int ret = 0;

	memset(&trans, 0, sizeof(struct spi_transfer));
	spi_message_init(&msg);

	trans.len = len;
	trans.cs_change = 0;
	spi_transfer_malloc(&trans);
	spi_message_add_tail(&trans, &msg);
	ret = spi_sync(spi, &msg);
	if (ret < 0)
		SPIS_DEBUG("Message transfer err,line(%d):%d\n", __LINE__, ret);
	spi_loopback_check(spi, &trans);
	spi_transfer_free(&trans);

	return ret;
}

#define MSR_SOFTRESET	0xB6
#define MSR_NORMAL_MODE	0x00
#define MSR_SUSPEND_MODE	0x01
#define MSR_RESET_VALUE	(MSR_SOFTRESET)

#define MSR_CHIPID_ADDR	0x00
#define MSR_ERR_REG_ADDR	0x02

#define MSR_OFFSET_0_ADDR	0x71
#define MSR_OFFSET_1_ADDR	0x72
#define MSR_OFFSET_2_ADDR	0x73
#define MSR_OFFSET_3_ADDR	0x74
#define MSR_OFFSET_4_ADDR	0x75
#define MSR_OFFSET_5_ADDR	0x76
#define MSR_OFFSET_6_ADDR	0x77
#define MSR_CMD_ADDR	0x7E

#define MSR_CHIPID_VALUE	0xD3
#define MSR_CHIPID_VALUE1	0xD1

#define ACC_SET_PMU_MODE_SUSPEND	0x10
#define ACC_SET_PMU_MODE_NORMAL	0x11
#define ACC_SET_PMU_MODE_LOW_PWR1	0x12
#define ACC_SET_PMU_MODE_LOW_PWR2	0x13
#define GYR_SET_PMU_MODE_SUSPEND	0x14
#define GYR_SET_PMU_MODE_NORMAL	0x15
#define GYR_SET_PMU_MODE_FAST_START	0x17

static int spi_bmi160_transfer(struct spi_device *spi, char *tx_buf,
			       char *rx_buf, int len)
{
	struct spi_transfer trans;
	struct spi_message msg;
	int ret = 0;

	memset(&trans, 0, sizeof(struct spi_transfer));

	spi->mode = SPI_MODE_0;

	trans.cs_change = 0;
	trans.speed_hz = 1*1000*1000; /* 1MHz */

	trans.tx_buf = tx_buf;
	trans.rx_buf = rx_buf;
	trans.len = len;

	spi_message_init(&msg);
	spi_message_add_tail(&trans, &msg);
	ret = spi_sync(spi, &msg);
	if (ret < 0)
		SPIS_DEBUG("spi-bmi160-transfer fail:%d\n", ret);

	return ret;
}

/* tx: first byte should be cmd, second byte should be tx data */
static int spi_write_bmi160_reg(struct spi_device *spi, char addr, char value)
{
	char tx_data[2];

	tx_data[0] = addr;
	tx_data[1] = value;

	return spi_bmi160_transfer(spi, tx_data, NULL, 2);
}

static int spi_read_bmi160_reg(struct spi_device *spi, char cmd, char *rx_value)
{
	int ret;
	char tx_data[2] = {0}, rx_data[2] = {0};

	tx_data[0] = cmd | BIT(7); /*bit7 = 1, write data to BMI160*/
	tx_data[1] = 0;

	ret = spi_bmi160_transfer(spi, tx_data, rx_data, 2);
	if (ret < 0)
		return ret;

	*rx_value = rx_data[1];

	return 0;
}

static void spi_bmi160_sensor_softreset(struct spi_device *spi)
{
	spi_write_bmi160_reg(spi, MSR_CMD_ADDR, MSR_RESET_VALUE);
	mdelay(50);
	spi_write_bmi160_reg(spi, MSR_CMD_ADDR, MSR_NORMAL_MODE);
}

static int spi_bmi160_match_id(struct spi_device *spi)
{
	char id = 0;
	int ret;

	ret = spi_read_bmi160_reg(spi, MSR_CHIPID_ADDR, &id);
	if (ret < 0) {
		SPIS_DEBUG("spi-bmi160-match-id fail.\n");
		return -1;
	}

	SPIS_DEBUG("Match ID: id = 0x%x.\n", id);

	if ((id == 0x00) || (id == 0xFF))
		return -1;
	else
		return 0;
}

int spi_bmi160_sensor_set_mode(struct spi_device *spi, int mode)
{
	if (mode == MSR_NORMAL_MODE) {
		spi_write_bmi160_reg(spi, MSR_CMD_ADDR,
		ACC_SET_PMU_MODE_NORMAL);
		mdelay(2);
	} else if (mode == MSR_SUSPEND_MODE) {
		spi_write_bmi160_reg(spi, MSR_CMD_ADDR,
		ACC_SET_PMU_MODE_SUSPEND);
	}

	return 0;
}

static int spi_bmi160_sensor_test(struct spi_device *spi, int loop_count)
{
	char reg = 0;
	int ret, i, j;
	char address[9] = {0x77, 0x76, 0x75, 0x74,
					0x73, 0x72, 0x71, 0x66, 0x65};
	char src_data[9], dst_data[9];

	/* reset */
	spi_bmi160_sensor_softreset(spi);
	mdelay(50);

	/* check chip id */
	ret = spi_bmi160_match_id(spi);
	if (ret < 0) {
		SPIS_DEBUG("Chip ID don't match\n");
		return -1;
	}

	/* power up */
	spi_bmi160_sensor_set_mode(spi, MSR_NORMAL_MODE);
	ret = spi_read_bmi160_reg(spi, MSR_ERR_REG_ADDR, &reg);
	if (ret < 0) {
		SPIS_DEBUG("MSR_ERR_REG_ADDR read fail\n");
		return -1;
	}

	SPIS_DEBUG("MSR_ERR_REG_ADDR:0x%x.\n", reg);

	for (i = 0; i < loop_count; i++) {
		SPIS_DEBUG("test loop: %d\n", i);
		for (j = 0; j < ARRAY_SIZE(address); j++) {
			src_data[j] = 0x81 + j;
			spi_write_bmi160_reg(spi, address[j], src_data[j]);
			SPIS_DEBUG(".");
			spi_read_bmi160_reg(spi, address[j], &dst_data[j]);
			SPIS_DEBUG(".");
		}

		for (j = 0; j < ARRAY_SIZE(address); j++) {
			if (src_data[j] != dst_data[j]) {
				SPIS_DEBUG("Data Compare Fail!\n");
				SPIS_DEBUG("src_data=0x%x, dst_data=0x%x\n",
					   src_data[j], dst_data[j]);
				SPIS_DEBUG("loop: %d\n", i+1);
				return -1;
			}
		}
		SPIS_DEBUG("\n");
	}

	SPIS_DEBUG("CTP spi-bmi160-sensor-test loop count %d : Pass!\n",
		   loop_count + 1);

	return 0;
}

static int spi_mr45v064b_transfer(struct spi_device *spi, char *tx_buf,
			       char *rx_buf, int len)
{
	struct spi_transfer trans;
	struct spi_message msg;
	int ret = 0;

	memset(&trans, 0, sizeof(struct spi_transfer));

	spi->mode = SPI_MODE_0;

	trans.cs_change = 0;
	trans.speed_hz = 34*1000*1000; /* 34MHz */

	trans.tx_buf = tx_buf;
	trans.rx_buf = rx_buf;
	trans.len = len;

	spi_message_init(&msg);
	spi_message_add_tail(&trans, &msg);
	ret = spi_sync(spi, &msg);
	if (ret < 0)
		SPIS_DEBUG("spi-mr45v064b-transfer fail:%d\n", ret);

	return ret;
}

/* write enable */
#define MR45V064B_WREN	0x06
/* write to memory array */
#define MR45V064B_WRITE	0x02
/* read from memory array */
#define MR45V064B_READ	0x03
/* read device id */
#define MR45V064B_RDID	0x9f

static int spi_mr45v064b_loopback_one(struct spi_device *spi)
{
	int i, ret, error = 0;
	char *tx_data, *rx_data;
	char write_data[] = {MR45V064B_WRITE, 0x20, 0x00,
						0x11, 0x22, 0x33, 0x44,
						0x55, 0x66, 0x77, 0x88};

	tx_data = kzalloc(sizeof(write_data), GFP_KERNEL);
	tx_data[0] = MR45V064B_WREN;
	/* write enable */
	ret = spi_mr45v064b_transfer(spi, tx_data, NULL, 1);
	if (ret) {
		SPIS_DEBUG("write enable fail:%d\n", ret);
		return ret;
	}

	for (i = 0; i < sizeof(write_data); i++)
		tx_data[i] = write_data[i];

	/* write data to mr45v064b */
	ret = spi_mr45v064b_transfer(spi, tx_data, NULL, sizeof(write_data));
	if (ret) {
		SPIS_DEBUG("write data fail:%d\n", ret);
		return ret;
	}

	memset(tx_data, 0, sizeof(write_data));
	tx_data[0] = MR45V064B_READ;
	tx_data[1] = 0x20;
	tx_data[2] = 0x00;
	rx_data = kzalloc(sizeof(write_data), GFP_KERNEL);

	/* read data from mr45v064b */
	ret = spi_mr45v064b_transfer(spi, tx_data, rx_data, sizeof(write_data));
	if (ret) {
		SPIS_DEBUG("read data fail:%d\n", ret);
		return ret;
	}

	for (i = 3; i < sizeof(write_data); i++) {
		if (rx_data[i] != write_data[i]) {
			SPIS_DEBUG("Data Compare Fail!\n");
			SPIS_DEBUG("rx_data=0x%x, write_data=0x%x\n",
				   rx_data[i], write_data[i]);
			error++;
		}
	}

	if (error) {
		SPIS_DEBUG("spi-mr45v064b-loopback-one fail.\n");
		return -1;
	}

	SPIS_DEBUG("spi-mr45v064b-loopback-one pass.\n");

	return 0;
}

static int spi_mr45v064b_loopback_test(struct spi_device *spi, int loop_count)
{
	int i, ret;

	for (i = 0; i < loop_count; i++) {
		ret = spi_mr45v064b_loopback_one(spi);
		if (ret) {
			SPIS_DEBUG("spi-mr45v064b-loopback-test Fail!\n");
			SPIS_DEBUG("loop_count:%d.\n", i+1);
			return -1;
		}
	}

	SPIS_DEBUG("spi-mr45v064b-loopback-test pass.\n");
	return 0;
}

static ssize_t spi_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	char *bp = buf;

	if (mtk_spim_slt_flag == 0)
		bp += sprintf(bp, "%s", "spim loopback pass");
	else
		bp += sprintf(bp, "%s", "spim loopback fail");
	*bp++ = '\n';


	return bp - buf;
}

static ssize_t spi_store(struct device *dev,
			 struct device_attribute *attr,
			 const char *buf, size_t count)
{
	int len, loop_count;
	struct spi_device *spi;

	spi = container_of(dev, struct spi_device, dev);

	if (!strncmp(buf, "-w", 2)) {
		buf += 3;

		if (!strncmp(buf, "len=", 4) &&
		    (sscanf(buf + 4, "%d", &len) == 1)) {
			if (spi_loopback_transfer(spi, len))
				mtk_spim_slt_flag = 1;
			else
				mtk_spim_slt_flag = 0;
		}
	} else if (!strncmp(buf, "bmi160", 6)) {
		buf += 7;
		if (!strncmp(buf, "loop=", 5) &&
		    (sscanf(buf + 5, "%d", &loop_count) == 1)) {
			if (spi_bmi160_sensor_test(spi, loop_count))
				mtk_spim_slt_flag = 1;
			else
				mtk_spim_slt_flag = 0;
		}
	} else if (!strncmp(buf, "mr45", 4)) {
		buf += 5;
		if (!strncmp(buf, "loop=", 5) &&
			(sscanf(buf + 5, "%d", &loop_count) == 1)) {
			if (spi_mr45v064b_loopback_test(spi, loop_count))
				mtk_spim_slt_flag = 1;
			else
				mtk_spim_slt_flag = 0;
		}
	}

	return count;
}

static DEVICE_ATTR_RW(spi);

static struct device_attribute *spi_attribute[] = {
	&dev_attr_spi,
};

static void spi_create_attribute(struct device *dev)
{
	int size, idx;

	size = ARRAY_SIZE(spi_attribute);
	for (idx = 0; idx < size; idx++)
		device_create_file(dev, spi_attribute[idx]);
}

static int spi_mt65xx_dev_probe(struct spi_device *spi)
{
	spi_create_attribute(&spi->dev);

	return 0;
}

static int spi_mt65xx_dev_remove(struct spi_device *spi)
{
	return 0;
}

static const struct of_device_id spi_mt65xx_dev_dt_ids[] = {
	{ .compatible = "mediatek,spi-mt65xx-test" },
	{},
};
MODULE_DEVICE_TABLE(of, spi_mt65xx_dev_dt_ids);

static struct spi_driver spi_mt65xx_dev_driver = {
	.driver = {
		.name	= "spi-mt65xx-dev",
		.of_match_table = of_match_ptr(spi_mt65xx_dev_dt_ids),
	},
	.probe		= spi_mt65xx_dev_probe,
	.remove		= spi_mt65xx_dev_remove,
};
module_spi_driver(spi_mt65xx_dev_driver);

MODULE_AUTHOR("Mediatek");
MODULE_LICENSE("GPL v2");
