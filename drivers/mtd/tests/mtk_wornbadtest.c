// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <asm/div64.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/err.h>
#include <linux/mtd/mtd.h>
#include <linux/slab.h>

#include "mtd_test.h"

static int dev = -EINVAL;
module_param(dev, int, 0444);
MODULE_PARM_DESC(dev, "MTD device number to use");

static int mode;
module_param(mode, int, 0444);
MODULE_PARM_DESC(mode,
	"0=simulate erase worn bad block test, 1=simulate write worn page test\n");

static int test_block = -1;
module_param(test_block, int, 0444);
MODULE_PARM_DESC(test_block,
	"the block id which be selected to do simulate erase worn test for mode 0");

static int test_page = -1;
module_param(test_page, int, 0444);
MODULE_PARM_DESC(test_page,
	"the page id which be selected to do simulate write worn test for mode 1");

static int __init mtd_wornbadtest_init(void)
{
	int err = 0;
	uint32_t pages_per_block;
	uint64_t tmp;
	struct mtd_info *mtd;
	unsigned char *bbt = NULL;
	int ebcnt;
	int pgcnt;

	pr_err("\n=================================================\n");

	if (dev < 0) {
		pr_err("Please specify a valid mtd-device\n");
		return -EINVAL;
	}

	pr_err("MTD device: %d\n", dev);

	mtd = get_mtd_device(NULL, dev);
	if (IS_ERR(mtd)) {
		err = PTR_ERR(mtd);
		pr_err("error: cannot get MTD device\n");
		return err;
	}

	if (!mtd_type_is_nand(mtd)) {
		pr_err("this test requires NAND flash\n");
		goto out;
	}

	tmp = mtd->size;
	do_div(tmp, mtd->erasesize);
	ebcnt = tmp;

	pages_per_block = 1 << (mtd->erasesize_shift - mtd->writesize_shift);
	pgcnt = ebcnt * pages_per_block;

	pr_err("MTD device size %llu, eraseblock size %u.\n",
		 (unsigned long long)mtd->size, mtd->erasesize);

	pr_err("count of eraseblocks %u, count of writepages %u.\n",
		 ebcnt, pgcnt);

	err = -ENOMEM;

	bbt = kzalloc(ebcnt, GFP_KERNEL);
	if (!bbt)
		goto out;
	err = mtdtest_scan_for_bad_eraseblocks(mtd, bbt, 0, ebcnt);
	if (err)
		goto out;

	if (mode == 0) {
		/*
		 * for erase worn out bad block test, user will send block id,
		 * so test_block must be valid in erase mode.
		 */
		if (test_block < 0 || test_block >= ebcnt) {
			pr_err("block index should be between 0 ~ %d\n",
				 ebcnt - 1);
			err = -EINVAL;
			goto out;
		}

		if (bbt[test_block]) {
			pr_err("block %d is already bad block!\n", test_block);
			goto out;
		}

		pr_err("Simulate block %d as bad block\n", test_block);

		/*
		 * the test_block * mtd->erasesize is address of PEB offset
		 * in the mtd device
		 */
		err = mtk_nfc_set_erase_worn_block(mtd, (loff_t)test_block *
						   mtd->erasesize);
		if (err) {
			pr_err("failed to simulate block %d\n", test_block);
			goto out;
		}
	} else if (mode == 1) {
		/*
		 * for write worn out bad page test, user will send page id,
		 * so test_page must be valid in write mode.
		 */
		if (test_page < 0 || test_page >= pgcnt) {
			pr_err("page index should be between 0 ~ %d\n",
				 pgcnt - 1);
			err = -EINVAL;
			goto out;
		}

		if (bbt[test_page / pages_per_block]) {
			pr_err("page %d is in block %d that is already bad\n",
				test_page, test_page / pages_per_block);
			goto out;
		}

		pr_err("Simulate page %d as worn out page\n", test_page);

		/*
		 * the test_page * mtd->writesize is address of page offset
		 * in the mtd device
		 */
		err = mtk_nfc_set_write_worn_page(mtd, (loff_t)test_page *
						  mtd->writesize);
		if (err) {
			pr_err("failed to simulate page %d\n", test_page);
			goto out;
		}
	} else {
		pr_err("wrong mode! it should be 0 for erase, 1 for write\n");
	}
out:
	if (!bbt)
		kfree(bbt);

	put_mtd_device(mtd);
	if (err)
		pr_err("error %d occurred\n", err);
	pr_err("=================================================\n");
	return err;
}

module_init(mtd_wornbadtest_init);

static void __exit mtd_wornbadtest_exit(void)
{
}
module_exit(mtd_wornbadtest_exit);

MODULE_DESCRIPTION("simulate worn bad block test");
MODULE_AUTHOR("Bayi Cheng");
MODULE_LICENSE("GPL");
