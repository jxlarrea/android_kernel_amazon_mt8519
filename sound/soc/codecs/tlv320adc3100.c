/*
 * linux/sound/soc/codecs/tlv320adc3100.c
 *
 *
 * Copyright (C) 2011 Texas Instruments, Inc.
 *
 * Based on sound/soc/codecs/wm8753.c by Liam Girdwood
 *
 * This package is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * THIS PACKAGE IS PROVIDED AS IS AND WITHOUT ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, WITHOUT LIMITATION, THE IMPLIED
 * WARRANTIES OF MERCHANTIBILITY AND FITNESS FOR A PARTICULAR PURPOSE.
 *
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/delay.h>
#include <linux/pm.h>
#include <linux/i2c.h>
#include <linux/gpio.h>
#include <linux/platform_device.h>
#include <linux/cdev.h>
#include <linux/clk.h>
#include <linux/slab.h>
#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>
#include <sound/soc-dapm.h>
#include <sound/initval.h>
#include <sound/tlv.h>
#include <linux/of_gpio.h>

#include "tlv320adc3100.h"

/* Microphone analog gain in half dB */
#define MIC_PGA_GAIN_L      0	/* 0dB Gain */
#define MIC_PGA_GAIN_R      0	/* 0dB Gain */

/* Differential input with 0db gain */
#define DIFF_MIC_INPUT_0db  0x3F

/* Default POV for ADC Input select register */
#define DEFAULT_PGA_INPUT_SEL 0x3F

/* 10msec delay required to hard reset ADC per manual */
#define RESET_LINE_DELAY 10

/* Saved settings for ADC PGA. These are set by kcontrols */
static u8 pga1_input_sel_l;
static u8 pga1_input_sel_r;
static u8 pga2_input_sel_l;
static u8 pga2_input_sel_r;
static u8 mic_pga_l;
static u8 mic_pga_r;
static u8 dither_ctr;

/*
 *****************************************************************************
 * Structure Declaration
 *****************************************************************************
 */

/* Creates an array of the Single Ended Widgets for ADC3101_B*/
static const DECLARE_TLV_DB_SCALE(adc_3101_vol_tlv, -1200, -50, 0);
static const DECLARE_TLV_DB_SCALE(micpga_gain_tlv, 0, 50, 0);

/*
 * Structure Initialization
 */
static const struct snd_kcontrol_new aic31xx_snd_controls[] = {

	SOC_DOUBLE_R_SX_TLV("ADC Digital Volume Control",
				ADC_LADC_VOL(0), ADC_RADC_VOL(0), 0, 0x28,
				0x68, adc_3101_vol_tlv),
	SOC_SINGLE("ADC Left Fine Volume", ADC_ADC_FGA(0), 4, 4, 1),
	SOC_SINGLE("ADC Right Fine Volume", ADC_ADC_FGA(0), 0, 4, 1),
	SOC_DOUBLE_R_TLV("ADC MICPGA Volume Ctrl",
			 ADC_LEFT_APGA_CTRL(0), ADC_RIGHT_APGA_CTRL(0), 0, 0x50,
			 0, micpga_gain_tlv),
	SOC_SINGLE("ADC IN1_L Input Gain", ADC_LEFT_PGA_SEL_1(0), 0, 1, 0),
	SOC_SINGLE("ADC IN2_L Input Gain", ADC_LEFT_PGA_SEL_1(0), 2, 1, 0),
	SOC_SINGLE("ADC IN3_L Input Gain", ADC_LEFT_PGA_SEL_1(0), 4, 1, 0),
	SOC_SINGLE("ADC DIF1_L Input Gain", ADC_LEFT_PGA_SEL_1(0), 6, 1, 0),
	SOC_SINGLE("ADC DIF2_L Input Gain", ADC_LEFT_PGA_SEL_2(0), 4, 1, 0),
	SOC_SINGLE("ADC DIF3_L Input Gain", ADC_LEFT_PGA_SEL_2(0), 2, 1, 0),
	SOC_SINGLE("ADC IN1_R Input Gain", ADC_RIGHT_PGA_SEL_1(0), 0, 1, 0),
	SOC_SINGLE("ADC IN2_R Input Gain", ADC_RIGHT_PGA_SEL_1(0), 2, 1, 0),
	SOC_SINGLE("ADC IN3_R Input Gain", ADC_RIGHT_PGA_SEL_1(0), 4, 1, 0),
	SOC_SINGLE("ADC DIF1_R Input Gain", ADC_RIGHT_PGA_SEL_1(0), 6, 1, 0),
	SOC_SINGLE("ADC DIF2_R Input Gain", ADC_RIGHT_PGA_SEL_2(0), 4, 1, 0),
	SOC_SINGLE("ADC DIF3_R Input Gain", ADC_RIGHT_PGA_SEL_2(0), 2, 1, 0),
	SOC_SINGLE("ADC Left Mute", ADC_ADC_FGA(0),
			 7, 1, 0),
	SOC_SINGLE("ADC Right Mute", ADC_ADC_FGA(0),
			 3, 1, 0),
	SOC_SINGLE("ADC Left Dither Control", ADC_DITHER_CTRL(0), 4, 15, 0),
	SOC_SINGLE("ADC Right Dither Control", ADC_DITHER_CTRL(0), 0, 15, 0),
};

/* ADC Left input selection, Single Ended inputs and Differential inputs */
static const struct snd_kcontrol_new adc_left_input_mixer_controls[] = {
	SOC_DAPM_SINGLE("ADC IN1_L switch", ADC_LEFT_PGA_SEL_1(0), 1, 0x1, 1),
	SOC_DAPM_SINGLE("ADC IN2_L switch", ADC_LEFT_PGA_SEL_1(0), 3, 0x1, 1),
	SOC_DAPM_SINGLE("ADC IN3_L switch", ADC_LEFT_PGA_SEL_1(0), 5, 0x1, 1),
	SOC_DAPM_SINGLE("ADC DIF1_L switch", ADC_LEFT_PGA_SEL_1(0), 7, 0x1, 1),
	SOC_DAPM_SINGLE("ADC DIF2_L switch", ADC_LEFT_PGA_SEL_2(0), 5, 0x1, 1),
	SOC_DAPM_SINGLE("ADC DIF3_L switch", ADC_LEFT_PGA_SEL_2(0), 3, 0x1, 1),
	SOC_DAPM_SINGLE("ADC IN1_R switch", ADC_LEFT_PGA_SEL_2(0), 1, 0x1, 1),
};

/* ADC Right input selection, Single Ended inputs and Differential inputs */
static const struct snd_kcontrol_new adc_right_input_mixer_controls[] = {
	SOC_DAPM_SINGLE("ADC IN1_R switch", ADC_RIGHT_PGA_SEL_1(0), 1, 0x1, 1),
	SOC_DAPM_SINGLE("ADC IN2_R switch", ADC_RIGHT_PGA_SEL_1(0), 3, 0x1, 1),
	SOC_DAPM_SINGLE("ADC IN3_R switch", ADC_RIGHT_PGA_SEL_1(0), 5, 0x1, 1),
	SOC_DAPM_SINGLE("ADC DIF1_R switch", ADC_RIGHT_PGA_SEL_1(0), 7, 0x1, 1),
	SOC_DAPM_SINGLE("ADC DIF2_R switch", ADC_RIGHT_PGA_SEL_2(0), 5, 0x1, 1),
	SOC_DAPM_SINGLE("ADC DIF3_R switch", ADC_RIGHT_PGA_SEL_2(0), 3, 0x1, 1),
	SOC_DAPM_SINGLE("ADC IN1_L switch", ADC_RIGHT_PGA_SEL_2(0), 1, 0x1, 1),
};

/* Left Digital Mic input for left ADC */
static const struct snd_kcontrol_new adc_left_input_dmic_controls[] = {
	SOC_DAPM_SINGLE("ADC Left ADC switch", ADC_ADC_DIGITAL(0), 3, 0x1, 0),
};

/* Right Digital Mic input for Right ADC */
static const struct snd_kcontrol_new adc_right_input_dmic_controls[] = {
	SOC_DAPM_SINGLE("ADC Right ADC switch", ADC_ADC_DIGITAL(0), 2, 0x1, 0),
};

/* the sturcture contains the different values for mclk */
static const struct adc31xx_rate_divs aic31xx_divs_pll[] = {
	/*
	 * mclk,     rate, pll_p, pll_r, pll_j, pll_d, nadc, madc, aosr, bdiv_n,
	 * codec_speficic_initializations
	 */

	/* 8k rate */
	{ 19200000,  8000,  5,  1, 24,     0,   15,    6,  128,  3 },
	/* 16k rate */
	{ 19200000, 16000,  1,  1,  5,  1200,    8,    6,  128,  3 },
	/* 44.1k rate */
	{ 19200000, 44100,  1,  1,  4,  7040,    4,    4,  128,  2 },
	/* 48k rate */
	{ 19200000, 48000,  1,  1,  5,  1200,    8,    2,  128,  1 },
	/* CODEC_IN: PLL, PLL_IN: BCLK */
	{ 1024000,  16000,  1,  3, 32,     0,   24,    2,  128,  1 },
	{ 9600000,  16000,  5,  1, 48,     0,   15,    3,  128,  1 },
	{ 24576000, 16000,  1,  1,  4,     0,    2,    6,  128,  4 },
	{ 24576000, 48000,  2,  1,  7,  5000,    5,    3,  128,  2 },
	{ 24576000, 96000,  2,  1,  7,  5000,    5,    3,   64,  1 },

	{ 4800000,  48000,  1,  1, 20,  4800,    4,    4,  128,  4 },
	{ 2048000,  16000,  1,  1, 40,     0,   10,    4,  128,  1 },
	{ 6144000,  48000,  1,  1, 14,     0,    7,    2,  128,  1 },
	{ 12288000, 48000,  1,  1,  1,     0,    1,    2,  128,  1 },
	{ 12288000, 96000,  1,  1,  8,     0,    4,    4,   64,  1 },
};

static const struct adc31xx_rate_divs aic31xx_divs_bclk[] = {
	/*
	 * mclk,     rate, pll_p, pll_r, pll_j, pll_d, nadc, madc, aosr, bdiv_n,
	 * codec_speficic_initializations
	 */
	{ 4800000,  48000,  1,  1,   41,  0,    1,    1,  100,  4 },
	{ 3072000,  16000,  1,  1,   32,  0,    6,    8,  128,  1 },
	{ 9216000,  48000,  1,  1,   10,  0,    5,    3,  128,  1 },
	{ 18432000, 96000,  1,  1,    5,  0,    5,    3,   64,  1 },

	{ 6144000,  16000,  5,  1,   48,  0,    1,    3,  128,  1 },
	{12288000,  48000,  1,  1,    1,  0,    1,    2,  128,  1 },
	{ 4096000,  16000,  1,  1,    4,  0,    1,    2,  128,  1 },
};

/*
 *****************************************************************************
 * Initializations
 *****************************************************************************
 */

/*
 * AIC31xx register cache
 * We are caching the registers here. Only caching Page0 and Page1. Will not
 * cache biquad and miniDSP registers.
 * There is no point in caching the reset register.
 * NOTE: In AIC31xx, there are 127 registers supported in both page0 and page1
 *       The following table contains the page0 and page1 registers values.
 */
static const u8 aic31xx_reg[AIC31XX_CACHEREGNUM] = {
	0x00, 0x00, 0x00, 0x00,	/* 0 *//*ADC registers start here */
	0x00, 0x11, 0x04, 0x00,	/* 4 */
	0x00, 0x00, 0x00, 0x00,	/* 8 */
	0x00, 0x00, 0x00, 0x00,	/* 12 */
	0x00, 0x00, 0x01, 0x01,	/* 16 */
	0x80, 0x80, 0x04, 0x00,	/* 20 */
	0x00, 0x00, 0x01, 0x00,	/* 24 */
	0x00, 0x02, 0x01, 0x00,	/* 28 */
	0x00, 0x10, 0x00, 0x00,	/* 32 */
	0x00, 0x00, 0x02, 0x00,	/* 36 */
	0x00, 0x00, 0x00, 0x00,	/* 40 */
	0x00, 0x00, 0x00, 0x00,	/* 44 */
	0x00, 0x00, 0x00, 0x00,	/* 48 */
	0x00, 0x12, 0x00, 0x00,	/* 52 */
	0x00, 0x00, 0x00, 0x44,	/* 56 */
	0x00, 0x01, 0x00, 0x00,	/* 60 */
	0x00, 0x00, 0x00, 0x00,	/* 64 */
	0x00, 0x00, 0x00, 0x00,	/* 68 */
	0x00, 0x00, 0x00, 0x00,	/* 72 */
	0x00, 0x00, 0x00, 0x00,	/* 76 */
	0x00, 0x00, 0x88, 0x00,	/* 80 */
	0x00, 0x00, 0x00, 0x00,	/* 84 */
	0x7F, 0x00, 0x00, 0x00,	/* 88 */
	0x00, 0x00, 0x00, 0x00,	/* 92 */
	0x7F, 0x00, 0x00, 0x00,	/* 96 */
	0x00, 0x00, 0x00, 0x00,	/* 100 */
	0x00, 0x00, 0x00, 0x00,	/* 104 */
	0x00, 0x00, 0x00, 0x00,	/* 108 */
	0x00, 0x00, 0x00, 0x00,	/* 112 */
	0x00, 0x00, 0x00, 0x00,	/* 116 */
	0x00, 0x00, 0x00, 0x00,	/* 120 */
	0x00, 0x00, 0x00, 0x00,	/* 124 - ADC PAGE0 Registers(127) ends here */
	0x00, 0x00, 0x00, 0x00,	/* 128, PAGE1-0 */
	0x00, 0x00, 0x00, 0x00,	/* 132, PAGE1-4 */
	0x00, 0x00, 0x00, 0x00,	/* 136, PAGE1-8 */
	0x00, 0x00, 0x00, 0x00,	/* 140, PAGE1-12 */
	0x00, 0x00, 0x00, 0x00,	/* 144, PAGE1-16 */
	0x00, 0x00, 0x00, 0x00,	/* 148, PAGE1-20 */
	0x00, 0x00, 0x00, 0x00,	/* 152, PAGE1-24 */
	0x00, 0x00, 0x00, 0x00,	/* 156, PAGE1-28 */
	0x00, 0x00, 0x00, 0x00,	/* 160, PAGE1-32 */
	0x00, 0x00, 0x00, 0x00,	/* 164, PAGE1-36 */
	0x00, 0x00, 0x00, 0x00,	/* 168, PAGE1-40 */
	0x00, 0x00, 0x00, 0x00,	/* 172, PAGE1-44 */
	0x00, 0x00, 0x00, 0x00,	/* 176, PAGE1-48 */
	0xFF, 0x00, 0x3F, 0xFF,	/* 180, PAGE1-52 */
	0x00, 0x3F, 0x00, 0x80,	/* 184, PAGE1-56 */
	0x80, 0x00, 0x00, 0x00,	/* 188, PAGE1-60 */
	0x00, 0x00, 0x00, 0x00,	/* 192, PAGE1-64 */
	0x00, 0x00, 0x00, 0x00,	/* 196, PAGE1-68 */
	0x00, 0x00, 0x00, 0x00,	/* 200, PAGE1-72 */
	0x00, 0x00, 0x00, 0x00,	/* 204, PAGE1-76 */
	0x00, 0x00, 0x00, 0x00,	/* 208, PAGE1-80 */
	0x00, 0x00, 0x00, 0x00,	/* 212, PAGE1-84 */
	0x00, 0x00, 0x00, 0x00,	/* 216, PAGE1-88 */
	0x00, 0x00, 0x00, 0x00,	/* 220, PAGE1-92 */
	0x00, 0x00, 0x00, 0x00,	/* 224, PAGE1-96 */
	0x00, 0x00, 0x00, 0x00,	/* 228, PAGE1-100 */
	0x00, 0x00, 0x00, 0x00,	/* 232, PAGE1-104 */
	0x00, 0x00, 0x00, 0x00,	/* 236, PAGE1-108 */
	0x00, 0x00, 0x00, 0x00,	/* 240, PAGE1-112 */
	0x00, 0x00, 0x00, 0x00,	/* 244, PAGE1-116 */
	0x00, 0x00, 0x00, 0x00,	/* 248, PAGE1-120 */
	0x00, 0x00, 0x00, 0x00,	/* 252, PAGE1-124 */
};

/*
 * aic31xx and adc31xx biquad settings
 * This structure should be loaded with biquad coefficients
 * for ADC's and AIC's as generated by the TI biquad coefficient tool
 * and as put into proper form with the biquad script
 */
static const struct aic31xx_configs biquad_settings[] = {
	/*
	 ************************
	 *** Capture Filters ****
	 ************************
	 * 20 ADC HPF Bessel
	 * Cleaner HPF without bump in 16kHz mode
	 *
	 *	Coefficient write to 3101-A ADC Left
	 *	Page change to 4
	 */
	{0x200e, 0x7f},		/* reg[4][14] = 127 */
	{0x200f, 0x22},		/* reg[4][15] = 34 */
	{0x2010, 0x80},		/* reg[4][16] = 128 */
	{0x2011, 0xde},		/* reg[4][17] = 222 */
	{0x2012, 0x7f},		/* reg[4][18] = 127 */
	{0x2013, 0x22},		/* reg[4][19] = 34 */
	{0x2014, 0x7f},		/* reg[4][20] = 127 */
	{0x2015, 0x21},		/* reg[4][21] = 33 */
	{0x2016, 0x81},		/* reg[4][22] = 129 */
	{0x2017, 0xba},		/* reg[4][23] = 186 */

	/*
	 * Coefficient write to 3101-A ADC Rght
	 * Page change to 4
	 */
	{0x204e, 0x7f},		/* reg[4][78] = 127 */
	{0x204f, 0x22},		/* reg[4][79] = 34 */
	{0x2050, 0x80},		/* reg[4][80] = 128 */
	{0x2051, 0xde},		/* reg[4][81] = 222 */
	{0x2052, 0x7f},		/* reg[4][82] = 127 */
	{0x2053, 0x22},		/* reg[4][83] = 34 */
	{0x2054, 0x7f},		/* reg[4][84] = 127 */
	{0x2055, 0x21},		/* reg[4][85] = 33 */
	{0x2056, 0x81},		/* reg[4][86] = 129 */
	{0x2057, 0xba},		/* reg[4][87] = 186 */
};

/* adc31xx Widget structure */
static const struct snd_soc_dapm_widget adc31xx_dapm_widgets[] = {

	/* Left Input Selection */
	SND_SOC_DAPM_MIXER("ADC Left Ip Select", SND_SOC_NOPM, 0, 0,
			   &adc_left_input_mixer_controls[0],
			   ARRAY_SIZE(adc_left_input_mixer_controls)),
	/* Right Input Select */
	SND_SOC_DAPM_MIXER("ADC Right Ip Select", SND_SOC_NOPM, 0, 0,
			   &adc_right_input_mixer_controls[0],
			   ARRAY_SIZE(adc_right_input_mixer_controls)),
	/* PGA selection */
	SND_SOC_DAPM_PGA("ADC Left PGA", ADC_LEFT_APGA_CTRL(0), 7, 1, NULL,
			 0),
	SND_SOC_DAPM_PGA("ADC Right PGA", ADC_RIGHT_APGA_CTRL(0), 7, 1, NULL,
			 0),

	/*Digital Microphone Input Control for Left/Right ADC */
	SND_SOC_DAPM_MIXER("ADC Left DMic Ip", SND_SOC_NOPM, 0, 0,
			   &adc_left_input_dmic_controls[0],
			   ARRAY_SIZE(adc_left_input_dmic_controls)),
	SND_SOC_DAPM_MIXER("ADC Right DMic Ip", SND_SOC_NOPM, 0, 0,
			   &adc_right_input_dmic_controls[0],
			   ARRAY_SIZE(adc_right_input_dmic_controls)),

	/* Left/Right ADC */
	SND_SOC_DAPM_ADC("ADC Left ADC", "Capture",
			 ADC_ADC_DIGITAL(0), 7, 0),
	SND_SOC_DAPM_ADC("ADC Right ADC", "Capture",
			 ADC_ADC_DIGITAL(0), 6, 0),

	/* Inputs */
	SND_SOC_DAPM_INPUT("ADC_IN1_L"),
	SND_SOC_DAPM_INPUT("ADC_IN1_R"),
	SND_SOC_DAPM_INPUT("ADC_IN2_L"),
	SND_SOC_DAPM_INPUT("ADC_IN2_R"),
	SND_SOC_DAPM_INPUT("ADC_IN3_L"),
	SND_SOC_DAPM_INPUT("ADC_IN3_R"),
	SND_SOC_DAPM_INPUT("ADC_DIF1_L"),
	SND_SOC_DAPM_INPUT("ADC_DIF2_L"),
	SND_SOC_DAPM_INPUT("ADC_DIF3_L"),
	SND_SOC_DAPM_INPUT("ADC_DIF1_R"),
	SND_SOC_DAPM_INPUT("ADC_DIF2_R"),
	SND_SOC_DAPM_INPUT("ADC_DIF3_R"),
	SND_SOC_DAPM_INPUT("ADC_DMic_L"),
	SND_SOC_DAPM_INPUT("ADC_DMic_R"),
};

/* DAPM Routing related array declaration for ADC */
static const struct snd_soc_dapm_route intercon[] = {

	/* Left input selection from switchs */
	{"ADC Left Ip Select", "ADC IN1_L switch", "ADC_IN1_L"},
	{"ADC Left Ip Select", "ADC IN2_L switch", "ADC_IN2_L"},
	{"ADC Left Ip Select", "ADC IN3_L switch", "ADC_IN3_L"},
	{"ADC Left Ip Select", "ADC DIF1_L switch", "ADC_DIF1_L"},
	{"ADC Left Ip Select", "ADC DIF2_L switch", "ADC_DIF2_L"},
	{"ADC Left Ip Select", "ADC DIF3_L switch", "ADC_DIF3_L"},
	{"ADC Left Ip Select", "ADC IN1_R switch", "ADC_IN1_R"},

	/* Left input selection to left PGA */
	{"ADC Left PGA", NULL, "ADC Left Ip Select"},

	/* Left PGA to left ADC */
	{"ADC Left ADC", NULL, "ADC Left PGA"},

	/* Right input selection from switchs */
	{"ADC Right Ip Select", "ADC IN1_R switch", "ADC_IN1_R"},
	{"ADC Right Ip Select", "ADC IN2_R switch", "ADC_IN2_R"},
	{"ADC Right Ip Select", "ADC IN3_R switch", "ADC_IN3_R"},
	{"ADC Right Ip Select", "ADC DIF1_R switch", "ADC_DIF1_R"},
	{"ADC Right Ip Select", "ADC DIF2_R switch", "ADC_DIF2_R"},
	{"ADC Right Ip Select", "ADC DIF3_R switch", "ADC_DIF3_R"},
	{"ADC Right Ip Select", "ADC IN1_L switch", "ADC_IN1_L"},

	/* Right input selection to right PGA */
	{"ADC Right PGA", NULL, "ADC Right Ip Select"},

	/* Right PGA to right ADC */
	{"ADC Right ADC", NULL, "ADC Right PGA"},

	/* Left DMic Input selection from switch */
	{"ADC Left DMic Ip", "ADC Left ADC switch", "ADC_DMic_L"},

	/* Left DMic to left ADC */
	{"ADC Left ADC", NULL, "ADC Left DMic Ip"},

	/* Right DMic Input selection from switch */
	{"ADC Right DMic Ip", "ADC Right ADC switch", "ADC_DMic_R"},

	/* Right DMic to right ADC */
	{"ADC Right ADC", NULL, "ADC Right DMic Ip"},
};


static void aic31xx_apply_tuning(struct snd_soc_codec *codec)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(biquad_settings); i++) {
		u32 offset = biquad_settings[i].reg_offset;
		u8 val = biquad_settings[i].reg_val;

		snd_soc_write(codec, offset, val);
	}

	/* Set the signal processing block (PRB) modes */
	snd_soc_write(codec, ADC_PRB_SELECT(0), 0x1);
}

/*
 *----------------------------------------------------------------------------
 * Function : adc31xx_change_page
 * Purpose  : This function is to switch between page 0 and page 1.
 *
 *----------------------------------------------------------------------------
 */
static int adc31xx_change_page(unsigned int device, struct snd_soc_codec *codec,
				   u8 new_page)
{
	struct aic31xx_priv *adc31xx = snd_soc_codec_get_drvdata(codec);

	u8 data[2];

	data[0] = 0x0;
	data[1] = new_page;

	if (i2c_master_send(adc31xx->adc_control_data, data, 2) != 2) {
		dev_err(codec->dev, "adc31xx_change_page %d: I2C Wrte Error\n",
			device);
		return -1;
	}
	adc31xx->adc_page_no = new_page;
	return 0;
}

/*
 *----------------------------------------------------------------------------
 * Function : aic31xx_write_reg_cache
 * Purpose  : This function is to write aic31xx register cache
 *----------------------------------------------------------------------------
 */
static inline void aic31xx_write_reg_cache(struct snd_soc_codec *codec,
		u8 device, u8 page, u16 reg, u8 value)
{
	u8 *cache = codec->reg_cache;
	int offset;

	offset = device * ADC3101_CACHEREGNUM;

	if (page == 1)
		offset += 128;

	if (offset + reg >= AIC31XX_CACHEREGNUM)
		return;

	dev_dbg(codec->dev, "(%d) wrote %#x to %#x (%d) cache offset %d\n",
		device, value, reg, reg, offset);

	cache[offset + reg] = value;
}

/*
 *----------------------------------------------------------------------------
 * Function : aic31xx_read_reg_cache
 * Purpose  : This function is to read the register cache
 *
 *----------------------------------------------------------------------------
 */
static unsigned int aic31xx_read_reg_cache(struct snd_soc_codec *codec,
					   unsigned int reg)
{
	u8 *cache = codec->reg_cache;
	u16 device, page, reg_no;
	int offset;

	page = (reg & 0x3f800) >> 11;
	device = (reg & 0x700) >> 8;
	reg_no = reg & 0x7f;

	if (page > 1) {
		dev_warn(codec->dev, "unable to read register: page:%u, reg:%u\n",
			 page, reg_no);
		return -EINVAL;
	}

	offset = device * ADC3101_CACHEREGNUM;

	if (page == 1)
		offset += 128;

	if (offset + reg_no >= AIC31XX_CACHEREGNUM) {
		dev_warn(codec->dev, "unable to read register: page:%u, reg:%u\n",
			 page, reg_no);
		return -EINVAL;
	}

	dev_dbg(codec->dev, "(%d) read %#x from %#x (%d) cache offset %d\n",
		device, cache[offset + reg_no], reg_no, reg_no, offset);

	return cache[offset + reg_no];
}

/*
 *----------------------------------------------------------------------------
 * Function : aic31xx_write
 * Purpose  : This function is to write to the aic31xx register space.
 *----------------------------------------------------------------------------
 */
static int aic31xx_write(struct snd_soc_codec *codec, unsigned int reg,
			 unsigned int value)
{
	int ret = 0;
	u8 data[2];
	u16 page;
	u16 device;
	unsigned int reg_no;
	struct aic31xx_priv *aic31xx = snd_soc_codec_get_drvdata(codec);
	struct i2c_client *i2cdev;

	if (!aic31xx)
		return -ENODEV;

	page = (reg & 0x3f800) >> 11;
	/* bit7 is zero while using MAKE_REG */
	/* bit7 is used by soc-cache to store page */
	if (reg & 0x80)
		page = 1;
	device = (reg & 0x700) >> 8;
	reg_no = reg & 0x7f;

	dev_dbg(codec->dev, "AIC Write dev %#x page %d reg %#x val %#x\n",
		device, page, reg_no, value);

	i2cdev = aic31xx->adc_control_data;
	if (!i2cdev) {
		dev_err(codec->dev,
			"Error: AIC Write dev %#x page %d reg %#x val %#x (no i2c device)\n",
			device, page, reg_no, value);
		return -ENODEV;
	}

	mutex_lock(&aic31xx->codecMutex);

	if (aic31xx->adc_page_no != page)
		adc31xx_change_page(device, codec, page);

	/*
	 * data is
	 *   D15..D8 register offset
	 *   D7...D0 register data
	 */
	data[0] = reg_no;
	data[1] = value;

	if (i2c_master_send(i2cdev, data, 2) != 2) {
		dev_err(codec->dev, "Error in i2c write in i2c dev: %x\n",
			device);

		ret = -EIO;
	} else if ((page < 2) && !((page == 0) && (reg == 1))) {
		/* Shadow the first two pages only */
		aic31xx_write_reg_cache(codec, device, page, reg_no, value);
	}

	mutex_unlock(&aic31xx->codecMutex);

	return ret;
}

/*
 * aic31xx_add_widgets
 *
 * adds all the ASoC Widgets identified by aic31xx_snd_controls array. This
 * routine will be invoked * during the Audio Driver Initialization.
 */
static int aic31xx_add_widgets(struct snd_soc_codec *codec)
{
	struct snd_soc_dapm_context *dapm = snd_soc_codec_get_dapm(codec);

	dev_info(codec->dev, "%s:-\n", __func__);

	snd_soc_dapm_new_controls(dapm, adc31xx_dapm_widgets,
				  ARRAY_SIZE(adc31xx_dapm_widgets));

	/* set up audio path interconnects */
	snd_soc_dapm_add_routes(dapm, intercon,
				ARRAY_SIZE(intercon));

	dev_info(codec->dev, "%s:-\n", __func__);
	return 0;
}

static void tlv320aic3101_sw_reset(struct snd_soc_codec *codec)
{
	/* # Software Reset */
	snd_soc_write(codec, ADC_RESET(0), 0x1);

	mdelay(20);
}

static int  aic31xx_dai_set_bclk_ratio(struct snd_soc_dai *dai,
		unsigned int ratio)
{
	struct snd_soc_codec *codec = dai->codec;
	struct aic31xx_priv *aic31xx = snd_soc_codec_get_drvdata(codec);

	dev_info(codec->dev, "%s: bclk_ratio = %d\n", __func__, ratio);
	aic31xx->bclk_ratio = ratio;

	return 0;
}

static void tlv320aic3101_save_settings(struct snd_soc_codec *codec)
{
	/* Save left and right ADC PGA input selection */
	pga1_input_sel_l = snd_soc_read(codec, ADC_LEFT_PGA_SEL_1(0));
	pga1_input_sel_r = snd_soc_read(codec, ADC_RIGHT_PGA_SEL_1(0));
	pga2_input_sel_l = snd_soc_read(codec, ADC_LEFT_PGA_SEL_2(0));
	pga2_input_sel_r = snd_soc_read(codec, ADC_RIGHT_PGA_SEL_2(0));

	/* Save PGA gain */
	mic_pga_l = snd_soc_read(codec, ADC_LEFT_APGA_CTRL(0));
	mic_pga_r = snd_soc_read(codec, ADC_RIGHT_APGA_CTRL(0));

	/* Save Dither Control value*/
	 dither_ctr = snd_soc_read(codec, ADC_DITHER_CTRL(0));
}

static void tlv320aic3101_adc_cfg(struct snd_soc_codec *codec)
{
	/* Setup left and right ADC PGA input selection */
	snd_soc_write(codec, ADC_LEFT_PGA_SEL_1(0), pga1_input_sel_l);
	snd_soc_write(codec, ADC_RIGHT_PGA_SEL_1(0), pga1_input_sel_r);
	snd_soc_write(codec, ADC_LEFT_PGA_SEL_2(0), pga2_input_sel_l);
	snd_soc_write(codec, ADC_RIGHT_PGA_SEL_2(0), pga2_input_sel_r);

	/* Setup PGA gain */
	snd_soc_write(codec, ADC_LEFT_APGA_CTRL(0), mic_pga_l);
	snd_soc_write(codec, ADC_RIGHT_APGA_CTRL(0), mic_pga_r);

	/* Apply Dither */
	snd_soc_write(codec, ADC_DITHER_CTRL(0), dither_ctr);

	/* Unmute ADC channels and set fine gain */
	snd_soc_write(codec, ADC_ADC_FGA(0), 0x00);
}

static void  aic31xx_enable_output(struct work_struct *work)
{
	struct aic31xx_priv *aic31xx = container_of(work,
					struct aic31xx_priv, nadc_enable_work);

	pr_info("%s:\n", __func__);

	snd_soc_update_bits(aic31xx->codec, ADC_ADC_NADC(0),
		ADC_ENABLE_NADC, ADC_ENABLE_NADC);

	/* Required delay per TI document */
	mdelay(100);

	/* # Turn Douts back on */
	/* DOUT: Primary Output Enable, bus keeper disabled */
	snd_soc_write(aic31xx->codec, ADC_DOUT_CTRL(0), 0x12);
}

/*
 * This function is to set the hardware parameters for aic31xx.  The
 * functions set the sample rate and audio serial data word length.
 */
static int aic31xx_hw_params(struct snd_pcm_substream *substream,
				 struct snd_pcm_hw_params *params,
				 struct snd_soc_dai *dai)
{
	struct snd_soc_codec *codec = dai->codec;
	struct aic31xx_priv *aic31xx = snd_soc_codec_get_drvdata(codec);
	u8 data = 0;

	dev_info(codec->dev, "%s: ##- Data length: %x\n", __func__,
		params_format(params));

	/* DOUT disable: bus keeper disabled */
	snd_soc_write(codec, ADC_DOUT_CTRL(0), 0x10);

	switch (params_format(params)) {
	case SNDRV_PCM_FORMAT_S16_LE:
		break;
	case SNDRV_PCM_FORMAT_S20_3LE:
		data |= (AIC31XX_WORD_LEN_20BITS <<
				AIC31XX_IFACE1_DATALEN_SHIFT);
		break;
	case SNDRV_PCM_FORMAT_S24_LE:
	case SNDRV_PCM_FORMAT_S24_3LE:
		data |= (AIC31XX_WORD_LEN_24BITS <<
				AIC31XX_IFACE1_DATALEN_SHIFT);
		break;
	case SNDRV_PCM_FORMAT_S32_LE:
		data |= (AIC31XX_WORD_LEN_32BITS <<
				AIC31XX_IFACE1_DATALEN_SHIFT);
		break;
	}

	snd_soc_update_bits(codec, ADC_INTERFACE_CTRL_1(0),
				AIC31XX_IFACE1_DATALEN_MASK, data);
	/* Power-up Left ADC and Right ADC */
	snd_soc_write(codec, ADC_ADC_DIGITAL(0), 0XC2);

	/* Apply gains and unmute */
	tlv320aic3101_adc_cfg(codec);

	aic31xx->codec = codec;
	aic31xx->enable_wq = alloc_workqueue("adc3101_enable_wq",
				WQ_MEM_RECLAIM, 0);
	if (aic31xx->enable_wq == NULL) {
		pr_err("%s:Couldn't alloc_workqueue\n", __func__);
		return -ENOMEM;
	}

	INIT_WORK(&(aic31xx->nadc_enable_work), aic31xx_enable_output);

	dev_info(codec->dev, "%s:-\n", __func__);

	return 0;
}

/*
 * aic31xx_dai_set_fmt
 *
 * This function is to set the DAI format.
 * Note that if the first ADC is used as master, and the others as slaves,
 * please call set_pll() before set_fmt().
 */
static int aic31xx_dai_set_fmt(struct snd_soc_dai *codec_dai,
		unsigned int fmt)
{
	struct snd_soc_codec *codec = codec_dai->codec;
	struct aic31xx_priv *aic31xx = snd_soc_codec_get_drvdata(codec);
	u8 iface_reg1 = 0;
	u8 iface_reg2 = AIC31XX_ADC2BCLK; /* Default value */
	u8 dsp_a_val = 0;

	dev_info(codec->dev, "%s:+ %x\n", __func__, fmt);

	/* set master/slave audio interface */
	switch (fmt & SND_SOC_DAIFMT_MASTER_MASK) {
	case SND_SOC_DAIFMT_CBM_CFM:
		iface_reg1 = AIC31XX_BCLK_MASTER | AIC31XX_WCLK_MASTER;
		break;
	case SND_SOC_DAIFMT_CBS_CFS:
		iface_reg1 &= ~(AIC31XX_BCLK_MASTER | AIC31XX_WCLK_MASTER);
		break;
	case SND_SOC_DAIFMT_CBS_CFM:
		iface_reg1 = AIC31XX_BCLK_MASTER;
		iface_reg1 &= ~(AIC31XX_WCLK_MASTER);
		break;
	default:
		dev_alert(codec->dev, "Invalid DAI master/slave interface\n");
		return -EINVAL;
	}
	/* interface format */
	switch (fmt & SND_SOC_DAIFMT_FORMAT_MASK) {
	case SND_SOC_DAIFMT_I2S:
		iface_reg1 |= (AIC31XX_3STATES << AIC31XX_IFACE1_3STATES_SHIFT);
		break;
	case SND_SOC_DAIFMT_DSP_A:
		dsp_a_val = 0x1;
	case SND_SOC_DAIFMT_DSP_B:
		switch (fmt & SND_SOC_DAIFMT_INV_MASK) {
		case SND_SOC_DAIFMT_NB_NF:
			break;
		case SND_SOC_DAIFMT_IB_NF:
			iface_reg2 |= AIC31XX_BCLKINV_MASK;
			break;
		default:
			return -EINVAL;
		}
		iface_reg1 |= (AIC31XX_DSP_MODE <<
				AIC31XX_IFACE1_DATATYPE_SHIFT);
		iface_reg1 |= (AIC31XX_3STATES <<
				AIC31XX_IFACE1_3STATES_SHIFT);
		break;
	case SND_SOC_DAIFMT_RIGHT_J:
		iface_reg1 |= (AIC31XX_RIGHT_JUSTIFIED_MODE <<
				AIC31XX_IFACE1_DATATYPE_SHIFT);
		break;
	case SND_SOC_DAIFMT_LEFT_J:
		iface_reg1 |= (AIC31XX_LEFT_JUSTIFIED_MODE <<
				AIC31XX_IFACE1_DATATYPE_SHIFT);
		iface_reg1 |= (AIC31XX_3STATES <<
				AIC31XX_IFACE1_3STATES_SHIFT);
		break;
	default:
		dev_alert(codec->dev, "Invalid DAI interface format\n");
		return -EINVAL;
	}

	aic31xx->fmt = fmt;

	/* Store 1 bclk offset for Ch_OffSet_1 */
	aic31xx->dsp_a_val = dsp_a_val;

	/* Inverted BCLK flag */
	snd_soc_write(codec, ADC_INTERFACE_CTRL_2(0), iface_reg2);
	if (iface_reg1 & AIC31XX_BCLK_MASTER) {
		/* Set Format and Master mode */
		snd_soc_write(codec, ADC_INTERFACE_CTRL_1(0),
			iface_reg1);
		/* Enable BCLK and WCLK out when the codec is powered down */
		snd_soc_write(codec, ADC_INTERFACE_CTRL_2(0), iface_reg2);
	} else {
		/* Only 1st codec can be master */
		snd_soc_write(codec, ADC_INTERFACE_CTRL_1(0),
		iface_reg1 & (~(AIC31XX_BCLK_MASTER | AIC31XX_WCLK_MASTER)));
	}

	dev_info(codec->dev, "%s:- iface_reg1=%x\n", __func__, iface_reg1);

	return 0;
}


/*
 * aic31xx_dai_set_pll
 *
 * This function is invoked as part of the PLL call-back
 * handler from the ALSA layer.
 */
static int aic31xx_dai_set_pll(struct snd_soc_dai *dai,
		int pll_id, int source, unsigned int freq_in,
		unsigned int freq_out)
{
	struct snd_soc_codec *codec = dai->codec;
	struct aic31xx_priv *aic31xx = snd_soc_codec_get_drvdata(codec);
	const struct adc31xx_rate_divs *divs;
	size_t divs_len;
	u8 clk_mux, pll_enab = 0;
	int i = 0, j = 0, bclk_out = 0;

	dev_dbg(codec->dev, " %s+:\n", __func__);

	switch (source) {
	case AIC3101_PLL_ADC_FS_CLKIN_PLL_MCLK:
		clk_mux = (AIC31XX_PLL_CLKIN_MCLK << AIC31XX_PLL_CLKIN_SHIFT) |
			(AIC31XX_CODEC_CLKIN_PLL << AIC31XX_CODEC_CLKIN_SHIFT);
		divs = aic31xx_divs_pll;
		divs_len = ARRAY_SIZE(aic31xx_divs_pll);
		pll_enab = ADC_PLL_POWER_UP;
		break;
	case AIC3101_PLL_ADC_FS_CLKIN_PLL_BCLK:
		clk_mux = (AIC31XX_PLL_CLKIN_BCLK << AIC31XX_PLL_CLKIN_SHIFT) |
			(AIC31XX_CODEC_CLKIN_PLL << AIC31XX_CODEC_CLKIN_SHIFT);
		divs = aic31xx_divs_pll;
		divs_len = ARRAY_SIZE(aic31xx_divs_pll);
		pll_enab = ADC_PLL_POWER_UP;
		break;
	case AIC3101_PLL_ADC_FS_CLKIN_MCLK:
		clk_mux = (AIC31XX_PLL_CLKIN_MCLK << AIC31XX_PLL_CLKIN_SHIFT) |
			(AIC31XX_CODEC_CLKIN_MCLK << AIC31XX_CODEC_CLKIN_SHIFT);
		divs = aic31xx_divs_pll;
		divs_len = ARRAY_SIZE(aic31xx_divs_pll);
		break;
	case AIC3101_PLL_ADC_FS_CLKIN_BCLK:
		clk_mux = (AIC31XX_PLL_CLKIN_BCLK << AIC31XX_PLL_CLKIN_SHIFT) |
			(AIC31XX_CODEC_CLKIN_BCLK << AIC31XX_CODEC_CLKIN_SHIFT);
		divs = aic31xx_divs_bclk;
		divs_len = ARRAY_SIZE(aic31xx_divs_bclk);
		break;
	case AIC3101_ADC_FS_CLKIN_BCLK:
		clk_mux = AIC31XX_CODEC_CLKIN_BCLK;
		divs = aic31xx_divs_bclk;
		divs_len = ARRAY_SIZE(aic31xx_divs_bclk);
		break;
	default:
		dev_err(codec->dev, "source %d not supported\n", source);
		return -EINVAL;
	}

	dev_info(codec->dev, "aic31xx: dai_set_pll mux=0x%x in=%d out=%d\n",
		clk_mux, freq_in, freq_out);

	for (i = 0; i < divs_len; i++) {
		if ((divs[i].rate == freq_out)
			&& (divs[i].mclk == freq_in)) {
			break;
		}
	}

	if (i == divs_len) {
		dev_err(codec->dev, "sampling rate not supported\n");
		return -EINVAL;
	}

	aic31xx->freq_in = freq_in;
	aic31xx->freq_out = freq_out;
	divs = &divs[i];

	dev_info(codec->dev, "aic31xx: i=%d clk_mux=%X\n", i, clk_mux);

	/* Backup gains and mode settings before reset */
	tlv320aic3101_save_settings(codec);

	/* Reset ADCs */
	tlv320aic3101_sw_reset(codec);

	/*turn off pll and m/n dividers on adc3101*/
	snd_soc_write(codec, ADC_PLL_PROG_PR(0), 0x11);
	snd_soc_write(codec, ADC_ADC_NADC(0), 0x01);
	snd_soc_write(codec, ADC_ADC_MADC(0), 0x01);
	snd_soc_write(codec, ADC_BCLK_N_DIV(0), 0X01);

	snd_soc_write(codec, ADC_CLKGEN_MUX(0), clk_mux);

	snd_soc_write(codec, ADC_ADC_AOSR(0), divs->aosr & 0xff);

	snd_soc_write(codec, ADC_PLL_PROG_PR(0),
		pll_enab | (divs->pll_p & 0x7) << ADC_PLLP_SHIFT | divs->pll_r);
	snd_soc_write(codec, ADC_PLL_PROG_J(0), divs->pll_j & ADC_PLLJ_MASK);
	snd_soc_write(codec, ADC_PLL_PROG_D_MSB(0),
		(divs->pll_d >> 8) & ADC_PLLD_MSB_MASK);
	snd_soc_write(codec, ADC_PLL_PROG_D_LSB(0),
		divs->pll_d & ADC_PLLD_LSB_MASK);

	/* NADC divider value */
	if (aic31xx->fmt & SND_SOC_DAIFMT_CBM_CFM ||
		(aic31xx->fmt & SND_SOC_DAIFMT_CBS_CFS))  {
		/*  Do not turn on for one Master or All Slave codec mode */
		snd_soc_write(codec, ADC_ADC_NADC(0),
			(divs->nadc & ADC_NADC_MASK));

	} else {
		/* NADC divider value and turn on */
		snd_soc_write(codec, ADC_ADC_NADC(0),
			ADC_ENABLE_NADC | (divs->nadc & ADC_NADC_MASK));
	}

	/* MADC divider value */
	snd_soc_write(codec, ADC_ADC_MADC(0),
			ADC_ENABLE_MADC | (divs->madc & ADC_NADC_MASK));

	mdelay(15);

	if (aic31xx->fmt & SND_SOC_DAIFMT_CBM_CFM) {
		if (pll_id == AIC3101_PLL_BCLK) {
			snd_soc_write(codec, ADC_BCLK_N_DIV(0),
				divs->bdiv_n|AIC31XX_BCLK_N_POWER_MASK);
		}
		if (aic31xx->bclk_ratio <= 0) {
			dev_err(codec->dev, "bclk_ratio (%d) not set\n",
				aic31xx->bclk_ratio);
			return -EINVAL;
		}
		/* Calcualte the BCLK out of the first codec */
		bclk_out = freq_out * aic31xx->bclk_ratio;
		divs = NULL;

		dev_info(codec->dev, "%s: InFreq %d bclk_out=%d lk_mux=%x\n",
			__func__, aic31xx->freq_in, bclk_out, clk_mux);

		/* Find the settings of the slave codecs using bclk */
		for (j = 0; j < ARRAY_SIZE(aic31xx_divs_bclk); j++) {
			if ((aic31xx_divs_bclk[j].rate == aic31xx->freq_out)
				&& (aic31xx_divs_bclk[j].mclk == bclk_out)) {
				divs = &aic31xx_divs_bclk[j];
				clk_mux = AIC31XX_CODEC_CLKIN_PLL |
			(AIC31XX_PLL_CLKIN_BCLK << AIC31XX_PLL_CLKIN_SHIFT);

				/* Enable PLL if coefficients are set */
				if ((divs->pll_p != 1 || divs->pll_r != 1 ||
					divs->pll_j != 4 || divs->pll_d))
					pll_enab = ADC_PLL_POWER_UP;
				break;
			}
		}

		if (j == ARRAY_SIZE(aic31xx_divs_bclk)) {
			dev_err(codec->dev, "No matching bclk\n");
			return -EINVAL;
		}
	}

	/* Program DSP */
	aic31xx_apply_tuning(codec);

	dev_info(codec->dev, "%s-: DAI ID %d PLL_ID %d InFreq %d OutFreq %d j %d\n",
		__func__, dai->id, pll_id, freq_in, freq_out, j);

	return 0;
}


/*
 * aic31xx_set_sysclk - This function is called from machine driver to switch
 *			clock source based on DAPM Event
 */
static int aic31xx_set_sysclk(struct snd_soc_codec *codec,
		int clk_id, int source, unsigned int freq, int dir)
{
	struct aic31xx_priv *aic31xx = snd_soc_codec_get_drvdata(codec);

	dev_info(codec->dev, " %s: %d\n", __func__, freq);

	switch (freq) {
	case AIC31XX_FREQ_4800000:
	case AIC31XX_FREQ_9600000:
	case AIC31XX_FREQ_12000000:
	case AIC31XX_FREQ_19200000:
	case AIC31XX_FREQ_24000000:
	case AIC31XX_FREQ_24576000:
	case AIC31XX_FREQ_26000000:
	case AIC31XX_FREQ_38400000:
	case AIC31XX_FREQ_4096000:
	case AIC31XX_FREQ_2048000:
	case AIC31XX_FREQ_6144000:
	case AIC31XX_FREQ_12288000:
		aic31xx->clkid = clk_id;
		aic31xx->clksrc = source;
		aic31xx->sysclk = freq;
		return 0;
	default:
		dev_err(codec->dev, "Invalid frequency to set DAI system clock\n");
		return -EINVAL;
	}
}

/*
 * aic31xx_set_bias_level - This function is to get triggered when dapm
 * events occurs.
 */
static int aic31xx_set_bias_level(struct snd_soc_codec *codec,
				  enum snd_soc_bias_level level)
{
	int ret = 0;

	dev_dbg(codec->dev, "%s: %d\n", __func__, level);

	switch (level) {
	case SND_SOC_BIAS_ON:
		snd_soc_write(codec, ADC_MICBIAS_CTRL(0),
			AIC3X_MICBIAS_2_5V << 5 | AIC3X_MICBIAS_2_5V << 3);
		break;

	case SND_SOC_BIAS_OFF:
		snd_soc_write(codec, ADC_MICBIAS_CTRL(0), 0);
		break;

	case SND_SOC_BIAS_PREPARE:
	case SND_SOC_BIAS_STANDBY:
		break;
	default:
		dev_err(codec->dev, "%s: Invalid bias level=%d\n",
			__func__, level);
		ret =  -EINVAL;
	}

	/*codec->dapm.bias_level = level;*/

	return ret;
}

/*
 * aic31xx_trigger - This function enables ADC Clocking and output
 * Do not add sleep or mutex here.
 */
static int aic31xx_trigger(struct snd_pcm_substream *substream, int cmd,
			struct snd_soc_dai *dai)
{
	struct snd_soc_codec *codec = dai->codec;
	struct aic31xx_priv *aic31xx = snd_soc_codec_get_drvdata(codec);

	dev_info(codec->dev, "%s: command=%d\n", __func__, cmd);
	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
	case SNDRV_PCM_TRIGGER_RESUME:
		queue_work(aic31xx->enable_wq, &(aic31xx->nadc_enable_work));
		break;

	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
		/* Need this to not fall to default */
		break;

	default:
		dev_err(codec->dev, "%s: Invalid command = %d\n",
			__func__, cmd);
		return -EINVAL;
	}

	return 0;
}

/*
 * aic31xx_hw_free - This function destroys nadc enable work queue
 */
static int aic31xx_hw_free(struct snd_pcm_substream *substream,
			struct snd_soc_dai *dai)
{
	struct snd_soc_codec *codec = dai->codec;
	struct aic31xx_priv *aic31xx = snd_soc_codec_get_drvdata(codec);

	dev_info(codec->dev, "%s: wq=%p\n", __func__, aic31xx->enable_wq);
	if (aic31xx->enable_wq) {
		destroy_workqueue(aic31xx->enable_wq);
		aic31xx->enable_wq = NULL;
	}

	return 0;
}

static int aic31xx_suspend(struct snd_soc_codec *codec)
{
	dev_dbg(codec->dev, "%s: Entered\n", __func__);

	aic31xx_set_bias_level(codec, SND_SOC_BIAS_OFF);
	dev_dbg(codec->dev, "%s: Exiting\n", __func__);
	return 0;
}

static int aic31xx_resume(struct snd_soc_codec *codec)
{
	dev_dbg(codec->dev, "%s\n", __func__);

	return 0;
}

/*
 *----------------------------------------------------------------------------
 * Function : tlv320aic3101_init
 * Purpose  : This function is to initialise the AIC31xx driver
 *            register the mixer and dsp interfaces with the kernel.
 *
 *----------------------------------------------------------------------------
 */
static int tlv320aic3101_init(struct snd_soc_codec *codec)
{
	struct aic31xx_priv *aic31xx = snd_soc_codec_get_drvdata(codec);
	int ret = 0;

	dev_info(codec->dev, "%s+\n", __func__);

	/* Initilaize with default values */
	pga1_input_sel_l = DIFF_MIC_INPUT_0db;
	pga1_input_sel_r = DIFF_MIC_INPUT_0db;
	pga2_input_sel_l = DEFAULT_PGA_INPUT_SEL;
	pga2_input_sel_r = DEFAULT_PGA_INPUT_SEL;
	mic_pga_l = MIC_PGA_GAIN_L;
	mic_pga_r = MIC_PGA_GAIN_R;
	dither_ctr = 0;

	tlv320aic3101_sw_reset(codec);

	aic31xx_add_widgets(codec);

	/* Switch on master clock */
	if (aic31xx->mclk) {
		ret = clk_prepare_enable(aic31xx->mclk);
		if (ret) {
			dev_err(codec->dev, "Failed to enable master clock\n");
			return ret;
		}
	}

	aic31xx_set_bias_level(codec, SND_SOC_BIAS_OFF);
	/*codec->dapm.idle_bias_off = true;*/

	dev_info(codec->dev, "%s-\n", __func__);
	return ret;
}

static void aic31xx_shutdown(struct snd_pcm_substream *substream,
			struct snd_soc_dai *dai)
{
}

/*
 * Codec probe function, called upon codec registration
 *
 */

static int aic31xx_codec_probe(struct snd_soc_codec *codec)
{
	int ret = 0;
	struct aic31xx_priv *aic31xx;

	aic31xx = snd_soc_codec_get_drvdata(codec);

	codec->control_data = aic31xx->adc_control_data;

	tlv320aic3101_init(codec);

	return ret;
}

/*
 * Remove aic31xx soc device
 */
static int aic31xx_codec_remove(struct snd_soc_codec *codec)
{
	struct aic31xx_priv *aic31xx = snd_soc_codec_get_drvdata(codec);

	dev_info(codec->dev, "%s\n", __func__);

	/* Switch off master clock */
	if (aic31xx->mclk)
		clk_disable_unprepare(aic31xx->mclk);

	return 0;
}

static struct snd_soc_codec_driver soc_codec_driver_aic31xx = {
	.probe			= aic31xx_codec_probe,
	.remove			= aic31xx_codec_remove,
	.suspend		= aic31xx_suspend,
	.resume			= aic31xx_resume,
	.set_bias_level		= aic31xx_set_bias_level,
	.read			= aic31xx_read_reg_cache,
	.write			= aic31xx_write,
	.reg_cache_size		= ARRAY_SIZE(aic31xx_reg),
	.reg_word_size		= sizeof(u8),
	.reg_cache_default	= aic31xx_reg,
	.set_sysclk		= aic31xx_set_sysclk,
		.component_driver = {
			.controls		= aic31xx_snd_controls,
			.num_controls	= ARRAY_SIZE(aic31xx_snd_controls),
		},
};

/*
 *----------------------------------------------------------------------------
 * @struct  snd_soc_codec_dai |
 *		It is SoC Codec DAI structure which has DAI capabilities viz.,
 *		playback and capture, DAI runtime information viz. state of DAI
 *		and pop wait state, and DAI private data.
 *		The AIC31xx rates ranges from 8k to 192k
 *		The PCM bit format supported are 16, 20, 24 and 32 bits
 *----------------------------------------------------------------------------
 */

/*
 * DAI ops
 */

static struct snd_soc_dai_ops aic31xx_dai_ops = {
	.hw_params	= aic31xx_hw_params,
	.hw_free    = aic31xx_hw_free,
	.set_pll	= aic31xx_dai_set_pll,
	.set_fmt	= aic31xx_dai_set_fmt,
	.set_bclk_ratio = aic31xx_dai_set_bclk_ratio,
	.shutdown	= aic31xx_shutdown,
	.trigger    = aic31xx_trigger,
};

static struct snd_soc_dai_driver tlv320aic3101_dai_driver[] = {
{
	.name = "tlv320adc3100-codec",
	.capture = {
		.stream_name	= "Capture",
		.channels_min	= 1,
		.channels_max	= 2,
		.rates		= AIC31XX_RATES,
		.formats	= AIC31XX_FORMATS,
	},
	.ops = &aic31xx_dai_ops,
}
};

static int aic31xx_i2c_probe(struct i2c_client *pdev,
				 const struct i2c_device_id *id)
{
	int ret = 0;
	struct aic31xx_priv *aic31xx;
	int enable_gpio;
	int master_mode = 0;

	static struct aic31xx_priv *aic31xx_global;

	dev_info(&pdev->dev, "TLV320ADC3100 Audio Codec %s\n", AIC31XX_VERSION);

	aic31xx = kzalloc(sizeof(struct aic31xx_priv), GFP_KERNEL);
	if (aic31xx == NULL)
		return -ENOMEM;

	i2c_set_clientdata(pdev, aic31xx);
	aic31xx_global = aic31xx;
	aic31xx->adc_control_data = pdev;

	mutex_init(&aic31xx->codecMutex);

	ret = snd_soc_register_codec(&pdev->dev,
					 &soc_codec_driver_aic31xx,
					 tlv320aic3101_dai_driver,
					 ARRAY_SIZE
					 (tlv320aic3101_dai_driver));
	if (ret)
		dev_err(&pdev->dev,
			"codec: %s : snd_soc_register_codec failed\n",
			__func__);

	/* Setup default clk config - TODO do in machine driver */
	aic31xx->clkid = AIC3101_PLL_ADC_FS;
	aic31xx->clksrc = AIC3101_PLL_ADC_FS_CLKIN_PLL_MCLK;
	aic31xx->sysclk = AIC31XX_FREQ_12288000;

	aic31xx->mclk = devm_clk_get(&pdev->dev, "mclk");
	if (IS_ERR(aic31xx->mclk)) {
		dev_err(&pdev->dev, "%s: Failed getting mclk\n",
		__func__);
		aic31xx->mclk = NULL;
	}

	if (of_property_read_u32(pdev->dev.of_node, "master-mode",
				&master_mode))
		master_mode = 0;

	if (master_mode) {
		dev_info(&pdev->dev, "adc3100: %s: Master Mode\n",
		__func__);
		aic31xx->fmt = SND_SOC_DAIFMT_CBM_CFM;
	} else {
		dev_info(&pdev->dev, "adc3100: %s: Slave Mode\n",
		__func__);
		aic31xx->fmt = SND_SOC_DAIFMT_CBS_CFS;
	}

	enable_gpio = of_get_named_gpio(pdev->dev.of_node, "enable-gpio", 0);
	if (enable_gpio < 0) {
		dev_err(&pdev->dev, "Failed to get enable gpio from device tree!\n");
		return -EINVAL;
	}

	ret = devm_gpio_request_one(&pdev->dev, enable_gpio,
			0, "adc3100_enable");
	if (ret < 0) {
		dev_err(&pdev->dev, "Failed to request enable gpio! %d\n", ret);
		return -EINVAL;
	}

	aic31xx->enable_gpiod = gpio_to_desc(enable_gpio);

	/* Reset ADC */
	ret = gpiod_direction_output(aic31xx->enable_gpiod, 0);
	if (ret < 0) {
		dev_err(&pdev->dev,
			"could not set gpio(%d) to 0 (err=%d)\n",
			enable_gpio, ret);
		return -EINVAL;
	}
	/* Hold it down for required time */
	mdelay(RESET_LINE_DELAY);
	ret = gpiod_direction_output(aic31xx->enable_gpiod, 1);
	if (ret < 0) {
		dev_err(&pdev->dev,
			"could not set gpio(%d) to 1 (err=%d)\n",
			enable_gpio, ret);
		return -EINVAL;
	}

	dev_info(&pdev->dev, "%s: complete\n", __func__);

	return ret;
}

static int aic31xx_i2c_remove(struct i2c_client *pdev)
{
	snd_soc_unregister_codec(&pdev->dev);
	return 0;
}


static const struct i2c_device_id aic31xx_i2c_id[] = {
	{ "tlv320adc3100", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, aic31xx_i2c_id);

static const struct of_device_id aic31xx_of_id[] = {
	{ .compatible = "ti,tlv320adc3100", },
	{ }
};
MODULE_DEVICE_TABLE(of, aic31xx_of_id);

static struct i2c_driver aic31xx_i2c_driver = {
	.driver = {
		.name	= "tlv320adc3100",
		.owner	= THIS_MODULE,
		.of_match_table = aic31xx_of_id,
	},
	.probe		= aic31xx_i2c_probe,
	.remove		= aic31xx_i2c_remove,
	.id_table	= aic31xx_i2c_id,
};
module_i2c_driver(aic31xx_i2c_driver);

MODULE_DESCRIPTION("ASoC TLV320ADC3100 codec driver");
MODULE_AUTHOR("C. Omer Rafique <rafiquec@amazon.com>");

MODULE_LICENSE("GPL");
