/*
 * mtk_wdt.h
 *
 * Copyright (C) 2018-2022 Amazon.com
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 */

#ifndef __MTK_WDT_H
#define __MTK_WDT_H

#define BOOT_REASON_RPMBPK_BIT_POS 0
#define BOOT_REASON_RECOVERY_BIT_POS 1
#define BOOT_REASON_BOOTLOADER_BIT_POS 2
#define BOOT_REASON_KPOC_BIT_POS 3
#define BOOT_REASON_ENTER_KPOC_BIT_POS 4
#define BOOT_REASON_WMFK_BIT_POS 5
/*
 * These 9 bits of the WDT_NONRST_REG2 is for life cycle reasons
 */

// bit 28 - 26 : life cycle special mode
#define LIFE_CYCLE_SPECIAL_MODE_BIT_MASK                            0x1C000000
#define LIFE_CYCLE_SPECIAL_MODE_LOW_BATTERY_BITS_VALUE              0x04000000
#define LIFE_CYCLE_SPECIAL_MODE_WARM_BOOT_USB_CONNECTED_BITS_VALUE  0x08000000
#define LIFE_CYCLE_SPECIAL_MODE_OTA_BITS_VALUE                      0x0C000000
#define LIFE_CYCLE_SPECIAL_MODE_FACTORY_RESET_BITS_VALUE            0x10000000

// bit 25 - 23 : life cycle warmboot reason
#define LIFE_CYCLE_WARMBOOT_REASON_BIT_MASK                 0x03800000
#define LIFE_CYCLE_WARMBOOT_REASON_KERNEL_PANIC_BITS_VALUE  0x00800000
#define LIFE_CYCLE_WARMBOOT_REASON_KERNEL_WDOG_BITS_VALUE   0x01000000
#define LIFE_CYCLE_WARMBOOT_REASON_HW_WDOG_BITS_VALUE       0x01800000
#define LIFE_CYCLE_WARMBOOT_REASON_SW_BITS_VALUE            0x02000000

// bit 22 - 20 : thermal shutdown reason
#define LIFE_CYCLE_THERMAL_SHUTDOWN_REASON_BIT_MASK         0x00700000
#define LIFE_CYCLE_THERMAL_SHUTDOWN_REASON_SOC_BITS_VALUE   0x00100000
#define LIFE_CYCLE_THERMAL_SHUTDOWN_REASON_SVS_BITS_VALUE   0x00200000
#define LIFE_CYCLE_THERMAL_SHUTDOWN_REASON_CVS_BITS_VALUE   0x00300000
#define LIFE_CYCLE_THERMAL_SHUTDOWN_REASON_CPVS_BITS_VALUE  0x00400000
#define LIFE_CYCLE_THERMAL_SHUTDOWN_REASON_BAVS_BITS_VALUE  0x00500000
#define LIFE_CYCLE_THERMAL_SHUTDOWN_REASON_DVS_BITS_VALUE   0x00600000
#define LIFE_CYCLE_THERMAL_SHUTDOWN_REASON_WIFI_BITS_VALUE  0x00700000

int mtk_read_nonrst_reg2(u32 *value);
int mtk_setbits_nonrst_reg2(u32 bit_mask, u32 value);

#endif
