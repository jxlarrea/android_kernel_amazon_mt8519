/*
 * Copyright (C) 2018 Amazon.com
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

#ifndef _DT_BINDINGS_LEDS_AW9120_H
#define _DT_BINDINGS_LEDS_AW9120_H

#define AW9120_ECHOUX_OFF	0
#define AW9120_ECHOUX_SOLID	1
#define AW9120_ECHOUX_PULSING	2

#define AW9120_COLOR_ALL_OFF	"00000000000000000000000000"
#define AW9120_COLOR_WHITE_ON	"ffffffffffffffffffffffffff"
#define AW9120_COLOR_CYAN_ON	"ff00ffffffffffffffffffffff"
#define AW9120_COLOR_BLUE_ON	"0000ffffffffffffffffffffff"

#endif /* __DT_BINDINGS_LEDS_AW9120_H */
