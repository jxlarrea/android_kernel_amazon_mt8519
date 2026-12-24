// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2022 Amazon.com Inc.
 */

#ifndef __TINYSYS_PSEUDO_I2C_H
#define __TINYSYS_PSEUDO_I2C_H

#define I2C_DRV_NAME "tinysys-pseudo-i2c"
#define I2C_DEFAULT_SPEED 100000 /* Hz */
#define IPI_MSG_I2C_MAGIC_NUMBER 0x9321
#define I2C_BUS 0
#define I2C_BUF_SIZE 64

enum i2c_ipi_mode {
	WRITE_MODE_IPI = 0,
	READ_MODE_IPI,
	WRITE_READ_MODE_IPI,
	STATUS_MODE_IPI,
};

enum i2c_ipi_status {
	NO_RESPONSE = 0,
	READY,
	ERROR,
};

#ifdef CONFIG_DEBUG_FS
struct pseudo_i2c_debugfs {
	u32 magic_number_errors;
	u32 ipc_send_errors;
	u32 ipc_read_timeout_errors;
	u32 ipc_read_killed_by_signal;
	u32 ipc_read_failed;
	u32 msg_id_invalid_errors;
	u32 failure_in_mcu_response;
};
#endif //CONFIG_DEBUG_FS

#endif //__TINYSYS_PSEUDO_I2C_H