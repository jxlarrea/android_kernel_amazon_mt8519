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

static const struct mtk_gate_regs rv33sys_cfg_cg_regs = {
	.set_ofs = 0x184,
	.clr_ofs = 0x184,
	.sta_ofs = 0x184,
};

#define GATE_RV33SYS_CFG_FLAGS(_id, _name, _parent, _shift, _flags)		\
	GATE_MTK_FLAGS(_id, _name, _parent, &rv33sys_cfg_cg_regs, _shift,	\
			&mtk_clk_gate_ops_no_setclr_inv, _flags)

static const struct mtk_gate rv33sys_cfg_clks[] = {
	GATE_RV33SYS_CFG_FLAGS(CLK_RV33SYS_CFG_CPU_EN, "rv33sys_cfg_cpu",
		"rv33_sel", 0, CLK_IS_CRITICAL),
};

static const struct mtk_clk_desc rv33sys_cfg_desc = {
	.clks = rv33sys_cfg_clks,
	.num_clks = ARRAY_SIZE(rv33sys_cfg_clks),
};

static const struct of_device_id of_match_clk_mt8519_rv33sys_cfg[] = {
	{
		.compatible = "mediatek,mt8519-rv33sys_cfg",
		.data = &rv33sys_cfg_desc,
	}, {
		/* sentinel */
	}
};

static struct platform_driver clk_mt8519_rv33sys_cfg_drv = {
	.probe = mtk_clk_simple_probe,
	.driver = {
		.name = "clk-mt8519-rv33sys_cfg",
		.of_match_table = of_match_clk_mt8519_rv33sys_cfg,
	},
};

static int __init clk_mt8519_rv33sys_cfg_init(void)
{
	return platform_driver_register(&clk_mt8519_rv33sys_cfg_drv);
}

static void __exit clk_mt8519_rv33sys_cfg_exit(void)
{
	platform_driver_unregister(&clk_mt8519_rv33sys_cfg_drv);
}

arch_initcall(clk_mt8519_rv33sys_cfg_init);
module_exit(clk_mt8519_rv33sys_cfg_exit);
MODULE_LICENSE("GPL");
