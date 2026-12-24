/*
 * leds-aw9110.c   aw9110 led module
 *
 * Version: 1.0.0
 *
 * Copyright (c) 2017 AWINIC Technology CO., LTD
 *
 *	Author: Nick Li <liweilei@awinic.com.cn>
 *
 * 'echoux' attribute added by Galib Arrieta <garrieta@amazon.com>
 *
 * This program is free software; you can redistribute	it and/or modify it
 * under  the terms of	the GNU General  Public License as published by the
 * Free Software Foundation;  either version 2 of the  License, or (at your
 * option) any later version.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/i2c.h>
#include <linux/of_gpio.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/firmware.h>
#include <linux/slab.h>
#include <linux/version.h>
#include <linux/input.h>
#include <linux/interrupt.h>
#include <linux/debugfs.h>
#include <linux/miscdevice.h>
#include <asm/uaccess.h>
#include <linux/leds.h>
#include <dt-bindings/leds/awinic,aw9110_led.h>

/******************************************************
 *
 * Macros
 *
 ******************************************************/
/* Comment/Uncomment as needed to enable debug messages.
 * PKD is left here commented as pr_info to guarantee to
 * be printed when uncommented. By default is left as void
 * because the way Lab126 defines animations is very brute
 * force instead of using the hardware capabilities. This
 * was causing the kernel logs to get flooded.
 * #define PKD(...) pr_info(__VA_ARGS__)
 */
#define PKD(...) ((void)0)

#define AW9110_I2C_NAME "aw9110_led"

#define AW9110_VERSION "v1.0.0"

#define AW_I2C_RETRIES 5
#define AW_I2C_RETRY_DELAY 5
#define AW_READ_CHIPID_RETRIES 5
#define AW_READ_CHIPID_RETRY_DELAY 5

#define REG_INPUT_P0		0x00
#define REG_INPUT_P1		0x01
#define REG_OUTPUT_P0		0x02
#define REG_OUTPUT_P1		0x03
#define REG_CONFIG_P0		0x04
#define REG_CONFIG_P1		0x05
#define REG_INT_P0			0x06
#define REG_INT_P1			0x07
#define REG_ID				0x10
#define REG_CTRL			0x11
#define REG_WORK_MODE_P0	0x12
#define REG_WORK_MODE_P1	0x13
#define REG_EN_BREATH		0x14
#define REG_FADE_TIME		0x15
#define REG_FULL_TIME		0x16
#define REG_DLY0_BREATH		0x17
#define REG_DLY1_BREATH		0x18
#define REG_DLY2_BREATH		0x19
#define REG_DLY3_BREATH		0x1a
#define REG_DLY4_BREATH		0x1b
#define REG_DLY5_BREATH		0x1c
#define REG_DIM00			0x20
#define REG_DIM01			0x21
#define REG_DIM02			0x22
#define REG_DIM03			0x23
#define REG_DIM04			0x24
#define REG_DIM05			0x25
#define REG_DIM06			0x26
#define REG_DIM07			0x27
#define REG_DIM08			0x28
#define REG_DIM09			0x29
#define REG_SWRST			0x7F


/* aw9110 register read/write access*/
#define REG_NONE_ACCESS					0
#define REG_RD_ACCESS					(1 << 0)
#define REG_WR_ACCESS					(1 << 1)
#define AW9110_REG_MAX					0xFF

const unsigned char aw9110_reg_access[AW9110_REG_MAX] = {
	[REG_INPUT_P0] = REG_RD_ACCESS,
	[REG_INPUT_P1] = REG_RD_ACCESS,
	[REG_OUTPUT_P0] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_OUTPUT_P1] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_CONFIG_P0] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_CONFIG_P1] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_INT_P0] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_INT_P1] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_ID] = REG_RD_ACCESS,
	[REG_CTRL] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_WORK_MODE_P0] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_WORK_MODE_P1] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_EN_BREATH] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_FADE_TIME] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_FULL_TIME] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_DLY0_BREATH] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_DLY1_BREATH] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_DLY2_BREATH] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_DLY3_BREATH] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_DLY4_BREATH] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_DLY5_BREATH] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_DIM00] = REG_WR_ACCESS,
	[REG_DIM01] = REG_WR_ACCESS,
	[REG_DIM02] = REG_WR_ACCESS,
	[REG_DIM03] = REG_WR_ACCESS,
	[REG_DIM04] = REG_WR_ACCESS,
	[REG_DIM05] = REG_WR_ACCESS,
	[REG_DIM06] = REG_WR_ACCESS,
	[REG_DIM07] = REG_WR_ACCESS,
	[REG_DIM08] = REG_WR_ACCESS,
	[REG_DIM09] = REG_WR_ACCESS,
	[REG_SWRST] = REG_WR_ACCESS,
};


#define ECHOUX_COLOR_BLACK   (0x000000)
#define ECHOUX_COLOR_WHITE   (0xFFFFFF)
#define ECHOUX_DEFAULT_COLOR (ECHOUX_COLOR_WHITE)

#define ECHOUX_MAX_BRIGHTNESS 0xFF

#define ECHOUX_PULSE_SLOPE_MAX_MS 5040
#define ECHOUX_PULSE_ONOFF_MAX_MS 20160

#define AW9110_PIN_R  1
#define AW9110_PIN_G  2
#define AW9110_PIN_B  0

#define AW9110_CUR_10  3  /* 10mA */
#define AW9110_CUR_20  2  /* 20mA */

#define MAX_I2C_BUFFER_SIZE 65536

#define AW9110_ID 0x23

#define NUM_LED_CALIB_COLORS 3
#define LED_CALIB_INDEX_RED  0
#define LED_CALIB_INDEX_GREEN  1
#define LED_CALIB_INDEX_BLUE  2

#define NUM_LED_CALIB_PARAMS 3

#define LED_PWM_MAX_SCALING 0x7F
#define BYTEMASK 0xFF
#define LED_PWM_SCALING_DEFAULT 0x7F7F7F
#define LED_PWM_MAX_LIMIT_DEFAULT 0xFFFFFF
#define INDEX_LEDCALIBENABLE 0
#define INDEX_PWMSCALING 1
#define INDEX_PWMMAXLIMIT 2

static int ledcalibparams[NUM_LED_CALIB_PARAMS];
static int ledcalibparamcnt = NUM_LED_CALIB_PARAMS;

MODULE_PARM_DESC(ledcalibparams, "ledcalibparams=1,0xRRGGBB,0xRRGGBB");
module_param_array(ledcalibparams, int, &ledcalibparamcnt, S_IRUGO);

struct aw9110 {
	struct i2c_client *i2c;
	struct device *dev;
	struct led_classdev cdev;
	struct work_struct brightness_work;

	int reset_gpio;
	/*Used for suspend/resume*/
	int reset_gpio_state_save;

	unsigned char chipid;

	int imax;

	/* The following four parameters take valid values from
	 * enum echoux_curve_timing
	 */
	int rise_time;
	int on_time;
	int fall_time;
	int off_time;

	uint32_t default_state;
	uint32_t default_color;

	uint8_t ledpwmmaxlimiterrgb[NUM_LED_CALIB_COLORS];
	uint8_t ledpwmscalingrgb[NUM_LED_CALIB_COLORS];
	int ledcalibenable;
};


/******************************************************
 *
 * aw9110 i2c write/read
 *
 ******************************************************/
static int aw9110_i2c_write(struct aw9110 *aw9110,
		unsigned char reg_addr, unsigned char reg_data)
{
	int ret = -1;
	unsigned char cnt = 0;

	while (cnt < AW_I2C_RETRIES) {
		ret = i2c_smbus_write_byte_data(aw9110->i2c,
						reg_addr, reg_data);
		if (ret < 0)
			pr_err("%s: i2c_write cnt=%d error=%d\n",
				__func__, cnt, ret);
		else
			break;
		cnt++;
		msleep(AW_I2C_RETRY_DELAY);
	}

	return ret;
}

static int aw9110_i2c_read(struct aw9110 *aw9110,
		unsigned char reg_addr, unsigned char *reg_data)
{
	int ret = -1;
	unsigned char cnt = 0;

	while (cnt < AW_I2C_RETRIES) {
		ret = i2c_smbus_read_byte_data(aw9110->i2c, reg_addr);
		if (ret < 0)
			pr_err("%s: i2c_read cnt=%d error=%d\n",
				__func__, cnt, ret);
		else {
			*reg_data = ret;
			break;
		}
		cnt++;
		msleep(AW_I2C_RETRY_DELAY);
	}

	return ret;
}

/******************************************************
 *
 * aw9110 led
 *
 ******************************************************/
static void aw9110_brightness_work(struct work_struct *work)
{
	struct aw9110 *aw9110 = container_of(work, struct aw9110,
		brightness_work);
	unsigned char reg_cur = 0;

	if (aw9110->cdev.brightness > aw9110->cdev.max_brightness)
		aw9110->cdev.brightness = aw9110->cdev.max_brightness;

	/* convert brightness to current level */
	if (aw9110->cdev.brightness < LED_HALF)
		reg_cur = AW9110_CUR_10;
	else
		reg_cur = AW9110_CUR_20;

	aw9110_i2c_write(aw9110, REG_CTRL, reg_cur); /* imax */
}

static void aw9110_set_brightness(struct led_classdev *cdev,
	enum led_brightness brightness)
{
	struct aw9110 *aw9110 = container_of(cdev, struct aw9110, cdev);

	aw9110->cdev.brightness = brightness;

	schedule_work(&aw9110->brightness_work);
}

/*****************************************************
 *
 * device tree
 *
 *****************************************************/
static int aw9110_parse_dt(struct device *dev, struct aw9110 *aw9110,
		struct device_node *np)
{
	aw9110->reset_gpio = of_get_named_gpio(np, "reset-gpio", 0);
	if (aw9110->reset_gpio < 0) {
		dev_err(dev,
		"%s: no reset gpio provided, will not HW reset device\n",
		__func__);
		return -1;
	}

	dev_info(dev, "%s: reset gpio provided ok\n", __func__);

	return 0;
}

static int aw9110_hw_reset(struct aw9110 *aw9110)
{
	PKD("%s enter\n", __func__);

	if (aw9110 && gpio_is_valid(aw9110->reset_gpio)) {
		gpio_set_value_cansleep(aw9110->reset_gpio, 0);
		msleep(1);
		gpio_set_value_cansleep(aw9110->reset_gpio, 1);
		msleep(1);
	} else
		dev_err(aw9110->dev, "%s:  failed\n", __func__);
	return 0;
}

/*
 * state false means off, true means on.
 */
static int aw9110_hw_power(struct aw9110 *aw9110, bool state)
{
	PKD("%s enter\n", __func__);

	if (aw9110 && gpio_is_valid(aw9110->reset_gpio)) {
		gpio_set_value_cansleep(aw9110->reset_gpio, state);
		msleep(1);
	} else
		dev_err(aw9110->dev, "%s:  failed\n", __func__);
	return 0;
}

/*****************************************************
 *
 * check chip id
 *
 *****************************************************/
static int aw9110_read_chipid(struct aw9110 *aw9110)
{
	int ret = -1;
	unsigned char cnt = 0;
	unsigned char reg_val = 0;

	while (cnt < AW_READ_CHIPID_RETRIES) {
		ret = aw9110_i2c_read(aw9110, REG_ID, &reg_val);
		if (ret < 0) {
			dev_err(aw9110->dev,
			"%s: failed to read register AW9110_REG_ID: %d\n",
			__func__, ret);
			return -EIO;
		}
		switch (reg_val) {
		case AW9110_ID:
			pr_info("%s aw9110 detected\n", __func__);
			aw9110->chipid = AW9110_ID;
			return 0;
		default:
			pr_info("%s unsupported device revision (0x%x)\n",
				__func__, reg_val);
			break;
		}
		cnt++;

		msleep(AW_READ_CHIPID_RETRY_DELAY);
	}

	return -EINVAL;
}

static uint8_t aw9110_calib_brightness(struct aw9110 *aw9110, int brightness,
					int index)
{
	int scaledvalue;

	index %= NUM_LED_CALIB_COLORS;
	scaledvalue = (brightness * aw9110->ledpwmscalingrgb[index])
			/ LED_PWM_MAX_SCALING;

	return scaledvalue < aw9110->ledpwmmaxlimiterrgb[index] ?
			scaledvalue :
			aw9110->ledpwmmaxlimiterrgb[index];
}

/******************************************************
 *
 * sys group attribute: reg
 *
 ******************************************************/
static ssize_t aw9110_reg_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t count)
{
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9110 *aw9110 = container_of(led_cdev, struct aw9110, cdev);

	unsigned int databuf[2] = { 0, 0 };

	if (sscanf(buf, "%x %x", &databuf[0], &databuf[1]) == 2)
		aw9110_i2c_write(aw9110,
				(unsigned char)databuf[0],
				(unsigned char)databuf[1]);

	return count;
}

static ssize_t aw9110_reg_show(struct device *dev,
			struct device_attribute *attr,
			char *buf)
{
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9110 *aw9110 = container_of(led_cdev, struct aw9110, cdev);
	ssize_t len = 0;
	unsigned char i = 0;
	unsigned char reg_val = 0;

	for (i = 0; i < AW9110_REG_MAX; i++) {
		if (!(aw9110_reg_access[i] & REG_RD_ACCESS))
			continue;
		aw9110_i2c_read(aw9110, i, &reg_val);
		len += snprintf(buf + len, PAGE_SIZE - len,
				"reg:0x%02x=0x%02x\n", i, reg_val);
	}
	return len;
}

static ssize_t aw9110_hwen_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t count)
{
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9110 *aw9110 = container_of(led_cdev, struct aw9110, cdev);

	unsigned int databuf[1] = { 0 };

	if (kstrtouint(buf, 16, &databuf[0]) == 0) {
		if (databuf[0] == 1)
			aw9110_hw_reset(aw9110);
		else
			aw9110_hw_power(aw9110, false);
	}

	return count;
}

static ssize_t aw9110_hwen_show(struct device *dev,
				struct device_attribute *attr,
				char *buf)
{
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9110 *aw9110 = container_of(led_cdev, struct aw9110, cdev);
	ssize_t len = 0;

	len += snprintf(buf + len, PAGE_SIZE - len, "hwen=%d\n",
			gpio_get_value(aw9110->reset_gpio));

	return len;
}

static void aw9110_echoux_solid_state(struct aw9110 *aw9110,
		unsigned char red,
		unsigned char green,
		unsigned char blue)
{
	PKD("%s Will set to solid color r=%d g=%d b=%d\n",
		__func__, red, green, blue);

	if (aw9110->cdev.brightness > aw9110->cdev.max_brightness)
		aw9110->cdev.brightness = aw9110->cdev.max_brightness;

	aw9110_i2c_write(aw9110, REG_WORK_MODE_P0, 0x00);/* led mode */
	aw9110_i2c_write(aw9110, REG_WORK_MODE_P1,
			~(1 << AW9110_PIN_R | 1 << AW9110_PIN_G |
			1 << AW9110_PIN_B));/* led mode */

	aw9110_i2c_write(aw9110, REG_EN_BREATH, 0x00); /* disable breath */

	/* Tune the RGB LED color */
	if (aw9110->ledcalibenable) {
		red = aw9110_calib_brightness(aw9110, red, LED_CALIB_INDEX_RED);
		green = aw9110_calib_brightness(aw9110, green, LED_CALIB_INDEX_GREEN);
		blue = aw9110_calib_brightness(aw9110, blue, LED_CALIB_INDEX_BLUE);
	}

	aw9110_i2c_write(aw9110, REG_DIM00, blue); /* dimming for blue led */
	aw9110_i2c_write(aw9110, REG_DIM01, red); /* dimming for red led */
	aw9110_i2c_write(aw9110, REG_DIM02, green); /* dimming for green led */

}

static int aw9110_echoux_get_risefall_const(int time_ms)
{

	if (time_ms < (315 / 2))
		return ECHOUX_CURVE_TIME_0MS;

	if (time_ms < (((630 - 315) / 2) + 315))
		return ECHOUX_CURVE_TIME_315MS;

	if (time_ms < (((1260 - 630) / 2) + 630))
		return ECHOUX_CURVE_TIME_630MS;

	if (time_ms < (((2520 - 1260) / 2) + 1260))
		return ECHOUX_CURVE_TIME_1260MS;

	if (time_ms < (((5040 - 2520) / 2) + 2520))
		return ECHOUX_CURVE_TIME_2520MS;

	return ECHOUX_CURVE_TIME_5040MS;
}


static int aw9110_echoux_get_onoff_const(int time_ms)
{
	if (time_ms < (315 / 2))
		return ECHOUX_CURVE_TIME_0MS;

	if (time_ms < (((630 - 315) / 2) + 315))
		return ECHOUX_CURVE_TIME_315MS;

	if (time_ms < (((1260 - 630) / 2) + 630))
		return ECHOUX_CURVE_TIME_630MS;

	if (time_ms < (((2520 - 1260) / 2) + 1260))
		return ECHOUX_CURVE_TIME_1260MS;

	if (time_ms < (((5040 - 2520) / 2) + 2520))
		return ECHOUX_CURVE_TIME_2520MS;

	if (time_ms < (((10080 - 5040) / 2) + 5040))
		return ECHOUX_CURVE_TIME_5040MS;

	if (time_ms < (((20160 - 10080) / 2) + 10080))
		return ECHOUX_CURVE_TIME_10080MS;

	return ECHOUX_CURVE_TIME_20160MS;
}


static void aw9110_echoux_pulsing_state(struct aw9110 *aw9110,
		unsigned char red,
		unsigned char green,
		unsigned char blue,
		unsigned char rise_time,
		unsigned char on_time,
		unsigned char fall_time,
		unsigned char off_time)
{
	unsigned char i;

	PKD("%s Will set to pulsing ", __func__);
	PKD("r=%d g=%d b=%d. rt=%d, ont=%d, ft=%d, offt=%d\n",
		red, green, blue,
		rise_ms, on_ms, fall_ms, off_ms);

	/* Breath mode does not support setting brightness */
	red = !!red;
	green = !!green;
	blue = !!blue;

	/* Always reset first. */
	aw9110_hw_reset(aw9110);

	/* bit value 0 means led mode, 1 means gpio mode.*/
	aw9110_i2c_write(aw9110, REG_WORK_MODE_P0, 0x00);/* led mode */
	aw9110_i2c_write(aw9110, REG_WORK_MODE_P1,
			~(red << AW9110_PIN_R | green << AW9110_PIN_G |
			blue << AW9110_PIN_B));/* led mode */

	aw9110_i2c_write(aw9110, REG_EN_BREATH,
			(red << AW9110_PIN_R | green << AW9110_PIN_G |
			blue << AW9110_PIN_B));/* enable breath */

	aw9110_i2c_write(aw9110, REG_CONFIG_P0, 0x03);/* blink mode */
	aw9110_i2c_write(aw9110, REG_CONFIG_P1, 0x0f);/* blink mode */

	aw9110_i2c_write(aw9110, REG_FADE_TIME,
			(fall_time << 3) | rise_time); /* fade time */
	aw9110_i2c_write(aw9110, REG_FULL_TIME,
			(off_time << 3) | on_time);    /* on/off time */

	for (i = 0; i < 6; i++)
		aw9110_i2c_write(aw9110, REG_DIM00 + i,
				aw9110->cdev.brightness); /* dimming */

	aw9110_i2c_write(aw9110, REG_CTRL,
			0x80 | aw9110->imax);/* blink enable | imax */
}


static int aw9110_echoux_limit(int time_ms, int min_ms, int max_ms)
{
	if (time_ms < min_ms)
		return min_ms;

	if (time_ms > max_ms)
		return max_ms;

	return time_ms;
}

static void aw9110_echoux_validate_pulse_times(int num_params,
		int *rise_ms, int *on_ms, int *fall_ms, int *off_ms)
{
	int r, f, on, off;

	if (num_params == 0) {
		r = 1260;
		f = 1260;
		on = 0;
		off = 0;

	} else if (num_params == 1) {
		r = aw9110_echoux_limit(*rise_ms, 0,
					ECHOUX_PULSE_SLOPE_MAX_MS);
		f = 1260;
		on = 0;
		off = 0;
	} else if (num_params == 2) {
		r = aw9110_echoux_limit(*rise_ms, 0,
					ECHOUX_PULSE_SLOPE_MAX_MS);
		f = aw9110_echoux_limit(*fall_ms, 0,
					ECHOUX_PULSE_SLOPE_MAX_MS);
		on = 0;
		off = 0;
	} else if (num_params == 3) {
		r = aw9110_echoux_limit(*rise_ms, 0,
					ECHOUX_PULSE_SLOPE_MAX_MS);
		f = aw9110_echoux_limit(*fall_ms, 0,
					ECHOUX_PULSE_SLOPE_MAX_MS);
		on =  aw9110_echoux_limit(*on_ms, 0,
					ECHOUX_PULSE_ONOFF_MAX_MS);
		off = 0;
	} else {
		r = aw9110_echoux_limit(*rise_ms, 0,
					ECHOUX_PULSE_SLOPE_MAX_MS);
		f = aw9110_echoux_limit(*fall_ms, 0,
					ECHOUX_PULSE_SLOPE_MAX_MS);
		on =  aw9110_echoux_limit(*on_ms, 0,
					ECHOUX_PULSE_ONOFF_MAX_MS);
		off = aw9110_echoux_limit(*off_ms, 0,
					ECHOUX_PULSE_ONOFF_MAX_MS);
	}

	*rise_ms = r;
	*fall_ms = f;
	*on_ms = on;
	*off_ms = off;
}

/*
 * rgb: A string like '101', or '011', etc.
 */
static void aw9110_echoux_parse_rgb(const unsigned int rgb,
		unsigned char *r_out,
		unsigned char *g_out,
		unsigned char *b_out)
{
	*r_out = (rgb >> 16) & 0xff;
	*g_out = (rgb >> 8) & 0xff;
	*b_out = rgb & 0xff;
}

static void aw9110_convert_to_rgb(uint8_t *colorarray, int bitmap)
{
	int i, j;

	for (i = NUM_LED_CALIB_COLORS - 1, j = 0; i >= 0; i--, j++)
		colorarray[j] = (bitmap & (BYTEMASK << 8 * i)) >> 8 * i;
}

static ssize_t aw9110_echoux_store(struct device *dev,
		struct device_attribute *attr,
		const char *buf, size_t len)
{
	/* The options */
	char state[8];
	unsigned int rgb;
	int rise_ms, on_ms, fall_ms, off_ms;
	int num_options;
	int parsed_state;
	unsigned char red, green, blue;

	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9110 *aw9110 = container_of(led_cdev, struct aw9110, cdev);

	num_options = sscanf(buf, "%x %s %d %d %d %d",
			&rgb, state, &rise_ms, &on_ms, &fall_ms, &off_ms);

	if (num_options < 1) {
		pr_err("%s No options??\n", __func__);
		return len;
	}

	aw9110_echoux_parse_rgb(rgb,
			&red, &green, &blue);
	parsed_state = ECHOUX_STATE_SOLID;

	if (num_options >= 2) {
		switch (state[0]) {
		case 's':
		case 'S':
			break;
		case 'p':
		case 'P':
			parsed_state =	ECHOUX_STATE_PULSING;
			aw9110_echoux_validate_pulse_times(num_options - 2,
					&rise_ms, &on_ms, &fall_ms, &off_ms);
			break;
		default:
			pr_err("%s <%s> is not a valid state\n",
				__func__, state);
			return len;
		}
	}

	if (parsed_state == ECHOUX_STATE_SOLID)
		aw9110_echoux_solid_state(aw9110, red, green, blue);
	else {
		unsigned char rise_time, on_time, fall_time, off_time;

		rise_time =  aw9110_echoux_get_risefall_const(rise_ms);
		on_time =  aw9110_echoux_get_onoff_const(on_ms);
		fall_time =  aw9110_echoux_get_risefall_const(fall_ms);
		off_time =	aw9110_echoux_get_onoff_const(off_ms);
		aw9110_echoux_pulsing_state(aw9110, red, green, blue,
			rise_time, on_time, fall_time, off_time);
	}

	return len;
}

static ssize_t aw9110_echoux_show(struct device *dev,
		struct device_attribute *attr,
		char *buf)
{
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9110 *aw9110 = container_of(led_cdev, struct aw9110, cdev);
	ssize_t len = 0;

	len += snprintf(buf + len, PAGE_SIZE - len,
"aw9110_echoux() Usage:\n"
"echo [rgb] solid > echoux\n"
"echo [rgb] pulsing [rising(ms)] [on(ms)] [falling(ms)] [off(ms)] > echoux\n"
"\t [rgb] bit 0-7 brightness for blue, bit 8-15 brightness for green\n"
"\t bit 16-24 brightness for red"
"\t if 'pulsing', rising, and falling = [0..5040](ms)\n"
"\t if 'pulsing', on, and off = [0..20160](ms)\n"
"Examples:\n"
"echo 0xffffff > echoux\n"
"\t Will turn led on in solid white color at max-brightness\n"
"echo 0 > echoux\n"
"\t Will turn led off\n"
"echo 0xffff00 > echoux\n"
"\t Will turn led on in solid yellow color\n"
"echo 0xff0000 pulsing > echoux\n"
"\t led pulses red with rising,on,falling,off=1000,0,1000,0\n"
"echo 0x00ff00 pulsing 500 1000 500 1000 > echoux\n"
"\t led pulses blue with rising,on,falling,off=500,1000,500,1000\n\n"
"Default State info:\n"
"def_state=%d, def_color=%x, rise_time=%d, on_time=%d, "
"fall_time=%d, off_time=%d\n",
aw9110->default_state, aw9110->default_color, aw9110->rise_time,
aw9110->on_time, aw9110->fall_time, aw9110->off_time);
	return len;
}

static ssize_t aw9110_ledcalibenable_store(struct device *dev,
		struct device_attribute *attr,
		const char *buf, size_t len)
{
	int ret;
	int temp;
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9110 *aw9110 = container_of(led_cdev, struct aw9110, cdev);

	ret = kstrtoint(buf, 10, &temp);
	if (ret)
		return ret;

	aw9110->ledcalibenable = temp;

	return len;
}

static ssize_t aw9110_ledcalibenable_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9110 *aw9110 = container_of(led_cdev, struct aw9110, cdev);
	int ret;

	ret = sprintf(buf, "%d\n", aw9110->ledcalibenable);

	return ret;
}

static ssize_t aw9110_ledpwmscaling_store(struct device *dev,
		struct device_attribute *attr,
		const char *buf, size_t len)
{
	int ret;
	int temp;
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9110 *aw9110 = container_of(led_cdev, struct aw9110, cdev);

	ret = kstrtoint(buf, 16, &temp);
	if (ret)
		return ret;

	aw9110_convert_to_rgb(aw9110->ledpwmscalingrgb, temp);
	pr_debug("ledpwmscaling = 0x%x\n", temp);

	return len;
}

static ssize_t aw9110_ledpwmscaling_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9110 *aw9110 = container_of(led_cdev, struct aw9110, cdev);
	int ret = 0, i;

	for (i = 0; i < NUM_LED_CALIB_COLORS; i++)
		ret += sprintf(buf + ret, "%x",
				aw9110->ledpwmscalingrgb[i]);

	return ret;
}

static ssize_t aw9110_ledpwmmaxlimit_store(struct device *dev,
		struct device_attribute *attr,
		const char *buf, size_t len)
{
	int ret, temp;
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9110 *aw9110 = container_of(led_cdev, struct aw9110, cdev);

	ret = kstrtoint(buf, 16, &temp);
	if (ret)
		return ret;

	aw9110_convert_to_rgb(aw9110->ledpwmmaxlimiterrgb, temp);
	pr_debug("ledpwmmaxlimit = 0x%x\n", temp);

	return len;
}

static ssize_t aw9110_ledpwmmaxlimit_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9110 *aw9110 = container_of(led_cdev, struct aw9110, cdev);
	int ret = 0, i;

	for (i = 0; i < NUM_LED_CALIB_COLORS; i++)
		ret += sprintf(buf + ret, "%x",
				aw9110->ledpwmmaxlimiterrgb[i]);

	return ret;
}

static DEVICE_ATTR(reg, S_IWUSR | S_IRUGO,
			aw9110_reg_show, aw9110_reg_store);
static DEVICE_ATTR(hwen, S_IWUSR | S_IRUGO,
			aw9110_hwen_show, aw9110_hwen_store);
static DEVICE_ATTR(echoux, S_IWUSR | S_IRUGO,
			aw9110_echoux_show, aw9110_echoux_store);
static DEVICE_ATTR(ledcalibenable, S_IWUSR | S_IRUGO,
			aw9110_ledcalibenable_show, aw9110_ledcalibenable_store);
static DEVICE_ATTR(ledpwmmaxlimit, S_IWUSR | S_IRUGO,
			aw9110_ledpwmmaxlimit_show, aw9110_ledpwmmaxlimit_store);
static DEVICE_ATTR(ledpwmscaling, S_IWUSR | S_IRUGO,
			aw9110_ledpwmscaling_show, aw9110_ledpwmscaling_store);

static struct attribute *aw9110_attributes[] = {
	&dev_attr_reg.attr,
	&dev_attr_hwen.attr,
	&dev_attr_echoux.attr,
	&dev_attr_ledcalibenable.attr,
	&dev_attr_ledpwmmaxlimit.attr,
	&dev_attr_ledpwmscaling.attr,
	NULL
};

static struct attribute_group aw9110_attribute_group = {
	.attrs	= aw9110_attributes
};


/******************************************************************************
 *
 * Make sure some parameters defined in the dts make sense. Otherwise, coerce
 * those parameters to sensible values
 *
 *****************************************************************************/
static void aw9110_validate_dts_defaults(struct aw9110 *aw9110)
{
	/* Validate default state */
	if (aw9110->default_state ==  ECHOUX_STATE_OFF) {
		/* No need to validate */
		return;
	}
	if (aw9110->default_state > ECHOUX_STATE_PULSING) {
		dev_warn(aw9110->dev, "Unknown default_state=%u\n",
			aw9110->default_state);
		aw9110->default_state = ECHOUX_STATE_OFF;
		return;
	}

	/* Validate default color */
	if (aw9110->default_color == ECHOUX_COLOR_BLACK) {
		/* Really? Let's turn it off then */
		dev_warn(aw9110->dev, "Black Color? Really? Will turn off.\n");
		aw9110->default_state = ECHOUX_STATE_OFF;
		return;
	}
	if (aw9110->default_color > ECHOUX_COLOR_WHITE) {
		dev_warn(aw9110->dev, "default_color 0x%x is bigger than 0x%x. \
		Will force it to 0x%x\n", aw9110->default_color,
		ECHOUX_COLOR_WHITE, ECHOUX_COLOR_WHITE);
		aw9110->default_color = ECHOUX_COLOR_WHITE;
	}

	if (aw9110->default_state != ECHOUX_STATE_PULSING) {
		/* No need to validate curve time constants. */
		return;
	}

	/* Finally validate rise,on,fall and off times. */
	if (aw9110->rise_time > ECHOUX_CURVE_TIME_5040MS)
		aw9110->rise_time = ECHOUX_CURVE_TIME_5040MS;

	if (aw9110->fall_time > ECHOUX_CURVE_TIME_5040MS)
		aw9110->fall_time = ECHOUX_CURVE_TIME_5040MS;

	if (aw9110->on_time > ECHOUX_CURVE_TIME_20160MS)
		aw9110->on_time = ECHOUX_CURVE_TIME_20160MS;

	if (aw9110->off_time > ECHOUX_CURVE_TIME_20160MS)
		aw9110->off_time = ECHOUX_CURVE_TIME_20160MS;

}


/******************************************************
 *
 * led class dev
 *
 ******************************************************/
static int aw9110_parse_led_cdev(struct aw9110 *aw9110,
		struct device_node *np)
{
	struct device_node *temp;
	int ret = -1;

	for_each_child_of_node(np, temp) {
		ret = of_property_read_string(temp, "aw9110,name",
				&aw9110->cdev.name);
		if (ret < 0) {
			dev_err(aw9110->dev,
				"Failure reading led name, ret = %d\n", ret);
			goto free_pdata;
		}
		ret = of_property_read_u32(temp, "aw9110,imax",
				&aw9110->imax);
		if (ret < 0) {
			dev_err(aw9110->dev,
				"Failure reading imax, ret = %d\n", ret);
			goto free_pdata;
		}
		ret = of_property_read_u32(temp, "aw9110,brightness",
				&aw9110->cdev.brightness);
		if (ret < 0) {
			dev_err(aw9110->dev,
				"Failure reading brightness, ret = %d\n", ret);
			goto free_pdata;
		}
		ret = of_property_read_u32(temp, "aw9110,max_brightness",
				&aw9110->cdev.max_brightness);
		if (ret < 0) {
			dev_err(aw9110->dev,
			"Failure reading max brightness, ret = %d\n", ret);
			goto free_pdata;
		}
		ret = of_property_read_u32(temp, "aw9110,rise_time",
				&aw9110->rise_time);
		if (ret < 0) {
			dev_warn(aw9110->dev,
			"Failure reading rise_time, ret = %d\n", ret);
		}
		ret = of_property_read_u32(temp, "aw9110,on_time",
				&aw9110->on_time);
		if (ret < 0) {
			dev_warn(aw9110->dev,
			"Failure reading on_time, ret = %d\n", ret);
		}
		ret = of_property_read_u32(temp, "aw9110,fall_time",
				&aw9110->fall_time);
		if (ret < 0) {
			dev_warn(aw9110->dev,
				"Failure reading fall_time, ret = %d\n", ret);
		}
		ret = of_property_read_u32(temp, "aw9110,off_time",
				&aw9110->off_time);
		if (ret < 0) {
			dev_warn(aw9110->dev,
				"Failure reading off_time, ret = %d\n", ret);
		}
		ret =  of_property_read_u32(temp, "aw9110,default_state",
				&aw9110->default_state);
		if (ret < 0) {
			dev_warn(aw9110->dev,
			"Failure reading default_state, ret = %d\n", ret);
			aw9110->default_state = ECHOUX_STATE_OFF;
		}
		ret =  of_property_read_u32(temp, "aw9110,default_color",
				&aw9110->default_color);
		if (ret < 0) {
			if (aw9110->default_state == ECHOUX_STATE_OFF) {
				/* This error case is irrelevant because the
				 * state is off anyways.
				 */
				aw9110->default_color = ECHOUX_COLOR_BLACK;
			} else {
				dev_warn(aw9110->dev,
				"Failure reading default_color, ret = %d\n",
				ret);
				aw9110->default_color = ECHOUX_DEFAULT_COLOR;
			}
		}

	}

	INIT_WORK(&aw9110->brightness_work, aw9110_brightness_work);
	aw9110_validate_dts_defaults(aw9110);

	aw9110->cdev.brightness_set = aw9110_set_brightness;
	ret = led_classdev_register(aw9110->dev, &aw9110->cdev);

	aw9110->ledcalibenable = ledcalibparams[INDEX_LEDCALIBENABLE];

	if (aw9110->ledcalibenable) {
		/*
		* Extract the individual calibration byte for each color from
		* the int value passed in by the lk
		*/
		aw9110_convert_to_rgb(aw9110->ledpwmscalingrgb,
					ledcalibparams[INDEX_PWMSCALING]);
		aw9110_convert_to_rgb(aw9110->ledpwmmaxlimiterrgb,
					ledcalibparams[INDEX_PWMMAXLIMIT]);
	} else {
		aw9110_convert_to_rgb(aw9110->ledpwmscalingrgb,
					LED_PWM_SCALING_DEFAULT);
		aw9110_convert_to_rgb(aw9110->ledpwmmaxlimiterrgb,
					LED_PWM_MAX_LIMIT_DEFAULT);
	}

	if (ret) {
		dev_err(aw9110->dev,
				"unable to register led ret=%d\n", ret);
		goto free_pdata;
	}

	ret = sysfs_create_group(&aw9110->cdev.dev->kobj,
			&aw9110_attribute_group);
	if (ret) {
		dev_err(aw9110->dev, "led sysfs ret: %d\n", ret);
		goto free_class;
	}

	return 0;

free_class:
	led_classdev_unregister(&aw9110->cdev);
free_pdata:
	return ret;
}


/******************************************************
 *
 * Should be run once probe is finished.
 *
 ******************************************************/
static void aw9110_run_default_state(struct aw9110 *aw9110)
{
	unsigned char red;
	unsigned char green;
	unsigned char blue;

	if (aw9110->default_state == ECHOUX_STATE_OFF)
		return;

	aw9110_i2c_write(aw9110, REG_CTRL, aw9110->imax);

	aw9110_echoux_parse_rgb(aw9110->default_color,
			&red, &green, &blue);

	if (aw9110->default_state == ECHOUX_STATE_SOLID) {
		aw9110_echoux_solid_state(aw9110, red, green, blue);
		return;
	}

	/* Pulsing state */
	aw9110_echoux_pulsing_state(aw9110, red, green, blue,
			aw9110->rise_time, aw9110->on_time,
			aw9110->fall_time, aw9110->off_time);
}

static int aw9110_suspend(struct device *dev)
{
	struct aw9110 *pdata = dev_get_drvdata(dev);

	pdata->reset_gpio_state_save = gpio_get_value(pdata->reset_gpio);
	aw9110_hw_power(pdata, false);

	pr_debug("%s leave\n", __func__);

	return 0;
}

static int aw9110_resume(struct device *dev)
{
	struct aw9110 *pdata = dev_get_drvdata(dev);

	aw9110_hw_power(pdata, !!pdata->reset_gpio_state_save);

	pr_debug("%s leave\n", __func__);

	return 0;
}

static SIMPLE_DEV_PM_OPS(aw9110_pm_ops, aw9110_suspend,
			 aw9110_resume);


/******************************************************
 *
 * i2c driver
 *
 ******************************************************/
static int aw9110_i2c_probe(struct i2c_client *i2c,
			const struct i2c_device_id *id)
{
	struct aw9110 *aw9110;
	struct device_node *np = i2c->dev.of_node;
	int ret;

	pr_info("%s enter\n", __func__);

	if (!i2c_check_functionality(i2c->adapter, I2C_FUNC_I2C)) {
		dev_err(&i2c->dev, "check_functionality failed\n");
		return -EIO;
	}

	aw9110 = devm_kzalloc(&i2c->dev, sizeof(struct aw9110), GFP_KERNEL);
	if (aw9110 == NULL)
		return -ENOMEM;

	aw9110->dev = &i2c->dev;
	aw9110->i2c = i2c;

	i2c_set_clientdata(i2c, aw9110);

	/* aw9110 rst & int */
	if (np) {
		ret = aw9110_parse_dt(&i2c->dev, aw9110, np);
		if (ret) {
			dev_err(&i2c->dev,
			"%s: failed to parse device tree node\n", __func__);
			goto err;
		}
	} else
		aw9110->reset_gpio = -1;

	if (gpio_is_valid(aw9110->reset_gpio)) {
		ret = devm_gpio_request_one(&i2c->dev, aw9110->reset_gpio,
				GPIOF_OUT_INIT_LOW, "aw9110_rst");
		if (ret) {
			dev_err(&i2c->dev, "%s: rst request failed\n",
					__func__);
			goto err;
		}
	}

	/* hardware reset */
	/* This line (hardware reset) is VERY important, otherwise
	 * aw9110_read_chipid will fail.
	 */
	aw9110_hw_reset(aw9110);

	/* aw9110 chip id */
	ret = aw9110_read_chipid(aw9110);
	if (ret < 0) {
		dev_err(&i2c->dev, "%s: aw9110_read_chipid failed ret=%d\n",
			__func__, ret);
		goto err_id;
	}

	dev_set_drvdata(&i2c->dev, aw9110);

	aw9110_parse_led_cdev(aw9110, np);
	if (ret < 0) {
		dev_err(&i2c->dev, "%s error creating led class dev\n",
		__func__);
		goto err_sysfs;
	}

	aw9110_run_default_state(aw9110);

	pr_info("%s probe completed successfully!\n", __func__);

	return 0;

err_sysfs:
err_id:
err:
	return ret;
}

static int aw9110_i2c_remove(struct i2c_client *i2c)
{
	struct aw9110 *aw9110 = i2c_get_clientdata(i2c);

	pr_info("%s enter\n", __func__);

	if (gpio_is_valid(aw9110->reset_gpio))
		devm_gpio_free(&i2c->dev, aw9110->reset_gpio);

	return 0;
}

static const struct i2c_device_id aw9110_i2c_id[] = {
	{ AW9110_I2C_NAME, 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, aw9110_i2c_id);

static const struct of_device_id aw9110_dt_match[] = {
	{ .compatible = "awinic,aw9110_led" },
	{ },
};

static struct i2c_driver aw9110_i2c_driver = {
	.driver			= {
		.name		= AW9110_I2C_NAME,
		.owner		= THIS_MODULE,
		.of_match_table = of_match_ptr(aw9110_dt_match),
		.pm = &aw9110_pm_ops,
	},
	.probe			= aw9110_i2c_probe,
	.remove			= aw9110_i2c_remove,
	.id_table		= aw9110_i2c_id,
};


static int __init aw9110_i2c_init(void)
{
	int ret = 0;

	pr_info("aw9110 driver version %s\n", AW9110_VERSION);

	ret = i2c_add_driver(&aw9110_i2c_driver);
	if (ret) {
		pr_err("fail to add aw9110 device into i2c\n");
		return ret;
	}

	return 0;
}
module_init(aw9110_i2c_init);


static void __exit aw9110_i2c_exit(void)
{
	i2c_del_driver(&aw9110_i2c_driver);
}
module_exit(aw9110_i2c_exit);


MODULE_DESCRIPTION("AW9110 LED Driver");
MODULE_LICENSE("GPL v2");
