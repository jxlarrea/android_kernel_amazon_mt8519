/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Mediatek 8518 audio utility
 *
 * Copyright (c) 2021 MediaTek Inc.
 * Author: Jia Zeng <jia.zeng@mediatek.com>
 */

#ifndef _MT8519_AFE_UTILS_H_
#define _MT8519_AFE_UTILS_H_

#include <sound/pcm.h>

struct mtk_base_afe;
struct clk;

struct afe_hostless_pcm_config {
	unsigned int channels;
	unsigned int rate;
	unsigned int format;
	unsigned int period_size;
	unsigned int period_count;
};

int mt8519_afe_init_audio_clk(struct mtk_base_afe *afe);

int mt8519_afe_enable_clk(struct mtk_base_afe *afe, struct clk *clk);

void mt8519_afe_disable_clk(struct mtk_base_afe *afe, struct clk *clk);

int mt8519_afe_set_clk_rate(struct mtk_base_afe *afe, struct clk *clk,
			    unsigned int rate);

int mt8519_afe_set_clk_parent(struct mtk_base_afe *afe, struct clk *clk,
			      struct clk *parent);

int mt8519_afe_enable_top_cg(struct mtk_base_afe *afe, unsigned int cg_type);

int mt8519_afe_disable_top_cg(struct mtk_base_afe *afe, unsigned int cg_type);

int mt8519_afe_is_top_cg_on(struct mtk_base_afe *afe, unsigned int cg_type);

int mt8519_afe_enable_main_clk(struct mtk_base_afe *afe);

int mt8519_afe_disable_main_clk(struct mtk_base_afe *afe);

int mt8519_afe_enable_reg_rw_clk(struct mtk_base_afe *afe);

int mt8519_afe_disable_reg_rw_clk(struct mtk_base_afe *afe);

int mt8519_afe_enable_afe_on(struct mtk_base_afe *afe);

int mt8519_afe_disable_afe_on(struct mtk_base_afe *afe);

int mt8519_afe_enable_irq(struct mtk_base_afe *afe, unsigned int irq_id);

int mt8519_afe_disable_irq(struct mtk_base_afe *afe, unsigned int irq_id);

int mt8519_afe_handle_spdif_in_port_change(struct mtk_base_afe *afe,
	unsigned int port);

int mt8519_afe_block_dpidle(struct mtk_base_afe *afe);

int mt8519_afe_unblock_dpidle(struct mtk_base_afe *afe);

int mt8519_afe_enable_apll_tuner_cfg(struct mtk_base_afe *afe,
	unsigned int apll);

int mt8519_afe_disable_apll_tuner_cfg(struct mtk_base_afe *afe,
	unsigned int apll);

int mt8519_afe_enable_apll_associated_cfg(struct mtk_base_afe *afe,
	unsigned int apll);

int mt8519_afe_disable_apll_associated_cfg(struct mtk_base_afe *afe,
	unsigned int apll);

int mt8519_afe_dump_all_registers(struct mtk_base_afe *afe);

int mt8519_afe_change_top_reg_point(struct mtk_base_afe *afe);

int mt8519_afe_force_etdm2_out_enable(struct mtk_base_afe *afe, int enable);

int afe_hostless_pcm_open(struct snd_pcm *pcm,
			  struct snd_pcm_substream **substream, int dir);
void afe_hostless_pcm_close(struct snd_pcm_substream *substream);
int afe_hostless_pcm_params(struct snd_pcm_substream *substream,
			    unsigned int rate,
			    unsigned int channels,
			    unsigned int format,
			    unsigned int period_size,
			    unsigned int period_count);
int afe_hostless_pcm_start(struct snd_pcm_substream *substream);
int afe_hostless_pcm_stop(struct snd_pcm_substream *substream);
int afe_hostless_enable(struct snd_pcm *pcm,
			struct snd_pcm_substream **rsubstream,
			struct afe_hostless_pcm_config *config,
			int dir);
void afe_hostless_disable(struct snd_pcm_substream **rsubstream);
#endif
