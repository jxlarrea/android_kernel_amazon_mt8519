/*
 *
 * stm32_update.h
 *
 * Copyright 2018 Amazon Technologies, Inc. All Rights Reserved.
 *
 * Adapted from stm32flash - Open Source ST STM32 flash program for *nix
 * Copyright 2010 Geoffrey McRae <geoff@spacevs.com>
 * Copyright 2012-2014 Tormod Volden <debian.tormod@gmail.com>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 */

#ifndef _STM32_UPDATE_H_
#define _STM32_UPDATE_H_

#include <linux/errno.h>
#include <linux/types.h>
#include <linux/i2c.h>

#define STM32_ERR_OK      0
#define STM32_ERR_UNKNOWN 1
#define STM32_ERR_NACK    2

#define STM32_MAX_RX_FRAME  256
#define STM32_MAX_TX_FRAME  256

struct stm32_cmd {
	uint8_t get;
	uint8_t gvr;
	uint8_t gid;
	uint8_t rm;
	uint8_t go;
	uint8_t wm;
	uint8_t er; /* this may be extended erase */
	uint8_t wp;
	uint8_t uw;
	uint8_t rp;
	uint8_t ur;
	uint8_t crc;
};

struct stm32_dev {
	uint16_t    id;
	const char  *name;
	uint32_t    ram_start, ram_end;
	uint32_t    fl_start, fl_end;
	uint16_t    fl_pps; /* pages per sector */
	uint32_t    *fl_ps;  /* page size */
	uint32_t    opt_start, opt_end;
	uint32_t    mem_start, mem_end;
	uint32_t    flags;
};

struct stm32 {
	struct i2c_client       *client;
	uint8_t                 cmd_version;
	uint8_t                 version;
	uint16_t                pid;
	struct stm32_cmd        cmd;
	const struct stm32_dev  *dev;
};

#define SZ_128	0x00000080
#define SZ_256	0x00000100
#define SZ_1K	0x00000400
#define SZ_2K	0x00000800
#define SZ_16K	0x00004000
#define SZ_32K	0x00008000
#define SZ_64K	0x00010000
#define SZ_128K	0x00020000
#define SZ_256K	0x00040000

struct stm32 *stm32_init(struct i2c_client *client);
int stm32_mass_erase(const struct stm32 *stm);
int stm32_read_memory(const struct stm32 *stm, uint32_t address,
		      uint8_t data[], unsigned int len);
int stm32_write_memory(const struct stm32 *stm, uint32_t address,
		       const uint8_t data[], unsigned int len);

#endif /* #ifndef _STM32_UPDATE_H_ */
