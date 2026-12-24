/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __MTD_TEST_H
#define __MTD_TEST_H
#include <linux/mtd/mtd.h>
#include <linux/sched/signal.h>

static inline int mtdtest_relax(void)
{
	cond_resched();
	if (signal_pending(current)) {
		pr_info("aborting test due to pending signal!\n");
		return -EINTR;
	}

	return 0;
}

int mtdtest_erase_eraseblock(struct mtd_info *mtd, unsigned int ebnum);
int mtdtest_scan_for_bad_eraseblocks(struct mtd_info *mtd, unsigned char *bbt,
					unsigned int eb, int ebcnt);
int mtdtest_erase_good_eraseblocks(struct mtd_info *mtd, unsigned char *bbt,
				unsigned int eb, int ebcnt);

int mtdtest_read(struct mtd_info *mtd, loff_t addr, size_t size, void *buf);
int mtdtest_write(struct mtd_info *mtd, loff_t addr, size_t size,
		const void *buf);

#ifdef CONFIG_MTD_NAND_MTK_WORN_BAD
int mtk_nfc_set_write_worn_page(struct mtd_info *mtd, loff_t ofs);
int mtk_nfc_set_erase_worn_block(struct mtd_info *mtd, loff_t ofs);
#else
static inline int mtk_nfc_set_write_worn_page(struct mtd_info *mtd, loff_t ofs)
{
	return -EINVAL;
}
static inline int mtk_nfc_set_erase_worn_block(struct mtd_info *mtd, loff_t ofs)
{
	return -EINVAL;
}
#endif
#endif
