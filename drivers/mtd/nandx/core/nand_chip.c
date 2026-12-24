// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include "nandx_util.h"
#include "nandx_core.h"
#include "nand_chip.h"
#include "nand_device.h"
#include "nfi.h"
#include "nand_base.h"

static int nand_chip_read_page(struct nand_chip *chip,
			       struct nand_ops *ops,
			       int count)
{
	struct nand_base *nand = chip->nand;
	int i, ret_min = 0, ret_max = 0;
	int row, col, sectors;
	u8 *data, *oob;
#if NANDX_PAGE_PERFORMANCE_TRACE
	u64 time_cons, page_cons;
#endif

	chip->status.corrected = 0;
	chip->status.failed = 0;

	for (i = 0; i < count; i++) {
#if NANDX_PAGE_PERFORMANCE_TRACE
		page_cons = get_current_time_us();
#endif
		row = ops[i].row;
		col = ops[i].col;
		nand->addressing(nand, &row, &col);
#if NANDX_PAGE_PERFORMANCE_TRACE
		time_cons = get_current_time_us();
#endif
		ops[i].status = nand->read_page(nand, row);
#if NANDX_PAGE_PERFORMANCE_TRACE
		time_cons = get_current_time_us() - time_cons;
		if (nand->performance->read_page_time) {
			time_cons += nand->performance->read_page_time;
			time_cons = div_down(time_cons, 2);
		}
		nand->performance->read_page_time = (int)time_cons;
#endif
		if (ops[i].status < 0) {
			if (ops[i].status == -ENANDREAD)
				chip->status.failed++;
			pr_err("%s %d: status %d, row %d, col %d\n",
				__func__, __LINE__, ops[i].status, row, col);
			ret_min = min_t(int, ret_min, ops[i].status);
			continue;
		}

		data = ops[i].data;
		oob = ops[i].oob;
		sectors = ops[i].len / chip->sector_size;
#if NANDX_PAGE_PERFORMANCE_TRACE
		time_cons = get_current_time_us();
#endif
		ops[i].status = nand->read_data(nand, row, col,
						sectors, data, oob);
#if NANDX_PAGE_PERFORMANCE_TRACE
		time_cons = get_current_time_us() - time_cons;
		if (nand->performance->read_data_time) {
			time_cons += nand->performance->read_data_time;
			time_cons = div_down(time_cons, 2);
		}
		nand->performance->read_data_time = (int)time_cons;
#endif
		if (ops[i].status < 0) {
			if (ops[i].status == -ENANDREAD)
				chip->status.failed++;
			pr_err("%s %d: status %d, row %d, col %d, sec %d\n",
				__func__, __LINE__, ops[i].status,
				row, col, sectors);
		} else if (ops[i].status > 0)
			chip->status.corrected += ops[i].status;

		ret_max = max_t(int, ret_max, ops[i].status);
		ret_min = min_t(int, ret_min, ops[i].status);
#if NANDX_PAGE_PERFORMANCE_TRACE
		page_cons = get_current_time_us() - page_cons;
		if (nand->performance->rx_page_total_time) {
			page_cons += nand->performance->rx_page_total_time;
			page_cons = div_down(page_cons, 2);
		}
		nand->performance->rx_page_total_time = (int)page_cons;
#endif
	}

	return ret_min < 0 ? ret_min : ret_max;
}

static int nand_chip_write_page(struct nand_chip *chip,
				struct nand_ops *ops,
				int count)
{
	struct nand_base *nand = chip->nand;
	struct nand_device *dev = nand->dev;
	int i, ret = 0;
	int row, col;
	u8 *data, *oob;
#if NANDX_PAGE_PERFORMANCE_TRACE
	u64 time_cons, page_cons;
#endif

	for (i = 0; i < count; i++) {
#if NANDX_PAGE_PERFORMANCE_TRACE
		page_cons = get_current_time_us();
#endif
		row = ops[i].row;
		col = ops[i].col;

		nand->addressing(nand, &row, &col);

		ops[i].status = nand->write_enable(nand);
		if (ops[i].status) {
			pr_err("Write Protect at %x!\n", row);
			ops[i].status = -ENANDWP;
			return -ENANDWP;
		}

		data = ops[i].data;
		oob = ops[i].oob;
#if NANDX_PAGE_PERFORMANCE_TRACE
		time_cons = get_current_time_us();
#endif
		ops[i].status = nand->program_data(nand, row, col, data, oob);
#if NANDX_PAGE_PERFORMANCE_TRACE
		time_cons = get_current_time_us() - time_cons;
		if (nand->performance->write_data_time) {
			time_cons += nand->performance->write_data_time;
			time_cons = div_down(time_cons, 2);
		}
		nand->performance->write_data_time = (int)time_cons;
#endif
		if (ops[i].status < 0) {
			pr_err("%s %d: status %d, row %d, col %d\n",
				__func__, __LINE__, ops[i].status, row, col);
			ret = ops[i].status;
			continue;
		}
#if NANDX_PAGE_PERFORMANCE_TRACE
		time_cons = get_current_time_us();
#endif
		ops[i].status = nand->program_page(nand, row);
#if NANDX_PAGE_PERFORMANCE_TRACE
		time_cons = get_current_time_us() - time_cons;
		if (nand->performance->write_page_time) {
			time_cons += nand->performance->write_page_time;
			time_cons = div_down(time_cons, 2);
		}
		nand->performance->write_page_time = (int)time_cons;
#endif
		if (ops[i].status < 0) {
			pr_err("%s %d: status %d, row %d, col %d\n",
				__func__, __LINE__, ops[i].status, row, col);
			ret = ops[i].status;
			continue;
		}

		ops[i].status = nand->read_status(nand);
		if (ops[i].status & dev->status->program_fail) {
			ops[i].status = -ENANDWRITE;
			pr_err("%s %d: write fail, row %d, col %d\n",
				__func__, __LINE__, row, col);
		}
#if NANDX_PAGE_PERFORMANCE_TRACE
		page_cons = get_current_time_us() - page_cons;
		if (nand->performance->tx_page_total_time) {
			page_cons += nand->performance->tx_page_total_time;
			page_cons = div_down(page_cons, 2);
		}
		nand->performance->tx_page_total_time = (int)page_cons;
#endif
		ret = min_t(int, ret, ops[i].status);
	}

	return ret;
}

static inline void nand_bit_invert(u8 *buf, int len)
{
	int i;

	for (i = 0; i < len; i++)
		buf[i] = ~buf[i];
}

/**
 * This function is called before erasing nand block, it wipes out UBI EC
 * and VID header page locations in order to invalidate them and prevent the
 * failures due to power loss during nand block erase operation.
 * Since ec and vid info locate in separate nand page in non-subpage config
 * proj, wipe out first two pages in non-subpage config project.
 */
static void nand_chip_erase_prepare(struct nand_chip *chip,
				int row, int col)
{
	int nfi_ecc_en, nfi_ecc_en_old;
	int nfi_bbm_swap, nfi_bbm_swap_old;
	int ret, i, count;
	int page_sectors = div_down(chip->page_size, chip->sector_size);
	int sector_padded_size = chip->sector_size + chip->sector_spare_size;
	int page_padded_size = page_sectors * sector_padded_size;

	struct nand_ops ops = {
		.col = col,
		.len = page_padded_size,
		.data = chip->raw_buf,
		.oob = NULL,
	};

	if (IS_ENABLED(CONFIG_MTK_NANDX_WRITE_SUBPAGE))
		count = 1;
	else
		count = 2;

	ret = nandx_ioctl(NFI_CTRL_ECC_GET_ECC_EN, &nfi_ecc_en_old);
	if (ret) {
		pr_err("%s:get ecc info fail at row %d, ret:%d\n",
			__func__, row, ret);
		return;
	}

	ret = nandx_ioctl(NFI_CTRL_BAD_MARK_SWAP_GET_SWAP_EN,
			&nfi_bbm_swap_old);
	if (ret) {
		pr_err("%s:get bad mark swap info fail at row %d, ret:%d\n",
			__func__, row, ret);
		return;
	}

	/* To invert nand data, raw_read and raw_write operation are needed.
	 * Disable NFI ECC and bad mark swap
	 */
	nfi_ecc_en = 0;
	ret = nandx_ioctl(NFI_CTRL_ECC, &nfi_ecc_en);
	if (ret) {
		pr_err("%s:disable ecc fail at row %d, ret:%d\n",
			__func__, row, ret);
		return;
	}

	nfi_bbm_swap = 0;
	ret = nandx_ioctl(NFI_CTRL_BAD_MARK_SWAP, &nfi_bbm_swap);
	if (ret) {
		pr_err("%s:disable bad mark swap fail at row %d, ret:%d\n",
			__func__, row, ret);
		goto ecc_recovery;
	}

	for (i = 0; i < count; i++) {
		ops.row = row + i;

		memset(ops.data, 0xff, page_padded_size);
		ret = chip->read_page(chip, &ops, 1);
		if (ret < 0) {
			pr_err("%s:raw read fail at row %d, ret:%d\n",
				__func__, ops.row, ret);
			break;
		}

		/* To avoid further 0 program causing difficulty to nand block
		 * erase operation, invert the whole nand page.
		 */
		nand_bit_invert(ops.data, page_padded_size);

		/* Ensure that nand block bad mark flag is not destroyed. */
		*((u8 *)ops.data + chip->page_size) = 0xff;

		/* Raw_write the inverted page data back to nand. */
		ret = chip->write_page(chip, &ops, 1);
		if (ret < 0) {
			pr_err("%s:raw write fail at row %d, ret:%d\n",
				__func__, ops.row, ret);
			break;
		}
	}
	/* Enable bad mark swap if need */
	ret = nandx_ioctl(NFI_CTRL_BAD_MARK_SWAP, &nfi_bbm_swap_old);
	if (ret)
		pr_err("%s:disable bad mark swap fail at row %d, ret:%d\n",
			__func__, row, ret);

ecc_recovery:
	/* Enable NFI ECC if need */
	nandx_ioctl(NFI_CTRL_ECC, &nfi_ecc_en_old);
}

static int nand_chip_erase_block(struct nand_chip *chip,
				 struct nand_ops *ops,
				 int count)
{
	struct nand_base *nand = chip->nand;
	struct nand_device *dev = nand->dev;
	int i, ret = 0;
	int row, col;

	for (i = 0; i < count; i++) {
		row = ops[i].row;
		col = ops[i].col;

		nand->addressing(nand, &row, &col);

		/* void type to avoid mis-judging this block as bad in ubi,
		 * nand block erase operation can continue
		 */
		nand_chip_erase_prepare(chip, row, col);

		ops[i].status = nand->write_enable(nand);
		if (ops[i].status) {
			pr_err("Write Protect at %x!\n", row);
			ops[i].status = -ENANDWP;
			return -ENANDWP;
		}

		ops[i].status = nand->erase_block(nand, row);
		if (ops[i].status < 0) {
			ret = ops[i].status;
			pr_err("%s %d:erase fail, status %d, row %d, col %d\n",
				__func__, __LINE__, ops[i].status, row, col);
			continue;
		}

		ops[i].status = nand->read_status(nand);
		if (ops[i].status & dev->status->erase_fail) {
			ops[i].status = -ENANDERASE;
			pr_err("%s %d: erase fail, row %d, col %d\n",
				__func__, __LINE__, row, col);
		}

		ret = min_t(int, ret, ops[i].status);
	}

	return ret;
}

/* read first bad mark on spare */
static int nand_chip_is_bad_block(struct nand_chip *chip,
				  struct nand_ops *ops,
				  int count)
{
	int i, ret, value, value_old;
	int status = 0;
	u8 *data;

	ret = chip->chip_ctrl(chip, NFI_CTRL_ECC_GET_ECC_EN, &value_old);
	if (ret)
		return ret;

	/* Disable ECC */
	value = 0;
	ret = chip->chip_ctrl(chip, NFI_CTRL_ECC, &value);
	if (ret)
		return ret;

	ret = chip->read_page(chip, ops, count);
	if (ret)
		return ret;

	for (i = 0; i < count; i++) {
		data = ops[i].data;

		if (data[chip->page_size] != 0xff) {
			ops[i].status = -ENANDBAD;
			status = -ENANDBAD;
		} else {
			ops[i].status = 0;
		}
	}

	/* Enable ECC If Need */
	ret = chip->chip_ctrl(chip, NFI_CTRL_ECC, &value_old);
	if (ret)
		return ret;

	return status;
}

static int nand_chip_ctrl(struct nand_chip *chip, int cmd, void *args)
{
	return -EOPNOTSUPP;
}

static int nand_chip_suspend(struct nand_chip *chip)
{
	struct nand_base *nand = chip->nand;

	return nand->nfi->suspend(nand->nfi);
}

static int nand_chip_resume(struct nand_chip *chip)
{
	struct nand_base *nand = chip->nand;

	return nand->nfi->resume(nand->nfi);
}

struct nand_chip *nand_chip_init(struct nfi_resource *res)
{
	struct nand_chip *chip;
	struct nand_base *nand;
	struct nfi *nfi;

	chip = mem_alloc(1, sizeof(struct nand_chip));
	if (!chip) {
		pr_err("nand chip alloc fail!\n");
		return NULL;
	}

	nfi = nfi_init(res);
	if (!nfi) {
		pr_err("nfi init fail!\n");
		goto nfi_err;
	}

	nand = nand_base_init(NULL, nfi);
	if (!nand) {
		pr_err("nand base init fail!\n");
		goto base_err;
	}

	chip->nand = (void *)nand;
	chip->read_page = nand_chip_read_page;
	chip->write_page = nand_chip_write_page;
	chip->erase_block = nand_chip_erase_block;
	chip->is_bad_block = nand_chip_is_bad_block;
	chip->chip_ctrl = nand_chip_ctrl;
	chip->suspend = nand_chip_suspend;
	chip->resume = nand_chip_resume;

	nand = nand_init(chip);
	if (!nand)
		goto nand_err;

	chip->raw_buf = (u8 *)mem_alloc(1,
		nand->dev->page_size + nand->dev->spare_size);
	if (!chip->raw_buf)
		goto nand_err;

	chip->nand = (void *)nand;
	chip->plane_num = nand->dev->plane_num;
	chip->block_num = nand_total_blocks(nand->dev);
	chip->block_size = nand->dev->block_size;
	chip->block_pages = nand_block_pages(nand->dev);
	chip->page_size = nand->dev->page_size;
	chip->oob_size = nfi->fdm_size * div_down(chip->page_size,
						  nfi->sector_size);
	chip->sector_size = nfi->sector_size;
	chip->sector_spare_size = nfi->sector_spare_size;
	chip->min_program_pages = nand->dev->min_program_pages;
	chip->ecc_strength = nfi->ecc_strength;
	chip->ecc_parity_size = nfi->ecc_parity_size;
	chip->fdm_ecc_size = nfi->fdm_ecc_size;
	chip->fdm_reg_size = nfi->fdm_size;
	chip->ids = nand->dev->id;

	return chip;

nand_err:
	mem_free(nand);
base_err:
	nfi_exit(nfi);
nfi_err:
	mem_free(chip);
	return NULL;
}

void nand_chip_exit(struct nand_chip *chip)
{
	nand_exit(chip->nand);
	mem_free(chip->raw_buf);
	mem_free(chip);
}
