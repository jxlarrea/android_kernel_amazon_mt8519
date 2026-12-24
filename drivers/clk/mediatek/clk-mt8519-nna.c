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

static const struct mtk_gate_regs nna0_cg_regs = {
	.set_ofs = 0x100,
	.clr_ofs = 0x100,
	.sta_ofs = 0x100,
};

static const struct mtk_gate_regs nna1_cg_regs = {
	.set_ofs = 0x108,
	.clr_ofs = 0x108,
	.sta_ofs = 0x108,
};

static const struct mtk_gate_regs nna3_cg_regs = {
	.set_ofs = 0xfc,
	.clr_ofs = 0xfc,
	.sta_ofs = 0xfc,
};

#define GATE_NNA0(_id, _name, _parent, _shift)			\
	GATE_MTK(_id, _name, _parent, &nna0_cg_regs, _shift, &mtk_clk_gate_ops_no_setclr_inv)

#define GATE_NNA1(_id, _name, _parent, _shift)			\
	GATE_MTK(_id, _name, _parent, &nna1_cg_regs, _shift, &mtk_clk_gate_ops_no_setclr_inv)

#define GATE_NNA3(_id, _name, _parent, _shift)			\
	GATE_MTK(_id, _name, _parent, &nna3_cg_regs, _shift, &mtk_clk_gate_ops_no_setclr_inv)

static const struct mtk_gate nna_clks[] = {
	/* NNA0 */
	GATE_NNA0(CLK_NNA_EMI, "nna_emi_clk", "mem_466m_sel", 0),
	/* NNA1 */
	GATE_NNA1(CLK_NNA_AXI, "nna_axi_clk", "axi_sel", 0),
	/* NNA3 */
	GATE_NNA3(CLK_NNA_26M, "nna_26m_clk", "ipsys_f26m_cgen", 0),
};

static const struct mtk_clk_desc nna_desc = {
	.clks = nna_clks,
	.num_clks = ARRAY_SIZE(nna_clks),
};

static const struct of_device_id of_match_clk_mt8519_nna[] = {
	{
		.compatible = "mediatek,mt8519-nna",
		.data = &nna_desc,
	}, {
		/* sentinel */
	}
};

static struct platform_driver clk_mt8519_nna_drv = {
	.probe = mtk_clk_simple_probe,
	.driver = {
		.name = "clk-mt8519-nna",
		.of_match_table = of_match_clk_mt8519_nna,
	},
};

static int __init clk_mt8519_nna_init(void)
{
	return platform_driver_register(&clk_mt8519_nna_drv);
}

static void __exit clk_mt8519_nna_exit(void)
{
	platform_driver_unregister(&clk_mt8519_nna_drv);
}

arch_initcall(clk_mt8519_nna_init);
module_exit(clk_mt8519_nna_exit);
MODULE_LICENSE("GPL");
