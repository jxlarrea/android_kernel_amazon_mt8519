/*
 * leds-aw9120.c   aw9120 led module
 *
 * oopyright (c) 2018 Amazon.com, Inc. or its affiliates. All Rights Reserved
 *
 * The code contained herein is licensed under the GNU General Public
 * License Version 2. You may obtain a copy of the GNU General Public License
 * Version 2 or later at the following locations:
 *
 * http://www.opensource.org/licenses/gpl-license.html
 * http://www.gnu.org/copyleft/gpl.html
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
#include <dt-bindings/leds/leds-aw9120.h>

#define aw9120_I2C_NAME "aw9120_led"
#define aw9120_VERSION "v1.0.0"

#define AW_I2C_RETRIES 5
#define AW_I2C_RETRY_DELAY 5

#define REG_IDRSTR	0x00
#define REG_GCR		0x01
#define REG_LER1	0x50
#define REG_LER2	0x51
#define REG_LCR		0x52
#define REG_PMD		0x53
#define REG_RMD		0x54
#define REG_CTRSR1	0x55
#define REG_CTRSR2	0x56
#define REG_IMAX1	0x57
#define REG_IMAX2	0x58
#define REG_IMAX3	0x59
#define REG_IMAX4	0x5A
#define REG_IMAX5	0x5B
#define REG_SADDR	0x5F
#define REG_PCR		0x60
#define REG_CMDR	0x61
#define REG_WADDR	0x7E
#define REG_WDATA	0x7F

/* aw9120 register read/write access */
#define REG_NONE_ACCESS		0
#define REG_RD_ACCESS		(1 << 0)
#define REG_WR_ACCESS		(1 << 1)
#define AW9120_REG_MAX		0xFF

const unsigned char aw9120_reg_access[AW9120_REG_MAX] = {
	[REG_IDRSTR] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_GCR] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_LER1] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_LER2] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_LCR] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_PMD] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_RMD] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_CTRSR1] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_CTRSR2] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_IMAX1] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_IMAX2] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_IMAX3] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_IMAX4] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_IMAX5] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_SADDR] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_PCR] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_CMDR] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_WADDR] = REG_RD_ACCESS | REG_WR_ACCESS,
	[REG_WDATA] = REG_RD_ACCESS | REG_WR_ACCESS,
};

/* aw9120 register value */
#define AW9120_IDRST_ID	0x23B2
#define AW9120_IDRST_SWRST	0xAA55
#define AW9120_GCR_LEDE	0x0100
#define AW9120_LER1_LEDE	0xFF0F
#define AW9120_LER2_LEDE	0xFF00
#define AW9120_LCR_SRAMRST	0x0001
#define AW9120_PMD_LOAD	0x0000
#define AW9120_PMD_RELOAD	0x0100
#define AW9120_RMD_HOLD	0x0000
#define AW9120_RMD_RUN	0x0200
#define AW9120_CTRSR1_SRAM	0x0000
#define AW9120_CTRSR1_EXT	0xFFFF
#define AW9120_CTRSR2_SRAM	0x0000
#define AW9120_CTRSR2_EXT	0xFFFF

/* aw9120 SRAM program instruction */
#define AW9120_PRG_INS_SETPWM	0x5
#define AW9120_PRG_INS_PWM_MASK	0x7
#define AW9120_PRG_INS_PWM_OFFSET	5
#define AW9120_PRG_CH_ALL	0x1F
#define AW9120_PRG_CH_MASK	0x1F
#define AW9120_PRG_CH_OFFSET	0
#define AW9120_PRG_VAL_MASK	0xFF
#define AW9120_PRG_VAL_OFFSET	8

#define AW9120_PRG_INS_WAIT	0x7
#define AW9120_PRG_INS_WAIT_MASK	0x1F
#define AW9120_PRG_INS_WAIT_OFFSET	3
#define AW9120_PRG_WAIT_PRE_LONG	1
#define AW9120_PRG_WAIT_LONG_RSHIFT	4
#define AW9120_PRG_WAIT_PRE_SHORT	0
#define AW9120_PRG_WAIT_SHORT_LSHIFT	1
#define AW9120_PRG_WAIT_LIMIT_MS	600
#define AW9120_PRG_WAIT_PRE_MASK	0x1
#define AW9120_PRG_WAIT_PRE_OFFSET	2
#define AW9120_PRG_WAIT_TIME_MASK	0xFF
#define AW9120_PRG_WAIT_TIME_OFFSET	8

#define AW9120_PRG_INS_JMP	0x0
#define AW9120_PRG_INS_JMP_MASK	0xFF
#define AW9120_PRG_INS_JMP_OFFSET	0
#define AW9120_PRG_JMP_ADDR_MASK	0xFF
#define AW9120_PRG_JMP_ADDR_OFFSET	8

#define AW9120_MAX_CUR  0x6666	/* 21.0 mA */
#define AW9120_CMD_PWM	0x00A0

#define AW9120_LED_NUM	13
#define AW9120_PIN_R	1
#define AW9120_PIN_G	2
#define AW9120_PIN_B	0
#define AW9120_RESET_DELAY_MS	1

#define AW9120_COLOR_DEFAULT	AW9120_COLOR_ALL_OFF
#define AW9120_STATE_DEFAULT	AW9120_ECHOUX_OFF

#define NUM_LED_CALIB_COLORS 3
#define NUM_LED_CALIB_PARAMS 3

#define LED_PWM_MAX_SCALING 0x7F
#define BYTEMASK 0xFF
#define LED_PWM_SCALING_DEFAULT 0x7F7F7F
#define LED_PWM_MAX_LIMIT_DEFAULT 0xFFFFFF
#define INDEX_LEDCALIBENABLE 0
#define INDEX_PWMSCALING 1
#define INDEX_PWMMAXLIMIT 2

static unsigned int ledcalibparams[NUM_LED_CALIB_PARAMS];
static int ledcalibparamcnt = NUM_LED_CALIB_PARAMS;

MODULE_PARM_DESC(ledcalibparams, "ledcalibparams=1,0xRRGGBB,0xRRGGBB");
module_param_array(ledcalibparams, uint, &ledcalibparamcnt, S_IRUGO);

static int convertColorToPin[NUM_LED_CALIB_COLORS] = {AW9120_PIN_R, AW9120_PIN_G, AW9120_PIN_B};

struct rgb_led_anim {
	uint16_t duration;	/* ms */
	uint16_t anim;
};

static struct rgb_led_anim bootanim[] = {
	{88, 0x00FFFF},
	{968, 0x0000FF},
};

struct aw9120 {
	struct i2c_client *i2c;
	struct device *dev;
	struct led_classdev cdev;
	int reset_gpio;
	u16 chipid;
	uint8_t ledpwmmaxlimitercolor[NUM_LED_CALIB_COLORS];
	uint8_t ledpwmscalingcolor[NUM_LED_CALIB_COLORS];
	unsigned int ledcalibenable;
	uint32_t default_state;
	unsigned char default_color[AW9120_LED_NUM];
};

static int aw9120_i2c_write(struct aw9120 *aw9120,
		unsigned char reg_addr, u16 reg_data)
{
	int ret = -1;
	unsigned char cnt = 0;

	while (cnt < AW_I2C_RETRIES) {
		ret = i2c_smbus_write_word_data(aw9120->i2c,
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

static int aw9120_i2c_read(struct aw9120 *aw9120,
		unsigned char reg_addr, u16 *reg_data)
{
	int ret = -1;
	unsigned char cnt = 0;

	while (cnt < AW_I2C_RETRIES) {
		ret = i2c_smbus_read_word_data(aw9120->i2c, reg_addr);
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


/* need to run aw9120_initialize after every hw/sw reset. */
static void aw9120_initialize(struct aw9120 *aw9120)
{
	/* Set Max Current */
	aw9120_i2c_write(aw9120, REG_IMAX1, AW9120_MAX_CUR);
	aw9120_i2c_write(aw9120, REG_IMAX2, AW9120_MAX_CUR);
	aw9120_i2c_write(aw9120, REG_IMAX3, AW9120_MAX_CUR);
	aw9120_i2c_write(aw9120, REG_IMAX4, AW9120_MAX_CUR);

	/* Enable LED control */
	aw9120_i2c_write(aw9120, REG_LER1, AW9120_LER1_LEDE);
	aw9120_i2c_write(aw9120, REG_LER2, AW9120_LER2_LEDE);
}

static int aw9120_parse_dt(struct device *dev, struct aw9120 *aw9120,
		struct device_node *np)
{
	aw9120->reset_gpio = of_get_named_gpio(np, "reset-gpio", 0);
	if (aw9120->reset_gpio < 0) {
		dev_err(dev, "%s: no reset gpio provided\n", __func__);
		return -1;
	}

	dev_info(dev, "%s: reset gpio provided ok\n", __func__);

	return 0;
}

static int aw9120_hw_reset(struct aw9120 *aw9120)
{
	if (aw9120 && gpio_is_valid(aw9120->reset_gpio)) {
		gpio_set_value_cansleep(aw9120->reset_gpio, 0);
		msleep(AW9120_RESET_DELAY_MS);
		gpio_set_value_cansleep(aw9120->reset_gpio, 1);
		msleep(AW9120_RESET_DELAY_MS);
		aw9120_initialize(aw9120);
	} else {
		pr_err("%s:  failed\n", __func__);
	}
	return 0;
}

static int aw9120_set_state(struct aw9120 *aw9120, bool state)
{
	if (aw9120 && gpio_is_valid(aw9120->reset_gpio)) {
		gpio_set_value_cansleep(aw9120->reset_gpio, state);
		msleep(AW9120_RESET_DELAY_MS);
	} else {
		pr_err("%s:  failed\n", __func__);
	}
	return 0;
}

static int aw9120_read_chipid(struct aw9120 *aw9120)
{
	int ret = -1;
	unsigned char cnt = 0;
	u16 reg_val = 0;

	while (cnt < AW_I2C_RETRIES) {
		ret = aw9120_i2c_read(aw9120, REG_IDRSTR, &reg_val);
		if (ret < 0) {
			dev_err(aw9120->dev,
			"%s: failed to read register aw9120_REG_ID: %d\n",
			__func__, ret);
			return -EIO;
		}
		switch (reg_val) {
		case AW9120_IDRST_ID:
			dev_info(aw9120->dev, "aw9120 detected\n");
			aw9120->chipid = AW9120_IDRST_ID;
			return 0;
		default:
			dev_info(aw9120->dev, "unsupported device revision (0x%x)\n",
				reg_val);
			break;
		}
		cnt++;

		msleep(AW_I2C_RETRY_DELAY);
	}

	return -EINVAL;
}

static void aw9120_set_brightness(struct led_classdev *cdev,
	enum led_brightness brightness)
{
	struct aw9120 *aw9120 = container_of(cdev, struct aw9120, cdev);

	aw9120->cdev.brightness = brightness;
}

static void aw9120_convert_to_color(uint8_t *colorarray, unsigned int bitmap)
{
	int i, j;

	for (i = NUM_LED_CALIB_COLORS - 1, j = 0; i >= 0; i--, j++)
		colorarray[j] = (bitmap & (BYTEMASK << 8 * i)) >> 8 * i;
}

/* sys group attribute: reg */
static ssize_t aw9120_reg_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t count)
{
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9120 *aw9120 = container_of(led_cdev, struct aw9120, cdev);

	unsigned int databuf[2] = { 0, 0 };

	if (sscanf(buf, "%x %x", &databuf[0], &databuf[1]) == 2)
		aw9120_i2c_write(aw9120, (unsigned char)databuf[0],
							(u16)databuf[1]);

	return count;
}

static ssize_t aw9120_reg_show(struct device *dev,
			struct device_attribute *attr,
			char *buf)
{
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9120 *aw9120 = container_of(led_cdev, struct aw9120, cdev);
	ssize_t len = 0;
	unsigned char i = 0;
	u16 reg_val = 0;

	for (i = 0; i < AW9120_REG_MAX; i++) {
		if (!(aw9120_reg_access[i] & REG_RD_ACCESS))
			continue;
		aw9120_i2c_read(aw9120, i, &reg_val);
		len += snprintf(buf + len, PAGE_SIZE - len,
				"reg:0x%02x=0x%04x\n", i, reg_val);
	}
	return len;
}

/* sys group attribute: echoux */
static void aw9120_echoux_off(struct aw9120 *aw9120)
{
	pr_info("%s\n", __func__);

	aw9120_hw_reset(aw9120);
}

static void aw9120_echoux_solid_state(struct aw9120 *aw9120,
		unsigned char *brightness)
{
	unsigned char i = 0;
	int scaledvalue, pin;

	pr_debug("%s Will set to solid color string %s\n",
		__func__, brightness);

	/* Set Control Source External MCU */
	aw9120_i2c_write(aw9120, REG_CTRSR1, AW9120_CTRSR1_EXT);
	aw9120_i2c_write(aw9120, REG_CTRSR2, AW9120_CTRSR2_EXT);

	/* Enable driver */
	aw9120_i2c_write(aw9120, REG_GCR, AW9120_GCR_LEDE);

	/* Tune the RGB LED color */
	if (aw9120->ledcalibenable) {
		for (i = 0; i < NUM_LED_CALIB_COLORS; i++) {
			pin = convertColorToPin[i];
			scaledvalue = ((int)brightness[pin]
					* aw9120->ledpwmscalingcolor[i])
					/ LED_PWM_MAX_SCALING;
			brightness[pin] = (scaledvalue <
					aw9120->ledpwmmaxlimitercolor[i]) ?
					scaledvalue :
					aw9120->ledpwmmaxlimitercolor[i];
		}
	}
	for (i = 0; i < AW9120_LED_NUM; i++) {
		pr_debug("%s %d, brighness %d, value %x\n", __func__,
			i, brightness[i], AW9120_CMD_PWM | (brightness[i] << 8) | i);
		aw9120_i2c_write(aw9120, REG_CMDR,
				AW9120_CMD_PWM | (brightness[i] << 8) | i);
	}

}

static void aw9120_sram_setpwm(struct aw9120 *aw9120, uint16_t chan, uint16_t val)
{
	aw9120_i2c_write(aw9120, REG_WDATA, ((AW9120_PRG_INS_SETPWM &
			AW9120_PRG_INS_PWM_MASK) << AW9120_PRG_INS_PWM_OFFSET) |
			((chan & AW9120_PRG_CH_MASK) << AW9120_PRG_CH_OFFSET) |
			((val & AW9120_PRG_VAL_MASK) << AW9120_PRG_VAL_OFFSET));
}

static void aw9120_sram_wait(struct aw9120 *aw9120, uint16_t pre, uint16_t unit)
{
	aw9120_i2c_write(aw9120, REG_WDATA, ((AW9120_PRG_INS_WAIT &
			AW9120_PRG_INS_WAIT_MASK) << AW9120_PRG_INS_WAIT_OFFSET) |
			((pre & AW9120_PRG_WAIT_PRE_MASK) << AW9120_PRG_WAIT_PRE_OFFSET) |
			((unit & AW9120_PRG_WAIT_TIME_MASK) << AW9120_PRG_WAIT_TIME_OFFSET));
}

static void aw9120_sram_jmp(struct aw9120 *aw9120, uint16_t addr)
{
	aw9120_i2c_write(aw9120, REG_WDATA, ((AW9120_PRG_INS_JMP &
			AW9120_PRG_INS_JMP_MASK) << AW9120_PRG_INS_JMP_OFFSET) |
			((addr & AW9120_PRG_JMP_ADDR_MASK) << AW9120_PRG_JMP_ADDR_OFFSET));
}

static void aw9120_echoux_pulsing(struct aw9120 *aw9120)
{
	uint8_t i, j, pin, scaledvalue, unit, pre;
	uint8_t rgbledbri[NUM_LED_CALIB_COLORS];

	dev_info(aw9120->dev, "Set LED to pulsing\n");

	/* SW reset chip */
	aw9120_i2c_write(aw9120, REG_IDRSTR, AW9120_IDRST_SWRST);

	/* Reinitilize chip */
	aw9120_initialize(aw9120);

	/* Enable SRAM Control */
	aw9120_i2c_write(aw9120, REG_CTRSR1, AW9120_CTRSR1_SRAM);
	aw9120_i2c_write(aw9120, REG_CTRSR2, AW9120_CTRSR2_SRAM);
	/* SRAM reset */
	aw9120_i2c_write(aw9120, REG_LCR, AW9120_LCR_SRAMRST);
	/* Enable LED driver */
	aw9120_i2c_write(aw9120, REG_GCR, AW9120_GCR_LEDE);

	/* Stop running program */
	aw9120_i2c_write(aw9120, REG_PMD, AW9120_PMD_LOAD);
	/* Load program via i2c */
	aw9120_i2c_write(aw9120, REG_RMD, AW9120_RMD_HOLD);
	/* Set LED program loading adress to 0 */
	aw9120_i2c_write(aw9120, REG_WADDR, 0x0);

	/* SRAM programming instructions */
	/* Set all leds off */
	aw9120_sram_setpwm(aw9120, AW9120_PRG_CH_ALL, 0);
	/* Animation loop begins */
	for (i = 0; i < ARRAY_SIZE(bootanim); i++) {
		aw9120_convert_to_color(rgbledbri, bootanim[i].anim);
		for (j = 0; j < NUM_LED_CALIB_COLORS; j++) {
			/* Tune RGB LED color */
			if (aw9120->ledcalibenable) {
				scaledvalue = ((int)rgbledbri[j]
						* aw9120->ledpwmscalingcolor[j])
						/ LED_PWM_MAX_SCALING;
				rgbledbri[j] = (scaledvalue <
						aw9120->ledpwmmaxlimitercolor[j]) ?
						scaledvalue :
						aw9120->ledpwmmaxlimitercolor[j];
			}
			pin = convertColorToPin[j];
			/* Set LED[pin] PWM as rgbledbri[j] */
			aw9120_sram_setpwm(aw9120, pin, rgbledbri[j]);
		}
		/* Wait for bootanim[i].duration */
		if (bootanim[i].duration < AW9120_PRG_WAIT_LIMIT_MS) {
			/* Use short waiting cycle */
			unit = bootanim[i].duration << AW9120_PRG_WAIT_SHORT_LSHIFT;
			pre = AW9120_PRG_WAIT_PRE_SHORT;
		} else {
			/* Use long waiting cycle */
			unit = bootanim[i].duration >> AW9120_PRG_WAIT_LONG_RSHIFT;
			pre = AW9120_PRG_WAIT_PRE_LONG;
		}
		aw9120_sram_wait(aw9120, pre, unit);
	}
	/* Animation loop ends. Jump to PC = 1 */
	aw9120_sram_jmp(aw9120, 1);

	/* Set program start address to 0 */
	aw9120_i2c_write(aw9120, REG_SADDR, 0x0);
	/* Excecution mode set to run */
	aw9120_i2c_write(aw9120, REG_RMD, AW9120_RMD_RUN);
	/* Start program from SADDR */
	aw9120_i2c_write(aw9120, REG_PMD, AW9120_PMD_RELOAD);
}

static void aw9120_set_default_state(struct aw9120 *aw9120)
{
	if (aw9120->default_state == AW9120_ECHOUX_OFF ||
		aw9120->default_state == AW9120_ECHOUX_SOLID)
		aw9120_echoux_solid_state(aw9120, aw9120->default_color);
	else if (aw9120->default_state == AW9120_ECHOUX_PULSING)
		aw9120_echoux_pulsing(aw9120);
	else
		dev_err(aw9120->dev, "default state %d not supported\n",
				aw9120->default_state);
}

static void aw9120_echoux_parse_data(const char *briStr,
		unsigned char *briVal)
{
	int i = 0;
	char val[3] = {""};
	int ret;
	unsigned int brightness;

	for (i = 0; i < AW9120_LED_NUM; i++) {
		val[0] = briStr[i * 2];
		val[1] = briStr[i * 2 + 1];
		brightness = 0;
		pr_debug("%s LED %d val %s\n", __func__, i, val);
		ret = kstrtouint(val, 16, &brightness);
		if (ret == 0) {
			briVal[i] = (unsigned char)brightness;
			pr_debug("%s LED %d val %s briVal %d\n",
			__func__, i, val, briVal[i]);
		} else {
			pr_err("%s parsing %d data wrong ret %d \n",
			__func__, i, ret);
		}
	}
}

static ssize_t aw9120_echoux_store(struct device *dev,
		struct device_attribute *attr,
		const char *buf, size_t len)
{
	/* The options */
	char state[8];
	char briStr[AW9120_LED_NUM * 2 + 1] = {""};
	char briVal[AW9120_LED_NUM] = {0};
	int num_options;
	int parsed_state;

	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9120 *aw9120 = container_of(led_cdev, struct aw9120, cdev);

	num_options = sscanf(buf, "%s %s", state, briStr);
	pr_debug("%s state %s, briStr %s", __func__, state, briStr);
	if (num_options < 1) {
		pr_err("%s No options??\n", __func__);
		return len;
	}

	parsed_state = AW9120_ECHOUX_SOLID;

	if (num_options >= 1) {
		switch (state[0]) {
		case 's':
		case 'S':
			aw9120_echoux_parse_data(briStr, briVal);
			break;
		case 'p':
		case 'P':
			parsed_state = AW9120_ECHOUX_PULSING;
			break;
		case 'o':
		case 'O':
			pr_info("%s Turning LED Off\n", __func__);
			aw9120_echoux_off(aw9120);
			return len;
		default:
			pr_err("%s <%s> is not a valid state\n",
				__func__, state);
			return len;
		}
	}

	if (parsed_state == AW9120_ECHOUX_SOLID)
		aw9120_echoux_solid_state(aw9120, briVal);
	else
		aw9120_echoux_pulsing(aw9120);

	return len;
}

static ssize_t aw9120_echoux_show(struct device *dev,
		struct device_attribute *attr,
		char *buf)
{
	ssize_t len = 0;

	len += snprintf(buf + len, PAGE_SIZE - len,
	"aw9120_echoux() Usage:\n"
	"echo solid [brightness0brightness2...brightness12] > echoux\n"
	"echo pulsing > echoux\n"
	"\t brightnessN brigntness value of LED N, hex,2 bytes\n"
	"\t LED0 B LED1 R LED2 G LED3- LED12 White Volume LED\n"
	"\t 'pulsing' is for all LED\n"
	"Examples:\n"
	"echo solid ffffff > echoux\n"
	"\t Will turn led on in solid white color at max-brightness, white leds off\n"
	"echo solid 0 > echoux\n"
	"\t Will turn led off\n"
	"echo solid ffff00ff00ff > echoux\n"
	"\t Will turn led on in solid yellow color, white led 1 and 3 on, others off\n"
	"echo pulsing > echoux\n"
	"\t all led pulsing\n"
	"echo off > echoux\n"
	"all led off\n\n");
	return len;
}

static ssize_t aw9120_ledcalibenable_store(struct device *dev,
		struct device_attribute *attr,
		const char *buf, size_t len)
{
	int ret;
	unsigned int temp;
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9120 *aw9120 = container_of(led_cdev, struct aw9120, cdev);

	ret = kstrtouint(buf, 10, &temp);
	if (ret)
		return ret;

	aw9120->ledcalibenable = temp;

	return len;
}

static ssize_t aw9120_ledcalibenable_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9120 *aw9120 = container_of(led_cdev, struct aw9120, cdev);
	int ret;

	ret = sprintf(buf, "%d\n", aw9120->ledcalibenable);

	return ret;
}

static ssize_t aw9120_ledpwmscaling_store(struct device *dev,
		struct device_attribute *attr,
		const char *buf, size_t len)
{
	int ret;
	unsigned int temp;
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9120 *aw9120 = container_of(led_cdev, struct aw9120, cdev);

	ret = kstrtouint(buf, 16, &temp);
	if (ret)
		return ret;

	aw9120_convert_to_color(aw9120->ledpwmscalingcolor, temp);
	dev_dbg(dev, "ledpwmscaling = 0x%x\n", temp);

	return len;
}

static ssize_t aw9120_ledpwmscaling_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9120 *aw9120 = container_of(led_cdev, struct aw9120, cdev);
	int ret = 0, i;

	ret += sprintf(buf, "0x");
	for (i = 0; i < NUM_LED_CALIB_COLORS; i++)
		ret += sprintf(buf + ret, "%x", aw9120->ledpwmscalingcolor[i]);

	return ret;
}

static ssize_t aw9120_ledpwmmaxlimit_store(struct device *dev,
		struct device_attribute *attr,
		const char *buf, size_t len)
{
	int ret;
	unsigned int temp;
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9120 *aw9120 = container_of(led_cdev, struct aw9120, cdev);

	ret = kstrtouint(buf, 16, &temp);
	if (ret)
		return ret;

	aw9120_convert_to_color(aw9120->ledpwmmaxlimitercolor, temp);
	dev_dbg(dev, "ledpwmmaxlimit = 0x%x\n", temp);

	return len;
}

static ssize_t aw9120_ledpwmmaxlimit_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct aw9120 *aw9120 = container_of(led_cdev, struct aw9120, cdev);
	int ret = 0, i;

	ret += sprintf(buf, "0x");
	for (i = 0; i < NUM_LED_CALIB_COLORS; i++)
		ret += sprintf(buf + ret, "%x",
				aw9120->ledpwmmaxlimitercolor[i]);

	return ret;
}



static DEVICE_ATTR(reg, S_IWUSR | S_IRUGO,
			aw9120_reg_show, aw9120_reg_store);
static DEVICE_ATTR(echoux, S_IWUSR | S_IRUGO,
			aw9120_echoux_show, aw9120_echoux_store);
static DEVICE_ATTR(ledcalibenable, S_IWUSR | S_IRUGO,
			aw9120_ledcalibenable_show, aw9120_ledcalibenable_store);
static DEVICE_ATTR(ledpwmmaxlimit, S_IWUSR | S_IRUGO,
			aw9120_ledpwmmaxlimit_show, aw9120_ledpwmmaxlimit_store);
static DEVICE_ATTR(ledpwmscaling, S_IWUSR | S_IRUGO,
			aw9120_ledpwmscaling_show, aw9120_ledpwmscaling_store);

static struct attribute *aw9120_attributes[] = {
	&dev_attr_reg.attr,
	&dev_attr_echoux.attr,
	&dev_attr_ledcalibenable.attr,
	&dev_attr_ledpwmmaxlimit.attr,
	&dev_attr_ledpwmscaling.attr,
	NULL
};

static struct attribute_group aw9120_attribute_group = {
	.attrs	= aw9120_attributes
};

/******************************************************
 *
 * led class dev
 *
 ******************************************************/
static int aw9120_parse_led_cdev(struct aw9120 *aw9120,
		struct device_node *np)
{
	struct device_node *temp;
	int ret = -1;
	const char *color_str;

	for_each_child_of_node(np, temp) {
		ret = of_property_read_string(temp, "aw9120,name",
				&aw9120->cdev.name);
		if (ret < 0) {
			dev_err(aw9120->dev,
				"Failure reading led name, ret = %d\n", ret);
			goto free_pdata;
		}

		ret = of_property_read_u32(temp, "aw9120,brightness",
				&aw9120->cdev.brightness);
		if (ret < 0) {
			dev_err(aw9120->dev,
				"Failure reading brightness, ret = %d\n", ret);
			goto free_pdata;
		}

		ret = of_property_read_u32(temp, "aw9120,default_state",
						&aw9120->default_state);
		if (ret < 0) {
			dev_info(aw9120->dev, "No specified default_state in dt\n");
			aw9120->default_state = AW9120_STATE_DEFAULT;
		}

		ret = of_property_read_string(temp, "aw9120,default_color", &color_str);
		if (ret < 0) {
			if (aw9120->default_state == AW9120_ECHOUX_SOLID) {
				dev_info(aw9120->dev,
					"No specified default_color in dt\n");
				aw9120_echoux_parse_data(AW9120_COLOR_DEFAULT,
							aw9120->default_color);
			} else if (aw9120->default_state == AW9120_ECHOUX_OFF) {
				aw9120_echoux_parse_data(AW9120_COLOR_ALL_OFF,
							aw9120->default_color);
			}
		} else {
			if (aw9120->default_state == AW9120_ECHOUX_SOLID) {
				aw9120_echoux_parse_data(color_str,
							aw9120->default_color);
			} else {
				dev_info(aw9120->dev,
					"Setting default_color doesn't work when default_state(%d) is not solid\n",
					aw9120->default_state);
				aw9120_echoux_parse_data(AW9120_COLOR_DEFAULT,
							aw9120->default_color);
			}
		}
	}

	aw9120->cdev.brightness_set = aw9120_set_brightness;
	ret = led_classdev_register(aw9120->dev, &aw9120->cdev);
	if (ret) {
		dev_err(aw9120->dev,
				"unable to register led ret=%d\n", ret);
		goto free_pdata;
	}

	ret = sysfs_create_group(&aw9120->cdev.dev->kobj,
			&aw9120_attribute_group);
	if (ret) {
		dev_err(aw9120->dev, "led sysfs ret: %d\n", ret);
		goto free_class;
	}

	return 0;

free_class:
	led_classdev_unregister(&aw9120->cdev);
free_pdata:
	return ret;
}

#ifdef CONFIG_PM_SLEEP
static int aw9120_suspend(struct device *dev)
{
	struct aw9120 *pdata = dev_get_drvdata(dev);

	aw9120_set_state(pdata, false);

	pr_debug("%s leave\n", __func__);

	return 0;
}

static int aw9120_resume(struct device *dev)
{
	struct aw9120 *pdata = dev_get_drvdata(dev);

	aw9120_set_state(pdata, true);

	pr_debug("%s leave\n", __func__);

	return 0;
}

static SIMPLE_DEV_PM_OPS(aw9120_pm_ops, aw9120_suspend,
			 aw9120_resume);
#endif
/******************************************************
 *
 * i2c driver
 *
 ******************************************************/
static int aw9120_i2c_probe(struct i2c_client *i2c,
			const struct i2c_device_id *id)
{
	struct aw9120 *aw9120;
	struct device_node *np = i2c->dev.of_node;
	int ret;

	pr_info("%s enter\n", __func__);

	if (!i2c_check_functionality(i2c->adapter, I2C_FUNC_I2C)) {
		dev_err(&i2c->dev, "check_functionality failed\n");
		return -EIO;
	}

	aw9120 = devm_kzalloc(&i2c->dev, sizeof(struct aw9120), GFP_KERNEL);
	if (aw9120 == NULL)
		return -ENOMEM;

	aw9120->dev = &i2c->dev;
	aw9120->i2c = i2c;

	i2c_set_clientdata(i2c, aw9120);

	/* aw9120 rst & int */
	if (np) {
		ret = aw9120_parse_dt(&i2c->dev, aw9120, np);
		if (ret) {
			dev_err(&i2c->dev,
			"%s: failed to parse device tree node\n", __func__);
			goto err;
		}
	} else
		aw9120->reset_gpio = -1;

	if (gpio_is_valid(aw9120->reset_gpio)) {
		ret = devm_gpio_request_one(&i2c->dev, aw9120->reset_gpio,
				GPIOF_OUT_INIT_LOW, "aw9120_rst");
		if (ret) {
			dev_err(&i2c->dev, "%s: rst request failed\n",
					__func__);
			goto err;
		}
	}

	/* hardware reset */
	aw9120_hw_reset(aw9120);

	/* aw9120 chip id */
	ret = aw9120_read_chipid(aw9120);
	if (ret < 0) {
		dev_err(&i2c->dev, "%s: aw9120_read_chipid failed ret=%d\n",
			__func__, ret);
		goto err_id;
	}

	dev_set_drvdata(&i2c->dev, aw9120);

	aw9120_parse_led_cdev(aw9120, np);
	if (ret < 0) {
		dev_err(&i2c->dev, "%s error creating led class dev\n",
		__func__);
		goto err_sysfs;
	}

	aw9120->ledcalibenable = ledcalibparams[INDEX_LEDCALIBENABLE];
	if (aw9120->ledcalibenable) {
		/*
		* Extract the individual calibration byte for each color from
		* the int value passed in by the bootloader
		*/
		aw9120_convert_to_color(aw9120->ledpwmscalingcolor,
					ledcalibparams[INDEX_PWMSCALING]);
		aw9120_convert_to_color(aw9120->ledpwmmaxlimitercolor,
					ledcalibparams[INDEX_PWMMAXLIMIT]);
	} else {
		aw9120_convert_to_color(aw9120->ledpwmscalingcolor,
					LED_PWM_SCALING_DEFAULT);
		aw9120_convert_to_color(aw9120->ledpwmmaxlimitercolor,
					LED_PWM_MAX_LIMIT_DEFAULT);
	}

	aw9120_initialize(aw9120);

	aw9120_set_default_state(aw9120);

	pr_info("%s probe completed successfully!\n", __func__);

	return 0;

err_sysfs:
err_id:
err:
	return ret;
}

static int aw9120_i2c_remove(struct i2c_client *i2c)
{
	struct aw9120 *aw9120 = i2c_get_clientdata(i2c);

	pr_info("%s enter\n", __func__);

	if (gpio_is_valid(aw9120->reset_gpio))
		devm_gpio_free(&i2c->dev, aw9120->reset_gpio);

	return 0;
}

static const struct i2c_device_id aw9120_i2c_id[] = {
	{ aw9120_I2C_NAME, 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, aw9120_i2c_id);

static const struct of_device_id aw9120_dt_match[] = {
	{ .compatible = "awinic,aw9120_led" },
	{ },
};

static struct i2c_driver aw9120_i2c_driver = {
	.driver			= {
		.name		= aw9120_I2C_NAME,
		.owner		= THIS_MODULE,
		.of_match_table = of_match_ptr(aw9120_dt_match),
#ifdef CONFIG_PM_SLEEP
		.pm		= &aw9120_pm_ops,
#endif
	},
	.probe			= aw9120_i2c_probe,
	.remove			= aw9120_i2c_remove,
	.id_table		= aw9120_i2c_id,
};


static int __init aw9120_i2c_init(void)
{
	int ret = 0;

	pr_info("aw9120 driver version %s\n", aw9120_VERSION);

	ret = i2c_add_driver(&aw9120_i2c_driver);
	if (ret) {
		pr_err("fail to add aw9120 device into i2c\n");
		return ret;
	}

	return 0;
}
module_init(aw9120_i2c_init);


static void __exit aw9120_i2c_exit(void)
{
	i2c_del_driver(&aw9120_i2c_driver);
}
module_exit(aw9120_i2c_exit);

MODULE_DESCRIPTION("aw9120 LED Driver");
MODULE_LICENSE("GPL v2");
