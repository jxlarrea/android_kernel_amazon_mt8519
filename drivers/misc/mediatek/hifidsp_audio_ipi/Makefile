#
# Copyright (C) 2021 MediaTek Inc.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License version 2 as
# published by the Free Software Foundation.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU General Public License for more details.
#

### flags
ccflags-y += -Wformat

### common include path
ccflags-y += -I$(srctree)/drivers/misc/mediatek/hifidsp_audio_ipi/include

### for adsp
DSP_VERSION := $(subst ",,$(CONFIG_MTK_HIFIXDSP_VERSION))
ccflags-y += -I$(srctree)/drivers/misc/mediatek/hifi_dsp/common
ccflags-y += -I$(srctree)/drivers/misc/mediatek/hifi_dsp/$(DSP_VERSION)

### target object
obj-$(CONFIG_MTK_HIFIXDSP_AUDIO_IPI) += hifixdsp_audio_ipi.o

### build codes
hifixdsp_audio_ipi-objs += common/audio_ringbuf.o
hifixdsp_audio_ipi-objs += common/audio_ipi.o
hifixdsp_audio_ipi-objs += common/audio_ipi_queue.o
hifixdsp_audio_ipi-objs += common/audio_messenger_ipi.o
hifixdsp_audio_ipi-objs += common/audio_task_manager.o
hifixdsp_audio_ipi-objs += common/audio_ipi_platform_common.o

### platform codes
AUDIO_IPI_VERSION := $(subst ",,$(CONFIG_MTK_HIFIXDSP_AUDIO_IPI_VERSION))
hifixdsp_audio_ipi-objs += $(AUDIO_IPI_VERSION)/audio_ipi_platform.o
