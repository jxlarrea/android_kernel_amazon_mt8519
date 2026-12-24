/*
 *
 * stm32_update.c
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

#include <linux/delay.h>
#include <linux/slab.h>

#include "stm32_update.h"

#define STM32_ACK	0x79
#define STM32_NACK	0x1F
#define STM32_BUSY	0x76

#define STM32_CMD_INIT	0x7F
#define STM32_CMD_GET	0x00	/* get the version and command supported */
#define STM32_CMD_GVR	0x01	/* get version and read protection status */
#define STM32_CMD_GID	0x02	/* get ID */
#define STM32_CMD_RM	0x11	/* read memory */
#define STM32_CMD_GO	0x21	/* go */
#define STM32_CMD_WM	0x31	/* write memory */
#define STM32_CMD_WM_NS	0x32	/* no-stretch write memory */
#define STM32_CMD_ER	0x43	/* erase */
#define STM32_CMD_EE	0x44	/* extended erase */
#define STM32_CMD_EE_NS	0x45	/* extended erase no-stretch */
#define STM32_CMD_WP	0x63	/* write protect */
#define STM32_CMD_WP_NS	0x64	/* write protect no-stretch */
#define STM32_CMD_UW	0x73	/* write unprotect */
#define STM32_CMD_UW_NS	0x74	/* write unprotect no-stretch */
#define STM32_CMD_RP	0x82	/* readout protect */
#define STM32_CMD_RP_NS	0x83	/* readout protect no-stretch */
#define STM32_CMD_UR	0x92	/* readout unprotect */
#define STM32_CMD_UR_NS	0x93	/* readout unprotect no-stretch */
#define STM32_CMD_CRC	0xA1	/* compute CRC */
#define STM32_CMD_ERR	0xFF	/* not a valid command */

#define STM32_CMDLEN    2

#define STM32_RESYNC_TIMEOUT	35	/* seconds */
#define STM32_MASSERASE_TIMEOUT	35	/* seconds */
#define STM32_SECTERASE_TIMEOUT	5	/* seconds */
#define STM32_BLKWRITE_TIMEOUT	1	/* seconds */
#define STM32_WUNPROT_TIMEOUT	1	/* seconds */
#define STM32_WPROT_TIMEOUT	1	/* seconds */
#define STM32_RPROT_TIMEOUT	1	/* seconds */

#define STM32_BOOTLOADER_VER_10 0x10
#define STM32_BOOTLOADER_VER_11 0x11

#define STM32_CMD_GET_LENGTH_10	11	/* bytes in the reply */
#define STM32_CMD_GET_LENGTH_11	17	/* bytes in the reply */
#define STM32_CMD_ME_LENGTH     3
#define STM32_CMD_RD_LENGTH     5
#define STM32_CMD_WR_LENGTH     5

/*
 * Page-size for page-by-page flash erase.
 * Arrays are zero terminated; last non-zero value is automatically repeated
 */

/* fixed size pages */
static uint32_t p_1k[]   = { SZ_1K,   0 };

const struct stm32_dev devices[] = {
	{0x445,
	 "STM32F04xxx/F070x6",
	 0x20001800, 0x20001800,
	 0x08000000, 0x08008000,
	 4, p_1k,
	 0x1FFFF800, 0x1FFFF80F,
	 0x1FFFC400, 0x1FFFF800,
	 0},
	{}
};

uint8_t update_buf[64];

static int stm32_get_ack(const struct stm32 *stm)
{
	uint8_t byte;
	int len;
	int p_err;
	int retries = 10;

	while (retries--) {
		len = sizeof(byte);
		p_err = i2c_master_recv(stm->client, &byte, len);
		if (p_err != len) {
			pr_err("Failed to read ACK byte: %d\n", p_err);
			return p_err;
		}

		if (byte == STM32_ACK)
			return STM32_ERR_OK;
		if (byte == STM32_NACK)
			return STM32_ERR_NACK;
		if (byte != STM32_BUSY)
			pr_err("Got byte 0x%02x instead of ACK\n", byte);

		udelay(1000);
	}

	return STM32_ERR_UNKNOWN;
}

static int stm32_send_command(const struct stm32 *stm, const uint8_t cmd)
{
	int p_err;
	uint8_t buf[STM32_CMDLEN];
	int len = STM32_CMDLEN;

	buf[0] = cmd;
	buf[1] = cmd ^ 0xFF;
	p_err = i2c_master_send(stm->client, buf, len);
	if (p_err != len) {
		pr_err("Failed to send command: %d\n", p_err);
		return p_err;
	}

	p_err = stm32_get_ack(stm);
	if (p_err == STM32_ERR_OK)
		return 0;
	if (p_err == STM32_ERR_NACK)
		pr_err("Got NACK from device on command 0x%02x\n", cmd);
	else
		pr_err("Unexpected reply from device on command 0x%02x\n", cmd);

	return -EINVAL;
}

int stm32_mass_erase(const struct stm32 *stm)
{
	int s_err;
	uint8_t buf[STM32_CMD_ME_LENGTH];

	if (!stm)
		return STM32_ERR_UNKNOWN;

	if (stm32_send_command(stm, stm->cmd.er) != STM32_ERR_OK) {
		pr_err("Can't initiate chip mass erase!\n");
		return STM32_ERR_UNKNOWN;
	}

	/* regular erase (0x43) */
	if (stm->cmd.er == STM32_CMD_ER) {
		s_err = stm32_send_command(stm, 0xFF);
		if (s_err != STM32_ERR_OK)
			return STM32_ERR_UNKNOWN;

		return STM32_ERR_OK;
	}

	/* extended erase */
	buf[0] = 0xFF;	/* 0xFFFF the magic number for mass erase */
	buf[1] = 0xFF;
	buf[2] = 0x00;  /* checksum */
	s_err = i2c_master_send(stm->client, buf, STM32_CMD_ME_LENGTH);
	if (s_err != STM32_CMD_ME_LENGTH) {
		pr_err("Mass erase error: %d\n", s_err);
		return s_err;
	}
	s_err = stm32_get_ack(stm);
	if (s_err != STM32_ERR_OK) {
		pr_err("Mass erase failed. Try specifying the number of pages to be erased.\n");
		return STM32_ERR_UNKNOWN;
	}
	return STM32_ERR_OK;
}

int stm32_read_memory(const struct stm32 *stm, uint32_t address,
			      uint8_t data[], unsigned int len)
{
	uint8_t buf[STM32_CMD_RD_LENGTH];
	int err;

	if (!stm || !data)
		return STM32_ERR_UNKNOWN;

	if (!len)
		return STM32_ERR_OK;

	if (len > STM32_MAX_RX_FRAME) {
		pr_err("Error: READ length limit at %d bytes\n",
			STM32_MAX_RX_FRAME);
		return STM32_ERR_UNKNOWN;
	}

	if (stm->cmd.rm == STM32_CMD_ERR) {
		pr_err("Error: READ command not implemented in bootloader.\n");
		return STM32_ERR_UNKNOWN;
	}

	if (stm32_send_command(stm, stm->cmd.rm) != STM32_ERR_OK)
		return STM32_ERR_UNKNOWN;

	buf[0] = address >> 24;
	buf[1] = (address >> 16) & 0xFF;
	buf[2] = (address >> 8) & 0xFF;
	buf[3] = address & 0xFF;
	buf[4] = buf[0] ^ buf[1] ^ buf[2] ^ buf[3];
	err = i2c_master_send(stm->client, buf, STM32_CMD_RD_LENGTH);
	if (err != STM32_CMD_RD_LENGTH)
		return err;
	if (stm32_get_ack(stm) != STM32_ERR_OK)
		return STM32_ERR_UNKNOWN;

	if (stm32_send_command(stm, len - 1) != STM32_ERR_OK)
		return STM32_ERR_UNKNOWN;

	err = i2c_master_recv(stm->client, data, len);
	if (err != len)
		return err;

	return STM32_ERR_OK;
}

int stm32_write_memory(const struct stm32 *stm, uint32_t address,
			       const uint8_t data[], unsigned int len)
{
	uint8_t cs, buf[STM32_MAX_TX_FRAME + 2];
	unsigned int i, aligned_len;
	int s_err;

	if (!stm || !data)
		return STM32_ERR_UNKNOWN;

	if (!len)
		return STM32_ERR_OK;

	if (len > STM32_MAX_TX_FRAME) {
		pr_err("Error: READ length limit at %d bytes\n",
		       STM32_MAX_TX_FRAME);
		return STM32_ERR_UNKNOWN;
	}

	/* must be 32bit aligned */
	if (address & 0x3) {
		pr_err("Error: WRITE address must be 4 byte aligned\n");
		return STM32_ERR_UNKNOWN;
	}

	if (stm->cmd.wm == STM32_CMD_ERR) {
		pr_err("Error: WRITE command not implemented in bootloader.\n");
		return STM32_ERR_UNKNOWN;
	}

	/* send the address and checksum */
	if (stm32_send_command(stm, stm->cmd.wm) != STM32_ERR_OK)
		return STM32_ERR_UNKNOWN;

	buf[0] = address >> 24;
	buf[1] = (address >> 16) & 0xFF;
	buf[2] = (address >> 8) & 0xFF;
	buf[3] = address & 0xFF;
	buf[4] = buf[0] ^ buf[1] ^ buf[2] ^ buf[3];
	s_err = i2c_master_send(stm->client, buf, STM32_CMD_WR_LENGTH);
	if (s_err != STM32_CMD_WR_LENGTH)
		return s_err;
	if (stm32_get_ack(stm) != STM32_ERR_OK)
		return STM32_ERR_UNKNOWN;

	aligned_len = (len + 3) & ~3;
	cs = aligned_len - 1;
	buf[0] = aligned_len - 1;
	for (i = 0; i < len; i++) {
		cs ^= data[i];
		buf[i + 1] = data[i];
	}
	/* padding data */
	for (i = len; i < aligned_len; i++) {
		cs ^= 0xFF;
		buf[i + 1] = 0xFF;
	}
	buf[aligned_len + 1] = cs;
	s_err = i2c_master_send(stm->client, buf, aligned_len + 2);
	if (s_err != aligned_len + 2)
		return s_err;

	s_err = stm32_get_ack(stm);
	if (s_err != STM32_ERR_OK)
		return STM32_ERR_UNKNOWN;

	return STM32_ERR_OK;
}

void stm32_close(struct stm32 *stm)
{
	kfree(stm);
}

/* find newer command by higher code */
#define newer(prev, a) (((prev) == STM32_CMD_ERR) \
			? (a) \
			: (((prev) > (a)) ? (prev) : (a)))

struct stm32 *stm32_init(struct i2c_client *client)
{
	uint8_t len, val;
	struct stm32 *stm;
	int i, bytes;

	stm = kzalloc((sizeof(struct stm32)), GFP_KERNEL);
	if (stm == NULL)
		return NULL;

	stm->client = client;

	/* get the version and read protection status  */
	if (stm32_send_command(stm, STM32_CMD_GVR) != STM32_ERR_OK) {
		stm32_close(stm);
		return NULL;
	}

	if (i2c_master_recv(stm->client, update_buf, 1) != 1)
		return NULL;
	stm->version = update_buf[0];
	if (stm32_get_ack(stm) != STM32_ERR_OK) {
		stm32_close(stm);
		return NULL;
	}

	/* get the command set information, either v1.0 or v1.1 */
	len = (stm->version == STM32_BOOTLOADER_VER_10) ?
		STM32_CMD_GET_LENGTH_10 :
		STM32_CMD_GET_LENGTH_11;
	if (stm32_send_command(stm, STM32_CMD_GET) != STM32_ERR_OK) {
		pr_err("Failed to send CMD\n");
		stm32_close(stm);
		return NULL;
	}
	bytes = i2c_master_recv(stm->client, update_buf, len + STM32_CMDLEN);
	if (bytes != (len + STM32_CMDLEN) || len != update_buf[0]) {
		pr_err("Invalid CMD response, rcvd %d len %d\n",
			   bytes, update_buf[0]);
		stm32_close(stm);
		return NULL;
	}

	len = update_buf[0] + 1;
	stm->cmd_version = update_buf[1];

	pr_info("Bootloader version: 0x%x Cmd set: 0x%x\n",
			stm->version,
			stm->cmd_version);

	for (i = 1; i < len; i++) {
		val = update_buf[i + 1];
		switch (val) {
		case STM32_CMD_GET:
			stm->cmd.get = val; break;
		case STM32_CMD_GVR:
			stm->cmd.gvr = val; break;
		case STM32_CMD_GID:
			stm->cmd.gid = val; break;
		case STM32_CMD_RM:
			stm->cmd.rm = val; break;
		case STM32_CMD_GO:
			stm->cmd.go = val; break;
		case STM32_CMD_WM:
		case STM32_CMD_WM_NS:
			stm->cmd.wm = newer(stm->cmd.wm, val);
			break;
		case STM32_CMD_ER:
		case STM32_CMD_EE:
		case STM32_CMD_EE_NS:
			stm->cmd.er = newer(stm->cmd.er, val);
			break;
		case STM32_CMD_WP:
		case STM32_CMD_WP_NS:
			stm->cmd.wp = newer(stm->cmd.wp, val);
			break;
		case STM32_CMD_UW:
		case STM32_CMD_UW_NS:
			stm->cmd.uw = newer(stm->cmd.uw, val);
			break;
		case STM32_CMD_RP:
		case STM32_CMD_RP_NS:
			stm->cmd.rp = newer(stm->cmd.rp, val);
			break;
		case STM32_CMD_UR:
		case STM32_CMD_UR_NS:
			stm->cmd.ur = newer(stm->cmd.ur, val);
			break;
		case STM32_CMD_CRC:
			stm->cmd.crc = newer(stm->cmd.crc, val);
			break;
		default:
			pr_err("CMD returns unknown command (0x%2x)\n", val);
		}
	}
	if (stm32_get_ack(stm) != STM32_ERR_OK) {
		pr_err("Failed to get CMD ACK\n");
		stm32_close(stm);
		return NULL;
	}

	if (stm->cmd.get == STM32_CMD_ERR
	    || stm->cmd.gvr == STM32_CMD_ERR
	    || stm->cmd.gid == STM32_CMD_ERR) {
		pr_err("Error: incorrect information from GET command\n");
		stm32_close(stm);
		return NULL;
	}

	/* get the device ID */
	if (stm32_send_command(stm, stm->cmd.gid) != STM32_ERR_OK) {
		pr_err("Failed to send GID\n");
		stm32_close(stm);
		return NULL;
	}
	len = 1;
	bytes = i2c_master_recv(stm->client, update_buf, len + STM32_CMDLEN);
	if (bytes != (len + STM32_CMDLEN) || len != update_buf[0]) {
		pr_err("Invalid GID response, rcvd %d len %d\n",
			   bytes, update_buf[0]);
		stm32_close(stm);
		return NULL;
	}

	stm->pid = (update_buf[1] << 8) | update_buf[2];

	if (stm32_get_ack(stm) != STM32_ERR_OK) {
		pr_err("Failed to get GID ACK\n");
		stm32_close(stm);
		return NULL;
	}

	stm->dev = devices;
	while (stm->dev->id != 0x00 && stm->dev->id != stm->pid)
		++stm->dev;

	if (!stm->dev->id) {
		pr_err("Unknown/unsupported device (Device ID: 0x%03x)\n",
		       stm->pid);
		stm32_close(stm);
		return NULL;
	}

	return stm;
}
