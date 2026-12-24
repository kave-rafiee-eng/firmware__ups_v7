#include "adc_dma.h"
#include "config.h"
#include "ll_inc.h"
#include <stdint.h>

static volatile uint16_t s_raw[ADC_CH_COUNT]; /* DMA buffer: Iout, NTC, Vbus, Vbat raw ADC */

/* Latest raw ADC sample for one scan channel. */
uint16_t adc_raw(unsigned idx) /* idx: ADC_IDX_* channel in s_raw */
{
    if (idx >= ADC_CH_COUNT) {
        return 0;
    }
    return s_raw[idx];
}

/* Configure the 4-channel ADC scan and the circular DMA that fills s_raw. */
void adc_dma_init(void)
{
    LL_AHB1_GRP1_EnableClock(LL_AHB1_GRP1_PERIPH_DMA1);
    LL_APB1_GRP2_EnableClock(LL_APB1_GRP2_PERIPH_ADC1);
    /* Dummy read: give the ADC clock a couple of cycles after RCC enable. */
    (void)ADC1->ISR;

    /* Synchronous PCLK/2 = 24 MHz, less conversion jitter vs the timers. */
    LL_ADC_SetClock(ADC1, LL_ADC_CLOCK_SYNC_PCLK_DIV2);

    if (LL_ADC_IsEnabled(ADC1)) {
        LL_ADC_Disable(ADC1);
        while (LL_ADC_IsEnabled(ADC1)) {
        }
    }

    /* RM0360 12.3.2: calibration only with ADEN=0 and DMAEN=0 (DMAEN is
     * still clear at this point; it is set after the factor is ready). */
    LL_ADC_StartCalibration(ADC1);
    while (LL_ADC_IsCalibrationOnGoing(ADC1)) {
    }

    LL_ADC_SetResolution(ADC1, LL_ADC_RESOLUTION_12B);
    LL_ADC_SetDataAlignment(ADC1, LL_ADC_DATA_ALIGN_RIGHT);
    LL_ADC_SetLowPowerMode(ADC1, LL_ADC_LP_MODE_NONE);
    LL_ADC_SetSamplingTimeCommonChannels(ADC1, LL_ADC_SAMPLINGTIME_41CYCLES_5);
    LL_ADC_REG_SetTriggerSource(ADC1, LL_ADC_REG_TRIG_SOFTWARE);
    LL_ADC_REG_SetContinuousMode(ADC1, LL_ADC_REG_CONV_CONTINUOUS);
    LL_ADC_REG_SetOverrun(ADC1, LL_ADC_REG_OVR_DATA_OVERWRITTEN);
    LL_ADC_REG_SetSequencerScanDirection(ADC1, LL_ADC_REG_SEQ_SCAN_DIR_FORWARD);
    /* F0 scans in channel-number order: IN1, IN2, IN3, IN5
     * => buffer = IOUT (C_FB), NTC, VBUS, VBAT. */
    LL_ADC_REG_SetSequencerChannels(ADC1,
                                    LL_ADC_CHANNEL_1 | LL_ADC_CHANNEL_2 |
                                    LL_ADC_CHANNEL_3 | LL_ADC_CHANNEL_5);
    LL_ADC_REG_SetDMATransfer(ADC1, LL_ADC_REG_DMA_TRANSFER_UNLIMITED);

    LL_DMA_SetDataTransferDirection(DMA1, LL_DMA_CHANNEL_1, LL_DMA_DIRECTION_PERIPH_TO_MEMORY);
    LL_DMA_SetChannelPriorityLevel(DMA1, LL_DMA_CHANNEL_1, LL_DMA_PRIORITY_HIGH);
    LL_DMA_SetMode(DMA1, LL_DMA_CHANNEL_1, LL_DMA_MODE_CIRCULAR);
    LL_DMA_SetPeriphIncMode(DMA1, LL_DMA_CHANNEL_1, LL_DMA_PERIPH_NOINCREMENT);
    LL_DMA_SetMemoryIncMode(DMA1, LL_DMA_CHANNEL_1, LL_DMA_MEMORY_INCREMENT);
    LL_DMA_SetPeriphSize(DMA1, LL_DMA_CHANNEL_1, LL_DMA_PDATAALIGN_HALFWORD);
    LL_DMA_SetMemorySize(DMA1, LL_DMA_CHANNEL_1, LL_DMA_MDATAALIGN_HALFWORD);
    LL_DMA_SetPeriphAddress(DMA1, LL_DMA_CHANNEL_1, (uint32_t)&ADC1->DR);
    LL_DMA_SetMemoryAddress(DMA1, LL_DMA_CHANNEL_1, (uint32_t)(uintptr_t)s_raw);
    LL_DMA_SetDataLength(DMA1, LL_DMA_CHANNEL_1, ADC_CH_COUNT);

    LL_DMA_EnableChannel(DMA1, LL_DMA_CHANNEL_1);

    NVIC_SetPriority(DMA1_Channel1_IRQn, IRQ_PRIO_ADC);
    /* Circular DMA: no need to handle TC; the buffer is always fresh. */
}

/* Enable the ADC and start continuous conversions. */
void adc_dma_start(void)
{
    LL_ADC_Enable(ADC1);
    /* tSTAB is a few microseconds; a short spin is enough at 48 MHz. */
    for (volatile uint32_t i = 0; i < 200; i++) { /* i: short spin while the ADC stabilizes */
    }
    while (!LL_ADC_IsActiveFlag_ADRDY(ADC1)) {
    }
    LL_ADC_REG_StartConversion(ADC1);
}

/* DMA transfer-complete hook. Unused while the buffer is circular. */
void adc_dma_on_tc_isr(void)
{
    /* Unused — kept so the IRQ file can call it if TC is enabled later. */
}
