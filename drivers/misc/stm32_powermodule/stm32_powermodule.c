/*
 *
 * stm32_powermodule.c
 *
 * Copyright 2018 Amazon Technologies, Inc. All Rights Reserved.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/interrupt.h>
#include <linux/slab.h>
#include <linux/of_gpio.h>
#include <linux/string.h>
#include <linux/delay.h>
#include <linux/workqueue.h>
#include <linux/firmware.h>
#include <linux/thermal.h>
#include <linux/thermal_framework.h>

#include "stm32_update.h"

/* PM SW Version compatible with this driver */
#define PROTOCOL_VERSION     15
#define FIRMWARE_NAME        "stm32_powermod.fw"

#define I2C_ADDR_UPDATE      0x3E

#define I2C_TURNAROUND_DELAY 100 /* ms */
#define I2C_RESPONSE_TIMEOUT 60000 /* ms */

#define STATUS_INTERVAL     30000 /* ms */

struct __packed stm32_command {
	uint8_t command;
	uint8_t status;
	uint16_t payload;
};

struct pm_status {
	uint8_t valid;
	uint8_t power;
	uint8_t dim_level;
	uint8_t latch;
	uint8_t airgap;
	uint8_t dim_output;
	uint8_t dimming;
	uint8_t dim_topology;
	uint8_t dim_port;
	uint32_t pm_power;
	uint32_t pm_voltage;
	uint32_t pm_current;
	uint32_t phase;
	uint32_t temp_mcu;
	uint32_t temp_fet;
	uint32_t temp_relay;
};

struct stm32_pm_chip {
	struct i2c_client               *client;
	int                             irq_gpio;
	int                             reset_gpio;
	struct mutex                    cmd_mutex; /* avoid parallel access */
	wait_queue_head_t               wait;
	uint8_t                         response_wait;
	struct completion               response_ready;
	struct work_struct              init_work;
	struct work_struct              warning_work;
	struct delayed_work             status_work;
	struct pm_status                status;
	struct thermal_dev              thermal;
	int                             init_complete;
};

#define CMD_UPDATE      2
#define CMD_STATUS      3
#define CMD_DIM         4
#define CMD_POWER       5
#define CMD_LOAD_METHOD 6
#define CMD_DIM_TOPO    7
#define CMD_RAMP_RATE   8
#define CMD_SERIAL_NUM  9
/* #define CMD_LED_TEST    10 -- diag cmd -- */
/* #define CMD_UART_CMD    11 -- diag cmd -- */
#define CMD_VERSION     12
/* #define CMD_PROD_MODE   13 -- diag cmd -- */
#define CMD_WARNING     14

#define POWER_OFF  0
#define POWER_ON   1

#define DIM_MIN     0
#define DIM_MAX     200

#define DIM_TOPO_REVERSE 0
#define DIM_TOPO_FORWARD 1

#define LOAD_METHOD_RELAY        0
#define LOAD_METHOD_MOSFET_DIM   1
#define LOAD_METHOD_MOSFET_ONOFF 2

#define RAMP_RATE_MIN   0
#define RAMP_RATE_MAX   10

#define STATUS_LEN              17

#define STATUS_BYTE_ON          0
#define STATUS_BYTE_DIM         1
#define STATUS_BYTE_LOAD        2
#define STATUS_BYTE_POWER       3
#define STATUS_BYTE_VOLTAGE     5
#define STATUS_BYTE_CURRENT     7
#define STATUS_BYTE_PHASE       9
#define STATUS_BYTE_TEMP_MCU    11
#define STATUS_BYTE_TEMP_FET    13
#define STATUS_BYTE_TEMP_RELAY  15

#define WARNING_LEN             10

#define WARNING_BYTE_CURRENT    0
#define WARNING_BYTE_VOLTAGE    2
#define WARNING_BYTE_MOSFET_TMP 4
#define WARNING_BYTE_RELAY_TMP  6

#define VERSION_LEN        21

#define VERSION_PM_SW_LEN  4
#define VERSION_PM_HW_LEN  4
#define VERSION_PM_UID_LEN 12

#define DEVICE_SERIAL_LEN  15

#define PM_RESET_DELAY     10 /* ms */
#define PM_BOOT_DELAY      500 /* ms */

#define MAX_INIT_RETRIES   5

#define I2C_BUF_SIZE       256
uint8_t i2cbuf[I2C_BUF_SIZE];

void stm32_pm_handle_warning(struct work_struct *work)
{
	int err;
	struct stm32_pm_chip *chip =
		container_of(work, struct stm32_pm_chip, warning_work);
	struct stm32_command status;

	mutex_lock(&chip->cmd_mutex);

	/* Receive IRQ data */
	err = i2c_master_recv(chip->client, (uint8_t *) &status,
			      sizeof(status));
	if (err < 0) {
		pr_err("%s: i2c response receive command failed: err=%d\n",
			   __func__,
			   err);
		goto exit;
	}

	/* Receive response data */
	if (status.payload > I2C_BUF_SIZE) {

		pr_err("response data too large: %d\n", status.payload);
		err = -EINVAL;
		goto exit;

	} else if (status.payload > 0) {
		msleep(I2C_TURNAROUND_DELAY);

		err = i2c_master_recv(chip->client, i2cbuf, status.payload);
		if (err < 0) {
			pr_err("response receive data failed: err=%d\n", err);
			goto exit;
		}
	}

	if (status.command == CMD_WARNING && status.payload == WARNING_LEN) {
		pr_err("WARNING!! C: %d V: %d MOSFET Tmp: %d Relay Tmp: %d",
		       ((i2cbuf[WARNING_BYTE_CURRENT] << 8) |
			i2cbuf[WARNING_BYTE_CURRENT]),
		       ((i2cbuf[WARNING_BYTE_VOLTAGE] << 8) |
			i2cbuf[WARNING_BYTE_VOLTAGE]),
		       ((i2cbuf[WARNING_BYTE_MOSFET_TMP] << 8) |
			i2cbuf[WARNING_BYTE_MOSFET_TMP]),
		       ((i2cbuf[WARNING_BYTE_RELAY_TMP] << 8) |
			i2cbuf[WARNING_BYTE_RELAY_TMP])
		       );
	} else {
		pr_err("Invalid IRQ command: %d, len: %d\n",
		       status.command, status.payload);
	}

	msleep(I2C_TURNAROUND_DELAY);
 exit:
	mutex_unlock(&chip->cmd_mutex);
}

static irqreturn_t stm32_pm_irq(int irq, void *data)
{
	struct stm32_pm_chip *chip = data;

	if (chip->response_wait)
		complete(&chip->response_ready);
	else if (chip->init_complete)
		schedule_work(&chip->warning_work);

	return IRQ_HANDLED;
}

static int stm32_pm_cmd(struct i2c_client *client,
				 struct stm32_command *cmd,
				 uint8_t *snd_data,
				 struct stm32_command *status,
				 uint8_t *rcv_data, uint16_t rcv_len)
{
	int err;
	struct stm32_pm_chip *chip = i2c_get_clientdata(client);

	if (cmd == NULL || status == NULL) {
		pr_err("Invalid cmd pointer\n");
		return -EINVAL;
	}

	mutex_lock(&chip->cmd_mutex);

	init_completion(&chip->response_ready);

	pr_debug("Sending command %d len %d\n", cmd->command, cmd->payload);

	/* Send command to module */
	err = i2c_master_send(client, (uint8_t *) cmd, sizeof(*cmd));
	if (err < 0) {
		pr_err("i2c send command failed: err=%d\n", err);
		goto exit;
	}

	if (cmd->payload > 0) {
		if (snd_data == NULL) {
			pr_err("Invalid data pointer\n");
			return -EINVAL;
		}

		msleep(I2C_TURNAROUND_DELAY);

		/* Send data to module */
		err = i2c_master_send(client, snd_data, cmd->payload);
		if (err < 0) {
			pr_err("i2c send command failed: err=%d\n", err);
			goto exit;
		}
	}

	chip->response_wait = 1;
	err = wait_for_completion_io_timeout(&chip->response_ready,
			     msecs_to_jiffies(I2C_RESPONSE_TIMEOUT));
	if (err <= 0) {
		pr_err("I2C response not received\n");
		err = -ETIMEDOUT;
		goto exit;
	}

	pr_debug("wait for complete ret: %d\n", err);

	/* Receive response */
	err = i2c_master_recv(client, (uint8_t *) status, sizeof(*status));
	if (err < 0) {
		pr_err("%s: i2c response receive command failed: err=%d\n",
			   __func__,
			   err);
		goto exit;
	}

	/* Receive response data */
	if (status->payload > 0) {
		if (rcv_data == NULL) {
			pr_err("Invalid response data pointer\n");
			err = -EINVAL;
			goto exit;
		} else if (rcv_len < status->payload) {
			pr_err("Response pointer too small, req %d\n",
			       status->payload);
			err = -EINVAL;
			goto exit;
		}

		msleep(I2C_TURNAROUND_DELAY);

		err = i2c_master_recv(client, rcv_data, status->payload);
		if (err < 0) {
			pr_err("response receive data failed: err=%d\n", err);
			goto exit;
		}
	}

	err = 0;
	msleep(I2C_TURNAROUND_DELAY);
 exit:
	chip->response_wait = 0;
	mutex_unlock(&chip->cmd_mutex);

	return err;
}

void stm32_pm_status(struct work_struct *work)
{
	int err;
	struct stm32_pm_chip *chip =
		container_of(work, struct stm32_pm_chip, status_work.work);
	struct stm32_command cmd;

	memset(&chip->status, 0, sizeof(chip->status));

	cmd.command = CMD_STATUS;
	cmd.status = 0;
	cmd.payload = 0;

	err = stm32_pm_cmd(chip->client, &cmd, i2cbuf, &cmd, i2cbuf,
			   STATUS_LEN);
	if (err < 0) {
		pr_err("Failed to send cmd: %d\n", err);
		return;
	}

	/* Check response status */
	if (cmd.status != 0) {
		pr_err("Invalid response: %d\n", cmd.status);
		return;
	}

	/* Make sure data is available */
	if (cmd.payload == 0) {
		pr_err("Invalid status response: %d\n", cmd.status);
		return;
	}

	chip->status.valid = 1;
	chip->status.power = i2cbuf[STATUS_BYTE_ON];
	chip->status.dim_level = i2cbuf[STATUS_BYTE_DIM];
	chip->status.latch = i2cbuf[STATUS_BYTE_LOAD] & 0x2;
	chip->status.airgap = i2cbuf[STATUS_BYTE_LOAD] & 0x4;
	chip->status.dim_output = i2cbuf[STATUS_BYTE_LOAD] & 0x8;
	chip->status.dimming = i2cbuf[STATUS_BYTE_LOAD] & 0x10;
	chip->status.dim_topology =  i2cbuf[STATUS_BYTE_LOAD] & 0x20;
	chip->status.dim_port = i2cbuf[STATUS_BYTE_LOAD] & 0x40;
	chip->status.pm_power = ((i2cbuf[STATUS_BYTE_POWER] << 8) |
				 i2cbuf[STATUS_BYTE_POWER+1]);
	chip->status.pm_power *= 100; /* convert from dW to mW */
	chip->status.pm_voltage = ((i2cbuf[STATUS_BYTE_VOLTAGE] << 8) |
				   i2cbuf[STATUS_BYTE_VOLTAGE+1]);
	chip->status.pm_voltage *= 100; /* convert from dV to mV */
	chip->status.pm_current = ((i2cbuf[STATUS_BYTE_CURRENT] << 8) |
				   i2cbuf[STATUS_BYTE_CURRENT+1]);
	chip->status.pm_current *= 100; /* convert from dA to mA */
	chip->status.phase = ((i2cbuf[STATUS_BYTE_PHASE] << 8) |
			      i2cbuf[STATUS_BYTE_PHASE+1]) / 100;
	chip->status.temp_mcu = ((i2cbuf[STATUS_BYTE_TEMP_MCU] << 8) |
				 i2cbuf[STATUS_BYTE_TEMP_MCU+1]);
	chip->status.temp_mcu *= 100; /* convert from dC to mC */
	chip->status.temp_fet = ((i2cbuf[STATUS_BYTE_TEMP_FET] << 8) |
				 i2cbuf[STATUS_BYTE_TEMP_FET+1]);
	chip->status.temp_fet *= 100; /* convert from dC to mC */
	chip->status.temp_relay = ((i2cbuf[STATUS_BYTE_TEMP_RELAY] << 8) |
				 i2cbuf[STATUS_BYTE_TEMP_RELAY+1]);
	chip->status.temp_relay *= 100; /* convert from dC to mC */

	schedule_delayed_work(&chip->status_work,
		      msecs_to_jiffies(STATUS_INTERVAL));
}

static int stm32_pm_reset(struct stm32_pm_chip *chip)
{
	if (chip->reset_gpio) {
		gpio_set_value(chip->reset_gpio, 0);
		msleep(PM_RESET_DELAY);
		gpio_set_value(chip->reset_gpio, 1);
		msleep(PM_BOOT_DELAY);
	} else {
		return -EINVAL;
	}

	return 0;
}

static ssize_t stm32_pm_cmd_store(struct device *dev,
				  struct device_attribute *attr,
				  const char *buf, size_t len)
{
	int err;
	struct i2c_client *client = to_i2c_client(dev);
	char *str;
	long value;
	struct stm32_command cmd;

	str = strsep((char **) &buf, " ");
	if (!str)
		return -EINVAL;

	if (strncmp(str, "RESET", len) == 0) {
		struct stm32_pm_chip *chip = i2c_get_clientdata(client);

		pr_info("Resetting ST MCU\n");
		err = stm32_pm_reset(chip);
		if (err != 0) {
			pr_err("Failed to reset power module: %d\n", err);
			return err;
		}

		return len;

	} else if (strncmp(str, "POWER", len) == 0) {
		str = strsep((char **) &buf, " ");
		if (!str) {
			pr_err("Invalid POWER param\n");
			return -EINVAL;
		}

		err = kstrtol(str, 0, &value);
		if (err != 0) {
			pr_err("Invalid POWER param conversion: err=%d\n", err);
			return err;
		} else if ((value != POWER_OFF) && (value != POWER_ON)) {
			pr_err("Invalid POWER param: %ld\n", value);
			return -EINVAL;
		}

		dev_info(dev, "POWER: %d\n", (uint8_t) value);

		cmd.command = CMD_POWER;
		cmd.status = 0;
		cmd.payload = 1;

		i2cbuf[0] = (uint8_t) value;

	} else if (strncmp(str, "DIM", len) == 0) {
		str = strsep((char **) &buf, " ");
		if (!str) {
			pr_err("Invalid DIM param\n");
			return -EINVAL;
		}

		err = kstrtol(str, 0, &value);
		if (err != 0) {
			pr_err("Invalid DIM param conversion: err=%d\n", err);
			return err;
		} else if ((value < DIM_MIN) || (value > DIM_MAX)) {
			pr_err("Invalid DIM param: %ld\n", value);
			return -EINVAL;
		}

		dev_info(dev, "DIM: %d\n", (uint8_t) value);

		cmd.command = CMD_DIM;
		cmd.status = 0;
		cmd.payload = 1;

		i2cbuf[0] = (uint8_t) value;

	} else if (strncmp(str, "DIM_TOPO", len) == 0) {
		str = strsep((char **) &buf, " ");
		if (!str) {
			pr_err("Invalid DIM_TOPO param\n");
			return -EINVAL;
		}

		err = kstrtol(str, 0, &value);
		if (err != 0) {
			pr_err("Invalid DIM_TOPO param conversion: err=%d\n",
			       err);
			return err;
		} else if ((value != DIM_TOPO_FORWARD) &&
				   (value != DIM_TOPO_REVERSE)) {
			pr_err("Invalid DIM_TOPO param: %ld\n", value);
			return -EINVAL;
		}
		dev_info(dev, "DIM_TOPO: %s\n", (value == DIM_TOPO_FORWARD) ?
			 "FORWARD" : "REVERSE");

		cmd.command = CMD_DIM_TOPO;
		cmd.status = 0;
		cmd.payload = 1;

		i2cbuf[0] = (uint8_t) value;

	} else if (strncmp(str, "LOAD_METHOD", len) == 0) {
		str = strsep((char **) &buf, " ");
		if (!str) {
			pr_err("Invalid LOAD_METHOD param\n");
			return -EINVAL;
		}

		err = kstrtol(str, 0, &value);
		if (err != 0) {
			pr_err("Invalid LOAD_METHOD param conversion: err=%d\n",
			       err);
			return err;
		} else if ((value != LOAD_METHOD_RELAY) &&
				   (value != LOAD_METHOD_MOSFET_DIM) &&
				   (value != LOAD_METHOD_MOSFET_ONOFF)) {
			pr_err("Invalid LOAD_METHOD param: %ld\n", value);
			return -EINVAL;
		}

		dev_info(dev, "LOAD_METHOD: %d\n", (uint8_t) value);

		cmd.command = CMD_LOAD_METHOD;
		cmd.status = 0;
		cmd.payload = 1;

		i2cbuf[0] = (uint8_t) value;

	} else if (strncmp(str, "RAMP_RATE", len) == 0) {
		str = strsep((char **) &buf, " ");
		if (!str) {
			pr_err("Invalid RAMP_RATE param\n");
			return -EINVAL;
		}

		err = kstrtol(str, 0, &value);
		if (err != 0) {
			pr_err("Invalid RAMP_RATE param conversion: err=%d\n",
			       err);
			return err;
		} else if ((value < RAMP_RATE_MIN) || (value > RAMP_RATE_MAX)) {
			pr_err("Invalid RAMP_RATE param: %ld\n", value);
			return -EINVAL;
		}

		dev_info(dev, "RAMP_RATE: %d\n", (uint8_t) value);

		cmd.command = CMD_RAMP_RATE;
		cmd.status = 0;
		cmd.payload = 1;

		i2cbuf[0] = (uint8_t) value;

	} else {
		dev_err(dev, "Invalid command: %s\n", str);
		return -EINVAL;
	}

	err = stm32_pm_cmd(client, &cmd, i2cbuf, &cmd, NULL, 0);
	if (err < 0) {
		dev_err(dev, "Failed to send cmd: %d\n", err);
		return err;
	}

	/* Check response status */
	if (cmd.status != 0) {
		pr_err("Invalid response: %d\n", cmd.status);
		return -EIO;
	}

	return len;
}

static DEVICE_ATTR(pmodcmd, S_IWUSR | S_IRUGO, NULL,
		   stm32_pm_cmd_store);

static ssize_t stm32_pm_version_show(struct device *dev,
				   struct device_attribute *attr, char *buf)
{
	int err;
	struct i2c_client *client = to_i2c_client(dev);
	struct stm32_command cmd;
	int i, offset, start;

	cmd.command = CMD_VERSION;
	cmd.status = 0;
	cmd.payload = 0;

	err = stm32_pm_cmd(client, &cmd, i2cbuf, &cmd, i2cbuf, VERSION_LEN);
	if (err < 0) {
		dev_err(dev, "Failed to send cmd: %d\n", err);
		return err;
	}

	/* Check response status */
	if (cmd.status != 0) {
		pr_err("Invalid response: %d\n", cmd.status);
		return -EIO;
	}

	/* Make sure data is available */
	if (cmd.payload == 0) {
		pr_err("Invalid status response: %d\n", cmd.status);
		return -EIO;
	}
	offset = sprintf(buf, "SW Version: %d PM SW Version: ", i2cbuf[0]);
	start = 1;
	for (i = start; i < VERSION_PM_SW_LEN + start; i++)
		offset += sprintf(buf + offset, "%02X", i2cbuf[i]);

	offset += sprintf(buf + offset, "\nPM HW Version: ");
	start = 1 + VERSION_PM_SW_LEN;
	for (i = start; i < VERSION_PM_HW_LEN + start; i++)
		offset += sprintf(buf + offset, "%02X", i2cbuf[i]);

	offset += sprintf(buf + offset, "\nPM UID: ");
	start = 1 + VERSION_PM_SW_LEN + VERSION_PM_HW_LEN;
	for (i = start; i < VERSION_PM_UID_LEN + start; i++)
		offset += sprintf(buf + offset, "%02X", i2cbuf[i]);

	offset += sprintf(buf + offset, "\n");

	return offset;
}

static DEVICE_ATTR(pmodversion, S_IRUGO, stm32_pm_version_show, NULL);

static ssize_t stm32_pm_serial_show(struct device *dev,
				   struct device_attribute *attr, char *buf)
{
	int err;
	struct i2c_client *client = to_i2c_client(dev);
	struct stm32_command cmd;
	int i, offset;

	cmd.command = CMD_SERIAL_NUM;
	cmd.status = 0;
	cmd.payload = 0;

	err = stm32_pm_cmd(client, &cmd, i2cbuf, &cmd, i2cbuf,
			   DEVICE_SERIAL_LEN);
	if (err < 0) {
		dev_err(dev, "Failed to send cmd: %d\n", err);
		return err;
	}

	/* Check response status */
	if (cmd.status != 0) {
		pr_err("Invalid response: %d\n", cmd.status);
		return -EIO;
	}

	/* Make sure data is available */
	if (cmd.payload == 0) {
		pr_err("Invalid status response: %d\n", cmd.status);
		return -EIO;
	}

	offset = 0;
	for (i = 0; i < DEVICE_SERIAL_LEN; i++)
		offset += sprintf(buf + offset, "%02X", i2cbuf[i]);

	return offset;
}

static DEVICE_ATTR(pmodserial, S_IRUGO, stm32_pm_serial_show, NULL);

static ssize_t stm32_pm_status_show(struct device *dev,
				   struct device_attribute *attr, char *buf)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct stm32_pm_chip *chip = i2c_get_clientdata(client);

	/* Get the latest status */
	cancel_delayed_work_sync(&chip->status_work);
	stm32_pm_status(&chip->status_work.work);

	if (!chip->status.valid) {
		pr_err("No valid status information\n");
		return -EIO;
	}

	return sprintf(buf, "Power: %d Dim: %d\n"
	     "Latch: %s AirGap: %s DimOutput: %s Dimming: %s "
	     "DimTopology: %s DimPortMode: %s\n"
	     "Active Power: %d mW Voltage: %d mV Current: %d mA Phase: %d deg\n"
	     "MCU temp: %d mC Dim FET temp: %d mC Relay temp: %d mC\n",
	     chip->status.power,
	     chip->status.dim_level,
	     chip->status.latch ? "on" : "off",
	     chip->status.airgap ? "on" : "off",
	     chip->status.dim_output ? "on" : "off",
	     chip->status.dimming ? "enable" : "disable",
	     chip->status.dim_topology ? "forward" : "reverse",
	     chip->status.dim_port ? "phase" : "port",
	     chip->status.pm_power,
	     chip->status.pm_voltage,
	     chip->status.pm_current,
	     chip->status.phase,
	     chip->status.temp_mcu,
	     chip->status.temp_fet,
	     chip->status.temp_relay);
}

static DEVICE_ATTR(pmodstatus, S_IRUGO, stm32_pm_status_show, NULL);

static struct attribute *sysfs_attrs_ctrl[] = {
	&dev_attr_pmodcmd.attr,
	&dev_attr_pmodversion.attr,
	&dev_attr_pmodstatus.attr,
	&dev_attr_pmodserial.attr,
	NULL
};

static const struct attribute_group stm32_pm_attribute_group = {
	.attrs = sysfs_attrs_ctrl,
};

static int stm32_pm_get_temp(void *data, int *t)
{
	struct stm32_pm_chip *chip =
		(struct stm32_pm_chip *) data;

	if (!chip->status.valid) {
		pr_err("%s: No valid status information\n", __func__);
		return -EIO;
	}

	*t = chip->status.temp_fet;
	return 0;
}

static struct thermal_zone_of_device_ops stm32_pm_sensor_ops = {
	.get_temp = stm32_pm_get_temp,
};

static int stm32_pm_update(struct stm32_pm_chip *chip)
{
	int err = 0;
	const struct firmware *fw_entry;
	struct i2c_client *update_client;
	struct stm32 *stm;
	uint32_t write_bytes, read_bytes;
	uint32_t bytes_to_read, bytes_to_write, offset, address;
	uint8_t verify_buf[STM32_MAX_RX_FRAME];

	/* Get firmware from filesystem */
	err = request_firmware(&fw_entry, FIRMWARE_NAME, &chip->client->dev);
	if (err) {
		pr_err("%s: Firmware couldn't be requested\n", __func__);
		return err;
	}

	pr_info("%s: Firmware writing %ld bytes\n", __func__, fw_entry->size);

	update_client = kzalloc(sizeof(*update_client), GFP_KERNEL);
	if (!update_client) {
		err = -ENOMEM;
		goto exit;
	}

	update_client->adapter = chip->client->adapter;
	update_client->addr = I2C_ADDR_UPDATE;

	/* Send init commands to bootloader */
	stm = stm32_init(update_client);
	if (stm == NULL) {
		pr_err("Failed to init update client: %d\n", err);
		err = -EINVAL;
		goto exit1;
	}

	if (fw_entry->size > (stm->dev->fl_end - stm->dev->fl_start)) {
		pr_err("Error: firmware too large (%ld)\n", fw_entry->size);
		err = -EINVAL;
		goto exit1;
	}

	/* Erase all flash */
	err = stm32_mass_erase(stm);
	if (err != 0) {
		pr_err("Failed to erase flash: %d\n", err);
		goto exit1;
	}

	write_bytes = fw_entry->size;
	offset = 0;
	address = stm->dev->fl_start;

	pr_info("Writing %d bytes to 0x%x\n", write_bytes, address);

	while (write_bytes > 0) {
		bytes_to_write = write_bytes;
		if (bytes_to_write > STM32_MAX_TX_FRAME)
			bytes_to_write = STM32_MAX_TX_FRAME;

		err = stm32_write_memory(stm, address + offset,
					 fw_entry->data + offset,
					 bytes_to_write);
		if (err != 0) {
			pr_err("Failed to write %d bytes to address 0x%x\n",
			       bytes_to_write,
			       address + offset);
			goto exit1;
		}

		write_bytes -= bytes_to_write;
		offset += bytes_to_write;
	}

	read_bytes = fw_entry->size;
	offset = 0;
	address = stm->dev->fl_start;

	pr_info("Verifying %d bytes from 0x%x\n", read_bytes, address);

	while (read_bytes > 0) {
		bytes_to_read = read_bytes;
		if (bytes_to_read > STM32_MAX_RX_FRAME)
			bytes_to_read = STM32_MAX_RX_FRAME;

		err = stm32_read_memory(stm, address + offset,
					 verify_buf,
					 bytes_to_read);
		if (err != 0) {
			pr_err("Failed to read %d bytes to address 0x%x\n",
			       bytes_to_read,
			       address + offset);
			goto exit1;
		}

		if (memcmp((fw_entry->data + offset),
				   verify_buf, bytes_to_read) != 0) {
			pr_err("Invalid FW data read from flash\n");
			err = -EINVAL;
			goto exit1;
		}

		read_bytes -= bytes_to_read;
		offset += bytes_to_read;
	}

	pr_info("Firwmare write complete\n");

 exit1:
	kfree(update_client);
 exit:
	release_firmware(fw_entry);

	return err;
}

void stm32_pm_init(struct work_struct *work)
{
	int err;
	int pm_version = -1;
	struct stm32_pm_chip *chip =
		container_of(work, struct stm32_pm_chip, init_work);
	struct stm32_command cmd;
	int retries = MAX_INIT_RETRIES;

	while (--retries) {
		stm32_pm_reset(chip);

		cmd.command = CMD_VERSION;
		cmd.status = 0;
		cmd.payload = 0;

		err = stm32_pm_cmd(chip->client, &cmd, NULL,
					    &cmd, i2cbuf, 32);
		if (err < 0) {
			dev_err(&chip->client->dev, "Failed to send cmd: %d\n",
				err);
			/* Could be stuck in update mode
			 * due to flashing errors
			 */
			goto update;
		}

		/* Check response status */
		if (cmd.status != 0) {
			dev_err(&chip->client->dev, "Invalid response: %d\n",
				cmd.status);
			goto update;
		}

		/* Make sure data is available */
		if (cmd.payload == 0) {
			dev_err(&chip->client->dev,
				"Invalid status response: %d\n",
				cmd.status);
			goto update;
		}

		pm_version = i2cbuf[0];
		if (pm_version == PROTOCOL_VERSION)
			break;

		dev_info(&chip->client->dev, "Starting FW Update: %d -> %d\n",
			 i2cbuf[0], PROTOCOL_VERSION);

		/* Send command to module */
		cmd.command = CMD_UPDATE;
		cmd.status = 0;
		cmd.payload = 0;
		err = i2c_master_send(chip->client, (uint8_t *) &cmd,
				      sizeof(cmd));
		if (err < 0) {
			dev_err(&chip->client->dev,
				"i2c send command failed: err=%d\n", err);
			continue;
		}

update:
		/* Free the PM_INT IRQ and drive the ST BOOT0 pin */
		free_irq(gpio_to_irq(chip->irq_gpio), chip);
		err = gpio_direction_output(chip->irq_gpio, 1);
		if (err)
			dev_err(&chip->client->dev, "Error setting up BOOT0 gpio: %d\n",
					err);

		/* Reset the MCU into bootloader mode */
		stm32_pm_reset(chip);

		/* Set IRQ back into interrupt mode */
		err = gpio_direction_input(chip->irq_gpio);
		if (err)
			dev_err(&chip->client->dev, "Error setting up IRQ gpio: %d\n",
					err);

		/* Re-enable IRQ */
		err = request_irq(gpio_to_irq(chip->irq_gpio),
				stm32_pm_irq,
				IRQF_TRIGGER_FALLING,
				"stm32_pm", chip);
		if (err) {
			dev_err(&chip->client->dev, "could not get IRQ %d: %d\n",
				chip->irq_gpio, err);
		}

		err = stm32_pm_update(chip);
		if (err) {
			dev_err(&chip->client->dev, "Failed to update power module FW\n");
			/* retry after update error */
		}
	}

	if (retries == 0) {
		dev_err(&chip->client->dev, "Failed to init Power Module\n");
		return;
	}

	dev_info(&chip->client->dev, "PM SW Version: %d\n", pm_version);
	chip->init_complete = 1;

	/* Register sysfs entries */
	err = sysfs_create_group(&chip->client->dev.kobj,
				&stm32_pm_attribute_group);
	if (err < 0)
		dev_err(&chip->client->dev, "Sysfs registration failed\n");

	/* Start status polling */
	stm32_pm_status(&chip->status_work.work);

	/* Register with thermal framework */
	if (IS_ERR(thermal_zone_of_sensor_register(&chip->client->dev,
				0,  chip, &stm32_pm_sensor_ops)))
		dev_err(&chip->client->dev,
		       "%s Failed to register thermal sensor\n", __func__);
}

static int stm32_pm_read_temp(struct thermal_dev *tdev, int *temp)
{
	struct stm32_pm_chip *chip =
		container_of(tdev, struct stm32_pm_chip, thermal);

	if (!chip->status.valid) {
		pr_err("%s: No valid status information\n", __func__);
		return -EIO;
	}

	*temp = chip->status.temp_fet;
	return 0;
}

static struct thermal_dev_ops stm32_pm_thermal_fops = {
	.get_temp = stm32_pm_read_temp,
};

static int stm32_pm_probe(struct i2c_client *client,
				const struct i2c_device_id *id)
{
	struct stm32_pm_chip *chip;
	struct device_node *node = NULL;
	int err;
	uint8_t test = 0;

	/* Make sure the device exists */
	err = i2c_master_recv(client, &test, sizeof(test));
	if (err < 0) {
		struct i2c_client update_client;

		/* Check to see if ST is stuck in bootloader */
		memset(&update_client, 0, sizeof(update_client));
		update_client.adapter = client->adapter;
		update_client.addr = I2C_ADDR_UPDATE;

		err = i2c_master_recv(&update_client, &test, sizeof(test));
		if (err < 0)
			return -EINVAL;
	}

	chip = kzalloc(sizeof(*chip), GFP_KERNEL);
	if (!chip)
		return -ENOMEM;

	i2c_set_clientdata(client, chip);
	chip->client = client;

	init_waitqueue_head(&chip->wait);
	mutex_init(&chip->cmd_mutex);

	node = client->dev.of_node;
	if (node == NULL) {
		pr_err("%s: could not find device tree node\n",
			__func__);
		err = -EINVAL;
		goto fail;
	}

	chip->irq_gpio = of_get_named_gpio(node,
					   "status-irq", 0);
	if (chip->irq_gpio <= 0) {
		pr_err("%s: gpio err\n", __func__);
		err = chip->irq_gpio;
		goto fail;
	}

	err = devm_gpio_request_one(&client->dev, chip->irq_gpio,
				    GPIOF_IN, "powermod_irq-gpio");
	if (err) {
		pr_err("%s:%u gpio req failed ret=%d\n",
				__func__, __LINE__, err);
		chip->irq_gpio = -EINVAL;
		goto fail;
	}

	err = request_irq(gpio_to_irq(chip->irq_gpio),
				stm32_pm_irq,
				IRQF_TRIGGER_FALLING,
				"stm32_pm", chip);
	if (err) {
		dev_err(&client->dev, "could not get IRQ %d: %d\n",
			chip->irq_gpio, err);
		goto fail;
	}

	chip->reset_gpio = of_get_named_gpio(node,
					     "pm-reset", 0);
	if (chip->reset_gpio > 0) {
		err = devm_gpio_request_one(&client->dev, chip->reset_gpio,
					    GPIOF_OUT_INIT_HIGH,
					    "powermod_reset-gpio");
		if (err) {
			pr_err("%s:%u reset gpio req failed ret=%d\n",
			       __func__, __LINE__, err);
			chip->reset_gpio = 0;
		}
	} else {
		pr_err("%s: reset gpio err\n", __func__);
		chip->reset_gpio = 0;
	}


	/* Register with thermal framework, don't register with
	 * virtual sensor until communication with PM is established
	 */
	chip->thermal.name = client->dev.of_node->name;
	chip->thermal.dev = &chip->client->dev;
	chip->thermal.dev_ops = &stm32_pm_thermal_fops;
	err = thermal_dev_register(&chip->thermal);
	if (err)
		dev_err(&client->dev, "%s error registering thermal device\n",
			__func__);

	INIT_DELAYED_WORK(&chip->status_work, stm32_pm_status);

	INIT_WORK(&chip->init_work, stm32_pm_init);
	schedule_work(&chip->init_work);

	chip->response_wait = 0;
	INIT_WORK(&chip->warning_work, stm32_pm_handle_warning);

	return err;

fail:
	kfree(chip);
	return err;
}

static int stm32_pm_remove(struct i2c_client *client)
{
	struct stm32_pm_chip *chip = i2c_get_clientdata(client);

	cancel_delayed_work_sync(&chip->status_work);

	if (chip->irq_gpio > 0)
		free_irq(gpio_to_irq(chip->irq_gpio), chip);

	sysfs_remove_group(&chip->client->dev.kobj,
			&stm32_pm_attribute_group);

	kfree(chip);
	return 0;
}

static const struct i2c_device_id stm32_pm_id[] = {
	{"stm32_powermodule", 0 },
	{}
};

MODULE_DEVICE_TABLE(i2c, stm32_pm_id);

static struct i2c_driver stm32_pm_driver = {
	.driver	 = {
		.name	= "stm32_powermodule",
	},
	.probe	  = stm32_pm_probe,
	.remove	  = stm32_pm_remove,
	.id_table = stm32_pm_id,
};

module_i2c_driver(stm32_pm_driver);

MODULE_DESCRIPTION("STM32_PM");
MODULE_AUTHOR("Benjamin Bostwick");
MODULE_LICENSE("GPL v2");
