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
MODULE_PARM_DESC(mode, "0=just show bad block info, 1=mark bad block test, 2=unmark bad block test");

static int test_block;
module_param(test_block, int, 0444);
MODULE_PARM_DESC(test_block, "the block to do mark/unmark test");

static struct mtd_info *mtd;
static unsigned char *bbt;
static int ebcnt;

static int __init mtd_markbadtest_init(void)
{
	int err = 0;
	uint64_t tmp;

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

	pr_err("MTD device size %llu, eraseblock size %u, count of eraseblocks %u\n",
		(unsigned long long)mtd->size, mtd->erasesize, ebcnt);

	err = -ENOMEM;

	bbt = kzalloc(ebcnt, GFP_KERNEL);
	if (!bbt)
		goto out;
	err = mtdtest_scan_for_bad_eraseblocks(mtd, bbt, 0, ebcnt);
	if (err)
		goto out;

	if (mode && (test_block < 0 || test_block >= ebcnt)) {
		pr_err("block index should be between 0 ~ %d\n", ebcnt - 1);
		err = -EINVAL;
		goto out;
	}

	if (mode == 1) {
		if (bbt[test_block]) {
			pr_err("block %d is already bad block!\n", test_block);
			goto out;
		}

		pr_err("Mark block %d as bad block\n", test_block);
		err = mtd_block_markbad(mtd,
					(loff_t)test_block * mtd->erasesize);
		if (err) {
			pr_err("failed to mark block %d as bad block\n",
				test_block);
			goto out;
		}

		if (mtd_block_isbad(mtd, (loff_t)test_block * mtd->erasesize))
			pr_err("Successfully mark bad block test\n");
		else
			pr_err("Failed mark bad block test\n");
	} else if (mode == 2) {
		if (bbt[test_block] == 0) {
			pr_err("block %d is good block !\n", test_block);
			goto out;
		}

		pr_err("Unmark block %d\n", test_block);
		err = mtd_block_unmarkbad(mtd,
					(loff_t)test_block * mtd->erasesize);
		if (err) {
			pr_err("failed to unmark block %d\n", test_block);
			goto out;
		}

		if (mtd_block_isbad(mtd, (loff_t)test_block * mtd->erasesize))
			pr_err("Failed to unmark bad block\n");
		else
			pr_err("Successfully unmark bad block\n");
	}

out:

	kfree(bbt);
	put_mtd_device(mtd);
	if (err)
		pr_err("error %d occurred\n", err);
	pr_err("=================================================\n");
	return err;
}
module_init(mtd_markbadtest_init);

static void __exit mtd_markbadtest_exit(void)
{
}
module_exit(mtd_markbadtest_exit);

MODULE_DESCRIPTION("bad block mark test");
MODULE_AUTHOR("Xiaolei Li");
MODULE_LICENSE("GPL");

