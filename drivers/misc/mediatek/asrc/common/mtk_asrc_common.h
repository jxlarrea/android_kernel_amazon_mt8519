/* SPDX-License-Identifier: GPL-2.0 */
/*
 * mtk_asrc_common.h  -- common definitions in this header file.
 * Mediatek 8519 memasrc
 *
 * Copyright (c) 2021 MediaTek Inc.
 *
 */


#ifndef MTK_ASRC_COMMON_H_
#define MTK_ASRC_COMMON_H_

struct CALI_FS {
	int integer;
	int decimal;
};

enum afe_mem_asrc_id {
	MEM_ASRC_1 = 0,
	MEM_ASRC_2,
	MEM_ASRC_3,
	MEM_ASRC_4,
	MEM_ASRC_NUM
};

enum afe_mem_asrc_tracking_mode {
	MEM_ASRC_NO_TRACKING = 0,
	MEM_ASRC_TRACKING_TX,	/* internal test only */
	MEM_ASRC_TRACKING_RX,	/* internal test only */
	MEM_ASRC_TRACKING_NUM
};

/* calibrator inout source selection */
enum afe_mem_asrc_tracking_source {
	MEM_ASRC_MULTI_IN = 0,
	MEM_ASRC_SPDIF_IN,
	MEM_ASRC_PCMIF_SLAVE,    /* pcm_sync_in */
	MEM_ASRC_ETDM_IN2_SLAVE, /* i2sin_slv_ws (etdm_in2_slave_lrck_ext) */
	MEM_ASRC_ETDM_IN1_SLAVE, /* etdmin_slv_ws (etdm_in1_slave_lrck_ext) */
	MEM_ASRC_TRX_SRC_NUM
};

#endif
