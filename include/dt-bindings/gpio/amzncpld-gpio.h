/*
 * GPIO definitions for Amazon custom CPLD
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * version 2 as published by the Free Software Foundation.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef _DT_BINDINGS_CPLD_GPIO_H
#define _DT_BINDINGS_CPLD_GPIO_H

#include <dt-bindings/gpio/gpio.h>

/* GPIOs implemented by CPLD */
#define AMZ_CPLD_GPIO_BTN_VOL_DN_L 0
#define AMZ_CPLD_GPIO_BTN_VOL_UP_L 1
#define AMZ_CPLD_GPIO_BTN_ACT_L 2
#define AMZ_CPLD_GPIO_BTN_MUTE_L 3
#define AMZ_CPLD_GPIO_MUTE_STATE_L 4
#define AMZ_CPLD_GPIO_INT_STATUS 5
#define AMZ_CPLD_GPIO_MUTE_STATE 6
#define AMZ_CPLD_GPIO_SW_MUTE_SET 7
#define AMZ_CPLD_GPIO_MUTE_PWM_L 8
#define AMZ_CPLD_GPIO_ADC_RST 9
#define AMZ_CPLD_GPIO_NR 10

#endif
