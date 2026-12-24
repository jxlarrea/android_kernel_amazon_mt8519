/* SPDX-License-Identifier: GPL-2.0 */

/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __ADSP_REG_H
#define __ADSP_REG_H

#include "adsp_helper.h"
#include "adsp_reg.h"

#define DSP_REG_BASE         (get_adsp_reg_base())
#define DSP_MBOX0_REG_BASE   (get_mbox_reg_base())
#define DSP_SECURE_REG_BASE  (get_secure_reg_base())

/*****************************************************************************
 *                  R E G I S T E R       TABLE
 *****************************************************************************/
#define ADSP_CFGREG_SW_RSTN  (DSP_REG_BASE + 0x0000)
    #define SW_RSTN_C0        4
    #define SW_DBG_RSTN_C0    0
#define ADSP_HIFI_IO_CONFIG  (DSP_REG_BASE + 0x000c)
    #define RUNSTALL          31
    #define TRACEMEMREADY     15
#define DSP_PDEBUGPC         (DSP_REG_BASE + 0x013c)
#define DSP_RESET_SW         (DSP_REG_BASE + 0x0024)
#define ADSP_IRQ_MASK        (DSP_REG_BASE + 0x0030)
#define ADSP_DVFSRC_REQ      (DSP_REG_BASE + 0x0040)
#define ADSP_DDREN_REQ_0     (DSP_REG_BASE + 0x0044)
#define ADSP_WDT_CON_C0      (DSP_REG_BASE + 0x007c)
#define DSP_SRAM_PD_SW1      (DSP_REG_BASE + 0x00d8)
#define DSP_SRAM_PD_SW2      (DSP_REG_BASE + 0x00dc)
#define DSP_RG_INT2CIRQ      GPR_RW_REG20             // TBD
#define DSP_AUDIO_DSP_DEBUG_SEL          (DSP_REG_BASE + 0x022C)
#define DSP_AUDIO_DSP_SHARED_IRAM        (DSP_REG_BASE + 0x02E4)
#define DSP_AUDIO_DSP_CKCTRL_P2P_CK_CON  (DSP_REG_BASE + 0x02F0)
#define ADSP_SEMAPHORE       (DSP_REG_BASE + 0x0064)   // TBD
#define DSP_RESERVED_1       (DSP_REG_BASE + 0x03f4)   // TBD
#define GPR_RW_REG20         (DSP_REG_BASE + 0x0490)
#define GPR_RW_REG27         (DSP_REG_BASE + 0x04ac)
#define ADSP_LOGGER_REG      GPR_RW_REG27
    #define BIT_LOGGER_TO_DRAM           (1 << 0)

#define ADSP_HIFI5_PRID      (DSP_SECURE_REG_BASE + 0x0)
#define ADSP_HIFI5_ALTVEC_C0 (DSP_SECURE_REG_BASE + 0x004)
#define ADSP_ALTVECSEL       (DSP_SECURE_REG_BASE + 0x00c)

#define DSP_MBOX0_IN_CMD                (DSP_MBOX0_REG_BASE + 0x100)
#define DSP_MBOX0_IN_CMD_CLR            (DSP_MBOX0_REG_BASE + 0x108)
#define DSP_MBOX0_OUT_CMD               (DSP_MBOX0_REG_BASE + 0x104)
#define DSP_MBOX0_OUT_CMD_CLR           (DSP_MBOX0_REG_BASE + 0x10c)

/* MBOX REG*/
#define ADSP_MBOX_NUM                   (5)
#define ARM_DSP_SRAM_BASE               (0x10800000)
#define ADSP_MAILBOX0_BASE              (ARM_DSP_SRAM_BASE)
#define ADSP_MAILBOX1_BASE              (ARM_DSP_SRAM_BASE + 0x100)
#define ADSP_MAILBOX2_BASE              (ARM_DSP_SRAM_BASE + 0x200)
#define ADSP_MAILBOX3_BASE              (ARM_DSP_SRAM_BASE + 0x300)
#define ADSP_MAILBOX4_BASE              (ARM_DSP_SRAM_BASE + 0x400)

#define STATE_MBOX_AP_INIT_DONE         (0x10AD0001)
#define STATE_MBOX_ADSP_INIT_DONE       (0x10AD0002)
#define STATE_MBOX_AP_SEND_DONE         (0x10AD0003)
#define STATE_MBOX_ADSP_SEND_DONE       (0x10AD0004)
#define STATE_MBOX_ALL_DONE             (0xCAFEF00D)
#define STATE_MBOX_CASE_DONE            (0xCA5E0000)
#define MBOX_TEST_VALUE                 (0xB04E5000)

#define DSP_BASE_REG                    (0x10680000)
#define ADSP_MAILBOX0_REGBASE           (DSP_BASE_REG + 0x6000)
#define ADSP_MAILBOX0_SET_IN_INT        (ADSP_MAILBOX0_REGBASE + 0x100)
#define ADSP_MAILBOX0_SET_OU_INT        (ADSP_MAILBOX0_REGBASE + 0x104)
#define ADSP_MAILBOX0_CLR_IN_INT        (ADSP_MAILBOX0_REGBASE + 0x108)
#define ADSP_MAILBOX0_CLR_OU_INT        (ADSP_MAILBOX0_REGBASE + 0x10C)
#define ADSP_MAILBOX1_REGBASE           (DSP_BASE_REG + 0x7000)
#define ADSP_MAILBOX1_SET_IN_INT        (ADSP_MAILBOX1_REGBASE + 0x100)
#define ADSP_MAILBOX1_SET_OU_INT        (ADSP_MAILBOX1_REGBASE + 0x104)
#define ADSP_MAILBOX1_CLR_IN_INT        (ADSP_MAILBOX1_REGBASE + 0x108)
#define ADSP_MAILBOX1_CLR_OU_INT        (ADSP_MAILBOX1_REGBASE + 0x10C)
#define ADSP_MAILBOX2_REGBASE           (DSP_BASE_REG + 0x8000)
#define ADSP_MAILBOX2_SET_IN_INT        (ADSP_MAILBOX2_REGBASE + 0x100)
#define ADSP_MAILBOX2_SET_OU_INT        (ADSP_MAILBOX2_REGBASE + 0x104)
#define ADSP_MAILBOX2_CLR_IN_INT        (ADSP_MAILBOX2_REGBASE + 0x108)
#define ADSP_MAILBOX2_CLR_OU_INT        (ADSP_MAILBOX2_REGBASE + 0x10C)
#define ADSP_MAILBOX3_REGBASE           (DSP_BASE_REG + 0x9000)
#define ADSP_MAILBOX3_SET_IN_INT        (ADSP_MAILBOX3_REGBASE + 0x100)
#define ADSP_MAILBOX3_SET_OU_INT        (ADSP_MAILBOX3_REGBASE + 0x104)
#define ADSP_MAILBOX3_CLR_IN_INT        (ADSP_MAILBOX3_REGBASE + 0x108)
#define ADSP_MAILBOX3_CLR_OU_INT        (ADSP_MAILBOX3_REGBASE + 0x10C)
#define ADSP_MAILBOX4_REGBASE           (DSP_BASE_REG + 0xA000)
#define ADSP_MAILBOX4_SET_IN_INT        (ADSP_MAILBOX4_REGBASE + 0x100)
#define ADSP_MAILBOX4_SET_OU_INT        (ADSP_MAILBOX4_REGBASE + 0x104)
#define ADSP_MAILBOX4_CLR_IN_INT        (ADSP_MAILBOX4_REGBASE + 0x108)
#define ADSP_MAILBOX4_CLR_OU_INT        (ADSP_MAILBOX4_REGBASE + 0x10C)

#define DSP_MBOX0_REMAP                 (DSP_BASE_REG + 0xF000 + 0x0060)
#define DSP_MBOX1_REMAP                 (DSP_BASE_REG + 0xF000 + 0x0064)
#define DSP_MBOX2_REMAP                 (DSP_BASE_REG + 0xF000 + 0x0068)
#define DSP_MBOX3_REMAP                 (DSP_BASE_REG + 0xF000 + 0x006c)
#define DSP_MBOX4_REMAP                 (DSP_BASE_REG + 0xF000 + 0x0070)
#define ADSP_CFGREG_RSV_RW_REG4         (DSP_BASE_REG + 0x009c)
#define DSP_MBOX_CON                    (DSP_BASE_REG + 0xF000 + 0x0074)
#define ADSP_CFGREG_RSV_RW_REG2         (DSP_BASE_REG + 0x0094)
#endif
