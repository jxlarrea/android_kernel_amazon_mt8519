ccflags-y += -I$(srctree)/drivers/misc/mediatek/include/mt-plat/$(MTK_PLATFORM)/include/
ccflags-y += -I$(srctree)/sound/core/
ifeq ($(CONFIG_MTK_HIFIXDSP_SUPPORT),y)
ccflags-y += -I$(srctree)/drivers/misc/mediatek/hifidsp_audio_ipi/include
ccflags-y += -I$(srctree)/drivers/misc/mediatek/base/power/$(MTK_PLATFORM)
endif

snd-soc-mt8519-pcm-objs := \
    mt8519-afe-pcm.o mt8519-afe-utils.o mt8519-afe-controls.o mt8519-afe-debug.o

ifeq ($(CONFIG_MTK_HIFIXDSP_SUPPORT),y)
snd-soc-mt8519-adsp-pcm-objs := \
    mt8519-adsp-pcm.o mt8519-adsp-utils.o
endif

# MTK Platform Support
obj-$(CONFIG_SND_SOC_MT8519) += snd-soc-mt8519-pcm.o
obj-$(CONFIG_MTK_HIFIXDSP_SUPPORT) += snd-soc-mt8519-adsp-pcm.o
# Machine support
obj-$(CONFIG_SND_SOC_MT8519_EVB) += mt8519-evb.o
obj-$(CONFIG_SND_SOC_MT8519_FPGA) += mt8519-evb.o
obj-$(CONFIG_SND_SOC_MT8519_P1) += mt8519-evb.o
obj-$(CONFIG_SND_SOC_MT8519_MENDOCINO) += mendocino.o

# ADF
ccflags-$(CONFIG_AMAZON_DSP_FRAMEWORK) += -I$(srctree)/drivers/staging/amazon/dspframework/include

ifeq ($(TARGET_PRODUCT), churro)
ccflags-$(CONFIG_MTK_HIFIXDSP_SUPPORT) += -DDSP_CAPTURE_CHANNEL=7 -DDSP_CAPTURE_SAMPLE_RATE=16000 -DDSP_CAPTURE_BIT_WIDTH=32
else
ccflags-$(CONFIG_MTK_HIFIXDSP_SUPPORT) += -DDSP_CAPTURE_CHANNEL=7 -DDSP_CAPTURE_SAMPLE_RATE=96000 -DDSP_CAPTURE_BIT_WIDTH=32
endif
