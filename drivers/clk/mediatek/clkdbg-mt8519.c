// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2021 MediaTek Inc.
// Author: Wentao He<wentao.he@mediatek.com>

#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/seq_file.h>

#include "clkdbg.h"

#define DUMP_INIT_STATE		0

/*
 * clkdbg dump_regs
 */

enum {
	topckgen,
	infracfg_ao,
	pericfg,
	apmixedsys,
	pwrap_mpu,
	nna,
	m4u,
	dramc_ch0_top0,
	dramc_ch1_top0,
	audiodsp,
	imp_iic_wrap_peri,
	msdc0,
	msdc1,
	rv33sys_cfg,
};

#define REGBASE_V(_phys, _id_name) { .phys = _phys, .name = #_id_name }

/*
 * checkpatch.pl ERROR:COMPLEX_MACRO
 *
 * #define REGBASE(_phys, _id_name) [_id_name] = REGBASE_V(_phys, _id_name)
 */

static struct regbase rb[] = {
	[topckgen] = REGBASE_V(0x10000000, topckgen),
	[infracfg_ao] = REGBASE_V(0x10001000, infracfg_ao),
	[pericfg] = REGBASE_V(0x10003000, pericfg),
	[apmixedsys] = REGBASE_V(0x1000C000, apmixedsys),
	[pwrap_mpu] = REGBASE_V(0x1000d000, pwrap_mpu),
	[nna] = REGBASE_V(0x10200000, nna),
	[m4u] = REGBASE_V(0x10209000, m4u),
	[dramc_ch0_top0] = REGBASE_V(0x10228000, dramc_ch0_top0),
	[dramc_ch1_top0] = REGBASE_V(0x10230000, dramc_ch1_top0),
	[audiodsp] = REGBASE_V(0x10680000, audiodsp),
	[imp_iic_wrap_peri] = REGBASE_V(0x11009000, imp_iic_wrap_peri),
	[msdc0] = REGBASE_V(0x11230000, msdc0),
	[msdc1] = REGBASE_V(0x11240000, msdc1),
	[rv33sys_cfg] = REGBASE_V(0x338000, rv33sys_cfg),
};

#define REGNAME(_base, _ofs, _name)	\
	{ .base = &rb[_base], .ofs = _ofs, .name = #_name }

static struct regname rn[] = {
	REGNAME(apmixedsys, 0x038, PLL_TEST_CON0),
	REGNAME(apmixedsys, 0x208, UNIVPLL_CON0),
	REGNAME(apmixedsys, 0x20c, UNIVPLL_CON1),
	REGNAME(apmixedsys, 0x210, UNIVPLL_CON2),
	REGNAME(apmixedsys, 0x214, UNIVPLL_PWR_CON),
	REGNAME(apmixedsys, 0x228, MAINPLL_CON0),
	REGNAME(apmixedsys, 0x22c, MAINPLL_CON1),
	REGNAME(apmixedsys, 0x230, MAINPLL_CON2),
	REGNAME(apmixedsys, 0x234, MAINPLL_PWR_CON),
	REGNAME(apmixedsys, 0x2b0, ULPOSC1PLL_CON0),
	REGNAME(apmixedsys, 0x2b0, ULPOSC1PLL_PWR_CON),
	REGNAME(apmixedsys, 0x2b4, ULPOSC1PLL_CON1),
	REGNAME(apmixedsys, 0x2b8, ULPOSC1PLL_CON2),
	REGNAME(apmixedsys, 0x30c, ARMPLL_CON0),
	REGNAME(apmixedsys, 0x310, ARMPLL_CON1),
	REGNAME(apmixedsys, 0x314, ARMPLL_CON2),
	REGNAME(apmixedsys, 0x318, ARMPLL_PWR_CON),
	REGNAME(apmixedsys, 0x31c, APLL1_CON0),
	REGNAME(apmixedsys, 0x320, APLL1_CON1),
	REGNAME(apmixedsys, 0x324, APLL1_CON2),
	REGNAME(apmixedsys, 0x32c, APLL1_PWR_CON),
	REGNAME(apmixedsys, 0x330, NNAPLL_CON0),
	REGNAME(apmixedsys, 0x334, NNAPLL_CON1),
	REGNAME(apmixedsys, 0x338, NNAPLL_CON2),
	REGNAME(apmixedsys, 0x33c, NNAPLL_PWR_CON),
	REGNAME(apmixedsys, 0x340, MPLL_CON0),
	REGNAME(apmixedsys, 0x344, MPLL_CON1),
	REGNAME(apmixedsys, 0x348, MPLL_CON2),
	REGNAME(apmixedsys, 0x34c, MPLL_PWR_CON),
	REGNAME(apmixedsys, 0x350, MSDCPLL_CON0),
	REGNAME(apmixedsys, 0x354, MSDCPLL_CON1),
	REGNAME(apmixedsys, 0x358, MSDCPLL_CON2),
	REGNAME(apmixedsys, 0x35c, MSDCPLL_PWR_CON),
	REGNAME(apmixedsys, 0x360, APLL2_CON0),
	REGNAME(apmixedsys, 0x364, APLL2_CON1),
	REGNAME(apmixedsys, 0x368, APLL2_CON2),
	REGNAME(apmixedsys, 0x370, APLL2_PWR_CON),
	REGNAME(apmixedsys, 0x374, IPPLL_CON0),
	REGNAME(apmixedsys, 0x378, IPPLL_CON1),
	REGNAME(apmixedsys, 0x37c, IPPLL_CON2),
	REGNAME(apmixedsys, 0x380, IPPLL_PWR_CON),
	REGNAME(apmixedsys, 0x390, DSPPLL_CON0),
	REGNAME(apmixedsys, 0x394, DSPPLL_CON1),
	REGNAME(apmixedsys, 0x398, DSPPLL_CON2),
	REGNAME(apmixedsys, 0x39c, DSPPLL_PWR_CON),
	REGNAME(apmixedsys, 0x3c0, CCIPLL_CON0),
	REGNAME(apmixedsys, 0x3c4, CCIPLL_CON1),
	REGNAME(apmixedsys, 0x3c8, CCIPLL_CON2),
	REGNAME(apmixedsys, 0x3cc, CCIPLL_PWR_CON),
	REGNAME(apmixedsys, 0x790, XTAL_CON0),
	REGNAME(apmixedsys, 0x790, XTAL_PWR_CON),
	REGNAME(apmixedsys, 0x794, XTAL_CON1),
	REGNAME(apmixedsys, 0x798, XTAL_CON2),
	REGNAME(topckgen, 0x040, CLK_CFG_0),
	REGNAME(topckgen, 0x050, CLK_CFG_1),
	REGNAME(topckgen, 0x060, CLK_CFG_2),
	REGNAME(topckgen, 0x070, CLK_CFG_3),
	REGNAME(topckgen, 0x080, CLK_CFG_4),
	REGNAME(topckgen, 0x090, CLK_CFG_5),
	REGNAME(topckgen, 0x0a0, CLK_CFG_6),
	REGNAME(topckgen, 0x0b0, CLK_CFG_7),
	REGNAME(topckgen, 0x0c0, CLK_CFG_8),
	REGNAME(topckgen, 0x0d0, CLK_CFG_9),
	REGNAME(topckgen, 0x228, CLK26CALI_2),
	REGNAME(topckgen, 0x340, CLK_AUDDIV_4),
	REGNAME(rv33sys_cfg, 0x184, RV33_CPU_CFG),
	REGNAME(infracfg_ao, 0x074, PERI_BUS_DCM_CTRL),
	REGNAME(infracfg_ao, 0x090, MODULE_SW_CG_0),
	REGNAME(infracfg_ao, 0x094, MODULE_SW_CG_1),
	REGNAME(infracfg_ao, 0x0ac, MODULE_SW_CG_2),
	REGNAME(infracfg_ao, 0x0c8, MODULE_SW_CG_3),
	REGNAME(infracfg_ao, 0x0d8, MODULE_SW_CG_4),
	REGNAME(infracfg_ao, 0x200, INFRA_TOPAXI_SI0_CTL),
	REGNAME(pericfg, 0x20c, PERIAXI_SI0_CTL),
	REGNAME(pwrap_mpu, 0xe00, AP_CLOCK_CG_RO),
	REGNAME(m4u, 0x004, ECC_ADDR_RW_CLK_CFG),
	REGNAME(dramc_ch0_top0, 0x284, MISC_CG_CTRL0),
	REGNAME(dramc_ch1_top0, 0x284, MISC_CG_CTRL0),
	REGNAME(imp_iic_wrap_peri, 0xe00, AP_CLOCK_CG_RO),
	REGNAME(msdc0, 0x068, MSDC_NEW_RX_CFG),
	REGNAME(msdc0, 0x0b4, PATCH_BIT1),
	REGNAME(msdc1, 0x068, MSDC_NEW_RX_CFG),
	{}
};

static const struct regname *get_all_regnames(void)
{
	return rn;
}

static void __init init_regbase(void)
{
	size_t i;

	for (i = 0; i < ARRAY_SIZE(rb); i++)
		rb[i].virt = ioremap(rb[i].phys, PAGE_SIZE);
}

/*
 * clkdbg fmeter
 */

#include <linux/delay.h>

#define ABS_DIFF(a, b)	((a) > (b) ? (a) - (b) : (b) - (a))

#define FMCLK(_t, _i, _n) { .type = _t, .id = _i, .name = _n }

static const struct fmeter_clk fclks[] = {
	FMCLK(CKGEN,  1, "hd_faxi_ck"),
	FMCLK(CKGEN,  2, "hf_fmem_ck"),
	FMCLK(CKGEN,  3, "f_fuart_ck"),
	FMCLK(CKGEN,  4, "hf_fspi_ck"),
	FMCLK(CKGEN,  5, "hf_fspis_ck"),
	FMCLK(CKGEN,  6, "hf_fmsdc50_0_hclk_ck"),
	FMCLK(CKGEN,  7, "hf_frv33_ck"),
	FMCLK(CKGEN,  8, "hf_fmsdc50_0_ck"),
	FMCLK(CKGEN,  9, "hf_fdvfsrc_ck"),
	FMCLK(CKGEN, 10, "hf_fmsdc30_1_ck"),
	FMCLK(CKGEN, 11, "hf_faudio_ck"),
	FMCLK(CKGEN, 12, "hf_faud_intbus_ck"),
	FMCLK(CKGEN, 13, "hf_hapll1_ck"),
	FMCLK(CKGEN, 14, "hf_hapll2_ck"),
	FMCLK(CKGEN, 15, "hf_fa2sys_ck"),
	FMCLK(CKGEN, 16, "hf_fa1sys_ck"),
	FMCLK(CKGEN, 17, "hf_fasm_l_ck"),
	FMCLK(CKGEN, 18, "hf_fasm_m_ck"),
	FMCLK(CKGEN, 19, "hf_fasm_h_ck"),
	FMCLK(CKGEN, 20, "hf_aud_spdif_in_ck"),
	FMCLK(CKGEN, 21, "hf_faud_1_ck"),
	FMCLK(CKGEN, 22, "hf_faud_2_ck"),
	FMCLK(CKGEN, 23, "f_fssusb_sys_ck"),
	FMCLK(CKGEN, 24, "f_fssusb_xhci_ck"),
	FMCLK(CKGEN, 25, "hf_fspm_ck"),
	FMCLK(CKGEN, 26, "hf_fi2c_ao_ck"),
	FMCLK(CKGEN, 27, "f_fpwm_ck"),
	FMCLK(CKGEN, 28, "hf_fdsp_ck"),
	FMCLK(CKGEN, 29, "hf_fnfi1x_ck"),
	FMCLK(CKGEN, 30, "hf_fspinfi_bclk_ck"),
	FMCLK(CKGEN, 31, "hf_fecc_ck"),
	FMCLK(CKGEN, 32, "hf_fgcpu_ck"),
	FMCLK(CKGEN, 33, "hf_fip0_nna_ck"),
	FMCLK(CKGEN, 34, "hf_fip1_nna_ck"),
	FMCLK(CKGEN, 35, "hf_fadsp_bus_ck"),
	FMCLK(CKGEN, 36, "hg_mcupm_ck"),
	FMCLK(CKGEN, 37, "hf_fi2c_pwr_ck"),
	FMCLK(ABIST,  2, "AD_26M_CLKMON"),
	FMCLK(ABIST,  5, "DA_PLLGP_CPU_CK_MON"),
	FMCLK(ABIST,  6, "tdmin_mclk_i"),
	FMCLK(ABIST,  7, "i2sin_mck_i"),
	FMCLK(ABIST, 10, "AD_SYS_FS26M_CK_pre"),
	FMCLK(ABIST, 11, "armpll_ll_mon_ck"),
	FMCLK(ABIST, 12, "ck_aft_dcm_chb"),
	FMCLK(ABIST, 13, "ck_bfe_dcm_chb"),
	FMCLK(ABIST, 14, "ck_aft_dcm_cha"),
	FMCLK(ABIST, 15, "ck_bfe_dcm_cha"),
	FMCLK(ABIST, 16, "ad_usb20_clk480m_1p"),
	FMCLK(ABIST, 17, "ad_usb20_clk480m"),
	FMCLK(ABIST, 18, "hd_faxi_north_ck"),
	FMCLK(ABIST, 19, "hd_faxi_south_ck"),
	FMCLK(ABIST, 20, "hd_faxi_west_ck"),
	FMCLK(ABIST, 21, "AD_PLLGP_MON_FM_CK"),
	FMCLK(ABIST, 22, "AD_MPLL_208M_CK"),
	FMCLK(ABIST, 23, "AD_APLL2_CK"),
	FMCLK(ABIST, 24, "AD_APLL1_CK"),
	FMCLK(ABIST, 25, "AD_NNAPLL_CK"),
	FMCLK(ABIST, 26, "AD_USB20_192M_CK"),
	FMCLK(ABIST, 27, "AD_UNIVPLL_CK"),
	FMCLK(ABIST, 28, "AD_MAINPLL_CK"),
	FMCLK(ABIST, 29, "AD_ARMPLL_CK"),
	FMCLK(ABIST, 30, "AD_CCIPLL_CORE_CK950M"),
	FMCLK(ABIST, 31, "AD_ULPOSC1_SYNC_CK"),
	FMCLK(ABIST, 32, "AD_ULPOSC1_CK"),
	FMCLK(ABIST, 33, "AD_IPPLL_CK"),
	FMCLK(ABIST, 34, "AD_DSPPLL_CK"),
	FMCLK(ABIST, 35, "AD_MSDCPLL_416M_CK"),
	FMCLK(ABIST, 36, "AD_MAIN_H546M_CKK"),
	FMCLK(ABIST, 37, "AD_MAIN_H364M_CK"),
	FMCLK(ABIST, 38, "AD_MAIN_H218P4M_CK"),
	FMCLK(ABIST, 39, "AD_MAIN_H156M_CK"),
	FMCLK(ABIST, 40, "AD_UNIV_624M_CK"),
	FMCLK(ABIST, 41, "AD_UNIV_416M_CK"),
	FMCLK(ABIST, 42, "AD_UNIV_499P2M_CK"),
	FMCLK(ABIST, 43, "AD_UNIV_356P6M_CK"),
	FMCLK(ABIST, 44, "DA_USB20_48M_CK"),
	FMCLK(ABIST, 45, "DA_USB20_48M_CK_1P"),
	FMCLK(ABIST, 46, "DA_MPLL_104M_DIV_CK"),
	FMCLK(ABIST, 47, "DA_MPLL_52M_DIV_CK"),
	FMCLK(ABIST, 48, "hf_faud_i2s0_m_ck"),
	FMCLK(ABIST, 49, "hf_faud_i2s1_m_ck"),
	FMCLK(ABIST, 50, "hf_faud_i2s2_m_ck"),
	FMCLK(ABIST, 51, "hf_faud_i2s3_m_ck"),
	FMCLK(ABIST, 52, "hf_faud_tdmout_m_ck"),
	FMCLK(ABIST, 53, "hf_faud_tdmout_b_ck"),
	FMCLK(ABIST, 54, "hf_faud_tdmin_m_ck"),
	FMCLK(ABIST, 55, "hf_faud_tdmin_b_ck"),
	FMCLK(ABIST, 56, "hf_faud_spdif_m_ck"),
	FMCLK(ABIST, 57, "hf_fi2si1_mck"),
	FMCLK(ABIST, 58, "hf_ftdmin_mck"),
	FMCLK(ABIST, 59, "hf_fi2so1_mck"),
	{}
};

#define CLK_MISC_CFG_0	(rb[topckgen].virt + 0x104)
#define CLK_DBG_CFG		(rb[topckgen].virt + 0x10C)
#define CLK26CALI_0		(rb[topckgen].virt + 0x220)
#define CLK26CALI_1		(rb[topckgen].virt + 0x224)

#define PLL_TEST_CON0		(rb[apmixedsys].virt + 0x038)

unsigned int mt_get_abist_freq(int k1, unsigned int ID)
{
	int output = 0, i = 0;
	unsigned int temp, clk26cali_0, clk_dbg_cfg,
				clk_misc_cfg_0, clk26cali_1;

	//enale armpll fmeter
	clk_writel(PLL_TEST_CON0, clk_readl(PLL_TEST_CON0) | 0x1);

	clk_dbg_cfg = clk_readl(CLK_DBG_CFG);
	//sel abist_cksw and enable freq meter sel abist
	clk_writel(CLK_DBG_CFG,
		(clk_dbg_cfg & 0xFFC0FFFC)|(ID << 16));

	clk_misc_cfg_0 = clk_readl(CLK_MISC_CFG_0);
	// select divider
	clk_writel(CLK_MISC_CFG_0,
		(clk_misc_cfg_0 & 0x00FFFFFF) | (k1 << 24));

	clk26cali_0 = clk_readl(CLK26CALI_0);
	clk26cali_1 = clk_readl(CLK26CALI_1);
	// bit[12] = 1, enable fmeter
	clk_writel(CLK26CALI_0,
		(clk_readl(CLK26CALI_0) & ~0x1000) | 0x1000);
	// bit[4] = 1, start fmeter
	clk_writel(CLK26CALI_0,
		(clk_readl(CLK26CALI_0) & ~0x10) | 0x10);

	/* wait frequency meter finish */
	while (clk_readl(CLK26CALI_0) & 0x10) {
		udelay(30);
		i++;
		if (i > 10)
			break;
	}

	temp = clk_readl(CLK26CALI_1) & 0xFFFF;
	output = ((temp * 26000)) / 1024; // Khz

	clk_writel(CLK_DBG_CFG, clk_dbg_cfg);
	clk_writel(CLK_MISC_CFG_0, clk_misc_cfg_0);
	clk_writel(CLK26CALI_0, clk26cali_0);
	clk_writel(CLK26CALI_1, clk26cali_1);

	if (i > 10)
		return 0;
	else
		return (output * (k1 + 1));
}

static unsigned int mt_get_ckgen_freq(int k1, unsigned int ID)
{
	int output = 0, i = 0;
	unsigned int temp, clk26cali_0, clk_dbg_cfg,
				clk_misc_cfg_0, clk26cali_1;

	clk_dbg_cfg = clk_readl(CLK_DBG_CFG);
	//sel ckgen_cksw[22] and enable freq meter sel ckgen
	clk_writel(CLK_DBG_CFG,
			(clk_dbg_cfg & 0xFFFF80FC)|(ID << 8)|(0x1));

	clk_misc_cfg_0 = clk_readl(CLK_MISC_CFG_0);
	clk_writel(CLK_MISC_CFG_0, (clk_misc_cfg_0 & 0x00FFFFFF));

	clk26cali_0 = clk_readl(CLK26CALI_0);
	clk26cali_1 = clk_readl(CLK26CALI_1);
	// bit[12] = 1, enable fmeter
	clk_writel(CLK26CALI_0,
		(clk_readl(CLK26CALI_0) & ~0x1000) | 0x1000);
	// bit[4] = 1, start fmeter
	clk_writel(CLK26CALI_0,
		(clk_readl(CLK26CALI_0) & ~0x10) | 0x10);

	/* wait frequency meter finish */
	while (clk_readl(CLK26CALI_0) & 0x10) {
		mdelay(10);
		i++;
		if (i > 10)
			break;
	}

	temp = clk_readl(CLK26CALI_1) & 0xFFFF;
	output = ((temp * 26000)) / 1024; // Khz

	clk_writel(CLK_DBG_CFG, clk_dbg_cfg);
	clk_writel(CLK_MISC_CFG_0, clk_misc_cfg_0);
	clk_writel(CLK26CALI_0, clk26cali_0);
	clk_writel(CLK26CALI_1, clk26cali_1);

	if (i > 10)
		return 0;
	else
		return output;
}

u32 fmeter_freq(enum FMETER_TYPE type, int clk)
{
	if (type == ABIST)
		return mt_get_abist_freq(3, clk);
	else if (type == CKGEN)
		return mt_get_ckgen_freq(0, clk);

	return 0;
}

static u32 measure_stable_fmeter_freq(enum FMETER_TYPE type, int clk)
{
	u32 last_freq = 0;
	u32 freq = fmeter_freq(type, clk);
	u32 maxfreq = max(freq, last_freq);

	while (maxfreq > 0 && ABS_DIFF(freq, last_freq) * 100 / maxfreq > 10) {
		last_freq = freq;
		freq = fmeter_freq(type, clk);
		maxfreq = max(freq, last_freq);
	}

	return freq;
}

static const struct fmeter_clk *get_all_fmeter_clks(void)
{
	return fclks;
}

static u32 fmeter_freq_op(const struct fmeter_clk *fclk)
{
	if (fclk->type)
		return measure_stable_fmeter_freq(fclk->type, fclk->id);

	return 0;
}

/*
 * clkdbg dump_state
 */

static const char * const clk_names[] = {
	"axi_sel",
	"mem_sel",
	"uart_sel",
	"spi_sel",
	"spis_sel",
	"msdc50_0_h_sel",
	"rv33_sel",
	"msdc50_0_sel",
	"dvfsrc_sel",
	"msdc30_1_sel",
	"audio_sel",
	"aud_intbus_sel",
	"apll1_sel",
	"apll2_sel",
	"a2sys_sel",
	"a1sys_sel",
	"asm_l_sel",
	"asm_m_sel",
	"asm_h_sel",
	"ud_spdif_in_sel",
	"aud_1_sel",
	"aud_2_sel",
	"ssusb_sys_sel",
	"ssusb_xhci_sel",
	"spm_sel",
	"i2c_ao_sel",
	"pwm_sel",
	"dsp_sel",
	"nfi1x_sel",
	"spinfi_bclk_sel",
	"ecc_sel",
	"gcpu_sel",
	"ip0_nna_sel",
	"ip1_nna_sel",
	"adsp_bus_sel",
	"cupm_sel",
	"i2c_pwr_sel",
	"clkrtc_sel",
	"i2si1_mck_pre",
	"tdmin_mck_pre",
	"i2so1_mck_pre",
	"syspll_d2",
	"syspll1_d2",
	"syspll1_d4",
	"syspll1_d8",
	"syspll_d3",
	"syspll2_d2",
	"syspll2_d4",
	"syspll2_d8",
	"syspll_d5",
	"syspll3_d4",
	"syspll_d7",
	"syspll4_d2",
	"univpll_d4",
	"univpll1_d2",
	"univpll1_d4",
	"univpll1_d8",
	"univpll_d6",
	"univpll2_d2",
	"univpll2_d4",
	"univpll2_d8",
	"univpll_d5",
	"univpll3_d4",
	"univpll3_d8",
	"sys_26m_d2",
	"clkrtc_int",
	"msdcpll_ck",
	"msdcpll_d2",
	"msdcpll_d4",
	"apll1_ck",
	"apll1_d2",
	"apll1_d3",
	"apll1_d4",
	"apll1_d8",
	"apll1_d16",
	"apll2_ck",
	"apll2_d2",
	"apll2_d3",
	"apll2_d4",
	"apll2_d8",
	"apll2_d16",
	"ulposc1_d2",
	"ulposc1_d10",
	"mpll_d2",
	"mpll_d4",
	"dsppll_ck",
	"dsppll_d2",
	"dsppll_d4",
	"ippll_ck",
	"ippll_d2",
	"ippll_d3",
	"ippll_d4",
	"ippll_d8",
	"nnapll_ck",
	"nnapll_d2",
	"nnapll_d4",
	"nnapll_d8",
	"bist2fpc_ck",
	"armpll_divider_pll1_ck",
	"armpll_divider_pll2_ck",
	"i2si1_mck",
	"tdmin_mck",
	"i2so1_mck",
	"_free_26m",
	"armpll_divider_pll1",
	"armpll_divider_pll2",
	"mpll_104m_en",
	"mpll_52m_en",
	"ulposc1_d10_en",
	"bist2fpc",
	"rg_ssusb_ref",
	"rg_ssusb_phy_ref",
	"clkrtc_int_en",
	"apll1_d3_en",
	"apll2_d3_en",
	"ippll_d3_en",
	"ipsys_f26m_cgen",
	"apll12_div7",
	"apll12_div8",
	"apll12_div9",
	"faud_1_cgen",
	"faud_2_cgen",
	"ssusb_u2_phy_ref_1p",
	"infra_ao_topaxi_disable",
	"infra_ao_sej_set",
	"infra_ao_apxgpt_set",
	"infra_ao_icusb_set",
	"infra_ao_therm_set",
	"infra_ao_pwm1_set",
	"infra_ao_pwm2_set",
	"infra_ao_pwm3_set",
	"infra_ao_pwm4_set",
	"infra_ao_pwm5_set",
	"infra_ao_pwm_set",
	"infra_ao_uart0_set",
	"infra_ao_uart1_set",
	"infra_ao_uart2_set",
	"infra_ao_cq_dma_fpc_set",
	"infra_ao_spi_set",
	"infra_ao_msdc0_set",
	"infra_ao_msdc1_set",
	"infra_ao_dvfsrc_set",
	"infra_ao_gcpu_set",
	"infra_ao_auxadc_set",
	"infra_ao_cpum_set",
	"infra_ao_auxadc_md_set",
	"infra_ao_pemi_idle_infra_h_ck",
	"infra_ao_ap_dma_set",
	"infra_ao_device_apc_set",
	"infra_ao_debugsys_set",
	"infra_ao_audio_set",
	"infra_ao_emi_set",
	"infra_ao_pemi_set",
	"infra_ao_pemi_idle_h_ck",
	"infra_ao_dramc_f26m_set",
	"infra_ao_pwm_fbclk6_set",
	"infra_ao_pwm_fbclk7_set",
	"infra_ao_i2c_pwr_bclk_set",
	"infra_ao_spis_set",
	"infra_ao_cq_dma_set",
	"infra_ao_bist2fpc_set",
	"infra_ao_ap_msdc0_set",
	"infra_ao_md_msdc0_set",
	"infra_ao_msdc0_src_set",
	"infra_ao_msdc1_src_set",
	"infra_ao_sej_f13m_set",
	"infra_ao_irrx_peri_26m_set",
	"infra_ao_irrx_peri_32k_set",
	"infra_ao_i2c0_bclk_ck",
	"infra_ao_iic_ao_bclk_set",
	"infra_ao_iic_peri_bclk_set",
	"infra_ao_nfi_bclk_set",
	"infra_ao_nfiecc_bclk_set",
	"infra_ao_nfi_h_set",
	"infra_ao_ssusb_sys_set",
	"infra_ao_ssusb_xhci_set",
	"infra_ao_nfi_infra_bclk_set",
	"infra_ao_infra_spis_set",
	"infra_ao_peri_force",
	"pericfg_periaxi_disable",
	"armpll",
	"ccipll",
	"mainpll",
	"univpll",
	"msdcpll",
	"apll1",
	"apll2",
	"mpll",
	"ippll",
	"nnapll",
	"dsppll",
	"xtal",
	"ulposc1pll",
	"pwrap_mpu_ap_clock_i2c0_ro",
	"pwrap_mpu_ap_clock_i2c1_ro",
	"pwrap_mpu_ap_clock_i2c2_ro",
	"nna0_enballe",
	"nna1_enballe",
	"nna_26m_clk",
	"nna_emi_clk",
	"nna_axi_clk",
	"m4u_rw_eclk_en",
	"dramc_ch0_top0_nao_f_off_0",
	"dramc_ch1_top0_nao_f_off_1",
	"aud_src_mem_asrc1",
	"aud_src_mem_asrc2",
	"aud_src_mem_asrc3",
	"aud_src_mem_asrc4",
	"aud_src_asrc_brg",
	"aud_afe",
	"aud_lrck_cnt",
	"aud_spdifin_tuner_apll_ck",
	"aud_spdifin_tuner_dbg_ck",
	"aud_uplink_tml",
	"aud_apll1_tuner_ck",
	"aud_apll2_tuner_ck",
	"aud_apll_ck",
	"aud_apll2_ck",
	"aud_dac",
	"aud_dac_predis",
	"aud_tml",
	"aud_adc",
	"aud_ahb_idle_ext",
	"aud_ahb_idle_en",
	"aud_a1sys_hp_ck",
	"aud_afe_dmic1_26m_ul_hop_bclk_ck",
	"aud_afe_dmic2_26m_ul_hop_bclk_ck",
	"aud_afe_dmic3_26m_ul_hop_bclk_ck",
	"aud_afe_dmic4_26m_ul_hop_bclk_ck",
	"aud_afe_26m_dmic_tm_ck",
	"aud_i2sin",
	"aud_tdm_in",
	"aud_i2s_out",
	"aud_tdm_out",
	"aud_asrc11",
	"aud_asrc12",
	"aud_multi_in",
	"aud_intdir",
	"aud_a1sys",
	"aud_a2sys",
	"aud_afe_conn",
	"aud_pcmif",
	"aud_gasrc0",
	"aud_gasrc1",
	"aud_gasrc2",
	"aud_gasrc3",
	"aud_memif_ul1",
	"aud_memif_ul2",
	"aud_memif_ul3",
	"aud_memif_ul4",
	"aud_memif_ul5",
	"aud_memif_ul8",
	"aud_memif_ul9",
	"aud_memif_ul10",
	"aud_memif_dl2",
	"aud_memif_dl3",
	"aud_memif_dl6",
	"aud_memif_dl7",
	"aud_memif_dl8",
	"aud_memif_dl10",
	"adsp_core",
	"adsp_coredbg_en",
	"adsp_timer_en",
	"adsp_dma_en",
	"adsp_uart_en",
	"adsp_uart_bclk",
	"msdc0_msdc_new_rx_path_sel_0",
	"msdc0_axi_wrap_cken",
	"msdc1_msdc_new_rx_path_sel_1",
	"rv33sys_cfg_cpu",
};

static const char * const *get_all_clk_names(void)
{
	return clk_names;
}

/*
 * clkdbg pwr_status
 */

static const char * const *get_pwr_names(void)
{
	static const char * const pwr_names[] = {
		[0] = "IFR",
		[1] = "DPY",
		[2] = "AUDIO",
		[3]  = "",
		[4]  = "",
		[5]  = "",
		[6]  = "",
		[7]  = "",
		[8]  = "",
		[9]  = "IP0",
		[10] = "IP1",
		[11] = "U2MAC_P1",
		[12] = "U2PHY_P0",
		[13] = "U2PHY_P1",
		[14] = "RV33",
		[15] = "ASRC",
		[16] = "ADSP_TOP",
		[17] = "ADSP_INFRA",
		[18] = "ADSP_AO",
		[19] = "MCUPM",
		[20] = "DPY2",
		[21] = "",
		[22] = "",
		[23] = "",
		[24] = "",
		[25] = "",
		[26] = "",
		[27] = "",
		[28] = "",
		[29] = "",
		[30] = "",
		[31] = "",
		[32] = NULL,
	};

	return pwr_names;
}

static u32 _get_pwr_status(u32 pwr_sta_ofs, u32 pwr_sta_2nd_ofs)
{
	static void __iomem *scpsys_base, *pwr_sta, *pwr_sta_2nd;

	scpsys_base = ioremap(0x10006000, PAGE_SIZE);
	pwr_sta = scpsys_base + pwr_sta_ofs;
	pwr_sta_2nd = scpsys_base + pwr_sta_2nd_ofs;

	return clk_readl(pwr_sta) & clk_readl(pwr_sta_2nd);
}

static u32 *get_all_pwr_status(void)
{
	static struct regs {
		u32 pwr_sta_ofs;
		u32 pwr_sta_2nd_ofs;
	} g[] = {
		{0xeec, 0xef0},
	};

	static u32 pwr_sta[PWR_STA_GROUP_NR];
	int i;

	for (i = 0; i < PWR_STA_GROUP_NR; i++)
		pwr_sta[i] = _get_pwr_status(g[i].pwr_sta_ofs, g[i].pwr_sta_2nd_ofs);

	return pwr_sta;
}

/*
 * clkdbg dump_clks
 */

static void setup_provider_clk(struct provider_clk *pvdck)
{
	static const struct {
		const char *pvdname;
		u32 pwr_mask;
	} pvd_pwr_mask[] = {
		{"adspsys", BIT(18)},
		{"nnasys", BIT(9) | BIT(10)},
		{"rv33sys", BIT(14)},
	};

	size_t i;
	const char *pvdname = pvdck->provider_name;

	if (pvdname == NULL)
		return;

	for (i = 0; i < ARRAY_SIZE(pvd_pwr_mask); i++) {
		if (strcmp(pvdname, pvd_pwr_mask[i].pvdname) == 0) {
			pvdck->pwr_mask = pvd_pwr_mask[i].pwr_mask;
			return;
		}
	}
}

static struct device_node *get_power_controller(void)
{
	return of_find_compatible_node(NULL, NULL, "mediatek,mt8519-power-controller");
}

/*
 * init functions
 */

static struct clkdbg_ops clkdbg_mt8519_ops = {
	.get_all_fmeter_clks = get_all_fmeter_clks,
	.fmeter_freq = fmeter_freq_op,
	.get_all_regnames = get_all_regnames,
	.get_all_clk_names = get_all_clk_names,
	.get_pwr_names = get_pwr_names,
	.setup_provider_clk = setup_provider_clk,
	.get_all_pwr_status = get_all_pwr_status,
	.get_power_controller = get_power_controller,
};

static int __init clkdbg_mt8519_init(void)
{
	if (of_machine_is_compatible("mediatek,mt8519") == 0)
		return -ENODEV;

	init_regbase();
	set_clkdbg_ops(&clkdbg_mt8519_ops);

#if DUMP_INIT_STATE
	print_regs();
	print_fmeter_all();
#endif /* DUMP_INIT_STATE */

	return 0;
}

static void __exit clkdbg_mt8519_exit(void)
{
}

module_init(clkdbg_mt8519_init);
module_exit(clkdbg_mt8519_exit);
MODULE_LICENSE("GPL");
