// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2022 Amazon.com Inc.
 */

#define pr_fmt(fmt) "led-sku-bias: " fmt

#include <linux/io.h>
#include <linux/init.h>
#include <linux/mutex.h>
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/of_gpio.h>
#include <linux/of_platform.h>

#define LED_SKU_BIAS_STATUS_ENABLED (1)
#define LED_SKU_BIAS_STATUS_DISABLED (0)

#define LED_SKU_BIAS_CONTROL_ENABLE (1)
#define LED_SKU_BIAS_CONTROL_DISABLE (0)

struct led_sku_bias_priv {
	struct mutex lock;
	struct pinctrl *pinctrl;
	int led_sku_bias_status;
	struct pinctrl_state *pins_sku_bias_disable;
	struct pinctrl_state *pins_sku_bias_enable;
};

static ssize_t led_sku_bias_store(struct device *dev,
				  struct device_attribute *attr,
				  const char *buf, size_t len)
{
	int ret, sku_bias_control;
	struct platform_device *pdev = to_platform_device(dev);
	struct led_sku_bias_priv *priv = platform_get_drvdata(pdev);

	ret = kstrtoint(buf, 10, &sku_bias_control);
	if (ret) {
		dev_err(dev, "Invalid input for sku_bias_control, ret=%d\n",
			ret);
		return ret;
	}
	mutex_lock(&priv->lock);
	if (sku_bias_control == LED_SKU_BIAS_CONTROL_ENABLE) {
		ret = pinctrl_select_state(priv->pinctrl,
					   priv->pins_sku_bias_enable);
		if (ret)
			goto mutex_unlock_return;

		priv->led_sku_bias_status = LED_SKU_BIAS_STATUS_ENABLED;
	} else if (sku_bias_control == LED_SKU_BIAS_CONTROL_DISABLE) {
		ret = pinctrl_select_state(priv->pinctrl,
					   priv->pins_sku_bias_disable);
		if (ret)
			goto mutex_unlock_return;

		priv->led_sku_bias_status = LED_SKU_BIAS_CONTROL_DISABLE;
	} else {
		dev_err(dev, "Invalid input for led_sku_bias, received=%d\n",
			sku_bias_control);
		ret = -EINVAL;
		goto mutex_unlock_return;
	}

	ret = len;

mutex_unlock_return:
	mutex_unlock(&priv->lock);
	return ret;
}

static ssize_t led_sku_bias_show(struct device *dev,
				 struct device_attribute *attr, char *buf)
{
	int ret = 0;
	struct platform_device *pdev = to_platform_device(dev);
	struct led_sku_bias_priv *priv = platform_get_drvdata(pdev);

	mutex_lock(&priv->lock);
	ret = sprintf(buf, "%d\n", priv->led_sku_bias_status);
	mutex_unlock(&priv->lock);

	return ret;
}

static DEVICE_ATTR_RW(led_sku_bias);

static const struct of_device_id led_sku_bias_of_table[] = {
	{ .compatible = "led-sku-bias", },
	{ },
};
MODULE_DEVICE_TABLE(of, led_sku_bias_of_table);

static int led_sku_bias_probe(struct platform_device *pdev)
{
	int ret;
	struct led_sku_bias_priv *priv;
	struct device *dev = &pdev->dev;

	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	platform_set_drvdata(pdev, priv);

	/* Get pinctrl for LED SKU Bias*/
	priv->pinctrl = devm_pinctrl_get(dev);
	ret = IS_ERR(priv->pinctrl);
	if (ret) {
		pr_err("Failed to get pinctrl. ret=%d\n", ret);
		return ret;
	}

	/* Prepare handles to the enabled and disabled states*/
	priv->pins_sku_bias_disable =
		pinctrl_lookup_state(priv->pinctrl, "sku_bias_disabled");
	priv->pins_sku_bias_enable =
		pinctrl_lookup_state(priv->pinctrl, "sku_bias_enabled");

	if ((ret = IS_ERR(priv->pins_sku_bias_disable)) ||
	    (ret = IS_ERR(priv->pins_sku_bias_enable))) {
		pr_err("Couldn't lookup pinctrl states. ret=%d\n", ret);
		return ret;
	}

	if (device_property_read_bool(dev, "sku-bias-default-enabled")) {
		priv->led_sku_bias_status = LED_SKU_BIAS_STATUS_ENABLED;
		dev_warn(dev, "Found sku-bias-default-enabled property. LED SKU Bias is enabled by default on bootup.\n");
	} else {
		dev_warn(dev, "Unable to find optional sku-bias-default-enabled property. Assuming LED SKU Bias is disabled by default on bootup.\n");
	}

	ret = device_create_file(dev, &dev_attr_led_sku_bias);
	if (ret) {
		pr_err("failed to create device file = %d\n", ret);
		return ret;
	}

	mutex_init(&priv->lock);

	return 0;
}

static int led_sku_bias_remove(struct platform_device *pdev)
{
	struct led_sku_bias_priv *priv;
	struct device *dev = &pdev->dev;

	priv = platform_get_drvdata(pdev);

	device_remove_file(dev, &dev_attr_led_sku_bias);

	mutex_destroy(&priv->lock);

	return 0;
}

static struct platform_driver led_sku_bias_driver = {
	.probe = led_sku_bias_probe,
	.remove = led_sku_bias_remove,
	.driver = {
		.name = "led-sku-bias",
		.of_match_table = of_match_ptr(led_sku_bias_of_table),
	},
};

static int __init led_sku_bias_init(void)
{
	return platform_driver_register(&led_sku_bias_driver);
}

static void __exit led_sku_bias_exit(void)
{
	platform_driver_unregister(&led_sku_bias_driver);
}

module_init(led_sku_bias_init);
module_exit(led_sku_bias_exit);
MODULE_LICENSE("GPL v2");
