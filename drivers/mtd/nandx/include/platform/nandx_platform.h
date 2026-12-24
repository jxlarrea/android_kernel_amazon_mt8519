/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __NANDX_PLATFORM_H__
#define __NANDX_PLATFORM_H__

/* #define NANDX_RANDOM_SUPPORT */


#ifndef NANDX_DTS_SUPPORT

/****** controller resource defines *******/
#define NAND_NFI_BASE        NFI_BASE
#define NAND_NFIECC_BASE     NFIECC_BASE
#define NAND_NFI_IRQ         78
#define NAND_ECC_IRQ         79

/***** other module resource defines *****/
#define NAND_GPIO_BASE       (IO_PHYS+0x5000)
#define NAND_CLK_BASE        CKSYS_BASE

#define GPIO_MODE7_ADDR      (NAND_GPIO_BASE + 0x250)
#define GPIO_MODE8_ADDR      (NAND_GPIO_BASE + 0x260)
#define GPIO_MODE1_ADDR      (NAND_GPIO_BASE + 0x1F0)
#define GPIO_MODE2_ADDR      (NAND_GPIO_BASE + 0x200)
#define GPIO_DRV1_ADDR       (NAND_GPIO_BASE + 0x740)
#define GPIO_DRV2_ADDR       (NAND_GPIO_BASE + 0x750)

/********** reserved buffer for test ******/
#define NAND_BUF             0x5FA00000
#define NAND_BUF_LEN         0x500000
#define NAND_DATA            0x5FA00000
#define NAND_DATA_R          0x5FB00000
#define NAND_DATA_W          0x5FC00000
#define NAND_DATA_LEN        0x400000
#define NAND_OOB             0x5FE00000
#define NAND_OOB_R           0x5FE00000
#define NAND_OOB_W           0x5FE80000
#define NAND_OOB_LEN         0x100000

void nand_gpio_init(int nand_type, int pinmux_group);
void nand_clock_init(int nand_type, int sel, u32 *rate);
void nand_high_clock_sel(void);
void nand_hard_reset(void);
#endif
void nand_get_resource(struct nfi_resource *res);
int nand_types_support(void);

#endif /* end of __NANDX_PLATFORM_H__ */

