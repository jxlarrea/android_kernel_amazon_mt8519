/*
 * Device driver for monitoring ambient light intensity (lux)
 * within the TAOS tsl2540 family of devices.
 *
 * Copyright (c) 2012, TAOS Corporation.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA	02110-1301, USA.
 */

#ifndef __TSL2540_H
#define __TSL2540_H
#include <linux/pm.h>

struct iio_dev;

/**
 * struct tsl2540_default_settings - power on defaults unless
 *                                   overridden by platform data.
 *  @als_time:              ALS Integration time - multiple of 50mS
 *  @als_gain:              Index into the ALS gain table.
 *  @wait_time:             Time between ALS cycles
 *                          in 2.8ms periods
 *  @wait_en:               Enable wait timer
 *  @wait_long:             Enable wait long (12x wait time)
 *  @interrupts_en:         Enable/Disable - 0x00 = none, 0x90 = als and sat
 *  @persistence:           H/W Filters, Number of 'out of limits'
 *                          ADC readings ALS.
 *  @als_thresh_low:        CH0 'low' count to trigger interrupt.
 *  @als_thresh_high:       CH0 'high' count to trigger interrupt.
 *  @als_auto_gain:
 */
struct tsl2540_settings {
	int als_time;
	int als_gain;
	int wait_time;
	bool wait_en;
	bool wait_long;
	u8  interrupts_en;
	u8  persistence;
	int als_thresh_low;
	int als_thresh_high;
	bool als_auto_gain;
};

/**
 * struct tsl2540_platform_data - Platform callback, glass and defaults
 * @platform_power:            Suspend/resume platform callback
 * @power_on:                  Power on callback
 * @power_off:                 Power off callback
 * @platform_default_settings: Device specific power on defaults
 *
 */
struct tsl2540_platform_data {
	int (*platform_power)(struct device *dev, pm_message_t);
	int (*power_on)(struct iio_dev *indio_dev);
	int (*power_off)(struct i2c_client *dev);
	struct tsl2540_settings *platform_default_settings;
};

#endif /* __TSL2540_H */
