#ifndef ADC_DMA_H
#define ADC_DMA_H

#include <stdint.h>

enum {
    ADC_IDX_IOUT = 0, /* s_raw[0]: output current, PA1 / ADC_IN1 */
    ADC_IDX_NTC  = 1, /* s_raw[1]: heatsink NTC, PA2 / ADC_IN2 */
    ADC_IDX_VBUS = 2, /* s_raw[2]: DC bus, PA3 / ADC_IN3 */
    ADC_IDX_VBAT = 3, /* s_raw[3]: battery, PA5 / ADC_IN5 */
    ADC_CH_COUNT = 4  /* number of channels in the DMA scan */
};

/* Configure the 4-channel ADC scan and its circular DMA. */
void adc_dma_init(void);
/* Enable the ADC and start continuous conversions. */
void adc_dma_start(void);

/* Latest raw 12-bit sample. idx is ADC_IDX_*. */
uint16_t adc_raw(unsigned idx);

/* DMA transfer-complete hook. Unused in circular mode. */
void adc_dma_on_tc_isr(void);

#endif
