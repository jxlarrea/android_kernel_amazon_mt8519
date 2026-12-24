# SPDX-License-Identifier: GPL-2.0

DSP_VERSION := $(subst ",,$(CONFIG_MTK_HIFIXDSP_VERSION))

# target object
obj-$(CONFIG_MTK_HIFIXDSP_SUPPORT) += hifi_dsp.o

hifi_dsp-$(CONFIG_MTK_HIFIXDSP_SUPPORT) += common/adsp_helper.o
hifi_dsp-$(CONFIG_MTK_HIFIXDSP_SUPPORT) += common/adsp_helper.o
hifi_dsp-$(CONFIG_MTK_HIFIXDSP_SUPPORT) += common/adsp_load.o
hifi_dsp-$(CONFIG_MTK_HIFIXDSP_SUPPORT) += common/adsp_ipi_queue.o
hifi_dsp-$(CONFIG_MTK_HIFIXDSP_SUPPORT) += common/adsp_timesync.o

hifi_dsp-$(CONFIG_MTK_HIFIXDSP_SUPPORT) += hifi5_v1/adsp_mem.o
hifi_dsp-$(CONFIG_MTK_HIFIXDSP_SUPPORT) += hifi5_v1/adsp_plat.o
hifi_dsp-$(CONFIG_MTK_HIFIXDSP_SUPPORT) += hifi5_v1/adsp_clk.o
hifi_dsp-$(CONFIG_MTK_HIFIXDSP_SUPPORT) += hifi5_v1/adsp_debug.o
hifi_dsp-$(CONFIG_MTK_HIFIXDSP_SUPPORT) += hifi5_v1/adsp_sema.o
hifi_dsp-$(CONFIG_MTK_HIFIXDSP_SUPPORT) += hifi5_v1/adsp_ipi.o
hifi_dsp-$(CONFIG_MTK_HIFIXDSP_SUPPORT) += hifi5_v1/adsp_ipi_platform.o
hifi_dsp-$(CONFIG_MTK_HIFIXDSP_SUPPORT) += hifi5_v1/adsp_wdt.o
hifi_dsp-$(CONFIG_AMAZON_DSP_FRAMEWORK) += hifi5_v1/adf_ipc_hal.o


ccflags-y += -I$(srctree)/drivers/misc/mediatek/include/mt-plat
ccflags-y += -I$(srctree)/drivers/misc/mediatek/hifi_dsp/common
ccflags-y += -I$(srctree)/drivers/misc/mediatek/hifi_dsp/hifi5_v1
ccflags-$(CONFIG_AMAZON_DSP_FRAMEWORK) += -I$(srctree)/drivers/staging/amazon/dspframework/include

ifeq ($(TARGET_PRODUCT),$(filter $(TARGET_PRODUCT),cannoli cheesecake mendocino))
ccflags-$(CONFIG_AMAZON_DSP_FRAMEWORK) += -DDSP_FW_NAME=\"dsp_cancheese.bin\"
else
ccflags-$(CONFIG_AMAZON_DSP_FRAMEWORK) += -DDSP_FW_NAME=\"dsp_$(TARGET_PRODUCT).bin\"
endif
