/*
 * halo.c  --  Amazon Halo network host control driver
 *
 * Copyright 2019 Amazon.com, Inc. or its affiliates.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
 */

#include <linux/init.h>
#include <linux/module.h>
#include <linux/fs.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/errno.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/of_gpio.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/gpio.h>
#include <linux/delay.h>
#include <linux/uaccess.h>
#include <linux/regulator/consumer.h>

#define HALO_DRIVERNAME "halo"
#define HALO_VERSION    "1.0.1"

#define HALO_RESET_DURATION_MS   100

struct halo_gpio {
	unsigned            ready;
	unsigned            number;
	enum of_gpio_flags  flags;
};

struct halo_platform_data {
	struct halo_gpio    gpio_int;
	struct halo_gpio    gpio_reset;
	unsigned            reset_duration_ms;
	struct regulator    *vdd;
	struct regulator    *xltr_en;

};

struct halo_data {
	struct platform_device    *pdev;
	struct halo_platform_data *pdata;

	struct kobject            *kobj;
	struct kobj_attribute     int_kobj_attr;
	unsigned long             int_counter;

	struct kobject            *reset_kobj;
	struct kobj_attribute     reset_kobj_attr;

	int                       irq;
	struct mutex              lock;
};

static ssize_t halo_int_show(struct kobject *kobj, struct kobj_attribute *kobj_attr, char *buf)
{
	struct halo_data *data = container_of(kobj_attr, struct halo_data, int_kobj_attr);

	return sprintf(buf, "%lu\n", data->int_counter);
}

static ssize_t halo_int_store(struct kobject *kobj, struct kobj_attribute *kobj_attr,
			 const char *buf, size_t count)
{
	struct halo_data *data = container_of(kobj_attr, struct halo_data, int_kobj_attr);

	mutex_lock(&data->lock);
	if (buf[0] == '0') {
		if (data->irq)
			disable_irq(data->irq);
		data->int_counter = 0;
	}
	else if (buf[0] == '1') {
		if (data->irq)
			enable_irq(data->irq);
	}
	mutex_unlock(&data->lock);
	return count;
}

static ssize_t halo_reset_show(struct kobject *kobj, struct kobj_attribute *kobj_attr, char *buf)
{
	struct halo_data *data = container_of(kobj_attr, struct halo_data, reset_kobj_attr);
	int ret;
	int val = 0;

	mutex_lock(&data->lock);
	if (data->pdata->gpio_reset.ready) {
		val = gpio_get_value(data->pdata->gpio_reset.number);

		if (data->pdata->gpio_reset.flags & OF_GPIO_ACTIVE_LOW)
			val = !val;
	}
	ret = sprintf(buf, "%d\n", val);
	mutex_unlock(&data->lock);
	return ret;
}

static ssize_t halo_reset_store(struct kobject *kobj, struct kobj_attribute *kobj_attr,
			 const char *buf, size_t count)
{
	struct halo_data *data = container_of(kobj_attr, struct halo_data, reset_kobj_attr);
	int val = 0;

	mutex_lock(&data->lock);
	if (data->pdata->gpio_reset.ready) {
		if (buf[0] == '1') {
			val = (data->pdata->gpio_reset.flags & OF_GPIO_ACTIVE_LOW) ? 0 : 1;
			gpio_set_value(data->pdata->gpio_reset.number, val);
		}
		else if (buf[0] == '0') {
			val = (data->pdata->gpio_reset.flags & OF_GPIO_ACTIVE_LOW) ? 1 : 0;
			gpio_set_value(data->pdata->gpio_reset.number, val);
		}
		else {
			val = (data->pdata->gpio_reset.flags & OF_GPIO_ACTIVE_LOW) ? 0 : 1;
			gpio_set_value(data->pdata->gpio_reset.number, val);
			mdelay(data->pdata->reset_duration_ms);
			val = !val;
			gpio_set_value(data->pdata->gpio_reset.number, val);
		}
		gpio_direction_output(data->pdata->gpio_reset.number, val);
	}
	mutex_unlock(&data->lock);
	return count;
}

static irqreturn_t halo_irq_handler(int irq, void *dev_id)
{
	struct halo_data *data = dev_id;

	mutex_lock(&data->lock);
	data->int_counter++;
	if (data->kobj)
		sysfs_notify(data->kobj, NULL, "event");
	mutex_unlock(&data->lock);

	return IRQ_HANDLED;
}

static const struct of_device_id halo_of_match[] = {
	{ .compatible = "amzn,halo-net" },
	{},
};
MODULE_DEVICE_TABLE(of, halo_of_match);

static int halo_suspend(struct platform_device *pdev, pm_message_t state)
{
	struct halo_data *data = platform_get_drvdata(pdev);

	enable_irq_wake(data->irq);
	return 0;
}

static int halo_resume(struct platform_device *pdev)
{
	struct halo_data *data = platform_get_drvdata(pdev);

	disable_irq_wake(data->irq);
	return 0;
}

static int halo_probe(struct platform_device *pdev)
{
	int ret;
	struct halo_platform_data *pdata = dev_get_platdata(&pdev->dev);
	struct device_node *node = pdev->dev.of_node;
	struct regulator *vdd;
	struct regulator *xltr_en;
	struct halo_data *data;
	unsigned long irqflags;

	if (!of_match_device(halo_of_match, &pdev->dev)) {
		dev_err(&pdev->dev, "No match device found\n");
		return -ENODEV;
	}

	if (!pdata) {
		pdata = devm_kzalloc(&pdev->dev, sizeof(struct halo_platform_data), GFP_KERNEL);
		if (!pdata)
			return -ENOMEM;

		pdata->gpio_reset.number = of_get_named_gpio_flags(node, "reset-gpio", 0, &pdata->gpio_reset.flags);
		if (IS_ERR_VALUE(pdata->gpio_reset.number)) {
			dev_warn(&pdev->dev, "No reset GPIO\n");
		} else {
			pdata->gpio_reset.ready = 1;
		}

		ret = of_property_read_u32(node, "reset_duration_ms", &pdata->reset_duration_ms);
		if (ret < 0) {
			pdata->reset_duration_ms = HALO_RESET_DURATION_MS;
		}

		pdata->gpio_int.number = of_get_named_gpio_flags(node, "int-gpio", 0, &pdata->gpio_int.flags);
		if (IS_ERR_VALUE(pdata->gpio_int.number)) {
			dev_warn(&pdev->dev, "No interrupt GPIO\n");
		} else {
			pdata->gpio_int.ready = 1;
		}

		vdd = devm_regulator_get_optional(&pdev->dev, "vdd");
		if (!IS_ERR(vdd)) {
			ret = regulator_enable(vdd);
			if (ret) {
		        dev_err(&pdev->dev, "Failed to turn on vdd\n");
		        return ret;
			}
			pdata->vdd = vdd;
		}

		xltr_en = devm_regulator_get_optional(&pdev->dev, "xltr_en");
		if (!IS_ERR(xltr_en)) {
			ret = regulator_enable(xltr_en);
			if (ret) {
		        dev_err(&pdev->dev, "Failed to turn on xltr_en\n");
		        return ret;
			}
			pdata->xltr_en = xltr_en;
		}
	}

	data = devm_kzalloc(&pdev->dev, sizeof(struct halo_data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	data->pdev = pdev;
	data->pdata = pdata;
	platform_set_drvdata(pdev, data);

	mutex_init(&data->lock);

	if (pdata->gpio_reset.ready || pdata->gpio_int.ready) {
	    data->kobj = kobject_create_and_add("halo", kernel_kobj);
		if (!data->kobj) {
	        dev_err(&pdev->dev, "Failed to create kobject\n");
			return -ENOMEM;
		}
	}

	if (pdata->gpio_reset.ready) {
		ret = devm_gpio_request(&pdev->dev, pdata->gpio_reset.number, "gpio_reset");
		if (ret) {
			dev_err(&pdev->dev, "Failed to gpio request for gpio_reset\n");
			return ret;
		}
		// Set direction as input. So the pin could be controled by externals
		gpio_direction_input(pdata->gpio_reset.number);

		sysfs_attr_init(&data->reset_kobj_attr.attr);
		data->reset_kobj_attr.attr.name = "reset";
		data->reset_kobj_attr.attr.mode = S_IRUGO | S_IWUSR;
		data->reset_kobj_attr.show = halo_reset_show;
		data->reset_kobj_attr.store = halo_reset_store;
		ret = sysfs_create_file(data->kobj, &data->reset_kobj_attr.attr);
		if (ret != 0) {
	        dev_err(&pdev->dev, "Failed to create sysfs file /sys/kernel/halo/reset (%d)\n", ret);
	        return ret;
	    }
	}

	if (pdata->gpio_int.ready) {
		ret = devm_gpio_request(&pdev->dev, pdata->gpio_int.number, "gpio_int");
		if (ret) {
			dev_err(&pdev->dev, "Failed to gpio request for gpio_int\n");
			return ret;
		}
		gpio_direction_input(pdata->gpio_int.number);

		sysfs_attr_init(&data->int_kobj_attr.attr);
		data->int_kobj_attr.attr.name = "event";
		data->int_kobj_attr.attr.mode = S_IRUGO | S_IWUSR;
		data->int_kobj_attr.show = halo_int_show;
		data->int_kobj_attr.store = halo_int_store;
		ret = sysfs_create_file(data->kobj, &data->int_kobj_attr.attr);
		if (ret) {
	        dev_err(&pdev->dev, "Failed to create sysfs file /sys/kernel/halo/event (%d)\n", ret);
	        return ret;
	    }

		data->irq = gpio_to_irq(pdata->gpio_int.number);
		irqflags = (data->pdata->gpio_int.flags & OF_GPIO_ACTIVE_LOW)
						? IRQF_TRIGGER_FALLING : IRQF_TRIGGER_RISING;
		ret = devm_request_threaded_irq(&pdev->dev, data->irq, NULL, halo_irq_handler,
						irqflags | IRQF_ONESHOT, "halo_irq", data);
		if (ret < 0) {
			dev_err(&pdev->dev, "Failed to request halo_irq(%d)\n", data->irq);
			return -ENODEV;
		}
	}

	dev_info(&pdev->dev, "Halo Network Driver version " HALO_VERSION " ready\n");
	return 0;
}

static int halo_remove(struct platform_device *pdev)
{
	struct halo_data *data = platform_get_drvdata(pdev);

	// Set direction as input. So the pin could be controled by externals
	if (data->pdata->gpio_reset.ready)
		gpio_direction_input(data->pdata->gpio_reset.number);

	return 0;
}

static struct platform_driver halo_driver = {
	.driver = {
		.name = HALO_DRIVERNAME,
		.owner  = THIS_MODULE,
#ifdef CONFIG_OF
		.of_match_table = of_match_ptr(halo_of_match),
#endif
	},
	.suspend = halo_suspend,
	.resume = halo_resume,
	.probe = halo_probe,
	.remove = halo_remove,
};

module_platform_driver(halo_driver);

MODULE_DESCRIPTION("Amazon Halo Network Driver");
MODULE_AUTHOR("Amazon Lab126");
MODULE_LICENSE("GPL");
MODULE_VERSION(HALO_VERSION);
MODULE_ALIAS("platform:halo");
