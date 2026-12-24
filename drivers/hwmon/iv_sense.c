/*
 * Copyright 2021 Amazon Technologies, Inc. All Rights Reserved.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 */

#include <linux/kmod.h>
#include <linux/slab.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/err.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/of_gpio.h>
#include <linux/delay.h>
#include <linux/mutex.h>

#include <linux/iio/iio.h>
#include <linux/iio/machine.h>
#include <linux/iio/driver.h>
#include <linux/iio/consumer.h>

#include <linux/hwmon.h>
#include <linux/hwmon-sysfs.h>

#define MAX_REFERENCE_VOLTAGE 1.5
#define MICRO_CONVERSION 1000000
#define MILLI_CONVERSION 1000
#define ADC_MAX_COUNT 4096
#define VOLT_STEP ((MAX_REFERENCE_VOLTAGE * MICRO_CONVERSION) / ADC_MAX_COUNT)

enum iv_sel_mode {
	/* When GPIO is set to 0 = Read Current, 1 = Read Voltage */
	IV_SEL_MODE_CURRENT,
	IV_SEL_MODE_VOLTAGE
};

struct iv_sense_platform_data {
	int iv_gpio;
	int vdivres1;
	int vdivres2;
	struct iio_channel *chan;
	struct mutex mutex;
	enum iv_sel_mode last_sel;
};

static int iv_adc_iio_read(struct iv_sense_platform_data *pdata)
{
	struct iio_channel *channel = pdata->chan;
	int raw, ret;

	ret = iio_read_channel_raw(channel, &raw);
	if (ret < 0) {
		pr_err("read channel() error: %d\n", ret);
		return ret;
	}
	return raw;
}

static int iv_sel_ctrl(struct iv_sense_platform_data *pdata, struct device *dev, enum iv_sel_mode mux_sel)
{
	mutex_lock(&pdata->mutex);
	if (mux_sel == IV_SEL_MODE_CURRENT && pdata->last_sel != IV_SEL_MODE_CURRENT) {
		/* HW team determined settle time when changing GPIO value from high->low is 9 ms */
		gpio_set_value(pdata->iv_gpio, IV_SEL_MODE_CURRENT);
		pdata->last_sel = mux_sel;
		msleep(9);
	}
	else if (mux_sel == IV_SEL_MODE_VOLTAGE && pdata->last_sel != IV_SEL_MODE_VOLTAGE) {
		/* HW team determined settle time when changing GPIO value from low->high is 1 ms */
		gpio_set_value(pdata->iv_gpio, IV_SEL_MODE_VOLTAGE);
		pdata->last_sel = mux_sel;
		msleep(1);
	}
	mutex_unlock(&pdata->mutex);
	return 0;
}

static int convert_to_volt(int raw)
{
	int vout;

	vout = (int)VOLT_STEP * raw;
	return vout;
}

static int voltage_divider(int vout, int vdivres1, int vdivres2)
{
	int vin;

	if ((vdivres2 * MILLI_CONVERSION) < (vdivres1 + vdivres2))
		return -ERANGE;

	/* Math for voltage divider + uV to mV conversion */
	vin = (vout) / ((vdivres2 * MILLI_CONVERSION) / (vdivres1 + vdivres2));
	return vin;
}

static ssize_t show_i_sense(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	int raw, vout;
	enum iv_sel_mode mux_sel = IV_SEL_MODE_CURRENT;
	struct iv_sense_platform_data *pdata = dev_get_drvdata(dev);

	iv_sel_ctrl(pdata, dev, mux_sel);
	raw = iv_adc_iio_read(pdata);
	if (raw < 0)
		return raw;

	/* Amp = Volt */
	vout = convert_to_volt(raw);
	/* Converts uA to mA */
	vout = vout / MILLI_CONVERSION;

	/* Outputs Current in mA */
	return sprintf(buf, "%d\n", vout);
}

static ssize_t show_v_sense(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	int raw, vout, vin;
	enum iv_sel_mode mux_sel = IV_SEL_MODE_VOLTAGE;
	struct iv_sense_platform_data *pdata = dev_get_drvdata(dev);

	iv_sel_ctrl(pdata, dev, mux_sel);
	raw = iv_adc_iio_read(pdata);
	if (raw < 0)
		return raw;

	vout = convert_to_volt(raw);
	vin = voltage_divider(vout, pdata->vdivres1, pdata->vdivres2);

	/* Outputs Voltage in mV */
	return sprintf(buf, "%d\n", vin);
}

static SENSOR_DEVICE_ATTR(curr1_input, S_IRUGO, show_i_sense, NULL, 0);
static SENSOR_DEVICE_ATTR(in1_input, S_IRUGO, show_v_sense, NULL, 0);

static struct attribute *iv_attrs[] = {
	&sensor_dev_attr_curr1_input.dev_attr.attr,
	&sensor_dev_attr_in1_input.dev_attr.attr,
	NULL,
};
ATTRIBUTE_GROUPS(iv);

static const struct of_device_id iv_match[] = {
	{ .compatible = "amazon,iv-sense-adc" },
	{ },
};
MODULE_DEVICE_TABLE(of, iv_match);

static int iv_sense_parse_dt(struct device *dev)
{
	struct iio_channel *chan;
	struct iv_sense_platform_data *pdata;
	struct device_node *np = dev->of_node;
	int ret, vdivres1, vdivres2, iv_gpio;
	enum iio_chan_type type;
	enum of_gpio_flags flags;
	enum iv_sel_mode init_sel;

	if (!np)
		return -ENODEV;

	chan = devm_iio_channel_get(dev, NULL);
	if (IS_ERR(chan))
		return PTR_ERR(chan);

	ret = iio_get_channel_type(chan, &type);
	if (ret < 0)
		return ret;

	if (type != IIO_VOLTAGE)
		return -EINVAL;

	iv_gpio = of_get_named_gpio_flags(dev->of_node, "iv-sense-sel", 0, &flags);
	if (!gpio_is_valid(iv_gpio)) {
		pr_err("%s: Failed to get iv gpio from dts %d!\n", __func__, iv_gpio);
		return -EINVAL;
	}

	if (flags & OF_GPIO_ACTIVE_LOW)
		init_sel = IV_SEL_MODE_VOLTAGE;
	else
		init_sel = IV_SEL_MODE_CURRENT;

	ret = devm_gpio_request_one(dev, iv_gpio, init_sel, "iv-enable");
	if (ret < 0) {
		pr_err("%s: Failed to enable gpio! %d\n", __func__, ret);
		return ret;
	}

	ret = of_property_read_u32(np, "vdivres1", &vdivres1);
	if (ret < 0) {
		pr_err("%s: Failed to get Voltage Divider Resistor 1 from dts!\n", __func__);
		return ret;
	}

	ret = of_property_read_u32(np, "vdivres2", &vdivres2);
	if (ret < 0) {
		pr_err("%s: Failed to get Voltage Divider Resistor 2 from dts!\n", __func__);
		return ret;
	}

	if (vdivres1 < vdivres2) {
		pr_err("%s: Incorrect Resistor Values!\n", __func__);
		return -EINVAL;
	}

	if (vdivres1 == 0 && vdivres2 == 0) {
		pr_err("%s: Resistor Values are 0!\n", __func__);
		return -EINVAL;
	}

	pdata = dev_get_drvdata(dev);
	if(!pdata)
		return -ENOMEM;

	pdata->vdivres1 = vdivres1;
	pdata->vdivres2 = vdivres2;
	pdata->iv_gpio = iv_gpio;
	pdata->chan = chan;
	pdata->last_sel = init_sel;

	return 0;
}

static int iv_sense_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device *hwmon_dev;
	struct iv_sense_platform_data *pdata;
	const struct of_device_id *of_id = of_match_device(of_match_ptr(iv_match), dev);
	const struct platform_device_id *pdev_id;
	int ret;

	pdata = devm_kzalloc(dev, sizeof(*pdata), GFP_KERNEL);
	if (!pdata)
		return -ENOMEM;
	dev_set_drvdata(dev, pdata);

	mutex_init(&pdata->mutex);

	ret = iv_sense_parse_dt(dev);
	if (ret < 0)
		return ret;

	pdev_id = of_id ? of_id->data : platform_get_device_id(pdev);
	hwmon_dev = devm_hwmon_device_register_with_groups(dev, pdev_id->name, pdata, iv_groups);
	if (IS_ERR(hwmon_dev)) {
		dev_err(dev, "unable to register as hwmon device.\n");
		return PTR_ERR(hwmon_dev);
	}
	dev_info(dev, "Current Sensor successfully probed.\n");

	return 0;
}

static struct platform_driver iv_sense_driver = {
	.driver = {
		.name = "iv-sense",
		.of_match_table = of_match_ptr(iv_match),
	},
	.probe = iv_sense_probe,
};

module_platform_driver(iv_sense_driver);

MODULE_DESCRIPTION("IV_SENSE Driver");