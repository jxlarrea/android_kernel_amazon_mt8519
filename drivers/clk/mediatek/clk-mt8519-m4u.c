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

static const struct mtk_gate_regs m4u_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x4,
	.sta_ofs = 0x4,
};

#define GATE_M4U(_id, _name, _parent, _shift)			\
	GATE_MTK(_id, _name, _parent, &m4u_cg_regs, _shift, &mtk_clk_gate_ops_no_setclr_inv)

static const struct mtk_gate m4u_clks[] = {
	GATE_M4U(CLK_M4U_RG_RW_ECLK_EN, "m4u_rw_eclk_en", "ecc_sel", 0),
};

static const struct mtk_clk_desc m4u_desc = {
	.clks = m4u_clks,
	.num_clks = ARRAY_SIZE(m4u_clks),
};

static const struct of_device_id of_match_clk_mt8519_m4u[] = {
	{
		.compatible = "mediatek,mt8519-m4u",
		.data = &m4u_desc,
	}, {
		/* sentinel */
	}
};

static struct platform_driver clk_mt8519_m4u_drv = {
	.probe = mtk_clk_simple_probe,
	.driver = {
		.name = "clk-mt8519-m4u",
		.of_match_table = of_match_clk_mt8519_m4u,
	},
};

static int __init clk_mt8519_m4u_init(void)
{
	return platform_driver_register(&clk_mt8519_m4u_drv);
}

static void __exit clk_mt8519_m4u_exit(void)
{
	platform_driver_unregister(&clk_mt8519_m4u_drv);
}

arch_initcall(clk_mt8519_m4u_init);
module_exit(clk_mt8519_m4u_exit);
MODULE_LICENSE("GPL");
