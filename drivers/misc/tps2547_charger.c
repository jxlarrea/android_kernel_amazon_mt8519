/*
 * tps2547_charger.c
 *
 * Copyright (C) 2019 Amazon.com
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
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/slab.h>
#include <linux/sysfs.h>
#include <linux/kobject.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/delay.h>
#include <linux/sched.h>
#include <linux/wait.h>

struct tps2547_driver {
	struct pinctrl *pinctrl;
	struct pinctrl_state *enable;
	struct pinctrl_state *disable;
	struct pinctrl_state *sdp;
	struct pinctrl_state *cdp;
	struct pinctrl_state *input;
	struct pinctrl_state *typea_mux_l;
	struct pinctrl_state *typea_mux_h;
	u32 discharge_ms;
	char mode[10];
	char pre_pm_mode[10];
	struct mutex lock;
};

/* we only turn on charger mode when cmdline usb_host_mode=1 */
static int usb_host_mode;
MODULE_PARM_DESC(usb_host_mode, "usb_host_mode=1");
module_param(usb_host_mode, int, 0664);

static void change_modes(struct tps2547_driver *priv, bool wait)
{
	pinctrl_select_state(priv->pinctrl, priv->disable);

	if (wait)
		msleep(priv->discharge_ms);

	if (!strncmp("SDP25", priv->mode, 5))
		pinctrl_select_state(priv->pinctrl, priv->sdp);
	else if (!strncmp("CDP75", priv->mode, 5))
		pinctrl_select_state(priv->pinctrl, priv->cdp);
	else if (!strncmp("SHUTDOWN", priv->mode, 8))
		return;

	pinctrl_select_state(priv->pinctrl, priv->enable);
}

static ssize_t mode_store(struct device *dev, struct device_attribute *attr,
			const char *buf, size_t count)
{
	struct tps2547_driver *priv = dev_get_drvdata(dev);
	bool wait = false;

	/* Keep charger to ADB mode if the USB port is not a host */
	if (usb_host_mode != 1)
		return -EINVAL;

	mutex_lock(&priv->lock);
	/* Do nothing if it's the same mode */
	if ((count == strlen(priv->mode) + 1) &&
		!strncmp(buf, priv->mode, strlen(priv->mode)))
		goto skip;

	/* no discharge needed if previous state is shutdown mode*/
	if (strncmp("SHUTDOWN", priv->mode, strlen(priv->mode)))
		wait = true;

	if (!strncmp("SDP25", buf, strlen("SDP25")))
		strlcpy(priv->mode, "SDP25", sizeof(priv->mode));
	else if (!strncmp("CDP75", buf, strlen("CDP75")))
		strlcpy(priv->mode, "CDP75", sizeof(priv->mode));
	else if (!strncmp("SHUTDOWN", buf, strlen("SHUTDOWN")))
		strlcpy(priv->mode, "SHUTDOWN", sizeof(priv->mode));
	else {
		dev_err(dev, "Invalid Charging mode %s, Available Modes:"
			"SDP25 CDP75 SHUTDOWN\n", buf);
		count = -EINVAL;
		goto skip;
	}

	change_modes(priv, wait);

skip:
	mutex_unlock(&priv->lock);
	return count;
}

static ssize_t mode_show(struct device *dev, struct device_attribute *attr,
			char *buf)
{
	ssize_t count;
	struct tps2547_driver *priv = dev_get_drvdata(dev);

	mutex_lock(&priv->lock);
	count = sprintf(buf, "%s\n", priv->mode);
	mutex_unlock(&priv->lock);
	return count;
}

static DEVICE_ATTR_RW(mode);

#ifdef CONFIG_PM_SLEEP
static int tps2547_suspend(struct device *dev)
{
	struct tps2547_driver *priv = dev_get_drvdata(dev);

	/* Keep charger to ADB mode if the USB port is not a host */
	if (usb_host_mode != 1)
		return 0;

	mutex_lock(&priv->lock);

	/* Save current mode to be able to resume to the correct state. */
	strlcpy(priv->pre_pm_mode, priv->mode, sizeof(priv->mode));

	/* Change mode to shutdown during low power mode. */
	strlcpy(priv->mode, "SHUTDOWN", sizeof(priv->mode));
	change_modes(priv, true);
	mutex_unlock(&priv->lock);

	pr_debug("%s leave\n", __func__);

	return 0;
}

static int tps2547_resume(struct device *dev)
{
	struct tps2547_driver *priv = dev_get_drvdata(dev);

	/* Keep charger to ADB mode if the USB port is not a host */
	if (usb_host_mode != 1)
		return 0;

	mutex_lock(&priv->lock);

	/*
	 * Confirm a valid state was stored during suspend and set
	 * it to be the new mode.
	 */
	if (!strncmp("SDP25", priv->pre_pm_mode, strlen("SDP25"))) {
		strlcpy(priv->mode, "SDP25", sizeof(priv->mode));
	} else if (!strncmp("CDP75", priv->pre_pm_mode, strlen("CDP75"))) {
		strlcpy(priv->mode, "CDP75", sizeof(priv->mode));
	} else if (!strncmp("SHUTDOWN", priv->pre_pm_mode, strlen("SHUTDOWN"))) {
		strlcpy(priv->mode, "SHUTDOWN", sizeof(priv->mode));
	} else {
		pr_warn("Invalid Charging mode stored, going to default of CDP75\n");
		strlcpy(priv->mode, "CDP75", sizeof(priv->mode));
	}
	change_modes(priv, false);
	mutex_unlock(&priv->lock);

	pr_debug("%s leave\n", __func__);

	return 0;
}
#endif

static SIMPLE_DEV_PM_OPS(tps2547_pm_ops, tps2547_suspend, tps2547_resume);

static int tps2547_driver_init(struct platform_device *pdev)
{
	int ret = 0;

	struct tps2547_driver *priv;
	struct property *prop;
	struct device_node *dt = pdev->dev.of_node;

	priv = devm_kzalloc(&pdev->dev, sizeof(struct tps2547_driver),
		GFP_KERNEL);
	if (!priv) {
		ret = -ENOMEM;
		goto error;
	}

	platform_set_drvdata(pdev, priv);

	/*Creating sysfs file for tps2547_value*/
	ret = device_create_file(&pdev->dev, &dev_attr_mode);
	if (ret) {
		dev_err(&pdev->dev, "Cannot create sysfs file.\n");
		goto error;
	}

	priv->pinctrl = devm_pinctrl_get(&pdev->dev);
	ret = IS_ERR(priv->pinctrl);
	if (ret) {
		dev_err(&pdev->dev, "Cannot find pinctrl!\n");
		goto error;
	}

	priv->disable = pinctrl_lookup_state(priv->pinctrl, "disable");
	ret = IS_ERR(priv->disable);
	if (ret) {
		dev_err(&pdev->dev, "Cannot find pinctrl disable!\n");
		goto error;
	}

	priv->cdp = pinctrl_lookup_state(priv->pinctrl, "cdp");
	ret = IS_ERR(priv->cdp);
	if (ret) {
		dev_err(&pdev->dev, "Cannot find pinctrl cdp!\n");
		goto error;
	}

	priv->enable = pinctrl_lookup_state(priv->pinctrl, "enable");
	ret = IS_ERR(priv->enable);
	if (ret) {
		dev_err(&pdev->dev, "Cannot find pinctrl enable!\n");
		goto error;
	}

	priv->sdp = pinctrl_lookup_state(priv->pinctrl, "sdp");
	ret = IS_ERR(priv->sdp);
	if (ret) {
		dev_err(&pdev->dev, "Cannot find pinctrl sdp!\n");
		goto error;
	}

	priv->input = pinctrl_lookup_state(priv->pinctrl, "input");
	ret = IS_ERR(priv->input);
	if (ret) {
		dev_err(&pdev->dev, "Cannot find pinctrl input!\n");
		goto error;
	}
	pinctrl_select_state(priv->pinctrl, priv->input);

	/* select type_A port */
	priv->typea_mux_l = pinctrl_lookup_state(priv->pinctrl, "typea_mux_l");
	ret = IS_ERR(priv->typea_mux_l);
	if (ret) {
		dev_err(&pdev->dev, "Cannot find pinctrl typea_mux_l!\n");
		goto error;
	}
	priv->typea_mux_h = pinctrl_lookup_state(priv->pinctrl, "typea_mux_h");
	ret = IS_ERR(priv->typea_mux_h);
	if (ret) {
		dev_err(&pdev->dev, "Cannot find pinctrl typea_mux_h!\n");
		goto error;
	}
	if (usb_host_mode)
		pinctrl_select_state(priv->pinctrl, priv->typea_mux_h);
	else
		pinctrl_select_state(priv->pinctrl, priv->typea_mux_l);

	prop = of_find_property(dt, "tps2547,discharge_ms", NULL);
	if (prop) {
		of_property_read_u32(dt, "tps2547,discharge_ms",
			&priv->discharge_ms);
	}

	if (usb_host_mode) {
		/* default to CDP75 for host mode*/
		strlcpy(priv->mode, "CDP75", sizeof(priv->mode));
		change_modes(priv, false);
	} else {
		/* the charge mode is ADB in LK */
		strlcpy(priv->mode, "ADB", sizeof(priv->mode));
	}

	mutex_init(&priv->lock);

	return 0;

error:
	device_remove_file(&pdev->dev, &dev_attr_mode);
	if (!priv)
		kfree(priv);

	return ret;
}

static int tps2547_driver_exit(struct platform_device *pdev)
{
	struct tps2547_driver *priv = platform_get_drvdata(pdev);

	mutex_destroy(&priv->lock);
	device_remove_file(&pdev->dev, &dev_attr_mode);

	return 0;
}

#ifdef CONFIG_OF
static const struct of_device_id tps2547_dt_ids[] = {
	{ .compatible = "tps2547" },
	{}
};
#endif

static struct platform_driver tps2547_driver = {
	.driver = {
		.name = "tps2547",
		.of_match_table = of_match_ptr(tps2547_dt_ids),
		.pm = &tps2547_pm_ops,
	},
	.probe = tps2547_driver_init,
	.remove = tps2547_driver_exit,
};

static int __init tps2547_init(void)
{
	return platform_driver_register(&tps2547_driver);
}

static void __exit tps2547_exit(void)
{
	return platform_driver_unregister(&tps2547_driver);
}

module_init(tps2547_init);
module_exit(tps2547_exit);
