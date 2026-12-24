/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __NANDX_OS_H__
#define __NANDX_OS_H__

#include <linux/io.h>
#include <linux/err.h>
#include <linux/errno.h>
#include <linux/slab.h>
#include <linux/bitops.h>
#include <linux/kernel.h>
#include <linux/interrupt.h>
#include <linux/timekeeping.h>
#include <linux/dma-mapping.h>
#include <linux/compiler-gcc.h>
#include <linux/delay.h>

#define NANDX_PERFORMANCE_TRACE 0
#define NANDX_PAGE_PERFORMANCE_TRACE 0

#define NANDX_DTS_SUPPORT
#define NANDX_REAL_IC 0
#define NANDX_IC_HAS_2XCLK 0

#define NANDX_BULK_IO_USE_DRAM 0

static inline void *nandx_event_create(void)
{
	return kmalloc(sizeof(struct completion), GFP_KERNEL | __GFP_ZERO);
}

#define nandx_event_destroy(event)
#define nandx_event_complete(event) complete((struct completion *)event)
#define nandx_event_init(event) init_completion((struct completion *)event)
#define nandx_event_wait_complete(event, timeout) \
	wait_for_completion_timeout((struct completion *) event, \
	    usecs_to_jiffies(timeout))

#define nandx_irq_register(dev, irq, irq_handler, name, data) \
	devm_request_irq(dev, irq, (irq_handler_t)irq_handler, 0, name, data)

static inline int nandx_irq_unregister(int irq)
{
	return 0;
}

static inline void nandx_irq_enable(int irq)
{

}

static inline void nandx_irq_disable(int irq)
{

}

static inline void *mem_alloc(u32 count, u32 size)
{
	return kmalloc(count * size, GFP_KERNEL | __GFP_ZERO);
}

static inline void *mem_alloc_ncache(u32 count, u32 size)
{
	return kmalloc(count * size, GFP_KERNEL | __GFP_ZERO);
}

static inline void mem_free(void *mem)
{
	kfree(mem);
}

static inline u64 get_current_time_us(void)
{
	return ktime_get_ns() >> 10;
}

static inline u32 nandx_dma_map(void *dev, void *buf, u64 len,
				enum nand_dma_operation op)
{
	return dma_map_single(dev, buf, len,
			      (op == NDMA_FROM_DEV) ? DMA_FROM_DEVICE : DMA_TO_DEVICE);
}

static inline void nandx_dma_unmap(void *dev, void *buf, void *addr,
				   u64 len,
				   enum nand_dma_operation op)
{
	dma_unmap_single(dev, (dma_addr_t)addr, len,
			 (op == NDMA_FROM_DEV) ? DMA_FROM_DEVICE : DMA_TO_DEVICE);
}

#endif /* __NANDX_OS_H__ */
