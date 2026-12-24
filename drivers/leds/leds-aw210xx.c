// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * leds-aw210xx.c
 *
 * Copyright (c) 2021-2022 Amazon.com, Inc. or its affiliates. All Rights
 * Reserved
 *
 * The code contained herein is licensed under the GNU General Public
 * License Version 2. You may obtain a copy of the GNU General Public License
 * Version 2 or later at the following locations:
 *
 * http://www.opensource.org/licenses/gpl-license.html
 * http://www.gnu.org/copyleft/gpl.html
 */

#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/init.h>
#include <linux/leds.h>
#include <linux/led-class-rgb.h>
#include <linux/led-class-frame.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>
#include <uapi/linux/uleds.h>
#include <linux/math64.h>
#include <linux/interrupt.h>

/* AW21018 registers */
#define AW21018_REG_GCR       0x20
#define AW21018_REG_BR_BASE   0x21
#define AW21018_REG_UPDATE    0x45
#define AW21018_REG_SL_BASE   0x46
#define AW21018_REG_GCCR      0x58
#define AW21018_REG_PHCR      0x59
#define AW21018_REG_OSDCR     0x5A
#define AW21018_REG_OSST_BASE 0x5B
#define AW21018_REG_OTCR      0x5E
#define AW21018_REG_SSCR      0x5F
#define AW21018_REG_UVCR      0x60
#define AW21018_REG_GCR2      0x61
#define AW21018_REG_GCR3      0x62
#define AW21018_REG_RST       0x70
#define AW21018_REG_PATCFG    0x80
#define AW21018_REG_PATGO     0x81
#define AW21018_REG_PATT_BASE 0x82
#define AW21018_REG_GBRH      0x86
#define AW21018_REG_GBRL      0x87
#define AW21018_REG_GSLR      0x88
#define AW21018_REG_GSLG      0x89
#define AW21018_REG_GSLB      0x8A
#define AW21018_REG_GCFG      0x8B

/* AW21024 and AW21036 registers */
#define AW21036_REG_GCR       0x00
#define AW21036_REG_BR_BASE   0x01
#define AW21036_REG_UPDATE    0x49
#define AW21036_REG_COL_BASE  0x4A
#define AW21036_REG_GCCR      0x6E
#define AW21036_REG_PHCR      0x70
#define AW21036_REG_OSDCR     0x71
#define AW21036_REG_OSST_BASE 0x72
#define AW21036_REG_OTCR      0x77
#define AW21036_REG_SSCR      0x78
#define AW21036_REG_UVCR      0x79
#define AW21036_REG_GCR2      0x7A
#define AW21036_REG_GCR4      0x7C
#define AW21036_REG_VER       0x7E
#define AW21036_REG_RST       0x7F
#define AW21036_REG_WBR       0x90
#define AW21036_REG_WBG       0x91
#define AW21036_REG_WBB       0x92
#define AW21036_REG_PATCFG    0xA0
#define AW21036_REG_PATGO     0xA1
#define AW21036_REG_PATT_BASE 0xA2
#define AW21036_REG_FADEH     0xA6
#define AW21036_REG_FADEL     0xA7
#define AW21036_REG_GCOLR     0xA8
#define AW21036_REG_GCOLG     0xA9
#define AW21036_REG_GCOLB     0xAA
#define AW21036_REG_GCFG0     0xAB
#define AW21036_REG_GCFG1     0xAC

#define AW210xx_SW_RESET          0x00
#define AW210xx_UPDATE_TRIGGER    0x00
#define AW210xx_CHIP_ENABLE       BIT(0)
#define AW210xx_RGBMD_ENABLE      BIT(0)
#define AW210xx_STARTUP_BR        0xFF

#define AW21018_GCFG0_BR_GROUP    0x7F
#define AW21024_GCFG0_BR_GROUP    0xFF
#define AW21024_GCFG1_BR_GROUP    0x10
#define AW21036_GCFG0_BR_GROUP    0xFF
#define AW21036_GCFG1_BR_GROUP    0x1F

#define AW21018_MAX_LED_STRINGS   6
#define AW21024_MAX_LED_STRINGS   8
#define AW21036_MAX_LED_STRINGS   12

#define AW21018_LED_CHANNELS      18
#define AW21024_LED_CHANNELS      24
#define AW21036_LED_CHANNELS      36
#define AW210xx_MAX_LED_CHANNELS  36

#define AW210xx_BANK_LED_DIV      3
#define AW21018_BANK_GCFG0_GSLDIS 6
#define AW21036_BANK_GCFG1_GSLDIS 4

#define NUM_LED_CALIB_PARAMS      3
#define BYTE_MASK                 0xFF
#define INDEX_LEDCALIBENABLE      0
#define INDEX_PWMSCALING          1
#define INDEX_PWMMAXLIMIT         2
#define LED_PWM_MAX_SCALING       0x7F
#define LED_PWM_SCALING_DEFAULT   0x7F7F7F
#define LED_PWM_MAX_LIMIT_DEFAULT 0xFFFFFF

#define LED_CALIB_COLOR_COUNT     3
#define LED_CALIB_RED_INDEX       0
#define LED_CALIB_GREEN_INDEX     1
#define LED_CALIB_BLUE_INDEX      2

enum e_led_type {
	e_led_rgb = 0,
	e_led_frame,
};

static int ledcalibparams[NUM_LED_CALIB_PARAMS];
static int led_params_count = NUM_LED_CALIB_PARAMS;

MODULE_PARM_DESC(ledcalibparams, "ledcalibparams=<enable/disable>, 0xRRGGBB(ledpwmscaling bitmap), 0xRRGGBB(ledpwmmaxlimit bitmap)");
module_param_array(ledcalibparams, int, &led_params_count, S_IRUGO);

enum aw210xx_model {
	AW21018 = 0,
	AW21024,
	AW21036,
};

enum e_rgb_map_idx {
	e_rgb_map_idx_red = 0,
	e_rgb_map_idx_green,
	e_rgb_map_idx_blue,
	e_rgb_map_idx_count,
};

enum e_ctrl_bank {
	e_ctrl_bank_disabled = 0,
	e_ctrl_bank_brightness,
	e_ctrl_bank_full,
	e_ctrl_bank_count,
};

struct aw210xx_led {
	u32 led_strings[AW21036_MAX_LED_STRINGS];
	char label[LED_MAX_NAME_SIZE];
	struct led_classdev_rgb rgb_cdev;
	struct led_classdev_frame frame_cdev;
	struct aw210xx *priv;
	int led_number;
	u8 ctrl_bank_enabled;
	u8 rgb_map[e_rgb_map_idx_count];
	u8 led_type;
};

/**
 * struct aw210xx -
 * @enable_gpio: Hardware enable gpio
 * @disp_fault_gpio: display fault from gpio
 * @regulator: LED supply regulator pointer
 * @client: Pointer to the I2C client
 * @regmap: Devices register map
 * @dev: Pointer to the devices device struct
 * @lock: Lock for reading/writing the device
 * @model_id: ID of the device
 * @leds: Array of LED strings
 */
struct aw210xx {
	struct gpio_desc *enable_gpio;
	struct gpio_desc *disp_fault_gpio;
	struct regulator *regulator;
	struct i2c_client *client;
	struct regmap *regmap;
	struct device *dev;
	struct mutex lock;
	enum aw210xx_model model_id;
	int disp_fault_irq;
	int max_leds;
	int num_of_leds;
	int num_of_led_channels;
	int led_max_brightness;

	u8 led_brightness0_reg;
	u8 mix_out0_reg;
	u8 bank_brt_reg;
	u8 bank_mix_reg;
	u8 reset_reg;
	u8 update_reg;
	u8 bank_gcfg0_reg;
	u8 bank_gcfg1_reg;
	u8 gcr_reg;
	u8 gccr_reg;
	u8 gcr2_reg;
	u8 wbr_reg;

	int ledcalibenable;
	u8 ledpwmmaxlimiterrgb[LED_CALIB_COLOR_COUNT];
	u8 ledpwmscalingrgb[LED_CALIB_COLOR_COUNT];
	/* This needs to be at the end of the struct */
	struct aw210xx_led leds[];
};

static const struct reg_default aw21018_reg_defs[] = {
	{AW21018_REG_GCR, 0x00},
	{AW21018_REG_BR_BASE, 0x00},
	{AW21018_REG_UPDATE, 0x00},
	{AW21018_REG_SL_BASE, 0x00},
	{AW21018_REG_GCCR, 0x00},
	{AW21018_REG_PHCR, 0x00},
	{AW21018_REG_OSDCR, 0x00},
	{AW21018_REG_OSST_BASE, 0x00},
	{AW21018_REG_OTCR, 0x00},
	{AW21018_REG_SSCR, 0x00},
	{AW21018_REG_UVCR, 0x00},
	{AW21018_REG_GCR2, 0x00},
	{AW21018_REG_GCR3, 0x00},
	{AW21018_REG_RST, 0x02},
	{AW21018_REG_PATCFG, 0x00},
	{AW21018_REG_PATGO, 0x00},
	{AW21018_REG_PATT_BASE, 0x00},
	{AW21018_REG_GBRH, 0x00},
	{AW21018_REG_GBRL, 0x00},
	{AW21018_REG_GSLR, 0x00},
	{AW21018_REG_GSLG, 0x00},
	{AW21018_REG_GSLB, 0x00},
	{AW21018_REG_GCFG, 0x00},
};

static const struct reg_default aw21036_reg_defs[] = {
	{AW21036_REG_GCR, 0x00},
	{AW21036_REG_BR_BASE, 0x00},
	{AW21036_REG_UPDATE, 0x00},
	{AW21036_REG_COL_BASE, 0x00},
	{AW21036_REG_GCCR, 0x00},
	{AW21036_REG_PHCR, 0x00},
	{AW21036_REG_OSDCR, 0x00},
	{AW21036_REG_OSST_BASE, 0x00},
	{AW21036_REG_OTCR, 0x00},
	{AW21036_REG_SSCR, 0x00},
	{AW21036_REG_UVCR, 0x00},
	{AW21036_REG_GCR2, 0x00},
	{AW21036_REG_GCR4, 0x00},
	{AW21036_REG_VER, 0xA8},
	{AW21036_REG_RST, 0x18},
	{AW21036_REG_WBR, 0xFF},
	{AW21036_REG_WBG, 0xFF},
	{AW21036_REG_WBB, 0xFF},
	{AW21036_REG_PATCFG, 0x00},
	{AW21036_REG_PATGO, 0x00},
	{AW21036_REG_PATT_BASE, 0x00},
	{AW21036_REG_FADEH, 0x00},
	{AW21036_REG_FADEL, 0x00},
	{AW21036_REG_GCOLR, 0x00},
	{AW21036_REG_GCOLG, 0x00},
	{AW21036_REG_GCOLB, 0x00},
	{AW21036_REG_GCFG0, 0x00},
	{AW21036_REG_GCFG1, 0x00},
};

static struct regmap_config aw21018_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,

	.max_register = AW21018_REG_GCFG,
	.reg_defaults = aw21018_reg_defs,
	.num_reg_defaults = ARRAY_SIZE(aw21018_reg_defs),
	.cache_type = REGCACHE_RBTREE,
};

static struct regmap_config aw21036_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,

	.max_register = AW21036_REG_GCFG1,
	.reg_defaults = aw21036_reg_defs,
	.num_reg_defaults = ARRAY_SIZE(aw21036_reg_defs),
	.cache_type = REGCACHE_RBTREE,
};

static struct aw210xx_led *rgbled_cdev_to_led(struct led_classdev_rgb *rgbled_cdev)
{
	return container_of(rgbled_cdev, struct aw210xx_led, rgb_cdev);
}

static struct aw210xx_led *ledframe_cdev_to_led(struct led_classdev_frame *ledframe_cdev)
{
	return container_of(ledframe_cdev, struct aw210xx_led, frame_cdev);
}

static int aw210xx_set_color(struct led_classdev_rgb *rgbled_cdev)
{
	struct led_rgb_colors *colors = &rgbled_cdev->rgb_colors;
	struct aw210xx_led *led = rgbled_cdev_to_led(rgbled_cdev);
	struct aw210xx *priv = led->priv;
	u8 bulk_write_offset = 0;
	u8 led_offset = 0;
	int ret, scaled_value;
	u8 colorArray[e_rgb_map_idx_count] = {0};

	if (led->ctrl_bank_enabled == e_ctrl_bank_full) {
		bulk_write_offset = priv->bank_mix_reg;
	} else {
		led_offset = (led->led_number * 3);
		bulk_write_offset = priv->mix_out0_reg + led_offset;
	}

	if (priv->ledcalibenable) {
		scaled_value = (int) priv->ledpwmscalingrgb[LED_CALIB_RED_INDEX] *
				colors->red / LED_PWM_MAX_SCALING;
		colors->red = min_t(int, scaled_value,
				(int) priv->ledpwmmaxlimiterrgb[LED_CALIB_RED_INDEX]);
		scaled_value = (int) priv->ledpwmscalingrgb[LED_CALIB_GREEN_INDEX] *
				colors->green / LED_PWM_MAX_SCALING;

		colors->green = min_t(int, scaled_value,
				(int) priv->ledpwmmaxlimiterrgb[LED_CALIB_GREEN_INDEX]);
		scaled_value = (int) priv->ledpwmscalingrgb[LED_CALIB_BLUE_INDEX] *
				colors->blue / LED_PWM_MAX_SCALING;
		colors->blue = min_t(int, scaled_value,
				(int) priv->ledpwmmaxlimiterrgb[LED_CALIB_BLUE_INDEX]);
	}
	colorArray[led->rgb_map[e_rgb_map_idx_red]] = colors->red;
	colorArray[led->rgb_map[e_rgb_map_idx_green]] = colors->green;
	colorArray[led->rgb_map[e_rgb_map_idx_blue]] = colors->blue;

	mutex_lock(&led->priv->lock);
	ret = regmap_bulk_write(priv->regmap, bulk_write_offset, colorArray,
				e_rgb_map_idx_count);
	if (ret)
		dev_err(&priv->client->dev, "Cannot write LED value\n");
	mutex_unlock(&led->priv->lock);

	return ret;
}

static int aw210xx_set_red(struct led_classdev_rgb *rgbled_cdev,
				enum led_brightness brightness)
{
	struct led_rgb_colors *colors = &rgbled_cdev->rgb_colors;
	struct aw210xx_led *led = rgbled_cdev_to_led(rgbled_cdev);
	struct aw210xx *priv = led->priv;
	u8 led_offset;
	u8 red_reg;
	int ret, scaled_value;

	if (led->ctrl_bank_enabled == e_ctrl_bank_full) {
		red_reg = priv->bank_mix_reg + led->rgb_map[e_rgb_map_idx_red];
	} else {
		led_offset = (led->led_number * 3);
		red_reg = priv->mix_out0_reg + led_offset + led->rgb_map[e_rgb_map_idx_red];
	}

	if (priv->ledcalibenable) {
		scaled_value = (int) priv->ledpwmscalingrgb[LED_CALIB_RED_INDEX]
				* brightness / LED_PWM_MAX_SCALING;
		brightness = min_t(int, scaled_value,
				(int) priv->ledpwmmaxlimiterrgb[LED_CALIB_RED_INDEX]);

		colors->red = brightness;
	}

	mutex_lock(&led->priv->lock);
	ret = regmap_write(priv->regmap, red_reg, brightness);
	if (ret)
		dev_err(&priv->client->dev, "Cannot write LED value\n");
	mutex_unlock(&led->priv->lock);

	return ret;
}

static int
__aw210xx_get_individual_rgb_brightness(struct led_classdev_rgb *rgbled_cdev,
					enum e_rgb_map_idx led_color,
					enum led_brightness *brightness)
{
	struct aw210xx_led *led = rgbled_cdev_to_led(rgbled_cdev);
	struct aw210xx *priv = led->priv;
	u8 led_offset;
	u8 led_color_reg;
	int ret;

	if (led->ctrl_bank_enabled == e_ctrl_bank_full) {
		led_color_reg = priv->bank_mix_reg + led->rgb_map[led_color];
	} else {
		led_offset = (led->led_number * 3);
		led_color_reg = priv->mix_out0_reg + led_offset +
			  led->rgb_map[led_color];
	}

	mutex_lock(&led->priv->lock);
	ret = regmap_read(priv->regmap, led_color_reg, brightness);
	mutex_unlock(&led->priv->lock);
	if (ret)
		dev_err(&priv->client->dev,
			"Cannot read LED value. eRgbMapIdx=%d ret=%d\n",
			led_color, ret);

	return ret;
}

static enum led_brightness aw210xx_get_red(struct led_classdev_rgb *rgbled_cdev)
{
	int ret;
	enum led_brightness brightness;

	ret = __aw210xx_get_individual_rgb_brightness(
		rgbled_cdev, e_rgb_map_idx_red, &brightness);

	if (ret)
		brightness = LED_OFF;

	return brightness;
}

static int aw210xx_set_green(struct led_classdev_rgb *rgbled_cdev,
				enum led_brightness brightness)
{
	struct led_rgb_colors *colors = &rgbled_cdev->rgb_colors;
	struct aw210xx_led *led = rgbled_cdev_to_led(rgbled_cdev);
	struct aw210xx *priv = led->priv;
	u8 led_offset;
	u8 green_reg;
	int ret, scaled_value;

	if (led->ctrl_bank_enabled == e_ctrl_bank_full) {
		green_reg = priv->bank_mix_reg + led->rgb_map[e_rgb_map_idx_green];
	} else {
		led_offset = (led->led_number * 3);
		green_reg = priv->mix_out0_reg + led_offset + led->rgb_map[e_rgb_map_idx_green];
	}

	if (priv->ledcalibenable) {
		scaled_value = (int) priv->ledpwmscalingrgb[LED_CALIB_GREEN_INDEX]
				* brightness / LED_PWM_MAX_SCALING;
		brightness = min_t(int, scaled_value,
				(int) priv->ledpwmmaxlimiterrgb[LED_CALIB_GREEN_INDEX]);

		colors->green = brightness;
	}

	mutex_lock(&led->priv->lock);
	ret = regmap_write(priv->regmap, green_reg, brightness);
	if (ret)
		dev_err(&priv->client->dev, "Cannot write LED value\n");
	mutex_unlock(&led->priv->lock);

	return ret;
}

static enum led_brightness
aw210xx_get_green(struct led_classdev_rgb *rgbled_cdev)
{
	int ret;
	enum led_brightness brightness;

	ret = __aw210xx_get_individual_rgb_brightness(
		rgbled_cdev, e_rgb_map_idx_green, &brightness);

	if (ret)
		brightness = LED_OFF;

	return brightness;
}

static int aw210xx_set_blue(struct led_classdev_rgb *rgbled_cdev,
				enum led_brightness brightness)
{
	struct led_rgb_colors *colors = &rgbled_cdev->rgb_colors;
	struct aw210xx_led *led = rgbled_cdev_to_led(rgbled_cdev);
	struct aw210xx *priv = led->priv;
	u8 led_offset;
	u8 blue_reg;
	int ret, scaled_value;

	if (led->ctrl_bank_enabled == e_ctrl_bank_full) {
		blue_reg = priv->bank_mix_reg + led->rgb_map[e_rgb_map_idx_blue];
	} else {
		led_offset = (led->led_number * 3);
		blue_reg = priv->mix_out0_reg + led_offset + led->rgb_map[e_rgb_map_idx_blue];
	}

	if (priv->ledcalibenable) {
		scaled_value = (int) priv->ledpwmscalingrgb[LED_CALIB_BLUE_INDEX]
				* brightness / LED_PWM_MAX_SCALING;
		brightness = min_t(int, scaled_value,
				(int) priv->ledpwmmaxlimiterrgb[LED_CALIB_BLUE_INDEX]);

		colors->blue = brightness;
	}

	mutex_lock(&led->priv->lock);
	ret = regmap_write(priv->regmap, blue_reg, brightness);
	if (ret)
		dev_err(&priv->client->dev, "Cannot write LED value\n");
	mutex_unlock(&led->priv->lock);

	return ret;
}

static enum led_brightness
aw210xx_get_blue(struct led_classdev_rgb *rgbled_cdev)
{
	int ret;
	enum led_brightness brightness;

	ret = __aw210xx_get_individual_rgb_brightness(
		rgbled_cdev, e_rgb_map_idx_blue, &brightness);

	if (ret)
		brightness = LED_OFF;

	return brightness;
}

static int aw210xx_brightness_set(struct aw210xx_led *led,
				enum led_brightness brt_val)
{
	struct aw210xx *priv = led->priv;
	int ret = 0;
	u8 reg_val, led_offset;
	u64 brt_limit = 255;

	/*calculate the real brightness*/
	brt_limit = div_u64(brt_val*priv->led_max_brightness, 255);

	mutex_lock(&led->priv->lock);
	led_offset = led->led_number;

	if (led->ctrl_bank_enabled == e_ctrl_bank_full) {
		reg_val = led->priv->bank_brt_reg;
	} else if (led->ctrl_bank_enabled == e_ctrl_bank_brightness) {
		/* AW21018 has two regs for BR (BRxxL BRxxH), only used BRxxL*/
		if (led->priv->model_id == AW21018)
			led_offset = (led->led_number * 2);
		reg_val = led->priv->led_brightness0_reg + led_offset;
	} else {
		// TODO: Update to bulk write for 3x led number
		/* AW21018 has two regs for BR (BRxxL BRxxH), only used BRxxL*/
		if (led->priv->model_id == AW21018)
			led_offset = (led->led_number * 2);
		reg_val = led->priv->led_brightness0_reg + led_offset;
	}

	ret = regmap_write(led->priv->regmap, reg_val, brt_limit);
	if (ret)
		dev_err(&led->priv->client->dev, "Cannot write brightness register\n");

	ret = regmap_write(led->priv->regmap, led->priv->update_reg, AW210xx_UPDATE_TRIGGER);
	if (ret)
		dev_err(&led->priv->client->dev, "Cannot write update register\n");

	mutex_unlock(&led->priv->lock);

	return ret;
}

static int aw210xx_rgb_brightness_set(struct led_classdev *led_cdev,
				enum led_brightness brt_val)
{
	struct led_classdev_rgb *rgbled_cdev = lcdev_to_rgbcdev(led_cdev);
	struct aw210xx_led *led = rgbled_cdev_to_led(rgbled_cdev);

	return aw210xx_brightness_set(led, brt_val);
}

static int aw210xx_frame_brightness_set(struct led_classdev *led_cdev,
				enum led_brightness brt_val)
{
	struct led_classdev_frame *ledframe_cdev = lcdev_to_framecdev(led_cdev);
	struct aw210xx_led *led = ledframe_cdev_to_led(ledframe_cdev);

	return aw210xx_brightness_set(led, brt_val);
}

static enum led_brightness aw210xx_brightness_get(struct aw210xx_led *led)
{
	unsigned int brt_val = 0;
	u8 reg_val, led_offset;
	int ret;

	mutex_lock(&led->priv->lock);
	led_offset = led->led_number;

	if (led->ctrl_bank_enabled == e_ctrl_bank_full) {
		reg_val = led->priv->bank_brt_reg;
	} else if (led->ctrl_bank_enabled == e_ctrl_bank_brightness) {
		/* AW21018 has two regs for BR (BRxxL BRxxH), only used BRxxL*/
		if (led->priv->model_id == AW21018)
			led_offset = (led->led_number * 2);
		reg_val = led->priv->led_brightness0_reg + led_offset;
	} else {
		// TODO: update to bulk read for 3x led number
		/* AW21018 has two regs for BR (BRxxL BRxxH), only used BRxxL*/
		if (led->priv->model_id == AW21018)
			led_offset = (led->led_number * 2);
		reg_val = led->priv->led_brightness0_reg + led_offset;
	}

	ret = regmap_read(led->priv->regmap, reg_val, &brt_val);

	mutex_unlock(&led->priv->lock);

	return brt_val;
}

static enum led_brightness aw210xx_rgb_brightness_get(struct led_classdev *led_cdev)
{
	struct led_classdev_rgb *rgbled_cdev = lcdev_to_rgbcdev(led_cdev);
	struct aw210xx_led *led = rgbled_cdev_to_led(rgbled_cdev);

	return aw210xx_brightness_get(led);
}

static enum led_brightness aw210xx_frame_brightness_get(struct led_classdev *led_cdev)
{
	struct led_classdev_frame *ledframe_cdev = lcdev_to_framecdev(led_cdev);
	struct aw210xx_led *led = ledframe_cdev_to_led(ledframe_cdev);

	return aw210xx_brightness_get(led);
}

static int aw210xx_set_frame(struct led_classdev_frame *ledframe_cdev)
{
	struct aw210xx_led *led = ledframe_cdev_to_led(ledframe_cdev);
	struct aw210xx *priv = led->priv;
	int ret, scaled_value;
	int i, c_index;
	u8 frame[AW210xx_MAX_LED_CHANNELS] = {0};

	for (i = 0; i < priv->num_of_led_channels; i++) {
		if (priv->ledcalibenable) {
			scaled_value = (int) priv->ledpwmscalingrgb[i % LED_CALIB_COLOR_COUNT] *
				ledframe_cdev->new_frame[i] / LED_PWM_MAX_SCALING;
			ledframe_cdev->new_frame[i] = min_t(int, scaled_value,
					(int) priv->ledpwmmaxlimiterrgb[i % LED_CALIB_COLOR_COUNT]);
		}

		c_index = ledframe_cdev->channel_map[i];
		frame[c_index] = ledframe_cdev->new_frame[i];
	}

	mutex_lock(&led->priv->lock);
	ret = regmap_bulk_write(priv->regmap, priv->mix_out0_reg, frame, priv->num_of_led_channels);
	if (ret)
		dev_err(&priv->client->dev, "Cannot update LED Frame\n");

	mutex_unlock(&led->priv->lock);

	return ret;
}

static struct led_frame_ops aw210xx_frame_ops = {
	.set_frame =  aw210xx_set_frame,
};

static int aw210xx_enable(struct aw210xx *priv)
{
	int ret;

	if (priv->regulator) {
		ret = regulator_enable(priv->regulator);
		if (ret) {
			dev_err(&priv->client->dev, "Failed to enable regulator\n");
			return ret;
		}
	}

	if (priv->enable_gpio) {
		ret = gpiod_direction_output(priv->enable_gpio, 1);
		/* tEN_H = 500 us*/
		usleep_range(500, 700);
		if (ret) {
			dev_err(&priv->client->dev, "Unable to set enable gpio\n");
			return ret;
		}
	} else {
		ret = regmap_write(priv->regmap, priv->reset_reg, AW210xx_SW_RESET);
		if (ret) {
			dev_err(&priv->client->dev, "Cannot reset the device\n");
			return ret;
		}
	}

	ret = regmap_write(priv->regmap, priv->gcr_reg, AW210xx_CHIP_ENABLE);
	if (ret)
		dev_err(&priv->client->dev, "Cannot write ctrl enable\n");

	ret = regmap_write(priv->regmap, priv->gccr_reg, AW210xx_STARTUP_BR);
	if (ret)
		dev_err(&priv->client->dev, "Cannot write global current control\n");

	ret = regmap_write(priv->regmap, priv->gcr2_reg, AW210xx_RGBMD_ENABLE);
	if (ret)
		dev_err(&priv->client->dev, "Cannot write brightness group\n");

	return ret;
}

static struct led_rgb_ops aw210xx_rgb_ops = {
	.set_color = aw210xx_set_color,
	.set_red_brightness = aw210xx_set_red,
	.set_green_brightness = aw210xx_set_green,
	.set_blue_brightness = aw210xx_set_blue,
};

static void aw210xx_set_led_values(struct aw210xx *priv)
{
	if (priv->model_id == AW21024 || priv->model_id == AW21036) {
		priv->led_brightness0_reg = AW21036_REG_BR_BASE;
		priv->mix_out0_reg = AW21036_REG_COL_BASE;
		priv->bank_brt_reg = AW21036_REG_FADEL;
		priv->bank_mix_reg = AW21036_REG_GCOLR;
		priv->reset_reg = AW21036_REG_RST;
		priv->update_reg = AW21036_REG_UPDATE;
		priv->bank_gcfg0_reg = AW21036_REG_GCFG0;
		priv->bank_gcfg1_reg = AW21036_REG_GCFG1;
		priv->gcr_reg = AW21036_REG_GCR;
		priv->gccr_reg = AW21036_REG_GCCR;
		priv->gcr2_reg = AW21036_REG_GCR2;
		priv->wbr_reg = AW21036_REG_WBR;
	} else {
		priv->led_brightness0_reg = AW21018_REG_BR_BASE;
		priv->mix_out0_reg = AW21018_REG_SL_BASE;
		priv->bank_brt_reg = AW21018_REG_GBRL;
		priv->bank_mix_reg = AW21018_REG_GSLR;
		priv->reset_reg = AW21018_REG_RST;
		priv->update_reg = AW21018_REG_UPDATE;
		priv->bank_gcfg0_reg = AW21018_REG_GCFG;
		priv->bank_gcfg1_reg = 0;
		priv->gcr_reg = AW21018_REG_GCR;
		priv->gccr_reg = AW21018_REG_GCCR;
		priv->gcr2_reg = AW21018_REG_GCR2;
		priv->wbr_reg = 0;
	}
}

static int aw210xx_set_banks(struct aw210xx_led *led)
{
	struct aw210xx *led_priv;
	int ret;

	if (!led->ctrl_bank_enabled)
		return 0;

	led_priv = led->priv;

	/*for aw210xx, every GE bit control 3 channal output*/
	if (led_priv->model_id == AW21018)
		ret = regmap_write(led_priv->regmap, led_priv->bank_gcfg0_reg,
				   AW21018_GCFG0_BR_GROUP);
		if (ret) {
			dev_err(&led_priv->client->dev,
				"AW21018: Cannot write REG_GCFG0\n");
		}
	else if (led_priv->model_id == AW21024) {
		ret = regmap_write(led_priv->regmap, led_priv->bank_gcfg0_reg,
				   AW21024_GCFG0_BR_GROUP);
		if (ret) {
			dev_err(&led_priv->client->dev,
				"AW21024: Cannot write REG_GCFG0\n");
		}
		ret = regmap_write(led_priv->regmap, led_priv->bank_gcfg1_reg,
				   AW21024_GCFG1_BR_GROUP);
		if (ret) {
			dev_err(&led_priv->client->dev,
				"AW21024: Cannot write REG_GCFG1\n");
		}
	} else {
		ret = regmap_write(led_priv->regmap, led_priv->bank_gcfg0_reg,
				   AW21036_GCFG0_BR_GROUP);
		if (ret) {
			dev_err(&led_priv->client->dev,
				"AW21036: Cannot write REG_GCFG0\n");
		}
		ret = regmap_write(led_priv->regmap, led_priv->bank_gcfg1_reg,
				   AW21036_GCFG1_BR_GROUP);
		if (ret) {
			dev_err(&led_priv->client->dev,
				"AW21036: Cannot write REG_GCFG1\n");
		}
	}

	return ret;
}

static irqreturn_t disp_fault_handler(int irq, void *private)
{
	struct aw210xx *priv = private;
	int ret;

	if (regulator_is_enabled(priv->regulator) > 0) {
		dev_err(&priv->client->dev, "== OVER VOLTAGE IN AW210XX | disabling LED regulator to cut power ==\n");
		ret = regulator_disable(priv->regulator);
		if (ret) {
			dev_err(&priv->client->dev, "Failed to disable regulator\n");
			return IRQ_NONE;
			}
	}

	return IRQ_HANDLED;
}

static int aw210xx_init(struct aw210xx *priv)
{
	int i;
	int ret;
	struct aw210xx_led *led;
	struct led_classdev *led_cdev;

	aw210xx_set_led_values(priv);

	ret = aw210xx_enable(priv);
	if (ret)
		return ret;

	if (priv->disp_fault_gpio) {
		ret = gpiod_to_irq(priv->disp_fault_gpio);
		if (ret < 0) {
			dev_err(&priv->client->dev, "Failed to get irq from disp_fault_gpio %d\n", ret);
		} else {
			priv->disp_fault_irq = ret;
		}

		if (priv->disp_fault_irq) {
			ret = devm_request_irq(&priv->client->dev, priv->disp_fault_irq, &disp_fault_handler,
				IRQF_TRIGGER_LOW, "display_fault", priv);
			if (ret < 0)
				dev_err(&priv->client->dev, "Failed to request irq");
		}
	}

	for (i = 0; i < priv->num_of_leds; i++) {
		led = &priv->leds[i];
		led->priv = priv;

		if (led->led_type == e_led_frame) {
			led->frame_cdev.ops = &aw210xx_frame_ops;
			led_cdev = &led->frame_cdev.led_cdev;
			led_cdev->name = led->label;
			led_cdev->brightness_set_blocking = aw210xx_frame_brightness_set;
			led_cdev->brightness_get = aw210xx_frame_brightness_get;
			ret = led_classdev_frame_register(&priv->client->dev, &led->frame_cdev);
			if (ret) {
				dev_err(&priv->client->dev, "led frame register err: %d\n", ret);
				while (--i >= 0) {
					led = &priv->leds[i];
					led_classdev_frame_unregister(&led->frame_cdev);
				}
				return ret;
			}

			led->ctrl_bank_enabled = e_ctrl_bank_full;
			ret = aw210xx_set_banks(led);
			if (ret)
				dev_err(&priv->client->dev, "Cannot set banks\n");

			aw210xx_brightness_set(led, AW210xx_STARTUP_BR);

			continue;
		}

		led->rgb_cdev.ops = &aw210xx_rgb_ops;
		led_cdev = &led->rgb_cdev.led_cdev;
		led_cdev->name = led->label;
		led_cdev->brightness_set_blocking = aw210xx_rgb_brightness_set;
		led_cdev->brightness_get = aw210xx_rgb_brightness_get;

		ret = led_classdev_rgb_register(&priv->client->dev, &led->rgb_cdev);
		if (ret) {
			dev_err(&priv->client->dev, "led register err: %d\n", ret);
			while (--i >= 0) {
				led = &priv->leds[i];
				led_classdev_rgb_unregister(&led->rgb_cdev);
			}
			return ret;
		}
		aw210xx_brightness_set(led, AW210xx_STARTUP_BR);
		led->ctrl_bank_enabled = e_ctrl_bank_brightness;
	}

	ret = regmap_write(priv->regmap, priv->update_reg, AW210xx_UPDATE_TRIGGER);
	if (ret)
		dev_err(&priv->client->dev, "Cannot write update register\n");

	return ret;
}

static void aw210xx_convert_to_rgb(u8 *rgb_array, int bitmap)
{
	int i;

	for (i = 0; i < LED_CALIB_COLOR_COUNT; i++)
		/*
		 * extract R, G, B value from bitmap(0xRRGGBB) and assign
		 * to rgb_array {R, G, B}
		 */
		rgb_array[i] = (bitmap & (BYTE_MASK << 8 *
				(LED_CALIB_COLOR_COUNT - i - 1))) >>
				8 * (LED_CALIB_COLOR_COUNT - i - 1);
}

static void aw210xx_initialize_led_calibrations(struct aw210xx *priv)
{
	priv->ledcalibenable = ledcalibparams[INDEX_LEDCALIBENABLE];

	if (priv->ledcalibenable) {
		aw210xx_convert_to_rgb(priv->ledpwmscalingrgb,
					ledcalibparams[INDEX_PWMSCALING]);
		aw210xx_convert_to_rgb(priv->ledpwmmaxlimiterrgb,
					ledcalibparams[INDEX_PWMMAXLIMIT]);
	} else {
		aw210xx_convert_to_rgb(priv->ledpwmscalingrgb,
					LED_PWM_SCALING_DEFAULT);
		aw210xx_convert_to_rgb(priv->ledpwmmaxlimiterrgb,
					LED_PWM_MAX_LIMIT_DEFAULT);
	}
}

static ssize_t global_current_store(struct device *dev,
					struct device_attribute *attr,
					const char *buf,
					size_t len)
{
	struct aw210xx *priv = i2c_get_clientdata(to_i2c_client(dev));
	uint8_t val;
	ssize_t ret;

	ret = kstrtou8(buf, 10, &val);
	if (ret) {
		dev_err(dev, "AW210xx: Invalid input to store GCCR\n");
		return ret;
	}
	if (val < 0 || val > 255) {
		dev_err(dev, "AW210xx: Invalid input to store GCCR\n");
		ret = -EINVAL;
		return ret;
	}

	mutex_lock(&priv->lock);

	ret = regmap_write(priv->regmap, priv->gccr_reg, val);
	if (ret)
		dev_err(&priv->client->dev, "Cannot write GCCR\n");

	mutex_unlock(&priv->lock);

	return len;
}

static ssize_t global_current_show(struct device *dev,
				   struct device_attribute *attr,
				   char *buf)
{
	struct aw210xx *priv = i2c_get_clientdata(to_i2c_client(dev));
	int val = 0;
	ssize_t ret;

	mutex_lock(&priv->lock);

	ret = regmap_read(priv->regmap, priv->gccr_reg, &val);
	if (ret) {
		dev_err(dev, "Cannot read GCCR\n");
		mutex_unlock(&priv->lock);
		return ret;
	}

	mutex_unlock(&priv->lock);

	ret = scnprintf(buf, PAGE_SIZE, "%d\n", val);

	return ret;
}

static DEVICE_ATTR_RW(global_current);

static ssize_t whitebalance_store(struct device *dev,
					struct device_attribute *attr,
					const char *buf,
					size_t len)
{
	struct aw210xx *priv = i2c_get_clientdata(to_i2c_client(dev));
	ssize_t ret;
	int red, green, blue;
	u8 wb_array[e_rgb_map_idx_count] = {0};

	if (sscanf(buf, "%d %d %d", &red, &green, &blue) != 3) {
		dev_err(dev, "AW210xx: unable to parse whitebalance input\n");
		ret = -EINVAL;
		return ret;
	}

	if (red < 0 || red > 255 || green < 0 || green > 255 || blue < 0 || blue > 255) {
		dev_err(dev, "AW210xx: Invalid input to store whitebalance\n");
		ret = -EINVAL;
		return ret;
	}

	wb_array[0] = red;
	wb_array[1] = green;
	wb_array[2] = blue;

	mutex_lock(&priv->lock);

	ret = regmap_bulk_write(priv->regmap, priv->wbr_reg, wb_array,
				e_rgb_map_idx_count);
	if (ret)
		dev_err(&priv->client->dev, "Cannot write whitebalance reg\n");

	mutex_unlock(&priv->lock);

	return len;
}

static ssize_t whitebalance_show(struct device *dev,
				   struct device_attribute *attr,
				   char *buf)
{
	struct aw210xx *priv = i2c_get_clientdata(to_i2c_client(dev));
	ssize_t ret;
	u8 wb_array[e_rgb_map_idx_count] = {0};

	mutex_lock(&priv->lock);

	ret = regmap_bulk_read(priv->regmap, priv->wbr_reg, wb_array,
				e_rgb_map_idx_count);
	if (ret)
		dev_err(dev, "Cannot bulk read REG_WBR\n");

	mutex_unlock(&priv->lock);

	ret = scnprintf(buf + ret, PAGE_SIZE, "%d %d %d\n", wb_array[0], wb_array[1],
			wb_array[2]);

	return ret;
}

static DEVICE_ATTR_RW(whitebalance);

static ssize_t ledcalibenable_store(struct device *dev,
					struct device_attribute *attr,
					const char *buf,
					size_t len)
{
	int ret, temp;
	struct aw210xx *priv = i2c_get_clientdata(to_i2c_client(dev));

	ret = kstrtoint(buf, 10, &temp);
	if (ret) {
		dev_err(dev, "Invalid input for %s, ret=%d\n", __func__, ret);
		return ret;
	}

	priv->ledcalibenable = temp;

	return len;
}

static ssize_t ledcalibenable_show(struct device *dev,
				   struct device_attribute *attr,
				   char *buf)
{
	int ret;
	struct aw210xx *priv = i2c_get_clientdata(to_i2c_client(dev));

	ret = scnprintf(buf, PAGE_SIZE, "%d\n", priv->ledcalibenable);

	return ret;
}

static DEVICE_ATTR_RW(ledcalibenable);

static ssize_t ledpwmscaling_store(struct device *dev,
				   struct device_attribute *attr,
				   const char *buf,
				   size_t len)
{
	int ret, temp;
	struct aw210xx *priv = i2c_get_clientdata(to_i2c_client(dev));

	ret = kstrtoint(buf, 16, &temp);
	if (ret) {
		dev_err(dev, "Invalid input for %s, ret=%d\n", __func__, ret);
		return ret;
	}

	aw210xx_convert_to_rgb(priv->ledpwmscalingrgb, temp);

	dev_dbg(&priv->client->dev, "ledpwmscaling = %x\n", temp);

	return len;
}

static ssize_t ledpwmscaling_show(struct device *dev,
				  struct device_attribute *attr,
				  char *buf)
{
	int ret = 0, i;
	struct aw210xx *priv = i2c_get_clientdata(to_i2c_client(dev));

	for (i = 0; i < e_rgb_map_idx_count; i++)
		ret += scnprintf(buf + ret, PAGE_SIZE, "%x", priv->ledpwmscalingrgb[i]);

	return ret;
}

static DEVICE_ATTR_RW(ledpwmscaling);

static ssize_t ledpwmmaxlimit_store(struct device *dev,
					struct device_attribute *attr,
					const char *buf,
					size_t len)
{
	int ret, temp;
	struct aw210xx *priv = i2c_get_clientdata(to_i2c_client(dev));

	ret = kstrtoint(buf, 16, &temp);
	if (ret) {
		dev_err(dev, "Invalid input for %s, ret=%d\n", __func__, ret);
		return ret;
	}

	aw210xx_convert_to_rgb(priv->ledpwmmaxlimiterrgb, temp);

	return len;
}

static ssize_t ledpwmmaxlimit_show(struct device *dev,
				   struct device_attribute *attr,
				   char *buf)
{
	int ret = 0, i;
	struct aw210xx *priv = i2c_get_clientdata(to_i2c_client(dev));

	for (i = 0; i < e_rgb_map_idx_count; i++)
		ret += scnprintf(buf + ret, PAGE_SIZE, "%x",
				priv->ledpwmmaxlimiterrgb[i]);

	return ret;
}

static DEVICE_ATTR_RW(ledpwmmaxlimit);

static void aw210xx_parse_ledcalibparams_from_dt(struct device *dev)
{
	const char *ledcalibparams_prop;
	int ledcalibparams_enable;
	int ledcalibparams_pwmscaling;
	int ledcalibparams_pwmmaxlimit;
	int ret;
	struct device_node *node = dev->of_node;

	ret = of_property_read_string(node, "ledcalibparams",
					&ledcalibparams_prop);
	if (ret) {
		dev_info(dev,
			"Error reading ledcalibparams property from dt, ret=%d\n",
			ret);
		ledcalibparams[INDEX_LEDCALIBENABLE] = 0;
		ledcalibparams[INDEX_PWMSCALING] = LED_PWM_SCALING_DEFAULT;
		ledcalibparams[INDEX_PWMMAXLIMIT] = LED_PWM_MAX_LIMIT_DEFAULT;
		return;
	}

	ret = sscanf(ledcalibparams_prop, "%d %x %x", &ledcalibparams_enable,
		&ledcalibparams_pwmscaling, &ledcalibparams_pwmmaxlimit);
	if (ret == NUM_LED_CALIB_PARAMS) {
		ledcalibparams[INDEX_LEDCALIBENABLE] = ledcalibparams_enable;
		ledcalibparams[INDEX_PWMSCALING] = ledcalibparams_pwmscaling;
		ledcalibparams[INDEX_PWMMAXLIMIT] = ledcalibparams_pwmmaxlimit;
	} else {
		dev_err(dev, "Error scanning ledcalibparams, ret=%d\n", ret);
	}
}

static int parse_frame_from_dt(struct device *dev,
				struct device_node *node,
				struct aw210xx_led *led,
				uint8_t max_led_channels)
{
	struct led_classdev_frame *frame_cdev;
	int i, ret;
	uint8_t channel_map[AW210xx_MAX_LED_CHANNELS];

	frame_cdev = &led->frame_cdev;

	ret = of_property_count_elems_of_size(node, "frame-channel-map", sizeof(uint8_t));
	if (ret > 0)
		frame_cdev->nr_channels = ret;
	else
		return ret;

	ret = of_property_read_u8_array(node, "frame-channel-map", channel_map,
					frame_cdev->nr_channels);
	if (ret)
		return ret;

	frame_cdev->channel_map = devm_kzalloc(dev, frame_cdev->nr_channels * sizeof(uint8_t),
						GFP_KERNEL);
	if (!frame_cdev->channel_map)
		return -ENOMEM;

	for (i = 0; i < frame_cdev->nr_channels; i++) {
		if (channel_map[i] < 0 || channel_map[i] >= max_led_channels) {
			dev_warn(dev, "Invalid channel_map element %d at index %d\n",
				(int) channel_map[i], i);
			frame_cdev->channel_map[i] = i;
		} else {
			frame_cdev->channel_map[i] = channel_map[i];
		}
	}

	return 0;
}

static int aw210xx_probe_dt(struct aw210xx *priv)
{
	struct fwnode_handle *child = NULL;
	struct led_classdev *led_cdev;
	struct aw210xx_led *led;
	const char *name;
	int led_number;
	size_t i = 0;
	int rgb_map_count = 0, j = 0;
	int ret = 0;
	struct device_node *node;

	priv->enable_gpio = devm_gpiod_get_optional(&priv->client->dev, "enable",
							GPIOD_OUT_LOW);
	if (IS_ERR(priv->enable_gpio)) {
		ret = PTR_ERR(priv->enable_gpio);
		dev_err(&priv->client->dev, "Failed to get enable gpio: %d\n",
			ret);
		return ret;
	}

	priv->disp_fault_gpio = devm_gpiod_get_optional(&priv->client->dev, "disp-fault", GPIOD_IN);
	if (IS_ERR(priv->disp_fault_gpio)) {
		ret = PTR_ERR(priv->disp_fault_gpio);
		dev_warn(&priv->client->dev, "Failed to get disp fault gpio: %d\n", ret);
	}

	priv->regulator = devm_regulator_get(&priv->client->dev, "vled");
	if (IS_ERR(priv->regulator))
		priv->regulator = NULL;

	if (priv->model_id == AW21018) {
		priv->max_leds = AW21018_MAX_LED_STRINGS;
		priv->num_of_led_channels = AW21018_LED_CHANNELS;
	} else if (priv->model_id == AW21024) {
		priv->max_leds = AW21024_MAX_LED_STRINGS;
		priv->num_of_led_channels = AW21024_LED_CHANNELS;
	} else {
		priv->max_leds = AW21036_MAX_LED_STRINGS;
		priv->num_of_led_channels = AW21036_LED_CHANNELS;
	}

	ret = device_property_read_u32(&priv->client->dev,
					"max-brightness",
					&priv->led_max_brightness);
	if (ret) {
		dev_info(&priv->client->dev,
			"Failed to read max brightness, using defautl 255\n");
		priv->led_max_brightness = 255;
	}

	dev_info(&priv->client->dev,
		"%s: max brightness is %d\n", __func__, priv->led_max_brightness);

	device_for_each_child_node(&priv->client->dev, child) {
		led = &priv->leds[i];

		ret = fwnode_property_read_string(child, "label", &name);
		if (ret)
			snprintf(led->label, sizeof(led->label),
				"%s::", priv->client->name);
		else
			snprintf(led->label, sizeof(led->label),
				 "%s:%s", priv->client->name, name);

		node = to_of_node(child);

		if (of_find_property(node, "frame-channel-map", NULL)) {
			led->led_type = e_led_frame;
			ret = parse_frame_from_dt(&priv->client->dev, node, led,
						priv->num_of_led_channels);
			if (ret)
				dev_err(&priv->client->dev,
					"Failed to read frame channel map %d\n", ret);
			i++;
			continue;
		}

		led->led_type = e_led_rgb;

		ret = fwnode_property_read_u32(child, "aw,led-module", &led_number);
		led->led_number = led_number;
		if (ret) {
			dev_err(&priv->client->dev,
				"led sourcing property missing\n");
			fwnode_handle_put(child);
			goto child_out;
		}

		if (led_number > priv->max_leds) {
			dev_err(&priv->client->dev,
				"led-sources property is invalid\n");
			ret = -EINVAL;
			fwnode_handle_put(child);
			goto child_out;
		}

		rgb_map_count = fwnode_property_read_u8_array(child, "rgb-map", NULL, 0);
		if (rgb_map_count < 0) {
			/* Assign rgb_map to default value if not in device tree */
			dev_info(&priv->client->dev,
				"Assign rgb_map to default value <0, 1, 2>\n");
			for (j = 0; j < e_rgb_map_idx_count; j++)
				led->rgb_map[j] = j;
		} else if (rgb_map_count == e_rgb_map_idx_count) {
			ret = fwnode_property_read_u8_array(child, "rgb-map",
							led->rgb_map, rgb_map_count);
			for (j = 0; !ret && j < e_rgb_map_idx_count; j++) {
				if (led->rgb_map[j] < 0 || led->rgb_map[j] >= e_rgb_map_idx_count) {
					dev_err(&priv->client->dev,
						"Invalid rgb_map element %d at index %d",
						led->rgb_map[j], j);
					ret = -EINVAL;
				}
			}
		} else {
			dev_err(&priv->client->dev,
				"Invalid reg_map elment count %d\n", rgb_map_count);
			ret = -EINVAL;
		}

		if (ret) {
			fwnode_handle_put(child);
			goto child_out;
		}

		led_cdev = &led->rgb_cdev.led_cdev;
		fwnode_property_read_string(child, "linux,default-trigger",
					   &led_cdev->default_trigger);

		i++;
	}
	priv->num_of_leds = i;

	return 0;

child_out:
	return ret;
}

static int aw210xx_probe(struct i2c_client *client,
			const struct i2c_device_id *id)
{
	struct aw210xx *led;
	int count;
	int ret;
	struct regmap_config *regmap_cfg_ptr = NULL;

	count = device_get_child_node_count(&client->dev);
	if (!count) {
		dev_err(&client->dev, "LEDs are not defined in device tree!");
		return -ENODEV;
	}

	led = devm_kzalloc(&client->dev,
			   sizeof(*led) + sizeof(*led->leds) * count,
			   GFP_KERNEL);
	if (!led) {
		devm_kfree(&client->dev, led);
		return -ENOMEM;
	}

	mutex_init(&led->lock);
	led->client = client;
	led->dev = &client->dev;
	led->model_id = id->driver_data;
	i2c_set_clientdata(client, led);

	if (led->model_id == AW21018)
		regmap_cfg_ptr = &aw21018_regmap_config;
	else
		regmap_cfg_ptr = &aw21036_regmap_config;

	if (device_property_read_bool(&client->dev,
				      "regmap-read-cache-disable")) {
		regmap_cfg_ptr->cache_type = REGCACHE_NONE;

		aw210xx_rgb_ops.get_red_brightness = aw210xx_get_red;
		aw210xx_rgb_ops.get_green_brightness = aw210xx_get_green;
		aw210xx_rgb_ops.get_blue_brightness = aw210xx_get_blue;
	}

	led->regmap = devm_regmap_init_i2c(client, regmap_cfg_ptr);

	if (IS_ERR(led->regmap)) {
		ret = PTR_ERR(led->regmap);
		dev_err(&client->dev, "Failed to allocate register map: %d\n", ret);
		devm_kfree(&client->dev, led);
		return ret;
	}

	ret = aw210xx_probe_dt(led);
	if (ret) {
		devm_kfree(&client->dev, led);
		return ret;
	}

	aw210xx_parse_ledcalibparams_from_dt(&client->dev);

	ret = device_create_file(&client->dev, &dev_attr_ledcalibenable);
	if (ret) {
		dev_err(&client->dev,
			"Could not create ledcalibenable sysfs entry\n");
		goto err_ledcalibenable;
	}
	ret = device_create_file(&client->dev, &dev_attr_ledpwmmaxlimit);
	if (ret) {
		dev_err(&client->dev,
			"Could not create ledpwmmaxlimit sysfs entry\n");
		goto err_ledpwmmaxlimit;
	}
	ret = device_create_file(&client->dev, &dev_attr_ledpwmscaling);
	if (ret) {
		dev_err(&client->dev,
			"Could not create ledpwmscaling sysfs entry\n");
		goto err_ledpwmscaling;
	}
	ret = device_create_file(&client->dev, &dev_attr_global_current);
	if (ret) {
		dev_err(&client->dev,
			"Could not create global_current sysfs entry\n");
		goto err_global_current;
	}
	if ((led->model_id == AW21024) || (led->model_id == AW21036)) {
		ret = device_create_file(&client->dev, &dev_attr_whitebalance);
		if (ret) {
			dev_err(&client->dev,
				"Could not create whitebalance sysfs entry\n");
			goto err_whitebalance;
		}
	}

	aw210xx_initialize_led_calibrations(led);

	ret = aw210xx_init(led);
	if (ret)
		goto err_chip_init;

	return 0;

err_chip_init:
	if ((led->model_id == AW21024) || (led->model_id == AW21036))
		device_remove_file(&client->dev, &dev_attr_whitebalance);

err_whitebalance:
	device_remove_file(&client->dev, &dev_attr_global_current);

err_global_current:
	device_remove_file(&client->dev, &dev_attr_ledpwmscaling);

err_ledpwmscaling:
	device_remove_file(&client->dev, &dev_attr_ledpwmmaxlimit);

err_ledpwmmaxlimit:
	device_remove_file(&client->dev, &dev_attr_ledcalibenable);

err_ledcalibenable:
	devm_kfree(&client->dev, led);
	return ret;
}

static void aw210xx_led_rgb_deregister(struct aw210xx *priv)
{
	int i;
	struct aw210xx_led *led;

	for (i = 0; i < priv->num_of_leds; i++) {
		led = &priv->leds[i];

		dev_dbg(&priv->client->dev, "deregister\n");
		led_classdev_rgb_unregister(&led->rgb_cdev);
	}
}

static int aw210xx_disable(struct aw210xx *priv)
{
	int ret;

	ret = regmap_update_bits(priv->regmap, priv->gcr_reg,
				AW210xx_CHIP_ENABLE, 0);
	if (ret) {
		dev_err(&priv->client->dev, "Failed to enter standby\n");
		return ret;
	}

	if (priv->enable_gpio)
		gpiod_direction_output(priv->enable_gpio, 0);

	if (priv->regulator) {
		ret = regulator_disable(priv->regulator);
		if (ret)
			dev_err(&priv->client->dev,
				"Failed to disable regulator\n");
	}

	return ret;
}

static int aw210xx_remove(struct i2c_client *client)
{
	struct aw210xx *led = i2c_get_clientdata(client);
	int ret;

	device_remove_file(&client->dev, &dev_attr_ledcalibenable);
	device_remove_file(&client->dev, &dev_attr_ledpwmmaxlimit);
	device_remove_file(&client->dev, &dev_attr_ledpwmscaling);
	device_remove_file(&client->dev, &dev_attr_global_current);

	if ((led->model_id == AW21024) || (led->model_id == AW21036))
		device_remove_file(&client->dev, &dev_attr_whitebalance);

	aw210xx_led_rgb_deregister(led);

	ret = aw210xx_disable(led);

	mutex_destroy(&led->lock);

	devm_kfree(&client->dev, led);

	return ret;
}

static void aw210xx_shutdown(struct i2c_client *client)
{
	struct aw210xx *priv = i2c_get_clientdata(client);

	aw210xx_disable(priv);
}

static const struct i2c_device_id aw210xx_id[] = {
	{ "aw21018", AW21018 },
	{ "aw21024", AW21024 },
	{ "aw21036", AW21036 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, aw210xx_id);

static const struct of_device_id of_aw210xx_leds_match[] = {
	{ .compatible = "aw,aw21018", },
	{ .compatible = "aw,aw21024", },
	{ .compatible = "aw,aw21036", },
	{},
};
MODULE_DEVICE_TABLE(of, of_aw210xx_leds_match);

static struct i2c_driver aw210xx_driver = {
	.driver = {
		.name	= "aw210xx",
		.of_match_table = of_aw210xx_leds_match,
	},
	.probe		= aw210xx_probe,
	.remove		= aw210xx_remove,
	.shutdown	= aw210xx_shutdown,
	.id_table	= aw210xx_id,
};
module_i2c_driver(aw210xx_driver);

MODULE_AUTHOR("Amazon.com");
MODULE_DESCRIPTION("AWINIC AW210xx LED Driver");
MODULE_LICENSE("GPL v2");
