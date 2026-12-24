// SPDX-License-Identifier: GPL-2.0-only
//
// Copyright (c) 2021 MediaTek Inc.
// Author:Wentao He <wentao.he@mediatek.com>

#include <linux/clk-provider.h>
#include <linux/module.h>
#include <linux/platform_device.h>

#include "clk-mtk.h"
#include "clk-gate.h"

#include <dt-bindings/clock/mt8519-clk.h>

static const struct mtk_gate_regs imp_iic_wrap_peri_cg_regs = {
	.set_ofs = 0xe00,
	.clr_ofs = 0xe00,
	.sta_ofs = 0xe00,
};

#define GATE_IMP_IIC_WRAP_PERI(_id, _name, _parent, _shift)			\
	GATE_MTK(_id, _name, _parent, &imp_iic_wrap_peri_cg_regs, _shift, &mtk_clk_gate_ops_no_setclr)

static const struct mtk_gate imp_iic_wrap_peri_clks[] = {
	GATE_IMP_IIC_WRAP_PERI(CLK_IMP_IIC_WRAP_PERI_AP_CLOCK_I2C3_RO,
		"imp_iic_wrap_peri_ap_clock_i2c3_ro", "infra_ao_i2c_pwr_bclk_set", 0),
	GATE_IMP_IIC_WRAP_PERI(CLK_IMP_IIC_WRAP_PERI_AP_CLOCK_I2C4_RO,
		"imp_iic_wrap_peri_ap_clock_i2c4_ro", "infra_ao_i2c_pwr_bclk_set", 1),
};

static const struct mtk_clk_desc imp_iic_wrap_peri_desc = {
	.clks = imp_iic_wrap_peri_clks,
	.num_clks = ARRAY_SIZE(imp_iic_wrap_peri_clks),
};

static const struct of_device_id of_match_clk_mt8519_imp_iic_wrap_peri[] = {
	{
		.compatible = "mediatek,mt8519-imp_iic_wrap_peri",
		.data = &imp_iic_wrap_peri_desc,
	}, {
		/* sentinel */
	}
};

static struct platform_driver clk_mt8519_imp_iic_wrap_peri_drv = {
	.probe = mtk_clk_simple_probe,
	.driver = {
		.name = "clk-mt8519-imp_iic_wrap_peri",
		.of_match_table = of_match_clk_mt8519_imp_iic_wrap_peri,
	},
};

static int __init clk_mt8519_imp_iic_wrap_peri_init(void)
{
	return platform_driver_register(&clk_mt8519_imp_iic_wrap_peri_drv);
}

static void __exit clk_mt8519_imp_iic_wrap_peri_exit(void)
{
	platform_driver_unregister(&clk_mt8519_imp_iic_wrap_peri_drv);
}

arch_initcall(clk_mt8519_imp_iic_wrap_peri_init);
module_exit(clk_mt8519_imp_iic_wrap_peri_exit);
MODULE_LICENSE("GPL");
