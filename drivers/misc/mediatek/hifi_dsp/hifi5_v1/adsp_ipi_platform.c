// SPDX-License-Identifier: GPL-2.0

/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/kernel.h>
#include <linux/stddef.h>
#include <linux/interrupt.h>
#include <linux/workqueue.h>
#include <linux/pinctrl/consumer.h>
#include <linux/pm_runtime.h>
#include <linux/pm_wakeup.h>
#include <linux/spinlock.h>
#include <linux/sched.h>
#include <uapi/linux/sched/types.h>
#include "mtk_hifixdsp_common.h"
#include "adsp_ipi.h"
#include "adsp_ipi_queue.h"
#include "adsp_ipi_platform.h"
#include "adsp_reg.h"

#define DRV_WriteReg32(addr, data)   ((*(u32 *)(addr)) = (unsigned int) data)

char *adsp_core_ids[ADSP_CORE_TOTAL] = {"ADSP CORE 0"};
struct adsp_common_info adsp_info[ADSP_CORE_TOTAL];
static u64 adsp_info_addr[ADSP_CORE_TOTAL];
static int adsp_is_ready[ADSP_CORE_TOTAL];
static DEFINE_SPINLOCK(adsp_ipi_isr_mutex);

static const u32 adsp_mailbox_set_in_int_reg_table[ADSP_MBOX_NUM] = {
	ADSP_MAILBOX0_SET_IN_INT,
	ADSP_MAILBOX1_SET_IN_INT,
	ADSP_MAILBOX2_SET_IN_INT,
	ADSP_MAILBOX3_SET_IN_INT,
	ADSP_MAILBOX4_SET_IN_INT
};

static const u32 adsp_mailbox_set_ou_int_reg_table[ADSP_MBOX_NUM] = {
	ADSP_MAILBOX0_SET_OU_INT,
	ADSP_MAILBOX1_SET_OU_INT,
	ADSP_MAILBOX2_SET_OU_INT,
	ADSP_MAILBOX3_SET_OU_INT,
	ADSP_MAILBOX4_SET_OU_INT
};

static const u32 adsp_mailbox_clr_ou_int_reg_table[ADSP_MBOX_NUM] = {
	ADSP_MAILBOX0_CLR_OU_INT,
	ADSP_MAILBOX1_CLR_OU_INT,
	ADSP_MAILBOX2_CLR_OU_INT,
	ADSP_MAILBOX3_CLR_OU_INT,
	ADSP_MAILBOX4_CLR_OU_INT
};

static const u32 adsp_mailbox_base_table[ADSP_MBOX_NUM] = {
	ADSP_MAILBOX0_REGBASE,
	ADSP_MAILBOX1_REGBASE,
	ADSP_MAILBOX2_REGBASE,
	ADSP_MAILBOX3_REGBASE,
	ADSP_MAILBOX4_REGBASE
};

/*
 * trg : target address, host address
 * src : source address, adsp address
 */
void memcpy_from_adsp_by_offset(enum adsp_core_id core_id,
				void *trg, u32 src, int size)
{
	//src is the buffer offset from adsp_info_addr[core_id]
	void *src_addr = (void *)(unsigned long)(adsp_info_addr[core_id] + src);

	memcpy(trg, src_addr, size);
}

/*
 * trg : target address, adsp address
 * src : source address, host address
 */
void memcpy_to_adsp_by_offset(enum adsp_core_id core_id,
				u32 trg, void *src, int size)
{
	//trg is the buffer offset from adsp_info_addr[core_id]
	void *trg_addr = (void *)(unsigned long)(adsp_info_addr[core_id] + trg);

	memcpy(trg_addr, src, size);
}

/*
 * shared memory layout
 * [adsp_common_info] [24 bytes]
 * [send obj(adsp view)] [288 bytes]
 * [rcv obj(adsp view)] [288 bytes]
 */
void init_adsp_common_info(enum adsp_core_id core_id)
{
	if (adsp_info_addr[core_id] == 0) {
		if (core_id == ADSP_CORE_0_ID)
			adsp_info_addr[core_id] =
				adsp_get_shared_dtcm_virt_for_ipc();
		else
			pr_info("invalid adsp_core_id %d\n", core_id);
	}
}

unsigned int update_adsp_commmon_info(enum adsp_core_id core_id)
{
	if (core_id >= ADSP_CORE_TOTAL)
		return 0;
	init_adsp_common_info(core_id);
	memcpy(&adsp_info[core_id],
		(void *)(unsigned long)adsp_info_addr[core_id],
		sizeof(struct adsp_common_info));
	if (adsp_info[core_id].magic != ADSP_COMMON_INFO_MAGIC) {
		pr_info("adsp %d info magic is incorrect!\n", core_id);
		return 0;
	}
	return 1;
}

u32 get_host_to_adsp_status(enum adsp_core_id core_id)
{
	u32 status;
	u32 offset = offsetof(struct adsp_common_info, host_to_adsp_status);

	status = *(u32 *)(unsigned long)(adsp_info_addr[core_id]+offset);
	return status;
}

void set_host_to_adsp_status(enum adsp_core_id core_id, u32 status)
{
	u32 offset = offsetof(struct adsp_common_info, host_to_adsp_status);

	*(u32 *)(unsigned long)(adsp_info_addr[core_id]+offset) = status;
}

u32 get_adsp_to_host_status(enum adsp_core_id core_id)
{
	u32 status;
	u32 offset = offsetof(struct adsp_common_info, adsp_to_host_status);

	status = *(u32 *)(unsigned long)(adsp_info_addr[core_id]+offset);
	pr_info("adsp core %d adsp_to_host_status is %u\n", core_id, status);
	return status;
}

void set_adsp_to_host_status(enum adsp_core_id core_id, u32 status)
{
	u32 offset = offsetof(struct adsp_common_info, adsp_to_host_status);

	*(u32 *)(unsigned long)(adsp_info_addr[core_id]+offset) = status;
}

void clr_adsp_to_host_status(enum adsp_core_id core_id, u32 status)
{
	u32 offset = offsetof(struct adsp_common_info, adsp_to_host_status);
	u32 read_val = 0;

	read_val = *(u32 *)(unsigned long)(adsp_info_addr[core_id]+offset);
	read_val = read_val & (~status);
	*(u32 *)(unsigned long)(adsp_info_addr[core_id]+offset) = read_val;
}

void memcpy_from_adsp(enum adsp_core_id core_id, void *trg, u32 src, int size)
{
	memcpy_from_adsp_by_offset(core_id, trg, src, size);
	clr_adsp_to_host_status(core_id, IPC_MESSAGE_READY);
}

static void trigger_host_to_adsp_intertupt(void)
{
	*(u32 *)DSP_MBOX0_IN_CMD = (1 << 0); /* trigger CPU->DSP int */
}

void memcpy_to_adsp(enum adsp_core_id core_id, u32 trg, void *src, int size)
{
	memcpy_to_adsp_by_offset(core_id, trg, src, size);
	set_host_to_adsp_status(core_id, IPC_MESSAGE_READY);

	/*
	 *trigger interrupt to notify adsp receive message
	 */
	trigger_host_to_adsp_intertupt();
}

#define IPC_RETRY_LIMIT 5
unsigned int is_ipi_busy(enum adsp_core_id core_id)
{
	u32 status;
	static int retry_cnt;

	status = get_host_to_adsp_status(core_id);
	if (status & IPC_MESSAGE_READY) {
		/*
		 * ipi busy may because interrupt to beethoven is lost
		 * try to send intterupt again in eint case
		 */
		if (retry_cnt >= 0)
			retry_cnt++;
		if (retry_cnt % 5 == 0 && retry_cnt / 5 <= IPC_RETRY_LIMIT) {
			pr_info("interrupt may be lost!\n");
			trigger_host_to_adsp_intertupt();
		}
		if (retry_cnt / 5 > IPC_RETRY_LIMIT)
			retry_cnt = -1;
		udelay(1000);
	} else {
		retry_cnt = 0;
	}
	return (status&IPC_MESSAGE_READY);
}

unsigned int is_adsp_ready(enum adsp_core_id core_id)
{
	if (adsp_is_ready[core_id] && hifixdsp_run_status())
		return 1;

	return adsp_is_ready[core_id] = update_adsp_commmon_info(core_id);
}
EXPORT_SYMBOL_GPL(is_adsp_ready);

/*
 * dispatch adsp irq
 * reset adsp and generate exception if needed
 * @param irq:      irq id
 * @param dev_id:   should be NULL
 */
static struct task_struct *ipi_kthread;
static DECLARE_WAIT_QUEUE_HEAD(ipi_work_wait);
struct completion ipi_work_completion;

int adsp_ipi_work_handler(void *unused)
{
	struct sched_param param = {.sched_priority = MAX_RT_PRIO - 1 };

	sched_setscheduler(current, SCHED_FIFO, &param);

	while (!kthread_should_stop()) {
		wait_for_completion(&ipi_work_completion);

		adsp_ipi_handler(ADSP_CORE_0_ID);

		/* release wakelock */
		adsp_set_wakelock(false);
	}

	adsp_set_wakelock(false);

	return 0;
}
irqreturn_t adsp_ipi_irq_handler(int irq, void *dev_id)
{
	/* hold wakelock on first message out of suspend */
	if (is_from_suspend) {
		adsp_set_wakelock(true);
		is_from_suspend = 0;
	}

	complete(&ipi_work_completion);

	*(u32 *)DSP_RG_INT2CIRQ |= (1 << 2); /* clear DSP->CPU wakeup int */
	*(u32 *)DSP_MBOX0_OUT_CMD_CLR = (1 << 0); /* clear DSP->CPU int */
	return IRQ_HANDLED;
}

int adsp_ipi_platform_init(struct platform_device *pdev)
{
	spin_lock_init(&adsp_ipi_isr_mutex);
	init_completion(&ipi_work_completion);
	ipi_kthread = kthread_run(adsp_ipi_work_handler, NULL, "ipi_kthread");

	return 0;
}

void __iomem *vaddr_mbox0;
void __iomem *vaddr_mbox1;
void __iomem *vaddr_mbox2;
void __iomem *vaddr_mbox3;
void __iomem *vaddr_mbox4;
void __iomem *vaddr_rw_reg4;
void __iomem *vaddr_mbox_con;
void __iomem *vaddr_rw_reg2;

void ipi_mailbox_init(void)
{
	vaddr_mbox0 = ioremap_nocache(DSP_MBOX0_REMAP, 0x4);
	vaddr_mbox1 = ioremap_nocache(DSP_MBOX1_REMAP, 0x4);
	vaddr_mbox2 = ioremap_nocache(DSP_MBOX2_REMAP, 0x4);
	vaddr_mbox3 = ioremap_nocache(DSP_MBOX3_REMAP, 0x4);
	vaddr_mbox4 = ioremap_nocache(DSP_MBOX4_REMAP, 0x4);
	DRV_WriteReg32(vaddr_mbox0, (ADSP_MAILBOX0_BASE & 0xFFFFFF00));
	DRV_WriteReg32(vaddr_mbox1, (ADSP_MAILBOX1_BASE & 0xFFFFFF00));
	DRV_WriteReg32(vaddr_mbox2, (ADSP_MAILBOX2_BASE & 0xFFFFFF00));
	DRV_WriteReg32(vaddr_mbox3, (ADSP_MAILBOX3_BASE & 0xFFFFFF00));
	DRV_WriteReg32(vaddr_mbox4, (ADSP_MAILBOX4_BASE & 0xFFFFFF00));

	// Set mailbox enable bits
	vaddr_rw_reg4 = ioremap_nocache(ADSP_CFGREG_RSV_RW_REG4, 0x4);
	DRV_WriteReg32(vaddr_rw_reg4, 0x1F);

	// Clear mailbox size bits
	vaddr_mbox_con = ioremap_nocache(DSP_MBOX_CON, 0x4);
	DRV_WriteReg32(vaddr_mbox_con, 0x0);

	vaddr_rw_reg2 = ioremap_nocache(ADSP_CFGREG_RSV_RW_REG2, 0x4);
	DRV_WriteReg32(vaddr_rw_reg2, STATE_MBOX_AP_INIT_DONE);
}

void ipi_mailbox_uninit(void)
{
	iounmap(vaddr_rw_reg2);
	iounmap(vaddr_mbox_con);
	iounmap(vaddr_rw_reg4);

	iounmap(vaddr_mbox4);
	iounmap(vaddr_mbox3);
	iounmap(vaddr_mbox2);
	iounmap(vaddr_mbox1);
	iounmap(vaddr_mbox0);

}
