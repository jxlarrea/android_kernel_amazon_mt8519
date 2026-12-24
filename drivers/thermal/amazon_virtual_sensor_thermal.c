/*
 * Copyright (C) 2018-2020 Lab126, Inc.  All rights reserved.
 * Author: Akwasi Boateng <boatenga@lab126.com>
 * Contributors:
 * Tarun Karra <tkkarra@amazon.com>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/proc_fs.h>
#include <linux/atomic.h>
#include <linux/uaccess.h>
#include <linux/thermal.h>
#include <linux/platform_device.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/string.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/kobject.h>
#include <linux/platform_device.h>
#include <linux/of_platform.h>
#include <linux/atomic.h>
#include <linux/mutex.h>
#include <linux/thermal_framework.h>
#include <linux/cpufreq.h>
#include <thermal_core.h>
#include <amazon_thermal_life_cycle_reasons.h>

#define DMF 1000
#define NUM_OF_MOVING_AVG_PROP 4
#define OFFSET 1
#define ALPHA 2
#define WEIGHT 3
#define MIN_VAL 4
#define MAX_VAL 5

static LIST_HEAD(global_virtual_sensor_dev_list);
static LIST_HEAD(global_virtual_thermal_zone_list);

/**
 * struct virtual_thermal_time_val  - Structure for storing ma and time
 * @time: time in jiffies
 * @value: value at a particular time
 */
struct virtual_thermal_time_val {
	unsigned long time;
	int value;
};

/**
 * struct virtual_thermal_ma  - Structure for each virtual moving average.
 * @ma_rate: moving average calculation rate in jiffies
 * @ma_alpha_p: alpha_p used in calculating alpha = (alpha_p/alpha_q)
 * @ma_alpha_p: alpha_q used in calculating alpha = (alpha_p/alpha_q)
 * @ma_roc_rate: moving average rate of change rate in jiffies
 * @base_ma: base moving average for the rate of change calculation
 * @last_ma: last moving average for the rate of change calculation
 * @ma_roc: moving average rate of change per minute
 * @is_initialized: boolean to check if first temp data is updated
 */
struct virtual_thermal_ma {
	unsigned long ma_rate;
	unsigned int ma_alpha_p;
	unsigned int ma_alpha_q;
	unsigned long ma_roc_rate;
	struct virtual_thermal_time_val base_ma;
	struct virtual_thermal_time_val last_ma;
	int ma_roc;
	bool is_initialized;
};

/**
 * struct virtual_thermal_dev  - Structure for each virtual thermal device.
 * @name: The name of the thermal zone that will be linked to this device
 * @min_val: The smallest possible valid value that can be read from the sensor
 * @max_val: The largest possible valid value that can be read from the sensor
 * @valid_temp_recorded: Boolean to evaluate whether we've checked the
 * 	   temperature of the sensor. This is used to ensure that the range isn't
 *     checked the first run through as the values might be inaccurate.
 * @tzd: Thermal zone device that will be linked to this virtual thermal device.
 *       This is pointer is set as soon as the thermal zone and its ops function
 *       becomes available. Setting this pointer allows us to avoid querying for
 *       the zone every time the temp is read.
 * @tdp:  Thermal dev parameters (offset, alpha, weight)
 * @off_temp: Thermal dev off_temp
 * @curr_temp: Thermal dev current temp
 * @node: The list node of the virtual_sensor_dev_list
 */
struct virtual_thermal_dev {
	const char * name;
	int min_val;
	int max_val;
	bool check_range;
	bool valid_temp_recorded;
	struct thermal_zone_device *tzd;
	struct thermal_dev_params tdp;
	long off_temp;
	long curr_temp;
	struct list_head node;
};

/**
 * struct virtual_thermal_dev  - Structure for each virtual thermal zone.
 * @virtual_sensor_tzd: Virtual sensor thermal zone device.
 * @virtual_sensor_dev_list:  Virtual senosr device list header.
 * @node: The list node of virtual thermal zones.
 * @vs_ma: Virtual sensor moving average.
 * @lock: To protect virtual_sensor_dev_list.
 * @last_trend: last thermal trend of the tz trips.
 */
struct virtual_thermal_zone {
	struct thermal_zone_device *virtual_sensor_tzd;
	struct list_head            virtual_sensor_dev_list;
	struct list_head node;
	struct virtual_thermal_ma *vs_ma;
	struct mutex lock;
	enum thermal_trend last_trend[THERMAL_MAX_TRIPS];
};

static void send_trip_uevent(struct thermal_zone_device *tz, int trip,
				int thermal_state)
{
	char data[2][28];
	char *envp[] = { data[0], data[1], NULL};

	snprintf(data[0], sizeof(data[0]), "TRIP=%d", trip);
	snprintf(data[1], sizeof(data[1]), "THERMAL_STATE=%d", thermal_state);
	kobject_uevent_env(&tz->device.kobj, KOBJ_CHANGE, envp);
}

static int virtual_sensor_thermal_get_trend(struct thermal_zone_device *thermal,
					int trip, enum thermal_trend *trend)
{
	int trip_temp;
	int trip_hyst;
	struct virtual_thermal_zone *vtz = NULL;
	struct virtual_thermal_zone *list_vtz;

	if (trip < 0 || trip >= THERMAL_MAX_TRIPS)
		return -EINVAL;

	list_for_each_entry(list_vtz, &global_virtual_thermal_zone_list, node) {
		if (list_vtz->virtual_sensor_tzd == thermal) {
			vtz = list_vtz;
			break;
		}
	}

	if (!vtz)
		return -EINVAL;

	if (!thermal->ops || !thermal->ops->get_trip_temp ||
		thermal->ops->get_trip_temp(thermal, trip, &trip_temp))
		return -EINVAL;

	if (!thermal->ops->get_trip_hyst ||
		thermal->ops->get_trip_hyst(thermal, trip, &trip_hyst))
		trip_hyst = 0;

	/*
	 * Make sure the trip temperature is currently valid
	 */
	if (trip_temp == 0) {
		*trend = THERMAL_TREND_STABLE;
	} else if (thermal->temperature >= trip_temp) {
		*trend = THERMAL_TREND_RAISE_FULL;
		if (vtz->last_trend[trip] != *trend) {
			send_trip_uevent(thermal, trip, trip+1);
			vtz->last_trend[trip] = *trend;
		}
	} else if (thermal->temperature < (trip_temp - trip_hyst)) {
		*trend = THERMAL_TREND_DROPPING;
		if (vtz->last_trend[trip] != *trend) {
			send_trip_uevent(thermal, trip, trip);
			/*
			 * The ucase thermal hal event will be sent with proper
			 * states only if a trip event is sent for earlier trip.
			 */
			if (trip > 0)
				send_trip_uevent(thermal, trip-1, trip);
			vtz->last_trend[trip] = *trend;
		}
	} else {
		*trend = THERMAL_TREND_STABLE;
		/*
		 * Don't update the last_trend when trend is stable.
		 * Otherwise, trip uevent will get triggered when the trend
		 * moves from STABLE to DROPPING even if the trip temp hasn't
		 * been breached before.
		 */
	}

	return 0;
}

static int virtual_sensor_thermal_notify(struct thermal_zone_device *thermal,
				int trip, enum thermal_trip_type trip_type)
{
	if (trip_type == THERMAL_TRIP_CRITICAL)
		amazon_thermal_set_shutdown_reason(thermal);

	return 0;
}

static int virtual_sensor_update_ma_and_return_roc(
				struct virtual_thermal_ma *vs_ma, int temp)
{
	unsigned long current_time = jiffies;

	if (!vs_ma->is_initialized) {
		vs_ma->base_ma.value = temp;
		vs_ma->base_ma.time = current_time;
		vs_ma->last_ma.value = vs_ma->base_ma.value;
		vs_ma->last_ma.time = vs_ma->base_ma.time;
		vs_ma->is_initialized = true;
	} else if (time_after_eq(current_time,
				(vs_ma->last_ma.time + vs_ma->ma_rate))) {
		/*
		 * MA(t) = alpha*temp(t) + (1-alpha)*MA(t-1)
		 * alpha = alpha_p/alpha_q
		 */
		vs_ma->last_ma.value = ((vs_ma->ma_alpha_p * temp) +
				((vs_ma->ma_alpha_q - vs_ma->ma_alpha_p) *
				vs_ma->last_ma.value)) / vs_ma->ma_alpha_q;
		vs_ma->last_ma.time = current_time;

		if (vs_ma->ma_roc_rate == 0) {
			/*
			 * If ROC rate is zero, return the MA value
			 */
			vs_ma->ma_roc = vs_ma->last_ma.value;
		} else if (time_after_eq(current_time,
				(vs_ma->base_ma.time + vs_ma->ma_roc_rate))) {
			/*
			 * Calculate ROC only after ROC interval is passed
			 */
			vs_ma->ma_roc = ((vs_ma->last_ma.value -
				vs_ma->base_ma.value) * 60) /
				(int) (jiffies_to_msecs(vs_ma->ma_roc_rate) /
					1000);
			vs_ma->base_ma.value = vs_ma->last_ma.value;
			vs_ma->base_ma.time = vs_ma->last_ma.time;
		}
	}

	return vs_ma->ma_roc;
}

static int virtual_sensor_get_temp(void *data, int *t)
{
	struct virtual_thermal_dev *vtdev;
	int curr_temp;
	long temp, tempv = 0;
	int alpha, offset, weight;
	struct virtual_thermal_zone *vtz = data;
	int ret = 0;

	mutex_lock(&vtz->lock);

	list_for_each_entry(vtdev, &vtz->virtual_sensor_dev_list, node) {
		weight = vtdev->tdp.weight;
		if (weight == 0) {
			vtdev->curr_temp = 0;
			continue;
		}
		/*
		 *  If we haven't returned a valid thermal zone, try to obtain it again.
		 *  Otherwise, store the pointer in the virtual sensor device struct
		 *  for cheap access.
		 */
		if (vtdev->tzd == NULL) {
			vtdev->tzd = thermal_zone_get_zone_by_name(vtdev->name);

			if (IS_ERR(vtdev->tzd)) {
				pr_debug("%s error finding virtual zone -- ERR:(%d).\n",
							vtdev->name, IS_ERR(vtdev->tzd));
				ret = -ENODEV;
				goto err;
			}
		}

		ret = thermal_zone_get_temp(vtdev->tzd, &curr_temp);

		if (ret) {
			pr_debug("%s get_temp error(%d)\n", vtdev->name, ret);
			goto err;
		}

		if (!vtdev->valid_temp_recorded) {
			if (vtdev->check_range && curr_temp <= vtdev->min_val
						&& curr_temp >= vtdev->max_val) {
					ret = -ERANGE;
					goto err;
			}
			vtdev->valid_temp_recorded = true;
		}
		vtdev->curr_temp = curr_temp;
	}

	list_for_each_entry(vtdev, &vtz->virtual_sensor_dev_list, node) {
		alpha = vtdev->tdp.alpha;
		offset = vtdev->tdp.offset;
		weight = vtdev->tdp.weight;
		temp = vtdev->curr_temp;

		if (weight != 0) {
			pr_debug("%s %s t=%ld a=%d o=%d w=%d\n", __func__,
				vtdev->name, temp, alpha, offset, weight);

			if (!vtdev->off_temp) {
				vtdev->off_temp = temp - offset;
			} else {
				vtdev->off_temp = alpha * (temp - offset) +
					(DMF - alpha) * vtdev->off_temp;
				vtdev->off_temp /= DMF;
			}
			tempv += (weight * vtdev->off_temp)/DMF;

			pr_debug("%s tempv=%ld\n", __func__, tempv);
		}
	}

	if (vtz->vs_ma && tempv)
		tempv = virtual_sensor_update_ma_and_return_roc(vtz->vs_ma,
									tempv);
	*t = tempv;

err:
	mutex_unlock(&vtz->lock);
	return ret;
}

static int virtual_sensor_set_emul_temp(void *data, int temp)
{
	struct virtual_thermal_zone *vtz = data;
	struct thermal_zone_device *tz = vtz->virtual_sensor_tzd;

	mutex_lock(&tz->lock);
	tz->emul_temperature = temp;
	mutex_unlock(&tz->lock);

	return 0;
}

static struct thermal_zone_of_device_ops virtual_sensor_ops = {
	.get_temp = virtual_sensor_get_temp,
	.set_emul_temp = virtual_sensor_set_emul_temp,
};

static ssize_t _show_params(struct device *dev,
		       struct device_attribute *devattr, char *buf)
{
	struct virtual_thermal_zone *vtz = dev_get_drvdata(dev);
	struct virtual_thermal_dev *vtdev;
	int n = 0;

	mutex_lock(&vtz->lock);

	list_for_each_entry(vtdev, &vtz->virtual_sensor_dev_list, node) {
		/*
		 *  If we haven't returned a valid thermal zone, try to obtain it again.
		 *  Otherwise, store the pointer in the virtual sensor device struct
		 *  for cheap access.
		 */
		if (vtdev->tzd == NULL) {
			vtdev->tzd = thermal_zone_get_zone_by_name(vtdev->name);

			if (IS_ERR(vtdev->tzd)) {
				pr_debug("%s error finding virtual zone -- ERR:(%d).\n",
							vtdev->name, IS_ERR(vtdev->tzd));
			}
		}

		if (vtdev->tzd) {
			n += sprintf(buf + n,
				"%s : offset: %d alpha: %d weight: %d\n",
				vtdev->name, vtdev->tdp.offset,
				vtdev->tdp.alpha, vtdev->tdp.weight);
		} else {
			n += sprintf(buf + n,
				"%s (NO_MATCHING_TZD) : offset: %d alpha: %d weight: %d\n",
				vtdev->name, vtdev->tdp.offset,
				vtdev->tdp.alpha, vtdev->tdp.weight);
		}
	}

	mutex_unlock(&vtz->lock);

	return n;
}

static ssize_t _store_params(struct device *dev,
				      struct device_attribute *devattr,
				      const char *buf,
				      size_t count)
{
	char param[20], sensor[20];
	int value;
	struct virtual_thermal_zone *vtz = dev_get_drvdata(dev);
	struct virtual_thermal_dev *vtdev;

	if (!vtz)
		return -EINVAL;

	mutex_lock(&vtz->lock);

	if (sscanf(buf, "%20s %20s %d", sensor, param, &value) == 3) {
		list_for_each_entry(vtdev, &vtz->virtual_sensor_dev_list, node) {
			if (!strcmp(sensor, vtdev->name)) {
				if (!strcmp(param, "offset"))
					vtdev->tdp.offset = value;
				else if (!strcmp(param, "alpha"))
					vtdev->tdp.alpha = value;
				else if (!strcmp(param, "weight"))
					vtdev->tdp.weight = value;

				mutex_unlock(&vtz->lock);
				return count;
			}
		}
	}

	mutex_unlock(&vtz->lock);

	return -EINVAL;
}

static DEVICE_ATTR(params, 0644, _show_params, _store_params);

static ssize_t _show_ma(struct device *dev,
			struct device_attribute *devattr, char *buf)
{
	struct virtual_thermal_zone *vtz = dev_get_drvdata(dev);
	int n = 0;

	mutex_lock(&vtz->lock);

	if (vtz->vs_ma) {
		n += sprintf(buf,
			"ma_rate: %ums ma_alpha_p: %u ma_alpha_q: %u ma_roc_rate %ums\n",
			jiffies_to_msecs(vtz->vs_ma->ma_rate),
			vtz->vs_ma->ma_alpha_p, vtz->vs_ma->ma_alpha_q,
			jiffies_to_msecs(vtz->vs_ma->ma_roc_rate));
	} else {
		n += sprintf(buf, "NA\n");
	}

	mutex_unlock(&vtz->lock);

	return n;
}

static ssize_t _store_ma(struct device *dev, struct device_attribute *devattr,
			const char *buf, size_t count)
{
	unsigned int ma_rate, ma_alpha_p, ma_alpha_q, ma_roc_rate;
	struct virtual_thermal_zone *vtz = dev_get_drvdata(dev);
	size_t ret;

	if (!vtz)
		return -EINVAL;

	mutex_lock(&vtz->lock);

	if ((sscanf(buf, "%u %u %u %u", &ma_rate, &ma_alpha_p,
		&ma_alpha_q, &ma_roc_rate) == NUM_OF_MOVING_AVG_PROP)
			&& ma_rate && ma_alpha_p && ma_alpha_q) {
		if (vtz->vs_ma)
			memset(vtz->vs_ma, 0, sizeof(*vtz->vs_ma));
		else
			vtz->vs_ma = devm_kzalloc(dev,
				sizeof(*vtz->vs_ma), GFP_KERNEL);
		if (vtz->vs_ma) {
			vtz->vs_ma->ma_rate = msecs_to_jiffies(ma_rate);
			vtz->vs_ma->ma_alpha_p = ma_alpha_p;
			vtz->vs_ma->ma_alpha_q = ma_alpha_q;
			vtz->vs_ma->ma_roc_rate =
					msecs_to_jiffies(ma_roc_rate);
			ret = count;
		} else {
			ret = -ENOMEM;
		}
	} else {
		ret = -EINVAL;
	}

	mutex_unlock(&vtz->lock);

	return ret;
}

static DEVICE_ATTR(ma, 0644, _show_ma, _store_ma);

static int virtual_sensor_thermal_probe(struct platform_device *pdev)
{
	struct virtual_thermal_zone *vtz;
	struct device_node *np;
	int i, size, offset_sign, error, ret;
	struct virtual_thermal_dev *vtdev;
	unsigned int ma_prop[NUM_OF_MOVING_AVG_PROP];
	struct property *zone_properties;
	struct device_node *zone_names_list;
	const char *zone_name;
	u32 *zone_vs_prop;

	if (!cpufreq_cpu_get_raw(0)->freq_table) {
		dev_info(&pdev->dev, "Frequency table not initialized. Deferring probe...\n");
		return -EPROBE_DEFER;
	}

	np = pdev->dev.of_node;
	if (!np) {
		dev_err(&pdev->dev, "%s: Error no of_node\n", __func__);
		return -EINVAL;
	}

	vtz = devm_kzalloc(&pdev->dev, sizeof(*vtz), GFP_KERNEL);
	if (!vtz)
		return -ENOMEM;

	INIT_LIST_HEAD(&vtz->virtual_sensor_dev_list);

	zone_names_list = of_get_child_by_name(np, "zone-list");

	if (zone_names_list == NULL) {
		dev_err(&pdev->dev, "Failed to obtain zone-list node from virtual sensor node.\n");
		return -EINVAL;
	}

	/*
	 * Iterate over all of the zone names in the node and parse out information about
	 * coefficients and the zones that the sensor depends on.
	 */
	of_property_for_each_string(zone_names_list, "zone-names", zone_properties, zone_name) {

		size = of_property_count_u32_elems(zone_names_list, zone_name);

		if (size < 0) {
			dev_err(&pdev->dev, "%s: Invalid %s property (%d)\n",
				 __func__, zone_name, size);
			return size;
		}

		zone_vs_prop = kmalloc(sizeof(u32) * size, GFP_KERNEL);

		if (!zone_vs_prop)
			return -ENOMEM;

		ret = of_property_read_variable_u32_array(zone_names_list, zone_name,
							zone_vs_prop, 0, size);

		if (ret != size) {
			dev_err(&pdev->dev, "Sensor coefficient parse failure: %d/%d coefficients were read.\n",
				ret, size);
			kfree(zone_vs_prop);
			return -EINVAL;
		}

		vtdev = devm_kzalloc(&pdev->dev, sizeof(*vtdev), GFP_KERNEL);
		if (!vtdev) {
			kfree(zone_vs_prop);
			return -ENOMEM;
		}

		if (zone_vs_prop[0] > 0)
			offset_sign = 1;
		else
			offset_sign = -1;

		vtdev->tdp.offset = (zone_vs_prop[OFFSET] * offset_sign);
		vtdev->tdp.alpha = zone_vs_prop[ALPHA];
		vtdev->tdp.weight = zone_vs_prop[WEIGHT];
		vtdev->min_val = zone_vs_prop[MIN_VAL];
		vtdev->max_val = zone_vs_prop[MAX_VAL];
		vtdev->name = zone_name;
		vtdev->valid_temp_recorded = false;

		if (vtdev->min_val == 0 && vtdev->max_val == 0)
			vtdev->check_range = false;
		else
			vtdev->check_range = true;

		list_add_tail(&vtdev->node, &vtz->virtual_sensor_dev_list);

		kfree(zone_vs_prop);
	}

	if (of_property_read_bool(np, "moving-average-prop")) {
		if ((of_property_count_u32_elems(np, "moving-average-prop") ==
						NUM_OF_MOVING_AVG_PROP) &&
			!of_property_read_u32_array(np, "moving-average-prop",
					ma_prop, NUM_OF_MOVING_AVG_PROP) &&
			ma_prop[0] && ma_prop[1] && ma_prop[2]) {
			if (vtz->vs_ma)
				memset(vtz->vs_ma, 0, sizeof(*vtz->vs_ma));
			else
				vtz->vs_ma = devm_kzalloc(&pdev->dev,
					sizeof(*vtz->vs_ma), GFP_KERNEL);
			if (vtz->vs_ma) {
				vtz->vs_ma->ma_rate =
						msecs_to_jiffies(ma_prop[0]);
				vtz->vs_ma->ma_alpha_p = ma_prop[1];
				vtz->vs_ma->ma_alpha_q = ma_prop[2];
				vtz->vs_ma->ma_roc_rate =
						msecs_to_jiffies(ma_prop[3]);
			} else {
				return -ENOMEM;
			}
		} else {
			dev_err(&pdev->dev,
				"%s Invalid moving-average-properties\n",
				__func__);
		}
	}

	mutex_init(&vtz->lock);

	list_add_tail(&vtz->node, &global_virtual_thermal_zone_list);

	vtz->virtual_sensor_tzd = thermal_zone_of_sensor_register(&pdev->dev,
					  0,  vtz, /* private data */
					  &virtual_sensor_ops);

	if (IS_ERR(vtz->virtual_sensor_tzd)) {
		dev_err(&pdev->dev, "%s Failed to register sensor\n", __func__);
		return -EINVAL;
	}

	for (i = 0; i < ARRAY_SIZE(vtz->last_trend); i++)
		vtz->last_trend[i] = THERMAL_TREND_DROPPING;

	/* Overriding get_trend with virtual sensor get_trend */
	vtz->virtual_sensor_tzd->ops->get_trend =
					virtual_sensor_thermal_get_trend;
	vtz->virtual_sensor_tzd->ops->notify =
					virtual_sensor_thermal_notify;
	thermal_zone_device_update(vtz->virtual_sensor_tzd, THERMAL_EVENT_UNSPECIFIED);

	dev_set_drvdata(&pdev->dev, vtz);

	error = device_create_file(&pdev->dev, &dev_attr_params);
	if (error)
		pr_warn("%s Failed to create params attr - error (%d)\n",
			__func__, error);

	error = device_create_file(&pdev->dev, &dev_attr_ma);
	if (error)
		pr_warn("%s Failed to create ma attr - error (%d)\n",
			__func__, error);

	return 0;
}
static int virtual_sensor_thermal_remove(struct platform_device *pdev)
{
	struct virtual_thermal_zone *vtz = dev_get_drvdata(&pdev->dev);

	if (vtz) {
		mutex_destroy(&vtz->lock);
		thermal_zone_of_sensor_unregister(&pdev->dev, vtz->virtual_sensor_tzd);
		__list_del_entry(&vtz->node);
	}

	return 0;
}

static struct of_device_id virtual_sensor_driver_of_match[] = {
	{ .compatible = "amazon,virtual_sensor" },
	{},
};

static struct platform_driver virtual_sensor_driver = {
	.probe = virtual_sensor_thermal_probe,
	.remove = virtual_sensor_thermal_remove,
	.driver     = {
		.name  = "amazon_virtual_sensor",
		.owner = THIS_MODULE,
		.of_match_table = virtual_sensor_driver_of_match,
	},
};

static int __init virtual_sensor_thermal_init(void)
{
	return platform_driver_register(&virtual_sensor_driver);
}
static void __exit virtual_sensor_thermal_exit(void)
{
	platform_driver_unregister(&virtual_sensor_driver);
}

late_initcall(virtual_sensor_thermal_init);
module_exit(virtual_sensor_thermal_exit);

MODULE_DESCRIPTION("VIRTUAL_SENSOR pcb virtual sensor thermal zone driver");
MODULE_AUTHOR("Akwasi Boateng <boatenga@amazon.com>");
MODULE_LICENSE("GPL");
