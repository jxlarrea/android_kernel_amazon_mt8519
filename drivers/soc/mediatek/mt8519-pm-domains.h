/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2021 MediaTek Inc.
 * Author: wentao.he <wentao.he@mediatek.com>
 */

#ifndef __SOC_MEDIATEK_MT8519_PM_DOMAINS_H
#define __SOC_MEDIATEK_MT8519_PM_DOMAINS_H

#include "mtk-pm-domains.h"
#include <dt-bindings/power/mt8519-power.h>

/*
 * MT8519 power domain support
 */

static const struct scpsys_domain_data scpsys_domain_data_mt8519[] = {
	[MT8519_POWER_DOMAIN_AUDIO] = {
		.sta_mask = BIT(2),
		.ctl_offs = 0xE24,
		.pwr_sta_offs = 0xEEC,
		.pwr_sta2nd_offs = 0xEF0,
		.sram_ctl_offs = 0xE24,
		.sram_pdn_bits = GENMASK(11, 8),
		.sram_pdn_ack_bits = GENMASK(15, 12),
		.bp_cfg = {
			BUS_PROT_WR(INFRA_TYPE,
				MT8519_TOP_AXI_PROT_EN_AUDIO_STEP1,
				MT8519_TOP_AXI_PROT_EN_SET,
				MT8519_TOP_AXI_PROT_EN_CLR,
				MT8519_TOP_AXI_PROT_EN_STA),
			BUS_PROT_WR(INFRA_TYPE,
				MT8519_TOP_AXI_PROT_EN_AUDIO_STEP2,
				MT8519_TOP_AXI_PROT_EN_SET,
				MT8519_TOP_AXI_PROT_EN_CLR,
				MT8519_TOP_AXI_PROT_EN_STA),
		},
		.caps = MTK_SCPD_ACTIVE_WAKEUP,
	},
	[MT8519_POWER_DOMAIN_AUDSRC] = {
		.sta_mask = BIT(15),
		.ctl_offs = 0xE20,
		.pwr_sta_offs = 0xEEC,
		.pwr_sta2nd_offs = 0xEF0,
		.sram_ctl_offs = 0xE20,
		.sram_pdn_bits = BIT(8),
		.sram_pdn_ack_bits = BIT(12),
		.bp_cfg = {
			BUS_PROT_WR(INFRA_TYPE,
				MT8519_TOP_AXI_PROT_EN_AUDSRC_STEP1,
				MT8519_TOP_AXI_PROT_EN_SET,
				MT8519_TOP_AXI_PROT_EN_CLR,
				MT8519_TOP_AXI_PROT_EN_STA),
			BUS_PROT_WR(INFRA_TYPE,
				MT8519_TOP_AXI_PROT_EN_AUDSRC_STEP2,
				MT8519_TOP_AXI_PROT_EN_SET,
				MT8519_TOP_AXI_PROT_EN_CLR,
				MT8519_TOP_AXI_PROT_EN_STA),
		},
	},
	[MT8519_POWER_DOMAIN_ADSP_TOP] = {
		.sta_mask = BIT(16),
		.ctl_offs = 0xE28,
		.pwr_sta_offs = 0xEEC,
		.pwr_sta2nd_offs = 0xEF0,
		.bp_cfg = {
			BUS_PROT_WR(INFRA_TYPE,
				MT8519_TOP_AXI_PROT_EN_ADSP_TOP_STEP1,
				MT8519_TOP_AXI_PROT_EN_SET,
				MT8519_TOP_AXI_PROT_EN_CLR,
				MT8519_TOP_AXI_PROT_EN_STA),
			BUS_PROT_WR(INFRA_TYPE,
				MT8519_TOP_AXI_PROT_EN_ADSP_TOP_STEP2,
				MT8519_TOP_AXI_PROT_EN_SET,
				MT8519_TOP_AXI_PROT_EN_CLR,
				MT8519_TOP_AXI_PROT_EN_STA),
		},
		.caps = MTK_SCPD_ACTIVE_WAKEUP,
	},
	[MT8519_POWER_DOMAIN_ADSP_INFRA] = {
		.sta_mask = BIT(17),
		.ctl_offs = 0xE2C,
		.pwr_sta_offs = 0xEEC,
		.pwr_sta2nd_offs = 0xEF0,
		.sram_ctl_offs = 0xEA4,
		.sram_pdn_bits = BIT(16),
		.sram_pdn_ack_bits = BIT(24),
		.bp_cfg = {
			BUS_PROT_WR(INFRA_TYPE,
				MT8519_TOP_AXI_PROT_EN_ADSP_INFRA_STEP1,
				MT8519_TOP_AXI_PROT_EN_SET,
				MT8519_TOP_AXI_PROT_EN_CLR,
				MT8519_TOP_AXI_PROT_EN_STA),
			BUS_PROT_WR(INFRA_TYPE,
				MT8519_TOP_AXI_PROT_EN_ADSP_INFRA_STEP2,
				MT8519_TOP_AXI_PROT_EN_SET,
				MT8519_TOP_AXI_PROT_EN_CLR,
				MT8519_TOP_AXI_PROT_EN_STA),
		},
	},
	[MT8519_POWER_DOMAIN_ADSP_AO] = {
		.sta_mask = BIT(18),
		.ctl_offs = 0xE30,
		.pwr_sta_offs = 0xEEC,
		.pwr_sta2nd_offs = 0xEF0,
		.bp_cfg = {
			BUS_PROT_WR(INFRA_TYPE,
				MT8519_TOP_AXI_PROT_EN_ADSP_AO_STEP1,
				MT8519_TOP_AXI_PROT_EN_SET,
				MT8519_TOP_AXI_PROT_EN_CLR,
				MT8519_TOP_AXI_PROT_EN_STA),
			BUS_PROT_WR(INFRA_TYPE,
				MT8519_TOP_AXI_PROT_EN_ADSP_AO_STEP2,
				MT8519_TOP_AXI_PROT_EN_SET,
				MT8519_TOP_AXI_PROT_EN_CLR,
				MT8519_TOP_AXI_PROT_EN_STA),
		},
	},
	[MT8519_POWER_DOMAIN_IP0] = {
		.sta_mask = BIT(9),
		.ctl_offs = 0xE34,
		.pwr_sta_offs = 0xEEC,
		.pwr_sta2nd_offs = 0xEF0,
		.sram_ctl_offs = 0xE34,
		.sram_pdn_bits = BIT(8),
		.sram_pdn_ack_bits = BIT(12),
		.bp_cfg = {
			BUS_PROT_WR(INFRA_TYPE,
				MT8519_TOP_AXI_PROT_EN_1_IP0_STEP1,
				MT8519_TOP_AXI_PROT_EN_1_SET,
				MT8519_TOP_AXI_PROT_EN_1_CLR,
				MT8519_TOP_AXI_PROT_EN_1_STA),
			BUS_PROT_WR(INFRA_TYPE,
				MT8519_TOP_AXI_PROT_EN_1_IP0_STEP2,
				MT8519_TOP_AXI_PROT_EN_1_SET,
				MT8519_TOP_AXI_PROT_EN_1_CLR,
				MT8519_TOP_AXI_PROT_EN_1_STA),
		},
	},
	[MT8519_POWER_DOMAIN_IP1] = {
		.sta_mask = BIT(10),
		.ctl_offs = 0xE38,
		.pwr_sta_offs = 0xEEC,
		.pwr_sta2nd_offs = 0xEF0,
		.sram_ctl_offs = 0xE38,
		.sram_pdn_bits = BIT(8),
		.sram_pdn_ack_bits = BIT(12),
		.bp_cfg = {
			BUS_PROT_WR(INFRA_TYPE,
				MT8519_TOP_AXI_PROT_EN_1_IP1_STEP1,
				MT8519_TOP_AXI_PROT_EN_1_SET,
				MT8519_TOP_AXI_PROT_EN_1_CLR,
				MT8519_TOP_AXI_PROT_EN_1_STA),
			BUS_PROT_WR(INFRA_TYPE,
				MT8519_TOP_AXI_PROT_EN_1_IP1_STEP2,
				MT8519_TOP_AXI_PROT_EN_1_SET,
				MT8519_TOP_AXI_PROT_EN_1_CLR,
				MT8519_TOP_AXI_PROT_EN_1_STA),
		},
	},
	[MT8519_POWER_DOMAIN_SSUSBX] = {
		.sta_mask = BIT(11),
		.ctl_offs = 0xE3C,
		.pwr_sta_offs = 0xEEC,
		.pwr_sta2nd_offs = 0xEF0,
		.sram_ctl_offs = 0xE3C,
		.sram_pdn_bits = BIT(8),
		.sram_pdn_ack_bits = BIT(12),
		.bp_cfg = {
			BUS_PROT_WR(INFRA_TYPE,
				MT8519_TOP_AXI_PROT_EN_2_SSUSBX_STEP1,
				MT8519_TOP_AXI_PROT_EN_2_SET,
				MT8519_TOP_AXI_PROT_EN_2_CLR,
				MT8519_TOP_AXI_PROT_EN_2_STA),
			BUS_PROT_WR(INFRA_TYPE,
				MT8519_TOP_AXI_PROT_EN_2_SSUSBX_STEP2,
				MT8519_TOP_AXI_PROT_EN_2_SET,
				MT8519_TOP_AXI_PROT_EN_2_CLR,
				MT8519_TOP_AXI_PROT_EN_2_STA),
		},
		.caps = MTK_SCPD_ACTIVE_WAKEUP,
	},
};

static const struct scpsys_soc_data mt8519_scpsys_data = {
	.domains_data = scpsys_domain_data_mt8519,
	.num_domains = ARRAY_SIZE(scpsys_domain_data_mt8519),
};

#endif /* __SOC_MEDIATEK_MT8519_PM_DOMAINS_H */


