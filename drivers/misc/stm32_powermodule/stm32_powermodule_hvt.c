/*
 *
 * stm32_powermodule_hvt.c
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

#include <linux/thermal.h>
#include <linux/thermal_framework.h>

/* PM SW Version compatible with this driver */
#define PROTOCOL_VERSION     10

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
};

struct stm32_powermodule_chip {
	struct i2c_client		*client;
	int                             irq_gpio;
	struct mutex			cmd_mutex; /* avoid parallel access */
	wait_queue_head_t		wait;
	struct completion               response_ready;
	struct work_struct              init_work;
	struct delayed_work             status_work;
	struct pm_status                status;
	struct thermal_dev              thermal;
};

#define CMD_AUTH        1
#define CMD_AUTH_SIGN   2
#define CMD_STATUS      3
#define CMD_DIM         4
#define CMD_POWER       5
#define CMD_LOAD_METHOD 6
#define CMD_DIM_TOPO    7
#define CMD_RAMP_RATE   8
#define CMD_SERIAL_NUM  9
#define CMD_LED_TEST    10
#define CMD_UART_CMD    11
#define CMD_VERSION     12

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

#define STATUS_LEN              15

#define STATUS_BYTE_ON          0
#define STATUS_BYTE_DIM         1
#define STATUS_BYTE_LOAD        2
#define STATUS_BYTE_POWER       3
#define STATUS_BYTE_VOLTAGE     5
#define STATUS_BYTE_CURRENT     7
#define STATUS_BYTE_PHASE       9
#define STATUS_BYTE_TEMP_MCU    11
#define STATUS_BYTE_TEMP_FET    13

#define VERSION_LEN        21

#define VERSION_PM_SW_LEN  4
#define VERSION_PM_HW_LEN  4
#define VERSION_PM_UID_LEN 12

#define DEVICE_SERIAL_LEN  16

static irqreturn_t stm32_powermodule_irq(int irq, void *data)
{
	struct stm32_powermodule_chip *chip = data;

	complete(&chip->response_ready);

	return IRQ_HANDLED;
}

static int stm32_powermodule_cmd(struct i2c_client *client,
				 struct stm32_command *cmd,
				 uint8_t *snd_data,
				 struct stm32_command *status,
				 uint8_t *rcv_data, uint16_t rcv_len)
{
	int err;
	struct stm32_powermodule_chip *chip = i2c_get_clientdata(client);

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
		pr_err("i2c response receive command failed: err=%d\n", err);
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
	mutex_unlock(&chip->cmd_mutex);

	return err;
}

void stm32_powermodule_status(struct work_struct *work)
{
	int err;
	struct stm32_powermodule_chip *chip =
		container_of(work, struct stm32_powermodule_chip,
			     status_work.work);
	uint8_t i2cbuf[32];
	struct stm32_command cmd;

	memset(&chip->status, 0, sizeof(chip->status));

	cmd.command = CMD_STATUS;
	cmd.status = 0;
	cmd.payload = 0;

	err = stm32_powermodule_cmd(chip->client, &cmd, i2cbuf, &cmd, i2cbuf,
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

	schedule_delayed_work(&chip->status_work,
		      msecs_to_jiffies(STATUS_INTERVAL));
}

static ssize_t stm32_powermodule_cmd_store(struct device *dev,
				  struct device_attribute *attr,
				  const char *buf, size_t len)
{
	int err;
	struct i2c_client *client = to_i2c_client(dev);
	char *str;
	long value;
	uint8_t i2cbuf[32];
	struct stm32_command cmd;

	str = strsep((char **) &buf, " ");
	if (!str)
		return -EINVAL;

	if (strncmp(str, "POWER", len) == 0) {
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

	} else if (strncmp(str, "LED_TEST", len) == 0) {
		str = strsep((char **) &buf, " ");
		if (!str) {
			pr_err("Invalid LED_TEST param\n");
			return -EINVAL;
		}

		err = kstrtol(str, 0, &value);
		if (err != 0) {
			pr_err("Invalid LED_TEST param conversion: err=%d\n",
			       err);
			return err;
		} else if ((value != POWER_OFF) && (value != POWER_ON)) {
			pr_err("Invalid LED_TEST param: %ld\n", value);
			return -EINVAL;
		}

		i2cbuf[0] = (uint8_t) value;

		str = strsep((char **) &buf, " ");
		if (!str) {
			pr_err("Invalid LED_TEST param\n");
			return -EINVAL;
		}

		err = kstrtol(str, 0, &value);
		if (err != 0) {
			pr_err("Invalid LED_TEST param conversion: err=%d\n",
			       err);
			return err;
		} else if ((value != POWER_OFF) && (value != POWER_ON)) {
			pr_err("Invalid LED_TEST param: %ld\n", value);
			return -EINVAL;
		}

		i2cbuf[1] = (uint8_t) value;

		dev_info(dev, "LED_TEST: %d %d\n", i2cbuf[0], i2cbuf[2]);

		cmd.command = CMD_LED_TEST;
		cmd.status = 0;
		cmd.payload = 2;
	} else {
		dev_err(dev, "Invalid command: %s\n", str);
		return -EINVAL;
	}

	err = stm32_powermodule_cmd(client, &cmd, i2cbuf, &cmd, NULL, 0);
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
		   stm32_powermodule_cmd_store);

static ssize_t stm32_powermodule_version_show(struct device *dev,
				   struct device_attribute *attr, char *buf)
{
	int err;
	struct i2c_client *client = to_i2c_client(dev);
	uint8_t i2cbuf[VERSION_LEN];
	struct stm32_command cmd;
	int i, offset, start;

	cmd.command = CMD_VERSION;
	cmd.status = 0;
	cmd.payload = 0;

	err = stm32_powermodule_cmd(client, &cmd, i2cbuf, &cmd, i2cbuf,
				    VERSION_LEN);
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

static DEVICE_ATTR(pmodversion, S_IRUGO, stm32_powermodule_version_show, NULL);

static ssize_t stm32_powermodule_serial_show(struct device *dev,
				   struct device_attribute *attr, char *buf)
{
	int err;
	struct i2c_client *client = to_i2c_client(dev);
	uint8_t i2cbuf[DEVICE_SERIAL_LEN];
	struct stm32_command cmd;
	int i, offset;

	cmd.command = CMD_SERIAL_NUM;
	cmd.status = 0;
	cmd.payload = 0;

	err = stm32_powermodule_cmd(client, &cmd, i2cbuf, &cmd, i2cbuf,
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

static DEVICE_ATTR(pmodserial, S_IRUGO, stm32_powermodule_serial_show, NULL);

static ssize_t stm32_powermodule_status_show(struct device *dev,
				   struct device_attribute *attr, char *buf)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct stm32_powermodule_chip *chip = i2c_get_clientdata(client);

	/* Get the latest status */
	cancel_delayed_work_sync(&chip->status_work);
	stm32_powermodule_status(&chip->status_work.work);

	if (!chip->status.valid) {
		pr_err("No valid status information\n");
		return -EIO;
	}

	return sprintf(buf, "Power: %d Dim: %d\n"
	     "Latch: %s AirGap: %s DimOutput: %s Dimming: %s "
	     "DimTopology: %s DimPortMode: %s\n"
	     "Active Power: %d mW Voltage: %d mV Current: %d mA Phase: %d deg\n"
	     "MCU temp: %d mC Dim FET temp: %d mC\n",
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
	     chip->status.temp_fet);
}

static DEVICE_ATTR(pmodstatus, S_IRUGO, stm32_powermodule_status_show, NULL);

static struct attribute *sysfs_attrs_ctrl[] = {
	&dev_attr_pmodcmd.attr,
	&dev_attr_pmodversion.attr,
	&dev_attr_pmodstatus.attr,
	&dev_attr_pmodserial.attr,
	NULL
};

static const struct attribute_group stm32_powermodule_attribute_group = {
	.attrs = sysfs_attrs_ctrl,
};

static int stm32_powermodule_get_temp(void *data, int *t)
{
	struct stm32_powermodule_chip *chip =
		(struct stm32_powermodule_chip *) data;

	if (!chip->status.valid) {
		pr_err("%s: No valid status information\n", __func__);
		return -EIO;
	}

	*t = chip->status.temp_fet;
	return 0;
}

static struct thermal_zone_of_device_ops stm32_powermodule_sensor_ops = {
	.get_temp = stm32_powermodule_get_temp,
};

void stm32_powermodule_init(struct work_struct *work)
{
	int err;
	struct stm32_powermodule_chip *chip =
		container_of(work, struct stm32_powermodule_chip, init_work);
	uint8_t i2cbuf[32];
	struct stm32_command cmd;

	cmd.command = CMD_VERSION;
	cmd.status = 0;
	cmd.payload = 0;

	err = stm32_powermodule_cmd(chip->client, &cmd, NULL,
				    &cmd, i2cbuf, 32);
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

	if (i2cbuf[0] < PROTOCOL_VERSION) {
		pr_err("Invalid protocol version.  Required: %d Recevied: %d\n",
		       PROTOCOL_VERSION, i2cbuf[0]);
		return;
	}

	pr_info("PM SW Version: %d\n", i2cbuf[0]);

	/* Start status polling */
	stm32_powermodule_status(&chip->status_work.work);

	/* Register with thermal framework */
	if (IS_ERR(thermal_zone_of_sensor_register(&chip->client->dev,
				0,  chip, &stm32_powermodule_sensor_ops)))
		pr_err("%s Failed to register thermal sensor\n", __func__);
}

static int stm32_powermodule_read_temp(struct thermal_dev *tdev, int *temp)
{
	struct stm32_powermodule_chip *chip =
		container_of(tdev, struct stm32_powermodule_chip, thermal);

	if (!chip->status.valid) {
		pr_err("%s: No valid status information\n", __func__);
		return -EIO;
	}

	*temp = chip->status.temp_fet;
	return 0;
}

static struct thermal_dev_ops stm32_powermodule_thermal_fops = {
	.get_temp = stm32_powermodule_read_temp,
};

static int stm32_powermodule_probe(struct i2c_client *client,
				const struct i2c_device_id *id)
{
	struct stm32_powermodule_chip *chip;
	struct device_node *node = NULL;
	int err;
	uint8_t test = 0;

	/* Make sure the device exists */
	err = i2c_master_recv(client, &test, sizeof(test));
	if (err < 0)
		return -EINVAL;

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
		return -EINVAL;
	}

	chip->irq_gpio = of_get_named_gpio(node,
					   "status-irq", 0);
	if (chip->irq_gpio <= 0) {
		pr_err("%s: gpio err\n", __func__);
		return chip->irq_gpio;
	}

	err = devm_gpio_request_one(&client->dev, chip->irq_gpio,
				    GPIOF_IN, "powermod_irq-gpio");
	if (err) {
		pr_err("%s:%u gpio req failed ret=%d\n",
				__func__, __LINE__, err);
		chip->irq_gpio = -EINVAL;
		return err;
	}

	err = sysfs_create_group(&client->dev.kobj,
				&stm32_powermodule_attribute_group);
	if (err < 0) {
		dev_err(&chip->client->dev, "Sysfs registration failed\n");
		goto fail1;
	}

	err = request_irq(gpio_to_irq(chip->irq_gpio),
				stm32_powermodule_irq,
				IRQF_TRIGGER_FALLING,
				"stm32_powermodule", chip);
	if (err) {
		dev_err(&client->dev, "could not get IRQ %d: %d\n",
			chip->irq_gpio, err);
		goto fail2;
	}

	/* Register with thermal framework, don't register with
	 * virtual sensor until communication with PM is established
	 */
	chip->thermal.name = client->dev.of_node->name;
	chip->thermal.dev = &chip->client->dev;
	chip->thermal.dev_ops = &stm32_powermodule_thermal_fops;
	err = thermal_dev_register(&chip->thermal);
	if (err)
		dev_err(&client->dev, "%s error registering thermal device\n",
			__func__);

	INIT_DELAYED_WORK(&chip->status_work, stm32_powermodule_status);

	INIT_WORK(&chip->init_work, stm32_powermodule_init);
	schedule_work(&chip->init_work);

	return err;
fail2:
	sysfs_remove_group(&chip->client->dev.kobj,
			&stm32_powermodule_attribute_group);
fail1:
	kfree(chip);
	return err;
}

static int stm32_powermodule_remove(struct i2c_client *client)
{
	struct stm32_powermodule_chip *chip = i2c_get_clientdata(client);

	cancel_delayed_work_sync(&chip->status_work);

	if (chip->irq_gpio > 0)
		free_irq(gpio_to_irq(chip->irq_gpio), chip);

	sysfs_remove_group(&chip->client->dev.kobj,
			&stm32_powermodule_attribute_group);

	kfree(chip);
	return 0;
}

static const struct i2c_device_id stm32_powermodule_id[] = {
	{"stm32_pmod_hvt", 0 },
	{}
};

MODULE_DEVICE_TABLE(i2c, stm32_powermodule_id);

static struct i2c_driver stm32_powermodule_driver = {
	.driver	 = {
		.name	= "stm32_pmod_hvt",
	},
	.probe	  = stm32_powermodule_probe,
	.remove	  = stm32_powermodule_remove,
	.id_table = stm32_powermodule_id,
};

module_i2c_driver(stm32_powermodule_driver);

MODULE_DESCRIPTION("STM32_POWERMODULE");
MODULE_AUTHOR("Benjamin Bostwick");
MODULE_LICENSE("GPL v2");
