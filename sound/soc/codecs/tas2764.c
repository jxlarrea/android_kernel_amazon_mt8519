// SPDX-License-Identifier: GPL-2.0
//
// Driver for the Texas Instruments TAS2764 CODEC
// Copyright (C) 2020 Texas Instruments Inc.

#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/err.h>
#include <linux/init.h>
#include <linux/delay.h>
#include <linux/pm.h>
#include <linux/i2c.h>
#include <linux/gpio.h>
#include <linux/gpio/consumer.h>
#include <linux/regulator/consumer.h>
#include <linux/regmap.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/thermal.h>
#include <linux/slab.h>
#include <sound/soc.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <sound/initval.h>
#include <sound/tlv.h>
#include <linux/version.h>

#include "tas2764.h"

struct tas2764_priv {
	struct snd_soc_component *component;
	struct gpio_desc *reset_gpio;
	struct gpio_desc *sdz_gpio;
	struct regmap *regmap;
	struct device *dev;
	int v_sense_slot;
	int i_sense_slot;
	int novbat;
	bool force_unmute;
	bool pcm_active;
	struct mutex lock;
	bool disable_suspend;
};

static void tas2764_reset(struct tas2764_priv *tas2764)
{
	if (tas2764->reset_gpio) {
		gpiod_set_value_cansleep(tas2764->reset_gpio, 0);
		msleep(20);
		gpiod_set_value_cansleep(tas2764->reset_gpio, 1);
	}

	snd_soc_component_write(tas2764->component, TAS2764_SW_RST,
				TAS2764_RST);
	msleep(20);
}

static int tas2764_set_bias_level(struct snd_soc_component *component,
				 enum snd_soc_bias_level level)
{
	struct tas2764_priv *tas2764 = snd_soc_component_get_drvdata(component);

	dev_info(tas2764->dev, "%s()+\n", __func__);

	switch (level) {
	case SND_SOC_BIAS_ON:
		snd_soc_component_update_bits(component, TAS2764_PWR_CTRL,
					      TAS2764_PWR_CTRL_MASK,
					      TAS2764_PWR_CTRL_ACTIVE);
		break;
	case SND_SOC_BIAS_STANDBY:
	case SND_SOC_BIAS_PREPARE:
		snd_soc_component_update_bits(component, TAS2764_PWR_CTRL,
					      TAS2764_PWR_CTRL_MASK,
					      TAS2764_PWR_CTRL_MUTE);
		break;
	case SND_SOC_BIAS_OFF:
		snd_soc_component_update_bits(component, TAS2764_PWR_CTRL,
					      TAS2764_PWR_CTRL_MASK,
					      TAS2764_PWR_CTRL_SHUTDOWN);
		break;

	default:
		dev_err(tas2764->dev,
				"%s()- ret: %d wrong power level setting: %d\n", __func__,
				-EINVAL, level);
		return -EINVAL;
	}

	dev_info(tas2764->dev, "%s()-\n", __func__);
	return 0;
}

u64 tas2764_get_irq_state(struct snd_soc_component *component)
{
	int ret;
	u64 state = 0;
	unsigned int temp = 0;
	int i;
	unsigned int regs[] = {TAS2764_INT_LTCH0, TAS2764_INT_LTCH1, TAS2764_INT_LTCH1_0,
		TAS2764_INT_LTCH2, TAS2764_INT_LTCH3, TAS2764_INT_LTCH4};

	for (i = 0; i < ARRAY_SIZE(regs); i++) {
		ret = snd_soc_component_read(component, regs[i], &temp);
		if (ret < 0) {
			dev_err(component->dev, "failed to read INT_LTCH: 0x%02X\n", regs[i]);
			temp = 0;
		}

		state = (state << 8) + (temp & 0xff);
	}

	/* clear the flags after read */
	ret = snd_soc_component_write(component, TAS2764_INT_CLK_CFG, TAS2764_INT_CLK_CFG_RST);
	if (ret < 0) {
		dev_err(component->dev,
			"failed to write INT_CLK_CFG: 0x%02X\n", TAS2764_INT_CLK_CFG);
	}

	return state;
}
EXPORT_SYMBOL(tas2764_get_irq_state);

#ifdef CONFIG_PM
static int tas2764_codec_suspend(struct snd_soc_component *component)
{
	struct tas2764_priv *tas2764 = snd_soc_component_get_drvdata(component);

	dev_info(tas2764->dev, "%s()+ disable suspend: %d", __func__, tas2764->disable_suspend);

	if (tas2764->disable_suspend) {
		dev_info(tas2764->dev, "%s()-\n", __func__);
		return 0;
	}

	if (tas2764->sdz_gpio)
		gpiod_set_value_cansleep(tas2764->sdz_gpio, 0);

	regcache_cache_only(tas2764->regmap, true);
	regcache_mark_dirty(tas2764->regmap);

	dev_info(tas2764->dev, "%s()-\n", __func__);
	return 0;
}

static int tas2764_codec_resume(struct snd_soc_component *component)
{
	struct tas2764_priv *tas2764 = snd_soc_component_get_drvdata(component);

	dev_info(tas2764->dev, "%s()+ disable suspend: %d", __func__, tas2764->disable_suspend);

	if (tas2764->disable_suspend) {
		dev_info(tas2764->dev, "%s()-\n", __func__);
		return 0;
	}

	if (tas2764->sdz_gpio)
		gpiod_set_value_cansleep(tas2764->sdz_gpio, 1);

	regcache_cache_only(tas2764->regmap, false);

	dev_info(tas2764->dev, "%s()-\n", __func__);
	return regcache_sync(tas2764->regmap);
}
#else
#define tas2764_codec_suspend NULL
#define tas2764_codec_resume NULL
#endif

static const char * const tas2764_ASI1_src[] = {
	"I2C offset", "Left", "Right", "LeftRightDiv2",
};

static SOC_ENUM_SINGLE_DECL(
	tas2764_ASI1_src_enum, TAS2764_TDM_CFG2, 4, tas2764_ASI1_src);

static const struct snd_kcontrol_new tas2764_asi1_mux =
	SOC_DAPM_ENUM("ASI1 Source", tas2764_ASI1_src_enum);

static int tas2764_force_unmute_get(struct snd_kcontrol *kcontrol,
				struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_soc_kcontrol_component(kcontrol);
	struct tas2764_priv *tas2764 = snd_soc_component_get_drvdata(component);

	dev_info(tas2764->dev, "%s()+\n", __func__);

	mutex_lock(&tas2764->lock);
	ucontrol->value.integer.value[0] = tas2764->force_unmute;
	mutex_unlock(&tas2764->lock);

	dev_info(tas2764->dev, "%s()-\n", __func__);
	return 0;
}

static int tas2764_force_unmute_set(struct snd_kcontrol *kcontrol,
				struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_soc_kcontrol_component(kcontrol);
	struct tas2764_priv *tas2764 = snd_soc_component_get_drvdata(component);

	dev_info(tas2764->dev, "%s()+\n", __func__);

	mutex_lock(&tas2764->lock);
	if (ucontrol->value.integer.value[0]) {
		tas2764->force_unmute = true;
		/* set to ACTIVE without checking tas2764->pcm_active */
		dev_info(tas2764->dev, "%s active", __func__);
		snd_soc_component_update_bits(component, TAS2764_PWR_CTRL,
					      TAS2764_PWR_CTRL_MASK,
					      TAS2764_PWR_CTRL_ACTIVE);
	} else {
		tas2764->force_unmute = false;
		if (!tas2764->pcm_active) {
			dev_info(tas2764->dev, "%s shutdown", __func__);
			snd_soc_component_update_bits(component, TAS2764_PWR_CTRL,
					TAS2764_PWR_CTRL_MASK,
					TAS2764_PWR_CTRL_SHUTDOWN);
		}
	}
	mutex_unlock(&tas2764->lock);

	dev_info(tas2764->dev, "%s()-\n", __func__);
	return 0;
}

static int tas2764_dac_event(struct snd_soc_dapm_widget *w,
			     struct snd_kcontrol *kcontrol, int event)
{
	struct snd_soc_component *component = snd_soc_dapm_to_component(w->dapm);
	struct tas2764_priv *tas2764 = snd_soc_component_get_drvdata(component);
	int ret = 0;

	dev_info(tas2764->dev, "%s event: %d, pcm_active: %d, force_unmute: %d",
		 __func__, event, tas2764->pcm_active, tas2764->force_unmute);

	switch (event) {
	case SND_SOC_DAPM_POST_PMU:
		mutex_lock(&tas2764->lock);
		/* set to ACTIVE without checking tas2764->pcm_active */
		dev_info(tas2764->dev, "%s active", __func__);
		ret = snd_soc_component_update_bits(component, TAS2764_PWR_CTRL,
						    TAS2764_PWR_CTRL_MASK,
						    TAS2764_PWR_CTRL_ACTIVE);
		mutex_unlock(&tas2764->lock);
		break;
	case SND_SOC_DAPM_PRE_PMD:
		mutex_lock(&tas2764->lock);
		if (!tas2764->pcm_active && !tas2764->force_unmute) {
			dev_info(tas2764->dev, "%s shutdown", __func__);
			ret = snd_soc_component_update_bits(component, TAS2764_PWR_CTRL,
							    TAS2764_PWR_CTRL_MASK,
							    TAS2764_PWR_CTRL_SHUTDOWN);
		}
		mutex_unlock(&tas2764->lock);
		break;
	default:
		dev_err(tas2764->dev, "%s()- ret: %d unsupported event\n", __func__, -EINVAL);
		return -EINVAL;
	}

	return ret;
}

static const struct snd_kcontrol_new isense_switch =
	SOC_DAPM_SINGLE("Switch", TAS2764_PWR_CTRL, TAS2764_ISENSE_POWER_EN, 1, 1);
static const struct snd_kcontrol_new vsense_switch =
	SOC_DAPM_SINGLE("Switch", TAS2764_PWR_CTRL, TAS2764_VSENSE_POWER_EN, 1, 1);

static const struct snd_soc_dapm_widget tas2764_dapm_widgets[] = {
	SND_SOC_DAPM_AIF_IN("ASI1", "ASI1 Playback", 0, SND_SOC_NOPM, 0, 0),
	SND_SOC_DAPM_MUX("ASI1 Sel", SND_SOC_NOPM, 0, 0, &tas2764_asi1_mux),
	SND_SOC_DAPM_SWITCH("ISENSE", TAS2764_PWR_CTRL, TAS2764_ISENSE_POWER_EN,
			    1, &isense_switch),
	SND_SOC_DAPM_SWITCH("VSENSE", TAS2764_PWR_CTRL, TAS2764_VSENSE_POWER_EN,
			    1, &vsense_switch),
	SND_SOC_DAPM_DAC_E("DAC", NULL, SND_SOC_NOPM, 0, 0, tas2764_dac_event,
			   SND_SOC_DAPM_POST_PMU | SND_SOC_DAPM_PRE_PMD),
	SND_SOC_DAPM_OUTPUT("OUT"),
	SND_SOC_DAPM_SIGGEN("VMON"),
	SND_SOC_DAPM_SIGGEN("IMON")
};

static const struct snd_soc_dapm_route tas2764_audio_map[] = {
	{"ASI1 Sel", "I2C offset", "ASI1"},
	{"ASI1 Sel", "Left", "ASI1"},
	{"ASI1 Sel", "Right", "ASI1"},
	{"ASI1 Sel", "LeftRightDiv2", "ASI1"},
	{"DAC", NULL, "ASI1 Sel"},
	{"OUT", NULL, "DAC"},
	{"ISENSE", "Switch", "IMON"},
	{"VSENSE", "Switch", "VMON"},
};

static int tas2764_set_bitwidth(struct tas2764_priv *tas2764, int bitwidth)
{
	struct snd_soc_component *component = tas2764->component;
	int sense_en;
	int val;
	int ret;
    int slot_size;

	switch (bitwidth) {
	case SNDRV_PCM_FORMAT_S16_LE:
		ret = snd_soc_component_update_bits(component,
						    TAS2764_TDM_CFG2,
						    TAS2764_TDM_CFG2_RXW_MASK,
						    TAS2764_TDM_CFG2_RXW_16BITS);
        slot_size = TAS2764_TDM_CFG2_RXS_16BITS;
		break;
	case SNDRV_PCM_FORMAT_S24_LE:
		ret = snd_soc_component_update_bits(component,
						    TAS2764_TDM_CFG2,
						    TAS2764_TDM_CFG2_RXW_MASK,
						    TAS2764_TDM_CFG2_RXW_24BITS);
		slot_size = TAS2764_TDM_CFG2_RXS_24BITS;
		break;
	case SNDRV_PCM_FORMAT_S32_LE:
		ret = snd_soc_component_update_bits(component,
						    TAS2764_TDM_CFG2,
						    TAS2764_TDM_CFG2_RXW_MASK,
						    TAS2764_TDM_CFG2_RXW_32BITS);
		slot_size = TAS2764_TDM_CFG2_RXS_32BITS;
		break;

	default:
		return -EINVAL;
	}

	if (ret < 0)
		return ret;
	ret = snd_soc_component_update_bits(component, TAS2764_TDM_CFG2,
					    TAS2764_TDM_CFG2_RXS_MASK,
					    slot_size);
	if (ret < 0) {
		dev_err(tas2764->dev, "%s set RX slot size error\n", __func__);
		return ret;

	}

	snd_soc_component_read(tas2764->component, TAS2764_PWR_CTRL, &val);
	if (val < 0)
		return val;

	if (val & (1 << TAS2764_VSENSE_POWER_EN))
		sense_en = 0;
	else
		sense_en = TAS2764_TDM_CFG5_VSNS_ENABLE;

	ret = snd_soc_component_update_bits(tas2764->component, TAS2764_TDM_CFG5,
					    TAS2764_TDM_CFG5_VSNS_ENABLE,
					    sense_en);
	if (ret < 0)
		return ret;

	if (val & (1 << TAS2764_ISENSE_POWER_EN))
		sense_en = 0;
	else
		sense_en = TAS2764_TDM_CFG6_ISNS_ENABLE;

	ret = snd_soc_component_update_bits(tas2764->component, TAS2764_TDM_CFG6,
					    TAS2764_TDM_CFG6_ISNS_ENABLE,
					    sense_en);
	if (ret < 0)
		return ret;

	return 0;
}

static int tas2764_set_samplerate(struct tas2764_priv *tas2764, int samplerate)
{
	struct snd_soc_component *component = tas2764->component;
	int ramp_rate_val;
	int ret;

	switch (samplerate) {
	case 48000:
		ramp_rate_val = TAS2764_TDM_CFG0_SMP_48KHZ |
				TAS2764_TDM_CFG0_44_1_48KHZ;
		break;
	case 44100:
		ramp_rate_val = TAS2764_TDM_CFG0_SMP_44_1KHZ |
				TAS2764_TDM_CFG0_44_1_48KHZ;
		break;
	case 96000:
		ramp_rate_val = TAS2764_TDM_CFG0_SMP_48KHZ |
				TAS2764_TDM_CFG0_88_2_96KHZ;
		break;
	case 88200:
		ramp_rate_val = TAS2764_TDM_CFG0_SMP_44_1KHZ |
				TAS2764_TDM_CFG0_88_2_96KHZ;
		break;
	default:
		return -EINVAL;
	}

	ret = snd_soc_component_update_bits(component, TAS2764_TDM_CFG0,
					    TAS2764_TDM_CFG0_SMP_MASK |
					    TAS2764_TDM_CFG0_MASK,
					    ramp_rate_val);
	if (ret < 0)
		return ret;

	return 0;
}

static int tas2764_hw_params(struct snd_pcm_substream *substream,
			     struct snd_pcm_hw_params *params,
			     struct snd_soc_dai *dai)
{
	struct snd_soc_component *component = dai->component;
	struct tas2764_priv *tas2764 = snd_soc_component_get_drvdata(component);
	int ret;

	ret = tas2764_set_bitwidth(tas2764, params_format(params));
	if (ret < 0)
		return ret;

	return tas2764_set_samplerate(tas2764, params_rate(params));
}

static int tas2764_set_fmt(struct snd_soc_dai *dai, unsigned int fmt)
{
	struct snd_soc_component *component = dai->component;
	struct tas2764_priv *tas2764 = snd_soc_component_get_drvdata(component);
	u8 tdm_rx_start_slot = 0, asi_cfg_1 = 0;
	int iface;
	int ret;

	switch (fmt & SND_SOC_DAIFMT_INV_MASK) {
	case SND_SOC_DAIFMT_NB_NF:
		asi_cfg_1 = TAS2764_TDM_CFG1_RX_RISING;
		break;
	case SND_SOC_DAIFMT_IB_NF:
		asi_cfg_1 = TAS2764_TDM_CFG1_RX_FALLING;
		break;
	default:
		dev_err(tas2764->dev, "%s ASI format Inverse is not found\n", __func__);
		return -EINVAL;
	}

	ret = snd_soc_component_update_bits(component, TAS2764_TDM_CFG1,
					    TAS2764_TDM_CFG1_RX_MASK,
					    asi_cfg_1);
	if (ret < 0)
		return ret;

	switch (fmt & SND_SOC_DAIFMT_FORMAT_MASK) {
	case SND_SOC_DAIFMT_I2S:
	case SND_SOC_DAIFMT_DSP_A:
		/* Fake I2S to LEFT_J
		 * as Cancheese only one amp but addrese offset to 5
		 * 0x3E(10kohm pull up)
		 * TDM RX time slot select config
		 * 00: Mono with time slot equal to I2C address offset
		 * 01: Mono left channel
		 */
		iface = TAS2764_TDM_CFG2_SCFG_LEFT_J; //TAS2764_TDM_CFG2_SCFG_I2S;
		tdm_rx_start_slot = 1;
		break;
	case SND_SOC_DAIFMT_DSP_B:
	case SND_SOC_DAIFMT_LEFT_J:
		iface = TAS2764_TDM_CFG2_SCFG_LEFT_J;
		tdm_rx_start_slot = 0;
		break;
	default:
		dev_err(tas2764->dev,
			"%s DAI Format is not found, fmt=0x%x\n", __func__, fmt);
		return -EINVAL;
	}

	ret = snd_soc_component_update_bits(component, TAS2764_TDM_CFG1,
					    TAS2764_TDM_CFG1_MASK,
					    (tdm_rx_start_slot << TAS2764_TDM_CFG1_51_SHIFT));
	if (ret < 0)
		return ret;

	ret = snd_soc_component_update_bits(component, TAS2764_TDM_CFG2,
					    TAS2764_TDM_CFG2_SCFG_MASK, iface);
	if (ret < 0)
		return ret;

	return 0;
}

static int tas2764_set_dai_tdm_slot(struct snd_soc_dai *dai,
				unsigned int tx_mask,
				unsigned int rx_mask,
				int slots, int slot_width)
{
	struct snd_soc_component *component = dai->component;
	struct tas2764_priv *tas2764 = snd_soc_component_get_drvdata(component);
	int left_slot, right_slot;
	int slots_cfg;
	int slot_size;
	int ret;

	if (tx_mask == 0 || rx_mask != 0)
		return -EINVAL;

	if (slots == 1) {
		if (tx_mask != 1)
			return -EINVAL;
		left_slot = 0;
		right_slot = 0;
	} else {
		left_slot = __ffs(tx_mask);
		tx_mask &= ~(1 << left_slot);
		if (tx_mask == 0) {
			right_slot = left_slot;
		} else {
			right_slot = __ffs(tx_mask);
			tx_mask &= ~(1 << right_slot);
		}
	}

	if (tx_mask != 0 || left_slot >= slots || right_slot >= slots)
		return -EINVAL;

	slots_cfg = (right_slot << TAS2764_TDM_CFG3_RXS_SHIFT) | left_slot;

	ret = snd_soc_component_write(component, TAS2764_TDM_CFG3, slots_cfg);
	if (ret)
		return ret;

	switch (slot_width) {
	case 16:
		slot_size = TAS2764_TDM_CFG2_RXS_16BITS;
		break;
	case 24:
		slot_size = TAS2764_TDM_CFG2_RXS_24BITS;
		break;
	case 32:
		slot_size = TAS2764_TDM_CFG2_RXS_32BITS;
		break;
	default:
		return -EINVAL;
	}

	ret = snd_soc_component_update_bits(component, TAS2764_TDM_CFG2,
					    TAS2764_TDM_CFG2_RXS_MASK,
					    slot_size);
	if (ret < 0)
		return ret;

	ret = snd_soc_component_update_bits(component, TAS2764_TDM_CFG5,
					    TAS2764_TDM_CFG5_50_MASK,
					    tas2764->v_sense_slot);
	if (ret < 0)
		return ret;

	ret = snd_soc_component_update_bits(component, TAS2764_TDM_CFG6,
					    TAS2764_TDM_CFG6_50_MASK,
					    tas2764->i_sense_slot);
	if (ret < 0)
		return ret;

	return 0;
}

static int tas2764_trigger(struct snd_pcm_substream *substream, int cmd,
			   struct snd_soc_dai *dai)
{
	struct snd_soc_component *component = dai->component;
	struct tas2764_priv *tas2764 = snd_soc_component_get_drvdata(component);

	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
		tas2764->pcm_active = true;
		break;
	case SNDRV_PCM_TRIGGER_RESUME:
		break;
	case SNDRV_PCM_TRIGGER_STOP:
		tas2764->pcm_active = false;
		break;
	case SNDRV_PCM_TRIGGER_SUSPEND:
		break;
	default:
		dev_err(tas2764->dev, "%s invalid command = %d\n",
			__func__, cmd);
	}

	dev_info(tas2764->dev, "%s command: %d, pcm_active: %d\n", __func__,
		 cmd, tas2764->pcm_active);

	return 0;
}

static struct snd_soc_dai_ops tas2764_dai_ops = {
	.hw_params  = tas2764_hw_params,
	.set_fmt    = tas2764_set_fmt,
	.set_tdm_slot = tas2764_set_dai_tdm_slot,
	.trigger    = tas2764_trigger,
};

#define TAS2764_FORMATS (SNDRV_PCM_FMTBIT_S16_LE | SNDRV_PCM_FMTBIT_S20_3LE |\
			 SNDRV_PCM_FMTBIT_S24_LE | SNDRV_PCM_FMTBIT_S32_LE)

#define TAS2764_RATES (SNDRV_PCM_RATE_44100 | SNDRV_PCM_RATE_48000 |\
		       SNDRV_PCM_RATE_96000 | SNDRV_PCM_RATE_88200)

static struct snd_soc_dai_driver tas2764_dai_driver[] = {
	{
		.name = "tas2764 ASI1",
		.id = 0,
		.playback = {
			.stream_name    = "ASI1 Playback",
			.channels_min   = 2,
			.channels_max   = 2,
			.rates      = TAS2764_RATES,
			.formats    = TAS2764_FORMATS,
		},
		.capture = {
			.stream_name    = "ASI1 Capture",
			.channels_min   = 1,
			.channels_max   = 2,
			.rates = TAS2764_RATES,
			.formats = TAS2764_FORMATS,
		},
		.ops = &tas2764_dai_ops,
		.symmetric_rates = 1,
	},
};

static int tas2764_codec_probe(struct snd_soc_component *component)
{
	struct tas2764_priv *tas2764 = snd_soc_component_get_drvdata(component);
	int ret;

	dev_info(tas2764->dev, "%s()+\n", __func__);

	tas2764->component = component;

	if (tas2764->sdz_gpio)
		gpiod_set_value_cansleep(tas2764->sdz_gpio, 1);

	tas2764_reset(tas2764);

	if (tas2764->novbat)
		snd_soc_component_update_bits(tas2764->component, TAS2764_PWR_CTRL,
						TAS2764_PWR_CTRL_NOVBAT,
						TAS2764_PWR_CTRL_NOVBAT);

	ret = snd_soc_component_update_bits(tas2764->component, TAS2764_TDM_CFG5,
					    TAS2764_TDM_CFG5_VSNS_ENABLE, 0);
	if (ret < 0) {
		dev_err(tas2764->dev, "%s()- ret: %d error in updating TDM_CFG5\n", __func__, ret);
		return ret;
	}

	ret = snd_soc_component_update_bits(tas2764->component, TAS2764_TDM_CFG6,
					    TAS2764_TDM_CFG6_ISNS_ENABLE, 0);
	if (ret < 0) {
		dev_err(tas2764->dev, "%s()- ret: %d error in updating TDM_CFG6\n", __func__, ret);
		return ret;
	}

	ret = snd_soc_component_update_bits(component, TAS2764_PWR_CTRL,
					    TAS2764_PWR_CTRL_MASK,
					    TAS2764_PWR_CTRL_MUTE);
	if (ret < 0) {
		dev_err(tas2764->dev, "%s()- ret: %d error in updating PWR_CTRL\n", __func__, ret);
		return ret;
	}

	ret = snd_soc_component_update_bits(component, TAS2764_NG_CFG2,
					    TAS2764_CONV_VBAT_PVDD_MODE,
					    TAS2764_CONV_VBAT_PVDD_MODE);
	if (ret < 0) {
		dev_err(tas2764->dev, "%s()- ret: %d error in updating NP_CFG2\n", __func__, ret);
		return ret;
	}

	dev_info(tas2764->dev, "%s()-\n", __func__);
	return 0;
}

static void tas2764_pwr_down(struct snd_soc_component *component, int enable)
{
	struct tas2764_priv *tas2764 = snd_soc_component_get_drvdata(component);
	if (enable) {
		gpiod_set_value_cansleep(tas2764->reset_gpio, 1);
	} else {
		gpiod_set_value_cansleep(tas2764->reset_gpio, 0);
	}
	msleep(20);
	dev_info(tas2764->dev, "%s AP GPIO reset successful %d\n",
		__func__, gpiod_get_value_cansleep(tas2764->reset_gpio));
}

static int tas2764_reset_platform(struct snd_soc_component *component, int enable)
{
	struct tas2764_priv *tas2764 = snd_soc_component_get_drvdata(component);
	int status = 0;

	dev_info(tas2764->dev, "%s enable %d\n", __func__, enable);

	if (!tas2764) {
		dev_err(tas2764->dev, "%s tas2764_priv Null. component %p\n",
		__func__, component);
		return -1;
	}

	mutex_lock(&tas2764->lock);

	if (!enable) {
		/* Put device to mute if playback is active */
		if (tas2764->pcm_active) {
	                dev_info(tas2764->dev, "%s shutdown \n", __func__);
			snd_soc_component_update_bits(component, TAS2764_PWR_CTRL,
					TAS2764_PWR_CTRL_MASK,
					TAS2764_PWR_CTRL_SHUTDOWN);
		}

		regcache_cache_only(tas2764->regmap, true);
		regcache_mark_dirty(tas2764->regmap);

		if (tas2764->pcm_active)
			usleep_range(6000, 6200);
	}

	tas2764_pwr_down(component, enable);

	if (enable) {
		regcache_cache_only(tas2764->regmap, false);
		status = regcache_sync(tas2764->regmap);
		if (status)
			dev_err(tas2764->dev, "%s failed to sync registers.error %d\n",
				__func__, status);
	        dev_info(tas2764->dev, "%s active \n", __func__);
		snd_soc_component_update_bits(component, TAS2764_PWR_CTRL,
				TAS2764_PWR_CTRL_MASK,
				TAS2764_PWR_CTRL_ACTIVE);
	}

	mutex_unlock(&tas2764->lock);
	return status;
}

static int tas2764_reset_get(struct snd_kcontrol *kcontrol,
				struct snd_ctl_elem_value *ucontrol)
{
	/* Always set 0, otherwise userspace won't apply kcontrol */
	ucontrol->value.integer.value[0] = 0;
	return 0;
}

static int tas2764_reset_set(struct snd_kcontrol *kcontrol,
				struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_soc_kcontrol_component(kcontrol);
	int status = 0;

	status = tas2764_reset_platform(component, 0);
	if (status) {
		dev_err(component->dev, "%s failed to disable amp. error %d\n",
				__func__, status);
		return status;
	}

	status = tas2764_reset_platform(component, 1);
	if (status)
		dev_err(component->dev, "%s failed to enable amp. error %d\n",
			__func__, status);

	return status;
}

static DECLARE_TLV_DB_SCALE(tas2764_digital_tlv, 1100, 50, 0);
static DECLARE_TLV_DB_SCALE(tas2764_playback_volume, -10000, 50, 0);

static const struct snd_kcontrol_new tas2764_snd_controls[] = {
	SOC_SINGLE_TLV("Speaker Volume", TAS2764_DVC, 0,
		       TAS2764_DVC_MAX, 1, tas2764_playback_volume),
	SOC_SINGLE_TLV("Amp Gain Volume", TAS2764_CHNL_0, 1, 0x14, 0,
		       tas2764_digital_tlv),
	/* Force unmute */
	SOC_SINGLE_BOOL_EXT("TAS2764 Force Unmute", 0, tas2764_force_unmute_get,
					tas2764_force_unmute_set),
	SOC_SINGLE_BOOL_EXT("Reset TAS2764", 0, tas2764_reset_get,
					tas2764_reset_set),
};

static const struct snd_soc_component_driver soc_component_driver_tas2764 = {
	.probe			= tas2764_codec_probe,
	.suspend		= tas2764_codec_suspend,
	.resume			= tas2764_codec_resume,
	.set_bias_level		= tas2764_set_bias_level,
	.controls		= tas2764_snd_controls,
	.num_controls		= ARRAY_SIZE(tas2764_snd_controls),
	.dapm_widgets		= tas2764_dapm_widgets,
	.num_dapm_widgets	= ARRAY_SIZE(tas2764_dapm_widgets),
	.dapm_routes		= tas2764_audio_map,
	.num_dapm_routes	= ARRAY_SIZE(tas2764_audio_map),
	.idle_bias_on		= 1,
	.endianness		= 1,
	.non_legacy_dai_naming	= 1,
};

static const struct reg_default tas2764_reg_defaults[] = {
	{ TAS2764_PAGE, 0x00 },
	{ TAS2764_SW_RST, 0x00 },
	{ TAS2764_PWR_CTRL, 0x1a },
	{ TAS2764_DVC, 0x00 },
	{ TAS2764_CHNL_0, 0x00 },
	{ TAS2764_TDM_CFG0, 0x09 },
	{ TAS2764_TDM_CFG1, 0x02 },
	{ TAS2764_TDM_CFG2, 0x0a },
	{ TAS2764_TDM_CFG3, 0x10 },
	{ TAS2764_TDM_CFG5, 0x42 },
};

static const struct regmap_range_cfg tas2764_regmap_ranges[] = {
	{
		.range_min = 0,
		.range_max = 1 * 128,
		.selector_reg = TAS2764_PAGE,
		.selector_mask = 0xff,
		.selector_shift = 0,
		.window_start = 0,
		.window_len = 128,
	},
};

static bool tas2764_volatile_reg(struct device *dev, unsigned int reg) {
	switch(reg) {
	case TAS2764_TEMP_SENSOR:
	case TAS2764_INT_LTCH0:
	case TAS2764_INT_LTCH1:
	case TAS2764_INT_LTCH1_0:
	case TAS2764_INT_LTCH2:
	case TAS2764_INT_LTCH3:
	case TAS2764_INT_LTCH4:
		return true;
	default:
		return false;
	}
}

static const struct regmap_config tas2764_i2c_regmap = {
	.reg_bits = 8,
	.val_bits = 8,
	.reg_defaults = tas2764_reg_defaults,
	.num_reg_defaults = ARRAY_SIZE(tas2764_reg_defaults),
	.cache_type = REGCACHE_RBTREE,
	.ranges = tas2764_regmap_ranges,
	.volatile_reg = tas2764_volatile_reg,
	.num_ranges = ARRAY_SIZE(tas2764_regmap_ranges),
	.max_register = 1 * 128,
};

static int tas2764_parse_dt(struct device *dev, struct tas2764_priv *tas2764)
{
	int ret = 0;
	int val;

	tas2764->reset_gpio = devm_gpiod_get_optional(tas2764->dev, "reset",
						      GPIOD_OUT_HIGH);
	if (IS_ERR(tas2764->reset_gpio)) {
		if (PTR_ERR(tas2764->reset_gpio) == -EPROBE_DEFER) {
			tas2764->reset_gpio = NULL;
			return -EPROBE_DEFER;
		}
	}

	tas2764->sdz_gpio = devm_gpiod_get_optional(dev, "shutdown", GPIOD_OUT_HIGH);
	if (IS_ERR(tas2764->sdz_gpio)) {
		if (PTR_ERR(tas2764->sdz_gpio) == -EPROBE_DEFER)
			return -EPROBE_DEFER;

		tas2764->sdz_gpio = NULL;
	}

	if (!device_property_read_u32(dev, "NOVBAT", &val)) {
		tas2764->novbat = val;
	} else {
		tas2764->novbat = 0;
		dev_info(dev, "%s novbat property missing\n", __func__);
	}

	if (device_property_read_bool(dev, "disable-suspend")) {
		tas2764->disable_suspend = true;
	} else {
		tas2764->disable_suspend = false;
	}
	dev_info(dev, "%s suspend disabled %d\n", __func__, tas2764->disable_suspend);

	ret = fwnode_property_read_u32(dev->fwnode, "ti,imon-slot-no",
				       &tas2764->i_sense_slot);
	if (ret)
		tas2764->i_sense_slot = 0;

	ret = fwnode_property_read_u32(dev->fwnode, "ti,vmon-slot-no",
				       &tas2764->v_sense_slot);
	if (ret)
		tas2764->v_sense_slot = 2;

	return 0;
}

static int tas2764_temp_sensor_read_temp_tz(void *data, int *temp) {
	struct i2c_client *i2c = data;
	struct device *dev = &i2c->dev;
	struct tas2764_priv *tas2764 = dev_get_drvdata(dev);
	int ret = 0;

	if (!tas2764->component) {
		dev_err(dev, "%s component not initalized\n", __func__);
		return -EAGAIN;
	}

	ret = snd_soc_component_read(tas2764->component, TAS2764_TEMP_SENSOR, temp);
	if (ret < 0) {
		dev_err(dev, "%s Failed to read: 0x%02X\n", __func__, TAS2764_TEMP_SENSOR);
		return -EAGAIN;
	}

	/* SAR ADC temp sensor conversion: TEMP = [hex2dec(TEMP_CNV(7:0)]-93 */
	*temp = (*temp - 93) * 1000;
	dev_dbg(dev, "%s temperature %d\n", __func__, *temp);
	return 0;
}

static struct thermal_zone_of_device_ops tas2764_temp_sensor_tz_ops = {
	.get_temp = tas2764_temp_sensor_read_temp_tz,
};

static int tas2764_i2c_probe(struct i2c_client *client,
			const struct i2c_device_id *id)
{
	struct tas2764_priv *tas2764;
	int result;
	struct thermal_zone_device *tzd;

	dev_info(&client->dev, "%s()+\n", __func__);

	tas2764 = devm_kzalloc(&client->dev, sizeof(struct tas2764_priv),
			       GFP_KERNEL);
	if (!tas2764)
		return -ENOMEM;

	tas2764->dev = &client->dev;
	i2c_set_clientdata(client, tas2764);
	dev_set_drvdata(&client->dev, tas2764);

	tas2764->regmap = devm_regmap_init_i2c(client, &tas2764_i2c_regmap);
	if (IS_ERR(tas2764->regmap)) {
		result = PTR_ERR(tas2764->regmap);
		dev_err(&client->dev, "%s()- failed to allocate register map: %d\n",
			__func__, result);
		return result;
	}

	if (client->dev.of_node) {
		result = tas2764_parse_dt(&client->dev, tas2764);
		if (result) {
			dev_err(tas2764->dev, "%s()- ret: %d failed to parse devicetree\n",
				__func__, result);
			return result;
		}
	}
	tas2764->force_unmute = false;
	tas2764->pcm_active = false;
	mutex_init(&tas2764->lock);

	result = devm_snd_soc_register_component(tas2764->dev,
					       &soc_component_driver_tas2764,
					       tas2764_dai_driver,
					       ARRAY_SIZE(tas2764_dai_driver));
	if (result < 0) {
		dev_err(tas2764->dev, "%s()- failed to register err %d\n", __func__, result);
		return result;
	}

	tzd = thermal_zone_of_sensor_register(tas2764->dev, 0, client,
			&tas2764_temp_sensor_tz_ops);
	if (IS_ERR(tzd)) {
		result = PTR_ERR(tzd);
		dev_err(tas2764->dev,
			"%s()- failed to register the thermal sensor %d\n", __func__, result);
	}

	dev_info(tas2764->dev, "%s()-\n", __func__);
	return result;
}

static const struct i2c_device_id tas2764_i2c_id[] = {
	{ "tas2764", 0},
	{ }
};
MODULE_DEVICE_TABLE(i2c, tas2764_i2c_id);

#if defined(CONFIG_OF)
static const struct of_device_id tas2764_of_match[] = {
	{ .compatible = "ti,tas2764" },
	{},
};
MODULE_DEVICE_TABLE(of, tas2764_of_match);
#endif

static struct i2c_driver tas2764_i2c_driver = {
	.driver = {
		.name   = "tas2764",
		.of_match_table = of_match_ptr(tas2764_of_match),
	},
	.probe      = tas2764_i2c_probe,
	.id_table   = tas2764_i2c_id,
};
module_i2c_driver(tas2764_i2c_driver);

MODULE_AUTHOR("Dan Murphy <dmurphy@ti.com>");
MODULE_DESCRIPTION("TAS2764 I2C Smart Amplifier driver");
MODULE_LICENSE("GPL v2");
