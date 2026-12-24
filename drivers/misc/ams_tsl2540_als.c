/*
 * Device driver for monitoring ambient light intensity (lux)
 * for device tsl2540.
 *
 * Copyright (c) 2017, ams AG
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
 */

/*! \file
* \brief Device driver for monitoring ambient light intensity in (lux)
* proximity detection (prox) functionality within the
* AMS-TAOS TSL2540 family of devices.
*/

#include <linux/input.h>
#include <linux/i2c.h>
#include <linux/slab.h>

#include <linux/i2c/ams_tsl2540.h>
#include "ams_i2c.h"

#undef LUX_DBG

#define AGAIN4_SWITCH 1024
#define AGAIN128_SWITCH 65534
#define ALS_SWITCH 3392
#define MIN_THRESHOLD_FACTOR 200
#define GAIN1_INDEX 1

/* 2 bits for ctrl reg, 2 bits for cfg2 reg */
enum tsl2540_als_gains {
	GAIN1_2 = 0x0, /* 00|00 */
	GAIN1   = 0x1, /* 00|01 */
	GAIN4   = 0x5, /* 01|01 */
	GAIN16  = 0x9, /* 10|01 */
	GAIN64  = 0xD, /* 11|01 */
	GAIN128 = 0xF, /* 11|11 */
};

enum tsl2540_als_gain_status {
	GAIN_INCREASED = 0,
	GAIN_AT_MAX
};

enum tsl2540_lux_status {
	LUX_CHG = 0,
	LUX_NO_CHG = 1,
	LUX_ERROR = 2
};

struct als_gain_t {
	u32  q1_factor;
	enum tsl2540_als_gains code;
	char *str;
};

static const struct als_gain_t als_gains[] = {
	{ 1,   GAIN1_2, "0.5" },
	{ 2,   GAIN1,   "1"   },
	{ 8,   GAIN4,   "4"   },
	{ 32,  GAIN16,  "16"  },
	{ 128, GAIN64,  "64"  },
	{ 256, GAIN128, "128" },
};

static u8 const restorable_als_regs[] = {
	TSL2540_REG_ATIME,
	TSL2540_REG_WTIME,
	TSL2540_REG_PERS,
	TSL2540_REG_CFG0,
	TSL2540_REG_CFG1,
	TSL2540_REG_CFG2,
	TSL2540_REG_AZ_CONFIG,
};

static u8 tsl2540_current_gain_code(struct tsl2540_chip *chip)
{
	u8 gain_code;

	gain_code = ((chip->shadow[TSL2540_REG_CFG1] & TSL2540_MASK_AGAIN) << 2);
	gain_code |= ((chip->shadow[TSL2540_REG_CFG2] & TSL2540_MASK_AGAINL)
			>> TSL2540_SHIFT_AGAINL);
	gain_code |= (((chip->shadow[TSL2540_REG_CFG2] & TSL2540_MASK_AGAINMAX)
			>> TSL2540_SHIFT_AGAINMAX) << 1);
	return gain_code;
}

static const struct als_gain_t *tsl2540_gain_code_to_gain_t(struct tsl2540_chip *chip,
						 u8 gain_code)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(als_gains); i++) {
		if (als_gains[i].code == gain_code)
			return &als_gains[i];
	}
	dev_warn(&chip->client->dev, "Cannot find gain_code: %x\n", gain_code);
	return &als_gains[GAIN1_INDEX]; /* invalid code, default return Gain = 1 */
}

static const struct als_gain_t *tsl2540_gain_str_to_gain_t(struct tsl2540_chip *chip,
						const char *gain_str,
						size_t size)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(als_gains); i++) {
		if (strncmp(als_gains[i].str,
			gain_str,
			size) == 0)
			return &als_gains[i];
	}
	dev_warn(&chip->client->dev, "Cannot find gain_str: %s", gain_str);
	return NULL; /* invalid str, default return Gain = 1 */
}

static int tsl2540_flush_als_regs(struct tsl2540_chip *chip)
{
	unsigned i;
	int rc;
	u8 reg;

	for (i = 0; i < ARRAY_SIZE(restorable_als_regs); i++) {
		reg = restorable_als_regs[i];
		rc = ams_i2c_write(chip->client, chip->shadow, reg,
				chip->shadow[reg]);
		if (rc) {
			dev_err(&chip->client->dev, "%s: err on reg 0x%02x\n",
				__func__, reg);
			break;
		}
	}

	return rc;
}

int tsl2540_read_als(struct tsl2540_chip *chip)
{
	int ret;

	ret = ams_i2c_blk_read(chip->client, TSL2540_REG_CH0DATA,
			&chip->shadow[TSL2540_REG_CH0DATA], 4 * sizeof(u8));

	if (ret >= 0) {
		chip->als_inf.als_ch0 = le16_to_cpu(
			*((const __le16 *) &chip->shadow[TSL2540_REG_CH0DATA]));
		chip->als_inf.als_ch1 = le16_to_cpu(
			*((const __le16 *) &chip->shadow[TSL2540_REG_CH1DATA]));
		ret = 0;
	}

	return ret;
}

static int tsl2540_max_als_value(struct tsl2540_chip *chip)
{
	return min_t(u32, TSL2540_MAX_ALS_VALUE, (u32) chip->shadow[TSL2540_REG_ATIME] << 10);
}

static void tsl2540_calc_lux_coef(struct tsl2540_chip *chip)
{
	struct tsl2540_lux_segment *pls = &chip->params.lux_segment[0];

	chip->als_inf.lux1_ch0_coef = chip->params.d_factor * pls[0].ch0_coef;
	chip->als_inf.lux1_ch1_coef = chip->params.d_factor * pls[0].ch1_coef;
	chip->als_inf.lux2_ch0_coef = chip->params.d_factor * pls[1].ch0_coef;
	chip->als_inf.lux2_ch1_coef = chip->params.d_factor * pls[1].ch1_coef;
}

static void tsl2540_calc_cpl(struct tsl2540_chip *chip)
{
	u64 cpl;
	u32 sat;
	u8 atime;
	u8 gain_code = tsl2540_current_gain_code(chip);

	atime = chip->shadow[TSL2540_REG_ATIME];

	cpl = atime;
	cpl *= INTEGRATION_CYCLE;
	cpl *= tsl2540_gain_code_to_gain_t(chip, gain_code)->q1_factor;
	cpl >>= 1; /*Gain factor is Q1 */
	cpl *= 10000; /*To achieve 1/10000 precision */

	if (chip->params.d_factor > 0)
		cpl = div64_u64(cpl, chip->params.d_factor);

	sat = min_t(u32, TSL2540_MAX_ALS_VALUE, (u32) atime << 10);
	sat = TENTH_FRACTION_OF_VAL(sat, 9);

	chip->als_inf.cpl = cpl;
	chip->als_inf.saturation = sat;
}

int tsl2540_configure_als_mode(struct tsl2540_chip *chip, u8 state)
{
	struct i2c_client *client = chip->client;
	u8 *sh = chip->shadow;

	 /* Turning on ALS */
	if (state) {
		tsl2540_calc_lux_coef(chip);

		chip->shadow[TSL2540_REG_ATIME] = chip->params.als_time;
		tsl2540_calc_cpl(chip);

		/* set PERS.apers to 2 consecutive ALS values out of range */
		chip->shadow[TSL2540_REG_PERS] &= (~TSL2540_MASK_APERS);
		chip->shadow[TSL2540_REG_PERS] |= chip->params.persist;

		tsl2540_flush_als_regs(chip);

#ifdef TSL2540_ENABLE_INTERRUPT
		ams_i2c_modify(client, sh, TSL2540_REG_INTENAB,
				TSL2540_AIEN, TSL2540_AIEN);
#endif /* TSL2540_ENABLE_INTERRUPT */
		ams_i2c_modify(client, sh, TSL2540_REG_ENABLE,
				TSL2540_WEN | TSL2540_AEN | TSL2540_PON,
				TSL2540_WEN | TSL2540_AEN | TSL2540_PON);
		chip->als_enabled = true;
	} else {
		/* Disable ALS, Wait and ALS Interrupt */
#ifdef TSL2540_ENABLE_INTERRUPT
		ams_i2c_modify(client, sh, TSL2540_REG_INTENAB,
				TSL2540_AIEN, 0);
#endif /* TSL2540_ENABLE_INTERRUPT */
		ams_i2c_modify(client, sh, TSL2540_REG_ENABLE,
				TSL2540_WEN | TSL2540_AEN, 0);
		chip->als_enabled = false;

		/* If nothing else is enabled set PON = 0; */
		if (!(sh[TSL2540_REG_ENABLE] & TSL2540_EN_ALL))
			ams_i2c_modify(client, sh, TSL2540_REG_ENABLE,
			TSL2540_PON, 0);
	}

	return 0;
}

static int tsl2540_set_als_gain_factor(struct tsl2540_chip *chip, int gain_factor)
{
	int rc;
	u8 saved_enable;

	dev_dbg(&chip->client->dev, "%s: set als gain factor %d\n", __func__, gain_factor);
	/*
	 * Turn off ALS, so that new ALS gain factor value will take
	 * effect at start of new integration cycle.
	 * New ALS gain factor value will then be used in next lux calculation.
	 */
	rc = ams_i2c_read(chip->client, TSL2540_REG_ENABLE, &saved_enable);
	if (rc < 0) {
		pr_err("failed to read ALS value\n");
		return rc;
	}

	rc = ams_i2c_write(chip->client, chip->shadow, TSL2540_REG_ENABLE, 0);
	if (rc < 0) {
		pr_err("failed to turn off ALS\n");
		return rc;
	}

	rc = ams_i2c_write(chip->client, chip->shadow, TSL2540_REG_CFG2,
			gain_factor);
	if (rc < 0) {
		pr_err("failed to update als gain factor\n");
		return rc;
	}
	chip->params.als_gain_factor = chip->shadow[TSL2540_REG_CFG2];
	dev_info(&chip->client->dev, "%s: new als gain factor %d\n",
			__func__, gain_factor);

	rc = ams_i2c_write(chip->client, chip->shadow, TSL2540_REG_ENABLE,
			saved_enable);
	if (rc < 0) {
		pr_err("failed to turn on ALS\n");
		return rc;
	}

	return rc;
}

static int tsl2540_set_als_gain(struct tsl2540_chip *chip, const struct als_gain_t *gain)
{
	int rc;
	u8 ctrl_reg;
	u8 saved_enable;
	u8 cfg2_reg;

	dev_dbg(&chip->client->dev, "%s: set als gain %d\n",
		__func__, gain->code);
	if (!gain) {
		dev_err(&chip->client->dev, "bad als gain\n");
		return -EINVAL;
	}

	cfg2_reg = ((gain->code & 0x1) << 2) | ((gain->code & 0x2) << 3);
	ctrl_reg = (gain->code >> 2) & 0x3;

	/*
	 * Turn off ALS, so that new ALS gain value will take
	 * effect at start of new integration cycle.
	 * New ALS gain value will then be used in next lux calculation.
	 */
	rc = ams_i2c_read(chip->client, TSL2540_REG_ENABLE, &saved_enable);
	if (rc < 0) {
		pr_err("failed to read ALS value\n");
		return rc;
	}

	rc = ams_i2c_write(chip->client, chip->shadow, TSL2540_REG_ENABLE, 0);
	if (rc < 0) {
		pr_err("failed to turn off ALS\n");
		return rc;
	}

	rc = ams_i2c_modify(chip->client, chip->shadow, TSL2540_REG_CFG1,
			TSL2540_MASK_AGAIN, ctrl_reg);
	if (rc < 0) {
		pr_err("failed to update als gain\n");
		return rc;
	}

	rc = ams_i2c_modify(chip->client, chip->shadow, TSL2540_REG_CFG2,
			TSL2540_MASK_AGAINMAX | TSL2540_MASK_AGAINL, cfg2_reg);
	if (rc < 0)
		pr_err("failed to update als gain factor\n");

	rc = ams_i2c_write(chip->client, chip->shadow, TSL2540_REG_ENABLE,
			saved_enable);
	if (rc < 0) {
		pr_err("failed to turn on ALS\n");
		return rc;
	}
	chip->params.als_gain = (gain->code >> 2);
	chip->params.als_gain_factor = gain->code & 0x3;

	dev_dbg(&chip->client->dev, "%s: new als gain=%d als_gain_factor=%d\n",
		__func__, chip->params.als_gain, chip->params.als_gain_factor);

	return rc;
}

static inline int tsl2540_at_min_gain(struct tsl2540_chip *chip)
{
	dev_dbg(&chip->client->dev, "%s: als_gain = %d, als_gain_factor = %d",
		__func__, chip->params.als_gain,
		chip->params.als_gain_factor);
	return (chip->params.als_gain == (GAIN1_2 >> 2) &&
		chip->params.als_gain_factor == (GAIN1_2 & 3));
}

static int tsl2540_inc_gain(struct tsl2540_chip *chip)
{
	int rc;
	u8 gain_code = tsl2540_current_gain_code(chip);
	const struct als_gain_t *gain_t;
	int i;

	gain_t = tsl2540_gain_code_to_gain_t(chip, gain_code);

	/* Check if already at max gain */
	if (gain_t->code == als_gains[ARRAY_SIZE(als_gains) - 1].code)
		return GAIN_AT_MAX;

	tsl2540_configure_als_mode(chip, 0);

	for (i = 0; i < ARRAY_SIZE(als_gains); i++) {
		if (als_gains[i].code == gain_code)
			break;
	}

	i += 1;
	if (i >= ARRAY_SIZE(als_gains))
		return -EINVAL;

	dev_dbg(&chip->client->dev, "%s: AUTOGAIN INC to %s\n",
		__func__,
		als_gains[i].str);

	rc = tsl2540_set_als_gain(chip, &als_gains[i]);
	if (rc == 0)
		tsl2540_calc_cpl(chip);

	tsl2540_configure_als_mode(chip, 1);
	return GAIN_INCREASED;
}

static void tsl2540_dec_gain(struct tsl2540_chip *chip)
{
	int rc;
	u8 gain_code = tsl2540_current_gain_code(chip);
	const struct als_gain_t *gain_t;
	int i;

	gain_t = tsl2540_gain_code_to_gain_t(chip, gain_code);

	/* Check if already at min gain */
	if (tsl2540_at_min_gain(chip))
		return;

	tsl2540_configure_als_mode(chip, 0);

	for (i = ARRAY_SIZE(als_gains) - 1; i >= 0; i--) {
		if (als_gains[i].code == gain_code)
			break;
	}

	i -= 1;
	if (i < 0) {
		dev_err(&chip->client->dev, "Array out of bounds!!!\n");
		return;
	}
	dev_dbg(&chip->client->dev, "AUTOGAIN DEC to %s\n",
			als_gains[i].str);

	rc = tsl2540_set_als_gain(chip, &als_gains[i]);
	if (rc == 0)
		tsl2540_calc_cpl(chip);

	tsl2540_configure_als_mode(chip, 1);
}

/*
 * CPL = ITIME * GAIN / d_factor
 * Lux = (coef2_0 * ch0^2 + coef_0 * ch0 + coef_1 * ch1) / CPL
 */
static int tsl2540_calculate_lux(s64 cpl, s64 vis_2, s64 vis, s64 ir, long ch0,
				 long ch1)
{
	s64 tmp64 = vis_2 * ch0 * ch0 + vis * ch0 + ir * ch1;

	if (cpl == 0)
		return TSL2540_MAX_ALS_VALUE;

	return div64_s64(tmp64, cpl * 1000);
}

enum tsl2540_lux_status tsl2540_get_lux(struct tsl2540_chip *chip)
{
	long ch0;
	long ch1;
	long coef_a;
	long coef_b;
	long coef_c;
	long coef_d;
	int lux1;
	int lux2;
	int lux;
	s64 k_lux;
	long als_coeff_a;
	long als_coeff_b;
	int rc;
	int ret;
	u32 low_thrs = tsl2540_max_als_value(chip) / MIN_THRESHOLD_FACTOR;
	const struct als_gain_t *gain_t;

#ifdef CONFIG_AMS_ADJUST_WITH_BASELINE
	struct tsl2540_i2c_platform_data *pdata = chip->pdata;
#endif
	lux1 = 0;
	lux2 = 0;
	ch0 = chip->als_inf.als_ch0;
	ch1 = chip->als_inf.als_ch1;
	coef_a = chip->params.lux_segment[0].ch0_coef;
	coef_b = chip->params.lux_segment[0].ch1_coef;
	coef_c = chip->params.lux_segment[1].ch0_coef;
	coef_d = chip->params.lux_segment[1].ch1_coef;
	als_coeff_a = chip->als_coeff_a;
	als_coeff_b = chip->als_coeff_b;

#ifdef CONFIG_AMS_ADJUST_WITH_BASELINE
	ch0 -= pdata->lux0_ch0;
	if (ch0 < 0)
		ch0 = 0;
	ch1 -= pdata->lux0_ch1;
	if (ch1 < 0)
		ch1 = 0;
#endif
	if ((chip->als_alg_variant) == 1) {
		s64 atime = chip->shadow[TSL2540_REG_ATIME] * INTEGRATION_CYCLE;
		s64 again = als_gains[chip->params.als_gain].q1_factor >> 1;
		s64 als_gain_factor = chip->params.als_gain_factor;

		switch (als_gain_factor) {
		case 1:
			again *= 2;
			break;
		case 2:
			again /= 2;
			break;
		default:
			break;
		}

		if (again == 4 && ((ch1 + ch0) < AGAIN4_SWITCH)) {
			again = 128;
			/* Update values on chip */
			gain_t = tsl2540_gain_code_to_gain_t(chip, GAIN64);
			rc = tsl2540_set_als_gain(chip, gain_t);
			if (rc >= 0) {
				rc = tsl2540_set_als_gain_factor(chip, 1);
				if (rc < 0) {
					dev_info(&chip->client->dev,
						"%s: failed to set als_gain_factor\n",
						__func__);
				}
			} else {
				dev_info(&chip->client->dev,
					"%s: failed to set als_gain\n",
					 __func__);

			}
		} else if (again == 128 && ((ch1 + ch0) > AGAIN128_SWITCH)) {
			again = 4;
			/* Update values on chip */
			gain_t = tsl2540_gain_code_to_gain_t(chip, GAIN4);
			rc = tsl2540_set_als_gain(chip, gain_t);
			if (rc >= 0) {
				rc = tsl2540_set_als_gain_factor(chip, 0);
				if (rc < 0) {
					dev_info(&chip->client->dev,
						"%s: failed to set als_gain_factor\n",
						__func__);
				}
			} else {
				dev_info(&chip->client->dev,
					"%s: failed to set als_gain\n",
					 __func__);
			}
		}

		ch0 = chip->als_inf.als_ch0;
		ch1 = chip->als_inf.als_ch1;

		als_gain_factor = chip->params.als_gain_factor;

		if (ch0 == 0) {
			k_lux = 0;
		} else if (ch1 != 0 && (ch1 * 1000 / ch0) > ALS_SWITCH) {
			k_lux = div64_s64(
				(als_coeff_a * (s64)((coef_a * ch0) - (coef_b * ch1))),
				(1000 * atime * again));
		} else {
			k_lux = div64_s64(
				(als_coeff_b * (s64)((coef_c * ch0) - (coef_d * ch1))),
				(1000 * atime * again));
		}

		lux = min_t(s64, (s64)TSL2540_MAX_LUX,
			max_t(s64, 0ULL, k_lux));
	} else if ((chip->als_alg_variant) >= 2) {
		u8 cap_color = chip->params.cap_color;

		if (ch0 < 28 &&
		    (ch1 < 80 || (ch1 < 100 && (chip->als_alg_variant > 2)))) {
			/*
			 * low lux
			 */
			lux = tsl2540_calculate_lux(
			    chip->als_inf.cpl,
			    chip->params.env_coeff[cap_color].low_lux.ch0_coef2,
			    chip->params.env_coeff[cap_color].low_lux.ch0_coef,
			    chip->params.env_coeff[cap_color].low_lux.ch1_coef,
			    ch0, ch1);
			chip->high_ir = false;
		} else {
			s64 vis2;
			/* Calculate lux for low IR */
			lux1 = tsl2540_calculate_lux(
			    chip->als_inf.cpl,
			    chip->params.env_coeff[cap_color].low_ir.ch0_coef2,
			    chip->params.env_coeff[cap_color].low_ir.ch0_coef,
			    -chip->params.env_coeff[cap_color].low_ir.ch1_coef,
			    ch0, ch1);

			/* Calculate lux for high IR */
			vis2 =
			    chip->params.env_coeff[cap_color].high_ir.ch0_coef2;
			/* Divide coef2_0 by als_gain */
			if (chip->als_alg_variant > 2) {
				u8 gain_code = tsl2540_current_gain_code(chip);
				vis2 <<= 1;
				vis2 = div64_s64(
				    vis2,
				    tsl2540_gain_code_to_gain_t(chip, gain_code)
					->q1_factor);
			}
			lux2 = tsl2540_calculate_lux(
			    chip->als_inf.cpl, vis2,
			    chip->params.env_coeff[cap_color].high_ir.ch0_coef,
			    chip->params.env_coeff[cap_color].high_ir.ch1_coef,
			    ch0, ch1);

			/*
			 * ratio_left = 0.6
			 * ratio_right 0.7
			 * ratio = IR / (VIS + IR)
			 *
			 * x = (ratio - ratio_left) /
			 *     (ratio_right-ratio_left)
			 */
			if ((ch1 * 4) < (ch0 * 6)) {
				/*
				 * low IR
				 *
				 * (x < 0) <=> (ch1 * 4 < ch1 * 6)
				 */
				lux = lux1;
				chip->high_ir = false;
			} else if ((ch1 * 3) > (ch0 * 7)) {
				/*
				 * high IR
				 *
				 * (x > 1) <=> (ch1 * 3 > ch0 * 7)
				 */
				lux = lux2;
				chip->high_ir = true;
			} else {
				/*
				 * Mixed VIS and IR
				 *
				 * 0 <= x <= 1
				 *
				 * high_ir__weight = 6x^5 - 15x^4 + 10x^3
				 *
				 * lux = high_ir_weight * lux_high_IR +
				 *       (1 - high_ir_weight) * lux_low_ir
				 */
				/* Scale by 1000 times */
				int x = (10000 * ch1 / (ch0 + ch1)) - 6000;
				int x2 = x * x / 1000;
				int x4 = x2 * x2 / 1000;
				int term1 = 6 * (x4 * x) / 1000;
				int term2 = -15 * x4;
				int term3 = 10 * (x2 * x) / 1000;
				int high_ir_weight = term1 + term2 + term3;

				high_ir_weight =
				    min(1000, max(0, high_ir_weight));
				lux = high_ir_weight * lux2 +
				      (1000 - high_ir_weight) * lux1;
				lux = lux / 1000;
				chip->high_ir = false;
			}
		}
		lux = min(TSL2540_MAX_LUX, max(0, lux));
	} else {
		/*
		 * Lux1 = (coef_a * ch0 - (coef_b * ch1)) / CPL
		 * Lux2 = ((coef_c * ch0) - (coef_d * ch1)) / CPL
		 * Lux = Max(Lux1,Lux2,0)
		 *
		 * where for default NO GLASS:
		 *    coef_a = 1
		 *    coef_b = .26
		 *    coef_c = .8
		 *    coef_d = .27
		 */

		lux1 = 1000 * ((coef_a * ch0 - (coef_b * ch1))) /
			(long)chip->als_inf.cpl;
		lux2 = 1000 * ((coef_c * ch0 - (coef_d * ch1))) /
			(long)chip->als_inf.cpl;
		lux = max(lux1, lux2);
		lux = min(TSL2540_MAX_LUX, max(0, lux));
	}

#ifdef LUX_DBG
	dev_info(&chip->client->dev,
		"%s: lux:%d [%ld, %ld, %d, %d] %d [%u %u] [%u %u] %d [%d, ((%d*%d) / 1000)] (sat:%d)\n",
		__func__, lux,
		ch0, ch1, lux1, lux2,
		chip->params.d_factor,
		chip->params.lux_segment[0].ch0_coef,
		chip->params.lux_segment[0].ch1_coef,
		chip->params.lux_segment[1].ch0_coef,
		chip->params.lux_segment[1].ch1_coef,
		chip->als_inf.cpl,
		chip->shadow[TSL2540_REG_ATIME],
		als_gains[(chip->params.als_gain & TSL2540_MASK_AGAIN)].code,
			INTEGRATION_CYCLE, chip->als_inf.saturation);
#endif /* #ifdef LUX_DBG */

	chip->is_als_valid = true;

	if (lux < 0) {
		chip->is_als_valid = true;
		chip->als_inf.lux = 0;
		dev_info(&chip->client->dev,
				"%s: calculated lux < 0 - making it 0 \n", __func__);
		return LUX_CHG;
	}

	chip->als_inf.lux = lux;

	if (!chip->params.als_gain_auto) {
		if ((ch0 <= TSL2540_MIN_ALS_VALUE) ||
			(ch1 <= TSL2540_MIN_ALS_VALUE)) {
			chip->als_inf.lux = TSL2540_MIN_LUX;
			chip->is_als_valid = false;
			return LUX_CHG;
		}
		if ((ch0 >= chip->als_inf.saturation) ||
			(ch1 >= chip->als_inf.saturation) ||
			(chip->in_asat)) {
			chip->als_inf.lux = TSL2540_MAX_LUX;
			chip->is_als_valid = false;
			return LUX_CHG;
		}
	} else { /* In Autogain */
		unsigned long current_time = jiffies;
		int atime = chip->shadow[TSL2540_REG_ATIME] * INTEGRATION_CYCLE;
		unsigned long atime_in_jiffies = usecs_to_jiffies(atime);

		if (!chip->last_again_time_valid ||
			(time_after_eq(current_time,
				chip->last_again_check_time
					+ (2 * atime_in_jiffies)))) {
			/*
			 * Wait for atleast 2 * als update time
			 * from previous auto gain check before
			 * making next auto gain check.
			 */
			dev_dbg(&chip->client->dev,
				"Check autogain\n");
			if (!chip->last_again_time_valid)
				chip->last_again_time_valid = true;
			chip->last_again_check_time = current_time;
			if ((ch0 < low_thrs) || (ch1 < low_thrs)) {
				dev_dbg(&chip->client->dev,
					"lux < low_thres\n");
				ret = tsl2540_inc_gain(chip);
				if (ret == GAIN_AT_MAX) {
					chip->is_als_valid = true;
				} else if (ret == GAIN_INCREASED) {
					tsl2540_flush_als_regs(chip);
					chip->is_als_valid = false;
				} else {
					dev_err(&chip->client->dev,
						"Invalid gain %d, factor %d\n",
						chip->params.als_gain,
						chip->params.als_gain_factor);
					chip->is_als_valid = false;
				}
			} else if ((ch0 > chip->als_inf.saturation) ||
					(ch1 > chip->als_inf.saturation) ||
					(chip->in_asat)) {
				dev_dbg(&chip->client->dev,
					"%d, %d valid=%d, gain = %d\n",
					chip->als_inf.saturation,
					chip->in_asat, chip->is_als_valid,
					chip->params.als_gain);
				/* Gain at lowest and still sat? */
				chip->is_als_valid = false;

				if (tsl2540_at_min_gain(chip)) {
					chip->als_inf.lux = TSL2540_MAX_LUX;
					chip->is_als_valid = true;
					return LUX_CHG;
				} else {/* not yet lowest gain */
					tsl2540_dec_gain(chip);
				}

				tsl2540_flush_als_regs(chip);
			}
		}
	}

	/* always capture the computed lux
	 * unless saturated.
	 * Channel data always available.
	 */
	if (chip->is_als_valid)
		chip->als_inf.lux = (u16)lux;
	return LUX_CHG;
}

int tsl2540_update_als_thres(struct tsl2540_chip *chip, bool on_enable)
{
	s32 ret;
	u16 deltap = chip->params.als_deltap;
	u16 from, to, cur;
	u16 saturation = chip->als_inf.saturation;

	cur = chip->als_inf.als_ch0;

	if (on_enable) {
		/* move deltap far away from current position to force an irq */
		from = to = cur > (saturation / 2) ? 0 : saturation;
	} else {
		deltap = cur * deltap / 100;
		if (!deltap)
			deltap = 1;

		if (cur > deltap)
			from = cur - deltap;
		else
			from = 0;

		if (cur < (saturation - deltap))
			to = cur + deltap;
		else
			to = saturation;
	}

	*((__le16 *) &chip->shadow[TSL2540_REG_AILT]) = cpu_to_le16(from);
	*((__le16 *) &chip->shadow[TSL2540_REG_AIHT]) = cpu_to_le16(to);

	dev_info(&chip->client->dev,
			"%s: low:0x%x  hi:0x%x, oe:%d cur:%d deltap:%d (%d) sat:%d\n",
			__func__, from, to, on_enable, cur, deltap,
			chip->params.als_deltap, saturation);

	ret = ams_i2c_reg_blk_write(chip->client, TSL2540_REG_AILT,
			&chip->shadow[TSL2540_REG_AILT],
			(TSL2540_REG_AIHT_HI - TSL2540_REG_AILT) + 1);

	return (ret < 0) ? ret : 0;
}

void tsl2540_report_als(struct tsl2540_chip *chip)
{
	int lux;
	enum tsl2540_lux_status rc;

	if (chip->a_idev) {
		rc = tsl2540_get_lux(chip);
		if (rc != LUX_CHG) {
			lux = chip->als_inf.lux;
			input_report_abs(chip->a_idev, ABS_MISC, lux);
			input_sync(chip->a_idev);
			tsl2540_update_als_thres(chip, 0);
		} else {
			tsl2540_update_als_thres(chip, 1);
		}
	}
}

/*
 * ABI Functions
 */

static ssize_t tsl2540_device_als_lux(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);

	AMS_MUTEX_LOCK(&chip->lock);

	tsl2540_read_als(chip);
	tsl2540_get_lux(chip);

	AMS_MUTEX_UNLOCK(&chip->lock);

	return snprintf(buf, PAGE_SIZE, "%d\n", chip->als_inf.lux);
}

static DEVICE_ATTR(als_lux, S_IRUGO, tsl2540_device_als_lux, NULL);

static ssize_t tsl2540_lux_table_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);
	int k;

	AMS_MUTEX_LOCK(&chip->lock);

	k = snprintf(buf, PAGE_SIZE, "%d,%d,%d,%d,%d\n",
		chip->params.d_factor,
		chip->params.lux_segment[0].ch0_coef,
		chip->params.lux_segment[0].ch1_coef,
		chip->params.lux_segment[1].ch0_coef,
		chip->params.lux_segment[1].ch1_coef);

	AMS_MUTEX_UNLOCK(&chip->lock);

	return k;
}

static ssize_t tsl2540_lux_table_store(struct device *dev,
	struct device_attribute *attr, const char *buf, size_t size)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);
	u32 d_factor, ch0_coef1, ch1_coef1, ch0_coef2, ch1_coef2;

	if (5 != sscanf(buf, "%10d,%10d,%10d,%10d,%10d", &d_factor,
			&ch0_coef1, &ch1_coef1, &ch0_coef2, &ch1_coef2))
		return -EINVAL;

	AMS_MUTEX_LOCK(&chip->lock);

	chip->params.d_factor = d_factor;
	chip->params.lux_segment[0].ch0_coef = ch0_coef1;
	chip->params.lux_segment[0].ch1_coef = ch1_coef1;
	chip->params.lux_segment[1].ch0_coef = ch0_coef2;
	chip->params.lux_segment[1].ch1_coef = ch1_coef2;

	tsl2540_calc_lux_coef(chip);

	AMS_MUTEX_UNLOCK(&chip->lock);
	return size;
}

static DEVICE_ATTR(als_lux_table, S_IWUSR | S_IRUGO, tsl2540_lux_table_show,
			tsl2540_lux_table_store);

static ssize_t tsl2540_als_enable_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);

	return snprintf(buf, PAGE_SIZE, "%d\n", chip->als_enabled);
}

static ssize_t tsl2540_als_enable_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t size)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);
	bool value;

	if (strtobool(buf, &value))
		return -EINVAL;

	if (value)
		tsl2540_configure_als_mode(chip, 1);
	else
		tsl2540_configure_als_mode(chip, 0);

	return size;
}

static DEVICE_ATTR(als_power_state, S_IWUSR | S_IRUGO, tsl2540_als_enable_show,
			tsl2540_als_enable_store);

static ssize_t tsl2540_auto_gain_enable_show(
		struct device *dev, struct device_attribute *attr, char *buf)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);

	return snprintf(buf, PAGE_SIZE, "%s\n",
			chip->params.als_gain_auto ? "auto" : "manual");
}

static ssize_t tsl2540_auto_gain_enable_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t size)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);
	bool value;

	if (strtobool(buf, &value))
		return -EINVAL;

	if (value)
		chip->params.als_gain_auto = true;
	else
		chip->params.als_gain_auto = false;

	return size;
}

static DEVICE_ATTR(als_auto_gain, S_IWUSR | S_IRUGO,
		tsl2540_auto_gain_enable_show, tsl2540_auto_gain_enable_store);

static ssize_t tsl2540_als_gain_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);
	u8 gain_code = tsl2540_current_gain_code(chip);

	return snprintf(buf, PAGE_SIZE, "%s (%s)\n",
			tsl2540_gain_code_to_gain_t(chip, gain_code)->str,
			chip->params.als_gain_auto ? "auto" : "manual");
}

static ssize_t tsl2540_als_gain_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t size)
{
	int rc = size;
	struct tsl2540_chip *chip = dev_get_drvdata(dev);
	const struct als_gain_t *gain_t = NULL;

	size_t count = strcspn(buf, "\n");

	gain_t = tsl2540_gain_str_to_gain_t(chip, buf, count);

	if (!gain_t) {
		if (strncmp(buf, "0", count)) {
			dev_err(&chip->client->dev, "gain not found %s\n",
				buf);
			return -EINVAL;
		}
	}

	AMS_MUTEX_LOCK(&chip->lock);
	if (gain_t) {
		chip->params.als_gain_auto = false;
		rc = tsl2540_set_als_gain(chip, gain_t);
		if (!rc)
			tsl2540_calc_cpl(chip);
	} else {
		chip->params.als_gain_auto = true;
	}

	tsl2540_flush_als_regs(chip);
	AMS_MUTEX_UNLOCK(&chip->lock);

	return rc ? -EIO : size;
}

static DEVICE_ATTR(als_gain, S_IWUSR | S_IRUGO, tsl2540_als_gain_show,
			tsl2540_als_gain_store);

static ssize_t tsl2540_als_gain_factor_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	int again_max, again_l;
	const char percent_50[] = "50%";
	const char percent_100[] = "100%";
	const char percent_200[] = "200%";
	const char percent_err[] = "error";
	const char *gain_percent = percent_err;

	struct tsl2540_chip *chip = dev_get_drvdata(dev);

	again_max = chip->shadow[TSL2540_REG_CFG2] &
		(0x1 << TSL2540_SHIFT_AGAINMAX) ? 1 : 0;
	again_l = chip->shadow[TSL2540_REG_CFG2] &
		(0x1 << TSL2540_SHIFT_AGAINL) ? 1 : 0;

	if (again_max && again_l)
		gain_percent = percent_200;
	else if (again_l)
		gain_percent = percent_100;
	else if (!again_max && !again_l)
		gain_percent = percent_50;

	return snprintf(buf, PAGE_SIZE, "%s\n", gain_percent);
}

static ssize_t tsl2540_als_gain_factor_store(struct device *dev,
	struct device_attribute *attr, const char *buf, size_t size)
{
	unsigned int gain_factor;
	int rc;
	struct tsl2540_chip *chip = dev_get_drvdata(dev);

	rc = kstrtouint(buf, 10, &gain_factor);
	if (rc)
		return -EINVAL;

	AMS_MUTEX_LOCK(&chip->lock);

	switch (gain_factor) {
	case TSL2540_50_PERCENTS:
		chip->shadow[TSL2540_REG_CFG2] = 0x00;
		break;
	case TSL2540_200_PERCENTS:
		chip->shadow[TSL2540_REG_CFG2] = (0x1 << TSL2540_SHIFT_AGAINL) |
			(0x1 << TSL2540_SHIFT_AGAINMAX);
		break;
	case TSL2540_100_PERCENTS:
		chip->shadow[TSL2540_REG_CFG2] = 0x1 << TSL2540_SHIFT_AGAINL;
		break;
	default:
		dev_err(&chip->client->dev, "%s: wrong als gain factor %d\n",
			__func__, gain_factor);
		AMS_MUTEX_UNLOCK(&chip->lock);
		return -EINVAL;
	}
	tsl2540_calc_cpl(chip);
	tsl2540_flush_als_regs(chip);

	AMS_MUTEX_UNLOCK(&chip->lock);
	return size;
}

static DEVICE_ATTR(als_gain_factor, S_IWUSR | S_IRUGO,
		   tsl2540_als_gain_factor_show, tsl2540_als_gain_factor_store);

static ssize_t tsl2540_als_cap_color_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);
	unsigned int cap_color = chip->params.cap_color;

	return snprintf(buf, PAGE_SIZE,
			"%s(%d): %d, %lld, %lld, %lld, %lld, %lld, %lld, %lld, %lld, %lld\n",
			cap_color == TSL2540_BLACK ? "black" : "white",
			cap_color,
			chip->params.env_coeff[cap_color].d_factor,
			chip->params.env_coeff[cap_color].low_lux.ch0_coef2,
			chip->params.env_coeff[cap_color].low_lux.ch0_coef,
			chip->params.env_coeff[cap_color].low_lux.ch1_coef,
			chip->params.env_coeff[cap_color].low_ir.ch0_coef2,
			chip->params.env_coeff[cap_color].low_ir.ch0_coef,
			chip->params.env_coeff[cap_color].low_ir.ch1_coef,
			chip->params.env_coeff[cap_color].high_ir.ch0_coef2,
			chip->params.env_coeff[cap_color].high_ir.ch0_coef,
			chip->params.env_coeff[cap_color].high_ir.ch1_coef);
}

static ssize_t tsl2540_als_cap_color_store(struct device *dev,
	struct device_attribute *attr, const char *buf, size_t size)
{
	unsigned int cap_color;
	int rc;
	struct tsl2540_chip *chip = dev_get_drvdata(dev);

	rc = kstrtouint(buf, 10, &cap_color);
	if (rc)
		return -EINVAL;

	if (cap_color >= TSL2540_CAP_COLOR_MAX) {
		dev_err(&chip->client->dev, "%s: wrong als cap color %d\n",
			__func__, cap_color);
		return -EINVAL;
	}

	AMS_MUTEX_LOCK(&chip->lock);
	chip->params.cap_color = cap_color;
	chip->params.d_factor = chip->params.env_coeff[cap_color].d_factor;

	tsl2540_calc_cpl(chip);
	AMS_MUTEX_UNLOCK(&chip->lock);

	return size;
}

static DEVICE_ATTR(als_cap_color, S_IWUSR | S_IRUGO,
		   tsl2540_als_cap_color_show, tsl2540_als_cap_color_store);


static ssize_t tsl2540_als_cpl_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);

	return snprintf(buf, PAGE_SIZE, "%d\n", chip->als_inf.cpl);
}

static DEVICE_ATTR(als_cpl, S_IRUGO, tsl2540_als_cpl_show, NULL);

static ssize_t tsl2540_als_persist_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);

	return snprintf(buf, PAGE_SIZE, "%d\n",
			(((chip->shadow[TSL2540_REG_PERS]) &
					TSL2540_MASK_APERS)));
}

static ssize_t tsl2540_als_persist_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t size)
{
	long persist;
	int rc;
	struct tsl2540_chip *chip = dev_get_drvdata(dev);

	rc = kstrtoul(buf, 10, &persist);
	if (rc)
		return -EINVAL;

	AMS_MUTEX_LOCK(&chip->lock);
	chip->shadow[TSL2540_REG_PERS] &= ~TSL2540_MASK_APERS;
	chip->shadow[TSL2540_REG_PERS] |= ((u8)persist & TSL2540_MASK_APERS);

	tsl2540_flush_als_regs(chip);

	AMS_MUTEX_UNLOCK(&chip->lock);
	return size;
}

static DEVICE_ATTR(als_persist, S_IWUSR | S_IRUGO, tsl2540_als_persist_show,
			tsl2540_als_persist_store);

static ssize_t tsl2540_als_itime_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);
	int t;

	t = chip->shadow[TSL2540_REG_ATIME];
	t *= INTEGRATION_CYCLE;
	return snprintf(buf, PAGE_SIZE, "%dms (%dus)\n", t / 1000, t);
}

static ssize_t tsl2540_als_itime_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t size)
{
	long itime;
	int rc;
	struct tsl2540_chip *chip = dev_get_drvdata(dev);

	rc = kstrtoul(buf, 10, &itime);
	if (rc)
		return -EINVAL;
	itime *= 1000;
	itime /= INTEGRATION_CYCLE;

	AMS_MUTEX_LOCK(&chip->lock);

	chip->shadow[TSL2540_REG_ATIME] = (u8) itime;
	chip->params.als_time = chip->shadow[TSL2540_REG_ATIME];
	tsl2540_calc_cpl(chip);
	tsl2540_flush_als_regs(chip);

	AMS_MUTEX_UNLOCK(&chip->lock);

	return size;
}

static DEVICE_ATTR(als_itime, S_IWUSR | S_IRUGO, tsl2540_als_itime_show,
			tsl2540_als_itime_store);

static ssize_t tsl2540_als_wtime_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	int t;
	u8 wlongcurr;
	struct tsl2540_chip *chip = dev_get_drvdata(dev);

	AMS_MUTEX_LOCK(&chip->lock);

	t = chip->shadow[TSL2540_REG_WTIME];

	wlongcurr = chip->shadow[TSL2540_REG_CFG0] & TSL2540_MASK_WLONG;
	if (wlongcurr)
		t *= 12;

	t *= INTEGRATION_CYCLE;
	t /= 1000;

	AMS_MUTEX_UNLOCK(&chip->lock);

	return snprintf(buf, PAGE_SIZE, "%d (in ms)\n", t);
}

static ssize_t tsl2540_als_wtime_store(struct device *dev,
	struct device_attribute *attr, const char *buf, size_t size)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);
	unsigned long wtime;
	int wlong;
	int rc;

	rc = kstrtoul(buf, 10, &wtime);
	if (rc)
		return -EINVAL;

	wtime *= 1000;
	if (wtime > (256 * INTEGRATION_CYCLE)) {
		wlong = 1;
		wtime /= 12;
	} else {
		wlong = 0;
	}
	wtime /= INTEGRATION_CYCLE;

	AMS_MUTEX_LOCK(&chip->lock);

	chip->shadow[TSL2540_REG_WTIME] = (u8) wtime;
	if (wlong)
		chip->shadow[TSL2540_REG_CFG0] |= TSL2540_MASK_WLONG;
	else
		chip->shadow[TSL2540_REG_CFG0] &= ~TSL2540_MASK_WLONG;

	tsl2540_flush_als_regs(chip);

	AMS_MUTEX_UNLOCK(&chip->lock);
	return size;
}

static DEVICE_ATTR(als_wtime, S_IWUSR | S_IRUGO, tsl2540_als_wtime_show,
			tsl2540_als_wtime_store);

static ssize_t tsl2540_als_deltap_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);

	return snprintf(buf, PAGE_SIZE,
			"%d (in %%)\n", chip->params.als_deltap);
}

static ssize_t tsl2540_als_deltap_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t size)
{
	unsigned long deltap;
	int rc;
	struct tsl2540_chip *chip = dev_get_drvdata(dev);

	rc = kstrtoul(buf, 10, &deltap);
	if (rc || deltap > 100)
		return -EINVAL;
	AMS_MUTEX_LOCK(&chip->lock);
	chip->params.als_deltap = deltap;
	AMS_MUTEX_UNLOCK(&chip->lock);
	return size;
}

static DEVICE_ATTR(als_thresh_deltap, S_IWUSR | S_IRUGO,
			tsl2540_als_deltap_show, tsl2540_als_deltap_store);

static ssize_t tsl2540_als_ch0_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);

	tsl2540_get_lux(chip);

	return snprintf(buf, PAGE_SIZE, "%d\n", chip->als_inf.als_ch0);
}

static DEVICE_ATTR(als_ch0, S_IRUGO, tsl2540_als_ch0_show, NULL);

static ssize_t tsl2540_als_ch1_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);

	tsl2540_get_lux(chip);

	return snprintf(buf, PAGE_SIZE, "%d\n", chip->als_inf.als_ch1);
}

static DEVICE_ATTR(als_ch1, S_IRUGO, tsl2540_als_ch1_show, NULL);

static ssize_t tsl2540_als_az_iterations_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);
	int iterations;

	iterations = chip->shadow[TSL2540_REG_AZ_CONFIG];
	return snprintf(buf, PAGE_SIZE, "%d\n", iterations);
}

static ssize_t tsl2540_als_az_iterations_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t size)
{
	long iterations;
	int rc;
	struct tsl2540_chip *chip = dev_get_drvdata(dev);

	rc = kstrtoul(buf, 10, &iterations);
	if (rc)
		return -EINVAL;

	AMS_MUTEX_LOCK(&chip->lock);

	chip->shadow[TSL2540_REG_AZ_CONFIG] = (u8) iterations;
	chip->params.az_iterations = chip->shadow[TSL2540_REG_AZ_CONFIG];
	tsl2540_flush_als_regs(chip);

	AMS_MUTEX_UNLOCK(&chip->lock);

	return size;
}

static DEVICE_ATTR(als_az_iterations, S_IWUSR | S_IRUGO,
		tsl2540_als_az_iterations_show, tsl2540_als_az_iterations_store);

static ssize_t tsl2540_als_asat_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);

	return snprintf(buf, PAGE_SIZE, "%d\n", chip->in_asat);
}

static DEVICE_ATTR(als_asat, S_IRUGO, tsl2540_als_asat_show, NULL);

#ifdef LUX_DBG
static ssize_t tsl2540_als_adc_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);

	tsl2540_get_lux(chip);

	return snprintf(buf, PAGE_SIZE,
			"LUX: %d CH0: %d CH1:%d\n", chip->als_inf.lux,
			chip->als_inf.als_ch0, chip->als_inf.als_ch1);
}

static ssize_t tsl2540_als_adc_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t size)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);
	u32 ch0, ch1;

	if (2 != sscanf(buf, "%10d,%10d", &ch0, &ch1))
		return -EINVAL;

	AMS_MUTEX_LOCK(&chip->lock);

	chip->als_inf.als_ch0 = ch0;
	chip->als_inf.als_ch1 = ch1;

	AMS_MUTEX_UNLOCK(&chip->lock);
	return size;
}

static DEVICE_ATTR(als_adc, S_IWUSR | S_IRUGO, tsl2540_als_adc_show,
			tsl2540_als_adc_store);
#endif /* #ifdef LUX_DBG */

#ifdef CONFIG_AMZN_AMS_ALS
#define ALS_MAX_LUX 400
#define ALS_MIN_LUX 0

static ssize_t als_calibrated_lux_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);
	struct tsl2540_i2c_platform_data *pdata = chip->pdata;
	int coeff = pdata->lux400_lux;
	int lux = 0;
	int calibrated_lux = 0;

	AMS_MUTEX_LOCK(&chip->lock);

	tsl2540_read_als(chip);
	tsl2540_get_lux(chip);

	AMS_MUTEX_UNLOCK(&chip->lock);

	lux = chip->als_inf.lux;

	if (chip->als_alg_variant >= 2 && !chip->high_ir)
		calibrated_lux = ALS_MAX_LUX * lux / coeff;
	else
		calibrated_lux = lux;

	if (calibrated_lux > ALS_MAX_LUX)
		calibrated_lux = ALS_MAX_LUX;

	if (calibrated_lux < ALS_MIN_LUX)
		calibrated_lux = ALS_MIN_LUX;
	return snprintf(buf, PAGE_SIZE, "%d\n", calibrated_lux);
}
static DEVICE_ATTR(als_calibrated_lux, S_IRUGO, als_calibrated_lux_show, NULL);

static ssize_t als_lux_400_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);
	struct tsl2540_i2c_platform_data *pdata = chip->pdata;
	int lux_400 = pdata->lux400_lux;

	return snprintf(buf, PAGE_SIZE, "%d\n", lux_400);
}

static ssize_t als_lux_400_store(struct device *dev,
				 struct device_attribute *attr,
				 const char *buf, size_t size)
{
	long lux_400;
	struct tsl2540_chip *chip = dev_get_drvdata(dev);
	struct tsl2540_i2c_platform_data *pdata = chip->pdata;

	if (kstrtol(buf, 10, &lux_400))
		return -EINVAL;

	if (lux_400 < ALS_MIN_LUX || lux_400 > ALS_MAX_LUX)
		return -EINVAL;

	pdata->lux400_lux = lux_400;

	return size;
}

static DEVICE_ATTR(als_lux_400, S_IWUSR | S_IRUGO, als_lux_400_show,
		   als_lux_400_store);
#endif

static ssize_t tsl2540_als_valid_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	struct tsl2540_chip *chip = dev_get_drvdata(dev);
	int count;

	AMS_MUTEX_LOCK(&chip->lock);
	count =  snprintf(buf, PAGE_SIZE, "%d\n", chip->is_als_valid);
	AMS_MUTEX_UNLOCK(&chip->lock);
	return count;
}

static DEVICE_ATTR(als_valid, S_IRUGO, tsl2540_als_valid_show, NULL);

static struct attribute *tsl2540_als_attributes[] = {
	&dev_attr_als_itime.attr,
	&dev_attr_als_wtime.attr,
	&dev_attr_als_lux.attr,
	&dev_attr_als_gain.attr,
	&dev_attr_als_az_iterations.attr,
	&dev_attr_als_cpl.attr,
	&dev_attr_als_thresh_deltap.attr,
	&dev_attr_als_auto_gain.attr,
	&dev_attr_als_lux_table.attr,
	&dev_attr_als_power_state.attr,
	&dev_attr_als_persist.attr,
	&dev_attr_als_ch0.attr,
	&dev_attr_als_ch1.attr,
	&dev_attr_als_gain_factor.attr,
	&dev_attr_als_cap_color.attr,
	&dev_attr_als_valid.attr,
	&dev_attr_als_asat.attr,
#ifdef CONFIG_AMZN_AMS_ALS
	&dev_attr_als_calibrated_lux.attr,
	&dev_attr_als_lux_400.attr,
#endif
#ifdef LUX_DBG
	&dev_attr_als_adc.attr,
#endif /* #ifdef LUX_DBG */
	NULL
};

const struct attribute_group tsl2540_als_attr_group = {
	.attrs = tsl2540_als_attributes,
};
